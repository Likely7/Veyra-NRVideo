from dataclasses import dataclass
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

class Tracker:
    def __init__(self,cfg):
        self.cfg=cfg
        self.line=Timeline()
        self.anchor=None
        self.candidate=None
        self.hits=0
        self.revision=0

    def expected(self,now):
        a=self.anchor
        if a and 0<=now-a.stamp<=self.cfg.track_memory:
            return a.audio_id,a.pos+now-a.stamp
        return None

    def _lock(self,m,pos,now):
        self.line=self.anchor=Timeline('LOCKED',m.audio_id,pos,now,
                                       now+self.cfg.coast-m.evidence_age,m,self.revision)
        self.candidate=None
        self.hits=0

    def update(self,evidence: Evidence,now,silent=False):
        c=self.cfg
        old=self.line
        if silent:
            self.anchor=None
            self.candidate=None
            self.hits=0
            self.line=Timeline('LOST' if old.state!='SEARCHING' else 'SEARCHING')
            return self.line

        expected=self.expected(now)
        m=evidence.discovery
        prev=self.candidate
        consistent=(prev is not None and m is not None and m.audio_id==prev.audio_id
                    and 0<now-prev.capture_timestamp<=1.6*c.interval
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
                    self.hits=0
                    self.line=Timeline('SWITCHING')
                    return self.line

        if m is None:
            self.candidate=None
            self.hits=0
            if old.state=='SWITCHING' or (old.state=='LOCKED' and now>=old.expires):
                self.line=Timeline('LOST')
        else:
            if consistent:
                self.hits+=1
            else: self.hits=1
            self.candidate=m
            if self.hits>=c.confirm:
                self.revision+=1
                self._lock(m,m.offset_seconds,now)
            else:
                self.line=Timeline('SWITCHING' if relocating or old.state in ('LOCKED','SWITCHING') else old.state)
        return self.line
