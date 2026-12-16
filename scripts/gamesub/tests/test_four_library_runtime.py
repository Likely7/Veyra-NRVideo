"""A faster probe must keep candidate competition, timing and rejection rules."""
from types import SimpleNamespace as NS
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch
import unittest

import numpy as np
from scipy.signal import resample_poly

from gamesub.config import Config
from gamesub.fingerprint import Evidence, Match, resample_audio
from gamesub.compact_postings import grouped_votes
from gamesub.conversation import ConversationEngine
from gamesub.live import Display, Engine
from gamesub.multi import AudioWindow
from gamesub.npc_native import packed_probe, _backend
from gamesub.npc_startup import suppress_media
from tests.test_conversation import fixture, match
from test_native_compat_candidates import index_from_rows


class RuntimeTests(unittest.TestCase):
    def test_sparse_votes_keep_rivals_order_edges_and_all_switch_hits(self):
        if not hasattr(_backend(), 'gs_packed_probe'):
            self.skipTest('build the current native library')
        rng = np.random.default_rng(25214)
        for k in range(16):
            rows = [sorted(zip(rng.integers(1, 220, 70), rng.integers(0, 256, 70)))
                    for _ in range(63)]
            for row in rows[:6]:
                row.extend((n,d) for n,d in ((400,7),(401,8),(402,12)))
            rows.append([(1,1)]*101)
            index = index_from_rows(rows, cap=100)
            query = {int(h):set(map(int,rng.integers(0,120,5))) for h in rng.permutation(len(rows))}
            for h in range(6):
                query[h].add(12)
            votes, scores = grouped_votes(query,index)
            floor = 3+k%4
            hits, ranking = packed_probe(index,query,floor,2)
            def accepted(r):
                return [(key,n) for key,n in r.most_common() if n>=floor]
            self.assertEqual(accepted(scores),accepted(ranking))
            required = {(n,d+i) for (n,d),count in accepted(scores) for i in (-1,0,1)}
            required.update((2,d) for d in range(-125,260))
            for pos in required:
                self.assertEqual(votes.get(pos,[]),hits.get(pos,[]))

    def test_cached_filter_preserves_pcm_for_live_rates(self):
        rng=np.random.default_rng(1837)
        for rate in (32000,44100,48000):
            samples=rng.normal(size=(rate,2)).astype('float32')
            expect=resample_poly(samples,11025,rate,axis=0)
            np.testing.assert_array_equal(expect,resample_audio(samples,rate,11025))
            np.testing.assert_array_equal(expect,AudioWindow(samples,rate,1.,3).pcm(Config(),multichannel=True))

    def test_suppression_follows_the_known_peak_and_rejects_stale_clocks(self):
        sr=11025
        x=np.arange(sr)/sr
        target=np.sin(2*np.pi*x*sr*25/512)
        second=np.sin(2*np.pi*x*sr*70/512)
        y=target+second
        rows=np.array([(i,(25<<12)|2) for i in range(46)],dtype='i4')
        hint=(.75,.75,sr,rows)
        recovered=suppress_media(y,1.,sr,hint)
        self.assertLess(abs(recovered@target),.25*abs(y@target))
        self.assertGreater(recovered@second,.99*(y@second))
        self.assertIsNone(suppress_media(y,1.7,sr,hint))
        self.assertIsNone(suppress_media(y,1.,44100,hint))
        self.assertIsNone(suppress_media(y,.7,sr,hint))

    def test_new_scene_can_probe_again_without_discarding_context(self):
        with TemporaryDirectory() as tmp:
            lib,_=fixture(Path(tmp))
            try:
                engine=ConversationEngine(lib,Display())
                old=match('a1',10.,.5)
                engine.state.observe(old)
                engine.base.last_step=10.
                self.assertFalse(engine.startup_searching())
                engine.base.last_step=10.+lib.tracks[lib.by_id['a1']][2]
                self.assertTrue(engine.startup_searching())
                self.assertIs(engine.state.anchor,old)
                engine.state.prediction=(1.,2.,[],None)
                self.assertFalse(engine.startup_searching())
            finally:
                lib.close()

    def test_early_check_does_not_replace_a_pending_candidate_on_failure(self):
        with TemporaryDirectory() as tmp:
            lib,_=fixture(Path(tmp))
            try:
                engine=Engine(lib,Display(),speech_channel=True)
                old=Match('a1',.5,10.,1.,18,0,0.)
                engine.tracker.update(Evidence(discovery=old),10.)
                y=np.full(22050,.1,'f4')
                for name,pos,age in [('a1',.75,.29),('a1',1.1,.05),('a2',.75,.05)]:
                    wrong=Match(name,pos,10.25,1.,20,0,age)
                    with patch.object(lib,'evidence',return_value=Evidence(discovery=wrong)):
                        self.assertFalse(engine.confirm_media(y,10.25))
                    self.assertIs(engine.tracker.candidate,old)
                ok=Match('a1',.75,10.25,1.,20,0,.04)
                with patch.object(lib,'evidence',return_value=Evidence(discovery=ok)):
                    self.assertTrue(engine.confirm_media(y,10.25))
                self.assertEqual(engine.tracker.anchor.audio_id,'a1')
            finally:
                lib.close()

    def test_media_mask_cannot_replace_conflicting_channels_or_confirm_itself(self):
        with TemporaryDirectory() as tmp:
            lib,_=fixture(Path(tmp))
            try:
                engine=ConversationEngine(lib,Display())
                mixed=np.random.default_rng(117).normal(0,.12,26000).astype('f4')
                reduced=np.ones_like(mixed)
                lib.query_cache=NS(media_hint=object())
                with patch.object(lib,'evidence',return_value=Evidence(ambiguous=True,query_view=None)), \
                        patch('gamesub.npc_startup.suppress_media') as suppress:
                    self.assertFalse(engine.step_probe(mixed,12.))
                    suppress.assert_not_called()
                proposal=Evidence(discovery=match('a1',12.,1.8))
                with patch.object(lib,'evidence',side_effect=[Evidence(),proposal]), \
                        patch('gamesub.npc_startup.suppress_media',return_value=reduced), \
                        patch.object(engine.scoped,'support',return_value=dict(strong=False,accepted=False)) as support, \
                        patch.object(lib,'_verify_position',return_value=None) as verify:
                    self.assertFalse(engine.step_probe(mixed,12.))
                    self.assertIs(support.call_args.args[0],mixed)
                    self.assertIs(verify.call_args.args[1],mixed)
                    self.assertIsNone(engine.state.anchor)
            finally:
                lib.close()
