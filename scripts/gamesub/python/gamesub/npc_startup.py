"""One thread owns supplementary NPC lookup; the original channel owns acceptance."""
from .config import NPC_STARTUP_INTERVAL
from .live import Display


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
