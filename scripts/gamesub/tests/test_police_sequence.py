import unittest
"""Falsification cases, separate from captured discovery and its metrics."""
from types import SimpleNamespace as NS
import numpy as np
from gamesub.police_sequence import Sequence
from gamesub.target_fingerprint import WaveformVerifier,TargetOptions
from gamesub.priority_verify import CandidateProposal
from gamesub.config import Config
from gamesub.fingerprint import HOP
cfg=Config(window=2.35);sr=cfg.rate
def sig(seed,sec):
 rng=np.random.default_rng(seed);return rng.normal(0,.11,round(sec*sr)).astype(np.float32)
def run(refs,pcm,mode,batches,mask=None):
 class Lib:pass
 lib=Lib();lib.cfg=cfg;lib.verifier=WaveformVerifier(sr,TargetOptions());lib.options=TargetOptions()
 lib.by_id={a:i+1 for i,a in enumerate(refs)};lib.identities={n:(r.split(':')[-1],'test')for r,n in lib.by_id.items()}
 lib.references=refs.get;lib.tracks={n:(r,r,len(refs[r])/sr)for r,n in lib.by_id.items()}
 pairs=np.array([(t,(t*17+9)<<6|4)for t in range(200)],np.int32)
 lib.track_postings=NS(reference_rows=lambda *args:pairs);lib.posting_index=NS(cap=1000,counts=np.full(1<<20,51,np.int32))
 seq=Sequence(lib,mode);events=[];records=[]
 for k in range(1,round(len(pcm)/sr/.125)+1):
  end=k*.125;piece=pcm[max(0,round((end-2.35)*sr)):round(end*sr)]
  if mask is not None and k in mask:piece=piece.copy();piece[-min(len(piece),round(.125*sr)):]=0
  arrivals=[]
  for name,origin in batches.get(k,[]):
   win0=end-len(piece)/sr;d=round((win0-origin)*sr/HOP)
   hits=[(int(h),int(t)-d) for t,h in pairs if 0<=t-d<=len(piece)/HOP-5 and t<round(len(refs[name])/HOP)]
   row=dict(audio_id=name,hits=hits,count=len(hits),position=end-origin,score=len(hits),age=.01)
   arrivals.append((end,len(piece),(CandidateProposal('mid',(row,)),)))
  # Duplicate every delivery and every display tick: no new PCM or evidence.
  m=seq.step(piece,end,arrivals+arrivals,end)
  if m:events.append((m[0].audio_id,end))
  m=seq.step(piece,end,arrivals,end)
  if m:events.append((m[0].audio_id,end))
  records.append((end,list(events)))
 return events,seq

class SequenceTests(unittest.TestCase):
    def test_disjoint_confirmation_and_shared_prefix(self):
        voice=sig(31,5);other=sig(97,5);rival=voice.copy();rival[2*sr:]=other[2*sr:]
        for mode in (1,2):
            with self.subTest(mode=mode):
                single,_=run({'raw:A':voice},voice[:sr],mode,{5:[('raw:A',0.)]})
                self.assertEqual([aid for aid,_ in single],['A'])
                self.assertLess(single[0][1],1.)
                ambiguous,_=run({'raw:A':voice,'alt:B':rival},voice[:2*sr],mode,
                                {5:[('raw:A',0.),('alt:B',0.)]})
                self.assertEqual(ambiguous,[])
                resolved,_=run({'raw:A':voice,'alt:B':rival},voice[:3*sr],mode,
                               {5:[('raw:A',0.),('alt:B',0.)]})
                self.assertEqual([aid for aid,_ in resolved],['A'])
                self.assertGreater(resolved[0][1],2.)

    def test_wrong_candidates_and_duplicate_versions(self):
        voice=sig(31,5)
        for mode in (1,2):
            with self.subTest(mode=mode):
                for bad in (sig(97,2),np.zeros(2*sr)):
                    events,_=run({'raw:A':voice},bad,mode,{k:[('raw:A',0.)] for k in (5,7,9)})
                    self.assertEqual(events,[])
                events,_=run({'raw:A':voice,'fx:A':voice},voice[:sr],mode,
                             {5:[('raw:A',0.),('fx:A',0.)]})
                self.assertEqual([aid for aid,_ in events],['A'])
