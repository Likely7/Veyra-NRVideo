"""GameSub sidecar for Veyra's VASR pipe (16 kHz mono float32 PCM)."""

from collections import deque
from enum import IntEnum
import json
import os
import struct
import sys
import threading
import time

import numpy as np

from .config import Config
from .fingerprint import Library, mono
from .live import Display, Engine
from .web import Server


class FrameType(IntEnum):
    CONFIG = 1
    RESET = 2
    AUDIO = 3
    QUIT = 4
    GAP = 5


HEADER = struct.Struct('<IIQqII')
MAGIC = 0x52534156
MAX_PAYLOAD = 8192
RATE = 16000
MAX_AUDIO_AGE_US = 500_000
# Tap-only capture can schedule PCM up to 1500 ms ahead (CaptureAudioSession's
# automatic compensation). Keep that audio plus headroom; still match only
# windows whose scheduled playback time has passed.
MAX_FUTURE_US = 2_000_000
GAP_US = 120_000
OBS_HOST = '127.0.0.1'
OBS_PORT_ENV = 'GAMESUB_OBS_PORT'
OBS_DEFAULT_PORT = 8765


class ProtocolError(ValueError):
    pass


def _read_exact(fd, size, *, eof=False):
    # The reader is allowed to be blocked when the recognition thread fails.
    # An unbuffered OS read does not leave a Python buffered I/O lock held.
    data = bytearray()
    while len(data) < size:
        chunk = os.read(fd, size-len(data))
        if not chunk:
            if eof and not data:
                return None
            raise ProtocolError('truncated VASR frame')
        data.extend(chunk)
    return data


def _read_frame(fd):
    raw = _read_exact(fd, HEADER.size, eof=True)
    if raw is None:
        return None
    magic, kind, epoch, playout_us, size, reserved = HEADER.unpack(raw)
    if magic != MAGIC or reserved or size > MAX_PAYLOAD:
        raise ProtocolError('invalid VASR header')
    try:
        kind = FrameType(kind)
    except ValueError as exc:
        raise ProtocolError('unknown VASR frame type') from exc
    if kind == FrameType.AUDIO:
        if not size or size % 4:
            raise ProtocolError('Audio requires whole float32 PCM samples')
    elif kind != FrameType.CONFIG and size:
        raise ProtocolError(f'{kind.name} must not carry a payload')
    return kind, epoch, playout_us, _read_exact(fd, size)


def _clock_us():
    # On Windows CPython 3.12's perf_counter uses QPC, like the WASAPI tap.
    # monotonic instead uses GetTickCount64 and must not be used for these PTS.
    clock = time.perf_counter_ns if sys.platform == 'win32' else time.monotonic_ns
    return clock()//1000


def _write(event, **fields):
    print(json.dumps(dict(event=event, **fields), allow_nan=False, separators=(',', ':')), flush=True)


class _ObsView:
    """Read-only browser snapshot of the caption accepted for the Veyra pipe."""

    def __init__(self):
        self.lock = threading.Lock()
        self.state = self.empty()
        self.until = None
        self.size, self.position = 1, 0
        self.radio_label = '电台:\u00a0'
        self.podcast_label = '播客:\u00a0'

    @staticmethod
    def empty(state='SEARCHING'):
        return dict(state=state, audio_id=None, source_text='', translated_text='', source_kind='', is_radio=False)

    def publish(self, source, translation, audio_id, offset_ms, fields):
        with self.lock:
            self.until = fields.get('valid_until_us')
            self.state = self.empty(fields.get('state', 'SEARCHING'))
            self.state['subtitle_offset_ms'] = offset_ms
            if self.until is not None and (source or translation):
                kind = fields.get('source_kind', '')
                self.state.update(audio_id=audio_id, source_text=source, translated_text=translation,
                                  source_kind=kind, is_radio=kind=='radio',
                                  cue_start_seconds=fields.get('cue_start_seconds'),
                                  cue_end_seconds=fields.get('cue_end_seconds'), speaker=fields.get('speaker'))

    def clear(self):
        with self.lock:
            self.until = None
            self.state = self.empty()

    def set_appearance(self, size, position, radio_label=None, podcast_label=None):
        with self.lock:
            if size is not None:
                self.size = size
            if position is not None:
                self.position = position
            if radio_label is not None:
                self.radio_label = radio_label
            if podcast_label is not None:
                self.podcast_label = podcast_label

    def snapshot(self):
        with self.lock:
            expired = self.until is not None and _clock_us() >= self.until
            return dict(self.empty('LOST') if expired else self.state,
                        caption_size=self.size, caption_position=self.position, caption_top=self.position==1,
                        radio_label=self.radio_label, podcast_label=self.podcast_label)


def _start_obs(view):
    try:
        port = int(os.environ.get(OBS_PORT_ENV, OBS_DEFAULT_PORT))
        if not 0 <= port <= 65535:
            raise ValueError
    except ValueError:
        print(f'GameSub OBS disabled: {OBS_PORT_ENV} must be 0–65535.', file=sys.stderr, flush=True)
        return None
    if port == 0:
        return None
    try:
        return Server(view, OBS_HOST, port)
    except (OSError, RuntimeError) as exc:
        print(f'GameSub OBS disabled: could not bind {OBS_HOST}:{port}: {exc}', file=sys.stderr, flush=True)
        return None


class _Stream:
    """Receive/credit audio independently of fingerprint and SQLite work."""

    def __init__(self, cfg, obs=None):
        self.cv = threading.Condition()
        self.obs = obs
        self.epoch = None
        self.generation = 0
        self.offset_ms = 0
        self.closed = False
        self.error = None
        self.blocks = deque()
        self.frames = 0
        self.last_end_us = None
        self.previous_caption = None
        self.presented_cue = None  # (timeline and cue identity, scheduled end in µs)
        self.warmup = round(cfg.warmup*RATE)
        self.interval = round(cfg.interval*RATE)
        self.width = round(cfg.window*RATE)
        self.retained = self.width + MAX_FUTURE_US*RATE//1_000_000

    def _caption(self, *, reason, source='', translation='', audio_id='', **fields):
        valid_until = fields.get('valid_until_us')
        if not (source or translation):
            audio_id = ''
        key = (self.epoch, self.offset_ms, source, translation, audio_id, valid_until,
               fields.get('cue_start_seconds'), fields.get('source_kind'), reason == 'lost')
        if key == self.previous_caption and reason in ('update', 'lost'):
            return
        self.previous_caption = key
        if self.obs is not None:
            self.obs.publish(source, translation, audio_id, self.offset_ms, fields)
        _write('caption', epoch=self.epoch, offset_ms=self.offset_ms, source=source,
               translation=translation, audio_id=audio_id, reason=reason, **fields)

    def _clear(self, reason):
        self.generation += 1
        self.blocks.clear()
        self.frames = 0
        self.last_end_us = None
        self.presented_cue = None
        if self.epoch is not None:
            self._caption(reason=reason, valid_until_us=None, playout_us=None)

    def _receive_audio(self, epoch, playout_us, samples):
        if self.epoch is None:
            self.epoch = epoch
        if epoch != self.epoch:
            return
        now = _clock_us()
        if not now-MAX_AUDIO_AGE_US <= playout_us <= now+MAX_FUTURE_US:
            if self.last_end_us is not None:
                self._clear('stale_pcm')
            return
        if self.last_end_us is not None and (playout_us < self.last_end_us-GAP_US
                                              or playout_us > self.last_end_us+GAP_US):
            self._clear('gap')
        end_us = playout_us + len(samples)*1_000_000//RATE
        if self.last_end_us is not None and end_us <= self.last_end_us:
            self._clear('gap')
        self.last_end_us = end_us
        self.frames += len(samples)
        self.blocks.append((end_us, self.frames, samples))
        while self.blocks and self.frames-self.blocks[0][1] >= self.retained:
            self.blocks.popleft()

    def _accept(self, kind, epoch, playout_us, payload):
        if kind == FrameType.CONFIG:
            if self.epoch is not None and epoch != self.epoch:
                return
            try:
                settings = json.loads(payload) if payload else {}
            except (UnicodeError, ValueError) as exc:
                raise ProtocolError('invalid Config JSON') from exc
            if not isinstance(settings, dict):
                raise ProtocolError('Config must be an object')
            offset = settings.get('offset_ms', self.offset_ms)
            if type(offset) is not int or not -5000 <= offset <= 5000:
                raise ProtocolError('Config offset_ms must be an integer from -5000 to 5000')
            size, position = settings.get('caption_size'), settings.get('caption_position')
            if ('caption_size' in settings and (type(size) is not int or not 0 <= size <= 2)
                    or 'caption_position' in settings and (type(position) is not int or not 0 <= position <= 2)):
                raise ProtocolError('invalid caption size or position')
            radio_label = settings.get('radio_label')
            podcast_label = settings.get('podcast_label')
            if (('radio_label' in settings and not isinstance(radio_label, str))
                    or ('podcast_label' in settings and not isinstance(podcast_label, str))):
                raise ProtocolError('invalid source labels')
            if self.obs is not None and (size is not None or position is not None
                                         or radio_label is not None or podcast_label is not None):
                self.obs.set_appearance(size, position, radio_label, podcast_label)
            if self.offset_ms != offset:
                self.presented_cue = None
                if self.obs is not None:
                    self.obs.clear()
            self.offset_ms = offset
            self.epoch = epoch
        elif kind == FrameType.RESET:
            if self.epoch is None or epoch >= self.epoch:
                self.epoch = epoch
                self._clear('reset')
        elif kind == FrameType.GAP:
            if epoch == self.epoch:
                self._clear('gap')
        elif kind == FrameType.AUDIO:
            samples = np.frombuffer(payload, dtype='<f4')
            if not np.isfinite(samples).all():
                raise ProtocolError('Audio contains nonfinite PCM')
            self._receive_audio(epoch, playout_us, samples)
            # Refund each consumed Audio payload regardless of whether it is
            # from the current epoch. Recognition does not hold this credit.
            _write('credit', bytes=len(payload))

    def read(self, fd):
        reason = 'eof'
        error = None
        try:
            while (frame := _read_frame(fd)) is not None:
                if frame[0] == FrameType.QUIT:
                    reason = 'quit'
                    break
                with self.cv:
                    self._accept(*frame)
                    self.cv.notify()
        except (OSError, ProtocolError) as exc:
            reason, error = 'error', exc
        finally:
            with self.cv:
                self.closed, self.error = True, error
                try:
                    self._clear(reason)
                finally:
                    self.cv.notify()

    def window(self, now_us, consumed):
        """Capture the newest complete window scheduled to have played."""
        parts = []
        end_us = count = size = 0
        for block_end, block_count, samples in reversed(self.blocks):
            if not parts:
                # The Veyra timestamp already includes its audio-sync compensation.
                # Do not lock/publish a window before its scheduled playout.
                if block_end > now_us:
                    continue
                if (now_us-block_end > MAX_AUDIO_AGE_US or block_count < self.warmup
                        or block_count-consumed < self.interval):
                    return None
                end_us, count = block_end, block_count
            parts.append(samples[-(self.width-size):])
            size += len(parts[-1])
            if size >= self.width:
                break
        return (parts, end_us, count) if size >= self.warmup else None

    def publish(self, display, now_us):
        if self.epoch is None:
            return
        now = now_us/1_000_000
        # The receiver updates this value under cv. Apply it on the publisher
        # thread so cue selection and expiry always use the same setting.
        display.offset = self.offset_ms/1000
        snapshot = display.snapshot(now)
        line = display.line
        cue = ((line.revision, line.audio_id, snapshot['cue_start_seconds'], snapshot['cue_end_seconds'])
               if snapshot['source_text'] or snapshot['translated_text'] else None)
        old_cue, old_end = self.presented_cue or (None, 0)
        if now_us < old_end and cue != old_cue:
            # Recognition may lose or switch tracks while a line is on screen.
            # The visible line keeps its own deadline; never queue stale cues.
            return
        if cue is not None and not (cue == old_cue and now_us >= old_end):
            cue_end = line.stamp + snapshot['cue_end_seconds']-line.pos-display.offset
            valid_until = round(cue_end*1_000_000)
            if cue == old_cue:
                # A small clock correction must not cut this line short or bring
                # it back after it has ended. A confirmed replay has a new revision.
                valid_until = max(valid_until, old_end)
            if valid_until > now_us:
                self.presented_cue = cue, valid_until
                self._caption(reason='update', source=snapshot['source_text'], translation=snapshot['translated_text'],
                              audio_id=snapshot['audio_id'], state=snapshot['state'], valid_until_us=valid_until,
                              playout_us=round(snapshot['capture_timestamp']*1_000_000),
                              offset_seconds=snapshot['offset_seconds'], matched_offset_seconds=snapshot['matched_offset_seconds'],
                              cue_start_seconds=snapshot['cue_start_seconds'], cue_end_seconds=snapshot['cue_end_seconds'],
                              speaker=snapshot['speaker'], confidence=snapshot['confidence'],
                              source_kind=snapshot['source_kind'])
                return
        reason = 'lost' if snapshot['state'] == 'LOST' else 'update'
        self._caption(reason=reason, state=snapshot['state'], valid_until_us=None, playout_us=None)


def _serve(lib, fd):
    obs = _ObsView()
    server = _start_obs(obs)
    try:
        _serve_stream(lib, fd, obs if server else None)
    finally:
        if server:
            obs.clear()
            server.close()


def _serve_stream(lib, fd, obs):
    cfg = lib.cfg
    display = Display()
    engine = Engine(lib, display)
    stream = _Stream(cfg, obs)
    _write('ready')
    threading.Thread(target=stream.read, args=(fd,), daemon=True).start()
    generation = consumed = 0
    while True:
        with stream.cv:
            if stream.closed:
                if stream.error:
                    raise stream.error
                return
            if generation != stream.generation:
                engine.reset()
                generation, consumed = stream.generation, 0
            now_us = _clock_us()
            window = stream.window(now_us, consumed)
            if not window:
                stream.publish(display, now_us)
                stream.cv.wait(timeout=.025)
                continue
        parts, end_us, consumed = window
        y = mono(np.concatenate(parts[::-1]), RATE, cfg.rate)
        engine.step(y, end_us/1_000_000)
        with stream.cv:
            if not stream.closed and generation == stream.generation:
                stream.publish(display, _clock_us())


def run(db, config_path):
    fd = sys.stdin.fileno()
    if sys.platform == 'win32':
        import msvcrt
        msvcrt.setmode(fd, os.O_BINARY)
    lib = None
    try:
        lib = Library(db, Config.load(config_path), readonly=True)
        if not lib.tracks:
            raise ValueError('empty GameSub library')
        _serve(lib, fd)
    except BrokenPipeError:
        return 0
    except Exception as exc:
        _write('error', message=str(exc))
        return 2 if isinstance(exc, ProtocolError) else 1
    finally:
        if lib is not None:
            lib.db.close()
    return 0
