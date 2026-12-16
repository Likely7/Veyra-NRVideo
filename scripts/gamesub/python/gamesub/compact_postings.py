"""A lossless, capped posting view of an existing immutable landmark library.

The cap is part of the matching configuration: hashes above it are skipped by
the SQLite matcher too. Counts and offsets make this decision O(1), without
reading cap+1 rows first. Eligible (track, frame) pairs retain SQLite order.
"""
from collections import Counter
import hashlib
import json
from pathlib import Path
import sqlite3
import time

import numpy as np

from .fingerprint import Library
from .overlap import verify_index_position
from .police_fingerprint import fast_analyzer
from .resource_files import POSTING_FILES, TRACK_POSTING_FILES, bundle_paths

HASHES = 1 << 20


class TrackPostings:
    """Exact rows for a known track and time. V2 splits long recordings into 4096-frame pages."""
    def __init__(self, manifest, metadata_sha256, source_rows, candidate_source_sha256=None):
        paths = bundle_paths(manifest, TRACK_POSTING_FILES)
        meta = json.loads(paths['index.json'].read_text('utf-8'))
        self.version = meta['version']
        if (self.version not in (1, 2) or meta['metadata_sha256'] != metadata_sha256
                or meta['rows'] != source_rows or (self.version == 2 and candidate_source_sha256
                and meta.get('source_sha256') != candidate_source_sha256)):
            raise ValueError('Track postings differ from the candidate index or metadata')
        self.track_slots = meta['track_slots']
        self.pages = 1 if self.version == 1 else meta['pages_per_track']
        if self.version == 2 and (self.pages < 1 or self.pages != meta['maximum_frame']//4096 + 1):
            raise ValueError('Bad track posting page layout')
        self.offsets = np.load(paths['offsets.npy'], mmap_mode='r', allow_pickle=False)
        self.packed = np.load(paths['packed.npy'], mmap_mode='r', allow_pickle=False)
        if (self.offsets.dtype != np.dtype('<u4') or self.packed.dtype != np.dtype('<u4')
                or self.offsets.shape != (self.track_slots*self.pages+1,) or self.packed.shape != (source_rows,)
                or self.offsets[0] != 0 or self.offsets[-1] != source_rows
                or np.any(self.offsets[1:] < self.offsets[:-1])):
            raise ValueError('Incomplete track posting files')

    def reference_rows(self, n, first, last):
        first, last = max(0, int(first)), min(self.pages*4096-1, int(last))
        if not 0 <= n < self.track_slots or last < first:
            return np.empty((0, 2), np.int32)
        parts = []
        for page in range(first//4096, last//4096+1):
            slot = int(n)*self.pages + page
            values = self.packed[int(self.offsets[slot]):int(self.offsets[slot+1])]
            base = page*4096
            low = np.uint32(max(0, first-base) << 20)
            high = np.uint32((min(4095, last-base) << 20) | (HASHES-1))
            rows = values[values.searchsorted(low):values.searchsorted(high, side='right')]
            if len(rows):
                parts.append(np.column_stack(((rows >> 20)+base, rows & (HASHES-1))))
        if not parts:
            return np.empty((0, 2), np.int32)
        out = parts[0] if len(parts) == 1 else np.concatenate(parts)
        # Preserve the exact hash/time ordering of the full forward-index scan.
        # V1 retains its original chronological ordering for NPC/police callers.
        if self.version == 2:
            return out[np.lexsort((out[:,0],out[:,1]))].astype(np.int32, copy=False)
        return out


class CompactPostings:
    def __init__(self, directory, library, cfg, *, track_path=None, candidate_only=False):
        paths = bundle_paths(directory, POSTING_FILES)
        self.meta = json.loads(paths['index.json'].read_text('utf-8'))
        stat = Path(library).stat()
        if self.meta['signature'] != cfg.signature() or self.meta['cap'] != cfg.max_postings:
            raise ValueError('Compact postings differ from the library/configuration')
        self.track_postings = None
        if self.meta.get('binding') == 'metadata_sha256':
            # A discovery-only view never performs per-track continuation rescue.
            # It needs the bound candidate index but no second track index.
            if ((not candidate_only and not self.meta.get('full_postings') and track_path is None)
                    or stat.st_size != self.meta['metadata_bytes']):
                raise ValueError('Compact metadata binding differs')
            with Path(library).open('rb') as stream:
                digest = hashlib.file_digest(stream, 'sha256').hexdigest()
            if digest != self.meta['metadata_sha256']:
                raise ValueError('Compact metadata checksum differs')
            if track_path is not None:
                self.track_postings = TrackPostings(track_path, digest, self.meta['source_rows'],
                                                    self.meta.get('source_sha256'))
            elif self.meta.get('full_postings') and not candidate_only:
                # A version-specific supplement may be added without replacing the player's resource manifest.
                extra = paths['index.json'].with_name(f'postings.by-track-{digest}.index.json')
                if extra.is_file():
                    try:
                        self.track_postings = TrackPostings(extra, digest, self.meta['source_rows'],
                                                            self.meta.get('source_sha256'))
                    except (OSError, ValueError, KeyError, TypeError, EOFError) as exc:
                        import warnings
                        warnings.warn(f'Ignoring unusable optional track index {extra}: {exc}', RuntimeWarning)
        elif self.meta.get('binding') == 'resource_revision':
            db = sqlite3.connect(Path(library).resolve().as_uri()+'?mode=ro', uri=True)
            try:
                observed = dict(db.execute('SELECT key,value FROM meta'))
            finally:
                db.close()
            keys = ('resource_id', 'audio_revision', 'postings_revision')
            if (stat.st_size != self.meta['source_bytes']
                    or observed.get('fingerprint') != self.meta['signature']
                    or any(observed.get(key) != self.meta.get(key) for key in keys)):
                raise ValueError('Compact resource revision differs')
        elif (self.meta['source_bytes'] != stat.st_size
              or self.meta['source_mtime_ns'] != stat.st_mtime_ns):
            raise ValueError('Compact postings differ from the library/configuration')
        if track_path is not None and self.track_postings is None:
            raise ValueError('Track postings require a bound compact metadata file')
        self.counts = np.load(paths['counts.npy'], mmap_mode='r')
        self.offsets = np.load(paths['offsets.npy'], mmap_mode='r')
        if self.meta['storage'] != 'packed32':
            raise ValueError('Unsupported compact posting storage')
        self.packed = np.load(paths['packed.npy'], mmap_mode='r')
        self.frame_bits = self.meta['frame_bits']
        self.frame_mask = (1 << self.frame_bits)-1
        self.empty = np.empty((0, 2), np.uint32)
        if (self.counts.shape != (HASHES,) or self.offsets.shape != (HASHES+1,)
                or self.packed.shape != (int(self.offsets[-1]),)):
            raise ValueError('Incomplete compact posting files')
        self.cap = cfg.max_postings
        self._reference_tracks = {}   # per-open-library; only filled during continuation rescue

    def lookup(self, h):
        if not 0 <= h < HASHES or self.counts[h] > self.cap:
            return self.empty
        p = self.packed[int(self.offsets[h]):int(self.offsets[h+1])]
        return np.column_stack((p >> self.frame_bits, p & self.frame_mask))

    def scoped_postings(self, h, tracks):
        if not self.meta.get('full_postings'):
            raise ValueError('Scoped lookups require all source postings')
        if not 0 <= h < HASHES or not len(tracks):
            return ()
        pairs = self.packed[int(self.offsets[h]):int(self.offsets[h+1])]
        keys = pairs >> self.frame_bits
        lo, hi = keys.searchsorted(tracks), keys.searchsorted(tracks, side='right')
        # A globally hot hash can still qualify in this specific conversation.
        if int((hi-lo).sum()) > self.cap:
            return ()
        return tuple((int(n), int(t)) for a,b in zip(lo,hi) for n,t in
                     zip(keys[a:b], pairs[a:b] & self.frame_mask))

    def scoped_times(self, h, n, first, last):
        if not self.meta.get('full_postings'):
            raise ValueError('Scoped lookups require all source postings')
        if not 0 <= h < HASHES or last < first:
            return ()
        pairs = self.packed[int(self.offsets[h]):int(self.offsets[h+1])]
        keys = pairs >> self.frame_bits
        a, b = keys.searchsorted(n), keys.searchsorted(n, side='right')
        times = pairs[a:b] & self.frame_mask
        return tuple(int(t) for t in times[(times >= max(0, first)) & (times <= last)]) if last >= 0 else ()

    def _load_reference_track(self, n):
        # The immutable forward index groups rows by hash. Transpose only this
        # recording on demand, including its hot hashes. Never scan once per
        # channel, time window or variant of the same query.
        chunks = []
        for begin in range(0,len(self.packed),1_000_000):
            block=self.packed[begin:begin+1_000_000]
            selected=np.flatnonzero((block >> self.frame_bits)==n)
            if len(selected):
                positions=(selected+begin).astype(self.offsets.dtype,copy=False)
                hashes=np.searchsorted(self.offsets,positions,side='right')-1
                frames=(block[selected] & self.frame_mask).astype(np.uint64)
                chunks.append((frames << 20) | hashes.astype(np.uint64))
        keys=np.concatenate(chunks) if chunks else np.empty(0,np.uint64)
        keys.sort()
        return keys

    def reference_rows(self, n, first, last):
        if not self.meta.get('full_postings'):
            raise ValueError('Reference recovery requires all source postings')
        first,last=max(0,int(first)),min(self.frame_mask,int(last))
        if n<0 or n>self.meta.get('maximum_track', (1 << (32-self.frame_bits))-1) or first>last:
            return np.empty((0,2),np.int32)
        keys=self._reference_tracks.pop(n,None)
        if keys is None:
            keys=self._load_reference_track(n)
            if len(self._reference_tracks)>=2:
                del self._reference_tracks[next(iter(self._reference_tracks))]
        self._reference_tracks[n]=keys
        a=keys.searchsorted(np.uint64(first << 20))
        b=keys.searchsorted(np.uint64((last << 20) | (HASHES-1)),side='right')
        rows=keys[a:b]
        out=np.column_stack((rows >> 20,rows & (HASHES-1))).astype(np.int32)
        return out[np.lexsort((out[:,0],out[:,1]))] if len(out) else out


class CompactLibrary(Library):
    """Unchanged baseline matching, with compact lookup and equivalent hot loops."""
    def __init__(self, path, cfg, index):
        super().__init__(path, cfg, readonly=True)
        self.index = index
        self.track_postings = getattr(index, 'track_postings', None)
        if index.meta.get('query_analyzer', 'fast') == 'fast':
            self.an = fast_analyzer(cfg.density)
            self.overlap_an = fast_analyzer(cfg.overlap_density) if self.overlap_an else None

    def enable_live_media(self):
        # Leave the declared offline reader and optional broadcast index alone.
        from .native_compat import _load_library
        if self.index.meta.get('full_postings') and hasattr(_load_library(), 'gs_packed_probe'):
            self.probe_index = self.index
            self.an = fast_analyzer(self.cfg.density)
            if self.overlap_an is not None:
                self.overlap_an = fast_analyzer(self.cfg.overlap_density)

    def _postings(self, h):
        return self.index.lookup(h).tolist()

    def _votes(self, query):
        return grouped_votes(query, self.index)

    def scoped_postings(self, h, tracks):
        return self.index.scoped_postings(h, tracks)

    def scoped_times(self, h, n, first, last):
        return self.index.scoped_times(h, n, first, last)

    def _verify_position(self, n, y, center):
        if self.track_postings is not None or not self.index.meta.get('full_postings'):
            return super()._verify_position(n, y, center)
        return verify_index_position(self.index, n, y, center)


class _VoteGroups:
    def __init__(self, keys, values):
        self.keys, self.values = keys, values

    def __bool__(self):
        return bool(len(self.keys))

    def get(self, pair, default=()):
        n, d = pair
        k = (int(n) << 32)+int(d)+(1 << 31)
        first, last = np.searchsorted(self.keys, [k, k+1])
        return [(int(h), int(t)) for h, t in self.values[first:last, 2:]] if last > first else default


class _Scores:
    def __init__(self, keys, counts, first):
        self.keys, self.counts = keys, counts
        # Counter.most_common preserves insertion order on ties. Preserve that
        # order too; otherwise equal peaks can move the reported playhead.
        self.first = first

    def __getitem__(self, pair):
        n, d = pair
        key = (int(n) << 32)+int(d)+(1 << 31)
        i = int(np.searchsorted(self.keys, key))
        return int(self.counts[i]) if i < len(self.keys) and self.keys[i] == key else 0

    def most_common(self):
        # The matcher stops below its vote floor or its second-best candidate.
        # Sort only reached score buckets; noise has many low-score positions.
        for count in np.unique(self.counts)[::-1]:
            bucket = np.flatnonzero(self.counts == count)
            for i in bucket[np.argsort(self.first[bucket], kind='stable')]:
                key = int(self.keys[i])
                yield (key >> 32, (key & ((1 << 32)-1))-(1 << 31)), int(count)


def grouped_votes(query, index):
    """Exactly the original votes/Counter, including tie and hit ordering."""
    parts = []
    for h, ts in query.items():
        rows = index.lookup(h).astype(np.int64)
        times = list(ts)
        if not len(rows) or not times:
            continue
        # Original iteration order: hash, reference row, then query time.
        qt = np.tile(times, len(rows))
        parts.append(np.column_stack((np.repeat(rows[:, 0], len(times)),
            np.repeat(rows[:, 1], len(times))-qt, np.full(len(qt), h), qt)))
    if not parts:
        return {}, Counter()
    values = np.concatenate(parts)
    keys = (values[:, 0] << 32)+values[:, 1]+(1 << 31)
    # Reuse one stable ordering for both grouped hits and their score counts.
    # np.unique followed by _VoteGroups used to sort the same large table twice.
    order = np.argsort(keys, kind='stable')
    keys, values = keys[order], values[order]
    starts = np.r_[0, np.flatnonzero(keys[1:] != keys[:-1])+1]
    unique, first = keys[starts], order[starts]
    counts = np.diff(np.r_[starts, len(keys)])
    insertion = np.argsort(first)
    centers = (unique[insertion, None]+np.array([-1, 0, 1])).ravel()
    weight = np.repeat(counts[insertion], 3)
    order = np.argsort(centers, kind='stable')
    centers, weight = centers[order], weight[order]
    starts = np.r_[0, np.flatnonzero(centers[1:] != centers[:-1])+1]
    unique_centers, first_centers = centers[starts], order[starts]
    upper = np.add.reduceat(weight, starts)
    return _VoteGroups(keys, values), _Scores(unique_centers, upper, first_centers)


def build(source, destination, cfg, source_sha256, *, full_postings=False):
    source, destination = Path(source).resolve(), Path(destination).resolve()
    if destination.exists():
        raise ValueError('Refusing to overwrite a derived index')
    destination.mkdir(parents=True)
    db = sqlite3.connect(source.as_uri()+'?mode=ro', uri=True)
    assert db.execute("SELECT value FROM meta WHERE key='fingerprint'").fetchone() == (cfg.signature(),)
    started = time.monotonic()
    counts = np.zeros(HASHES, np.uint32)
    cursor = db.execute('SELECT h,count(*) FROM fp GROUP BY h')
    while rows := cursor.fetchmany(50000):
        a = np.asarray(rows, dtype=np.int64)
        assert np.all((a[:, 0] >= 0) & (a[:, 0] < HASHES))
        counts[a[:, 0]] = a[:, 1]
    eligible = counts if full_postings else np.where(counts <= cfg.max_postings, counts, 0)
    offsets = np.empty(HASHES+1, np.uint64)
    offsets[0] = 0
    np.cumsum(eligible, dtype=np.uint64, out=offsets[1:])
    count_dtype = np.uint16 if full_postings and counts.max(initial=0) <= 65535 else np.uint32
    offset_dtype = np.uint32 if full_postings and int(offsets[-1]) <= np.iinfo(np.uint32).max else np.uint64
    np.save(destination/'counts.npy', counts.astype(count_dtype))
    np.save(destination/'offsets.npy', offsets.astype(offset_dtype))
    pairs = np.lib.format.open_memmap(destination/'pairs.npy', mode='w+', dtype=np.uint32,
                                     shape=(int(offsets[-1]), 2))
    print(json.dumps(dict(stage='counts', source_rows=int(counts.sum(dtype=np.uint64)),
        stored_rows=len(pairs), skipped_hot_hashes=int(np.count_nonzero(counts > cfg.max_postings)),
        elapsed=time.monotonic()-started)), flush=True)
    cursor = db.execute('SELECT h,n,t FROM fp ORDER BY h,n,t')
    position = scanned = 0
    while rows := cursor.fetchmany(250000):
        a = np.asarray(rows, dtype=np.int64)
        assert np.all((a[:, 1:] >= 0) & (a[:, 1:] <= np.iinfo(np.uint32).max))
        keep = a[:, 1:] if full_postings else a[counts[a[:, 0]] <= cfg.max_postings, 1:]
        pairs[position:position+len(keep)] = keep
        position += len(keep)
        scanned += len(rows)
        if scanned % 25000000 == 0:
            print(json.dumps(dict(stage='pairs', scanned=scanned, stored=position,
                elapsed=time.monotonic()-started)), flush=True)
    assert position == len(pairs)
    pairs.flush()
    rng = np.random.default_rng(2026120408)
    check = set(rng.choice(HASHES, 800, replace=False).tolist())
    for mask in ((counts > 0) & (counts <= cfg.max_postings), counts > cfg.max_postings):
        choices = np.flatnonzero(mask)
        check.update(rng.choice(choices, min(100, len(choices)), replace=False).tolist())
    for h in sorted(check):
        raw = db.execute('SELECT n,t FROM fp WHERE h=?' + ('' if full_postings else ' LIMIT ?'),
                         (h,) if full_postings else (h, cfg.max_postings+1)).fetchall()
        expected = [list(r) for r in raw] if full_postings or len(raw) <= cfg.max_postings else []
        observed = pairs[int(offsets[h]):int(offsets[h+1])].tolist()
        assert observed == expected, h
    stat = source.stat()
    meta = dict(source=str(source), source_sha256=source_sha256,
        source_bytes=stat.st_size, source_mtime_ns=stat.st_mtime_ns,
        signature=cfg.signature(), cap=cfg.max_postings,
        source_rows=scanned, stored_rows=position,
        full_postings=full_postings, query_analyzer='stock' if full_postings else 'fast',
        skipped_hot_hashes=int(np.count_nonzero(counts > cfg.max_postings)),
        lookup_equivalence_checks=len(check), lookup_differences=0,
        index_bytes=sum((destination/f).stat().st_size for f in ('counts.npy', 'offsets.npy', 'pairs.npy')),
        build_seconds=time.monotonic()-started)
    db.close()
    del pairs  # Windows cannot remove the verified temporary file while it is mapped.
    meta = pack(destination, meta)
    print(json.dumps(meta), flush=True)
    return meta


def pack(destination, meta=None):
    """Pack the police track/frame coordinates without quantization or loss."""
    destination = Path(destination)
    meta = meta or json.loads((destination/'index.json').read_text())
    pairs = np.load(destination/'pairs.npy', mmap_mode='r')
    maximum_track = int(pairs[:, 0].max(initial=0))
    maximum_frame = int(pairs[:, 1].max(initial=0))
    bits = max(1, maximum_frame.bit_length())
    if maximum_track.bit_length()+bits > 32:
        raise ValueError('These track/frame ranges do not fit packed32 storage')
    temp = destination/'packed.partial.npy'
    packed = np.lib.format.open_memmap(temp, mode='w+', dtype=np.uint32, shape=(len(pairs),))
    for first in range(0, len(pairs), 1000000):
        block = pairs[first:first+1000000]
        result = (block[:, 0] << bits) | block[:, 1]
        assert np.array_equal(result >> bits, block[:, 0])
        assert np.array_equal(result & ((1 << bits)-1), block[:, 1])
        packed[first:first+len(block)] = result
    packed.flush()
    if len(pairs):del block  # The last slice also owns a reference to the mapping.
    del packed, pairs
    temp.replace(destination/'packed.npy')
    meta.update(storage='packed32', frame_bits=bits, maximum_track=maximum_track,
        maximum_frame=maximum_frame, pack_roundtrip_rows=meta['stored_rows'],
        pack_roundtrip_differences=0,
        index_bytes=sum((destination/f).stat().st_size for f in ('counts.npy', 'offsets.npy', 'packed.npy')))
    manifest = destination/'index.tmp.json'
    manifest.write_text(json.dumps(meta, indent=2)+'\n')
    manifest.replace(destination/'index.json')
    (destination/'pairs.npy').unlink()  # Verified temporary derived data only.
    return meta
