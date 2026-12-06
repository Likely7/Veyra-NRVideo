"""Real DCT/candidate checks and independent latest-PCM scheduling."""
from dataclasses import replace
import sqlite3
import threading
import time
from types import SimpleNamespace
from unittest.mock import Mock, patch
import unittest

import numpy as np

from gamesub.config import Config
from gamesub.fingerprint import Evidence, Match
from gamesub.live import Display, Engine
from gamesub.multi import MultiEngine, PriorityVerifyChannel
from gamesub.priority_verify import CandidateProposal
from gamesub.target_fingerprint import TargetLibrary, TargetOptions, WaveformVerifier


CFG = Config(interval=.25, warmup=.5)
REF = np.random.default_rng(482).normal(0, .1, 4*CFG.rate).astype('float32')


def pcm(position, ref=REF):
    n = round(CFG.window*CFG.rate)
    origin = round(position*CFG.rate)-n
    y = np.zeros(n, 'float32')
    a, b = max(0, -origin), min(n, len(ref)-origin)
    if b > a:
        y[a:b] = ref[origin+a:origin+b]
    return y


def proposal(position, aid='target', view='mid'):
    return CandidateProposal(view, (dict(audio_id=aid, count=12, score=12., position=position,
                                         age=.02, hits=()),))


def library(events=None):
    lib = TargetLibrary.__new__(TargetLibrary)
    lib.cfg = CFG
    lib.options = TargetOptions()
    lib.references = lambda aid: REF if aid in ('target', 'other') else None
    lib.spectral_references = None
    lib.verifier = WaveformVerifier(CFG.rate, lib.options)
    lib.candidate_verifier = WaveformVerifier(CFG.rate, replace(lib.options, correlation=.55, decoy_ratio=4.))
    lib.last_diagnostics = {}
    lib.view_hint = None
    lib.audio_channel_mask = 3
    lib.tracks = {1: ('target', 'target', 4.), 2: ('other', 'other', 4.)}
    lib.by_id = {'target': 1, 'other': 2}
    lib.db = sqlite3.connect(':memory:')
    lib.db.execute('create table tracks(n,info)')
    lib.db.executemany('insert into tracks values(?,?)', [(1, '{"source_kind":"police"}'),
                                                        (2, '{"source_kind":"police"}')])
    lib.cues = lambda aid: [(0., 4., 'Hello.', '你好。', 'Officer')]
    lib.evidence = Mock(side_effect=AssertionError('priority verification entered full discovery'))
    owner = threading.get_ident()
    if events is not None:
        events.append(('open', owner))
    def close():
        if events is not None:
            events.append(('close', threading.get_ident()))
        lib.db.close()
    lib.close = close
    return lib


def eventually(predicate, timeout=3):
    deadline = time.monotonic()+timeout
    while time.monotonic() < deadline:
        if predicate():
            return
        threading.Event().wait(.005)
    raise AssertionError('condition timed out')


class PriorityEngineTest(unittest.TestCase):
    def setUp(self):
        self.lib = library()
        self.display = Display()
        self.engine = Engine(self.lib, self.display)

    def tearDown(self):
        self.lib.close()

    def test_first_dct_then_new_pcm_candidate_check_and_original_time(self):
        e = self.engine
        self.lib.verify_candidate = Mock(wraps=self.lib.verify_candidate)
        e.step_priority(pcm(1.45), 100., (proposal(1.45),), budget_ms=500)
        self.assertNotEqual(self.display.line.state, 'LOCKED')
        self.lib.verify_candidate.assert_not_called()
        e.step_priority(pcm(1.70), 100.25, (), budget_ms=500)
        self.assertEqual(self.display.line.state, 'LOCKED')
        self.assertEqual(self.display.line.match.capture_timestamp, 100.25)
        self.assertEqual(self.display.line.match.matched_hash_count, 0)
        self.lib.verify_candidate.assert_called_once()
        self.lib.evidence.assert_not_called()

    def test_empty_submission_does_not_prevent_delayed_first_proposal(self):
        self.engine.step_priority(pcm(1.45), 100., (), budget_ms=500)
        self.engine.step_priority(pcm(1.45), 100., (proposal(1.45),), budget_ms=500)
        self.assertEqual(self.engine.tracker.hits, 1)

    def test_same_timestamp_multiple_views_cannot_double_confirm(self):
        stereo = np.column_stack((pcm(1.45), -pcm(1.45)))
        proposals = (proposal(1.45, view='ch0'), proposal(1.45, view='ch1'))
        self.engine.step_priority(stereo, 100., proposals, budget_ms=500)
        self.engine.step_priority(stereo, 100., proposals, budget_ms=500)
        self.assertEqual(self.engine.tracker.hits, 1)
        self.assertNotEqual(self.display.line.state, 'LOCKED')

    def test_delayed_proposal_refines_continuation_without_counting_pcm_twice(self):
        e = self.engine
        e.step_priority(pcm(1.45), 100., (proposal(1.45),), budget_ms=500)
        e.step_priority(pcm(1.70), 100.25, (), budget_ms=500)
        revision = self.display.line.revision
        e.step_priority(pcm(1.70), 100.25, (proposal(1.70),), budget_ms=500)
        self.assertEqual(self.display.line.revision, revision)
        self.assertEqual(self.display.line.match.capture_timestamp, 100.25)
        e.step_priority(pcm(1.70), 100.25, (proposal(1.70),), budget_ms=500)
        self.assertEqual(self.display.line.revision, revision)

    def test_spectral_cannot_supply_the_first_discovery(self):
        self.lib._verify = Mock(return_value=None)
        self.lib.verify_candidate = Mock(side_effect=AssertionError('first pass called pending verifier'))
        self.engine.step_priority(pcm(1.45), 100., (proposal(1.45),), budget_ms=500)
        self.lib.verify_candidate.assert_not_called()
        self.assertIsNone(self.engine.tracker.candidate)

    def test_repeated_old_pcm_at_a_new_time_is_not_second_confirmation(self):
        y = pcm(1.45)
        self.engine.step_priority(y, 100., (proposal(1.45),), budget_ms=500)
        self.engine.step_priority(y, 100.25, (), budget_ms=500)
        self.assertNotEqual(self.display.line.state, 'LOCKED')

    def test_conflicting_independent_views_cannot_elect_an_id(self):
        y = np.column_stack((pcm(1.45), -pcm(1.45)))
        values = (proposal(1.45, 'target', 'ch0'), proposal(1.45, 'other', 'ch1'))
        result = self.engine.step_priority(y, 100., values, budget_ms=500)
        self.assertTrue(result.ambiguous)
        self.assertIsNone(self.engine.tracker.candidate)

    def test_stale_or_below_existing_candidate_floor_cannot_seed_tracker(self):
        for values in ((dict(audio_id='target', count=2, score=2., position=1.45, age=.02),),
                       (dict(audio_id='target', count=12, score=12., position=1.45, age=1.),)):
            self.engine.reset()
            self.engine.step_priority(pcm(1.45), 100., (CandidateProposal('mid', values),), budget_ms=500)
            self.assertIsNone(self.engine.tracker.candidate)

    def test_over_budget_positive_and_negative_leave_tracker_untouched(self):
        e = self.engine
        e.step_priority(pcm(1.45), 100., (proposal(1.45),), budget_ms=500)
        previous = e.tracker
        original = self.lib.verify_candidate
        for positive, end in [(True, 100.25), (False, 100.50)]:
            def slow(y, end, candidate, view):
                result = original(y, end, candidate, view) if positive else Evidence()
                threading.Event().wait(.015)
                return result
            self.lib.verify_candidate = slow
            result = e.step_priority(pcm(1.45+end-100), end, (), budget_ms=1)
            self.assertIsNone(result)
            self.assertIs(e.tracker, previous)
            self.assertEqual(e.tracker.hits, 1)
        self.assertEqual(e.priority_over_budget, 2)

    def test_metadata_work_is_inside_confirmation_budget(self):
        e = self.engine
        e.step_priority(pcm(1.45), 100., (proposal(1.45),), budget_ms=500)
        before = e.tracker
        original = self.lib.cues
        def slow(aid):
            threading.Event().wait(.015)
            return original(aid)
        self.lib.cues = slow
        self.assertIsNone(e.step_priority(pcm(1.70), 100.25, (), budget_ms=1))
        self.assertIs(e.tracker, before)
        self.assertNotEqual(self.display.line.state, 'LOCKED')

    def test_half_period_cannot_confirm_from_old_peaks_in_reused_pcm(self):
        # New 125 ms represent roughly the last five landmark frames.
        for hits,should_lock in (({(2,10),(1,20)},False),({(1,96),(2,97)},True)):
            with self.subTest(hits=hits):
                lib=library()
                try:
                    e=Engine(lib,Display())
                    e.step_priority(pcm(1.6),100.,[proposal(1.6)],budget_ms=500)
                    row=dict(proposal(1.725).rows[0],hits=hits)
                    with patch.object(lib,'verify_candidate',return_value=Evidence()):
                        e.step_priority(pcm(1.725),100.125,
                            [CandidateProposal('mid',(row,))],budget_ms=500)
                    self.assertEqual(e.d.line.state=='LOCKED',should_lock)
                finally:
                    lib.close()

    def test_over_budget_pending_then_complete_same_end_dct_then_new_pcm_confirms(self):
        self.lib.cfg = replace(CFG, confirm=3)
        e = self.engine = Engine(self.lib, self.display)
        e.step_priority(pcm(1.45), 100., (proposal(1.45),), budget_ms=500)
        original = self.lib.verify_candidate
        def slow(y, end, candidate, view):
            result = original(y, end, candidate, view)
            threading.Event().wait(.04)
            return result
        self.lib.verify_candidate = Mock(side_effect=slow)
        before = e.tracker
        self.assertIsNone(e.step_priority(pcm(1.70), 100.25, (), budget_ms=20))
        self.assertIs(e.tracker, before)
        self.assertEqual(e.tracker.hits, 1)
        result = e.step_priority(pcm(1.70), 100.25, (proposal(1.70),), budget_ms=20)
        self.assertIsNotNone(result)
        self.assertEqual(e.tracker.hits, 2)
        self.assertNotEqual(self.display.line.state, 'LOCKED')
        self.assertIsNone(e.step_priority(pcm(1.70), 100.25, (proposal(1.70),), budget_ms=20))
        self.lib.verify_candidate.assert_called_once()
        self.lib.verify_candidate = Mock(wraps=original)
        e.step_priority(pcm(1.95), 100.50, (), budget_ms=500)
        self.assertEqual(self.display.line.state, 'LOCKED')
        self.assertEqual(self.display.line.match.capture_timestamp, 100.50)

    def test_default_budget_accepts_120ms_pending_without_changing_audio_time(self):
        e = self.engine
        e.step_priority(pcm(1.45), 100., (proposal(1.45),))
        original = self.lib.verify_candidate
        def observed_windows_cost(y, end, candidate, view):
            result = original(y, end, candidate, view)
            threading.Event().wait(.12)
            return result
        self.lib.verify_candidate = observed_windows_cost
        self.assertIsNotNone(e.step_priority(pcm(1.70), 100.25, ()))
        self.assertEqual(self.display.line.state, 'LOCKED')
        self.assertEqual(self.display.line.match.capture_timestamp, 100.25)

    def test_reset_cannot_confirm_from_pre_reset_candidate(self):
        e = self.engine
        e.step_priority(pcm(1.45), 100., (proposal(1.45),), budget_ms=500)
        e.reset()
        e.step_priority(pcm(1.70), 100.25, (), budget_ms=500)
        self.assertNotEqual(self.display.line.state, 'LOCKED')
        self.assertIsNone(e.tracker.candidate)

    def test_unknown_id_is_a_visible_contract_error(self):
        with self.assertRaisesRegex(ValueError, 'outside its resource'):
            self.engine.step_priority(pcm(1.45), 100., (proposal(1.45, 'missing'),), budget_ms=500)

    def test_switch_does_not_bypass_existing_anchor_guards(self):
        e = self.engine
        e.step_priority(pcm(1.45), 100., (proposal(1.45),), budget_ms=500)
        e.step_priority(pcm(1.70), 100.25, (), budget_ms=500)
        e.step_priority(pcm(1.95), 100.50, (proposal(1.95, 'other'),), budget_ms=500)
        self.assertNotEqual(self.display.line.audio_id, 'other')
        e.step_priority(pcm(1.45), 102.50, (proposal(1.45, 'other'),), budget_ms=500)
        e.step_priority(pcm(1.70), 102.75, (), budget_ms=500)
        self.assertEqual(self.display.line.audio_id, 'other')

    def test_original_switch_permission_can_refine_a_late_proposal_on_same_pcm(self):
        e = self.engine
        e.step_priority(pcm(1.45), 100., (proposal(1.45),), budget_ms=500)
        e.step_priority(pcm(1.70), 100.25, (), budget_ms=500)
        for end, position in [(100.50, 1.95), (100.75, 2.20)]:
            e.step_priority(pcm(position), end, (), budget_ms=500)
            guard = Evidence(Match('other', position, end, 1., 12, 0, .02),
                             can_switch=True, can_confirm_switch=True)
            p = replace(proposal(position, 'other'), switch_evidence=guard)
            e.step_priority(pcm(position), end, (p,), budget_ms=500)
        self.assertEqual(self.display.line.audio_id, 'other')
        self.assertEqual(self.display.line.match.capture_timestamp, 100.75)
        self.assertEqual(self.display.line.revision, 2)


class Provider:
    def __init__(self, ids, block=None):
        self.complete_resources = set(ids)
        self.resources = set(ids)
        self.events = []
        self.calls = []
        self.block = block
        self.entered = threading.Event()
        self.origin = None

    def propose(self, group, window, resources):
        self.events.append(('propose', threading.get_ident()))
        self.calls.append((group, window.end))
        self.entered.set()
        if self.block is not None:
            self.block.wait(3)
        if group != 'police':
            return {}
        if self.origin is None:
            self.origin = window.end
        return {r.id: (proposal(1.45+window.end-self.origin),)
                for r in resources if r.id in self.complete_resources}

    def reset(self):
        self.events.append(('reset', threading.get_ident()))
        self.origin = None

    def close(self):
        self.events.append(('close', threading.get_ident()))


class PrioritySchedulingTest(unittest.TestCase):
    def resource(self, rid, events):
        return SimpleNamespace(id=rid, backend='police_target', config=CFG, police_metadata=None,
            conversations=None, priority=0, open=lambda: library(events))

    def test_three_police_libraries_have_one_group_proposal_and_one_owner_each(self):
        events = [[], [], []]
        resources = [self.resource('police_'+str(i), events[i]) for i in range(3)]
        provider = Provider([r.id for r in resources])
        m = MultiEngine(resources, candidate_provider=provider, priority_budget_ms=500)
        try:
            for c in m.channels:
                self.assertIsInstance(c, PriorityVerifyChannel)
                self.assertTrue(c.ready.wait(2))
            end = time.monotonic()
            m.submit(pcm(1.45), CFG.rate, end)
            eventually(lambda: len(provider.calls) == 1)
            eventually(lambda: all(c.processed_windows >= 2 for c in m.channels))
            m.submit(pcm(1.70), CFG.rate, end+.25)
            eventually(lambda: all(c.published.line.state == 'LOCKED' for c in m.channels))
            self.assertEqual(provider.calls[0], ('police', end))
        finally:
            m.close()
        for owner_events in events:
            self.assertEqual([key for key, _ in owner_events], ['open', 'close'])
            self.assertEqual(len({tid for _, tid in owner_events}), 1)
        self.assertEqual(len({tid for _, tid in provider.events}), 1)

    def test_slow_discovery_does_not_block_pcm_or_pending_confirmation(self):
        events = []
        provider = Provider(['police_a'])
        m = MultiEngine([self.resource('police_a', events)], candidate_provider=provider, priority_budget_ms=500)
        release = threading.Event()
        try:
            self.assertTrue(m.channels[0].ready.wait(2))
            end = time.monotonic()
            m.submit(pcm(1.45), CFG.rate, end)
            eventually(lambda: m.channels[0].published.line.match is None and m.channels[0].processed_windows >= 2)
            provider.block = release
            provider.entered.clear()
            started = time.perf_counter()
            m.submit(pcm(1.70), CFG.rate, end+.25)
            self.assertLess(time.perf_counter()-started, .1)
            self.assertTrue(provider.entered.wait(2))
            eventually(lambda: m.channels[0].published.line.state == 'LOCKED')
            self.assertEqual(m.channels[0].published.line.match.capture_timestamp, end+.25)
        finally:
            release.set()
            m.close()

    def test_blocked_rescue_neither_blocks_primary_nor_reconfirms_old_pcm(self):
        events = []
        primary = Provider(['police_a'])
        release = threading.Event()
        rescue = Provider(['police_a'], release)
        rescue.minimum_interval = .75
        primary.rescue_provider = rescue
        m = MultiEngine([self.resource('police_a', events)], candidate_provider=primary, priority_budget_ms=500)
        try:
            self.assertTrue(m.channels[0].ready.wait(2))
            end = time.monotonic()
            m.submit(pcm(1.45), CFG.rate, end)
            self.assertTrue(rescue.entered.wait(2))
            eventually(lambda: m.channels[0].processed_windows >= 2)
            m.submit(pcm(1.70), CFG.rate, end+.25)
            eventually(lambda: m.channels[0].published.line.state == 'LOCKED')
            revision = m.channels[0].published.line.revision
            release.set()
            eventually(lambda: m.rescue_discovery.processed == 1)
            self.assertEqual(len(rescue.calls), 1)
            self.assertEqual(m.channels[0].published.line.revision, revision)
            self.assertEqual(m.channels[0].published.line.match.capture_timestamp, end+.25)
        finally:
            release.set()
            m.close()
        for provider in (primary, rescue):
            self.assertEqual(sum(name == 'close' for name, _ in provider.events), 1)
            self.assertEqual(len({tid for _, tid in provider.events}), 1)
        self.assertNotEqual(primary.events[0][1], rescue.events[0][1])

    def test_reset_during_discovery_cannot_publish_old_epoch_and_closes_owner(self):
        events = []
        release = threading.Event()
        provider = Provider(['police_a'], release)
        m = MultiEngine([self.resource('police_a', events)], candidate_provider=provider)
        try:
            self.assertTrue(m.channels[0].ready.wait(2))
            m.submit(pcm(1.45), CFG.rate, time.monotonic())
            self.assertTrue(provider.entered.wait(2))
            m.reset()
            release.set()
            eventually(lambda: any(name == 'reset' for name, _ in provider.events))
            self.assertIsNone(m.channels[0].published.line.audio_id)
            self.assertEqual(m.discovery.stale, 1)
        finally:
            release.set()
            m.close()
        self.assertEqual(sum(name == 'close' for name, _ in provider.events), 1)

    def test_subset_never_replaces_the_complete_legacy_channel(self):
        events = []
        provider = Provider([])
        provider.resources = {'police_a'}
        m = MultiEngine([self.resource('police_a', events)], candidate_provider=provider)
        try:
            self.assertNotIsInstance(m.channels[0], PriorityVerifyChannel)
        finally:
            m.close()

    def test_provider_failure_is_visible_and_next_pcm_falls_back_to_legacy(self):
        events = []
        provider = Provider(['police_a'])
        provider.propose = Mock(side_effect=RuntimeError('broken provider fixture'))
        m = MultiEngine([self.resource('police_a', events)], candidate_provider=provider)
        try:
            end = time.monotonic()
            m.submit(pcm(1.45), CFG.rate, end)
            eventually(lambda: bool(m.discovery.error))
            self.assertIn('broken provider fixture', m.snapshot(end)['provider_error'])
            m.submit(pcm(1.70), CFG.rate, end+.25)
            self.assertNotIsInstance(m.channels[0], PriorityVerifyChannel)
            self.assertIsNone(m.discovery)
            self.assertIn('broken provider fixture', m.provider_error)
        finally:
            m.close()

    def test_default_provider_reconfigure_closes_and_reopens_on_owner_threads(self):
        events = []
        resource = self.resource('police_a', events)
        created = []
        def factory(resources):
            provider = Provider(['police_a'])
            created.append(provider)
            return provider
        with patch('gamesub.stream_provider.configured_provider', side_effect=factory):
            m = MultiEngine([resource])
            try:
                m.submit(pcm(1.45), CFG.rate, time.monotonic())
                eventually(lambda: bool(created[0].calls))
                m.reconfigure([resource])
                self.assertEqual(sum(name == 'close' for name, _ in created[0].events), 1)
                m.submit(pcm(1.45), CFG.rate, time.monotonic()+.25)
                eventually(lambda: bool(created[1].calls))
            finally:
                m.close()
        for provider in created:
            self.assertEqual(sum(name == 'close' for name, _ in provider.events), 1)
            self.assertEqual(len({tid for _, tid in provider.events}), 1)

    def test_explicit_reconfigure_does_not_close_a_running_provider_before_rejecting_changes(self):
        events = []
        resource = self.resource('police_a', events)
        provider = Provider(['police_a'])
        m = MultiEngine([resource], candidate_provider=provider)
        try:
            with self.assertRaisesRegex(RuntimeError, 'new explicit'):
                m.reconfigure([])
            self.assertFalse(m.discovery.closed)
            m.reconfigure([resource])
            eventually(lambda: any(name == 'reset' for name, _ in provider.events))
        finally:
            m.close()


if __name__ == '__main__':
    unittest.main()
