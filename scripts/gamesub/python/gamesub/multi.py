"""Shared capture windows, independent latest-only workers, and timed captions."""
from concurrent.futures import Future
from copy import copy
from dataclasses import replace
import hashlib
import os
import threading
import time
import sys
from math import gcd, isfinite

import numpy as np
from scipy.signal import resample_poly

from .config import MISSION_SEARCH_INTERVAL
from .fingerprint import mono
from .live import Display, Engine
from .media_balance import MEDIA_CHANNELS
from .police_metadata import PoliceState
from .vendor.landmark import landmarks2hashes


NPC_MODES = ('precision', 'completion')


def validate_npc_mode(mode):
    if mode not in NPC_MODES:
        raise ValueError('npc_mode must be precision or completion')
    return mode


class AudioWindow:
    def __init__(self, samples, rate, end, channel_mask=0):
        self.samples, self.rate, self.end = samples, rate, end
        self.channel_mask = channel_mask
        self.lock, self.cache = threading.Lock(), {}

    def once(self, key, compute):
        with self.lock:
            future = self.cache.get(key)
            owner = future is None
            if owner:
                future = self.cache[key] = Future()
        if owner:
            try:
                future.set_result(compute())
            except BaseException as exc:
                future.set_exception(exc)
        return future.result()

    def pcm(self, cfg, *, multichannel=False):
        count = round(cfg.window*self.rate)
        def compute():
            samples = self.samples[-count:]
            if not multichannel or samples.ndim == 1:
                return mono(samples, self.rate, cfg.rate, self.channel_mask)
            if self.rate == cfg.rate:
                return samples
            g = gcd(self.rate, cfg.rate)
            from .police_fingerprint import _resampling_filter
            up, down = cfg.rate//g, self.rate//g
            if samples.dtype == np.float32:
                return resample_poly(samples, up, down, axis=0, window=_resampling_filter(up, down))
            return resample_poly(samples, up, down, axis=0)
        return self.once(('pcm', cfg.rate, count, multichannel), compute)

    def hashes(self, y, cfg, analyzer):
        # Include extractor class: optimized/stock paths were separately validated.
        key = ('hashes', cfg.signature(), analyzer.density, type(analyzer).__qualname__,
               hashlib.blake2b(y.tobytes(), digest_size=16).digest())
        return self.once(key, lambda: landmarks2hashes(
            analyzer.peaks2landmarks(analyzer.find_peaks(y, cfg.rate))))


class Channel:
    def __init__(self, resource, npc_mode='precision', *, broadcast=None):
        self.resource = resource
        self.broadcast = broadcast
        self.stream_stats = {}
        self.last_stock_submission=None
        self.stock_pending=False
        self.mission_waiting = self.focus_pending = False
        self.last_focus = None
        self.tracking_broadcast=False
        self.media_hint = None
        self.media_check = self.media_due = None
        self.broadcast_error = ''
        self.npc_probe_capable = self.npc_startup = False
        self.npc_discovery=self.npc_result=None
        self.interval, self.warmup = resource.config.interval, resource.config.warmup
        if self.broadcast is not None:
            from .broadcast_stream import BroadcastStreamEngine
            self.interval = min(self.interval, BroadcastStreamEngine.interval)
            self.warmup = min(self.warmup, BroadcastStreamEngine.warmup)
        self.npc_mode = validate_npc_mode(npc_mode)
        self.cv = threading.Condition()
        self.generation = 0
        self.pending = None
        self.closed = False
        self.published = Display()
        self.presentation = None
        self.presentation_token = None
        self.npc_caption = None
        self.error = ''
        self.ready = threading.Event()
        self.last_submitted = None
        self.replaced_windows = self.processed_windows = 0
        self.thread = threading.Thread(target=self._run, name='GameSub-'+resource.id, daemon=True)
        self.thread.start()

    def reset(self):
        with self.cv:
            self.generation += 1
            self.pending = self.last_submitted = self.last_stock_submission = None
            self.stock_pending=self.tracking_broadcast=False
            self.media_check = self.media_due = self.media_hint = None
            self.mission_waiting = self.focus_pending = False
            self.last_focus = None
            self.npc_startup = self.npc_probe_capable and self.npc_mode=='precision'
            self.npc_result=None
            if self.npc_discovery is not None:
                self.npc_discovery.reset()
            self.published = Display()
            self.presentation = None
            self.presentation_token = None
            self.npc_caption = None
            self.cv.notify_all()

    def set_npc_mode(self, mode, force=False):
        mode = validate_npc_mode(mode)
        with self.cv:
            if self.npc_mode == mode and not force:
                return
            self.npc_mode = mode
            if getattr(self.resource, 'conversations', None) is not None:
                # In-flight results carry the old generation and cannot publish.
                self.reset()

    def submit_focus(self, window):
        # Ordinary work always wins and retains its original submission clock.
        with self.cv:
            if (not self.mission_waiting or self.pending is not None or self.closed or self.error
                    or len(window.samples) / window.rate < self.warmup):
                return
            if any(t is not None and window.end - t < MISSION_SEARCH_INTERVAL - .0001
                   for t in (self.last_submitted, self.last_focus)):
                return
            self.last_focus = window.end
            self.pending = self.generation, window
            self.focus_pending = True
            self.cv.notify()

    def submit(self, window):
        with self.cv:
            if self.closed or self.error:
                return
            if self.broadcast is not None:
                # Generate legacy ticks from *submitted* PCM, just as an ordinary
                # Channel does. Extra early-search ticks cannot evict a pending
                # legacy window, shift its phase, or enter the queue after lock.
                cfg=self.resource.config
                size=len(window.samples)/window.rate
                stock_due=(size>=cfg.warmup and (self.last_stock_submission is None
                           or window.end-self.last_stock_submission>=cfg.interval-1e-5))
                if not stock_due:
                    if (self.tracking_broadcast or (self.pending is not None and self.stock_pending)
                            or size < self.warmup or (self.last_submitted is not None
                            and window.end-self.last_submitted < self.interval-1e-5)):
                        if self.mission_waiting:
                            self.submit_focus(window)
                        return
                if stock_due:
                    self.last_stock_submission=window.end
                if not hasattr(window,'broadcast_stock'):
                    window.broadcast_stock={}
                window.broadcast_stock[self.resource.id]=stock_due
                self.stock_pending=stock_due
            elif self.npc_probe_capable:
                cfg=self.resource.config
                size=len(window.samples)/window.rate
                stock_due=(size>=cfg.warmup and (self.last_stock_submission is None
                           or window.end-self.last_stock_submission>=cfg.interval-1e-5))
                if not stock_due:
                    if (not self.npc_startup or self.npc_mode!='precision'
                            or size<cfg.warmup):
                        return
                    self.npc_discovery.submit(window,{'npc':(self,)})
                    return
                if stock_due:
                    self.last_stock_submission=window.end
            else:
                if self.last_submitted is not None and window.end-self.last_submitted < self.interval-1e-5:
                    if (self.media_due is not None and window.end >= self.media_due-1e-5
                            and self.pending is None and not self.mission_waiting):
                        self.media_due = None
                        self.media_check = window
                        self.pending = self.generation, window
                        self.cv.notify()
                    elif self.mission_waiting:
                        self.submit_focus(window)
                    return
                if len(window.samples)/window.rate < self.warmup:
                    return
            if self.pending is not None and not self.focus_pending:
                self.replaced_windows += 1
            self.focus_pending = False
            self.last_submitted = window.end
            self.pending = (self.generation, window)
            self.cv.notify()

    def submit_proposals(self,window,evidence,generation,source='primary'):
        if source!='npc-startup':return
        with self.cv:
            if (self.closed or generation!=self.generation or not self.npc_startup
                    or self.npc_mode!='precision'):
                return
            if self.npc_result is None or window.end>self.npc_result[1].end:
                self.npc_result=generation,window,evidence
                self.cv.notify()

    def _run(self):
        lib = engine = None
        try:
            lib = self.resource.open()
            lib.media_stereo = self.resource.id in MEDIA_CHANNELS
            if lib.media_stereo and self.broadcast is None and hasattr(lib, 'enable_live_media'):
                lib.enable_live_media()
            display = Display()
            mission = None
            if (path := getattr(self.resource, 'mission_lyrics', None)) is not None:
                from .mission_lyrics import MissionLyrics
                try:
                    mission = MissionLyrics.load(path, lib.cfg, self.resource.lyric_language,
                                                 os.environ.get('GAMESUB_MISSION_SESSION'), library=lib)
                except (OSError, ValueError, KeyError, TypeError, AttributeError) as exc:
                    print(f'GameSub mission lyrics unavailable; using radio lyrics: {exc}',
                          file=sys.stderr, flush=True)
            conversation = getattr(lib, 'conversations', None) is not None
            def create_engine(mode):
                if conversation:
                    if mode == 'completion':
                        from .conversation_completion import ConversationEngine
                    else:
                        from .conversation import ConversationEngine
                    return ConversationEngine(lib, display)
                if self.broadcast is not None:
                    from .broadcast_stream import BroadcastStreamEngine
                    from .stream_native import StreamNativeError
                    try:
                        return BroadcastStreamEngine(lib, display, self.broadcast, self.resource.id)
                    except (OSError, ValueError, StreamNativeError) as exc:
                        # Reject the optional index, not this channel's working original library.
                        self.broadcast_error=f'{type(exc).__name__}: {exc}'
                        self.stream_stats={'stream_error':self.broadcast_error}
                        self.interval,self.warmup=self.resource.config.interval,self.resource.config.warmup
                        self.broadcast=None
                        print(f'GameSub {self.resource.id} stream unavailable; using original search: {exc}',
                              file=sys.stderr,flush=True)

                return Engine(lib, display, song_channel=self.resource.id == 'music',
                              speech_channel=self.resource.id in ('radio','podcast'))
            with self.cv:
                engine_mode = self.npc_mode
            engine = create_engine(engine_mode)
            with self.cv:
                self.npc_probe_capable=(self.resource.id=='npc' and conversation
                                        and getattr(lib,'native_backend',None) is not None)
                self.npc_startup=self.npc_probe_capable and engine_mode=='precision'
                if self.npc_probe_capable:
                    from .npc_startup import StartupProvider
                    from .priority_verify import DiscoveryWorker
                    self.npc_discovery=DiscoveryWorker(StartupProvider(self.resource),source='npc-startup')
                    if engine_mode=='precision':
                        self.npc_discovery.reset()  # Open its SQLite on its own thread during warmup.
            generation = -1
            self.ready.set()
            while True:
                with self.cv:
                    self.cv.wait_for(lambda: self.closed or self.pending is not None or self.npc_result is not None)
                    if self.closed:
                        return
                    evidence=None
                    focused = self.focus_pending
                    self.focus_pending = False
                    if self.pending is not None:
                        current,window=self.pending
                        self.pending=None
                    else:
                        current,window,evidence=self.npc_result
                        self.npc_result=None
                    checking = self.media_check is window
                    self.media_check = self.media_due = None
                    mode = self.npc_mode
                if conversation and mode != engine_mode:
                    engine = create_engine(mode)
                    engine_mode = mode
                if current != generation:
                    engine.reset()
                    if mission is not None:
                        mission.reset_capture()
                    generation = current
                lib.query_cache = window
                publish=True
                try:
                    lib.audio_channel_mask = window.channel_mask
                    if focused:
                        # Only the pending mission references are queried below.
                        publish = False
                    elif self.broadcast is not None:
                        engine.step_window(window)
                    else:
                        # Broadcast content uses one mid mix throughout discovery,
                        # tracking and transitions. Dialogue retains source channels.
                        multichannel = (self.resource.id not in ('music', 'radio', 'podcast')
                                        and getattr(lib, 'accepts_multichannel', False))
                        pcm=window.pcm(lib.cfg,multichannel=multichannel)
                        if checking:
                            publish = engine.confirm_media(pcm, window.end)
                        elif evidence is not None:
                            publish=(mode=='precision' and engine.accept_probe(pcm,window.end,evidence))
                        else:
                            engine.step(pcm,window.end)
                    if mission is not None and not checking and (not focused or mission.waiting):
                        seconds = 2.2 if focused else 4.0
                        audio = window.pcm(lib.cfg)[-round(seconds * lib.cfg.rate):]
                        marks = window.hashes(audio, lib.cfg, lib.an) if np.any(audio) else ()
                        mission.step(marks, window.end - len(audio) / lib.cfg.rate, window.end,
                                     display.line, display.duration, audio, focused=focused)
                        if focused:
                            publish = mission.edit is not None or mission.scene is not None
                        if publish:
                            display.mission_music = mission.presentation(
                                display.line, display.music, display.cues, display.duration, window.end)
                    hint = None
                    if (lib.media_stereo and publish and not focused and not display.media_stereo_suppressed
                            and getattr(lib, 'probe_index', None) is not None):
                        line = display.line
                        if line.state == 'LOCKED' and line.match and line.match.capture_timestamp == window.end:
                            from .npc_startup import media_hint
                            hint = media_hint(lib, line.match)
                finally:
                    lib.query_cache = None
                with self.cv:
                    self.processed_windows += 1
                    if current == self.generation and not self.closed:
                        if publish and not focused:
                            self.media_hint = hint
                        if (not checking and not focused and lib.media_stereo and self.broadcast is None
                                and getattr(lib, 'probe_index', None) is not None
                                and engine.tracker.candidate is not None and self.interval >= .5):
                            self.media_due = window.end + .25
                        if mission is not None:
                            self.mission_waiting = mission.waiting
                            if not self.mission_waiting and self.focus_pending:
                                self.pending = None
                                self.focus_pending = False
                            mission.persist()
                        if self.npc_probe_capable:
                            was_searching=self.npc_startup
                            self.npc_startup=(mode=='precision' and engine.startup_searching())
                            if was_searching and not self.npc_startup:
                                self.npc_discovery.reset()
                                self.npc_result=None
                            self.stream_stats=dict(npc_probe_error=self.npc_discovery.error,
                                npc_probe_windows=self.npc_discovery.processed,
                                npc_probe_replaced=self.npc_discovery.replaced)
                    if current == self.generation and not self.closed and publish:
                        # Publish an immutable-in-practice copy; in-flight reset can't resurrect it.
                        published = Display()
                        for name in ('line', 'title', 'duration', 'cues', 'level', 'work_ms', 'music',
                                     'media_stereo_blocked', 'mission_music'):
                            setattr(published, name, getattr(display, name))
                        if mission is not None and mission.shadows(display.line, window.end):
                            published.music = None
                        if hasattr(display, 'source_kind'):
                            published.source_kind = display.source_kind
                        for name in ('presentation_token', 'conversation', 'police_status', 'police_report'):
                            if hasattr(display, name):
                                setattr(published, name, getattr(display, name))
                        self.published = published
                        if self.broadcast is not None and not focused:
                            self.tracking_broadcast=engine.tracker.expected(window.end) is not None
                            self.stream_stats = dict(stream_checks=engine.stream_checks,
                                stream_accepts=engine.stream_accepts, legacy_steps=engine.legacy_steps,
                                last_evidence=engine.source, shared_stream_windows=self.broadcast.windows_processed)
                    self.cv.notify_all()
        except BaseException as exc:
            with self.cv:
                self.error = f'{type(exc).__name__}: {exc}'
                self.published = Display()
                self.presentation = None
        finally:
            self.ready.set()
            if self.npc_discovery is not None:
                self.npc_discovery.close()
            if self.broadcast is not None and engine is not None:
                engine.close()
            if lib is not None:
                lib.close()

    def caption(self, now, offset, *, filter_stereo=True):
        with self.cv:
            if (filter_stereo and self.resource.id in MEDIA_CHANNELS
                    and self.published.media_stereo_suppressed):
                return None
            offset_ms = round(offset*1000)
            held = getattr(self, 'npc_caption', None)
            conversation = getattr(self.published, 'conversation', None)
            speech_until = conversation.get('speech_valid_until') if conversation is not None else None
            precise = conversation is not None and conversation.get('npc_mode', 'precision') == 'precision'
            display = self.published
            line = display.line
            confirmed = (conversation is not None and conversation.get('mode') in ('matched', 'context'))
            if conversation is None:
                confirmed = self.resource.id == 'npc' or getattr(display, 'source_kind', '') == 'npc'
            if held and held[0] == offset_ms and now*1e6 < held[1]['valid_until_us']:
                newer = (confirmed and line.state == 'LOCKED' and line.match is not None
                         and held[1]['capture_timestamp'] < line.match.capture_timestamp <= now)
                if not newer:
                    return held[1]
                # Holding is for missing observations. A newer acoustic match
                # supplies the current cue and clock, including corrections to
                # this segment's end; the old reading deadline cannot block it.
                self.presentation = None
            self.npc_caption = None
            cue_hold = False
            if confirmed and line.state == 'LOCKED' and line.match is not None:
                match = line.match
                cue = next((cue for cue in reversed(display.cues)
                            if cue[0] <= match.offset_seconds+offset < cue[1]), None)
                if cue is not None:
                    end = match.capture_timestamp+cue[1]-match.offset_seconds-offset
                    if end > now:
                        # Hold only the natural segment containing the actual
                        # match. Recognition expiry cannot truncate it or admit
                        # the following segment without its own match.
                        display = copy(display)
                        display.line = replace(line, pos=match.offset_seconds,
                            stamp=match.capture_timestamp, expires=end)
                        display.cues = [cue]
                        display.source_kind = 'npc'
                        cue_hold = True
            if precise and not cue_hold and (speech_until is None or now >= speech_until):
                return None
            token = getattr(self.published, 'presentation_token', None)
            if token != self.presentation_token:
                self.presentation = None
                self.presentation_token = token
            if self.presentation is None:
                self.presentation = channel_presentation(self.resource.config)
            presenter = self.presentation
            if presenter.offset_ms != offset_ms:
                presenter = self.presentation = channel_presentation(self.resource.config)
            presenter.offset_ms = offset_ms
            presenter.media_stereo_filter = filter_stereo
            presenter.publish(display, round(now*1e6))
            s = presenter.caption
            if not s or not s.get('valid_until_us') or s['valid_until_us'] <= round(now*1e6):
                return None
            if speech_until is not None and not cue_hold:
                s = dict(s,valid_until_us=min(s['valid_until_us'],round(speech_until*1e6)))
                if s['valid_until_us'] <= round(now*1e6):
                    return None
            details = {'conversation': conversation} if conversation is not None else {}
            caption = dict(s, channel=self.resource.id, priority=self.resource.priority,
                           capture_timestamp=s['playout_us']/1e6,
                           source_text=s['source'], translated_text=s['translation'], **details)
            if cue_hold:
                self.npc_caption = offset_ms, caption
            return caption

    def music(self, now, offset, *, filter_stereo=True):
        with self.cv:
            self.published.offset = offset
            return self.published.snapshot(now, filter_stereo=filter_stereo).get('music')

    def close(self, wait=True):
        with self.cv:
            self.closed = True
            self.pending = None
            self.published = Display()
            self.presentation = None
            self.npc_caption = None
            self.cv.notify_all()
        if wait:
            self.thread.join(timeout=2)


class PriorityVerifyChannel(Channel):
    """A resource's sole SQLite/validator owner, with no global discovery loop."""
    def __init__(self, resource, npc_mode='precision', budget_ms=200.):
        self.budget_ms = budget_ms
        self.over_budget_windows = 0
        self.proposal_pending = {}
        self.latest_window = None
        self.anchor = None
        self.evidence_at = None
        super().__init__(resource, npc_mode)

    def reset(self):
        with self.cv:
            super().reset()
            self.proposal_pending = {}
            self.latest_window = None
            self.anchor = self.evidence_at = None

    def expected_snapshot(self, end):
        with self.cv:
            anchor = self.anchor
            if anchor is not None and end <= anchor.source_end and 0 <= end-anchor.stamp <= self.resource.config.track_memory:
                elapsed = None if self.evidence_at is None else end-self.evidence_at
                return anchor.audio_id, anchor.pos+end-anchor.stamp, elapsed
        return None

    def submit(self, window, proposals=()):
        with self.cv:
            if self.closed or self.error:
                return
            self.latest_window = window
            if self.last_submitted is not None and window.end-self.last_submitted < self.resource.config.interval-1e-5:
                return
            # Discovery warmup is not a second gate on an already nominated ID.
            # The unchanged DCT verifier still decides overlap and can_confirm.
            if not len(window.samples):
                return
            if self.pending is not None:
                self.replaced_windows += 1
            self.last_submitted = window.end
            self.pending = (self.generation, window, tuple(proposals))
            self.cv.notify()

    def submit_proposals(self, window, proposals, generation, source='primary'):
        from .priority_verify import CandidateProposal
        if source not in ('primary', 'rescue'):
            raise ValueError('unknown discovery source')
        proposals = tuple(proposals)
        if any(not isinstance(value, CandidateProposal) for value in proposals):
            raise ValueError('provider must return CandidateProposal objects')
        with self.cv:
            if self.closed or self.error or generation != self.generation:
                return
            if self.latest_window is not None and self.latest_window.end-window.end > self.resource.config.fresh:
                return
            self.proposal_pending[source] = (generation, window, proposals)
            self.cv.notify()

    def _run(self):
        lib = None
        try:
            lib = self.resource.open()
            if not callable(getattr(lib, '_verify', None)) or not callable(getattr(lib, 'verify_candidate', None)):
                raise ValueError('priority resource lacks the existing DCT/candidate verifier')
            display = Display()
            engine = Engine(lib, display)
            generation = -1
            self.ready.set()
            while True:
                with self.cv:
                    self.cv.wait_for(lambda: self.closed or self.pending is not None or bool(self.proposal_pending))
                    if self.closed:
                        return
                    # Fresh continuation PCM takes priority over another discovery
                    # result. With no known ID, verify the delayed proposal first.
                    continuation = self.pending is not None and (engine.tracker.pending(self.pending[1].end)
                        is not None or engine.tracker.expected(self.pending[1].end) is not None or engine.tracker.early_due(self.pending[1].end))
                    if self.proposal_pending and not continuation:
                        source = max(self.proposal_pending, key=lambda key: (
                            self.proposal_pending[key][1].end, key == 'primary'))
                        current, window, proposals = self.proposal_pending.pop(source)
                        if self.latest_window is not None and self.latest_window.end-window.end > self.resource.config.fresh:
                            continue
                    else:
                        current, window, proposals = self.pending
                        self.pending = None
                if current != generation:
                    engine.reset()
                    generation = current
                lib.query_cache = window
                try:
                    lib.audio_channel_mask = window.channel_mask
                    evidence = engine.step_priority(window.pcm(lib.cfg,
                        multichannel=getattr(lib, 'accepts_multichannel', False)), window.end,
                        proposals, budget_ms=self.budget_ms)
                finally:
                    lib.query_cache = None
                with self.cv:
                    self.processed_windows += 1
                    self.over_budget_windows = engine.priority_over_budget
                    if evidence is not None and current == self.generation and not self.closed:
                        self.anchor = engine.tracker.anchor
                        self.evidence_at = window.end
                        published = Display()
                        for name in ('line', 'title', 'duration', 'cues', 'level', 'work_ms', 'music',
                                     'source_kind', 'police_status', 'police_report'):
                            setattr(published, name, getattr(display, name))
                        self.published = published
                        if (self.pending is None and self.latest_window is not None
                                and self.latest_window.end-window.end >= self.resource.config.interval-1e-5
                                and engine.tracker.pending(self.latest_window.end) is not None):
                            self.pending = (current, self.latest_window, ())
                    self.cv.notify_all()
        except BaseException as exc:
            with self.cv:
                self.error = f'{type(exc).__name__}: {exc}'
                self.published = Display()
                self.presentation = None
        finally:
            self.ready.set()
            if lib is not None:
                lib.close()

    def close(self, wait=True):
        with self.cv:
            self.proposal_pending = {}
            self.latest_window = None
        super().close(wait)


class MultiEngine:
    def __init__(self, resources, npc_mode='precision', *, candidate_provider=None,
                 priority_verify=True, priority_budget_ms=200.):
        from .recognition_groups import SharedFrontend
        if not isfinite(priority_budget_ms) or priority_budget_ms<=0:
            raise ValueError('priority verification budget must be positive')
        self.npc_mode = validate_npc_mode(npc_mode)
        self.frontend = SharedFrontend()
        self.broadcast=None
        shared=os.environ.get('GAMESUB_BROADCAST_STREAM_INDEX')
        if shared:
            from .broadcast_stream import BroadcastFront
            self.broadcast=BroadcastFront(shared)
        self._provider_override = candidate_provider
        self._priority_enabled = priority_verify
        self.priority_budget_ms = priority_budget_ms
        self.provider_error = ''
        self.provider = self._make_provider(resources)
        self.npc_mode_revision = 0
        self.channels = [self._new_channel(r) for r in resources]
        self.retired = []
        self.discovery_retired = []
        self.discovery = self._new_discovery()
        self.rescue_discovery = self._new_rescue_discovery()
        self.police = PoliceState()
        self.police_reset_audio = self._load_police_reset_audio(resources)
        self.police_reset_pending = None
        self.offset = 0.

    @staticmethod
    def _load_police_reset_audio(resources):
        banks = {path for r in resources if (path := getattr(r, 'police_reset_audio', None)) is not None}
        if not banks:
            return None
        try:
            if len(banks) != 1:
                raise ValueError('only one police reset audio bank may be enabled')
            from .police_reset_audio import PoliceResetAudio
            return PoliceResetAudio.load(banks.pop())
        except (OSError, ValueError) as exc:
            print(f'GameSub police reset audio detection unavailable: {exc}', file=sys.stderr, flush=True)
            return None

    def _make_provider(self, resources):
        if not self._priority_enabled:
            return None
        provider = None
        try:
            from .stream_provider import configured_provider
            provider = self._provider_override if self._provider_override is not None else configured_provider(resources)
            if provider is None:
                return None
            complete = set(provider.complete_resources)
            existing = {r.id: r for r in resources}
            if not complete.issubset(existing) or any(existing[rid].backend not in ('police_target', 'police_unified') for rid in complete):
                raise ValueError('complete candidate resources do not match target-verifier resources')
            rescue = getattr(provider, 'rescue_provider', None)
            if rescue is not None and not set(rescue.complete_resources).issubset(complete):
                raise ValueError('rescue resources differ from the complete primary index')
            return provider
        except Exception as exc:
            self.provider_error = f'{type(exc).__name__}: {exc}'
            if provider is not None:
                for item in (provider, getattr(provider, 'rescue_provider', None)):
                    if item is not None:
                        try:
                            item.close()
                        except Exception as closing:
                            self.provider_error += f'; close: {type(closing).__name__}: {closing}'
            print(f'GameSub priority provider unavailable; using legacy discovery: {self.provider_error}',
                  file=sys.stderr, flush=True)
            return None

    def _new_channel(self, resource):
        if self.provider is not None and resource.id in self.provider.complete_resources:
            mode=os.environ.get('GAMESUB_POLICE_SEQUENCE', '2')
            if resource.backend=='police_unified' and mode in ('1','2'):
                from .police_sequence import SequenceChannel
                return SequenceChannel(resource,self.npc_mode,self.priority_budget_ms,mode=int(mode))
            return PriorityVerifyChannel(resource, self.npc_mode, self.priority_budget_ms)
        return Channel(resource, self.npc_mode,
                       broadcast=self.broadcast if resource.id in ('radio','music') else None)

    def _new_discovery(self):
        if self.provider is None:
            return None
        from .priority_verify import DiscoveryWorker
        return DiscoveryWorker(self.provider)

    def _new_rescue_discovery(self):
        rescue = getattr(self.provider, 'rescue_provider', None)
        if rescue is None:
            return None
        from .priority_verify import DiscoveryWorker
        return DiscoveryWorker(rescue, source='rescue')

    def _fallback_provider(self, error):
        self.provider_error = f'{type(error).__name__}: {error}'
        print(f'GameSub priority provider failed; using legacy discovery: {self.provider_error}',
              file=sys.stderr, flush=True)
        self.provider = None
        for discovery in (self.discovery, self.rescue_discovery):
            if discovery is not None:
                discovery.close(wait=False)
                self.discovery_retired.append(discovery)
        self.discovery = self.rescue_discovery = None
        replacement = []
        for channel in self.channels:
            if isinstance(channel, PriorityVerifyChannel):
                channel.close(wait=False)
                self.retired.append(channel)
                replacement.append(Channel(channel.resource, self.npc_mode))
            else:
                replacement.append(channel)
        self.channels = replacement

    def reconfigure(self, resources):
        self.retired = [c for c in self.retired if c.thread.is_alive()]
        if self.retired:
            raise RuntimeError('Previous resource reload is still closing')
        if self._provider_override is not None:
            if list(resources) != [c.resource for c in self.channels]:
                # Do not close the working provider and then discover that its
                # externally supplied completeness proof belongs to other data.
                raise RuntimeError('Changed resources require a new explicit candidate provider')
            self.reset()
            return
        for discovery in (self.discovery, self.rescue_discovery):
            if discovery is not None:
                discovery.close()
                if discovery.thread.is_alive():
                    raise RuntimeError('Previous candidate provider is still closing')
        self.discovery = self.rescue_discovery = None
        self.provider_error = ''
        self.provider = self._make_provider(resources)
        self.frontend.reset()
        previous_police = {c.resource.id: c.resource for c in self.channels
                           if getattr(c.resource, 'police_metadata', None) is not None}
        existing = {c.resource.id: c for c in self.channels}
        replacement = []
        for resource in resources:
            old = existing.pop(resource.id, None)
            priority = self.provider is not None and resource.id in self.provider.complete_resources
            if old is not None and old.resource == resource and isinstance(old, PriorityVerifyChannel) == priority:
                replacement.append(old)
            else:
                if old is not None:
                    old.close(wait=False)
                    self.retired.append(old)
                replacement.append(self._new_channel(resource))
        for old in existing.values():
            old.close(wait=False)
            self.retired.append(old)
        self.channels = replacement
        self.discovery = self._new_discovery()
        self.rescue_discovery = self._new_rescue_discovery()
        revised_police = {c.resource.id: c.resource for c in self.channels
                          if getattr(c.resource, 'police_metadata', None) is not None}
        if previous_police != revised_police:
            self.police = PoliceState()
            self.police_reset_audio = self._load_police_reset_audio(resources)
            self.police_reset_pending = None

    def set_npc_mode(self, mode, revision=None):
        self.npc_mode = validate_npc_mode(mode)
        revision = self.npc_mode_revision+1 if revision is None else revision
        changed = revision != self.npc_mode_revision
        self.npc_mode_revision = revision
        for channel in self.channels:
            channel.set_npc_mode(mode, force=changed)

    def submit(self, samples, rate, end, channel_mask=0, *, sample_end=None, pcm_segment=None):
        from .recognition_groups import group_channels
        if self.police_reset_audio is not None:
            hit = self.police_reset_audio.observe(samples, rate, end, channel_mask)
            if hit is not None:
                stamp, reason = hit
                if self.police.end_pursuit(stamp):
                    self.police_reset_pending = reason
        window = self.frontend.window(samples, rate, end, channel_mask)
        # Immutable per-tick references only. Never wait on a media worker
        # or share its SQLite connection or mutable index cache with dialogue.
        hints = [h for c in self.channels if (h := getattr(c, 'media_hint', None)) is not None
                 and 0 < end-h[0] <= .75]
        window.media_hint = hints[0] if len(hints) == 1 else None
        window.sample_end = sample_end
        window.pcm_segment = pcm_segment
        if self.broadcast is not None:
            window.broadcast_epoch=self.broadcast.epoch
        groups = group_channels(self.channels)
        window.expected = {c.resource.id: value for c in self.channels
                           if isinstance(c, PriorityVerifyChannel)
                           and (value := c.expected_snapshot(end)) is not None}
        window.police_sources={c.resource.id:c.source_snapshots(end) for c in self.channels
                               if hasattr(c,'source_snapshots')}
        if self.discovery is not None:
            failed = next((c for c in self.channels if isinstance(c, PriorityVerifyChannel) and c.error), None)
            error = self.discovery.error or (self.rescue_discovery.error if self.rescue_discovery else '') or (
                f'{failed.resource.id}: {failed.error}' if failed else '')
            if error:
                self._fallback_provider(RuntimeError(error))
                groups = group_channels(self.channels)
        for channels in groups.values():
            for channel in channels:
                if isinstance(channel, PriorityVerifyChannel):
                    channel.submit(window)
                else:
                    channel.submit(window)
        if self.discovery is not None:
            self.discovery.submit(window, groups)
        if self.rescue_discovery is not None:
            self.rescue_discovery.submit(window, groups)

    def reset(self):
        self.police = PoliceState()
        self.police_reset_pending = None
        if self.police_reset_audio is not None:
            self.police_reset_audio.reset()
        self.frontend.reset()
        if self.broadcast is not None:
            self.broadcast.epoch+=1
        if self.discovery is not None:
            self.discovery.reset()
        if self.rescue_discovery is not None:
            self.rescue_discovery.reset()
        for channel in self.channels:
            channel.reset()

    def snapshot(self, now=None, *, filter_stereo=True):
        now = time.monotonic() if now is None else now
        discovery = getattr(self, 'discovery', None)
        rescue = getattr(self, 'rescue_discovery', None)
        reports=[]
        for channel in self.channels:
            if hasattr(channel,'report_snapshots'):
                reports.extend(channel.report_snapshots())
                continue
            with channel.cv:
                report=getattr(channel.published,'police_report',None)
                if report:
                    reports.append(dict(report,channel=channel.resource.id))
        for report in sorted(reports,key=lambda r:r['updatedAt']):
            if (reason := self.police.apply(report)):
                self.police_reset_pending = reason
        captions=[]
        for channel in self.channels:
            if hasattr(channel,'captions'):
                captions.extend(channel.captions(now,self.offset))
            elif (value:=channel.caption(now,self.offset,filter_stereo=filter_stereo)):
                captions.append(value)
        captions.sort(key=lambda c: (-c['priority'], c['channel']))
        # audio_id identifies the same stored source across packs, including
        # different subtitle editions. Algorithm scores are not comparable.
        seen, selected = set(), []
        for c in captions:
            key = c['audio_id']
            if key not in seen:
                selected.append(c)
                seen.add(key)
        # Only the song resource owns the lyric timeline. In particular,
        # metadata on a broadcast/dialogue track cannot replace it.
        song = next((channel.music(now, self.offset, filter_stereo=filter_stereo) for channel in self.channels
                     if channel.resource.id == 'music'), None)
        police_reset = getattr(self, 'police_reset_pending', None)
        self.police_reset_pending = None
        return dict(state='LOCKED' if selected else 'SEARCHING', captions=selected,
                    music=song, police_status=self.police.snapshot(), police_reset=police_reset,
                    source_text='\n'.join(c['source_text'] for c in selected),
                    translated_text='\n'.join(c['translated_text'] or c['source_text'] for c in selected),
                    audio_id=json_identity(selected),
                    valid_until_us=min((c['valid_until_us'] for c in selected), default=None),
                    diagnostics={c.resource.id: dict(error=c.error, processed=c.processed_windows,
                                  replaced=c.replaced_windows,
                                  over_budget=getattr(c,'over_budget_windows',0),
                                  priority=isinstance(c,PriorityVerifyChannel), **getattr(c,'stream_stats',{})) for c in self.channels},
                    provider_error=getattr(self,'provider_error','') or (discovery.error if discovery else '')
                        or (rescue.error if rescue else ''))

    def close(self):
        for discovery in self.discovery_retired + [d for d in (self.discovery,self.rescue_discovery) if d]:
            discovery.close()
        self.provider = self.discovery = self.rescue_discovery = None
        for channel in self.channels + self.retired:
            channel.close()
        self.frontend.reset()


def json_identity(captions):
    import json
    return json.dumps([(c['channel'], c['audio_id']) for c in captions], separators=(',', ':')) if captions else ''


def channel_presentation(cfg):
    # Reuse the shipped single-channel timing policy, including Veyra's cue-end
    # hold/replay revision behavior. Only transport emission is replaced.
    from .veyra_worker import _Stream

    class Presentation(_Stream):
        def __init__(self):
            super().__init__(cfg)
            self.epoch = 0
            self.caption = None

        def _music(self, music, reason='update'):
            pass  # MultiEngine publishes the selected song once, with its real epoch.

        def _police(self, status, reason='update'):
            pass  # MultiEngine reduces reports and the real stream publishes once.

        def _caption(self, **fields):
            self.caption = fields if fields.get('source') or fields.get('translation') else None

    return Presentation()
