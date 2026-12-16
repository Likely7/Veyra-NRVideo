"""Sequence-only early nomination, prompt dispatch and independent sound checks."""
import threading
import unittest
from types import SimpleNamespace as NS
from unittest.mock import patch
import numpy as np
from gamesub.priority_verify import DiscoveryWorker
from gamesub.target_fingerprint import TargetLibrary
from gamesub.config import Config
from gamesub.target_fingerprint import TargetOptions
from test_police_sequence import run, sig, sr
import test_police_candidates

class EarlyNominationTests(unittest.TestCase):
    def test_longer_reference_still_needs_real_hashes_and_valid_positions(self):
        case = test_police_candidates.ShortCandidateTests('test_full_track_recovers_observed_capped_hashes')
        case.setUp()
        case.lib.tracks[1] = ('long', '', 3.)
        seed = {case.center: case.seeds}
        with patch('gamesub.native_compat.target_candidates', return_value=(
                [case.center],seed,{h:100 for h in case.query})):
            def find(q,early):
                return TargetLibrary._candidates(case.lib,q,2.35,short_rescue=True,early=early)
            self.assertFalse(find(case.query,False))
            self.assertEqual(find(case.query,True)[0]['count'],8)
            self.assertFalse(find(dict(list(case.query.items())[:5]),True))
            case.lib.tracks[1]=('long','',7.)
            self.assertFalse(find(case.query,True))

    def test_alternating_dominance_without_constant_gain(self):
        a,b=sig(201,2),sig(202,2)
        gate=(np.arange(len(a))//round(.24*sr))%2
        pcm=np.where(gate,.02*a+b,a+.02*b).astype('float32')
        arrivals={k:[('A',0.),('B',0.)] for k in (7,9,11)}
        events,seq=run({'A':a,'B':b},pcm,2,arrivals)
        self.assertEqual(sorted(x for x,t in events),['A','B'])
        self.assertTrue(any('independent' in (d.get('joint') or {}) for d in seq.decisions))
        single=np.where(gate,.02*a,a).astype('float32')
        events,_=run({'A':a,'B':b},single,2,arrivals)
        self.assertEqual([x for x,t in events],['A'])

    def test_false_early_lag_can_be_replaced_but_not_counted_twice(self):
        a=sig(210,2)
        pcm=a.copy()
        # An isolated echo precedes the much more coherent direct path.
        x=round(.12*sr)
        pcm[x:2*x]=np.roll(a[x:2*x],26)
        events,_=run({'A':a},pcm,2,{k:[('A',0.)] for k in (6,7,8)})
        self.assertEqual([x for x,t in events],['A'])
        self.assertLessEqual(events[0][1],1.0)

    def test_similar_prefix_then_wrong_tail_cannot_supply_an_independent_voice(self):
        a,b=sig(304,2),sig(307,2)
        b[:sr]=a[:sr]
        pcm=a.copy()
        pcm[sr:]*=.6
        for mode in (1,2):
            events,seq=run({'A':a,'B':b},pcm,mode,
                           {k:[('A',0.),('B',0.)] for k in (6,8,10,12,14,16)})
            self.assertEqual([x for x,t in events],['A'])
            self.assertFalse(any(d.get('joint') for d in seq.decisions))


class DeliveryTests(unittest.TestCase):
    def test_normal_batch_publishes_before_residual_and_reset_invalidates_late_result(self):
        published=threading.Event();release=threading.Event();reset=threading.Event()
        got=[]
        class Stub:
            def propose_batches(self,*args):
                yield {'test':('normal',)}
                release.wait(2)
                yield {'test':('residual',)}
            def close(self):pass
            def reset(self):reset.set()
        def submit(window,rows,generation,source):
            got.append((rows,generation,source));published.set()
        target=NS(resource=NS(id='test'),generation=2,submit_proposals=submit)
        worker=DiscoveryWorker(Stub(),'rescue')
        try:
            worker.submit(NS(end=3.),{'police':[target]})
            self.assertTrue(published.wait(1))
            worker.reset()
            release.set()
            self.assertTrue(reset.wait(2))
            self.assertEqual(got,[(('normal',),2,'rescue')])
            self.assertFalse(worker.error)
        finally:
            release.set();worker.close()
