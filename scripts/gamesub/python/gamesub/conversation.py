"""NPC conversation completion with conservative volume and acoustic admission."""
from collections import defaultdict
from dataclasses import dataclass
from functools import lru_cache
import json
from pathlib import Path
import unicodedata
import time

import numpy as np

from .fingerprint import HOP, Match, audio_view


def text_key(text):
    return ''.join(c for c in unicodedata.normalize('NFKC', text).casefold() if c.isalnum())


class ConversationCatalog:
    def __init__(self, document, lib):
        self.lib = lib
        if document.get('version') != 1:
            raise ValueError('Unsupported NPC conversation catalog')
        meta = dict(lib.db.execute('SELECT key,value FROM meta'))
        for key in ('resource_id', 'audio_revision'):
            if not meta.get(key) or document.get(key) != meta[key]:
                raise ValueError('Conversation '+key+' differs from audio resource')
        self.clips = document['clips']
        if set(self.clips) != set(lib.by_id):
            raise ValueError('Conversation audio IDs differ from audio resource')
        self.topics = {t['id']: t['slots'] for t in document['topics']}
        self.contexts = defaultdict(set)
        self.acoustic = defaultdict(set)
        self.placements = defaultdict(list)
        self.clip_placements = defaultdict(list)
        for aid, clip in self.clips.items():
            if clip['acoustic_id'] not in lib.by_id:
                raise ValueError('Unknown acoustic alias in conversation catalog')
            self.contexts[clip['context']].add(aid)
            self.acoustic[clip['acoustic_id']].add(aid)
        for tid, slots in self.topics.items():
            if [s['number'] for s in slots] != list(range(1, len(slots)+1)):
                raise ValueError('Conversation slots must be consecutive')
            for index, slot in enumerate(slots):
                for context in slot['contexts']:
                    for aid in self.contexts[context]:
                        clip = self.clips[aid]
                        self.placements[clip['acoustic_id']].append((tid, index, slot['role'], clip['voice']))
                        self.clip_placements[aid].append((tid, index, slot['role'], clip['voice']))
        # Per-catalog caches are released with a reloaded resource. A decorator
        # on an instance method would retain old catalogs in a global cache.
        self.cues = lru_cache(maxsize=512)(lib.cues)
        self.content = lru_cache(maxsize=512)(self._content)

    @classmethod
    def load(cls, path, lib):
        return cls(json.loads(Path(path).read_text('utf-8')), lib)

    def _content(self, aid):
        cues = self.cues(aid)
        if not cues or any(not c[2].strip() or not c[3].strip() for c in cues):
            return None
        return text_key(' '.join(c[2] for c in cues)), text_key(' '.join(c[3] for c in cues))

    def consensus(self, ids):
        if not ids:
            return None
        keys = {self.content(aid) for aid in ids}
        if len(keys) != 1 or None in keys:
            return None
        # A voice is not required when all remaining candidates have the same text.
        ordered = sorted(ids, key=lambda aid: (self.lib.tracks[self.lib.by_id[aid]][2], aid))
        aid = ordered[len(ordered)//2]
        return aid, self.lib.tracks[self.lib.by_id[aid]][2], self.cues(aid)


@dataclass
class Scene:
    topic: str
    position: int
    voices: dict


from .conversation_completion import ConversationEngine as CompletionEngine, ConversationState, ScopedMatcher as CompletionMatcher


class ScopedMatcher(CompletionMatcher):
    def __init__(self, catalog):
        super().__init__(catalog)
        self._key = self._query = None

    def query(self, y, end):
        key = id(y), end, len(y)
        if key != self._key:
            query = defaultdict(set)
            for shift in (0, HOP//2):
                for t, h in self.catalog.lib.hashes(y[shift:]):
                    query[int(h)].add(int(t))
            self._key, self._query = key, query
            self._samples = y  # prevent object-ID reuse within the cached window
        return self._query

    def quality(self, query, hits, duration):
        frame = HOP/self.catalog.lib.cfg.rate
        cutoff = duration-.6
        recent = {(h,t) for h,t in hits if (t+(h&63))*frame >= cutoff}
        total = {(h,t) for h,ts in query.items() for t in ts if (t+(h&63))*frame >= cutoff}
        ends = {(t+(h&63))*frame for h,t in recent}
        hashes = len({h for h,t in recent})
        coverage = len(recent)/max(1,len(total))
        span = max(ends)-min(ends) if ends else 0.
        age = max(0.,duration-max(ends)) if ends else duration
        # These are acoustic admission rules, not a probability of correctness.
        accepted = hashes >= 6 and len(ends) >= 3 and coverage >= .10 and span >= .12 and age <= .20
        strong = accepted and hashes >= 10 and coverage >= .12 and span >= .25
        return dict(accepted=accepted, strong=strong, fresh_hashes=hashes, fresh_pairs=len(recent),
                    query_pairs=len(total), coverage=coverage, span=span, age=age)

    def support(self, y, end, match):
        lib = self.catalog.lib
        query = self.query(y,end)
        duration = len(y)/lib.cfg.rate
        center = round((match.offset_seconds-duration)/(HOP/lib.cfg.rate))
        n = lib.by_id[self.catalog.clips[match.audio_id]['acoustic_id']]
        hits = lib.scoped_support(query,n,center,duration-.6)
        return self.quality(query,hits,duration)

    def _match_mono(self, y, end, ids):
        if not ids:
            return None
        lib, cfg = self.catalog.lib, self.catalog.lib.cfg
        logical = defaultdict(list)
        for aid in ids:
            logical[lib.by_id[self.catalog.clips[aid]['acoustic_id']]].append(aid)
        ns = sorted(logical)
        query = self.query(y,end)
        votes = lib.scoped_votes(query,ns)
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
            if not self.quality(query,hits,duration)['accepted']:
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


class ConversationEngine(CompletionEngine):
    """The same conversation completion with stricter current-sound admission."""
    npc_mode = 'precision'
    onset_db = -42.
    continue_db = -48.
    min_active_frames = 3  # 60 ms; a brief peak alone must not open captions.

    def __init__(self, lib, display):
        super().__init__(lib, display)
        self.scoped = ScopedMatcher(lib.conversations)
        self.quality = None
        self.volume = None
        self._startup_verification = None
        self.statistics.update(clarity_rejections=0, volume_rejections=0)

    def reset(self):
        super().reset()
        self.quality = self.volume = None
        self._startup_verification = None

    def audible(self, y, end):
        self.quality = None
        cfg, state = self.lib.cfg, self.state
        prediction = state.prediction
        within_prediction = prediction is not None and prediction[0] <= end < prediction[0]+prediction[1]
        continuing = (state.anchor is not None and not state.suspended and
                      (0 <= end-state.anchor.capture_timestamp <= state.coast+.6 or within_prediction))
        threshold = self.continue_db if continuing else self.onset_db
        width = max(1, round(.02*cfg.rate))
        tail = y[-round(min(.5, cfg.window)*cfg.rate):]
        count = len(tail)//width
        if count:
            blocks = tail[-count*width:].reshape(count, width).astype('float64')
            # Remove DC before measuring current mixed-audio level. This is
            # an audibility gate, not source separation or an SNR estimate.
            energy = np.mean((blocks-blocks.mean(axis=1, keepdims=True))**2, axis=1)
            levels = 10*np.log10(np.maximum(energy, 1e-12))
            active = levels >= threshold
            longest = run = 0
            for value in active:
                run = run+1 if value else 0
                longest = max(longest, run)
            level = float(10*np.log10(max(float(np.mean(energy)), 1e-12)))
        else:
            longest, level = 0, -120.
        accepted = longest >= self.min_active_frames
        self.volume = dict(level_db=level, threshold_db=threshold,
                           active_seconds=longest*width/cfg.rate, accepted=accepted)
        if not accepted:
            self.statistics['volume_rejections'] += 1
        return accepted

    def admit_match(self, y, end, match):
        self.quality = self._match_quality(y, end, match, self.base.last_evidence)
        if not self.quality['accepted']:
            self.statistics['clarity_rejections'] += 1
        return self.quality['accepted']

    def _match_quality(self, y, end, match, evidence):
        quality = self.scoped.support(y, end, match)
        # Mixed-audio coverage counts the masking source too. Before the first
        # anchor, a full-library winner may instead prove its current reference
        # spectrum, including the existing deliberately misaligned controls.
        if quality.get('strong') or not self.startup_searching():
            return quality
        if (evidence is None or evidence.discovery != match or evidence.ambiguous
                or not evidence.can_lock or evidence.query_view is None
                or match.capture_timestamp != end
                or match.matched_hash_count < 2*max(1,match.runner_up)):
            return quality
        duration = len(y)/self.lib.cfg.rate
        frame = HOP/self.lib.cfg.rate
        center = round((match.offset_seconds-duration)/frame)
        saved = self._startup_verification
        if saved is None or saved[0] is not y or saved[1:3] != (end,match):
            n = self.lib.by_id[self.lib.conversations.clips[match.audio_id]['acoustic_id']]
            verified = self.lib._verify_position(n,y,center)
            # Retain the PCM owner as well as its identity. Promotion and final
            # admission must share exactly this observation, never a prior one.
            self._startup_verification = y,end,match,verified
        else:
            verified = saved[3]
        if verified is None:
            return quality
        origin,count,last = verified
        age = max(0.,duration-last*frame)
        position_error = abs(origin*frame+duration-match.offset_seconds)
        if (count < max(12,self.lib.cfg.min_votes+3) or age > min(.20,self.lib.cfg.fresh)
                or position_error > self.lib.cfg.track_error):
            return quality
        return dict(quality,accepted=True,strong=True,
                    reference_verification=dict(hash_count=int(count),age=float(age),
                                                position_error=float(position_error)))

    def promote_discovery(self, y, end, discovery, evidence):
        quality = self._match_quality(y, end, discovery, evidence)
        expected = self.base.tracker.expected(end)
        follows = (expected is None or
                   (expected[0] == discovery.audio_id and abs(expected[1]-discovery.offset_seconds) < self.lib.cfg.jump)
                   or evidence.can_switch)
        if follows and quality['strong'] and discovery.matched_hash_count >= 2*max(1, discovery.runner_up):
            self.base.tracker.accept_verified(discovery, end)
            return True
        return False

    def startup_searching(self):
        # Keep the scene and prediction history. A finished or interrupted
        # clip must not disable strong startup probes for all later dialogue.
        state = self.state
        if state.anchor is None:
            return True
        now = self.base.last_step
        if now is None or state.prediction is not None:
            return False
        last = state.anchor
        duration = self.lib.tracks[self.lib.by_id[last.audio_id]][2]
        return state.suspended or now >= last.capture_timestamp-last.offset_seconds+duration

    def step_probe(self, y, end):
        """An extra full-library observation can only use existing strong admission.

        Failed probes never update/reset the ordinary tracker or its candidate.
        They cannot manufacture consecutive weak confirmations between its ticks.
        """
        if not self.startup_searching():
            return False
        started=time.perf_counter()
        evidence=self.lib.evidence(y,end)
        hint = getattr(getattr(self.lib, 'query_cache', None), 'media_hint', None)
        if hint is not None and not evidence.ambiguous and evidence.discovery is None:
            # A filtered proposal is never accepted without checking the
            # original PCM in accept_probe and again on the tracker owner.
            from .npc_startup import suppress_media
            raw = audio_view(y, channel_mask=getattr(self.lib, 'audio_channel_mask', 0))
            reduced = suppress_media(raw, end, self.lib.cfg.rate, hint)
            if reduced is not None:
                evidence = self.lib.evidence(reduced, end)
        return self.accept_probe(y,end,evidence,started)

    def accept_probe(self,y,end,evidence,started=None):
        """Commit on the tracker owner, never behind an already processed observation."""
        if (not self.startup_searching() or
                (self.base.last_step is not None and end<=self.base.last_step)):
            return False
        if started is None:started=time.perf_counter()
        discovery=evidence.discovery
        if (discovery is None or discovery.capture_timestamp!=end or evidence.ambiguous
                or not evidence.can_lock or evidence.query_view is None):
            return False
        pcm=audio_view(y,evidence.query_view,getattr(self.lib,'audio_channel_mask',0))
        if not self.audible(pcm,end):
            return False
        if not self.promote_discovery(pcm,end,discovery,evidence):
            return False
        tail=pcm[-max(1,round(self.lib.cfg.rate*min(.35,self.lib.cfg.interval))):]
        self.actual.level=20*np.log10(max(1e-5,float(np.sqrt(np.mean(tail**2)))))
        self.actual.line=self.base.tracker.line
        self.base.query_pcm=pcm
        self.base.last_evidence=evidence
        self.base.last_step=end
        self._finish_step(y,end,discovery,started)
        return self.state.anchor is not None and self.state.anchor.capture_timestamp==end

    def caption_deadline(self, line, mode, end):
        if line.state != 'LOCKED':
            return None
        if mode == 'predicted':
            # Prediction needs no target fingerprint, but continuing mixed
            # sound renews its lease; no new PCM cannot sustain it indefinitely.
            return min(line.expires, end+self.lib.cfg.fresh)
        return self.state.anchor.capture_timestamp+self.state.coast if self.state.anchor else None

    def details(self):
        return dict(clarity=self.quality, audibility=self.volume)
