import tempfile
from dataclasses import replace
from pathlib import Path
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import numpy as np

from gamesub.conversation import ConversationEngine
from gamesub.fingerprint import Evidence
from gamesub.live import Display
from gamesub.multi import Channel
from gamesub.tracker import Timeline
from tests.test_conversation import fixture, match


def voiced_pcm(lib, db=-17.):
    t=np.arange(round(2.35*lib.cfg.rate))/lib.cfg.rate
    return (np.sqrt(2)*10**(db/20)*np.sin(2*np.pi*440*t)).astype('float32')


class PrecisionPolicyTests(unittest.TestCase):
    def test_strong_new_speech_can_confirm_in_one_window_but_identity_rivals_cannot(self):
        with tempfile.TemporaryDirectory() as directory:
            lib,_=fixture(Path(directory))
            try:
                pcm=voiced_pcm(lib)
                for rival,expected in ((0,'第一段长话'),(15,'')):
                    display=Display();engine=ConversationEngine(lib,display)
                    candidate=replace(match('a1',101.3,1.3),runner_up=rival)
                    with patch.object(lib,'evidence',return_value=Evidence(discovery=candidate)),patch.object(engine.scoped,'support',return_value={'accepted':True,'strong':True}):
                        engine.step(pcm,101.3)
                    self.assertEqual(display.snapshot(101.3)['translated_text'],expected)
            finally:lib.close()

    def test_borderline_clear_speech_still_needs_consecutive_tracker_confirmation(self):
        with tempfile.TemporaryDirectory() as directory:
            lib,_=fixture(Path(directory))
            try:
                d=Display();engine=ConversationEngine(lib,d);pcm=voiced_pcm(lib)
                with patch.object(lib,'evidence',side_effect=lambda y,end,*a: Evidence(discovery=match('a1',end,end-100))),patch.object(engine.scoped,'support',return_value={'accepted':True,'strong':False}):
                    engine.step(pcm,101.3);self.assertEqual(d.snapshot(101.3)['translated_text'],'')
                    engine.step(pcm,101.8);self.assertEqual(d.snapshot(101.8)['translated_text'],'第一段长话')
            finally:lib.close()

    def test_confirmed_natural_segment_survives_acoustic_expiry_until_its_end(self):
        with tempfile.TemporaryDirectory() as directory:
            lib, _ = fixture(Path(directory))
            try:
                d=Display();d.title='NPC';d.duration=2.;d.cues=lib.cues('a1')
                d.line=Timeline('LOCKED','a1',1.4,101.4,102.,match('a1',101.4,1.4))
                d.presentation_token=1;d.conversation={'mode':'matched','speech_valid_until':101.8}
                channel=Channel.__new__(Channel);channel.cv=threading.Condition()
                channel.resource=SimpleNamespace(config=lib.cfg,id='npc',priority=20)
                channel.published=d;channel.presentation=channel.presentation_token=None
                shown=channel.caption(101.5,0.)
                self.assertEqual(shown['translated_text'],'第一段长话')
                self.assertEqual(shown['valid_until_us'],102000000)
                self.assertEqual(channel.caption(101.9,0.)['translated_text'],'第一段长话')
                self.assertIsNone(channel.caption(102.,0.))
            finally:lib.close()

    def test_script_and_loud_background_cannot_start_an_unheard_reply(self):
        with tempfile.TemporaryDirectory() as directory:
            lib, _ = fixture(Path(directory))
            try:
                display=Display();engine=ConversationEngine(lib,display)
                # A past anchor is known. The current PCM has no target speech.
                engine.state.observe(match('a1',101.8,1.8))
                loud=np.full(round(2.35*lib.cfg.rate),.2,dtype='float32')
                with patch.object(lib,'evidence',return_value=Evidence()),patch.object(engine.scoped,'match',return_value=None):
                    engine.step(loud,102.4)
                self.assertEqual(display.snapshot(102.4)['translated_text'],'')
                self.assertNotEqual(display.conversation['mode'],'predicted')
            finally:lib.close()

    def test_a_global_id_without_corresponding_current_sound_is_not_displayed(self):
        with tempfile.TemporaryDirectory() as directory:
            lib, _ = fixture(Path(directory))
            try:
                display=Display();engine=ConversationEngine(lib,display)
                # High reported votes alone must not bypass current PCM checks.
                wrong=np.random.default_rng(71).normal(0,.15,round(2.35*lib.cfg.rate)).astype('float32')
                with patch.object(lib,'evidence',side_effect=lambda y,end,*args: Evidence(discovery=match('a1',end,end-100))):
                    engine.step(wrong,101.3);engine.step(wrong,101.8)
                self.assertEqual(display.snapshot(101.8)['translated_text'],'')
            finally:lib.close()

    def test_context_candidate_without_acoustic_support_does_not_become_a_confirmed_recording(self):
        with tempfile.TemporaryDirectory() as directory:
            lib, _ = fixture(Path(directory))
            try:
                d=Display();engine=ConversationEngine(lib,d)
                engine.state.observe(match('a1',101.8,1.8))
                noise=np.random.default_rng(81).normal(0,.2,round(2.35*lib.cfg.rate)).astype('float32')
                with patch.object(lib,'evidence',return_value=Evidence()),patch.object(engine.scoped,'match',return_value=(match('b1',102.4,.4),['b1'])):
                    engine.step(noise,102.4)
                self.assertEqual(engine.statistics['context_matches'],0)
                self.assertEqual(engine.state.anchor.audio_id,'a1')
                self.assertNotEqual(d.line.audio_id,'b1')
                # Script completion may still supply this slot; it must remain
                # labelled as a prediction rather than fake acoustic evidence.
                if d.snapshot(102.4)['translated_text']:
                    self.assertEqual(d.conversation['mode'],'predicted')
                    self.assertTrue(d.line.audio_id.startswith('npc-prediction:'))
            finally:lib.close()

    def test_weak_volume_cannot_seed_a_scene_even_with_the_same_reported_match(self):
        with tempfile.TemporaryDirectory() as directory:
            lib,_=fixture(Path(directory))
            try:
                for db,expected in [(-20.,'a1'),(-52.,None)]:
                    d=Display();engine=ConversationEngine(lib,d)
                    with patch.object(lib,'evidence',side_effect=lambda y,end,*a: Evidence(discovery=match('a1',end,end-100))),patch.object(engine.scoped,'support',return_value={'accepted':True,'strong':False}):
                        engine.step(voiced_pcm(lib,db),101.3);engine.step(voiced_pcm(lib,db),101.8)
                    self.assertEqual(engine.state.anchor.audio_id if engine.state.anchor else None,expected)
            finally:lib.close()

    def test_good_scene_can_complete_a_reply_without_either_matcher_recognizing_it(self):
        with tempfile.TemporaryDirectory() as directory:
            lib,_=fixture(Path(directory))
            try:
                d=Display();engine=ConversationEngine(lib,d)
                self.assertFalse(engine.audible(voiced_pcm(lib,-45.),100.))
                engine.state.observe(match('a1',101.8,1.8))
                with patch.object(lib,'evidence',return_value=Evidence()),patch.object(engine.scoped,'match',return_value=None):
                    engine.step(voiced_pcm(lib,-45.),102.4)
                self.assertEqual(d.snapshot(102.4)['translated_text'],'对！')
                self.assertEqual(d.conversation['mode'],'predicted')
                self.assertEqual(d.conversation['audibility']['threshold_db'],-48.)
                self.assertEqual(engine.statistics['context_matches'],0)
            finally:lib.close()

    def test_prediction_clears_when_current_sound_becomes_too_quiet(self):
        with tempfile.TemporaryDirectory() as directory:
            lib,_=fixture(Path(directory))
            try:
                d=Display();engine=ConversationEngine(lib,d)
                engine.state.observe(match('a1',101.8,1.8))
                with patch.object(lib,'evidence',return_value=Evidence()),patch.object(engine.scoped,'match',return_value=None):
                    engine.step(voiced_pcm(lib,-25.),102.4)
                    self.assertEqual(d.conversation['mode'],'predicted')
                    engine.step(voiced_pcm(lib,-55.),102.8)
                self.assertEqual(d.snapshot(102.8)['translated_text'],'')
                self.assertIsNone(d.conversation['speech_valid_until'])
                self.assertIsNone(engine.state.prediction)
            finally:lib.close()

    def test_audible_prediction_keeps_the_continuation_threshold_until_its_end(self):
        with tempfile.TemporaryDirectory() as directory:
            lib,_=fixture(Path(directory))
            try:
                for aid in ('b1','b1other'):
                    lib.tracks[lib.by_id[aid]]=(aid,aid,3.5)
                d=Display();engine=ConversationEngine(lib,d)
                engine.state.observe(match('a1',101.8,1.8))
                with patch.object(lib,'evidence',return_value=Evidence()),patch.object(engine.scoped,'match',return_value=None):
                    engine.step(voiced_pcm(lib,-45.),102.4)
                    engine.step(voiced_pcm(lib,-45.),104.8)
                self.assertEqual(d.conversation['mode'],'predicted')
                self.assertEqual(d.conversation['audibility']['threshold_db'],-48.)
                self.assertTrue(d.snapshot(104.8)['translated_text'])
            finally:lib.close()

    def test_dc_and_a_single_loud_peak_do_not_open_the_sound_gate(self):
        with tempfile.TemporaryDirectory() as directory:
            lib,_=fixture(Path(directory))
            try:
                engine=ConversationEngine(lib,Display())
                pcm=np.full(round(2.35*lib.cfg.rate),.2,dtype='float32')
                self.assertFalse(engine.audible(pcm,100.))
                pcm[-round(.01*lib.cfg.rate):]+=voiced_pcm(lib,-5.)[-round(.01*lib.cfg.rate):]
                self.assertFalse(engine.audible(pcm,100.5))
            finally:lib.close()

    def test_different_words_in_the_next_slot_are_not_completed(self):
        with tempfile.TemporaryDirectory() as directory:
            lib,_=fixture(Path(directory))
            try:
                with lib.db:lib.db.execute("UPDATE cue SET src='No.',zh='不。' WHERE n=?",(lib.by_id['b1other'],))
                d=Display();engine=ConversationEngine(lib,d)
                engine.state.observe(match('a1',101.8,1.8))
                with patch.object(lib,'evidence',return_value=Evidence()),patch.object(engine.scoped,'match',return_value=None):
                    engine.step(voiced_pcm(lib,-20.),102.4)
                self.assertEqual(d.snapshot(102.4)['translated_text'],'')
                self.assertIsNone(engine.state.prediction)
            finally:lib.close()


if __name__=='__main__':unittest.main()
