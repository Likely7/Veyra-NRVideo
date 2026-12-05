"""Opt-in shared discovery over the complete existing police candidate indexes.

Only nominations leave this provider. DCT/spectral validation, independent-view
conflict checks, switch guards and Tracker confirmation remain in the verifier.
"""
from collections import OrderedDict, defaultdict
import hashlib
import os
import sqlite3
import threading
import time

from .compact_postings import CompactPostings
from .fingerprint import HOP, Library, audio_views
from . import native_compat
from .police_fingerprint import fast_analyzer
from .priority_verify import CandidateProposal
from .target_fingerprint import TargetExtractor, TargetLibrary, TargetOptions


class _Tracks:
    """Bounded, lazy ID/duration lookup; no second million-track Python catalog."""
    def __init__(self, path, signature):
        # All access, including cross-thread shutdown, is serialized by the provider.
        self.db = sqlite3.connect(path.resolve().as_uri()+'?mode=ro', uri=True,
                                  check_same_thread=False)
        self.db.execute('PRAGMA cache_size=-2048')
        if self.db.execute("SELECT value FROM meta WHERE key='fingerprint'").fetchone() != (signature,):
            self.db.close()
            raise ValueError('Grouped police fingerprint parameters differ')
        self.cache = OrderedDict()
        self.ids = {}
        self.maximum, = self.db.execute('SELECT coalesce(max(n),0) FROM tracks').fetchone()

    def __getitem__(self, n):
        if n in self.cache:
            self.cache.move_to_end(n)
            return self.cache[n]
        row = self.db.execute('SELECT id,duration FROM tracks WHERE n=?', (n,)).fetchone()
        if row is None:
            raise ValueError(f'Grouped police index refers to unknown track {n}')
        result = row[0], '', row[1]
        self.cache[n] = result
        self.ids[row[0]] = n
        if len(self.cache) > 8192:
            _, removed = self.cache.popitem(last=False)
            self.ids.pop(removed[0], None)
        return result

    def number(self, audio_id):
        if audio_id in self.ids:
            return self.ids[audio_id]
        row = self.db.execute('SELECT n FROM tracks WHERE id=?', (audio_id,)).fetchone()
        if row is None:
            raise ValueError('Grouped police anchor is outside its resource')
        self[row[0]]
        return row[0]

    def close(self):
        self.db.close()
        self.cache.clear()
        self.ids.clear()


class _TrackNumbers:
    def __init__(self, tracks):
        self.tracks = tracks

    def __getitem__(self, audio_id):
        return self.tracks.number(audio_id)


class LegacyPoliceProvider:
    """Three bound legacy indexes, one extraction per actual PCM/rule/view.

    Construction does not open SQLite or map arrays. The background discovery
    owner calls propose; reset/close are serialized even during shutdown. There
    is no time-budget truncation: a returned empty result has completed the full
    configured search. A failure raises and leaves fallback policy to the caller.
    """
    def __init__(self, resources, *, phase='fast'):
        if phase not in ('fast', 'rescue', 'all'):
            raise ValueError('Unknown grouped legacy discovery phase')
        police = [r for r in resources if getattr(r, 'backend', '') == 'police_target']
        if not police or len({r.id for r in police}) != len(police):
            raise ValueError('Grouped legacy discovery requires distinct police resources')
        self.phase = phase
        self.fast_scan = phase == 'fast' and os.environ.get('GAMESUB_POLICE_FAST_SCAN', '1') == '1'
        self.minimum_interval = .75 if phase == 'rescue' else 0.
        self.by_id = {r.id: r for r in police}
        self.resources = self.complete_resources = frozenset(self.by_id)
        self.lock = threading.RLock()
        self.libraries = {}
        self.extractors = {}
        self.closed = False
        self.last_diagnostics = {}
        # Each lane gets its own owner, lock, SQLite connections and mapped views.
        # The scheduler closes/resets each lane on its own discovery worker.
        self.rescue_provider = LegacyPoliceProvider(police, phase='rescue') if phase == 'fast' else None

    def _open(self):
        if self.libraries:
            return
        if native_compat._load_library() is None:
            raise native_compat.NativeCompatError('Grouped legacy discovery requires gamesub_compat')
        opened = {}
        try:
            for name, resource in self.by_id.items():
                index = CompactPostings(resource.index, resource.database, resource.config,
                                        candidate_only=True)
                tracks = _Tracks(resource.database, resource.config.signature())
                try:
                    # Use the actual legacy candidate filters without constructing
                    # a second DCT, subtitle or police-metadata owner.
                    lib = TargetLibrary.__new__(TargetLibrary)
                    lib.cfg, lib.options = resource.config, TargetOptions()
                    lib.posting_index, lib.tracks = index, tracks
                    lib.by_id = _TrackNumbers(tracks)
                    lib.track_slots = tracks.maximum + 1
                    lib.postings, lib.posting_rows = OrderedDict(), 0
                    lib.last_diagnostics = dict(cache_hits=0, sqlite_reads=0)
                    opened[name] = lib
                except BaseException:
                    tracks.close()
                    raise
            self.libraries = opened
        except BaseException:
            for lib in opened.values():
                lib.tracks.close()
            raise

    @staticmethod
    def _feature_key(cfg, options):
        return cfg.rate, cfg.density, cfg.window, cfg.overlap_density, options.extraction

    def _extractor(self, cfg, options):
        key = self._feature_key(cfg, options)
        if key not in self.extractors:
            lib = TargetLibrary.__new__(TargetLibrary)
            lib.cfg = cfg
            lib.raw = TargetExtractor(cfg.rate, cfg.density, 'raw')
            lib.target = TargetExtractor(cfg.rate, cfg.density, options.extraction)
            lib.overlap_an = (fast_analyzer(cfg.overlap_density)
                              if cfg.overlap_density > cfg.density else None)
            self.extractors[key] = lib
        return self.extractors[key]

    @staticmethod
    def _proposal(lib, view, rows, switch_evidence=None):
        values = tuple(dict(audio_id=lib.tracks[row['n']][0], count=row['count'],
            score=row['score'], position=row['position'], age=row['age'], hits=row['hits'])
            for row in rows)
        return CandidateProposal(view, values, switch_evidence=switch_evidence)

    @staticmethod
    def _switch_guard(lib, samples, extractor, window, expected, rows):
        if expected is None:
            return None
        audio_id, projected, elapsed = expected
        current = lib.by_id[audio_id]
        if not any(row['n'] != current or abs(row['position']-projected) >= lib.cfg.jump for row in rows):
            return None
        # Reuse the exact existing two-phase raw hashes. A candidate/DCT score
        # alone never grants permission to displace an active source anchor.
        def raw_hashes(pcm):
            raw = extractor.raw
            key = ('target-extraction', type(raw).__qualname__, raw.rate,
                   raw.an.density, raw.mode,
                   hashlib.blake2b(pcm.tobytes(), digest_size=16).digest())
            return window.once(key, lambda: raw(pcm))
        return Library._probe(lib, samples, window.end, (audio_id, projected), elapsed, raw_hashes)

    def propose(self, group, window, resources):
        if group != 'police':
            return {}
        with self.lock:
            if self.closed:
                raise RuntimeError('Grouped legacy discovery is closed')
            wanted = {r.id: r for r in resources if r.id in self.complete_resources}
            if any(resource != self.by_id[name] for name, resource in wanted.items()):
                raise ValueError('Grouped legacy resources changed without reconfiguration')
            if not wanted:
                return {}
            # Do not pay cold index loading for a window none of these resources can query.
            active = {name: resource for name, resource in wanted.items()
                      if len(window.samples)/window.rate >= resource.config.warmup}
            if not active:
                return {}
            started = time.perf_counter()
            self._open()
            groups = {}
            for name in active:
                lib = self.libraries[name]
                groups.setdefault(self._feature_key(lib.cfg, lib.options), []).append((name, lib))
            output = {name: [] for name in active}
            feature_views = candidate_calls = 0
            guards = {}
            expected = getattr(window, 'expected', {})
            for members in groups.values():
                first = members[0][1]
                cfg, options = first.cfg, first.options
                extractor = self._extractor(cfg, options)
                extractor.query_cache = window
                try:
                    pcm = window.pcm(cfg, multichannel=True)
                    duration = len(pcm)/cfg.rate
                    # Mid and unique original channels remain distinct. Counts
                    # from different views never pool into one proposal.
                    for view, samples in audio_views(pcm, window.channel_mask):
                        feature_views += 1
                        query = defaultdict(set)
                        shifts=((0,HOP//2,HOP//4,3*HOP//4) if self.fast_scan else (0,HOP//2))
                        extractor._add(query, samples, extractor.raw, shifts)
                        if self.phase in ('fast', 'all'):
                            for name, lib in members:
                                rows = lib._candidates(query, duration)
                                candidate_calls += 1
                                if rows:
                                    if (name, view) not in guards:
                                        guard = self._switch_guard(lib, samples, extractor, window, expected.get(name), rows)
                                        if guard is not None:
                                            guards[name, view] = guard
                                    output[name].append(self._proposal(lib, view, rows, guards.get((name, view))))
                        # Rescue has an independent latest-only worker. The fast
                        # lane never waits for whitening, extra phases or density.
                        if self.phase in ('rescue', 'all') and (options.extra_phases or options.extraction != 'raw'):
                            if options.extra_phases:
                                extractor._add(query, samples, extractor.raw, (HOP//4, 3*HOP//4))
                            if options.extraction != 'raw':
                                extractor._add(query, samples, extractor.target, (0, HOP//2))
                            if extractor.overlap_an is not None and options.extraction != 'adaptive':
                                extractor._add(query, samples,
                                    lambda y: extractor._hashes(y, extractor.overlap_an), (0, HOP//2))
                            for name, lib in members:
                                rows = lib._candidates(query, duration)
                                candidate_calls += 1
                                if rows:
                                    if (name, view) not in guards:
                                        guard = self._switch_guard(lib, samples, extractor, window, expected.get(name), rows)
                                        if guard is not None:
                                            guards[name, view] = guard
                                    output[name].append(self._proposal(lib, view, rows, guards.get((name, view))))
                finally:
                    extractor.query_cache = None
            self.last_diagnostics = dict(phase=self.phase, feature_views=feature_views,
                candidate_calls=candidate_calls, switch_guard_calls=len(guards), work_ms=(time.perf_counter()-started)*1000,
                loaded_track_rows={name: len(lib.tracks.cache) for name, lib in self.libraries.items()})
            return {name: tuple(proposals) for name, proposals in output.items()}

    def reset(self):
        with self.lock:
            self.last_diagnostics = {}
            # No acoustic or candidate evidence is retained between windows.
            # Immutable arrays and the bounded ID/duration cache can stay open.

    def close(self):
        with self.lock:
            if not self.closed:
                self.closed = True
                for lib in self.libraries.values():
                    lib.tracks.close()
                self.libraries.clear()
                self.extractors.clear()
