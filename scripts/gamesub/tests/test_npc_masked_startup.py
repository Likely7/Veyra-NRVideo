"""A mixed-audio coverage failure needs independent, current reference proof."""
from dataclasses import replace
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from gamesub.conversation import ConversationEngine
from gamesub.fingerprint import Evidence, HOP
from gamesub.live import Display
from tests.test_conversation import fixture, match
from tests.test_npc_precision import voiced_pcm


class MaskedStartupTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.lib,_=fixture(Path(self.temp.name))
        self.engine=ConversationEngine(self.lib,Display());self.y=voiced_pcm(self.lib)
        self.end=101.75;self.m=match('a1',self.end,1.75);self.ev=Evidence(discovery=self.m)
        self.duration=len(self.y)/self.lib.cfg.rate;self.frame=HOP/self.lib.cfg.rate
        self.center=round((self.m.offset_seconds-self.duration)/self.frame)
        self.proof=(self.center,23,int((self.duration-.05)/self.frame))
        self.coverage=dict(accepted=False,strong=False,fresh_hashes=2,fresh_pairs=2,
                           query_pairs=69,coverage=2/69,span=.35,age=.05)

    def tearDown(self):self.lib.close();self.temp.cleanup()

    def test_full_candidate_and_current_reference_proof_can_survive_background_coverage(self):
        with patch.object(self.lib,'evidence',return_value=self.ev),\
                patch.object(self.engine.scoped,'support',return_value=self.coverage),\
                patch.object(self.lib,'_verify_position',return_value=self.proof)as verify:
            self.assertTrue(self.engine.step_probe(self.y,self.end))
            self.assertEqual(self.engine.d.snapshot(self.end)['audio_id'],'a1')
            self.assertEqual(self.engine.d.snapshot(self.end)['translated_text'],'第一段长话')
            verify.assert_called_once()  # Promotion and final admission use the same PCM proof.
            self.assertEqual(self.engine.quality['coverage'],2/69)
            self.assertEqual(self.engine.quality['reference_verification']['hash_count'],23)

    def test_regular_first_confirmation_uses_the_same_proof(self):
        with patch.object(self.lib,'evidence',return_value=self.ev),\
                patch.object(self.engine.scoped,'support',return_value=self.coverage),\
                patch.object(self.lib,'_verify_position',return_value=self.proof)as verify:
            self.engine.step(self.y,self.end)
            self.assertEqual(self.engine.d.snapshot(self.end)['translated_text'],'第一段长话')
            verify.assert_called_once()

    def test_reference_failure_stale_sparse_and_wrong_position_still_reject(self):
        for proof in (None,(self.center,11,self.proof[2]),
                      (self.center,23,int((self.duration-.4)/self.frame)),
                      (self.center+20,23,self.proof[2])):
            with self.subTest(proof=proof),patch.object(self.lib,'evidence',return_value=self.ev),\
                    patch.object(self.engine.scoped,'support',return_value=self.coverage),\
                    patch.object(self.lib,'_verify_position',return_value=proof):
                self.engine.reset()
                self.assertFalse(self.engine.step_probe(self.y,self.end))
                self.assertIsNone(self.engine.state.anchor)

    def test_global_rivals_ambiguity_coverage_flag_and_wrong_channel_cannot_use_reference_rescue(self):
        cases=(replace(self.ev,discovery=replace(self.m,runner_up=15)),
               replace(self.ev,ambiguous=True),replace(self.ev,can_lock=False),
               replace(self.ev,query_view=None),Evidence())
        for ev in cases:
            with self.subTest(evidence=ev),patch.object(self.lib,'evidence',return_value=ev),\
                    patch.object(self.engine.scoped,'support',return_value=self.coverage),\
                    patch.object(self.lib,'_verify_position',return_value=self.proof)as verify:
                self.engine.reset();self.assertFalse(self.engine.step_probe(self.y,self.end))
                verify.assert_not_called()

    def test_after_first_anchor_existing_admission_is_not_changed(self):
        self.engine.state.observe(self.m)
        with patch.object(self.engine.scoped,'support',return_value=self.coverage),\
                patch.object(self.lib,'_verify_position',return_value=self.proof)as verify:
            self.engine.base.last_evidence=self.ev
            self.assertFalse(self.engine.admit_match(self.y,self.end,self.m))
            verify.assert_not_called()

    def test_reference_cache_cannot_cross_pcm_or_reset(self):
        with patch.object(self.engine.scoped,'support',return_value=self.coverage),\
                patch.object(self.lib,'_verify_position',side_effect=[self.proof,None,self.proof])as verify:
            self.assertTrue(self.engine._match_quality(self.y,self.end,self.m,self.ev)['accepted'])
            self.assertFalse(self.engine._match_quality(self.y.copy(),self.end,self.m,self.ev)['accepted'])
            self.engine.reset()
            self.assertTrue(self.engine._match_quality(self.y,self.end,self.m,self.ev)['accepted'])
            self.assertEqual(verify.call_count,3)

    def test_real_masked_reference_accepts_but_voice_alone_noise_tone_and_wrong_position_do_not(self):
        import numpy as np
        import soundfile as sf
        from tests.test_speech_overlap import bursts
        sr=self.lib.cfg.rate;ref,foreground=bursts(351,sr),bursts(44,sr)
        wav=Path(self.temp.name)/'target.wav';sf.write(wav,ref,sr,subtype='FLOAT')
        self.lib.add(wav,'a1')
        first=round(3.15*sr);stop=first+round(self.lib.cfg.window*sr)
        mixed=ref[first:stop]+3*foreground[first:stop]
        m=match('a1',200.,stop/sr);ev=Evidence(discovery=m)
        rng=np.random.default_rng(6617);t=np.arange(len(mixed))/sr
        with patch.object(self.engine.scoped,'support',return_value=self.coverage):
            self.assertTrue(self.engine._match_quality(mixed,200.,m,ev)['accepted'])
            for wrong in (foreground[first:stop],rng.normal(0,.2,len(mixed)).astype('float32'),
                          (.2*np.sin(2*np.pi*440*t)).astype('float32')):
                self.assertFalse(self.engine._match_quality(wrong,200.,m,ev)['accepted'])
            shifted=replace(m,offset_seconds=m.offset_seconds+60*HOP/sr)
            self.assertFalse(self.engine._match_quality(mixed,200.,shifted,Evidence(discovery=shifted))['accepted'])


if __name__=='__main__':unittest.main()
