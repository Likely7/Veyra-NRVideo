"""Script-constrained NPC matching and bounded, text-consensus caption bridging."""
from collections import defaultdict
from dataclasses import replace
import math
import time

import numpy as np

from .fingerprint import HOP, Match, audio_view, audio_views
from .live import Display, Engine
from .tracker import Timeline


class ConversationState:
    memory = 12.0
    short_limit = 4.0
    coast = 2.0
    max_candidates = 256

    def __init__(self, catalog):
        self.catalog = catalog
        self.reset()

    def reset(self):
        self.scenes = []
        self.anchor = None
        self.used_bridge = False
        self.suspended = False
        self.prediction = None
        self.serial = 0

    def observe(self, match, possible_ids=None):
        from .conversation import Scene
        catalog = self.catalog
        placements = []
        for aid in possible_ids or [match.audio_id]:
            placements.extend(catalog.clip_placements.get(aid, []) if possible_ids else
                              catalog.placements.get(catalog.clips[aid]['acoustic_id'], []))
        continuing = []
        for scene in self.scenes:
            for tid, pos, role, voice in placements:
                if tid != scene.topic or pos < scene.position:
                    continue
                allowed = scene.voices.get(role)
                if allowed and voice not in allowed:
                    continue
                voices = dict(scene.voices)
                voices[role] = {voice}
                continuing.append(Scene(tid, pos, voices))
        if not continuing:
            continuing = [Scene(tid, pos, {role: {voice}}) for tid, pos, role, voice in placements]
        merged = {}
        for scene in continuing:
            # Equal placements merge ambiguous voice aliases instead of choosing one.
            key = scene.topic, scene.position
            if key not in merged:
                merged[key] = scene
            else:
                for role, voices in scene.voices.items():
                    merged[key].voices.setdefault(role, set()).update(voices)
        self.scenes = list(merged.values()) if len(merged) <= 64 else []
        old = self.anchor
        new_play = (old is None or match.audio_id != old.audio_id or
                    abs(match.capture_timestamp-match.offset_seconds-
                        (old.capture_timestamp-old.offset_seconds)) > self.catalog.lib.cfg.jump)
        if new_play:
            self.used_bridge = False
            self.prediction = None
            self.serial += 1
        self.anchor = match
        self.suspended = False

    def live(self, now):
        return self.anchor is not None and 0 <= now-self.anchor.capture_timestamp <= self.memory

    def choices(self, scene, position):
        slots = self.catalog.topics[scene.topic]
        if position >= len(slots):
            return set()
        slot = slots[position]
        voices = scene.voices.get(slot['role'])
        return {aid for h in slot['contexts'] for aid in self.catalog.contexts[h]
                if not voices or self.catalog.clips[aid]['voice'] in voices}

    def candidates(self, now):
        if not self.live(now):
            return set()
        result = set()
        for scene in self.scenes:
            for index in range(scene.position, scene.position+3):
                result.update(self.choices(scene, index))
        return result if len(result) <= self.max_candidates else set()

    def quiet(self, now):
        self.prediction = None
        if self.anchor:
            duration = self.catalog.lib.tracks[self.catalog.lib.by_id[self.anchor.audio_id]][2]
            expected_end = self.anchor.capture_timestamp-self.anchor.offset_seconds+duration
            if now < expected_end-.15:
                self.suspended = True

    def predict(self, samples, now):
        if not self.live(now) or self.suspended or not self.scenes:
            self.prediction = None
            return None
        if self.prediction:
            start, duration, *_ = self.prediction
            if now < start+duration:
                return self.prediction
            self.prediction = None
            return None
        if self.used_bridge:
            return None
        ids = set()
        for scene in self.scenes:
            slots = self.catalog.topics[scene.topic]
            index = scene.position+1
            # Same-speaker setup contexts may contain several runtime variations;
            # their button/closeout is never guessed from one setup clip ending.
            if index >= len(slots) or slots[index]['role'] == slots[scene.position]['role']:
                return None
            choices = self.choices(scene, index)
            if not choices:
                return None
            ids.update(choices)
        if len(ids) > self.max_candidates:
            return None
        consensus = self.catalog.consensus(ids)
        if consensus is None:
            return None
        aid, duration, cues = consensus
        if max(self.catalog.lib.tracks[self.catalog.lib.by_id[i]][2] for i in ids) > self.short_limit:
            return None
        anchor = self.anchor
        length = self.catalog.lib.tracks[self.catalog.lib.by_id[anchor.audio_id]][2]
        boundary = anchor.capture_timestamp-anchor.offset_seconds+length
        if now < boundary or now-boundary > 4 or now-anchor.capture_timestamp > self.coast+.6:
            return None
        # Use observed post-boundary audio activity, never the offline 0.3 s splice.
        cfg = self.catalog.lib.cfg
        recent_start = max(boundary, now-min(cfg.interval, len(samples)/cfg.rate))
        begin = max(0, round((recent_start-(now-len(samples)/cfg.rate))*cfg.rate))
        step = max(1, round(.02*cfg.rate))
        active = []
        for offset in range(begin, len(samples)-step+1, step):
            block = samples[offset:offset+step]
            db = 20*math.log10(max(1e-5, float(np.sqrt(np.mean(block**2)))))
            active.append((offset, db >= cfg.silence_db))
        onset = next((a for (a, yes), (_, following) in zip(active, active[1:]) if yes and following), None)
        if onset is None:
            return None
        start = now-len(samples)/cfg.rate+onset/cfg.rate
        duration = max(.8, duration)
        cues = tuple((*cue[:1], max(cue[1], duration) if i==len(cues)-1 else cue[1], *cue[2:])
                     for i, cue in enumerate(cues))
        self.used_bridge = True
        self.prediction = (start, duration, cues, aid)
        return self.prediction


class ScopedMatcher:
    def __init__(self, catalog):
        self.catalog = catalog
        self.selected_view = 'mid'

    def match(self, y, end, ids):
        self.selected_view = 'mid'
        lib = self.catalog.lib
        found = []
        for name, samples in audio_views(y, getattr(lib, 'audio_channel_mask', 0)):
            result = self._match_mono(samples, end, ids)
            if result is not None:
                found.append((name, result))
        if not found:
            return None
        first = found[0][1][0]
        for _, (match, _) in found[1:]:
            different = match.audio_id != first.audio_id
            if (abs(match.offset_seconds-first.offset_seconds) > lib.cfg.track_error
                    or (different and self.catalog.consensus([first.audio_id, match.audio_id]) is None)):
                self.selected_view = None
                return None
        name, result = max(found, key=lambda row: (row[1][0].confidence, row[1][0].matched_hash_count))
        self.selected_view = name
        return result

    def _match_mono(self, y, end, ids):
        if not ids:
            return None
        lib, cfg = self.catalog.lib, self.catalog.lib.cfg
        logical = defaultdict(list)
        for aid in ids:
            logical[lib.by_id[self.catalog.clips[aid]['acoustic_id']]].append(aid)
        ns = sorted(logical)
        query = defaultdict(set)
        for shift in (0, HOP//2):
            for t, h in lib.hashes(y[shift:]):
                query[int(h)].add(int(t))
        votes = defaultdict(list)
        sql = 'SELECT n,t FROM fp WHERE h=? AND n IN ('+','.join('?' for _ in ns)+') LIMIT ?'
        for h, times in query.items():
            rows = lib.db.execute(sql, (h, *ns, cfg.max_postings+1)).fetchall()
            if len(rows) > cfg.max_postings:
                continue
            for n, rt in rows:
                for qt in times:
                    votes[n, rt-qt].append((h, qt))
        bins = set((n, d+delta) for n, d in votes for delta in (-1, 0, 1))
        frame = HOP/cfg.rate
        duration = len(y)/cfg.rate
        ranked = []
        for n, d in bins:
            hits = [p for delta in (-1, 0, 1) for p in votes.get((n, d+delta), [])]
            count = len({h for h, _ in hits})
            if count < 4 or (max(t for _, t in hits)-min(t for _, t in hits))*frame < .10:
                continue
            ends = {t+(h & 63) for h, t in hits if (t+(h & 63))*frame >= duration-min(.3, cfg.fresh)}
            pos = d*frame+duration
            if len(ends) < 2 or not 0 <= pos <= lib.tracks[n][2]+.08:
                continue
            ranked.append((count, n, d, max(0., duration-max(ends)*frame), min(pos, lib.tracks[n][2])))
        ranked.sort(reverse=True)
        independent = []
        for row in ranked:
            if not any(row[1] == old[1] and abs(row[2]-old[2]) <= 4 for old in independent):
                independent.append(row)
        if not independent:
            return None
        best = independent[0]
        rivals = [r for r in independent[1:] if best[0] < 1.6*r[0]]
        possible = sorted({aid for r in [best]+rivals for aid in logical[r[1]]})
        if rivals:
            # Equal words can be shown despite unresolved voice identity, but an
            # ambiguous second position in the same recording is not a clock.
            if any(r[1] == best[1] for r in rivals) or self.catalog.consensus(possible) is None:
                return None
        if len(possible)>1 and self.catalog.consensus(possible) is None:
            return None
        aid = logical[best[1]][0]
        return (Match(aid, best[4], end, min(.8, best[0]/18), best[0],
                      independent[1][0] if len(independent)>1 else 0, best[3]), possible)


class ConversationEngine:
    """Engine-compatible interface; only enabled for an explicitly bound NPC catalog."""
    npc_mode = 'completion'

    def __init__(self, lib, display):
        self.lib, self.d = lib, display
        self.actual = Display()
        self.base = Engine(lib, self.actual)
        self.state = ConversationState(lib.conversations)
        self.scoped = ScopedMatcher(lib.conversations)
        self.token = 0
        self.visible = None
        self.anchor_line = Timeline()
        self.statistics = {'context_matches': 0, 'predictions': 0, 'coasts': 0}

    def reset(self):
        self.base.reset()
        self.state.reset()
        self.visible = None
        self.anchor_line = Timeline()
        self.token += 1
        with self.d.lock:
            self.d.line = Timeline()
            self.d.presentation_token = self.token
            self.d.conversation = {'npc_mode': self.npc_mode, 'mode': 'reset'}

    def audible(self, y, end):
        return True

    def admit_match(self, y, end, match):
        return True

    def promote_discovery(self, y, end, discovery, evidence):
        return False

    def caption_deadline(self, line, mode, end):
        return None

    def details(self):
        return {}

    def _actual_line(self, line):
        aid = line.audio_id
        _, self.actual.title, self.actual.duration = self.lib.tracks[self.lib.by_id[aid]]
        self.actual.cues = self.lib.conversations.cues(aid)
        if self.actual.cues and self.actual.duration < .8:
            cues = self.actual.cues
            self.actual.duration = .8
            self.actual.cues = (*cues[:-1], (cues[-1][0], .8, *cues[-1][2:]))
        self.actual.line = line
        self.base.loaded = aid

    def step(self, y, end):
        started = time.perf_counter()
        discovery = self.base.step(y, end)
        cfg, state = self.lib.cfg, self.state
        current_pcm = self.base.query_pcm
        audible = self.audible(current_pcm, end)
        silent = self.actual.level < cfg.silence_db or not audible
        line = self.actual.line
        evidence = self.base.last_evidence
        acoustic = lambda aid: self.lib.conversations.clips[aid]['acoustic_id']
        conflicting = (evidence.ambiguous and evidence.query_view is None) or (state.anchor is not None and discovery is not None and
                       acoustic(discovery.audio_id) not in {acoustic(aid) for aid in state.candidates(end)} and
                       acoustic(discovery.audio_id) != acoustic(state.anchor.audio_id) and evidence.can_switch)
        fresh = line.state == 'LOCKED' and line.match is not None and line.match.capture_timestamp == end
        mode = 'searching'
        accepted = False
        if conflicting:
            state.reset()
        if not audible:
            self.base.reset()
            fresh = False
        if (not fresh and not silent and discovery is not None and not evidence.ambiguous
                and self.promote_discovery(current_pcm, end, discovery, evidence)):
            line = self.base.tracker.line
            fresh = True
        if fresh and not silent:
            if self.admit_match(current_pcm, end, line.match):
                self._actual_line(line)
                state.observe(line.match)
                self.anchor_line = line
                mode, accepted = 'matched', True
            else:
                self.base.reset()
        if not accepted and not silent and not conflicting:
            supported = self.scoped.match(y, end, state.candidates(end))
            if self.scoped.selected_view is None:
                conflicting = True
                state.reset()
            scoped_pcm = audio_view(y, self.scoped.selected_view or 'mid', getattr(self.lib, 'audio_channel_mask', 0))
            if supported:
                current_pcm = scoped_pcm
                tail = scoped_pcm[-max(1, round(cfg.rate*min(.35, cfg.interval))):]
                self.actual.level = 20*math.log10(max(1e-5, float(np.sqrt(np.mean(tail**2)))))
                audible = self.audible(scoped_pcm, end)
                silent = self.actual.level < cfg.silence_db or not audible
            if supported and not silent and self.admit_match(scoped_pcm, end, supported[0]):
                match, possible = supported
                self.base.tracker.accept_verified(match, end)
                self._actual_line(self.base.tracker.line)
                line = self.actual.line
                state.observe(match, possible)
                self.anchor_line = line
                self.statistics['context_matches'] += 1
                mode, accepted = 'context', True
        if silent:
            state.quiet(end)
            line = Timeline('LOST')
        elif not accepted and not conflicting and state.anchor and not state.suspended:
            m = state.anchor
            duration = self.lib.tracks[self.lib.by_id[m.audio_id]][2]
            pos = m.offset_seconds+end-m.capture_timestamp
            if 0 <= pos <= duration and end-m.capture_timestamp < state.coast:
                line = replace(self.anchor_line, state='LOCKED', audio_id=m.audio_id, pos=pos, stamp=end,
                               expires=min(m.capture_timestamp+state.coast, end+duration-pos), match=m)
                self._actual_line(line)
                mode = 'coast'
                self.statistics['coasts'] += 1
            else:
                line = Timeline('LOST')
        elif not accepted:
            line = Timeline('LOST')
        prediction = state.predict(current_pcm, end) if not silent and not conflicting and mode not in ('matched', 'context', 'coast') else state.prediction
        if prediction and not silent and not conflicting and not state.suspended:
            start, duration, cues, representative = prediction
            if start <= end < start+duration:
                aid = f'npc-prediction:{state.serial}:{representative}'
                m = Match(aid, end-start, end, 0., 0, 0, 0.)
                line = Timeline('LOCKED', aid, end-start, end, start+duration, m)
                title = 'NPC闲聊'
                mode = 'predicted'
                render = title, duration, cues
            else:
                prediction = None
        if mode != 'predicted':
            render = self.actual.title, self.actual.duration, self.actual.cues
        lease = self.caption_deadline(line, mode, end)
        if lease is not None:
            line = replace(line, expires=min(line.expires, lease))
        key = (line.audio_id, state.serial) if line.state == 'LOCKED' else None
        if key != self.visible:
            self.visible = key
            self.token += 1
            if mode == 'predicted':
                self.statistics['predictions'] += 1
        with self.d.lock:
            self.d.line = line
            self.d.title, self.d.duration, self.d.cues = render
            self.d.level = self.actual.level
            self.d.work_ms = (time.perf_counter()-started)*1000
            self.d.source_kind = 'npc'
            self.d.presentation_token = self.token
            self.d.conversation = {'npc_mode': self.npc_mode, 'mode': mode, 'topics': sorted({s.topic for s in state.scenes}),
                                   'anchor_audio_id': state.anchor.audio_id if state.anchor else None,
                                   'statistics': dict(self.statistics), **self.details()}
            if self.npc_mode == 'precision':
                self.d.conversation['speech_valid_until'] = lease
        return discovery
