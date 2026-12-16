"""A small, independent matched filter for GTA6 pursuit-ending sounds."""
import math
import sqlite3
from contextlib import closing
from dataclasses import dataclass

import numpy as np
from scipy.signal import butter, correlate, sosfiltfilt

from .fingerprint import mono


RATE = 2400
LOOKBACK = 2.8
MIN_CORRELATION = .74
MIN_HALF_CORRELATION = .72
MIN_CONFIRM_CORRELATION = .60
_SOS = butter(3, (110, 220), btype='bandpass', fs=RATE, output='sos')
_CONFIRM_SOS = butter(3, (185, 350), btype='bandpass', fs=RATE, output='sos')


def _filter(samples, sos):
    return sosfiltfilt(sos, samples).astype(np.float32)


def _norm(v):
    return float(np.linalg.norm(v))


def _correlation(a, b):
    return float(np.dot(a, b))/max(_norm(a)*_norm(b), 1e-8)


@dataclass(frozen=True)
class Template:
    id: str
    event: str
    pcm: np.ndarray
    confirm: np.ndarray


class PoliceResetAudio:
    def __init__(self, templates):
        self.templates = templates
        self.reset()

    @classmethod
    def load(cls, path):
        try:
            with closing(sqlite3.connect(path.resolve().as_uri()+'?mode=ro', uri=True)) as db:
                version, = db.execute('PRAGMA user_version').fetchone()
                if version != 1:
                    raise ValueError('unsupported police reset audio bank version')
                rows = db.execute('SELECT id, event, rate, length(pcm), CASE WHEN length(pcm) <= ? THEN pcm END '
                                  'FROM police_reset_template ORDER BY id LIMIT 5', (RATE*2*4,)).fetchall()
            if not 1 <= len(rows) <= 4:
                raise ValueError('expected 1–4 police reset templates')
            templates = []
            for name, event, rate, length, raw in rows:
                if not name or event not in ('wasted','busted') or rate != RATE or not isinstance(raw, bytes) or length % 4 or not RATE*2 <= length <= RATE*8:
                    raise ValueError('invalid police reset template')
                pcm = np.frombuffer(raw, dtype='<f4')
                if not np.isfinite(pcm).all() or np.max(np.abs(pcm)) > 1:
                    raise ValueError('invalid police reset PCM sample')
                filtered = _filter(pcm, _SOS)
                confirm = _filter(pcm, _CONFIRM_SOS)
                if min(_norm(filtered), _norm(confirm)) < 1e-4:
                    raise ValueError('silent police reset template')
                templates.append(Template(name, event, filtered, confirm))
            return cls(tuple(templates))
        except sqlite3.Error as exc:
            raise ValueError(f'cannot read police reset bank {path.name}: {exc}') from exc

    def reset(self):
        self.last_hit = -math.inf

    def candidates(self, samples, rate, end, channel_mask=0, *, diagnostics=False):
        """At the same lag, require a match in both frequency bands and both halves."""
        recent = samples[-round(LOOKBACK*rate):]
        if recent.ndim == 2 and recent.shape[1] == 2:
            recent = (recent[:,0]+recent[:,1])*.5
        y = mono(recent, rate, RATE, channel_mask)
        if len(y) < min(len(t.pcm) for t in self.templates):
            return
        low = _filter(y, _SOS)
        confirm = None
        energy = np.concatenate(([0.], np.cumsum(np.square(low), dtype=np.float64)))
        for template in self.templates:
            ref = template.pcm
            width = len(ref)
            if len(y) < width:
                continue
            denom = _norm(ref)*np.sqrt(np.maximum(energy[width:]-energy[:-width], 1e-8))
            whole = correlate(low, ref, mode='valid', method='fft')/denom
            ix = int(np.argmax(whole))
            score = float(whole[ix])
            if score < MIN_CORRELATION and not diagnostics:
                continue
            clip = low[ix:ix+width]
            mid = width//2
            left = _correlation(clip[:mid], ref[:mid])
            right = _correlation(clip[mid:], ref[mid:])
            if min(left,right) < MIN_HALF_CORRELATION and not diagnostics:
                continue
            if confirm is None:
                confirm = _filter(y, _CONFIRM_SOS)
            second_band = _correlation(confirm[ix:ix+width], template.confirm)
            yield (template.id, template.event, end-(len(y)-ix-width)/RATE, score, left, right, second_band)

    def observe(self, samples, rate, end, channel_mask=0):
        hits = [(stamp,event) for _,event,stamp,score,left,right,second in self.candidates(samples, rate, end, channel_mask)
                if stamp > self.last_hit+2.0 and score >= MIN_CORRELATION
                and min(left,right) >= MIN_HALF_CORRELATION and second >= MIN_CONFIRM_CORRELATION]
        if not hits:
            return None
        self.last_hit,event = max(hits)
        return self.last_hit,event
