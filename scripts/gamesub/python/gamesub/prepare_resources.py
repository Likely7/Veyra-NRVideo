"""Expand a portable download once, before the player starts."""
import argparse
from functools import lru_cache
import hashlib
import json
from pathlib import Path
import re
import shutil
import stat
import struct
from tempfile import TemporaryDirectory
import zlib

from .resource_files import mapped

DISTRIBUTION = '.distribution'
RECOGNITION = 'recognition'
REQUEST = 'prepare-needed.txt'
READY = 'prepare-ready.txt'
RECIPE = 'recipe.json'
RESOURCE_MANIFEST = 'resources.json'
BLOCK_TRACKS = 256
HASH_BITS = 20
HASHES = 1 << HASH_BITS
RECORD = struct.Struct('<I')
_FLAT_PREFIXES = ('police/unified.', 'police/dispatch.', 'police/officers.', 'police/supplement.', 'npc/')
PREFIXES = (*_FLAT_PREFIXES, *(f'{RECOGNITION}/{prefix}' for prefix in _FLAT_PREFIXES))
_POLICE_SQLITE = ('police/unified.tracks.sqlite', 'police/dispatch.tracks.sqlite', 'police/police-metadata.sqlite')
SQLITE_FILES = (*_POLICE_SQLITE, 'police/unified.subtitles.zh-Hans.sqlite', 'police/dispatch.subtitles.zh-Hans.sqlite',
                *(f'{RECOGNITION}/{name}' for name in _POLICE_SQLITE))
TRACK = ('track-postings.index.json', 'track-postings.offsets.npy', 'track-postings.packed.npy')
CANDIDATE = ('postings.index.json', 'postings.counts.npy', 'postings.offsets.npy', 'postings.packed.npy')
POSTING_FILES = TRACK + CANDIDATE
COPIED = (TRACK[0], TRACK[1], CANDIDATE[0])
DELTA = 'track-postings.delta.zlib'


def plain(path, *, directory=False):
    """Never read or publish through a junction or symlink."""
    mode = path.lstat()
    if (getattr(mode, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
            or not (stat.S_ISDIR(mode.st_mode) if directory else stat.S_ISREG(mode.st_mode))):
        raise ValueError(f'Unexpected resource path: {path}')
    return path


def plain_parent(root, relative):
    """Validate all parents of an asset, including the shared resource directory."""
    for part in Path(relative).parent.parts:
        root = plain(root/part, directory=True)


def file_spec(path):
    plain(path)
    with path.open('rb') as stream:
        return dict(bytes=path.stat().st_size, sha256=hashlib.file_digest(stream, 'sha256').hexdigest())


def verify(path, expected):
    if file_spec(path) != expected:
        raise ValueError(f'GameSub resource checksum differs: {path.name}')


def token(data):
    return hashlib.sha256(data).hexdigest().encode('ascii') + b'\n'


def block_ranges(offsets):
    for first in range(0, len(offsets)-1, BLOCK_TRACKS):
        end = min(first+BLOCK_TRACKS, len(offsets)-1)
        yield first, end, int(offsets[first]), int(offsets[end])


def decode_track(source, packed, offsets):
    import numpy as np
    with source.open('rb') as stream:
        for first, end, lo, hi in block_ranges(offsets):
            expected = 4*(hi-lo)
            size, = RECORD.unpack(stream.read(RECORD.size))
            if not 1 <= size <= expected + expected//100 + 1024:
                raise ValueError('Invalid compressed GameSub index block size')
            decoder = zlib.decompressobj()
            decoded = decoder.decompress(stream.read(size), expected+1)
            if len(decoded) != expected or not decoder.eof or decoder.unused_data:
                raise ValueError('Invalid compressed GameSub index block')
            if lo == hi:
                continue
            d = np.frombuffer(decoded, dtype='u1').reshape(4, -1).T.copy().view('<u4').ravel()
            starts = offsets[first:end].astype(np.int64) - lo
            starts = np.unique(starts[starts < len(d)])
            total = np.cumsum(d, dtype='<u4')
            correction = np.r_[np.uint32(0), total[starts[1:]-1]]
            packed[lo:hi] = total - np.repeat(correction, np.diff(np.r_[starts, len(d)]))
        if stream.read(1):
            raise ValueError('Trailing data in compressed GameSub index')


@lru_cache(maxsize=1)
def candidate_kernels():
    from numba import njit

    @njit
    def count_hashes(data, counts):
        for value in data:
            counts[value & (HASHES-1)] += 1

    @njit
    def invert(data, tracks, hot, positions, result, bits, frame_limit):
        for track in range(len(tracks)-1):
            for i in range(tracks[track], tracks[track+1]):
                value = data[i]
                h = value & (HASHES-1)
                if not hot[h]:
                    frame = value >> HASH_BITS
                    if frame >= frame_limit or positions[h] >= len(result):
                        raise ValueError('Invalid candidate frame or offset')
                    result[positions[h]] = (track << bits) | frame
                    positions[h] += 1

    return count_hashes, invert


def rebuild_candidate(packed, by_track, meta, output, prefix):
    import numpy as np

    count_hashes, invert = candidate_kernels()
    counts = np.zeros(HASHES, dtype='<u4')
    count_hashes(packed, counts)
    full = bool(meta.get('full_postings'))
    hot = (counts > meta['cap']) if not full else np.zeros(HASHES, dtype=bool)
    offsets = np.empty(HASHES+1, dtype='<u8')
    offsets[0] = 0
    np.cumsum(np.where(hot, 0, counts), dtype=np.uint64, out=offsets[1:])
    bits = meta['frame_bits']
    if int(offsets[-1]) != meta['stored_rows'] or (len(by_track)-2).bit_length()+bits > 32:
        raise ValueError('Candidate parameters differ from the complete track index')
    np.save(output/(prefix+CANDIDATE[1]), counts.astype('<u2' if full and counts.max() <= 65535 else '<u4'))
    np.save(output/(prefix+CANDIDATE[2]),
            offsets.astype('<u4' if full and offsets[-1] <= np.iinfo(np.uint32).max else '<u8'))
    with mapped(np.lib.format.open_memmap(output/(prefix+CANDIDATE[3]), mode='w+', dtype='<u4',
                                          shape=(int(offsets[-1]),))) as data:
        positions = offsets[:-1].copy()
        invert(packed, by_track, hot, positions, data, bits, 1 << bits)
        if not np.array_equal(positions, offsets[1:]):
            raise ValueError('Incomplete candidate index')
        data.flush()


def restore_postings(payload, scratch, prefix, spec):
    import numpy as np
    parent = Path(prefix+DELTA).parent
    plain_parent(payload, prefix+DELTA)
    (scratch/parent).mkdir(parents=True, exist_ok=True)
    blob = payload/(prefix+DELTA)
    verify(blob, spec['blob'])
    for name in COPIED:
        source = payload/(prefix+name)
        verify(source, spec['files'][name])
        shutil.copyfile(source, scratch/(prefix+name))
    meta = json.loads((scratch/(prefix+CANDIDATE[0])).read_text('utf-8'))
    with mapped(np.load(scratch/(prefix+TRACK[1]), mmap_mode='r', allow_pickle=False)) as offsets:
        if (offsets.dtype != np.dtype('<u4') or offsets.ndim != 1 or len(offsets) < 2
                or offsets[0] != 0 or offsets[-1] != meta['source_rows'] or np.any(offsets[1:] < offsets[:-1])
                or not 1 <= meta['frame_bits'] <= 12):
            raise ValueError('Invalid complete track index offsets')
        with mapped(np.lib.format.open_memmap(scratch/(prefix+TRACK[2]), mode='w+', dtype='<u4',
                                              shape=(int(offsets[-1]),))) as packed:
            decode_track(blob, packed, offsets)
            packed.flush()
            rebuild_candidate(packed, offsets, meta, scratch, prefix)


def restore_sqlite(payload, scratch, name, spec):
    import zstandard
    plain_parent(payload, name)
    (scratch/Path(name).parent).mkdir(parents=True, exist_ok=True)
    source = payload/(name+'.zst')
    verify(source, spec['blob'])
    remaining = spec['file']['bytes']
    try:
        with zstandard.open(source, 'rb') as inp, (scratch/name).open('xb') as out:
            while chunk := inp.read(1024*1024):
                remaining -= len(chunk)
                if remaining < 0:
                    raise ValueError(f'SQLite output larger than expected: {name}')
                out.write(chunk)
    except zstandard.ZstdError as exc:
        raise ValueError(f'Invalid compressed SQLite file: {name}') from exc
        if remaining:
            raise ValueError(f'SQLite output shorter than expected: {name}')


def prepare(root):
    root = plain(root.absolute(), directory=True)
    payload = plain(root/DISTRIBUTION, directory=True)
    request = plain(root/REQUEST).read_bytes()
    if not re.fullmatch(rb'[0-9a-f]{64}\n', request):
        raise ValueError('Invalid GameSub resource preparation marker')
    raw = plain(payload/RECIPE).read_bytes()
    if token(raw) != request:
        raise ValueError('GameSub preparation recipe checksum differs')
    recipe = json.loads(raw)
    if (recipe['version'] != 1 or recipe['block_tracks'] != BLOCK_TRACKS
            or not recipe['postings'] or set(recipe['postings']) - set(PREFIXES)
            or set(recipe['sqlite']) - set(SQLITE_FILES)):
        raise ValueError('Unsupported GameSub resource preparation recipe')
    outputs = {}
    for prefix, entry in recipe['postings'].items():
        if set(entry['files']) != set(POSTING_FILES):
            raise ValueError('Incomplete GameSub index recipe')
        outputs.update({prefix+name: spec for name,spec in entry['files'].items()})
    outputs.update({name: entry['file'] for name,entry in recipe['sqlite'].items()})
    outputs[RESOURCE_MANIFEST] = recipe['manifest']  # publish last
    # Verify existing output before the expensive work. A valid partial install
    # may be resumed; a different existing pack must not be overwritten.
    existing = set()
    for name,spec in outputs.items():
        dst = root/name
        plain_parent(root, name)
        try:
            verify(dst, spec)
        except FileNotFoundError:
            continue
        existing.add(name)
    ready = root/READY
    if ready.exists() or ready.is_symlink():
        plain(ready)
    with TemporaryDirectory(prefix='.prepare-', dir=root) as directory:
        scratch = Path(directory)
        all_verified = len(existing) == len(outputs)
        if not all_verified:
            progress = 'Preparing offline GameSub resources...'
            try:
                print(f'首次准备游戏字幕资源，请稍候。{progress}', flush=True)
            except UnicodeEncodeError:
                print(progress, flush=True)
            for prefix,spec in recipe['postings'].items():
                if not all(prefix+name in existing for name in POSTING_FILES):
                    restore_postings(payload, scratch, prefix, spec)
                    print(f'GameSub: {prefix.rstrip("./")} indexes ready.', flush=True)
            for name,spec in recipe['sqlite'].items():
                if name not in existing:
                    restore_sqlite(payload, scratch, name, spec)
            if RESOURCE_MANIFEST not in existing:
                shutil.copyfile(plain(payload/RESOURCE_MANIFEST), scratch/RESOURCE_MANIFEST)
            for name,spec in outputs.items():
                if name not in existing:
                    verify(scratch/name, spec)
            for name in outputs:
                if name not in existing:
                    (scratch/name).rename(root/name)
        (scratch/READY).write_bytes(request)
        (scratch/READY).replace(ready)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('root', type=Path)
    args = p.parse_args()
    try:
        prepare(args.root)
    except (ImportError, OSError, ValueError, KeyError, TypeError, OverflowError, struct.error, zlib.error) as exc:
        p.exit(1, f'GameSub: {exc}\n')


if __name__ == '__main__':
    main()
