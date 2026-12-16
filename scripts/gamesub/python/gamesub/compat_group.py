"""Opt-in shared discovery over the complete existing police candidate indexes.

Only nominations leave this provider. DCT/spectral validation, independent-view
conflict checks, switch guards and Tracker confirmation remain in the verifier.
"""
from collections import Counter, OrderedDict, defaultdict
import numpy as np
from .unified_fingerprint import UnifiedTargetLibrary, _ReferenceVotes
import hashlib
import os
import sqlite3
import threading
import time

from .compact_postings import CompactPostings, _Scores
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


class _UnifiedTracks(_Tracks):
    def __init__(self, path, signature):
        super().__init__(path, signature)
        from .unified_fingerprint import IDENTITY
        if self.db.execute("SELECT value FROM meta WHERE key='reference_identity'").fetchone() != (IDENTITY,):
            self.close()
            raise ValueError('Grouped unified identity differs')
        self.identity_cache = OrderedDict()
        # Only true source variants need an alternate representative. Every
        # ordinary reference maps to itself; vote grouping needs no text/ID reads.
        self.representatives = np.arange(self.maximum+1, dtype=np.uint32)
        for n, representative in self.db.execute('SELECT r.n,g.first_n FROM reference_sources AS r JOIN (SELECT canonical_source_id,min(n) AS first_n FROM reference_sources GROUP BY canonical_source_id HAVING count(*)>1) AS g ON r.canonical_source_id=g.canonical_source_id'):
            self.representatives[n] = representative

    def identity(self, n):
        if n not in self.identity_cache:
            row = self.db.execute('SELECT canonical_source_id,variant FROM reference_sources WHERE n=?', (n,)).fetchone()
            if row is None:
                raise KeyError(n)
            self.identity_cache[n] = row
            if len(self.identity_cache) > 8192:
                self.identity_cache.popitem(last=False)
        self.identity_cache.move_to_end(n)
        return self.identity_cache[n]

    def number(self, audio_id):
        if audio_id in self.ids:
            return self.ids[audio_id]
        row = self.db.execute('SELECT n FROM tracks WHERE id=?', (audio_id,)).fetchone()
        if row is None:
            row = self.db.execute('SELECT n FROM reference_sources WHERE canonical_source_id=? ORDER BY n LIMIT 1', (audio_id,)).fetchone()
        if row is None:
            raise KeyError(audio_id)
        self[row[0]]
        return row[0]


class _Identities:
    def __init__(self, tracks):
        self.tracks = tracks

    def __getitem__(self, n):
        return self.tracks.identity(n)


class _Selections:
    def __init__(self, values):
        self.values = values

    def get(self, n, default=None):
        value = int(self.values[n]) if 0 <= n < len(self.values) else 0
        return value or default

    def __len__(self):
        return int(np.count_nonzero(self.values))

    def items(self):
        return ((int(n), int(self.values[n])) for n in np.flatnonzero(self.values))


class _UnifiedCandidateLibrary(UnifiedTargetLibrary):
    def track_duration(self, n):
        return self.tracks[n][2]

    def _votes(self, query):
        votes, scores = TargetLibrary._votes(self, query)
        if not votes:
            self._baseline_selected = {}
            return _ReferenceVotes(votes, {}), scores
        if not isinstance(scores, _Scores):
            return self._counter_votes(votes, scores)
        # Preserve the original lazy score buckets. Elect variants in arrays
        # instead of materializing every noise position as Python tuples.
        representatives = self.tracks.representatives
        ns = scores.keys >> 32
        groups = representatives[ns]
        maximum = np.zeros(len(representatives), dtype=scores.counts.dtype)
        np.maximum.at(maximum, groups, scores.counts)
        first = np.full(len(representatives), np.iinfo(scores.first.dtype).max, dtype=scores.first.dtype)
        best = scores.counts == maximum[groups]
        np.minimum.at(first, groups[best], scores.first[best])
        elected = best & (scores.first == first[groups])
        selected = np.zeros(len(representatives), dtype=np.uint32)
        selected[groups[elected]] = ns[elected]
        self._baseline_selected = _Selections(selected)
        keep = ns == selected[groups]
        keys = (groups[keep].astype(np.int64) << 32) + (scores.keys[keep] & ((1 << 32)-1))
        order = np.argsort(keys, kind='stable')
        filtered = _Scores(keys[order], scores.counts[keep][order], scores.first[keep][order])
        return _ReferenceVotes(votes, self._baseline_selected), filtered

    def _counter_votes(self, votes, scores):
        ranked = list(scores.most_common())
        representatives = self.tracks.representatives
        selected = {}
        for (n, _), count in ranked:
            selected.setdefault(int(representatives[n]), n)
        self._baseline_selected = selected
        filtered = Counter()
        for (n, offset), count in ranked:
            representative = int(representatives[n])
            if selected[representative] == n:
                filtered[representative, offset] = count
        return _ReferenceVotes(votes, selected), filtered


class _TrackNumbers:
    def __init__(self, tracks):
        self.tracks = tracks

    def __getitem__(self, audio_id):
        return self.tracks.number(audio_id)

    def __contains__(self, audio_id):
        try:
            self.tracks.number(audio_id)
        except (KeyError, ValueError):
            return False
        return True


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
        police = [r for r in resources if getattr(r, 'backend', None) in ('police_target', 'police_unified')]
        if not police or len({r.id for r in police}) != len(police):
            raise ValueError('Grouped legacy discovery requires distinct police resources')
        self.phase = phase
        self.early_sequence = os.environ.get('GAMESUB_POLICE_SEQUENCE', '2') in ('1', '2')
        self.fast_scan = phase == 'fast' and os.environ.get('GAMESUB_POLICE_FAST_SCAN', '1') == '1'
        # A short voice masked by another speaker can have only one useful
        # retrieval window. Sample rescue at the configured police cadence.
        self.minimum_interval = min(r.config.interval for r in police) if phase == 'rescue' else 0.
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
                unified = resource.backend == 'police_unified'
                index = CompactPostings(resource.index, resource.database, resource.config,
                                        track_path=resource.track_index if unified else None,
                                        candidate_only=True)
                tracks = (_UnifiedTracks if unified else _Tracks)(resource.database, resource.config.signature())
                try:
                    # Use the actual legacy candidate filters without constructing
                    # a second DCT, subtitle or police-metadata owner.
                    if unified:
                        from .unified_fingerprint import UnifiedTargetLibrary
                        lib = _UnifiedCandidateLibrary.__new__(_UnifiedCandidateLibrary)
                        lib.db, lib.identities = tracks.db, _Identities(tracks)
                        lib._baseline_selected = {}
                        lib.track_postings = index.track_postings
                    else:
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
        if not any((lib.identities[row['n']][0] != audio_id if hasattr(lib, 'identities') else row['n'] != current)
                   or abs(row['position']-projected) >= lib.cfg.jump for row in rows):
            return None
        # Reuse the exact existing two-phase raw hashes. A candidate/DCT score
        # alone never grants permission to displace an active source anchor.
        def raw_hashes(pcm):
            raw = extractor.raw
            key = ('target-extraction', type(raw).__qualname__, raw.rate,
                   raw.an.density, raw.mode,
                   hashlib.blake2b(pcm.tobytes(), digest_size=16).digest())
            return window.once(key, lambda: raw(pcm))
        if hasattr(lib, 'identities'):
            return lib._probe(samples, window.end, (audio_id, projected), elapsed, raw_hashes)
        return Library._probe(lib, samples, window.end, (audio_id, projected), elapsed, raw_hashes)

    def propose(self, group, window, resources):
        # Callers outside the live scheduler still consume a single result.
        result = {}
        for batch in self.propose_batches(group, window, resources):
            for name, rows in batch.items():
                result[name] = result.get(name, ()) + rows
        return result

    def propose_batches(self, group, window, resources):
        if group != 'police':
            return
        with self.lock:
            if self.closed:
                raise RuntimeError('Grouped legacy discovery is closed')
            wanted = {r.id: r for r in resources if r.id in self.complete_resources}
            if any(resource != self.by_id[name] for name, resource in wanted.items()):
                raise ValueError('Grouped legacy resources changed without reconfiguration')
            if not wanted:
                return
            # Do not pay cold index loading for a window none of these resources can query.
            active = {name: resource for name, resource in wanted.items()
                      if len(window.samples)/window.rate >= resource.config.warmup}
            if not active:
                return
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
                                rows = (lib._candidates(query, duration, early=self.early_sequence,
                                                        short_rescue=self.early_sequence and self.fast_scan)
                                        if isinstance(lib, _UnifiedCandidateLibrary) else lib._candidates(query, duration))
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
                                rows = (lib._candidates(query, duration, short_rescue=True, early=self.early_sequence)
                                        if getattr(lib, 'track_postings', None) is not None
                                        else lib._candidates(query, duration))
                                candidate_calls += 1
                                if rows:
                                    if (name, view) not in guards:
                                        guard = self._switch_guard(lib, samples, extractor, window, expected.get(name), rows)
                                        if guard is not None:
                                            guards[name, view] = guard
                                    output[name].append(self._proposal(lib, view, rows, guards.get((name, view))))
                    # A confirmed voice can hide another voice's peaks. Only
                    # the slower rescue owner opens a bounded template reader;
                    # residual hashes nominate, while original PCM confirms.
                    if self.phase in ('rescue','all'):
                        # Deliver ordinary candidates before suppression. The worker
                        # checks the generation again before resuming this generator.
                        ready = {name: tuple(output[name]) for name, _ in members if output[name]}
                        if ready:
                            yield ready
                            for name in ready:
                                output[name].clear()
                        for name, lib in members:
                            output[name].extend(self._residual(name, lib, window, extractor, pcm))
                finally:
                    extractor.query_cache = None
            self.last_diagnostics = dict(phase=self.phase, feature_views=feature_views,
                candidate_calls=candidate_calls, switch_guard_calls=len(guards), work_ms=(time.perf_counter()-started)*1000,
                loaded_track_rows={name: len(lib.tracks.cache) for name, lib in self.libraries.items()})
            yield {name: tuple(proposals) for name, proposals in output.items()}

    def residual(self, window, resources):
        """The rescue child runs this only after delivering its ordinary proposals."""
        output = {}
        with self.lock:
            for r in resources:
                lib = self.libraries[r.id]
                pcm = window.pcm(lib.cfg, multichannel=True)
                extractor = self._extractor(lib.cfg, lib.options)
                rows = self._residual(r.id, lib, window, extractor, pcm)
                if rows:
                    output[r.id] = tuple(rows)
        return output

    def _residual(self, name, lib, window, extractor, pcm):
        sources = getattr(window, 'police_sources', {}).get(name, ())
        resource = self.by_id[name]
        if len(sources) != 1 or resource.templates is None:
            return ()
        if not hasattr(lib, 'references'):
            from .waveform_templates import TemplateReferences
            from .target_fingerprint import WaveformVerifier
            lib.references = TemplateReferences(lib.tracks.db, resource.templates, lib.cfg.rate)
            lib.verifier = WaveformVerifier(lib.cfg.rate, lib.options)
        lib.raw, lib.target = extractor.raw, extractor.target
        lib.early_sequence = self.early_sequence and isinstance(lib, _UnifiedCandidateLibrary)
        from .police_residual import proposals
        return proposals(lib, pcm, window.end, sources, window.channel_mask)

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
                    if hasattr(lib,'references'):lib.references.close()
                    lib.tracks.close()
                self.libraries.clear()
                self.extractors.clear()
