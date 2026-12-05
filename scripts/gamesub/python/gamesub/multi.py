"""Shared capture windows, independent latest-only workers, and timed captions."""
from concurrent.futures import Future
from copy import copy
from dataclasses import replace
import hashlib
import threading
import time
from math import gcd

import numpy as np
from scipy.signal import resample_poly

from .fingerprint import mono
from .live import Display, Engine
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
            return resample_poly(samples, cfg.rate//g, self.rate//g, axis=0)
        return self.once(('pcm', cfg.rate, count, multichannel), compute)

    def hashes(self, y, cfg, analyzer):
        # Include extractor class: optimized/stock paths were separately validated.
        key = ('hashes', cfg.signature(), analyzer.density, type(analyzer).__qualname__,
               hashlib.blake2b(y.tobytes(), digest_size=16).digest())
        return self.once(key, lambda: landmarks2hashes(
            analyzer.peaks2landmarks(analyzer.find_peaks(y, cfg.rate))))


class Channel:
    def __init__(self, resource, npc_mode='precision'):
        self.resource = resource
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
            self.pending = self.last_submitted = None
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

    def submit(self, window):
        with self.cv:
            if self.closed or self.error:
                return
            if self.last_submitted is not None and window.end-self.last_submitted < self.resource.config.interval-1e-5:
                return
            if len(window.samples)/window.rate < self.resource.config.warmup:
                return
            if self.pending is not None:
                self.replaced_windows += 1
            self.last_submitted = window.end
            self.pending = (self.generation, window)
            self.cv.notify()

    def _run(self):
        lib = None
        try:
            lib = self.resource.open()
            display = Display()
            conversation = getattr(lib, 'conversations', None) is not None
            def create_engine(mode):
                if conversation:
                    if mode == 'completion':
                        from .conversation_completion import ConversationEngine
                    else:
                        from .conversation import ConversationEngine
                    return ConversationEngine(lib, display)
                return Engine(lib, display, song_channel=self.resource.id == 'music')
            with self.cv:
                engine_mode = self.npc_mode
            engine = create_engine(engine_mode)
            generation = -1
            self.ready.set()
            while True:
                with self.cv:
                    self.cv.wait_for(lambda: self.closed or self.pending is not None)
                    if self.closed:
                        return
                    current, window = self.pending
                    mode = self.npc_mode
                    self.pending = None
                if conversation and mode != engine_mode:
                    engine = create_engine(mode)
                    engine_mode = mode
                if current != generation:
                    engine.reset()
                    generation = current
                lib.query_cache = window
                try:
                    lib.audio_channel_mask = window.channel_mask
                    engine.step(window.pcm(lib.cfg, multichannel=getattr(lib, 'accepts_multichannel', False)), window.end)
                finally:
                    lib.query_cache = None
                with self.cv:
                    self.processed_windows += 1
                    if current == self.generation and not self.closed:
                        # Publish an immutable-in-practice copy; in-flight reset can't resurrect it.
                        published = Display()
                        for name in ('line', 'title', 'duration', 'cues', 'level', 'work_ms', 'music'):
                            setattr(published, name, getattr(display, name))
                        if hasattr(display, 'source_kind'):
                            published.source_kind = display.source_kind
                        for name in ('presentation_token', 'conversation', 'police_status', 'police_report'):
                            if hasattr(display, name):
                                setattr(published, name, getattr(display, name))
                        self.published = published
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

    def caption(self, now, offset):
        with self.cv:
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

    def music(self, now, offset):
        with self.cv:
            self.published.offset = offset
            return self.published.snapshot(now).get('music')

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


class MultiEngine:
    def __init__(self, resources, npc_mode='precision'):
        self.npc_mode = validate_npc_mode(npc_mode)
        self.npc_mode_revision = 0
        self.channels = [Channel(r, self.npc_mode) for r in resources]
        self.retired = []
        self.police = PoliceState()
        self.offset = 0.

    def reconfigure(self, resources):
        self.retired = [c for c in self.retired if c.thread.is_alive()]
        if self.retired:
            raise RuntimeError('Previous resource reload is still closing')
        previous_police = {c.resource.id: c.resource for c in self.channels
                           if getattr(c.resource, 'police_metadata', None) is not None}
        existing = {c.resource.id: c for c in self.channels}
        replacement = []
        for resource in resources:
            old = existing.pop(resource.id, None)
            if old is not None and old.resource == resource:
                replacement.append(old)
            else:
                if old is not None:
                    old.close(wait=False)
                    self.retired.append(old)
                replacement.append(Channel(resource, self.npc_mode))
        for old in existing.values():
            old.close(wait=False)
            self.retired.append(old)
        self.channels = replacement
        revised_police = {c.resource.id: c.resource for c in self.channels
                          if getattr(c.resource, 'police_metadata', None) is not None}
        if previous_police != revised_police:
            self.police = PoliceState()

    def set_npc_mode(self, mode, revision=None):
        self.npc_mode = validate_npc_mode(mode)
        revision = self.npc_mode_revision+1 if revision is None else revision
        changed = revision != self.npc_mode_revision
        self.npc_mode_revision = revision
        for channel in self.channels:
            channel.set_npc_mode(mode, force=changed)

    def submit(self, samples, rate, end, channel_mask=0):
        window = AudioWindow(samples, rate, end, channel_mask)
        for channel in self.channels:
            channel.submit(window)

    def reset(self):
        self.police = PoliceState()
        for channel in self.channels:
            channel.reset()

    def snapshot(self, now=None):
        now = time.monotonic() if now is None else now
        reports=[]
        for channel in self.channels:
            with channel.cv:
                report=getattr(channel.published,'police_report',None)
                if report:
                    reports.append(dict(report,channel=channel.resource.id))
        for report in sorted(reports,key=lambda r:r['updatedAt']):
            self.police.apply(report)
        captions = [value for channel in self.channels if (value := channel.caption(now, self.offset))]
        captions.sort(key=lambda c: (-c['priority'], c['channel']))
        # audio_id identifies the same stored source across packs, including
        # different subtitle editions. Algorithm scores are not comparable.
        seen, selected = set(), []
        for c in captions:
            key = c['audio_id']
            if key not in seen:
                selected.append(c)
                seen.add(key)
        songs = [value for channel in sorted(self.channels, key=lambda c: -c.resource.priority)
                 if (value := channel.music(now, self.offset)) is not None]
        return dict(state='LOCKED' if selected else 'SEARCHING', captions=selected,
                    music=songs[0] if songs else None, police_status=self.police.snapshot(),
                    source_text='\n'.join(c['source_text'] for c in selected),
                    translated_text='\n'.join(c['translated_text'] or c['source_text'] for c in selected),
                    audio_id=json_identity(selected),
                    valid_until_us=min((c['valid_until_us'] for c in selected), default=None),
                    diagnostics={c.resource.id: dict(error=c.error, processed=c.processed_windows,
                                  replaced=c.replaced_windows) for c in self.channels})

    def close(self):
        for channel in self.channels + self.retired:
            channel.close()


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
