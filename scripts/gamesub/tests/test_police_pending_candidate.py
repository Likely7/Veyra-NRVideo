"""A pending police ID must be reverified on fresh PCM before confirmation."""
from dataclasses import replace
import sqlite3
import unittest
from unittest.mock import Mock

import numpy as np

from gamesub.config import Config
from gamesub.fingerprint import Evidence,Match
from gamesub.live import Display,Engine
from gamesub.tracker import Tracker
from gamesub.target_fingerprint import TargetLibrary,TargetOptions,WaveformVerifier


class PolicePendingCandidateTest(unittest.TestCase):
    def setUp(self):
        self.cfg=Config(interval=.25)
        self.ref=np.random.default_rng(482).normal(0,.1,4*self.cfg.rate).astype('float32')
        lib=self.lib=TargetLibrary.__new__(TargetLibrary)
        lib.cfg=self.cfg;lib.options=TargetOptions();lib.references=lambda aid:self.ref if aid=='target' else None
        lib.spectral_references=None
        lib.verifier=WaveformVerifier(self.cfg.rate,lib.options)
        lib.candidate_verifier=WaveformVerifier(self.cfg.rate,replace(lib.options,correlation=.55,decoy_ratio=4.))
        lib.last_diagnostics={};lib.view_hint=None;lib.audio_channel_mask=3
        lib.tracks={1:('target','target',len(self.ref)/self.cfg.rate)};lib.by_id={'target':1}
        lib.db=sqlite3.connect(':memory:');lib.db.execute('create table tracks(n,info)')
        lib.db.execute('insert into tracks values(1,?)',('{"source_kind":"police"}',))
        lib.cues=lambda aid:[(0.,len(self.ref)/self.cfg.rate,'Hello.','你好。','Officer')]
        self.display=Display()

    def tearDown(self):self.lib.db.close()

    def query(self,position):
        n=round(self.cfg.window*self.cfg.rate);origin=round(position*self.cfg.rate)-n
        y=np.zeros(n,'float32');a=max(0,-origin);b=min(n,len(self.ref)-origin)
        if b>a:y[a:b]=self.ref[origin+a:origin+b]
        return y

    def engine(self,position=1.45,view='mid',can_lock=True):
        seed=Match('target',position,100.,1.,12,0,.02)
        def evidence(y,end,expected=None,elapsed=None):
            return Evidence(seed,query_view=view,can_lock=can_lock) if end==100. else Evidence()
        self.lib.evidence=Mock(side_effect=evidence)
        return Engine(self.lib,self.display)

    def test_new_window_pcm_can_confirm_without_second_global_retrieval(self):
        e=self.engine();e.step(self.query(1.45),100.)
        self.assertNotEqual(self.display.line.state,'LOCKED')
        e.step(self.query(1.70),100.25)
        self.assertEqual(self.display.line.state,'LOCKED')
        self.assertEqual(self.lib.evidence.call_count,1)
        self.assertEqual(self.display.line.match.capture_timestamp,100.25)
        self.assertEqual(self.display.line.match.matched_hash_count,0)

    def test_one_masked_update_does_not_erase_a_fresh_candidate(self):
        e=self.engine();e.step(self.query(1.45),100.)
        n=round(.25*self.cfg.rate);noise=np.random.default_rng(71).normal(0,.1,n)
        middle=self.query(1.70);middle[-n:]=noise;e.step(middle,100.25)
        self.assertNotEqual(self.display.line.state,'LOCKED')
        last=self.query(1.95);last[-2*n:-n]=noise;e.step(last,100.5)
        self.assertEqual(self.display.line.state,'LOCKED')

    def test_matching_old_overlap_without_new_tail_is_not_confirmation(self):
        e=self.engine();e.step(self.query(1.45),100.)
        q=self.query(1.70);n=round(.25*self.cfg.rate)
        q[-n:]=np.random.default_rng(7).normal(0,.1,n)
        e.step(q,100.25)
        self.assertNotEqual(self.display.line.state,'LOCKED')

    def test_repeating_identical_pcm_at_a_new_timestamp_does_not_confirm(self):
        e=self.engine();q=self.query(1.45);e.step(q,100.);e.step(q,100.25)
        self.assertNotEqual(self.display.line.state,'LOCKED')

    def test_candidate_expires_without_refresh_from_empty_updates(self):
        e=self.engine();e.step(self.query(1.45),100.)
        noise=np.random.default_rng(3).normal(0,.1,len(self.query(1.45))).astype('float32')
        e.step(noise,100.5);e.step(self.query(2.45),101.)
        self.assertNotEqual(self.display.line.state,'LOCKED')

    def test_silence_and_explicit_reset_discard_pending_evidence(self):
        for reset in (False,True):
            e=self.engine();e.step(self.query(1.45),100.)
            if reset:e.reset()
            else:e.step(np.zeros_like(self.query(1.45)),100.25)
            e.step(self.query(1.95),100.5)
            self.assertNotEqual(self.display.line.state,'LOCKED')

    def test_conflicting_global_result_clears_pending_candidate(self):
        e=self.engine();e.step(self.query(1.45),100.)
        self.lib.evidence=Mock(return_value=Evidence(ambiguous=True))
        noise=np.random.default_rng(3).normal(0,.1,len(self.query(1.45))).astype('float32')
        e.step(noise,100.25)
        self.lib.evidence=Mock(return_value=Evidence());e.step(self.query(1.95),100.5)
        self.assertNotEqual(self.display.line.state,'LOCKED')

    def test_original_channel_is_preserved_with_opposite_polarity_stereo(self):
        e=self.engine(view='ch0');a=self.query(1.45);b=self.query(1.70)
        e.step(np.column_stack((a,-a)),100.);e.step(np.column_stack((b,-b)),100.25)
        self.assertEqual(self.display.line.state,'LOCKED')
        self.assertEqual(e.last_evidence.query_view,'ch0')

    def test_short_partial_requires_current_coverage_before_confirmation(self):
        self.ref=self.ref[:round(1.2*self.cfg.rate)]
        self.lib.tracks[1]=('target','target',len(self.ref)/self.cfg.rate)
        e=self.engine(position=.9,can_lock=False);e.step(self.query(.9),100.)
        e.step(self.query(1.0),100.1)
        self.assertNotEqual(self.display.line.state,'LOCKED')
        e.step(self.query(1.15),100.25)
        self.assertEqual(self.display.line.state,'LOCKED')

    def test_new_voice_tail_can_confirm_just_after_source_ends(self):
        self.ref=self.ref[:self.cfg.rate]
        self.lib.tracks[1]=('target','target',1.)
        e=self.engine(position=.95);e.step(self.query(.95),100.)
        e.step(self.query(1.20),100.25)
        self.assertEqual(self.display.line.state,'LOCKED')
        self.assertAlmostEqual(self.display.line.match.offset_seconds,1.20,places=3)
        self.assertGreaterEqual(self.lib.last_diagnostics['verification']['fresh_overlap'],.03)

    def test_already_ended_voice_cannot_confirm_from_old_overlap(self):
        self.ref=self.ref[:self.cfg.rate]
        self.lib.tracks[1]=('target','target',1.)
        e=self.engine(position=1.01);e.step(self.query(1.01),100.)
        e.step(self.query(1.26),100.25)
        self.assertNotEqual(self.display.line.state,'LOCKED')

    def test_missing_reference_does_not_confirm(self):
        e=self.engine();e.step(self.query(1.45),100.)
        self.lib.references=lambda aid:None;e.step(self.query(1.70),100.25)
        self.assertNotEqual(self.display.line.state,'LOCKED')

    def test_locked_source_still_uses_existing_global_switch_guards(self):
        e=self.engine();e.tracker.accept_verified(Match('target',1.45,100.,1.,12,0,0),100.)
        if hasattr(self.lib,'verify_candidate'):
            self.lib.verify_candidate=Mock(wraps=self.lib.verify_candidate)
        e.step(self.query(1.70),100.25)
        self.assertEqual(self.lib.evidence.call_count,1)
        if hasattr(self.lib,'verify_candidate'):self.lib.verify_candidate.assert_not_called()

    def test_feature_disabled_preserves_legacy_confirmation(self):
        self.lib.options=replace(self.lib.options,pending_seconds=0.)
        e=self.engine();e.step(self.query(1.45),100.);e.step(self.query(1.70),100.25)
        self.assertNotEqual(self.display.line.state,'LOCKED')
        self.assertEqual(self.lib.evidence.call_count,2)

    def test_gap_does_not_relax_ordinary_global_confirmation(self):
        t=Tracker(self.cfg,pending_ttl=.75)
        t.update(Evidence(Match('target',1.45,100.,1.,12,0,0)),100.)
        t.update(Evidence(),100.25)
        t.update(Evidence(Match('target',1.95,100.5,.4,6,0,0)),100.5)
        self.assertNotEqual(t.line.state,'LOCKED')


if __name__=='__main__':unittest.main()
