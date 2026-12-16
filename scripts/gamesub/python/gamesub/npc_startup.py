"""One thread owns supplementary NPC lookup; the original channel owns acceptance."""
from .config import NPC_STARTUP_INTERVAL
from .live import Display
from .fingerprint import HOP
import numpy as np
from scipy.ndimage import maximum_filter
from scipy.signal import stft, istft


def media_hint(lib, match):
    """Bound the immutable media landmarks to the current dialogue window."""
    rate = lib.cfg.rate
    center = round(match.offset_seconds*rate/HOP)
    n = lib.by_id[match.audio_id]
    rows = lib.probe_index.reference_rows(n, center-round(2.35*rate/HOP)-64,
                                          center+round(.75*rate/HOP)+1)
    rows.setflags(write=False)
    return match.capture_timestamp, match.offset_seconds, rate, rows


def suppress_media(pcm, end, rate, hint):
    """Attenuate only the known programme's aligned time-frequency peaks."""
    stamp, pos, sr, rows = hint
    if sr != rate or not 0 < end-stamp <= .75 or not len(rows) or len(pcm)<512:
        return None
    start = round((pos+end-stamp-len(pcm)/sr)*sr/HOP)
    t, h = rows.T
    first = t-start
    freq = h>>12
    mask = np.zeros((257, 1+(len(pcm)+HOP-1)//HOP), dtype=bool)
    for col, band in ((first, freq), (first+(h&63), freq+(((h>>6)+32)%64-32))):
        valid = (col>=0)&(col<mask.shape[1])&(band>=0)&(band<257)
        mask[band[valid], col[valid]] = True
    if not mask.any():
        return None
    spectrum = stft(pcm, nperseg=512, noverlap=HOP)[2]
    spectrum[maximum_filter(mask, size=(3,3))] *= .14
    return istft(spectrum, nperseg=512, noverlap=HOP)[1][:len(pcm)]


class StartupProvider:
    minimum_interval=NPC_STARTUP_INTERVAL

    def __init__(self,resource):
        self.resource=resource
        self.lib=self.engine=None

    def reset(self):
        self._open()
        self.engine.reset()

    def _open(self):
        if self.lib is None:
            from .conversation import ConversationEngine
            self.lib=self.resource.open()
            self.engine=ConversationEngine(self.lib,Display())

    def propose(self,group,window,resources):
        self._open()
        # Every job is an independent full-library strong observation. No
        # supplementary tracker or scene is allowed to accrue weak evidence.
        self.engine.reset()
        self.lib.query_cache=window
        self.lib.audio_channel_mask=window.channel_mask
        try:
            pcm=window.pcm(self.lib.cfg,multichannel=self.lib.accepts_multichannel)
            if self.engine.step_probe(pcm,window.end):
                return {self.resource.id:self.engine.base.last_evidence}
            return {}
        finally:self.lib.query_cache=None

    def close(self):
        if self.lib is not None:
            self.lib.close();self.lib=self.engine=None
