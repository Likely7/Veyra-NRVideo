"""One police index with independent reference variants and stable public IDs."""
from collections import Counter
from dataclasses import replace
from functools import lru_cache

from .fingerprint import Evidence, Match
from .target_fingerprint import TargetLibrary

IDENTITY = 'police-unified-source-variants-v1'


class _ReferenceVotes:
    def __init__(self, votes, selected):
        self.votes, self.selected = votes, selected

    def __bool__(self):
        return bool(self.votes)

    def get(self, pair, default=()):
        n, offset = pair
        return self.votes.get((self.selected.get(n, n), offset), default)


class UnifiedTargetLibrary(TargetLibrary):
    def __init__(self, path, cfg, references=None, options=None, posting_index=None):
        super().__init__(path, cfg, references, options, posting_index)
        try:
            marker = self.db.execute("SELECT value FROM meta WHERE key='reference_identity'").fetchone()
            if marker != (IDENTITY,):
                raise ValueError('Unified reference identity marker is missing or unsupported')
            self.identities = {}
            for n, source, public, variant in self.db.execute(
                    'SELECT n,source_asset_id,canonical_source_id,variant FROM reference_sources ORDER BY n'):
                if n not in self.tracks or not source or not public or not variant:
                    raise ValueError('Invalid unified reference identity')
                if self.tracks[n][0] != variant+':'+source:
                    raise ValueError('Internal reference ID differs from its source/variant')
                self.identities[n] = (public, variant)
                existing = self.by_id.get(public)
                if existing is not None and self.tracks[existing][0] == public:
                    raise ValueError('Public identity collides with an internal reference ID')
                self.by_id.setdefault(public, n)
            if self.identities.keys() != self.tracks.keys():
                raise ValueError('Unified reference identity coverage differs from tracks')
            self.db.execute('SELECT source_asset_id,canonical_source_id FROM source_aliases LIMIT 0')
            self.db.execute('SELECT variant,source_asset_id,n,canonical_source_id FROM reference_aliases LIMIT 0')
            self._baseline_selected = {}
            self.subtitle_conflicts = {}
        except BaseException:
            self.close()
            raise

    def close(self):
        try:
            super().close()
        finally:
            # Cached bound calls must not retain a closed million-track library.
            UnifiedTargetLibrary.canonical_source.cache_clear()
            UnifiedTargetLibrary.source_aliases_for.cache_clear()
            UnifiedTargetLibrary.cues.cache_clear()

    @lru_cache(maxsize=256)
    def canonical_source(self, audio_id):
        if audio_id in self.by_id:
            return self.identities[self.by_id[audio_id]][0]
        row = self.db.execute('SELECT canonical_source_id FROM source_aliases WHERE source_asset_id=?',
                              (audio_id,)).fetchone()
        if row is None or row[0] not in self.by_id:
            raise KeyError(audio_id)
        return row[0]

    @lru_cache(maxsize=128)
    def source_aliases_for(self, audio_id):
        public = self.canonical_source(audio_id)
        aliases = self.db.execute('SELECT source_asset_id FROM source_aliases WHERE canonical_source_id=? ORDER BY source_asset_id',
                                  (public,)).fetchall()
        return tuple(dict.fromkeys((public, *(row[0] for row in aliases))))

    def _public_match(self, match, baseline=False):
        if match is None:
            return None
        internal = match.reference_id or match.audio_id
        if internal in self.by_id:
            n = self.by_id[internal]
        else:
            n = self.by_id[self.canonical_source(internal)]
        if baseline:
            n = self._baseline_selected.get(n, n)
        public, variant = self.identities[n]
        return replace(match, audio_id=public, reference_id=self.tracks[n][0], variant=variant)

    def _public_evidence(self, evidence, baseline=False):
        return replace(evidence, discovery=self._public_match(evidence.discovery, baseline),
                       continuation=self._public_match(evidence.continuation, baseline))

    def _limit_candidates(self, ranked):
        # candidate_limit counts independent public sources, not their variants.
        chosen = set()
        for row in ranked:
            public = self.identities[row['n']][0]
            if public not in chosen and len(chosen) < self.options.candidate_limit:
                chosen.add(public)
        return [row for row in ranked if self.identities[row['n']][0] in chosen]

    def _verify(self, candidates, y, end):
        verified = []
        for row in candidates:
            internal = self.tracks[row['n']][0]
            public, variant = self.identities[row['n']]
            self.last_diagnostics['candidates'].append(dict(audio_id=public, reference_id=internal,
                variant=variant, count=row['count'], score=row['score'], position=row['position']))
            reference = self.references(internal) if self.references else None
            if reference is None:
                continue
            result = self.verifier(y, reference, row['position'])
            if result and (not result['short_reference'] or row['count'] >= self.cfg.min_votes):
                if row.get('early_retry'):
                    # For this one-shot retry, no old hashes are fresh votes.
                    # Require two independent PCM regions on this exact view.
                    from .target_fingerprint import short_pair
                    pair=short_pair(self.verifier,y,reference,row['position'],result['position'],
                                    new_seconds=row['seed_age'])
                    if not pair or pair['evidence_age']>self.cfg.fresh:
                        continue
                    result=dict(result,early_split=pair)
                verified.append((row, result))
        verified.sort(key=lambda pair: (pair[0]['score'], pair[0]['count'], pair[1]['correlation']), reverse=True)
        grouped = []
        for row, result in verified:
            public = self.identities[row['n']][0]
            if any(self.identities[other['n']][0] == public
                   and abs(result['position']-other_result['position']) <= self.cfg.track_error
                   for other, other_result in grouped):
                continue  # take one complete variant; never add evidence across versions
            grouped.append((row, result))
        self.last_diagnostics['verified_source_positions'] = len(grouped)
        if not grouped:
            return None
        best, result = grouped[0]
        runner = grouped[1][0] if len(grouped) > 1 else None
        if runner and best['score'] < self.cfg.margin*runner['score']:
            self.last_diagnostics['ambiguous'] = True
            return None
        internal, _, length = self.tracks[best['n']]
        self.last_diagnostics['verification'] = result
        self.last_diagnostics['fingerprint_position'] = best['position']
        self.last_diagnostics['accepted_hits'] = best['hits']
        # A deferred check can finish just after the last sample. Keep the
        # measured playhead; clamping it would shift the calculated source onset.
        pos=result['position'] if best.get('early_retry') else min(result['position'],length)
        match = Match(internal, pos, end,
                      round(min(1., 2*result['correlation']), 4), 0 if best.get('early_retry') else best['count'],
                      runner['count'] if runner else 0,
                      result['early_split']['evidence_age'] if best.get('early_retry') else best['age'])
        return self._public_match(match)

    def short_pair(self, pcm, match, diag):
        from .target_fingerprint import short_pair
        internal = match.reference_id
        if internal is None or not diag.get('verification', {}).get('short_reference'):
            return None
        # Start the split fit from the original fingerprint position. The
        # full-window fitted lag must not select the held-out alignment.
        return short_pair(self.verifier, pcm, self.references(internal), diag['fingerprint_position'],
                          diag['verification']['position'])

    def _votes(self, query):
        # The inherited continuation/switch pass still queries the ONE global
        # index. Elect one independent variant per source before its margins;
        # adjacent offsets/hits always come from that same variant.
        votes, scores = super()._votes(query)
        selected = {}
        ranked = list(scores.most_common())
        for (n, _), count in ranked:
            public = self.identities[n][0]
            selected.setdefault(public, n)
        representatives = {public: self.by_id[public] for public in selected}
        self._baseline_selected = {representatives[public]: n for public, n in selected.items()}
        filtered_scores = Counter()
        for (n, offset), count in ranked:
            public = self.identities[n][0]
            if selected.get(public) == n:
                filtered_scores[representatives[public], offset] = count
        return _ReferenceVotes(votes, self._baseline_selected), filtered_scores

    def _probe(self, *args, **kwargs):
        return self._public_evidence(super()._probe(*args, **kwargs), baseline=True)

    def _baseline_evidence(self, *args, **kwargs):
        return self._public_evidence(super()._baseline_evidence(*args, **kwargs), baseline=True)

    def _verify_position(self, n, y, center):
        return super()._verify_position(self._baseline_selected.get(n, n), y, center)

    def verify_candidate(self, y, end, candidate, view='mid'):
        public = self.canonical_source(candidate.audio_id)
        internal = candidate.reference_id
        if internal is None:
            internal = self.tracks[self.by_id[public]][0]
        if internal not in self.by_id or self.identities[self.by_id[internal]][0] != public:
            raise ValueError('Pending candidate reference differs from its public source')
        seed = replace(candidate, audio_id=internal, reference_id=None, variant=None)
        evidence = self._public_evidence(super().verify_candidate(y, end, seed, view))
        if evidence.discovery is not None:
            self.view_hint = (evidence.query_view, evidence.discovery)
        return evidence

    @lru_cache(maxsize=128)
    def cues(self, audio_id):
        aliases = self.source_aliases_for(audio_id)
        subtitles = getattr(self, 'subtitle_db', None)
        def read(aid):
            if subtitles is not None:
                return subtitles.execute('SELECT a,b,src,zh,speaker FROM subtitle_cue WHERE audio_id=? ORDER BY a',
                                         (aid,)).fetchall()
            rows = []
            for n, in self.db.execute('SELECT n FROM reference_sources WHERE canonical_source_id=? ORDER BY n',
                                      (aliases[0],)):
                rows = self.db.execute('SELECT a,b,src,zh,speaker FROM cue WHERE n=? ORDER BY a', (n,)).fetchall()
                if rows:
                    break
            return rows
        if subtitles is not None and subtitles.execute(
                "SELECT 1 FROM sqlite_master WHERE name='subtitle_sources' AND type='table'").fetchone():
            preferred = subtitles.execute('SELECT source_asset_id FROM subtitle_sources WHERE canonical_source_id=?',
                                           (aliases[0],)).fetchone()
            if preferred is not None:
                if preferred[0] not in aliases:
                    raise ValueError('Preferred subtitle source differs from the public alias group')
                rows = read(preferred[0])
                if not rows:
                    raise ValueError('Preferred subtitle source has no cues')
                return rows
        canonical = read(aliases[0])
        if canonical:
            return canonical
        alternatives = [rows for aid in aliases[1:] if (rows := read(aid))]
        if not alternatives:
            return []
        if any(rows != alternatives[0] for rows in alternatives[1:]):
            self.subtitle_conflicts[aliases[0]] = aliases
            return []
        return alternatives[0]
