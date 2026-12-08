"""Short-source overlap must support two fresh confirmations without weak locks."""
import unittest
from collections import defaultdict
import numpy as np
from gamesub.config import Config
from gamesub.fingerprint import Evidence,Match
from gamesub.target_fingerprint import TargetOptions,WaveformVerifier,TargetLibrary,TargetExtractor
from gamesub.multi import AudioWindow
from gamesub.tracker import Tracker


class PoliceOverlapTest(unittest.TestCase):
    def setUp(self):
        self.rate=11025
        self.ref=np.random.default_rng(93).normal(0,.1,round(1.2*self.rate)).astype('float32')
        self.verify=WaveformVerifier(self.rate,TargetOptions())

    def query(self,position,reference=None):
        reference=self.ref if reference is None else reference
        stop=round(position*self.rate);n=round(2.35*self.rate)
        y=np.zeros(n,'float32');first=max(0,n-stop)
        take=min(len(reference),stop)
        y[first:first+take]=reference[:take]
        return y

    def test_perfect_clean_short_source_is_not_rejected_by_long_overlap_floor(self):
        v=self.verify(self.query(1.2),self.ref,1.2)
        self.assertIsNotNone(v)
        self.assertTrue(v['short_reference'])
        self.assertTrue(v['can_confirm'])
        self.assertGreater(v['correlation'],.99)

    def test_partial_short_source_can_nominate_but_needs_more_coverage_to_confirm(self):
        first=self.verify(self.query(.9),self.ref,.9)
        second=self.verify(self.query(1.15),self.ref,1.15)
        self.assertIsNotNone(first)
        self.assertIsNotNone(second)
        self.assertFalse(first['can_confirm'])
        self.assertTrue(second['can_confirm'])
        tracker=Tracker(Config(interval=.25))
        a=Match('short',.9,100.,1.,17,0,0)
        b=Match('short',1.15,100.25,1.,14,0,0)
        self.assertNotEqual(tracker.update(Evidence(a,can_lock=False),100.).state,'LOCKED')
        self.assertEqual(tracker.update(Evidence(b,can_lock=True),100.25).state,'LOCKED')

    def test_two_partial_views_cannot_lock_and_same_timestamp_is_not_confirmation(self):
        tracker=Tracker(Config(interval=.25))
        for end,pos in [(100.,.7),(100.25,.95)]:
            m=Match('short',pos,end,1.,20,0,0)
            self.assertNotEqual(tracker.update(Evidence(m,can_lock=False),end).state,'LOCKED')
        tracker=Tracker(Config(interval=.25));m=Match('short',1.,100.,1.,20,0,0)
        tracker.update(Evidence(m),100.)
        self.assertNotEqual(tracker.update(Evidence(m),100.).state,'LOCKED')

    def test_other_audio_and_wrong_position_still_fail_short_verification(self):
        other=np.random.default_rng(14).normal(0,.1,len(self.ref)).astype('float32')
        self.assertIsNone(self.verify(self.query(1.2,other),self.ref,1.2))
        self.assertIsNone(self.verify(self.query(1.2),self.ref,1.4))

    def test_long_source_keeps_original_overlap_and_correlation_requirements(self):
        x=np.random.default_rng(91).normal(0,.1,round(3*self.rate)).astype('float32')
        q=x[round(.4*self.rate):round(2.75*self.rate)]
        v=self.verify(q,x,2.75)
        self.assertIsNotNone(v)
        self.assertFalse(v['short_reference'])
        self.assertTrue(v['can_confirm'])

    def test_resources_share_features_only_for_identical_pcm_and_extractor(self):
        calls=[]
        class CountingExtractor(TargetExtractor):
            def __call__(self,y):
                calls.append((self.mode,len(y)))
                return super().__call__(y)
        lib=TargetLibrary.__new__(TargetLibrary)
        lib.query_cache=AudioWindow(self.ref,self.rate,1.2)
        a,b=CountingExtractor(self.rate,70,'raw'),CountingExtractor(self.rate,70,'raw')
        qa,qb=defaultdict(set),defaultdict(set)
        lib._add(qa,self.ref,a,(0,))
        lib._add(qb,self.ref,b,(0,))
        self.assertEqual(qa,qb)
        self.assertEqual(len(calls),1)
        lib._add(defaultdict(set),-self.ref,b,(0,))
        lib._add(defaultdict(set),self.ref,CountingExtractor(self.rate,70,'combined'),(0,))
        self.assertEqual(len(calls),3)


if __name__=='__main__':unittest.main()
