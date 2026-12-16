import unittest
import threading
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
def run(refs,pcm,mode,batches,mask=None,*,delay_ticks=0,wall_lag=0.):
 class Lib:pass
 lib=Lib();lib.cfg=cfg;lib.verifier=WaveformVerifier(sr,TargetOptions());lib.options=TargetOptions()
 lib.by_id={a:i+1 for i,a in enumerate(refs)};lib.identities={n:(r.split(':')[-1],'test')for r,n in lib.by_id.items()}
 lib.references=refs.get;lib.tracks={n:(r,r,len(refs[r])/sr)for r,n in lib.by_id.items()}
 lib.track_duration=lambda n:lib.tracks[n][2]
 pairs=np.array([(t,(t*17+9)<<6|4)for t in range(200)],np.int32)
 lib.track_postings=NS(reference_rows=lambda *args:pairs);lib.posting_index=NS(cap=1000,counts=np.full(1<<20,51,np.int32))
 seq=Sequence(lib,mode);events=[];records=[];pending={}
 for k in range(1,round(len(pcm)/sr/.125)+1):
  end=k*.125;piece=pcm[max(0,round((end-2.35)*sr)):round(end*sr)]
  if mask is not None and k in mask:piece=piece.copy();piece[-min(len(piece),round(.125*sr)):]=0
  arrivals=[]
  for name,origin in batches.get(k,[]):
   win0=end-len(piece)/sr;d=round((win0-origin)*sr/HOP)
   hits=[(int(h),int(t)-d) for t,h in pairs if 0<=t-d<=len(piece)/HOP-5 and t<round(len(refs[name])/HOP)]
   row=dict(audio_id=name,hits=hits,count=len(hits),position=end-origin,score=len(hits),age=.01)
   arrivals.append((end,len(piece),(CandidateProposal('mid',(row,)),)))
  pending[k+delay_ticks]=arrivals
  arrivals=pending.pop(k,[])
  # Duplicate every delivery and every display tick: no new PCM or evidence.
  for m in seq.step_many(piece,end,arrivals+arrivals,end+wall_lag):events.append((m[0].audio_id,end))
  for m in seq.step_many(piece,end,arrivals,end+wall_lag):events.append((m[0].audio_id,end))
  records.append((end,list(events)))
 return events,seq

class SequenceMetadataTests(unittest.TestCase):
    def setUp(self):
        from gamesub.police_sequence import SequenceChannel
        from gamesub.police_metadata import PoliceState
        self.channel=SequenceChannel.__new__(SequenceChannel)
        self.channel.cv=threading.Condition()
        self.channel.resource=NS(id='police_unified')
        self.channel.published_lanes=[]
        self.state=PoliceState()

    def test_slow_verifier_only_queues_candidates_inside_the_pcm_window(self):
        channel=self.channel
        channel.resource.config=cfg
        channel.closed=False
        channel.error=''
        channel.generation=2
        channel.arrivals=[]
        proposals=[CandidateProposal('mid',())]
        for second in range(200):
            channel.latest_window=NS(end=float(second))
            channel.submit_proposals(channel.latest_window,proposals,2)
        channel.submit_proposals(NS(end=190.),proposals,2)
        self.assertEqual([w.end for w,_ in channel.arrivals],[197.,198.,199.])

    def lane(self,slot,origin,stamp,updates,*,asset='voice',occurrence=1):
        # SequenceChannel creates a fresh Engine for each new utterance; its
        # local police occurrence counter starts at 1 even when a slot is reused.
        report=dict(confirmed=True,occurrence=occurrence,updatedAt=stamp,
                    asset_id=asset,updates=updates)
        return slot,(0,slot,round(origin*sr)),NS(police_report=report)

    def publish(self,*lanes):
        self.channel.published_lanes=list(lanes)
        for report in self.channel.report_snapshots():
            self.state.apply(report)
        return self.state.snapshot()

    def test_subtitle_only_first_utterance_does_not_block_later_detail(self):
        self.publish(self.lane(0,10,11,{},asset='acknowledgement'))
        result=self.publish(self.lane(0,12,13,dict(visual=dict(state='lost'),
            mobility=dict(mode='car',model='警车')),asset='description'))
        self.assertEqual(result['visual']['state'],'lost')
        self.assertEqual(result['mobility']['model'],'警车')
        self.assertEqual(result['lastReport']['asset_id'],'description')

    def test_reused_slot_accepts_repeated_recording_but_not_repeat_delivery(self):
        lane=self.lane(0,10,11,dict(mobility=dict(mode='car',model='警车')))
        self.publish(lane)
        # A duplicate is not an observation and must not renew fact freshness.
        self.state.status['mobility']['updatedAt']=5
        self.assertEqual(self.publish(lane)['mobility']['updatedAt'],5)
        result=self.publish(self.lane(0,14,15,dict(mobility=dict(mode='car',model='警车'))))
        self.assertEqual(result['mobility']['updatedAt'],15)

    def test_two_lanes_keep_independent_occurrences_and_visual_transitions(self):
        air=self.lane(1,10,12,dict(deployment=dict(unit='空中单位',stage='en_route')))
        self.publish(self.lane(0,10,11,dict(visual=dict(state='lost'))),air)
        result=self.publish(self.lane(0,14,15,dict(visual=dict(state='regained'))),air)
        self.assertEqual(result['visual']['state'],'regained')
        self.assertEqual(result['deployments'][0]['updatedAt'],12)
        result=self.publish(self.lane(1,16,17,dict(deployment=dict(unit='空中单位',stage='on_scene'))))
        self.assertEqual(result['deployments'][0]['stage'],'on_scene')

    def test_local_occurrence_changes_within_one_utterance_still_apply(self):
        self.publish(self.lane(0,10,11,dict(visual=dict(state='lost'))))
        result=self.publish(self.lane(0,10,12,dict(visual=dict(state='regained')),occurrence=2))
        self.assertEqual(result['visual']['state'],'regained')

class SequenceTests(unittest.TestCase):
    def test_two_known_voices_overlapping_in_one_channel(self):
        a=sig(31,3);b=sig(97,3)
        events,_=run({'raw:A':a,'raw:B':b},a+b,1,
                     {k:[('raw:A',0.),('raw:B',0.)] for k in (5,7,9)})
        self.assertEqual(sorted(aid for aid,_ in events),['A','B'])

    def test_residual_discovery_suppresses_only_the_known_reference(self):
        from gamesub.police_residual import proposals
        a=sig(31,3);b=sig(97,3);seen=[]
        def add(query,y,extractor,shifts):seen.append(y.copy())
        lib=NS(cfg=cfg,references=lambda rid:a,verifier=WaveformVerifier(sr,TargetOptions()),
               raw=None,target=None,_add=add,last_diagnostics={},tracks={2:('B','B',3.)},
               _candidates=lambda *args:[dict(n=2,count=9,position=2.,age=.01,score=9.,hits=set())])
        result=proposals(lib,(a+b)[:2*sr],2.,[('A',2.)])
        self.assertEqual(result[0].rows[0]['audio_id'],'B')
        fa=lib.verifier._filter(a[:2*sr]);fb=lib.verifier._filter(b[:2*sr]);residual=seen[0]
        def correlation(x,y):return abs(float(x@y))/np.sqrt(float(x@x)*float(y@y))
        self.assertLess(correlation(residual,fa),.01)
        self.assertGreater(correlation(residual,fb),.99)
        seen.clear()
        self.assertEqual(proposals(lib,a[:2*sr],2.,[('A',2.)]),())
        self.assertEqual(seen,[])  # No extra full-index lookup for a clean single voice.

    def test_staggered_overlap_keeps_first_source(self):
        a=sig(31,3);b=sig(97,2)
        pcm=a.copy();shift=round(.5*sr);pcm[shift:shift+len(b)]+=.65*b
        events,seq=run({'raw:A':a,'raw:B':b},pcm,1,
                      {k:[('raw:A',0.),('raw:B',.5)] for k in (5,7,9,11)})
        self.assertEqual(sorted(aid for aid,_ in events),['A','B'])
        self.assertTrue(any(r.get('joint') for r in seq.decisions))

    def test_delayed_rescue_of_short_voice_does_not_replay_stale_audio(self):
        a=sig(31,1.125)
        pcm=np.pad(a,(0,sr))
        for mode in (1,2):
            events,_=run({'A':a},pcm,mode,{8:[('A',0.)]},delay_ticks=4,wall_lag=.1)
            self.assertEqual(events,[('A',1.5)])
            stale,_=run({'A':a},pcm,mode,{8:[('A',0.)]},delay_ticks=4,wall_lag=.4)
            self.assertEqual(stale,[])
            # The same age without an in-time candidate is not a late retrieval.
            late,_=run({'A':a},pcm,mode,{12:[('A',0.)]},wall_lag=.1)
            self.assertEqual(late,[])

    def test_longer_voice_confirmed_after_short_interruption(self):
        # The short reply locks first. A delayed proposal for the surrounding
        # report still contains independent audio before AND after the reply.
        a=sig(31,2.25);b=sig(97,1.)
        shift=round(.5*sr)
        pcm=a.copy();pcm[shift:shift+len(b)]+=1.5*b
        for mode in (1,2):
            events,seq=run({'A':a,'B':b},pcm,mode,{10:[('B',.5)],17:[('A',0.)]})
            self.assertEqual([name for name,_ in events],['B','A'])
            self.assertAlmostEqual(seq.last_origin,.5,places=3)
            # A prefix ending under the reply cannot reappear on its own.
            masked=pcm.copy();masked[shift+len(b):]=sig(11,len(masked[shift+len(b):])/sr)
            events,_=run({'A':a,'B':b},masked,mode,{10:[('B',.5)],17:[('A',0.)]})
            self.assertEqual([name for name,_ in events],['B'])

    def test_absent_second_voice_is_not_inferred_from_nomination(self):
        a=sig(31,3);b=sig(97,3)
        events,seq=run({'raw:A':a,'raw:B':b},a,1,
                      {k:[('raw:A',0.),('raw:B',0.)] for k in (5,7,9)})
        self.assertEqual([aid for aid,_ in events],['A'])
        self.assertFalse(any(r.get('joint') for r in seq.decisions))

    def test_shared_prefix_is_not_a_second_voice(self):
        a=sig(31,3);b=a.copy();b[2*sr:]=sig(97,1)
        events,seq=run({'raw:A':a,'raw:B':b},a,1,
                      {k:[('raw:A',0.),('raw:B',0.)] for k in (5,7,9,17,19)})
        self.assertEqual([aid for aid,_ in events],['A'])
        self.assertFalse(any(r.get('joint') for r in seq.decisions))

    def test_stereo_overlap_and_duplicate_reference_versions(self):
        a=sig(31,3);b=sig(97,3);pcm=np.column_stack((a,b))
        events,seq=run({'raw:A':a,'fx:A':a,'raw:B':b},pcm,1,
                      {k:[('raw:A',0.),('fx:A',0.),('raw:B',0.)] for k in (5,7,9)})
        self.assertEqual(sorted(aid for aid,_ in events),['A','B'])

    def test_dual_caption_output_independent_deadlines_reset_and_offset(self):
        from gamesub.police_sequence import SequenceChannel
        from gamesub.live import Display
        from gamesub.tracker import Timeline
        from gamesub.fingerprint import Match
        channel=SequenceChannel.__new__(SequenceChannel)
        channel.cv=threading.Condition();channel.resource=NS(id='police_unified',priority=30,config=cfg)
        channel.lane_presentations={};channel.published_lanes=[]
        for slot,(aid,text) in enumerate((('A','收到。'),('B','各单位注意，嫌犯正在向东行驶，请立即前往下一个路口进行拦截。'))):
            display=Display();display.duration=3.;display.source_kind='police'
            display.cues=[(0,3.,aid,text,None)]
            m=Match(aid,1.,101.,1.,20,0,0)
            display.line=Timeline('LOCKED',aid,1.,101.,102.,m,1)
            channel.published_lanes.append((slot,(0,slot,100*sr),display))
        first=channel.captions(101.,0.)
        self.assertEqual([c['audio_id'] for c in first],['A','B'])
        self.assertNotEqual(first[0]['presentation_id'],first[1]['presentation_id'])
        self.assertLess(first[0]['valid_until_us'],first[1]['valid_until_us'])
        self.assertEqual([c['audio_id'] for c in channel.captions(first[0]['valid_until_us']/1e6,0.)],['B'])
        self.assertEqual(channel.captions(101.,10.),[])
        channel.published_lanes=[];channel.lane_presentations={}
        self.assertEqual(channel.captions(101.,0.),[])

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
