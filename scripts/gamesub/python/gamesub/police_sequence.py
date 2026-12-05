"""Causal, candidate-directed police confirmation. No discovery, labels or partial subtitles."""
from collections import deque
from dataclasses import dataclass,field
from functools import lru_cache
import math
import numpy as np
from scipy import signal
from .fingerprint import HOP,audio_views,Match
from .target_fingerprint import _window_energy
from .overlap import verify_rows

@dataclass
class Hyp:
    rid:str; public:str; variant:str; n:int; view:str; origin:float; first:float
    # Reference sample coordinates, not query-window coordinates.
    hashes:set=field(default_factory=set)
    tried:set=field(default_factory=set)
    blocks:dict=field(default_factory=dict)
    intervals:list=field(default_factory=list)
    aligned:float|None=None
    fit:tuple|None=None
    fit_corr:float=0.
    last:float=0.
    spectral:int=0
    spectrum_stamp:float=-1e9
    consumed_until:float=-1e9
    last_check:float=-1e9
    spectrum_offsets:set=field(default_factory=set)

class Sequence:
    def __init__(self,lib,mode=2):
        self.lib,self.mode=lib,mode
        self.sr=lib.cfg.rate;self.B=round(.12*self.sr);self.radius=round(.075*self.sr)
        self.states=[];self.emitted=[];self.decisions=deque(maxlen=128);self.last_origin=-1e9
        self.features=lru_cache(maxsize=64)(self._features)
        self.weight=lru_cache(maxsize=8192)(self._weight)
        self.follow=None;self.frames=0;self.counters=dict(nominations=0,states=0,blocks=0,reused=0,masked=0,contrary=0,positive=0,late=0)
    def _features(self,rid):
        ref=self.lib.references(rid)
        n=self.lib.by_id[rid]
        pairs=self.lib.track_postings.reference_rows(n,0,100000)
        by={}
        for t,h in pairs:by.setdefault(int(h),[]).append(int(t))
        return self.lib.verifier._filter(ref),pairs,by
    def _weight(self,h):
        ix=self.lib.posting_index
        # Monotonic rarity proxy from installed posting counts, not a calibrated LR.
        return 1.+max(0.,math.log((ix.cap+1)/(1+int(ix.counts[h]))))/math.log1p(ix.cap)
    def _nominate(self,stamp,p,winlen):
        sr=self.sr;dur=winlen/sr
        for row in p.rows:
            if row['count']<self.lib.options.candidate_votes:continue
            rid=row['audio_id'];n=self.lib.by_id[rid];public,variant=self.lib.identities[n];origin=stamp-row['position']
            if any(pub==public and abs(o-origin)<.16 for pub,o in self.emitted):continue
            self.counters['nominations']+=1
            h=next((s for s in self.states if s.rid==rid and s.view==p.view and abs(s.origin-origin)<=.075),None)
            if h is None:
                h=Hyp(rid,public,variant,n,p.view,origin,stamp,last=stamp);self.states.append(h);self.counters['states']+=1
            # Count each reference event only once even across phases, delayed lanes and ticks.
            ref,pairs,by=self.features(rid)
            d=round((row['position']-dur)*sr/HOP)
            for key,qt in row.get('hits',()):
                key=int(key);pos=int(qt)+d
                rt=min(by.get(key,()),key=lambda t:abs(t-pos),default=None)
                if (rt is not None and abs(rt-pos)<=1 and
                        h.origin+(rt+(key&63))*HOP/sr>h.consumed_until):h.hashes.add((rt,key))
    def _process(self,h,pcm,end,cache):
        sr,B,R=self.sr,self.B,self.radius;ref,pairs,_=self.features(h.rid)
        if h.view not in pcm:return None
        raw=pcm[h.view];L=len(raw);start=end-L/sr
        if h.view not in cache:cache[h.view]=self.lib.verifier._filter(raw)
        q=cache[h.view]
        def qbase(o):return round((o-start)*sr)
        lo=max(0,int(math.floor((start-h.origin)*sr/B)));hi=min(len(ref)//B,int(math.ceil((end-h.origin)*sr/B)))
        if h.aligned is None:
            k=qbase(h.origin)
            for i in range(lo,hi):
                a=i*B;z=a+B;left=k+a-R;right=k+z+R
                if i in h.tried or left<0 or right>L or start+left/sr<h.consumed_until:continue
                h.tried.add(i);r=ref[a:z];y=q[left:right];power=r@r
                if power<1e-8:continue
                v=signal.correlate(y,r,mode='valid',method='fft')/np.sqrt(np.maximum(1e-20,_window_energy(y,B)*power))
                w=abs(v);j=int(np.argmax(w));c=float(w[j])
                far=abs(np.arange(len(w))-j)>round(.012*sr)
                if c<.31 or c<float(np.max(w[far]))+.07:continue
                h.aligned=h.origin+(j-R)/sr;h.fit=(start+left/sr,start+right/sr);h.fit_corr=c;h.last=end
                h.polarity=1 if v[j]>=0 else -1
                break
        if h.aligned is None:return None
        k=qbase(h.aligned)
        # A fitted block and all samples examined at alternative lags are excluded.
        for i in range(max(0,lo-1),min(len(ref)//B,hi+1)):
            a=i*B;z=a+B;l=k+a;u=l+B
            ts=h.aligned+a/sr;te=h.aligned+z/sr
            if l<0 or u>L or ts<h.consumed_until or (ts<h.fit[1]-1e-6 and te>h.fit[0]+1e-6):continue
            if i in h.blocks:self.counters['reused']+=1;continue
            x=q[l:u];r=ref[a:z];pn=float(r@r);norm=math.sqrt(max(1e-20,pn*float(x@x)))
            c=h.polarity*float(x@r)/norm
            decoy=max(abs(float(x@np.roll(r,round(t*sr))))/norm for t in (.023,.041,.066))
            support=c>=.26 and c>=decoy+.12 and pn>1e-8
            # Incoherent/noisy audio alone is not counterevidence.
            contrary=c<-.32 and -c>decoy+.12 and pn>1e-8
            cls='positive' if support else 'contrary' if contrary else 'masked'
            h.blocks[i]=(cls,c,decoy);self.counters[cls]+=1;self.counters['blocks']+=1
            if support:h.last=max(h.last,te)
        dur=len(ref)/sr;age=end-h.aligned-dur
        positive=[(i,c-dec) for i,(typ,c,dec) in h.blocks.items() if typ=='positive']
        negative=sum(typ=='contrary' for typ,c,dec in h.blocks.values())
        # Distinct, separated intervals. Highly correlated adjacent blocks cannot
        # earn unlimited confidence. Do not count the fitting interval as holdout.
        best=[];indices=set()
        for i,s in sorted(positive,key=lambda x:-x[1]):
            if i-1 not in indices and i+1 not in indices:
                best.append((i,s));indices.add(i)
        nh=len({key for _,key in h.hashes})
        if self.mode==2 and nh>=4 and age<.45:
            # Same/overlapping PCM cannot keep adding this evidence: only use
            # the strongest recent reference check, never the sum of windows.
            center=round((end-h.aligned-L/sr)*sr/HOP)
            key=round(end*sr)
            if key not in h.spectrum_offsets:
                h.spectrum_offsets.add(key)
                rr=pairs[(pairs[:,0]>=center+1)&(pairs[:,0]<=center+L//HOP-2)]
                hit=verify_rows(rr,raw,center)
                if hit and abs(hit[0]-center)<=2 and hit[1]>=12:
                    acoustic_stamp=start+hit[2]*HOP/sr
                    if end-acoustic_stamp<=.30:
                        h.spectral=hit[1];h.spectrum_stamp=acoustic_stamp
        # Reference recall is over physically observed reference events (both
        # endpoints). Union the observed intervals to avoid filling missing gaps.
        l=max(0,math.ceil((start-h.aligned)*sr/HOP));u=min(math.floor(dur*sr/HOP),math.floor((end-h.aligned)*sr/HOP))
        if l<u:
            merged=[]
            for left,right in sorted(h.intervals+[(l,u)]):
                if merged and left<=merged[-1][1]:merged[-1]=(merged[-1][0],max(right,merged[-1][1]))
                else:merged.append((left,right))
            h.intervals=merged
        mask=np.zeros(len(pairs),dtype=bool)
        for left,right in h.intervals:mask|=(pairs[:,0]>=left)&(pairs[:,0]+(pairs[:,1]&63)<=right)
        events={(t,key) for t,key in h.hashes if any(l<=t and t+(key&63)<=u for l,u in h.intervals)}
        recall=len(events)/max(1,int(mask.sum()))
        rarity=sum(self.weight(hh) for hh in {hh for _,hh in events})
        strong=len(best)>=2 and sum(s for _,s in best[:2])>=.60
        spec=h.spectral if end-h.spectrum_stamp<=.45 else 0
        combined=(self.mode==2 and spec>=12 and len(best)>=1 and max(s for _,s in best)>=.20
                  and len(events)>=4 and rarity>=5 and recall>=.025)
        ok=(strong or combined) and nh>=6 and negative<2 and end-h.last<.75
        score=(min(1.,sum(s for _,s in best[:3]))+.25*h.fit_corr
               +(.15*min(1,spec/24)+.15*min(1,recall/.15) if self.mode==2 else 0)-.22*min(2,negative))
        return dict(ok=bool(ok),score=score,id=h.public,rid=h.rid,origin=h.aligned,view=h.view,
                    fit=h.fit_corr,blocks=len(best),contrary=negative,hashes=nh,reference_recall=recall,
                    spectrum=spec,age=age)
    def step(self,pcm,end,arrivals,wall):
        for stamp,length,props in arrivals:
            if end-stamp>self.lib.cfg.window or stamp>end+.0001:continue
            for p in props:self._nominate(stamp,p,length)
        self.states=[s for s in self.states if end-s.last<=1.0 and end-s.origin<=self.lib.tracks[s.n][2]+.75]
        if self.follow and end-self.follow.aligned>self.lib.tracks[self.follow.n][2]:self.follow=None
        if not self.states and self.follow is None:return None
        views=dict(audio_views(pcm,getattr(self.lib,'audio_channel_mask',0)));cache={}
        rows=[r for s in self.states if (r:=self._process(s,views,end,cache)) is not None]
        # Do not infer a contradiction merely from loud background. A competing
        # known voice must explain that SAME present-time block, while this
        # active reference predicts a substantially different waveform there.
        # Recompute a bounded comparison; it never adds votes on repeated ticks.
        for i,r in enumerate(rows):
            s=next(h for h in self.states if h.rid==r['rid'] and h.view==r['view'] and h.aligned==r['origin'])
            ref=self.features(s.rid)[0];penalty=0
            for other in rows:
                if other is r or other['view']!=r['view'] or (other['id']==r['id'] and abs(other['origin']-r['origin'])<.16):continue
                rival=next(h for h in self.states if h.rid==other['rid'] and h.view==other['view'] and h.aligned==other['origin'])
                ref2=self.features(rival.rid)[0];last_i=-10;disagreements=0
                for j,(typ,strong,dec) in sorted(rival.blocks.items()):
                    tm=rival.aligned+(j+.5)*self.B/self.sr
                    if (end-tm>.70 or j-last_i<2 or typ!='positive' or strong<.45 or strong-dec<.25):continue
                    pos=round((tm-s.aligned)*self.sr-self.B/2)
                    n=round(pos/self.B)
                    block=s.blocks.get(n)
                    if not block or abs(block[1])>.16 or pos<0 or pos+self.B>len(ref):continue
                    x=ref[pos:pos+self.B];y=ref2[j*self.B:(j+1)*self.B]
                    px=float(x@x);py=float(y@y)
                    if px<1e-8 or py<1e-8 or abs(float(x@y))/max(1e-15,math.sqrt(px*py))>.45:continue
                    disagreements+=1;last_i=j
                penalty=max(penalty,min(2,disagreements))
            r['competitive_contradictions']=penalty
            r['score']-=.20*penalty
            if penalty>=2:r['ok']=False
        rows.sort(key=lambda x:-x['score'])
        for row in rows[:1]:
            rival=next((r for r in rows[1:] if r['id']!=row['id'] or abs(r['origin']-row['origin'])>.16),None)
            if not row['ok'] or (rival and row['score']-rival['score']<.13):continue
            rid=row['rid'];o=row['origin'];public=row['id'];variant=self.lib.identities[self.lib.by_id[rid]][1]
            if any(pub==public and abs(pr-o)<.16 for pub,pr in self.emitted):continue
            # The winner may no longer be in the live list on the next tick.
            # A defeated hypothesis cannot subsequently acquire the display
            # using the shared prefix that just lost this comparison.
            for alt in rows:
                if not alt.get('competitive_contradictions') or alt['id']==public:continue
                for h in self.states:
                    if h.rid==alt['rid'] and abs(h.origin-alt['origin'])<=.08:
                        h.consumed_until=end;h.blocks.clear();h.hashes.clear();h.intervals.clear()
                        h.fit=None;h.aligned=None;h.spectral=0;h.spectrum_stamp=-1e9
            winner=next(s for s in self.states if s.rid==rid and s.view==row['view'] and s.aligned==o)
            self.emitted.append((public,o));self.states=[s for s in self.states if not(s.public==public and abs(s.origin-o)<.16)]
            while len(self.emitted)>64:self.emitted.pop(0)
            duration=self.lib.tracks[self.lib.by_id[rid]][2]
            visible=wall-o-duration<=.35 and o>=self.last_origin-.18
            self.decisions.append(dict(row,stamp=end,wall=wall,visible=visible))
            if not visible:self.counters['late']+=1;return None
            self.follow=winner
            self.last_origin=max(self.last_origin,o)
            return Match(public,end-o,end,1.,row['hashes'],0,max(0.,end-o-duration),rid,variant),row['view']
        return None

    def continuation(self,pcm,end):
        # Refresh a confirmed long recording only when *new* aligned acoustic
        # evidence arrives, so its following cues can be published without a
        # second occurrence or extending playback through silence.
        h=self.follow
        if h is None or end-h.aligned>self.lib.tracks[h.n][2]:self.follow=None;return None
        before=h.last
        r=self._process(h,dict(audio_views(pcm,getattr(self.lib,'audio_channel_mask',0))),end,{})
        if r and h.last>before+1e-6 and end-h.last<=.35:
            return Match(h.public,end-h.aligned,end,1.,0,0,max(0.,end-h.last),h.rid,h.variant),h.view
        return None

from .multi import PriorityVerifyChannel,Channel
from .live import Engine,Display
from .fingerprint import Evidence
from .veyra_worker import _clock_us

class SequenceChannel(PriorityVerifyChannel):
    def __init__(self,resource,npc_mode='precision',budget_ms=200.,*,mode=2):
        self.mode=mode;self.arrivals=[];self.new_pcm=False;self.sequence_stats={}
        super().__init__(resource,npc_mode,budget_ms)
    def submit(self,window,proposals=()):
        with self.cv:
            if self.closed or self.error:return
            self.latest_window=window;self.new_pcm=True;self.cv.notify()
    def submit_proposals(self,window,proposals,generation,source='primary'):
        with self.cv:
            if self.closed or generation!=self.generation or self.error:return
            if proposals:
                # Keep all timely lanes, track their acoustic timestamps independently.
                self.arrivals.append((window,tuple(proposals)))
                self.cv.notify()
    def reset(self):
        with self.cv:
            self.arrivals=[];self.new_pcm=False
            super().reset()
    def _run(self):
        from time import perf_counter
        lib=None
        try:
            lib=self.resource.open();display=Display();engine=Engine(lib,display);gen=-1;self.ready.set()
            while True:
                with self.cv:
                    self.cv.wait_for(lambda:self.closed or self.new_pcm or bool(self.arrivals and self.latest_window))
                    if self.closed:return
                    cur=self.generation;w=self.latest_window;packets,self.arrivals=self.arrivals,[]
                    self.new_pcm=False
                if cur!=gen:
                    engine.reset();seq=Sequence(lib,self.mode);self.sequence=seq;gen=cur
                if w is None:continue
                t=perf_counter()
                # No need to resample empty searches; presentation retains its own clock.
                match=None
                if packets or seq.states or seq.follow:
                    lib.audio_channel_mask=w.channel_mask
                    y=w.pcm(lib.cfg,multichannel=True)
                    arrivals=[(ww.end,len(ww.pcm(lib.cfg,multichannel=True)),pp) for ww,pp in packets]
                    match=seq.step(y,w.end,arrivals,_clock_us()/1e6)
                    if not match:match=seq.continuation(y,w.end)
                if match:
                    ev=Evidence(match[0],can_switch=True,can_lock=True,split_pcm_confirmed=True,query_view=match[1])
                    engine._apply_evidence(ev,w.end,0.,False,t)
                with self.cv:
                    self.processed_windows+=1
                    if cur==self.generation and not self.closed and match:
                        self.anchor=engine.tracker.anchor;self.evidence_at=w.end
                        published=Display()
                        for k in ('line','title','duration','cues','level','work_ms','music','source_kind','police_status','police_report'):
                            setattr(published,k,getattr(display,k))
                        self.published=published
                    self.cv.notify_all()
        except BaseException as exc:
            self.error=f'{type(exc).__name__}: {exc}'
        finally:
            self.ready.set()
            if lib is not None:lib.close()
