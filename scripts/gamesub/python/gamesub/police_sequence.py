"""Causal, candidate-directed police confirmation. No discovery, labels or partial subtitles."""
from collections import deque
from dataclasses import dataclass,field,replace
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
    published_until:float=-1e9
    retrieval_lag:float=0.

class Sequence:
    def __init__(self,lib,mode=2):
        self.lib,self.mode=lib,mode
        self.sr=lib.cfg.rate;self.B=round(.12*self.sr);self.radius=round(.075*self.sr)
        self.features=lru_cache(maxsize=64)(self._features)
        self.weight=lru_cache(maxsize=8192)(self._weight)
        self.reset()

    def reset(self):
        self.states=[];self.emitted=[];self.decisions=deque(maxlen=128);self.last_origin=-1e9
        self.followers=[];self.frames=0;self.counters=dict(nominations=0,states=0,blocks=0,reused=0,masked=0,contrary=0,positive=0,late=0)

    def close(self):
        self.reset()
        self.features.cache_clear()
        self.weight.cache_clear()
        self.features=self.weight=None

    @property
    def follow(self):
        return self.followers[0] if self.followers else None

    def _hypothesis(self,row):
        return next(h for h in self.states+self.followers
                    if h.rid==row['rid'] and h.view==row['view'] and h.aligned==row['origin'])

    def _joint(self,left,right,pcm,end,cache):
        """Two references must add independent present-time sound on held-out blocks.

        With both alignments fixed, first check a constant mix on held-out
        blocks. For alternating voices require independent contributions on
        separated blocks after projecting out the competing reference.
        """
        a,b=self._hypothesis(left),self._hypothesis(right)
        if a.public==b.public and abs(a.aligned-b.aligned)<.16:return None
        r1,r2=self.features(a.rid)[0],self.features(b.rid)[0]
        sr,B=self.sr,self.B
        for view,raw in pcm.items():
            if view not in cache:cache[view]=self.lib.verifier._filter(raw)
            q=cache[view];start=end-len(q)/sr
            lo=max(start+.075,a.aligned,b.aligned)
            hi=min(end,a.aligned+len(r1)/sr,b.aligned+len(r2)/sr)
            fit=None;held=[];last=-1e9
            for k in range(max(0,math.ceil((lo-a.aligned)*sr/B)),math.floor((hi-a.aligned)*sr/B)):
                ts=a.aligned+k*B/sr;te=ts+B/sr
                if any(ts<h.fit[1]-1e-6 and te>h.fit[0]+1e-6 for h in (a,b)):continue
                j=round((ts-start)*sr);j2=round((ts-b.aligned)*sr)
                x,y=r1[k*B:(k+1)*B],r2[j2:j2+B];z=q[j:j+B]
                if min(len(x),len(y),len(z))!=B:continue
                xx,yy,xy,zz=map(float,(x@x,y@y,x@y,z@z))
                if min(xx,yy,zz)<1e-8 or abs(xy)/math.sqrt(xx*yy)>.8:continue
                zx,zy=float(z@x),float(z@y)
                det=xx*yy-xy*xy
                if fit is None:
                    g1,g2=(zx*yy-zy*xy)/det,(zy*xx-zx*xy)/det
                    if g1*a.polarity<=0 or g2*b.polarity<=0:continue
                    fit=(g1,g2);last=te
                    continue
                if ts<last+B/sr-1e-6:continue
                g1,g2=fit
                err=z-g1*x-g2*y
                residual=float(err@err)
                improvement1=(float((z-g2*y)@(z-g2*y))-residual)/zz
                improvement2=(float((z-g1*x)@(z-g1*x))-residual)/zz
                # Partial correlations remove the other reference before asking
                # whether this source explains any independent acoustic detail.
                c1=(zx-zy*xy/yy)/math.sqrt(max(1e-20,(xx-xy*xy/yy)*(zz-zy*zy/yy)))
                c2=(zy-zx*xy/xx)/math.sqrt(max(1e-20,(yy-xy*xy/xx)*(zz-zx*zx/xx)))
                if (min(a.polarity*c1,b.polarity*c2)<.28 or
                        min(improvement1,improvement2)<.05 or 1-residual/zz<.3):continue
                held.append(dict(start=ts,end=te,partial=[c1,c2],improvement=[improvement1,improvement2]))
                last=te
                if len(held)>=2 and end-te<=self.lib.cfg.fresh:
                    return dict(view=view,gains=list(fit),holdouts=held)
        if a.public == b.public:return None
        # The cache also holds spectral masks, which are not waveform views.
        return self._alternating(a, b, r1, r2, end, {v: cache[v] for v in pcm})

    def _alternating(self, a, b, r1, r2, end, cache):
        sr, B = self.sr, self.B
        # Project the competing reference out of each short block. Count
        # separated contributions on one view, even if only one speaker
        # dominates at a time. Neither alignment window may count.
        size = B//2
        for view,q in cache.items():
            start=end-len(q)/sr
            lo=max(start+.075,a.aligned,b.aligned)
            hi=min(end,a.aligned+len(r1)/sr,b.aligned+len(r2)/sr)
            hits=[[],[]]
            for k in range(int((hi-lo)*sr/size)):
                ts=lo+k*size/sr; te=ts+size/sr
                if any(ts<h.fit[1]-1e-6 and te>h.fit[0]+1e-6 for h in (a,b)):continue
                i,j,l=(round((ts-t)*sr) for t in (a.aligned,b.aligned,start))
                x,y,z=r1[i:i+size],r2[j:j+size],q[l:l+size]
                if min(len(x),len(y),len(z))<size:continue
                xx,yy,xy,zz,zx,zy=map(float,(x@x,y@y,x@y,z@z,z@x,z@y))
                if min(xx,yy,zz)<1e-8 or xy*xy>.64*xx*yy:continue
                for lane,(polarity,power,other,dot,cross) in enumerate((
                        (a.polarity,xx,yy,zx,zy),(b.polarity,yy,xx,zy,zx))):
                    unique=polarity*(dot-cross*xy/other)
                    ref_energy=power-xy*xy/other
                    if (unique>0 and unique**2>=.26**2*ref_energy*zz and
                            unique**2>=.36**2*ref_energy*(zz-cross*cross/other)):
                        hits[lane].append((k,te))
            # A clean lead-in or tail may provide the second holdout.
            # Require actual shared-interval evidence for BOTH voices first.
            if not all(hits):
                continue
            for lane, (source, other, ref) in enumerate(((a,b,r2),(b,a,r1))):
                if source.view != view:
                    continue
                other_end = other.aligned + len(ref)/sr
                for index, (kind, corr, decoy) in source.blocks.items():
                    if kind != 'positive' or corr < .38 or corr-decoy < .20:
                        continue
                    t = source.aligned + index*B/sr
                    if t+B/sr <= other.aligned or t >= other_end:
                        hits[lane].append((round((t-lo)*sr/size), t+B/sr))
                hits[lane].sort()
            if all(h[-1][0]-h[0][0]>=3 and end-h[-1][1]<=self.lib.cfg.fresh for h in hits):
                return dict(view=view,independent=hits)
        return None
    def _has_distinct_audio(self, candidate, winner, end):
        """Keep a weak, alternating voice alive only with a recent disjoint block.

        This only preserves a hypothesis. It cannot authorize a subtitle.
        Shared prefixes correlate with the winner and remain subject to reset.
        """
        if candidate.aligned is None or winner.aligned is None:
            return False
        sr, B = self.sr, self.B
        ref = self.features(candidate.rid)[0]
        other = self.features(winner.rid)[0]
        for i, (kind, corr, decoy) in candidate.blocks.items():
            if kind != 'positive' or corr < .38 or corr-decoy < .2:
                continue
            t = candidate.aligned + i*B/sr
            j = round((t-winner.aligned)*sr)
            if end-(t+B/sr) > self.lib.cfg.fresh or j < 0 or j+B > len(other):
                continue
            x, y = ref[i*B:(i+1)*B], other[j:j+B]
            norm = math.sqrt(max(1e-20, float(x@x)*float(y@y)))
            if abs(float(x@y)) < .25*norm:
                return True
        return False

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
    def _nominate(self,stamp,p,winlen,lag=0.):
        sr=self.sr;dur=winlen/sr
        for row in p.rows:
            if row['count']<self.lib.options.candidate_votes:continue
            rid=row['audio_id'];n=self.lib.by_id[rid];public,variant=self.lib.identities[n];origin=stamp-row['position']
            if any(pub==public and abs(o-origin)<.16 for pub,o in self.emitted):continue
            self.counters['nominations']+=1
            h=next((s for s in self.states if s.rid==rid and s.view==p.view and abs(s.origin-origin)<=.075),None)
            if h is None:
                h=Hyp(rid,public,variant,n,p.view,origin,stamp,last=stamp,retrieval_lag=lag);self.states.append(h);self.counters['states']+=1
            # Count each reference event only once even across phases, delayed lanes and ticks.
            ref,pairs,by=self.features(rid)
            d=round((row['position']-dur)*sr/HOP)
            for key,qt in row.get('hits',()):
                key=int(key);pos=int(qt)+d
                rt=min(by.get(key,()),key=lambda t:abs(t-pos),default=None)
                if (rt is not None and abs(rt-pos)<=1 and
                        h.origin+(rt+(key&63))*HOP/sr>h.consumed_until):h.hashes.add((rt,key))
    def _process(self,h,pcm,end,cache):
        row = self._evaluate(h,pcm,end,cache)
        if (row is None or h.published_until >= 0 or
                (not row['contrary'] and (row['ok'] or row['blocks'] >= 2))):
            return row
        # A short early seed can line up with a peak a few samples off.
        # Keep the existing fit unless a different one verifies independently.
        trial = replace(h, aligned=None, fit=None, tried=set(h.tried), blocks={},
                        intervals=[], spectrum_offsets=set(), spectral=0, spectrum_stamp=-1e9,
                        last=h.first)
        other = self._evaluate(trial,pcm,end,cache)
        if (other is not None and other['ok'] and abs(trial.aligned-h.aligned) > 1/self.sr
                and (not row['ok'] or other['score'] > row['score']+.10)):
            vars(h).update(vars(trial))  # Keep the same object in the active list.
            return other
        return row

    def _evaluate(self,h,pcm,end,cache):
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
                hit=verify_rows(rr,raw,center,cache=cache,view=h.view)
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
    def _surrounds_last(self, winner):
        # A shorter interruption can lock first. Require a fit before it
        # began and a disjoint positive block after it ended. Neither a
        # shared prefix nor audio confined to the interruption is enough.
        if winner.fit[1] > self.last_origin:
            return False
        previous = next((r for r in reversed(self.decisions) if r['visible']), None)
        if (not previous or previous['origin'] != self.last_origin
                or previous['id'] == winner.public or previous.get('joint')):
            return False
        stopped = previous['origin'] + self.lib.track_duration(self.lib.by_id[previous['rid']])
        return any(kind == 'positive' and winner.aligned + i*self.B/self.sr >= stopped
                   for i, (kind, _, _) in winner.blocks.items())

    def step_many(self,pcm,end,arrivals,wall,*,cache=None):
        for stamp,length,props in arrivals:
            if end-stamp>self.lib.cfg.window or stamp>end+.0001:continue
            for p in props:self._nominate(stamp,p,length,end-stamp)
        self.states=[s for s in self.states if end-s.last<=1.0 and end-s.origin<=self.lib.track_duration(s.n)+.75]
        self.followers=[h for h in self.followers if end-h.aligned<=self.lib.track_duration(h.n)+self.lib.cfg.fresh]
        if not self.states and not self.followers:return []
        views=dict(audio_views(pcm,getattr(self.lib,'audio_channel_mask',0)))
        if cache is None:cache={}
        rows=[r for s in self.states+self.followers if (r:=self._process(s,views,end,cache)) is not None]
        for row in rows:row['independent_ok']=row['ok']
        # Do not infer a contradiction merely from loud background. A competing
        # known voice must explain that SAME present-time block, while this
        # active reference predicts a substantially different waveform there.
        # Recompute a bounded comparison; it never adds votes on repeated ticks.
        for i,r in enumerate(rows):
            s=self._hypothesis(r)
            ref=self.features(s.rid)[0];penalty=0
            for other in rows:
                if other is r or other['view']!=r['view'] or (other['id']==r['id'] and abs(other['origin']-r['origin'])<.16):continue
                rival=self._hypothesis(other)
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
        distinct=[]
        for row in rows:
            if not any(r['id']==row['id'] and abs(r['origin']-row['origin'])<.16 for r in distinct):distinct.append(row)
        selected=[]
        for i,left in enumerate(distinct[:6]):
            if not left['independent_ok']:continue
            for right in distinct[i+1:6]:
                if not right['independent_ok']:continue
                # At most two actual simultaneous sources, including followers.
                if any(not any(h.public==r['id'] and abs(h.aligned-r['origin'])<.16
                               for r in (left,right)) for h in self.followers):continue
                joint=self._joint(left,right,views,end,cache)
                if joint:
                    selected=[dict(left,joint=joint),dict(right,joint=joint)];break
            if selected:break
        if not selected and rows:
            row=rows[0]
            rival=next((r for r in rows[1:] if r['id']!=row['id'] or abs(r['origin']-row['origin'])>.16),None)
            if row['ok'] and not(rival and row['score']-rival['score']<.13):selected=[row]
        matches=[]
        for row in selected:
            rid=row['rid'];o=row['origin'];public=row['id'];variant=self.lib.identities[self.lib.by_id[rid]][1]
            if any(pub==public and abs(pr-o)<.16 for pub,pr in self.emitted):continue
            # The winner may no longer be in the live list on the next tick.
            # A defeated hypothesis cannot subsequently acquire the display
            # using the shared prefix that just lost this comparison.
            winner=self._hypothesis(row)
            for alt in rows:
                if not alt.get('competitive_contradictions') or alt['id']==public:continue
                if any(alt['rid']==r['rid'] and alt['origin']==r['origin'] for r in selected):continue
                for h in self.states:
                    if h.rid==alt['rid'] and abs(h.origin-alt['origin'])<=.08:
                        if self._has_distinct_audio(h, winner, end):
                            continue
                        h.consumed_until=end;h.blocks.clear();h.hashes.clear();h.intervals.clear()
                        h.fit=None;h.aligned=None;h.spectral=0;h.spectrum_stamp=-1e9
            self.emitted.append((public,o));self.states=[s for s in self.states if not(s.public==public and abs(s.origin-o)<.16)]
            while len(self.emitted)>64:self.emitted.pop(0)
            duration=self.lib.track_duration(self.lib.by_id[rid])
            # A late rescue result may have been nominated while the voice
            # was still playing. Account only for measured retrieval delay,
            # bounded by the same 750 ms horizon as the acoustic evidence.
            grace = .35
            if winner.first <= o+duration and row['blocks'] >= 2:
                grace = min(.75, grace+winner.retrieval_lag)
            visible=wall-o-duration<=grace and (o>=self.last_origin-.18 or bool(row.get('joint'))
                                              or self._surrounds_last(winner))
            self.decisions.append(dict(row,stamp=end,wall=wall,visible=visible))
            if not visible:self.counters['late']+=1;continue
            if not row.get('joint'):self.followers=[]
            winner.published_until=winner.last
            self.followers.append(winner)
            self.last_origin=max(self.last_origin,o)
            matches.append((Match(public,end-o,end,1.,row['hashes'],0,max(0.,end-o-duration),rid,variant),row['view']))
        return matches

    def step(self,pcm,end,arrivals,wall):
        matches=self.step_many(pcm,end,arrivals,wall)
        return matches[0] if matches else None

    def continuations(self,pcm,end,*,cache=None):
        # Refresh a confirmed long recording only when *new* aligned acoustic
        # evidence arrives, so its following cues can be published without a
        # second occurrence or extending playback through silence.
        self.followers=[h for h in self.followers if end-h.aligned<=self.lib.track_duration(h.n)+self.lib.cfg.fresh]
        matches=[];views=dict(audio_views(pcm,getattr(self.lib,'audio_channel_mask',0)))
        if cache is None:cache={}
        for h in self.followers:
            r=self._process(h,views,end,cache)
            if r and h.last>h.published_until+1e-6 and end-h.last<=.35:
                h.published_until=h.last
                matches.append((Match(h.public,end-h.aligned,end,1.,0,0,max(0.,end-h.last),h.rid,h.variant),h.view))
        return matches

    def continuation(self,pcm,end):
        matches=self.continuations(pcm,end)
        return matches[0] if matches else None

from .multi import PriorityVerifyChannel,Channel
from .live import Engine,Display
from .fingerprint import Evidence
from .veyra_worker import _clock_us

class SequenceChannel(PriorityVerifyChannel):
    def __init__(self,resource,npc_mode='precision',budget_ms=200.,*,mode=2):
        self.mode=mode;self.arrivals=[];self.new_pcm=False;self.sequence_stats={}
        self.published_lanes=[];self.lane_presentations={}
        super().__init__(resource,npc_mode,budget_ms)

    def expected_snapshot(self, end):
        # Sequence scores both speakers on original PCM. It never consumes
        # the legacy single-anchor switch guard or its full-index probe.
        return None

    def submit(self,window,proposals=()):
        with self.cv:
            if self.closed or self.error:return
            self.latest_window=window;self.new_pcm=True;self.cv.notify()
    def submit_proposals(self,window,proposals,generation,source='primary'):
        with self.cv:
            if self.closed or generation!=self.generation or self.error:return
            if proposals:
                # Apply the same age rule as step_many while queued, so a slow
                # verifier cannot retain PCM windows it would only discard.
                if self.latest_window is not None:
                    end=self.latest_window.end
                    width=self.resource.config.window
                    self.arrivals=[(w,p) for w,p in self.arrivals if end-w.end<=width]
                    if end-window.end>width:return
                # Keep all timely lanes, track their acoustic timestamps independently.
                self.arrivals.append((window,tuple(proposals)))
                self.cv.notify()
    def reset(self):
        with self.cv:
            self.arrivals=[];self.new_pcm=False
            self.published_lanes=[];self.lane_presentations={}
            super().reset()

    def report_snapshots(self):
        with self.cv:
            # A reused slot owns a fresh Engine, whose local occurrence starts
            # at 1 again. Scope it to the utterance token so the next voice is
            # accepted, while repeated delivery of this report stays a no-op.
            return [dict(d.police_report,channel=f'{self.resource.id}:{slot}',
                         occurrence=(token,d.police_report['occurrence']))
                    for slot,token,d in self.published_lanes if d.police_report]

    def source_snapshots(self,end):
        with self.cv:
            sources=[]
            for slot,token,d in self.published_lanes:
                m=d.line.match
                if m and m.reference_id and end-d.line.source_end<=self.resource.config.window:
                    sources.append((m.reference_id,m.offset_seconds+end-m.capture_timestamp))
            return sources

    def captions(self,now,offset):
        from .multi import channel_presentation
        with self.cv:
            captions=[]
            for slot,token,display in self.published_lanes:
                saved=self.lane_presentations.get(slot)
                if saved is None or saved[0]!=token or saved[1].offset_ms!=round(offset*1000):
                    saved=(token,channel_presentation(self.resource.config))
                    self.lane_presentations[slot]=saved
                presenter=saved[1];presenter.offset_ms=round(offset*1000)
                display.offset=offset;presenter.publish(display,round(now*1e6));s=presenter.caption
                if not s or not s.get('valid_until_us') or s['valid_until_us']<=round(now*1e6):continue
                captions.append(dict(s,channel=f'{self.resource.id}:{slot}',priority=self.resource.priority,
                    presentation_id=f'{token}:{s.get("presentation_id","")}',capture_timestamp=s['playout_us']/1e6,
                    source_text=s['source'],translated_text=s['translation']))
            return captions

    def caption(self,now,offset):
        captions=self.captions(now,offset)
        return captions[0] if captions else None

    def _run(self):
        from time import perf_counter
        lib=seq=None
        try:
            lib=self.resource.open()
            seq=Sequence(lib,self.mode)
            lanes=[];gen=-1;self.ready.set()
            while True:
                with self.cv:
                    self.cv.wait_for(lambda:self.closed or self.new_pcm or bool(self.arrivals and self.latest_window))
                    if self.closed:return
                    cur=self.generation;w=self.latest_window;packets,self.arrivals=self.arrivals,[]
                    self.new_pcm=False
                if cur!=gen:
                    lanes=[];seq.reset();gen=cur
                if w is None:continue
                t=perf_counter()
                # No need to resample empty searches; presentation retains its own clock.
                matches=[]
                if packets or seq.states or seq.followers:
                    lib.audio_channel_mask=w.channel_mask
                    y=w.pcm(lib.cfg,multichannel=True)
                    arrivals=[(ww.end,len(ww.pcm(lib.cfg,multichannel=True)),pp) for ww,pp in packets]
                    cache={}
                    matches=seq.step_many(y,w.end,arrivals,_clock_us()/1e6,cache=cache)
                    matches+=seq.continuations(y,w.end,cache=cache)
                for match,view in matches:
                    origin=match.capture_timestamp-match.offset_seconds
                    lane=next((v for v in lanes if v['id']==match.audio_id and abs(v['origin']-origin)<.16),None)
                    if lane is None:
                        free=[v for v in lanes if v['end']<=origin+.02]
                        if free:lane=max(free,key=lambda v:v['end'])
                        elif len(lanes)<2:
                            lane=dict(slot=len(lanes));lanes.append(lane)
                        else:continue
                        display=Display();engine=Engine(lib,display)
                        lane.update(id=match.audio_id,origin=origin,display=display,engine=engine,
                                    token=(cur,lane['slot'],round(origin*lib.cfg.rate)),
                                    end=origin+lib.track_duration(lib.by_id[match.reference_id or match.audio_id]))
                    ev=Evidence(match,can_switch=True,can_lock=True,split_pcm_confirmed=True,query_view=view)
                    lane['engine']._apply_evidence(ev,w.end,0.,False,t)
                with self.cv:
                    self.processed_windows+=1
                    if cur==self.generation and not self.closed and matches:
                        snapshots=[]
                        for lane in lanes:
                            published=Display()
                            for k in ('line','title','duration','cues','level','work_ms','music','source_kind','police_status','police_report'):
                                setattr(published,k,getattr(lane['display'],k))
                            snapshots.append((lane['slot'],lane['token'],published))
                        self.published_lanes=snapshots
                        self.published=snapshots[-1][2]
                        self.anchor=lanes[-1]['engine'].tracker.anchor;self.evidence_at=w.end
                    self.cv.notify_all()
        except BaseException as exc:
            self.error=f'{type(exc).__name__}: {exc}'
        finally:
            self.ready.set()
            if seq is not None:seq.close()
            if lib is not None:lib.close()

    def close(self,wait=True):
        super().close(wait)
        with self.cv:
            self.arrivals=[]
            self.published_lanes=[];self.lane_presentations={}
