"""Bounded candidate proposals; acceptance remains with the existing verifier."""
from dataclasses import dataclass
import math
import threading

from .fingerprint import Evidence, HOP, audio_views


@dataclass(frozen=True)
class CandidateProposal:
    """Rows contain real current-window count/score/position/age and audio_id.

    `hits` may be empty for a different fingerprint representation. It never
    grants switch permission. Only an independently supplied original Evidence
    can preserve the old full-library switch guards.
    """
    view: str
    rows: tuple
    switch_evidence: Evidence | None = None


class DiscoveryWorker:
    """One provider owner; slow discovery never owns the PCM verification queue."""
    def __init__(self, provider, source='primary'):
        self.provider = provider
        self.source = source
        self.minimum_interval = getattr(provider, 'minimum_interval', 0.)
        self.last_submitted = None
        self.cv = threading.Condition()
        self.pending = None
        self.generation = 0
        self.reset_pending = False
        self.closed = False
        self.error = ''
        self.processed = self.replaced = self.stale = 0
        self.thread = threading.Thread(target=self._run, name='GameSub-group-discovery', daemon=True)
        self.thread.start()

    def submit(self, window, groups):
        with self.cv:
            if self.closed or self.error:
                return
            if self.source == 'rescue' and self.minimum_interval > 0:
                # An earlier NPC/music warmup must not consume a police rescue
                # slot before the first police window can actually be searched.
                seconds = len(window.samples)/window.rate
                if not any(c.resource.id in self.provider.complete_resources
                           and seconds >= c.resource.config.warmup
                           for c in groups.get('police', ())):
                    return
            if self.last_submitted is not None and window.end-self.last_submitted < self.minimum_interval-1e-5:
                return
            self.last_submitted = window.end
            if self.pending is not None:
                self.replaced += 1
            targets = {group: tuple((channel, channel.generation) for channel in channels)
                       for group, channels in groups.items() if channels}
            self.pending = self.generation, window, targets
            self.cv.notify()

    def reset(self):
        with self.cv:
            self.generation += 1
            self.pending = None
            self.last_submitted = None
            self.reset_pending = True
            self.cv.notify()

    def _run(self):
        try:
            while True:
                with self.cv:
                    self.cv.wait_for(lambda: self.closed or self.reset_pending or self.pending is not None)
                    if self.closed:
                        return
                    reset = self.reset_pending
                    self.reset_pending = False
                    job, self.pending = self.pending, None
                if reset:
                    self.provider.reset()
                if job is None:
                    continue
                current, window, groups = job
                for group, targets in groups.items():
                    resources = tuple(c.resource for c, _ in targets)
                    stream = getattr(self.provider, 'propose_batches', None) if self.source == 'rescue' else None
                    batches = (stream(group, window, resources) if stream else
                               (self.provider.propose(group, window, resources),))
                    try:
                        for values in batches:
                            if not isinstance(values, dict) or not set(values).issubset({r.id for r in resources}):
                                raise ValueError('candidate provider returned resources outside its recognition group')
                            with self.cv:
                                if self.closed or current != self.generation:
                                    self.stale += 1
                                    break
                            for channel, generation in targets:
                                submit = getattr(channel, 'submit_proposals', None)
                                if submit is None or channel.resource.id not in values:
                                    continue
                                rows = values[channel.resource.id]
                                if rows or not stream:
                                    submit(window, rows, generation, source=self.source)
                            with self.cv:
                                if self.closed or current != self.generation:
                                    break
                            # Fast verification can confirm the first speaker during
                            # enhancement. Use that alignment now, before residual work.
                            if stream and group == 'police' and hasattr(window, 'police_sources'):
                                for channel, generation in targets:
                                    if channel.generation == generation and hasattr(channel, 'source_snapshots'):
                                        sources = channel.source_snapshots(window.end)
                                        window.police_sources[channel.resource.id] = sources
                    finally:
                        if stream:
                            batches.close()
                self.processed += 1
        except BaseException as exc:
            with self.cv:
                self.error = f'{type(exc).__name__}: {exc}'
                self.pending = None
        finally:
            try:
                self.provider.close()
            except BaseException as exc:
                with self.cv:
                    self.error = (self.error+'; ' if self.error else '')+f'close: {type(exc).__name__}: {exc}'

    def close(self, wait=True):
        with self.cv:
            self.closed = True
            self.generation += 1
            self.pending = None
            self.cv.notify()
        if wait:
            self.thread.join(timeout=2)


def _rows(lib, proposals):
    output = []
    for item in proposals:
        if not isinstance(item, dict):
            raise ValueError('candidate row must be an object')
        aid = item.get('audio_id')
        if aid not in lib.by_id:
            raise ValueError(f'candidate audio_id is outside its resource: {aid!r}')
        count = item.get('count')
        if type(count) is not int or count < 0:
            raise ValueError('candidate count must be a real nonnegative distinct-hash count')
        row = dict(item, n=lib.by_id[aid], hits=item.get('hits', ()))
        for key in ('score', 'position', 'age'):
            value = row.get(key)
            if not isinstance(value, (int, float)) or not math.isfinite(value) or value < 0:
                raise ValueError(f'invalid candidate {key}')
        if (row['count'] >= lib.options.candidate_votes and row['age'] <= lib.cfg.fresh
                and row['position'] <= lib.tracks[row['n']][2]+.12):
            output.append(row)
    unique = []
    for row in sorted(output, key=lambda row: (row['score'], row['count']), reverse=True):
        if not any(old['n'] == row['n'] and abs(old['position']-row['position']) <= 4*HOP/lib.cfg.rate
                   for old in unique):
            unique.append(row)
    return lib._limit_candidates(unique)


def _switch_guard(proposals, match, end, error, view):
    return next((p.switch_evidence for p in proposals if p.view == view and p.switch_evidence is not None
        and p.switch_evidence.discovery is not None
        and p.switch_evidence.discovery.audio_id == match.audio_id
        and p.switch_evidence.discovery.capture_timestamp == end
        and abs(p.switch_evidence.discovery.offset_seconds-match.offset_seconds) < error), None)


def verify_proposals(lib, tracker, y, end, proposals, *, allow_pending=True):
    """One Evidence per original PCM timestamp, regardless of view count."""
    views = dict(audio_views(y, getattr(lib, 'audio_channel_mask', 0)))
    grouped = {}
    for proposal in proposals:
        if not isinstance(proposal, CandidateProposal) or proposal.view not in views:
            raise ValueError('candidate proposal has an invalid audio view')
        grouped.setdefault(proposal.view, []).append(proposal)
    pending = tracker.pending(end) if allow_pending else None
    expected = tracker.expected(end)
    if allow_pending and pending is None and expected is not None:
        old = tracker.line.match
        if old is not None and (not proposals or any(
                (lib.canonical_source(row['audio_id']) if hasattr(lib, 'canonical_source')
                 else row.get('audio_id')) == old.audio_id for p in proposals for row in p.rows)):
            pending = old
    if pending is not None:
        evidence = lib.verify_candidate(y, end, pending, tracker.candidate_view or 'mid')
        if evidence.discovery is not None:
            # A directed check may confirm only its own ID on this exact window.
            if (evidence.discovery.audio_id != pending.audio_id
                    or evidence.discovery.capture_timestamp != end
                    or not evidence.candidate_verified):
                raise ValueError('candidate verifier returned unrelated evidence')
            if expected is not None and (evidence.discovery.audio_id != expected[0]
                    or abs(evidence.discovery.offset_seconds-expected[1]) >= lib.cfg.jump):
                guard = _switch_guard(proposals, evidence.discovery, end, lib.cfg.track_error, evidence.query_view)
                return Evidence(evidence.discovery, guard.continuation if guard else None,
                    can_switch=bool(guard and guard.can_switch and evidence.can_lock),
                    can_confirm_switch=bool(guard and guard.can_confirm_switch and evidence.can_lock),
                    can_lock=evidence.can_lock, query_view=evidence.query_view, candidate_verified=True)
            return evidence
    # A pre-DCT nomination is not tracker evidence. Recheck it once when
    # enough real PCM exists, together with candidates at the new timestamp.
    due = {}
    early = [x for x in tracker.early if x[1]>=end]
    for at,expires,stamp,view,row in early:
        if at<=end and view in views:
            elapsed=end-stamp
            due.setdefault(view,[]).append(dict(row, position=row['position']+elapsed,
                seed_age=elapsed, hits=(), early_retry=True))
    early=[x for x in early if x[0]>end]
    tracker.early=tuple(early)
    found = []
    for view in dict.fromkeys((*grouped,*due)):
        items=grouped.get(view,[])
        rows = _rows(lib, [row for p in items for row in p.rows])
        if hasattr(lib,'short_pair'):
            opt=lib.options
            earliest=opt.minimum_overlap+2*opt.tolerance
            # Only near-short references that *can* satisfy normal DCT but
            # physically lack enough samples; a failed full overlap never queues.
            for row in rows:
                length=lib.tracks[row['n']][2]
                wait=earliest-row['position']
                if (earliest<=length<=2. and 0<wait<=lib.candidate_ttl and
                        row['age']+wait<=lib.candidate_ttl):
                    key=(row['n'],view,end-row['position'])
                    if not any(x[3]==view and x[4]['n']==key[0] and
                            abs((x[2]-x[4]['position'])-key[2])<lib.cfg.track_error for x in early):
                        early.append((end+wait,end+lib.candidate_ttl,end,view,dict(row)))
            tracker.early=tuple(sorted(early,key=lambda x:-x[4]['score'])[:3*lib.options.candidate_limit])
        for held in due.get(view,()):
            if not any(r['n']==held['n'] and abs(r['position']-held['position'])<lib.cfg.track_error for r in rows):
                rows.append(held)
        if not rows:
            continue
        # This is the same first-pass DCT check as TargetLibrary discovery.
        # Spectral rescue is confined to an already DCT-verified pending ID.
        lib.last_diagnostics = dict(stage='priority_dct', candidates=[], ambiguous=False)
        match = lib._verify(rows, views[view], end)
        diag = dict(lib.last_diagnostics)
        if match is not None:
            # A faster-than-resource observation must have independent support
            # in its new PCM. Replaying the same old pair at a new end is not
            # a second confirmation. Verified fresh-tail DCT already passed above.
            prior=tracker.pending(end)
            if (prior is not None and prior.audio_id==match.audio_id and
                    0<end-prior.capture_timestamp<lib.cfg.interval-1e-5):
                after=(len(views[view])-(end-prior.capture_timestamp)*lib.cfg.rate)/HOP
                until=len(views[view])/HOP
                ends={t+(h&63) for h,t in diag.get('accepted_hits',()) if after<t+(h&63)<=until}
                if len(ends)<2:
                    continue
            guard = _switch_guard(items, match, end, lib.cfg.track_error, view)
            can_lock = diag.get('verification', {}).get('can_confirm', True)
            continuation = match if expected is not None and match.audio_id == expected[0] and abs(
                match.offset_seconds-expected[1]) < lib.cfg.jump else (guard.continuation if guard else None)
            evidence = Evidence(match, continuation,
                can_switch=bool(guard and guard.can_switch and can_lock),
                can_confirm_switch=bool(guard and guard.can_confirm_switch and can_lock),
                can_lock=can_lock, query_view=view,
                split_pcm_confirmed=bool(diag.get('verification',{}).get('early_split')))
            found.append((evidence, diag))
        elif diag.get('ambiguous'):
            return Evidence(ambiguous=True, query_view=None)
    if not found:
        return Evidence()
    first = found[0][0].discovery
    if any(ev.discovery.audio_id != first.audio_id or abs(
            ev.discovery.offset_seconds-first.offset_seconds) > lib.cfg.track_error for ev, _ in found[1:]):
        return Evidence(ambiguous=True, query_view=None)
    evidence, diag = max(found, key=lambda pair: (
        pair[0].discovery.confidence, pair[0].discovery.matched_hash_count))
    check = getattr(lib, 'short_pair', None)
    if check is not None and diag.get('verification', {}).get('short_reference'):
        pair = check(views[evidence.query_view], evidence.discovery, diag)
        if pair is not None:
            from dataclasses import replace
            evidence = replace(evidence, can_lock=True, split_pcm_confirmed=True)
            diag = dict(diag, split_pcm=pair)
    lib.last_diagnostics = dict(diag, selected_view=evidence.query_view)
    return evidence
