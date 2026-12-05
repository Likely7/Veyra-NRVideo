"""Group discovery by purpose; acoustic work is keyed by actual PCM and feature rule."""
from collections import OrderedDict
from concurrent.futures import Future
from math import gcd
from functools import lru_cache
import threading
import numpy as np
from scipy.signal import resample_poly


def group_channels(channels):
    groups = {'police': [], 'npc': [], 'radio': []}
    for ch in channels:
        r = ch.resource
        name = ('police' if getattr(r, 'backend', None) in ('police_target', 'police_unified') or r.id.startswith('police_')
                else 'npc' if r.id == 'npc' or getattr(r, 'conversations', None) else 'radio')
        groups[name].append(ch)
    return {k: tuple(v) for k, v in groups.items()}


class _Features:
    def __init__(self, limit):
        self.lock = threading.Lock()
        self.items = OrderedDict()
        self.limit = limit
        self.hits = self.misses = 0

    def get(self, key, compute):
        with self.lock:
            f = self.items.get(key)
            owner = f is None
            if owner:
                self.misses += 1
                f = self.items[key] = Future()
                if len(self.items) > self.limit:
                    self.items.popitem(last=False)
            else:
                self.hits += 1
                self.items.move_to_end(key)
        if owner:
            try:
                f.set_result(compute())
            except BaseException as exc:
                with self.lock:
                    if self.items.get(key) is f:
                        del self.items[key]
                f.set_exception(exc)
        return f.result()


class SharedFrontend:
    """One input per tick; only *identical* legacy feature windows are reused."""
    def __init__(self, limit=96):
        self.limit = limit
        self.reset()

    def reset(self):
        # Old work in flight retains its own object and cannot seed the new epoch.
        self.features = _Features(self.limit)

    def window(self, samples, rate, end, channel_mask=0):
        result=_shared_window_type()(samples,rate,end,channel_mask)
        result.shared_features=self.features
        return result


@lru_cache(maxsize=1)
def _shared_window_type():
    from .multi import AudioWindow
    class SharedWindow(AudioWindow):
        def once(self, key, compute):
            if key[0] == 'pcm':
                # Different requested lengths can cover the same available PCM at startup.
                key = (key[0], key[1], min(key[2], len(self.samples)), key[3])
            if key[0] in ('hashes', 'target-extraction'):
                if key[0] == 'target-extraction' and key[1] == 'TargetExtractor' and key[4] in ('raw','adaptive'):
                    key = ('landmarks-fast', key[2], key[3], key[-1])
                elif key[0] == 'hashes' and key[3] == 'fast_analyzer.<locals>.FastAnalyzer':
                    # cfg.signature() is the versioned [rule, rate, density, FFT, hop].
                    import json
                    sig = json.loads(key[1])
                    if sig[0] == 1 and sig[3:] == [512,256]:
                        key = ('landmarks-fast', sig[1], key[2], key[-1])
                return self.shared_features.get(key, compute)
            return super().once(key, compute)
    return SharedWindow


class ContinuousPCM:
    """Polyphase resampling on one absolute sample grid, independent of chunk size.

    Keep sufficient left context and defer the short FIR right edge until actual
    samples arrive. No artificial zero padding at scheduler block boundaries.
    """
    def __init__(self, rate, target=11025):
        self.rate, self.target = int(rate), int(target)
        if self.rate <= 0 or self.target <= 0:
            raise ValueError('invalid sample rate')
        common = gcd(self.rate, self.target)
        self.up, self.down = self.target // common, self.rate // common
        self.guard = (10*max(self.up,self.down) + self.up-1)//self.up + 2
        self.base = self.received = self.emitted = 0
        self.tail = None
        self.kernel = None
        if self.up != self.down:
            from .police_fingerprint import _resampling_filter
            self.kernel = _resampling_filter(self.up, self.down)

    def push(self, pcm):
        pcm = np.asarray(pcm, dtype='float32')
        if self.up == self.down:
            self.emitted += len(pcm)
            self.received += len(pcm)
            return pcm
        y = pcm if self.tail is None else np.concatenate((self.tail, pcm))
        self.received += len(pcm)
        stop = max(0, (self.received-self.guard)*self.up//self.down)
        if stop <= self.emitted:
            self.tail = y
            return y[:0]
        local = resample_poly(y,self.up,self.down,axis=0,window=self.kernel)
        origin = self.base*self.up//self.down
        out = local[self.emitted-origin:stop-origin].copy()
        assert len(out) == stop-self.emitted
        self.emitted = stop
        # A multiple of down preserves the original decimation phase.
        newbase = max(0,(stop*self.down//self.up-self.guard)//self.down*self.down)
        self.tail = y[newbase-self.base:].copy()
        self.base = newbase
        return out
