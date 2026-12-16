"""GameSub VASR sidecar: legacy mono or negotiated native multichannel PCM."""

from collections import deque
from enum import IntEnum
import json
import os
import struct
import sys
import threading
import time

import numpy as np

from .config import Config, MISSION_SEARCH_INTERVAL
from .fingerprint import Library, resample_audio
from .live import Display, Engine
from .media_balance import MEDIA_CHANNELS
from .web import Server


class FrameType(IntEnum):
    CONFIG = 1
    RESET = 2
    AUDIO = 3
    QUIT = 4
    GAP = 5


HEADER = struct.Struct('<IIQqII')
MAGIC = 0x52534156
PROTOCOL_VERSION = 1
AUDIO_PROTOCOL_VERSION = 2
MAX_PAYLOAD = 16384
RATE = 16000
MAX_AUDIO_AGE_US = 500_000
# Tap-only capture can schedule PCM up to 1500 ms ahead (CaptureAudioSession's
# automatic compensation). Keep that audio plus headroom; still match only
# windows whose scheduled playback time has passed.
MAX_FUTURE_US = 2_000_000
GAP_US = 120_000
TOLERATED_FORWARD_GAP_US = 300_000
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


def _police_reading_us(source, translation):
    # A long line may need more reading time than its recording provides.
    return round(min(60., max(4., 2.5+len((translation or source).strip())/4))*1_000_000)


class _PoliceCaptionStack:
    """Retain displayed utterances independently of the live recognition lanes."""

    limit = 3
    # Allow for the reveal (360 ms) and delivery before the full reading time.
    reveal_allowance_us = 450_000

    def __init__(self):
        self.visible = []
        self.recent_cues = {}

    def update(self, captions, now_us):
        self.visible = [c for c in self.visible if c['valid_until_us'] > now_us]
        self.recent_cues = {key: cue for key, cue in self.recent_cues.items()
                            if cue[0] > now_us}
        other = []
        for cue in captions:
            identity = cue.get('presentation_id')
            if cue.get('source_kind') != 'police' or not identity:
                other.append(cue)
                continue
            key = cue['audio_id'], identity
            end = cue['valid_until_us']
            if key in self.recent_cues or end <= now_us:
                continue
            span = cue['audio_id'], cue.get('cue_start_seconds'), cue.get('cue_end_seconds')
            start = cue['police_started_us']
            # A short evidence gap can change the tracking revision without a
            # new utterance. Use the same 160 ms origin tolerance as recognition.
            same_start = next((old_start for _, old_span, old_start in self.recent_cues.values()
                               if old_span == span and abs(old_start-start) < 160_000), None)
            if same_start is not None:
                # Keep the original anchor even if the re-lock shifts a little.
                self.recent_cues[key] = (end, span, same_start)
                continue
            # Remember this occurrence if newer speech displaces it. A re-lock
            # can neither reopen it nor renew its display deadline.
            deadline = max(end, now_us + cue['police_dwell_us'] + self.reveal_allowance_us)
            self.recent_cues[key] = (deadline, span, start)
            self.visible.insert(0, dict(cue, valid_until_us=deadline))
        # Audio start is stable even if two lanes confirm in a different order.
        self.visible.sort(key=lambda c: c['police_started_us'], reverse=True)
        del self.visible[self.limit:]
        return other + self.visible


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
                if 'channels' in fields:
                    self.state['channels'] = fields['channels']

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

    def __init__(self, cfg, obs=None, *, stack_police=False):
        self.cv = threading.Condition()
        self.obs = obs
        self.epoch = None
        self.generation = 0
        self.offset_ms = 0
        self.media_stereo_filter = True
        self.npc_mode = 'precision'
        self.npc_mode_revision = 0
        self.closed = False
        self.error = None
        self.blocks = deque()
        self.frames = 0
        self.focus_consumed = 0
        self.pcm_segment = 0
        self.last_end_us = None
        self.previous_caption = None
        self.previous_music = None
        self.previous_police = None
        self.presented_cue = None  # (timeline and cue identity, scheduled end in µs)
        self.presented_police = None
        self.police_stack = _PoliceCaptionStack() if stack_police else None
        self.rate, self.audio_channels, self.channel_mask = RATE, 1, 4
        self.audio_protocol = PROTOCOL_VERSION
        self.configure_window(cfg)

    def configure_window(self, cfg):
        self.cfg = cfg
        self.warmup = round(cfg.warmup*self.rate)
        self.interval = max(1, round(cfg.interval*self.rate))
        self.focus_interval = max(1, round(MISSION_SEARCH_INTERVAL*self.rate))
        self.width = round(cfg.window*self.rate)
        self.retained = self.width + MAX_FUTURE_US*self.rate//1_000_000

    def _music(self, music, reason='update'):
        if music is None and self.previous_music is None:
            return
        from .music import presentation_key
        key = (self.epoch, self.offset_ms, self.npc_mode, self.npc_mode_revision, presentation_key(music))
        if key == self.previous_music:
            return
        self.previous_music = key
        _write('music', epoch=self.epoch, offset_ms=self.offset_ms, npc_mode=self.npc_mode,
               npc_mode_revision=self.npc_mode_revision, music=music, reason=reason)

    def _police(self, status, reason='update'):
        key=(self.epoch,self.offset_ms,self.npc_mode,self.npc_mode_revision,
             json.dumps(status,sort_keys=True,separators=(',',':')))
        if status is None and self.previous_police is None:
            return
        if key==self.previous_police:
            return
        self.previous_police=key
        _write('police',epoch=self.epoch,offset_ms=self.offset_ms,npc_mode=self.npc_mode,
               npc_mode_revision=self.npc_mode_revision,status=status,reason=reason)

    def _caption(self, *, reason, source='', translation='', audio_id='', **fields):
        # The subtitle supplies affiliation for military lines without police
        # dispatch metadata. Keep it separate from police state aggregation.
        roles = ('military', 'air_unit')
        if fields.get('source_kind') == 'police' and fields.get('speaker') in roles:
            fields['speaker_role'] = fields['speaker']
        if 'channels' in fields:
            fields['channels'] = [dict(c, speaker_role=c['speaker'])
                if c.get('source_kind') == 'police' and c.get('speaker') in roles else c
                for c in fields['channels']]
        valid_until = fields.get('valid_until_us')
        if not (source or translation):
            audio_id = ''
        key = (self.epoch, self.offset_ms, self.npc_mode, self.npc_mode_revision, source, translation, audio_id, valid_until,
               fields.get('cue_start_seconds'), fields.get('source_kind'), reason == 'lost',
               fields.get('presentation_id'), tuple((c.get('channel'),c.get('presentation_id'),c.get('valid_until_us'))
                   for c in fields.get('channels', [])))
        if key == self.previous_caption and reason in ('update', 'lost'):
            return
        self.previous_caption = key
        if self.obs is not None:
            self.obs.publish(source, translation, audio_id, self.offset_ms, fields)
        _write('caption', epoch=self.epoch, offset_ms=self.offset_ms, npc_mode=self.npc_mode, npc_mode_revision=self.npc_mode_revision, source=source,
               translation=translation, audio_id=audio_id, reason=reason, **fields)

    def _publish_caption(self, now_us, *, reason='update', source='', translation='', audio_id='', **fields):
        if self.police_stack is None:
            self._caption(reason=reason, source=source, translation=translation, audio_id=audio_id, **fields)
            return
        channels = fields.get('channels')
        if channels is None:
            if fields.get('source_kind') != 'police' and not self.police_stack.visible:
                self._caption(reason=reason, source=source, translation=translation, audio_id=audio_id, **fields)
                return
            channels = [dict(fields, channel='police' if fields.get('source_kind') == 'police' else
                             fields.get('source_kind', ''), audio_id=audio_id, source_text=source,
                             translated_text=translation, capture_timestamp=fields['playout_us']/1e6)] if source or translation else []
        stacked = self.police_stack.update(channels, now_us)
        if stacked == channels and not self.police_stack.visible:
            self._caption(reason=reason, source=source, translation=translation, audio_id=audio_id, **fields)
            return
        # The worker sends each removal separately. The host's outer expiry
        # guards the whole snapshot; using the first deadline would clear survivors.
        self._caption(reason=reason, source='\n'.join(c['source_text'] for c in stacked),
                      translation='\n'.join(c['translated_text'] or c['source_text'] for c in stacked),
                      audio_id=json.dumps([(c['channel'],c['audio_id']) for c in stacked], separators=(',', ':')) if stacked else '',
                      state='LOCKED' if stacked else 'SEARCHING',
                      source_kind=stacked[0]['source_kind'] if len(stacked)==1 else 'mixed',
                      **({key: stacked[0].get(key) for key in ('cue_start_seconds', 'cue_end_seconds', 'speaker')}
                         if len(stacked)==1 else {}),
                      valid_until_us=max((c['valid_until_us'] for c in stacked), default=None),
                      playout_us=round(max((c['capture_timestamp'] for c in stacked), default=now_us/1e6)*1e6),
                      channels=stacked)

    def _reset_caption_stack(self):
        if self.police_stack is not None:
            self.police_stack = _PoliceCaptionStack()

    def _clear(self, reason):
        self._reset_caption_stack()
        self.generation += 1
        self.blocks.clear()
        self.frames = 0
        self.focus_consumed = 0
        self.pcm_segment = 0
        self.last_end_us = None
        self.presented_cue = None
        self.presented_police = None
        if self.epoch is not None:
            self._caption(reason=reason, valid_until_us=None, playout_us=None)
            self._music(None, reason)
            self._police(None, reason)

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
        if self.last_end_us is not None:
            gap = playout_us - self.last_end_us
            if gap < -GAP_US or gap > TOLERATED_FORWARD_GAP_US:
                self._clear('gap')
            elif gap > GAP_US:
                # Leave a hole in the sample cursor so incremental consumers
                # restart their PCM window. Keep the clock and confirmed match.
                # The old segment can still be queried until it plays out.
                self.frames += round(gap*self.rate/1_000_000)
                self.pcm_segment = self.frames
        end_us = playout_us + len(samples)*1_000_000//self.rate
        if self.last_end_us is not None and end_us <= self.last_end_us:
            self._clear('gap')
        self.last_end_us = end_us
        self.frames += len(samples)
        self.blocks.append((end_us, self.frames, self.pcm_segment, samples))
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
            protocol = settings.get('protocol', self.audio_protocol)
            if type(protocol) is not int or protocol not in (PROTOCOL_VERSION, AUDIO_PROTOCOL_VERSION):
                raise ProtocolError(f'unsupported audio protocol: {protocol!r}')
            rate, channels, mask = RATE, 1, 4
            if protocol == AUDIO_PROTOCOL_VERSION:
                current = self.audio_protocol == AUDIO_PROTOCOL_VERSION
                rate = settings.get('sample_rate', self.rate if current else None)
                channels = settings.get('channels', self.audio_channels if current else None)
                mask = settings.get('channel_mask', self.channel_mask if current else None)
                fmt = settings.get('sample_format', 'f32le' if current else None)
                if (type(rate) is not int or not 6000 <= rate <= 192000
                        or type(channels) is not int or not 1 <= channels <= 8
                        or type(mask) is not int or mask <= 0 or mask & ~0x3ffff
                        or mask.bit_count() != channels or fmt != 'f32le'):
                    raise ProtocolError('unsupported audio protocol 2 PCM format')
            offset = settings.get('offset_ms', self.offset_ms)
            if type(offset) is not int or not -5000 <= offset <= 5000:
                raise ProtocolError('Config offset_ms must be an integer from -5000 to 5000')
            filter_stereo = settings.get('media_stereo_filter', self.media_stereo_filter)
            if type(filter_stereo) is not bool:
                raise ProtocolError('Config media_stereo_filter must be a boolean')
            mode = settings.get('npc_mode', self.npc_mode)
            if mode not in ('precision', 'completion'):
                raise ProtocolError('Config npc_mode must be precision or completion')
            revision = settings.get('npc_mode_revision', self.npc_mode_revision+int(mode != self.npc_mode))
            if type(revision) is not int or not 0 <= revision < 2**63:
                raise ProtocolError('Config npc_mode_revision must be a nonnegative integer')
            if revision < self.npc_mode_revision:
                return
            size, position = settings.get('caption_size'), settings.get('caption_position')
            if ('caption_size' in settings and (type(size) is not int or not 0 <= size <= 2)
                    or 'caption_position' in settings and (type(position) is not int or not 0 <= position <= 2)):
                raise ProtocolError('invalid caption size or position')
            radio_label = settings.get('radio_label')
            podcast_label = settings.get('podcast_label')
            if (('radio_label' in settings and not isinstance(radio_label, str))
                    or ('podcast_label' in settings and not isinstance(podcast_label, str))):
                raise ProtocolError('Config source labels must be strings')
            if self.obs is not None and (size is not None or position is not None
                                         or radio_label is not None or podcast_label is not None):
                self.obs.set_appearance(size, position, radio_label, podcast_label)
            if self.offset_ms != offset:
                self._reset_caption_stack()
                self.presented_cue = None
                self.presented_police = None
                if self.obs is not None:
                    self.obs.clear()
            if mode != self.npc_mode or revision != self.npc_mode_revision:
                self.npc_mode = mode
                self.npc_mode_revision = revision
                self.previous_caption = None
                if self.obs is not None:
                    self.obs.clear()
            if (rate, channels, mask) != (self.rate, self.audio_channels, self.channel_mask):
                self._clear('audio_format')
                self.rate, self.audio_channels, self.channel_mask = rate, channels, mask
                self.configure_window(self.cfg)
            self.audio_protocol = protocol
            self.offset_ms = offset
            self.media_stereo_filter = filter_stereo
            self.epoch = epoch
        elif kind == FrameType.RESET:
            if self.epoch is None or epoch >= self.epoch:
                self.epoch = epoch
                self._clear('reset')
        elif kind == FrameType.GAP:
            if epoch == self.epoch:
                self._clear('gap')
        elif kind == FrameType.AUDIO:
            if self.epoch is not None and epoch != self.epoch:
                _write('credit', bytes=len(payload))
                return
            if len(payload) % (4*self.audio_channels):
                raise ProtocolError('Audio requires whole interleaved PCM frames')
            samples = np.frombuffer(payload, dtype='<f4')
            if not np.isfinite(samples).all():
                raise ProtocolError('Audio contains nonfinite PCM')
            if self.audio_channels > 1:
                samples = samples.reshape(-1, self.audio_channels)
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

    def window(self, now_us, consumed, *, interval=None):
        """Capture the newest complete window scheduled to have played."""
        if interval is None:
            interval = self.interval
        parts = []
        end_us = count = size = segment = 0
        selected = False
        for block_end, block_count, block_segment, samples in reversed(self.blocks):
            if not selected:
                # The Veyra timestamp already includes its audio-sync compensation.
                # Do not lock/publish a window before its scheduled playout.
                if block_end > now_us:
                    continue
                count = block_count
                if self.audio_protocol == AUDIO_PROTOCOL_VERSION:
                    # A slow query may skip a grid point, but must never move
                    # every later STFT window according to its completion time.
                    count -= count % interval
                if count-block_segment < self.warmup or count-consumed < interval:
                    return None
                segment = block_segment
                selected = True
            elif block_segment != segment:
                break
            trim = max(0, block_count-count)
            if trim >= len(samples):
                continue
            stop = len(samples)-trim
            if not parts:
                end_us = block_end-trim*1_000_000//self.rate
                if now_us-end_us > MAX_AUDIO_AGE_US:
                    return None
            parts.append(samples[max(0, stop-(self.width-size)):stop])
            size += len(parts[-1])
            if size >= self.width:
                break
        return (parts, end_us, count, segment) if size >= self.warmup else None

    def submit_focus(self, channels, now_us, consumed):
        # Faster shared capture already supplies intermediate windows through
        # Channel.submit. Otherwise borrow played PCM without advancing the
        # normal cursor or submitting extra work to any other channel.
        if self.interval <= self.focus_interval:
            return
        for channel in channels:
            if not getattr(channel, 'mission_waiting', False):
                continue
            extra = self.window(now_us, max(consumed, self.focus_consumed), interval=self.focus_interval)
            if extra:
                from .multi import AudioWindow
                parts, end_us, self.focus_consumed, _ = extra
                channel.submit_focus(AudioWindow(np.concatenate(parts[::-1]), self.rate,
                                                 end_us/1e6, self.channel_mask))
            return

    def publish(self, display, now_us):
        if self.epoch is None:
            return
        now = now_us/1_000_000
        # The receiver updates this value under cv. Apply it on the publisher
        # thread so cue selection and expiry always use the same setting.
        display.offset = self.offset_ms/1000
        snapshot = display.snapshot(now, filter_stereo=self.media_stereo_filter)
        self._music(snapshot.get('music'))
        if (reason := snapshot.get('police_reset')):
            self._police(None, reason=reason)
        self._police(snapshot.get('police_status'))
        if 'captions' in snapshot:
            captions = snapshot['captions']
            self._publish_caption(now_us, source=snapshot['source_text'], translation=snapshot['translated_text'],
                          audio_id=snapshot['audio_id'], state=snapshot['state'],
                          valid_until_us=snapshot['valid_until_us'],
                          playout_us=round(max((c['capture_timestamp'] for c in captions), default=now)*1e6),
                          source_kind=captions[0].get('source_kind', captions[0]['channel']) if len(captions)==1 else 'mixed',
                          channels=captions)
            return
        line = display.line
        if (self.media_stereo_filter and display.media_stereo_suppressed
                and (getattr(display, 'source_kind', '') in MEDIA_CHANNELS
                     or getattr(display, 'music', None) is not None)
                and self.presented_police is None):
            # A legacy caption's reading hold cannot bypass a current media
            # rejection. Preserve its recognizer clock for balanced playback.
            self.presented_cue = None
            self._publish_caption(now_us, reason='media_stereo', state='SEARCHING',
                                  valid_until_us=None, playout_us=None)
            return
        if (not (snapshot['source_text'] or snapshot['translated_text'])
                and getattr(display, 'source_kind', '') == 'police'
                and line.state == 'LOCKED' and line.match is not None
                and 0 <= now-line.match.capture_timestamp <= MAX_AUDIO_AGE_US/1e6):
            # A short source may first lock at its final sample. Select its
            # last cue for reading without changing the actual match/PTS.
            terminal = display.duration
            if display.cues:
                # The stored cue ends at the source rate; the track duration
                # may round up by one sample at the fingerprint rate.
                last_end = display.cues[-1][1]
                if 0 <= terminal-last_end <= 1/self.cfg.rate:
                    terminal = last_end
            cue_time = min(line.match.capture_timestamp,
                           line.stamp + terminal-line.pos-1e-6)
            snapshot = display.snapshot(cue_time)
        cue = ((line.revision, line.audio_id, snapshot['cue_start_seconds'], snapshot['cue_end_seconds'])
               if snapshot['source_text'] or snapshot['translated_text'] else None)
        old_cue, old_end = self.presented_cue or (None, 0)
        if self.presented_police is not None and now_us < old_end and (cue is None or cue == old_cue):
            self._publish_caption(now_us, **self.presented_police)
            return
        if (now_us < old_end and cue != old_cue and self.presented_police is None
                and not (self.police_stack is not None and snapshot.get('source_kind') == 'police')):
            # Recognition may lose or switch tracks while a line is on screen.
            # The visible line keeps its own deadline; never queue stale cues.
            return
        if cue is not None and not (cue == old_cue and now_us >= old_end):
            cue_end = line.stamp + snapshot['cue_end_seconds']-line.pos-display.offset
            valid_until = round(cue_end*1_000_000)
            police = snapshot['source_kind'] == 'police'
            if police:
                voice_us = round((snapshot['cue_end_seconds'] - snapshot['cue_start_seconds']) * 1e6)
                dwell_us = max(voice_us + 2_000_000,
                               _police_reading_us(snapshot['source_text'], snapshot['translated_text']))
                valid_until = max(valid_until, now_us + dwell_us)
            if cue == old_cue:
                # A small clock correction must not cut this line short or bring
                # it back after it has ended. A confirmed replay has a new revision.
                valid_until = max(valid_until, old_end)
            if valid_until > now_us:
                self.presented_cue = cue, valid_until
                fields = dict(source=snapshot['source_text'], translation=snapshot['translated_text'],
                              audio_id=snapshot['audio_id'], state=snapshot['state'], valid_until_us=valid_until,
                              playout_us=round(snapshot['capture_timestamp']*1_000_000),
                              offset_seconds=snapshot['offset_seconds'], matched_offset_seconds=snapshot['matched_offset_seconds'],
                              cue_start_seconds=snapshot['cue_start_seconds'], cue_end_seconds=snapshot['cue_end_seconds'],
                              speaker=snapshot['speaker'], confidence=snapshot['confidence'],
                              source_kind=snapshot['source_kind'],
                              speaker_role=(getattr(display,'police_report',None) or {}).get('speaker_role','')
                                  if (getattr(display,'police_report',None) or {}).get('asset_id')==snapshot['audio_id'] else '')
                self.presented_police = dict(fields, presentation_id=json.dumps(cue, separators=(',', ':')),
                    police_dwell_us=dwell_us,
                    police_started_us=round((line.match.capture_timestamp-line.match.offset_seconds
                        + snapshot['cue_start_seconds']-display.offset)*1e6)) if police else None
                self._publish_caption(now_us, **(self.presented_police or fields))
                return
        self.presented_police = None
        reason = 'lost' if snapshot['state'] == 'LOST' else 'update'
        self._publish_caption(now_us, reason=reason, state=snapshot['state'], valid_until_us=None, playout_us=None)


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
    from .multi import AudioWindow
    cfg = lib.cfg
    lib.media_stereo = True
    display = Display()
    engine = Engine(lib, display)
    stream = _Stream(cfg, obs, stack_police=True)
    language = getattr(lib, 'subtitle_language', 'zh-Hans')
    _write('ready', protocol=PROTOCOL_VERSION, audio_protocols=[PROTOCOL_VERSION, AUDIO_PROTOCOL_VERSION],
           **({'language': language} if language != 'zh-Hans' else {}))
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
            rate = stream.rate
            channel_mask = stream.channel_mask
            if not window:
                stream.publish(display, now_us)
                stream.cv.wait(timeout=.025)
                continue
        parts, end_us, consumed, _ = window
        lib.audio_channel_mask = channel_mask
        samples = np.concatenate(parts[::-1])
        y = resample_audio(samples, rate, cfg.rate)
        lib.query_cache = AudioWindow(samples, rate, end_us/1_000_000, channel_mask)
        try:
            engine.step(y, end_us/1_000_000)
        finally:
            lib.query_cache = None
        with stream.cv:
            if not stream.closed and generation == stream.generation:
                stream.publish(display, _clock_us())


def _serve_resources(resources, fd, manifest=None, language='zh-Hans', path_issues=None, language_roots=()):
    from .multi import MultiEngine
    from .resources import capture_config, load_resources
    obs = _ObsView()
    server = _start_obs(obs)
    engine = MultiEngine(resources)
    def cadence(resources):
        cfg=capture_config(resources)
        broadcast = next((c for c in getattr(engine,'channels',()) if getattr(c,'broadcast',None)), None)
        if broadcast is not None:
            from dataclasses import replace
            cfg=replace(cfg, interval=min(cfg.interval,broadcast.interval), warmup=min(cfg.warmup,broadcast.warmup))
        if getattr(getattr(engine,'provider',None),'fast_scan',False):
            from dataclasses import replace
            # Only the police discovery owner examines the extra ticks.
            # The other channels retain their own independent resource intervals.
            return replace(cfg,interval=min(.125,cfg.interval))
        return cfg
    stream = _Stream(cadence(resources), obs if server else None, stack_police=True)
    try:
        _write('ready', protocol=PROTOCOL_VERSION, audio_protocols=[PROTOCOL_VERSION, AUDIO_PROTOCOL_VERSION],
               channels=[r.id for r in resources], npc_modes=['precision', 'completion'],
               reports_resource_status=True, language=language)
        threading.Thread(target=stream.read, args=(fd,), daemon=True).start()
        generation = consumed = 0
        errors = {}
        reported_status = None
        last_check = 0.
        manifest_stamp = manifest.stat().st_mtime_ns if manifest else None
        path_issues = path_issues or []
        while True:
            if manifest and time.monotonic()-last_check >= 1:
                last_check = time.monotonic()
                try:
                    stamp = manifest.stat().st_mtime_ns
                    if stamp != manifest_stamp or path_issues:
                        revised_issues = []
                        revised = load_resources(manifest, language, issues=revised_issues, language_roots=language_roots)
                        changed = bool(revised) and revised != [c.resource for c in engine.channels]
                        if changed:
                            engine.reconfigure(revised)
                            with stream.cv:
                                stream.configure_window(cadence(revised))
                                stream._reset_caption_stack()
                        if revised and (changed or stamp != manifest_stamp):
                            _write('resources_reloaded', channels=[r.id for r in revised])
                        manifest_stamp = stamp
                        path_issues = revised_issues
                except (OSError, ValueError, KeyError, TypeError, RuntimeError) as exc:
                    issue = dict(channel='manifest', message=str(exc))
                    if path_issues != [issue]:
                        _write('resource_error', **issue)
                    path_issues = [issue]
            with stream.cv:
                if stream.closed:
                    if stream.error:
                        raise stream.error
                    return
                if (engine.npc_mode, engine.npc_mode_revision) != (stream.npc_mode, stream.npc_mode_revision):
                    engine.set_npc_mode(stream.npc_mode, stream.npc_mode_revision)
                if generation != stream.generation:
                    engine.reset()
                    generation, consumed = stream.generation, 0
                now_us = _clock_us()
                window = stream.window(now_us, consumed)
                if window:
                    parts, end_us, consumed, segment = window
                    engine.submit(np.concatenate(parts[::-1]), stream.rate, end_us/1e6, stream.channel_mask,
                                  sample_end=consumed, pcm_segment=segment)
                else:
                    stream.submit_focus(engine.channels, now_us, consumed)
                stream.publish(engine, now_us)
                channel_issues = []
                loaded = loading = 0
                for channel in engine.channels:
                    opened = channel.ready.is_set()
                    issue = channel.error
                    if issue:
                        channel_issues.append(dict(channel=channel.resource.id, message=issue))
                        if errors.get(channel.resource.id) != issue:
                            errors[channel.resource.id] = issue
                            _write('resource_error', **channel_issues[-1])
                    elif opened:
                        loaded += 1
                    else:
                        loading += 1
                status = dict(loaded=loaded, loading=loading, issues=path_issues + channel_issues, language=language)
                if not (loaded or loading):
                    _write('error', message='All recognition resources failed to load or query', issues=status['issues'])
                    return 1
                if status != reported_status:
                    _write('resource_status', **status)
                    reported_status = status
                stream.cv.wait(timeout=.025)
    finally:
        engine.close()
        if server:
            obs.clear()
            server.close()


def run(db, config_path, resources_path=None, language='zh-Hans', *, language_roots=()):
    fd = sys.stdin.fileno()
    if sys.platform == 'win32':
        import msvcrt
        msvcrt.setmode(fd, os.O_BINARY)
    lib = None
    try:
        if resources_path:
            from .resources import load_resources
            from pathlib import Path
            issues = []
            try:
                resources = load_resources(resources_path, language, issues=issues, language_roots=language_roots)
            except (OSError, ValueError, KeyError, TypeError) as exc:
                _write('error', message=str(exc), issues=[dict(channel='manifest', message=str(exc))])
                return 1
            if not resources:
                _write('error', message='No recognition resources available', issues=issues)
                return 1
            return _serve_resources(resources, fd, Path(resources_path), language, issues, language_roots) or 0
        else:
            from .resources import _source_only
            lib = Library(db, Config.load(config_path), readonly=True)
            lib.subtitle_language = language
            lib.subtitle_source_only = _source_only(lib.db, language)
            if not lib.tracks:
                raise ValueError('empty GameSub library')
            lib.db.execute('SELECT n,a,b,src,zh,speaker FROM cue LIMIT 0')
            _serve(lib, fd)
    except BrokenPipeError:
        return 0
    except Exception as exc:
        _write('error', message=str(exc))
        return 2 if isinstance(exc, ProtocolError) else 1
    finally:
        if lib is not None:
            lib.close()
    return 0
