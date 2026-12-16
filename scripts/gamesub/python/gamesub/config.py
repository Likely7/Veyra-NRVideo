from dataclasses import dataclass, asdict
import json
from pathlib import Path

NPC_STARTUP_INTERVAL = .125
MISSION_SEARCH_INTERVAL = .125

@dataclass(frozen=True)
class Config:
    rate: int = 11025
    density: float = 70
    window: float = 2.35
    interval: float = 0.5
    warmup: float = 1.5
    min_votes: int = 9
    margin: float = 1.55
    max_postings: int = 240
    fresh: float = 0.6
    coast: float = 0.8
    silence_db: float = -65
    confirm: int = 2
    jump: float = 0.65
    slew: float = 0.07
    track_votes: int = 5
    track_error: float = 0.24
    track_memory: float = 2.0
    overlap_density: float = 140.0  # query only; zero disables the second pass

    def __post_init__(self):
        if not (6000 <= self.rate <= 48000 and 0 < self.interval <= self.warmup <= self.window <= 12
                and self.density > 0 and self.min_votes >= 2 and self.margin > 1 and self.confirm >= 1
                and self.max_postings > 0 and 0 < self.fresh <= self.window and self.coast >= self.fresh
                and 0 < self.slew <= self.jump and self.silence_db < 0
                and self.track_votes >= 3 and 0 < self.track_error <= self.jump
                and self.track_memory >= self.interval and 0 <= self.overlap_density <= 300):
            raise ValueError('无效的引擎配置')

    @classmethod
    def load(cls, path=None):
        return cls(**json.loads(Path(path).read_text('utf-8'))) if path else cls()

    def signature(self):
        return json.dumps([1,self.rate,self.density,512,256])

    def save(self,p):
        Path(p).write_text(json.dumps(asdict(self),indent=2)+'\n',encoding='utf-8')
