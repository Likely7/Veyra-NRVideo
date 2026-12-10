"""One incremental full-length lookup for radio speech and songs; independent timeline validation."""
from copy import copy
from dataclasses import replace
import hashlib
import json
import math
from pathlib import Path
import time
import threading

import numpy as np

from .fingerprint import audio_view, audio_views, Evidence, Match, HOP
from .live import Engine
from .recognition_groups import ContinuousPCM
from .stream_native import StreamIndex, SAMPLE_RATE


def catalog_digest(tracks):
    h = hashlib.sha256()
    for aid, _, duration in sorted(tracks.values()):
        h.update(f'{aid}\0{duration:.6f}\n'.encode())
    return h.hexdigest()


def lead(rows, cfg):
    """The runner includes other *positions* in this song, not just other song IDs."""
    if not rows:
        return None
    first = rows[0]
    runner = max((r['distinct_hashes'] for r in rows[1:]), default=0)
    count = first['distinct_hashes']
    if (count < max(cfg.min_votes, runner * cfg.margin) or first['fresh_ends'] < 2
            or first['support_span_seconds'] < .22 or first['latest_support_age'] > cfg.fresh):
        return None
    return first, runner


def verify_landmarks(lib, samples, pos, end, previous):
    """Verify both source ID and exact time using independent legacy peaks in the live PCM.

    For a repeated observation, multiple target endpoints must have arrived after the
    preceding observation. Nearby hashes from a different verse cannot support it.
    """
    cfg = lib.cfg
    n, duration = lib.by_id[pos[0]], len(samples)/cfg.rate
    hop = HOP/cfg.rate
    center = (pos[1]-duration)/hop
    hits = set()
    start = end-duration
    for shift in (0, HOP//2):
        for t, h in lib.hashes(samples[shift:]):
            t, h = int(t), int(h)
            for track, rt in lib._postings(h):
                if track == n and abs(rt-t-shift/HOP-center) <= 2:
                    hits.add((h, t))
                    break
    if not hits:
        return None
    ends = {t+(h & 63) for h,t in hits if t+(h & 63) <= duration/hop}
    recent = [v for v in ends if end-cfg.fresh <= start+v*hop
              and (previous is None or start+v*hop > previous)]
    unique = len({h for h,_ in hits})
    if (unique < cfg.min_votes or len(recent) < 2
            or (max(t for _,t in hits)-min(t for _,t in hits))*hop < .22):
        return None
    return max(0., duration-max(recent)*hop)



class BroadcastFront:
    """A mapped catalog and one mid-mix extractor shared by radio and music."""
    def __init__(self, path):
        self.path = Path(path)
        self.lock = threading.RLock()
        self.index = self.cfg = self.bindings = None
        self.sessions = {}
        self.epoch = 0
        self.running_epoch = -1
        self.generation = 0
        self.views_processed = self.windows_processed = 0
        self.owners = 0
        self._discard()

    def _discard(self):
        for sess in self.sessions.values():
            sess.close()
        self.sessions.clear()
        self.converter = self.layout = self.last_cursor = self.last_end = self.history = None
        self.generation += 1

    def bind(self, lib, rid):
        with self.lock:
            if self.index is None:
                self.bindings=json.loads(self.path.with_suffix(self.path.suffix+'.bindings.json').read_text('utf-8'))
                self.index=StreamIndex(self.path)
            try:
                rev=lib.db.execute("SELECT value FROM meta WHERE key='audio_revision'").fetchone()
                identity=self.bindings.get('_resources', {}).get(rid, self.bindings.get('_'+rid,{}))
                if (lib.cfg.rate != SAMPLE_RATE or not rev or self.bindings.get(rid) != rev[0]
                        or self.bindings.get('_coverage',{}).get('kind')!='full'
                        or identity.get('catalog_sha256')!=catalog_digest(lib.tracks)
                        or rid not in self.index.catalog or set(self.index.track_ids(rid)) != set(lib.by_id)):
                    raise ValueError(f'Full broadcast index differs from installed {rid} tracks')
                if self.cfg is not None and (lib.cfg.min_votes,lib.cfg.max_postings)!=(self.cfg.min_votes,self.cfg.max_postings):
                    raise ValueError('Shared broadcast nomination parameters differ')
                self.cfg=lib.cfg
                self.owners+=1
            except BaseException:
                if self.owners==0:
                    self.index.close()
                    self.index=None
                raise

    def release(self):
        with self.lock:
            self.owners-=1
            if self.owners==0:
                self._discard()
                self.index.close()
                self.index=self.cfg=None

    def read(self, window):
        # A slow channel may request a previous window after the next one is
        # processed. An already computed window retains its immutable snapshot.
        def analyze():
            with self.lock:
                epoch=getattr(window,'broadcast_epoch',self.epoch)
                if epoch!=self.epoch: return None
                if self.running_epoch!=epoch:
                    self._discard()
                    self.running_epoch=epoch
                if self.last_end is not None and window.end<=self.last_end: return None
                if not self._block(window): return None
                answers={name:sess.query() for name,sess in self.sessions.items()}
                self.windows_processed+=1
                self.views_processed+=len(answers)
                lag=self.converter.received/window.rate-self.converter.emitted/SAMPLE_RATE
                return self.generation,self.history,answers,lag
        return window.once(('broadcast_stream',self),analyze)

    def _block(self, window):
        src = window.samples
        layout = (window.rate, src.shape[1:], window.channel_mask)
        cursor = getattr(window, 'sample_end', None)
        if self.last_end is not None:
            delta = round((window.end-self.last_end)*window.rate)
            added = cursor-self.last_cursor if cursor is not None and self.last_cursor is not None else delta
            if (layout != self.layout or added < 0 or added > len(src)
                    or abs(delta-added) > max(2, round(window.rate*.025))):
                self._discard()
            elif not added:
                return False
        if self.converter is None:
            self.converter = ContinuousPCM(window.rate)
            added = len(src)
        self.layout, self.last_cursor, self.last_end = layout, cursor, window.end
        # Mix only this broadcast branch; the shared capture remains multichannel
        # for NPC and police. Convert one signal on the continuous sample grid.
        part = self.converter.push(audio_view(src[-added:], channel_mask=window.channel_mask))
        if not len(part):
            return False
        self.history = part if self.history is None else np.concatenate((self.history,part))
        self.history = self.history[-round(6*SAMPLE_RATE):]
        views = dict(audio_views(self.history, window.channel_mask))
        for name in self.sessions.keys()-views.keys():
            self.sessions.pop(name).close()
        for name, pcm in views.items():
            if name not in self.sessions:
                self.sessions[name] = self.index.new_session(window_seconds=1.5,
                    min_votes=max(2,self.cfg.min_votes//2), max_candidates=4,
                    max_postings=self.cfg.max_postings)
                # Preserve the absolute analysis grid when a formerly identical channel diverges.
                origin = self.converter.emitted-len(pcm)
                chunk = pcm[(-origin)%HOP:]
            else:
                chunk = audio_view(part,name,window.channel_mask)
            if len(chunk):
                self.sessions[name].push(chunk)
        return True



class BroadcastStreamEngine(Engine):
    """Each logical resource owns its own verifier, tracker and subtitle timeline."""
    interval = .25
    warmup = .5

    def __init__(self, lib, display, front, rid):
        if rid not in ('music','radio'):
            raise ValueError('unsupported broadcast resource')
        super().__init__(lib, display, song_channel=rid=='music', speech_channel=rid=='radio')
        self.front,self.rid=front,rid
        front.bind(lib,rid)
        self.stream_checks=self.stream_accepts=self.legacy_steps=0
        self.reset()

    def reset(self):
        self.generation=None
        self.source=self.last_legacy=None
        self.clock_epoch=self.clock_start=self.clock_layout=self.clock_end=None
        self.clock_segment=None
        self.legacy_slot=-1
        super().reset()
        self.early=copy(self.tracker)

    def close(self):
        self.front.release()

    def _legacy(self, window, slot):
        scheduled=getattr(window,'broadcast_stock',{}).get(self.rid)
        if scheduled is False or (scheduled is None and (slot<0 or slot<=self.legacy_slot)):
            return
        self.source='legacy'
        self.last_legacy=window.end
        self.legacy_slot=slot
        self.legacy_steps+=1
        return super().step(window.pcm(self.lib.cfg),window.end)

    def step_window(self, window):
        start=time.perf_counter()
        cfg,end=self.lib.cfg,window.end
        epoch=getattr(window,'broadcast_epoch',self.front.epoch)
        layout=(window.rate,window.samples.shape[1:],window.channel_mask)
        segment=getattr(window,'pcm_segment',None)
        short_gap=(segment is not None and self.clock_segment is not None and segment>self.clock_segment)
        if self.clock_end is not None and (epoch!=self.clock_epoch or layout!=self.clock_layout
                or end<self.clock_end or (not short_gap and end-self.clock_end>len(window.samples)/window.rate+.025)):
            self.reset()
        if self.clock_end==end:
            return
        if self.clock_start is None:
            self.clock_start=end-len(window.samples)/window.rate
        self.clock_layout,self.clock_epoch,self.clock_end=layout,epoch,end
        self.clock_segment=segment
        slot=math.floor((end-self.clock_start-cfg.warmup+1e-5)/cfg.interval)
        if self.tracker.expected(end) is not None:
            # Once located, the original tracker's cadence, fresh switch evidence
            # and silence rules own this timeline. A stream result cannot prolong
            # the old item or interrupt a challenger during a station change.
            return self._legacy(window,slot)
        snapshot=self.front.read(window)
        if snapshot is None:
            return self._legacy(window,slot)
        generation, history, answers, lag=snapshot
        if generation!=self.generation:
            self.early=self.tracker_type(cfg)
            self.generation=generation
        # Native positions are at converted PCM end. Verify there, then project to capture end.
        found = []
        for name, groups in answers.items():
            rows = groups[self.rid]   # native top_if returns no rows on incomplete votes
            winner = lead(rows,cfg)
            if winner:
                row, rival = winner
                found.append((row,rival,name))
        if found:
            row, rival, view = max(found, key=lambda z:z[0]['distinct_hashes'])
            aid, pos = row['audio_id'], row['position_seconds']
            consistent = all(v['audio_id']==aid and abs(v['position_seconds']-pos)<cfg.track_error
                             for v,_,_ in found)
            if consistent and 0 <= pos+lag <= self.lib.tracks[self.lib.by_id[aid]][2]:
                samples = audio_view(history[-round(1.5*SAMPLE_RATE):],view,window.channel_mask)
                rms = float(np.sqrt(np.mean(samples[-round(.25*SAMPLE_RATE):]**2)))
                level = 20*math.log10(max(1e-5,rms))
                previous = self.early.candidate
                self.stream_checks += 1
                age = (verify_landmarks(self.lib,samples,(aid,pos),end-lag,
                                       previous.capture_timestamp if previous is not None else None)
                       if level>=cfg.silence_db else None)
                if age is not None:
                    count = row['distinct_hashes']
                    conf = min(1.,count/(2*cfg.min_votes))*(1-rival/max(1,count))
                    match = Match(aid,pos+lag,end,round(conf,4),count,rival,age+lag)
                    evidence = Evidence(discovery=match,query_view=view)
                    self.stream_accepts+=1
                    # A lone fast seed must never erase an independent pending
                    # legacy match. Each tracker sees each real observation once.
                    before=copy(self.early)
                    ready=self.early.update(evidence,end)
                    if ready.state=='LOCKED':
                        # A jingle embedded in a show (or a repeated verse)
                        # can be a real waveform match at the wrong timeline.
                        # Before publishing, the other fingerprint family must
                        # compare ALL IDs/positions, not just verify our guess.
                        pcm=window.pcm(cfg)
                        check=self.lib.evidence(pcm,end,None,None)
                        witness=check.discovery
                        if (check.ambiguous or witness is None or witness.audio_id!=aid
                                or abs(witness.offset_seconds-(pos+lag))>=cfg.track_error):
                            before=None
                        else:
                            before.revision=self.tracker.revision
                            match = replace(match, media_stereo_difference_db=witness.media_stereo_difference_db,
                                            media_stereo_points=witness.media_stereo_points)
                            evidence = Evidence(discovery=match, query_view=view)
                        self.early=self.tracker_type(cfg)
                    else:
                        before=None
                    if before is not None:
                        self.legacy_slot=max(self.legacy_slot,slot)
                        self.source='stream'
                        self.last_evidence=evidence
                        self.last_step=end
                        self.query_pcm=samples
                        self._apply_evidence(evidence,end,level,False,start,tracker=before)
                        return
        result=self._legacy(window,slot)
        if self.tracker.expected(end) is not None:
            self.early=self.tracker_type(cfg)
        return result
