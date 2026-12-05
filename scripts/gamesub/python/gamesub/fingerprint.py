"""audfprint landmarks; persistent full-length (hash, track, frame) postings."""
from dataclasses import dataclass
from collections import defaultdict, Counter
from math import gcd
import sqlite3, json
from pathlib import Path
import numpy as np
from scipy.signal import resample_poly
from .vendor.landmark import Analyzer, landmarks2hashes
from .overlap import verify_position

HOP=256

def mono(y, rate, target):
    y=np.asarray(y,dtype='float32')
    if y.ndim==2: y=y.mean(axis=1)
    if rate != target:
        g=gcd(rate,target)
        y=resample_poly(y,target//g,rate//g)
    return y

@dataclass(frozen=True)
class Match:
    audio_id: str
    offset_seconds: float  # position at capture_timestamp (exclusive window end)
    capture_timestamp: float
    confidence: float     # evidence score, not a calibrated probability
    matched_hash_count: int
    runner_up: int
    evidence_age: float

@dataclass(frozen=True)
class Evidence:
    discovery: Match | None = None  # usual full-library threshold
    continuation: Match | None = None  # only near the previously confirmed playhead
    can_switch: bool = False
    can_confirm_switch: bool = False  # weaker fresh support for an existing candidate
    ambiguous: bool = False  # plausible competing offsets in this pass

class Library:
    def __init__(self,path,cfg,readonly=False):
        self.cfg=cfg
        p=Path(path).resolve()
        if not readonly: p.parent.mkdir(parents=True,exist_ok=True)
        self.db=sqlite3.connect(p.as_uri()+'?mode=ro' if readonly else p,uri=readonly,timeout=10)
        if readonly:
            # The live matcher issues many small B-tree reads throughout the file.
            self.db.execute('PRAGMA cache_size=-8192')
        if not readonly:
            self.db.executescript("""
              CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY,value TEXT);
              CREATE TABLE IF NOT EXISTS tracks(n INTEGER PRIMARY KEY,id TEXT UNIQUE,title TEXT,duration REAL,info TEXT);
              CREATE TABLE IF NOT EXISTS fp(h INTEGER,n INTEGER,t INTEGER,PRIMARY KEY(h,n,t)) WITHOUT ROWID;
              CREATE INDEX IF NOT EXISTS bytrack ON fp(n);
              CREATE TABLE IF NOT EXISTS cue(n INTEGER,a REAL,b REAL,src TEXT,zh TEXT,speaker TEXT);
              CREATE INDEX IF NOT EXISTS cue_time ON cue(n,a);
            """)
            with self.db:
                self.db.execute("INSERT OR IGNORE INTO meta VALUES('fingerprint',?)",(cfg.signature(),))
        if self.db.execute("SELECT value FROM meta WHERE key='fingerprint'").fetchone() != (cfg.signature(),):
            self.db.close()
            raise ValueError('指纹参数与库不一致；请使用原配置或另建库')
        self.an=Analyzer(cfg.density)
        self.an.target_sr=cfg.rate
        self.overlap_an=Analyzer(cfg.overlap_density) if cfg.overlap_density>cfg.density else None
        if self.overlap_an is not None: self.overlap_an.target_sr=cfg.rate
        self.tracks={n:(i,title,d) for n,i,title,d in self.db.execute('SELECT n,id,title,duration FROM tracks')}
        self.by_id={i:n for n,(i,_,_) in self.tracks.items()}

    def hashes(self,y):
        return self._hashes(y,self.an)

    def _hashes(self,y,an):
        if len(y)<512 or not np.any(y): return []
        return landmarks2hashes(an.peaks2landmarks(an.find_peaks(y,self.cfg.rate)))

    def add(self,path,id,title=None,info=None):
        import soundfile as sf

        if not id.strip(): raise ValueError('audio_id 不能为空')
        # Decode once during preparation. Bound STFT memory for long programs.
        with sf.SoundFile(path) as f, self.db:
            if not f.frames: raise ValueError('空音频')
            dur=f.frames/f.samplerate
            self.db.execute("""INSERT INTO tracks(id,title,duration,info) VALUES(?,?,?,?)
                ON CONFLICT(id) DO UPDATE SET title=excluded.title,duration=excluded.duration,info=excluded.info""",
                (id,title or id,dur,json.dumps(info or {},ensure_ascii=False)))
            n=self.db.execute('SELECT n FROM tracks WHERE id=?',(id,)).fetchone()[0]
            self.db.execute('DELETE FROM fp WHERE n=?',(n,))
            rate=self.cfg.rate
            step=HOP*1024
            for start in range(0,round(dur*rate),step):
                # Overlap both borders for threshold and landmark pairing.
                left=max(0,start-HOP*96)
                f.seek(min(f.frames,round(left*f.samplerate/rate)))
                count=round((start+step+HOP*96-left)*f.samplerate/rate)
                y=mono(f.read(count,dtype='float32',always_2d=True),f.samplerate,rate)
                rows=((int(h),n,left//HOP+int(t)) for t,h in self.hashes(y)
                      if start//HOP<=left//HOP+int(t)<(start+step)//HOP)
                self.db.executemany('INSERT OR IGNORE INTO fp VALUES(?,?,?)',rows)
        self.tracks[n]=(id,title or id,dur)
        self.by_id[id]=n

    def match(self,y,end):
        return self.evidence(y,end).discovery

    def evidence(self,y,end,expected=None,elapsed=None):
        primary=self._probe(y,end,expected,elapsed,self.hashes)
        if primary.discovery or primary.continuation or primary.ambiguous:
            return primary
        if expected is not None:
            id,pos=expected
            n=self.by_id[id]
            dur=len(y)/self.cfg.rate
            frame=HOP/self.cfg.rate
            verified=verify_position(self.db,n,y,round((pos-dur)/frame))
            if verified:
                origin,count,last=verified
                age=max(0.,dur-last*frame)
                observed=origin*frame+dur
                if age<=min(.30,self.cfg.fresh) and 0<=observed<=self.tracks[n][2]:
                    return Evidence(continuation=Match(id,observed,end,
                                          round(min(1.,count/(2*self.cfg.min_votes)),4),count,0,age))
            # No independently supported current position. The standard pass
            # still handles switches; don't extend the old track with stale votes.
            return primary
        # A louder foreground voice may mask softer peaks. Look again without
        # pooling votes: the second pass must independently prove its timeline.
        if self.overlap_an is None: return primary
        rescue=self._probe(y,end,None,elapsed,lambda a:self._hashes(a,self.overlap_an)).discovery
        if rescue and rescue.matched_hash_count>=max(self.cfg.min_votes+3,2.5*rescue.runner_up):
            return Evidence(discovery=rescue)
        return primary

    def _probe(self,y,end,expected,elapsed,hashes):
        c=self.cfg
        dur=len(y)/c.rate
        frame=HOP/c.rate
        # Two phases approximate an unknown capture/window frame alignment.
        query=defaultdict(set)
        for shift in (0,HOP//2):
            for t,h in hashes(y[shift:]):
                query[int(h)].add(int(t))  # phase difference <= half a frame
        if not query: return Evidence()
        votes=defaultdict(list)
        # Bound popular-hash fanout deterministically, with the B-tree's prefix lookup.
        for h,ts in query.items():
            rows=self.db.execute('SELECT n,t FROM fp WHERE h=? LIMIT ?', (h,c.max_postings+1)).fetchall()
            if len(rows)>c.max_postings: continue
            for n,rt in rows:
                for qt in ts:
                    votes[n,rt-qt].append((h,qt))
        if not votes: return Evidence()
        # Combine ±1 frame, then compare independent positions INCLUDING positions within a track.
        scores=Counter()
        for (n,d),hits in votes.items():
            for b in (d-1,d,d+1): scores[n,b]+=len(hits)
        ranked=[]
        # Multiple hashes may share one endpoint. A stray recent hit must not
        # renew a position supported almost entirely by the previous audio.
        fresh_frame=(dur-c.fresh)/frame
        def pairs(n,d):
            return [hit for dx in (-1,0,1) for hit in votes.get((n,d+dx),())]

        def candidate(n,d,hits,span):
            pos=d*frame+dur
            if not 0<=pos<=self.tracks[n][2]+.12: return None
            if not hits or (max(t for _,t in hits)-min(t for _,t in hits))*frame<span: return None
            # Use the target peak, including its distance from the first peak.
            ends={t+(h&63) for h,t in hits if t+(h&63)>=fresh_frame}
            if len(ends)<2: return None
            count=len({h for h,_ in hits})
            return count,n,d,max(0.,dur-max(ends)*frame),pos

        def match(row,second=0):
            count,n,_,age,pos=row
            id,_,length=self.tracks[n]
            conf=min(1.,count/(2*c.min_votes))*(1-second/max(count,1))
            return Match(id,min(pos,length),end,round(conf,4),count,second,age)

        for (n,d),upper in scores.most_common():
            if upper<c.min_votes//2 or (len(ranked)>=2 and upper<=ranked[1][0]): break
            if any(k==n and abs(d-b)<=4 for _,k,b,*_ in ranked): continue
            row=candidate(n,d,pairs(n,d),.22)
            if row:
                ranked.append(row)
                ranked.sort(reverse=True)
        discovery=None
        if ranked:
            best=ranked[0][0]
            second=ranked[1][0] if len(ranked)>1 else 0
            if best>=c.min_votes and best>=c.margin*max(1,second):
                discovery=match(ranked[0],second)
        if expected is None:
            ambiguous=(len(ranked)>1 and second>=c.min_votes//2
                       and best<c.margin*max(1,second))
            return Evidence(discovery,ambiguous=ambiguous)

        id, pos=expected
        n=self.by_id[id]
        center=(pos-dur)/frame
        nearest=[]
        for d in range(round(center-c.track_error/frame),round(center+c.track_error/frame)+1):
            if scores[n,d]<c.track_votes: continue
            row=candidate(n,d,pairs(n,d),.16)
            if row and row[0]>=c.track_votes:
                nearest.append(row)
        local=max(nearest,key=lambda r:(r[0],-abs(center-r[2])),default=None)
        continuation=match(local) if local else None
        if discovery is None or (discovery.audio_id==id and abs(discovery.offset_seconds-pos)<c.jump):
            return Evidence(discovery,continuation)

        # A repeated jingle may win globally in consecutive, overlapping windows.
        # Compare to the expected position even if it missed the local vote floor.
        # Only the last block can supply distinct evidence for this confirmation.
        # Allow the same small clock error as the local search when looking for
        # shared query landmarks (same hash AND time in the captured window).
        current={hit for d in range(round(center-c.track_error/frame)-1,
                                    round(center+c.track_error/frame)+2)
                 for hit in votes.get((n,d),())}
        _,other,d,_,_=ranked[0]
        new_span=min(c.interval,c.fresh,c.interval if elapsed is None else max(0.,elapsed))
        cutoff=(dur-new_span)/frame
        recent={(h,t) for h,t in pairs(other,d) if t+(h&63)>=cutoff}
        shared=recent & current
        distinct=recent-current
        # The same recording can yield different hashes when its peaks fall
        # between frame boundaries in the two references. Even partial,
        # time-consistent agreement is evidence of reused audio.
        reused=(len({h for h,_ in shared})>=3
                and len({t+(h&63) for h,t in shared})>=2
                and 4*len(shared)>=len(recent))
        can_switch=(len({h for h,_ in distinct})>=max(3,(c.min_votes+1)//2)
                    and len({t+(h&63) for h,t in distinct})>=2
                    and not reused)
        # A pending switch already had strong fresh evidence. Still require
        # different landmarks in this block, without discarding it for one weak
        # block when the full window independently passes the global threshold.
        can_confirm_switch=not reused and len({h for h,_ in distinct})>=2
        return Evidence(discovery,continuation,can_switch,can_confirm_switch)
