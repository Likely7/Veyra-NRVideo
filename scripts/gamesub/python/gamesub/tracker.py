from dataclasses import dataclass, replace
from .fingerprint import Evidence, Match

@dataclass(frozen=True)
class Timeline:
    state: str='SEARCHING'
    audio_id: str|None=None
    pos: float=0
    stamp: float=0
    expires: float=0
    match: Match|None=None
    revision: int=0
    source_end: float=float("inf")

class Tracker:
    def __init__(self,cfg,pending_ttl=0.):
        self.cfg=cfg
        self.pending_ttl=pending_ttl
        self.line=Timeline()
        self.anchor=None
        self.candidate=None
        self.candidate_view=None
        self.hits=0
        self.revision=0
        self.early=()

    def expected(self,now):
        a=self.anchor
        if a and now<=a.source_end and 0<=now-a.stamp<=self.cfg.track_memory:
            return a.audio_id,a.pos+now-a.stamp
        return None

    def early_due(self,now):
        return any(at<=now<=expires for at,expires,*_ in self.early)

    def pending(self,now):
        m=self.candidate
        return m if m and 0<now-m.capture_timestamp<=self.pending_ttl else None

    def _lock(self,m,pos,now):
        self.line=self.anchor=Timeline('LOCKED',m.audio_id,pos,now,
                                       now+self.cfg.coast-m.evidence_age,m,self.revision)
        self.candidate=None
        self.candidate_view=None
        self.hits=0

    def update(self,evidence: Evidence,now,silent=False):
        c=self.cfg
        old=self.line
        if silent or evidence.ambiguous or evidence.discovery is not None:
            self.early=()
        else:
            self.early=tuple(x for x in self.early if x[1]>=now)
        if silent:
            self.anchor=None
            self.candidate=None
            self.candidate_view=None
            self.hits=0
            self.line=Timeline('LOST' if old.state!='SEARCHING' else 'SEARCHING')
            return self.line

        expected=self.expected(now)
        m=evidence.discovery
        a=self.anchor
        if (m and a and now>a.source_end and m.audio_id==a.audio_id
                and abs(m.offset_seconds-a.pos-(now-a.stamp))<c.track_error):
            # A still-visible tail of the same occurrence cannot start a replay.
            m=None
        prev=self.candidate
        consistent=(prev is not None and m is not None and m.audio_id==prev.audio_id
                    and 0<now-prev.capture_timestamp<=(self.pending_ttl
                        if evidence.candidate_verified and self.pending_ttl else 1.6*c.interval)
                    and abs(m.offset_seconds-prev.offset_seconds-(now-prev.capture_timestamp))<c.jump/2)
        relocating=False
        if expected:
            id,projected=expected
            relocating=m is not None and (m.audio_id!=id or abs(projected-m.offset_seconds)>=c.jump)
            can_switch=evidence.can_switch or (consistent and evidence.can_confirm_switch)
            if not relocating or not can_switch:
                follow=evidence.continuation if relocating or m is None else m
                if follow:
                    error=follow.offset_seconds-projected
                    pos=projected+min(c.slew,max(-c.slew,error*.45))
                    self._lock(follow,pos,now)
                    return self.line
                # A challenger without distinguishing sound must not acquire
                # the display. With no support for either, leave it blank.
                if relocating:
                    self.candidate=None
                    self.candidate_view=None
                    self.hits=0
                    self.line=Timeline('SWITCHING')
                    return self.line

        if m is None:
            if evidence.ambiguous or self.pending(now) is None:
                self.candidate=None
                self.candidate_view=None
                self.hits=0
            if old.state=='SWITCHING' or (old.state=='LOCKED' and now>=old.expires):
                self.line=Timeline('LOST')
        else:
            if consistent:
                self.hits+=1
            else: self.hits=1
            self.candidate=m
            self.candidate_view=evidence.query_view
            if (self.hits>=c.confirm or (c.confirm==2 and evidence.split_pcm_confirmed)) and evidence.can_lock:
                self.revision+=1
                self._lock(m,m.offset_seconds,now)
            else:
                self.line=Timeline('SWITCHING' if relocating or old.state in ('LOCKED','SWITCHING') else old.state)
        return self.line

    def accept_verified(self,match,now):
        """Adopt a candidate independently verified against current captured audio."""
        expected=self.expected(now)
        if expected is None or expected[0]!=match.audio_id or abs(expected[1]-match.offset_seconds)>=self.cfg.jump:
            self.revision+=1
        self._lock(match,match.offset_seconds,now)


class BroadcastSpeechTracker(Tracker):
    """Keep the clock of a confirmed programme through a brief evidence gap."""
    def __init__(self, cfg, pending_ttl=0.):
        # Allow one more scheduled query to replenish evidence before the
        # subtitle clock stops. This never extends the match's track memory.
        coast = max(cfg.coast, min(cfg.track_memory, cfg.coast+cfg.interval))
        super().__init__(replace(cfg, coast=coast), pending_ttl)

    def update(self, evidence, now, silent=False):
        # Silence still invalidates the display. Retain the earlier position
        # only as a search anchor, so returning speech can verify locally.
        anchor = self.anchor if silent and self.expected(now) is not None else None
        line = super().update(evidence, now, silent)
        if anchor is not None:
            self.anchor = anchor
        return line
