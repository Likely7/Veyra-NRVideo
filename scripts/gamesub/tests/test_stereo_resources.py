"""Broadcast workers mix once; dialogue policies retain independently clear channels."""
from dataclasses import replace
import hashlib
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
import threading
import time
from unittest.mock import patch

import numpy as np
import soundfile as sf

from gamesub.config import Config
from gamesub.compact_postings import CompactLibrary, CompactPostings, build
from gamesub.conversation import ConversationCatalog, ConversationEngine as PrecisionEngine
from gamesub.conversation_completion import ConversationEngine as CompletionEngine
from gamesub.fingerprint import Evidence, Library, Match, audio_view
from gamesub.live import Display, Engine, replay_windows
from gamesub.multi import MultiEngine
from gamesub.resources import Resource


def reference(seed, rate=11025):
    rng = np.random.default_rng(seed)
    y = np.zeros(8*rate, np.float32)
    for _ in range(180):
        first = int(rng.uniform(0, 7.7)*rate)
        t = np.arange(round(rng.uniform(.06, .25)*rate))/rate
        part = np.hanning(len(t))*np.sin(2*np.pi*(rng.uniform(250, 2700)*t+rng.uniform(-1800, 1800)*t*t))
        y[first:first+len(part)] += part
    return y


def library(root, cfg=None, npc=False):
    cfg = cfg or Config()
    y = reference(711, cfg.rate)
    wav = root/'reference.wav'
    sf.write(wav, y, cfg.rate, subtype='FLOAT')
    lib = Library(root/'library.sqlite', cfg)
    lib.add(wav, 'target', info={'categories': ['music'], 'title': 'Track', 'artist': 'Artist'})
    with lib.db:
        lib.db.execute('INSERT INTO cue VALUES(?,?,?,?,?,NULL)', (lib.by_id['target'], 0., 8., 'Hello', '清楚的声音'))
        if npc:
            lib.db.executemany('INSERT INTO meta VALUES(?,?)', [('resource_id', 'npc'), ('audio_revision', 'test')])
    if npc:
        lib.conversations = ConversationCatalog(dict(version=1, resource_id='npc', audio_revision='test',
            clips={'target': dict(context='one', voice='a', acoustic_id='target')},
            topics=[dict(id='scene', slots=[dict(number=1, role='A', contexts=['one'])])]), lib)
    return lib, y


def window(y, end, cfg):
    return y[max(0, round((end-cfg.window)*cfg.rate)):round(end*cfg.rate)]


class StereoResourceTests(unittest.TestCase):
    def test_clear_left_or_right_recovers_radio_music_when_mid_fails(self):
        with TemporaryDirectory() as tmp:
            lib, y = library(Path(tmp))
            try:
                noise = np.random.default_rng(908).normal(0, 5, len(y)).astype('float32')
                for side in (0, 1):
                    display = Display()
                    engine = Engine(lib, display)
                    for end in (3., 3.5):
                        q, n = window(y, end, lib.cfg), window(noise, end, lib.cfg)
                        self.assertIsNone(lib.evidence((q+n)/2, 100+end).discovery)
                        stereo = np.column_stack((q, n) if side == 0 else (n, q))
                        engine.step(stereo, 100+end)
                        self.assertEqual(engine.last_evidence.query_view, f'ch{side}')
                        if end == 3.:
                            self.assertNotEqual(display.line.state, 'LOCKED')
                    self.assertEqual(display.line.audio_id, 'target')
                    self.assertEqual(display.line.state, 'LOCKED')
                    self.assertEqual(display.snapshot(103.5)['translated_text'], '清楚的声音')
                    self.assertIsNotNone(display.music)
                unknown = np.random.default_rng(91).normal(0, .3, (round(lib.cfg.window*lib.cfg.rate), 2)).astype('float32')
                self.assertIsNone(lib.evidence(unknown, 110.).discovery)
            finally:
                lib.close()

    def test_compact_radio_backend_keeps_independent_channel_retrieval(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            lib, y = library(root)
            cfg = lib.cfg
            lib.close()
            db = root/'library.sqlite'
            build(db, root/'index', cfg, hashlib.sha256(db.read_bytes()).hexdigest())
            compact = CompactLibrary(db, cfg, CompactPostings(root/'index', db, cfg))
            try:
                q = window(y, 3., cfg)
                evidence = compact.evidence(np.column_stack((q, -q)), 103.)
                self.assertEqual(evidence.discovery.audio_id, 'target')
                self.assertIn(evidence.query_view, ('ch0', 'ch1'))
            finally:
                compact.close()
                del compact  # Release mapped files before TemporaryDirectory removes them on Windows.

    def test_multi_resource_workers_mix_broadcast_only_and_keep_npc_police_stereo(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            lib, y = library(root)
            cfg = lib.cfg
            lib.close()
            db = root/'library.sqlite'
            engine = MultiEngine([Resource(rid, db, cfg) for rid in ('music', 'radio', 'podcast', 'npc', 'police_dispatch')])
            try:
                for channel in engine.channels:
                    self.assertTrue(channel.ready.wait(3))
                    self.assertEqual(channel.error, '')
                for end in (3., 3.5):
                    q = window(y, end, cfg)
                    previous = [c.processed_windows for c in engine.channels]
                    engine.submit(np.column_stack((q, -q)), cfg.rate, 100+end)
                    deadline = time.monotonic()+3
                    while not all(c.processed_windows > old for c, old in zip(engine.channels, previous)):
                        self.assertLess(time.monotonic(), deadline)
                        threading.Event().wait(.005)
                # Broadcast sees the actual zero mixed signal; dialogue still
                # retains each independently audible source channel.
                for channel in engine.channels:
                    if channel.resource.id in ('music', 'radio', 'podcast'):
                        self.assertIsNone(channel.published.line.audio_id)
                        self.assertNotEqual(channel.published.line.state, 'LOCKED')
                    else:
                        self.assertEqual(channel.published.line.audio_id, 'target')
                        self.assertEqual(channel.published.line.state, 'LOCKED')
            finally:
                engine.close()

    def test_phase_cancellation_and_duplicate_channels_do_not_change_confirmation_count(self):
        with TemporaryDirectory() as tmp:
            lib, y = library(Path(tmp))
            try:
                for phase in (1, -1):
                    display = Display()
                    engine = Engine(lib, display)
                    for end in (3., 3.5):
                        q = window(y, end, lib.cfg)
                        mono = lib.evidence(q, 100+end)
                        stereo = np.column_stack((q, phase*q))
                        engine.step(stereo, 100+end)
                        self.assertEqual(engine.last_evidence.discovery.matched_hash_count, mono.discovery.matched_hash_count)
                        self.assertEqual(engine.tracker.hits, 1 if end == 3. else 0)
                        self.assertEqual(display.line.state == 'LOCKED', end == 3.5)
            finally:
                lib.close()

    def test_different_ids_or_positions_and_subthreshold_views_cannot_be_pooled(self):
        cfg = Config()
        lib = Library.__new__(Library)
        lib.cfg = cfg
        q = np.column_stack((np.ones(2000, 'float32'), -np.ones(2000, 'float32')))
        first = Match('first', 2., 100., .9, 20, 0, 0)
        for other in (replace(first, audio_id='other'), replace(first, offset_seconds=3.)):
            with patch.object(lib, '_baseline_evidence', side_effect=[Evidence(), Evidence(first), Evidence(other)]):
                result = lib.evidence(q, 100.)
            self.assertIsNone(result.discovery)
            self.assertIsNone(result.query_view)
            self.assertTrue(result.ambiguous)
        with patch.object(lib, '_baseline_evidence', return_value=Evidence()) as query:
            self.assertIsNone(lib.evidence(q, 100.).discovery)
        self.assertEqual(query.call_count, 3)

    def test_npc_global_match_uses_the_clear_channel_for_admission_in_both_modes(self):
        with TemporaryDirectory() as tmp:
            lib, y = library(Path(tmp), npc=True)
            try:
                noise = np.random.default_rng(908).normal(0, 5, len(y)).astype('float32')
                for cls in (PrecisionEngine, CompletionEngine):
                    for side in (0, 1):
                        display = Display()
                        engine = cls(lib, display)
                        for end in (3., 3.5):
                            q, n = window(y, end, lib.cfg), window(noise, end, lib.cfg)
                            engine.step(np.column_stack((q, n) if side == 0 else (n, q)), 100+end)
                        self.assertEqual(display.snapshot(103.5)['translated_text'], '清楚的声音')
                        self.assertEqual(display.conversation['mode'], 'matched')
                        if cls is PrecisionEngine:
                            self.assertTrue(display.conversation['clarity']['accepted'])
            finally:
                lib.close()

    def test_npc_scoped_rescue_uses_clear_channel_and_quiet_target_cannot_borrow_noise_volume(self):
        with TemporaryDirectory() as tmp:
            lib, y = library(Path(tmp), replace(Config(), min_votes=10000), npc=True)
            try:
                q = window(y, 3., lib.cfg)
                noise = np.random.default_rng(908).normal(0, 5, len(q)).astype('float32')
                for cls in (PrecisionEngine, CompletionEngine):
                    for side in (0, 1):
                        display = Display()
                        engine = cls(lib, display)
                        engine.state.observe(Match('target', 2.5, 102.5, .9, 20, 0, 0))
                        stereo = np.column_stack((q, noise) if side == 0 else (noise, q))
                        engine.step(stereo, 103.)
                        self.assertIsNone(engine.base.last_evidence.discovery)
                        self.assertEqual(engine.scoped.selected_view, f'ch{side}')
                        self.assertEqual(display.conversation['mode'], 'context')
                        self.assertEqual(display.snapshot(103.)['translated_text'], '清楚的声音')
                display = Display()
                engine = PrecisionEngine(lib, display)
                engine.state.observe(Match('target', 2.5, 102.5, .9, 20, 0, 0))
                engine.step(np.column_stack((q*.0001, noise)), 103.)
                self.assertEqual(display.snapshot(103.)['translated_text'], '')
                self.assertFalse(display.conversation['audibility']['accepted'])
            finally:
                lib.close()

    def test_npc_channel_conflict_clears_scene_instead_of_predicting(self):
        with TemporaryDirectory() as tmp:
            lib, y = library(Path(tmp), npc=True)
            try:
                for cls in (PrecisionEngine, CompletionEngine):
                    display = Display()
                    engine = cls(lib, display)
                    engine.state.observe(Match('target', 2.5, 102.5, .9, 20, 0, 0))
                    q = window(y, 3., lib.cfg)
                    with patch.object(lib, 'evidence', return_value=Evidence(ambiguous=True, query_view=None)):
                        engine.step(np.column_stack((q, -q)), 103.)
                    self.assertIsNone(engine.state.anchor)
                    self.assertEqual(display.snapshot(103.)['translated_text'], '')
            finally:
                lib.close()

    def test_stereo_file_replay_keeps_original_channels_when_requested(self):
        with TemporaryDirectory() as tmp:
            path = Path(tmp)/'stereo.wav'
            x = np.column_stack((np.ones(22050, 'float32'), -np.ones(22050, 'float32')))
            sf.write(path, x, 11025, subtype='FLOAT')
            with sf.SoundFile(path) as f:
                _, y = list(replay_windows(f, Config(), multichannel=True))[-1]
            np.testing.assert_array_equal(y, x)
            np.testing.assert_array_equal(audio_view(y), np.zeros(len(x)))


if __name__ == '__main__':
    unittest.main()
