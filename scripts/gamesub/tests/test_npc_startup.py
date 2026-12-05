"""Extra NPC startup windows may use strong admission, never normal vote accumulation."""
from dataclasses import asdict, replace
from pathlib import Path
import tempfile
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import numpy as np

from gamesub.config import Config
from gamesub.conversation import ConversationEngine
from gamesub.fingerprint import Evidence
from gamesub.live import Display
from gamesub.multi import AudioWindow, Channel
from gamesub.resources import Resource, capture_config
from tests.test_conversation import fixture, match
from tests.test_multi_resources import eventually
from tests.test_npc_precision import voiced_pcm


class StartupAdmissionTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.lib,_=fixture(Path(self.temp.name))
        self.display=Display();self.engine=ConversationEngine(self.lib,self.display)
        self.pcm=voiced_pcm(self.lib)

    def tearDown(self):
        self.lib.close();self.temp.cleanup()

    def discovery(self,y,end,*args):return Evidence(discovery=match('a1',end,end-100-.25))

    def test_strong_window_between_regular_ticks_can_publish_first_sentence(self):
        with patch.object(self.lib,'evidence',side_effect=self.discovery),patch.object(self.engine.scoped,'support',
                side_effect=lambda y,end,m:dict(accepted=True,strong=end>=101.75)):
            self.engine.step(self.pcm,101.5)
            self.assertEqual(self.display.snapshot(101.5)['translated_text'],'')
            self.assertTrue(self.engine.step_probe(self.pcm,101.75))
            self.assertEqual(self.display.snapshot(101.75)['translated_text'],'第一段长话')
            self.assertEqual(self.engine.state.anchor.capture_timestamp,101.75)

    def test_failed_extra_windows_leave_original_pending_confirmation_intact(self):
        with patch.object(self.lib,'evidence',side_effect=self.discovery),patch.object(self.engine.scoped,'support',
                return_value=dict(accepted=True,strong=False)):
            self.engine.step(self.pcm,101.5)
            before=self.engine.base.tracker.candidate
            for end in (101.625,101.75,101.875):
                self.assertFalse(self.engine.step_probe(self.pcm,end))
                self.assertEqual(self.engine.base.tracker.candidate,before)
                self.assertEqual(self.engine.base.tracker.hits,1)
                self.assertEqual(self.display.snapshot(end)['translated_text'],'')
            self.engine.step(self.pcm,102.)
            self.assertEqual(self.display.snapshot(102.)['translated_text'],'第一段长话')
        self.assertEqual((self.lib.cfg.interval,self.lib.cfg.confirm),(.5,2))

    def test_rivals_ambiguity_incomplete_coverage_and_wrong_current_sound_cannot_publish(self):
        for ev in (Evidence(discovery=replace(match('a1',101.75,1.75),runner_up=15)),
                   Evidence(discovery=match('a1',101.75,1.75),ambiguous=True),
                   Evidence(discovery=match('a1',101.75,1.75),can_lock=False),Evidence()):
            with self.subTest(evidence=ev),patch.object(self.lib,'evidence',return_value=ev),\
                    patch.object(self.engine.scoped,'support',return_value=dict(accepted=True,strong=True)):
                self.assertFalse(self.engine.step_probe(self.pcm,101.75))
                self.assertIsNone(self.engine.state.anchor)
        noise=np.random.default_rng(81206).normal(0,.15,len(self.pcm)).astype('float32')
        with patch.object(self.lib,'evidence',side_effect=self.discovery):
            self.assertFalse(self.engine.step_probe(noise,101.75))
        self.assertEqual(self.display.snapshot(101.75)['translated_text'],'')

    def test_quiet_target_and_real_shared_prefix_cannot_start_a_probe_caption(self):
        with patch.object(self.lib,'evidence',side_effect=self.discovery),\
                patch.object(self.engine.scoped,'support',return_value=dict(accepted=True,strong=True)):
            self.assertFalse(self.engine.step_probe(voiced_pcm(self.lib,-55.),101.75))
        import soundfile as sf
        from tests.test_stereo_resources import reference
        a=reference(410,self.lib.cfg.rate)
        b=a.copy();b[round(2.0*self.lib.cfg.rate):]=reference(411,self.lib.cfg.rate)[round(2.0*self.lib.cfg.rate):]
        for aid,pcm in [('a1',a),('a2',b)]:
            p=Path(self.temp.name)/(aid+'.wav');sf.write(p,pcm,self.lib.cfg.rate,subtype='FLOAT')
            self.lib.add(p,aid)
        query=a[:round(1.75*self.lib.cfg.rate)]
        for end in (101.5,101.625,101.75):
            self.assertFalse(self.engine.step_probe(query,end))
            self.assertIsNone(self.engine.state.anchor)
        self.assertEqual(self.display.snapshot(101.75)['translated_text'],'')

    def test_stereo_probe_uses_verified_channel_and_stops_after_first_anchor(self):
        ev=Evidence(discovery=match('a1',101.75,1.75),query_view='ch1')
        pcm=np.column_stack((np.zeros_like(self.pcm),self.pcm))
        with patch.object(self.lib,'evidence',return_value=ev)as discover,\
                patch.object(self.engine.scoped,'support',return_value=dict(accepted=True,strong=True)):
            self.assertTrue(self.engine.step_probe(pcm,101.75))
            np.testing.assert_array_equal(self.engine.base.query_pcm,self.pcm)
            discover.reset_mock()
            self.assertFalse(self.engine.step_probe(pcm,101.875))
            discover.assert_not_called()
            self.engine.reset()
            self.assertTrue(self.engine.startup_searching())

    def test_npc_only_capture_can_supply_extra_windows_without_changing_matching_configuration(self):
        resource=Resource('npc',Path('npc.sqlite'),Config(),conversations=Path('conversation.json'))
        self.assertEqual(capture_config([resource]).interval,.125)
        self.assertEqual(resource.config.interval,.5)

    def test_late_strong_proof_cannot_rewind_an_already_processed_regular_window(self):
        with patch.object(self.lib,'evidence',side_effect=self.discovery),\
                patch.object(self.engine.scoped,'support',return_value=dict(accepted=True,strong=False)):
            self.engine.step(self.pcm,101.5)
        before=self.engine.base.tracker.candidate
        with patch.object(self.engine.scoped,'support',return_value=dict(accepted=True,strong=True)):
            evidence=self.discovery(self.pcm,101.375)
            self.assertFalse(self.engine.accept_probe(self.pcm,101.375,evidence))
        self.assertEqual(self.engine.base.last_step,101.5)
        self.assertEqual(self.engine.base.tracker.candidate,before)


class StartupSchedulingTests(unittest.TestCase):
    def resource(self):
        return SimpleNamespace(id='npc',priority=20,config=Config(),conversations=Path('catalog.json'),
            open=lambda:SimpleNamespace(cfg=Config(),native_backend=object(),accepts_multichannel=True,
                                        conversations=object(),close=lambda:None))

    @staticmethod
    def window(end):return AudioWindow(np.ones(27000,'float32'),11025,end)

    def test_slow_extra_query_cannot_block_two_consecutive_regular_windows(self):
        entered=threading.Event();release=threading.Event();calls=[]
        class Fake:
            def __init__(self,lib,d):pass
            def reset(self):pass
            def startup_searching(self):return True
            def step(self,y,end):calls.append(end)
            def step_probe(self,y,end):
                entered.set()
                if not release.wait(3):raise AssertionError('release timeout')
                return False
        with patch('gamesub.conversation.ConversationEngine',Fake):
            channel=Channel(self.resource())
            try:
                self.assertTrue(channel.ready.wait(3));channel.submit(self.window(101.5))
                eventually(lambda:channel.processed_windows==1)
                channel.submit(self.window(101.625));self.assertTrue(entered.wait(3))
                for count,end in [(2,102.),(3,102.5)]:
                    channel.submit(self.window(end))
                    eventually(lambda:channel.processed_windows==count,timeout=.5)
                self.assertEqual(calls,[101.5,102.,102.5])
            finally:release.set();channel.close()

    def test_regular_pending_window_cannot_be_evicted_by_extra_probe(self):
        entered=threading.Event();release=threading.Event();calls=[]
        class Fake:
            def __init__(self,lib,display):self.lib,self.d=lib,display
            def reset(self):pass
            def startup_searching(self):return True
            def step(self,y,end):
                calls.append(('stock',end))
                if end==101.5:entered.set();self.assert_release()
            def assert_release(self):
                if not release.wait(3):raise AssertionError('release timeout')
            def step_probe(self,y,end):calls.append(('probe',end));return False
        with patch('gamesub.conversation.ConversationEngine',Fake):
            channel=Channel(self.resource())
            try:
                self.assertTrue(channel.ready.wait(3));self.assertEqual(channel.error,'')
                channel.submit(self.window(101.5));self.assertTrue(entered.wait(3))
                channel.submit(self.window(101.625))
                channel.submit(self.window(102.))
                channel.submit(self.window(102.125))
                release.set();eventually(lambda:channel.processed_windows==2)
                self.assertEqual([x for x in calls if x[0]=='stock'],[('stock',101.5),('stock',102.)])
                channel.submit(self.window(102.25))
                eventually(lambda:('probe',102.25) in calls)
                channel.submit(self.window(102.5));eventually(lambda:channel.processed_windows==3)
                self.assertEqual(calls[-1],('stock',102.5))
            finally:release.set();channel.close()

    def test_reset_discards_successful_probe_in_flight_and_restarts_regular_phase(self):
        entered=threading.Event();release=threading.Event();calls=[]
        class Fake:
            def __init__(self,lib,d):self.d=d;self.base=SimpleNamespace(last_evidence=Evidence())
            def reset(self):pass
            def startup_searching(self):return True
            def step(self,y,end):calls.append(('stock',end))
            def step_probe(self,y,end):
                calls.append(('probe',end));entered.set()
                if not release.wait(3):raise AssertionError('release timeout')
                self.d.title='stale';return True
        with patch('gamesub.conversation.ConversationEngine',Fake):
            channel=Channel(self.resource())
            try:
                self.assertTrue(channel.ready.wait(3));channel.submit(self.window(101.5))
                eventually(lambda:channel.processed_windows==1)
                channel.submit(self.window(101.625));self.assertTrue(entered.wait(3))
                channel.reset();release.set();eventually(lambda:channel.npc_discovery.processed==1)
                self.assertEqual(channel.published.title,'')
                channel.submit(self.window(101.75));eventually(lambda:channel.processed_windows==2)
                self.assertEqual(calls[-1],('stock',101.75))
            finally:release.set();channel.close()


if __name__=='__main__':unittest.main()
