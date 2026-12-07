import json
from pathlib import Path
import tempfile
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import numpy as np

from gamesub import veyra_worker as worker
from gamesub.config import Config
from gamesub.conversation import ConversationEngine as PrecisionEngine
from gamesub.conversation_completion import ConversationEngine as CompletionEngine
from gamesub.fingerprint import Evidence, Match
from gamesub.live import Display
from gamesub.multi import Channel, MultiEngine
from gamesub.resources import Resource
from gamesub.tracker import Timeline
from tests.test_conversation import fixture, match
from tests.test_multi_resources import eventually, make_library


class NpcModeTests(unittest.TestCase):
    def test_both_policies_complete_audible_replies_but_precision_suppresses_quiet_replies(self):
        with tempfile.TemporaryDirectory() as tmp:
            lib, _ = fixture(Path(tmp))
            try:
                t = np.arange(round(2.35*lib.cfg.rate))/lib.cfg.rate
                for cls, amplitude, expected in [(PrecisionEngine,.2,'对！'), (CompletionEngine,.2,'对！'),
                                                  (PrecisionEngine,.003,''), (CompletionEngine,.003,'对！')]:
                    pcm = (amplitude*np.sin(2*np.pi*440*t)).astype('float32')
                    d = Display()
                    engine = cls(lib, d)
                    engine.state.observe(match('a1', 101.8, 1.8))
                    with patch.object(lib, 'evidence', return_value=Evidence()), patch.object(engine.scoped, 'match', return_value=None):
                        engine.step(pcm, 102.4)
                    ch = Channel.__new__(Channel)
                    ch.resource = SimpleNamespace(config=lib.cfg, id='npc', priority=20)
                    ch.cv = threading.Condition()
                    ch.published = d
                    ch.presentation = ch.presentation_token = None
                    shown = ch.caption(102.4, 0.)
                    self.assertEqual(shown['translated_text'] if shown else '', expected)
                    if expected:
                        self.assertEqual(shown['conversation']['npc_mode'], cls.npc_mode)
                        self.assertTrue(shown['audio_id'].startswith('npc-prediction:'))
            finally:
                lib.close()

    def test_config_roundtrip_and_partial_updates_preserve_selection(self):
        stream = worker._Stream(Config())
        stream.epoch = 7
        def config(**settings):
            stream._accept(worker.FrameType.CONFIG, 7, 0, json.dumps(settings).encode())
        with patch.object(worker, '_write') as output:
            config(npc_mode='completion', npc_mode_revision=1)
            stream._caption(reason='update', translation='测试', valid_until_us=1000000)
            self.assertEqual(output.call_args.kwargs['npc_mode'], 'completion')
            self.assertEqual(output.call_args.kwargs['npc_mode_revision'], 1)
            config(offset_ms=40)
            self.assertEqual((stream.npc_mode, stream.npc_mode_revision), ('completion', 1))
            stream._accept(worker.FrameType.RESET, 8, 0, b'')
            stream._accept(worker.FrameType.GAP, 8, 0, b'')
            self.assertEqual(stream.npc_mode, 'completion')

    def test_invalid_config_cannot_change_the_selected_policy(self):
        stream = worker._Stream(Config())
        for value in ['', 'other', None, True, 0, [], {}]:
            with self.subTest(mode=value), self.assertRaises(worker.ProtocolError):
                stream._accept(worker.FrameType.CONFIG, 7, 0, json.dumps(dict(npc_mode=value)).encode())
        for value in [-1, True, '2', 2**63]:
            with self.subTest(revision=value), self.assertRaises(worker.ProtocolError):
                stream._accept(worker.FrameType.CONFIG, 7, 0, json.dumps(dict(npc_mode='completion', npc_mode_revision=value)).encode())
        self.assertEqual((stream.npc_mode, stream.npc_mode_revision), ('precision', 0))

    def test_roundtrip_to_same_policy_has_a_new_revision_and_rejects_old_config(self):
        stream = worker._Stream(Config())
        stream.epoch = 7
        with patch.object(worker, '_write') as output:
            stream._caption(reason='update', translation='测试', valid_until_us=1000000)
            for mode, rev in [('completion', 1), ('precision', 2)]:
                stream._accept(worker.FrameType.CONFIG, 7, 0, json.dumps(dict(npc_mode=mode, npc_mode_revision=rev)).encode())
            stream._caption(reason='update', translation='测试', valid_until_us=1000000)
            self.assertEqual(output.call_count, 2)  # Same words must still echo the new policy.
            self.assertEqual(output.call_args.kwargs['npc_mode_revision'], 2)
            stream._accept(worker.FrameType.CONFIG, 7, 0, b'{"npc_mode":"completion","npc_mode_revision":1}')
            self.assertEqual((stream.npc_mode, stream.npc_mode_revision), ('precision', 2))

    def test_switch_reuses_libraries_keeps_radio_and_discards_inflight_old_policy(self):
        cfg = Config()
        entered, release = threading.Event(), threading.Event()
        opens, resets, closed = [], [], []
        def resource(rid):
            def open_lib():
                opens.append(rid)
                return SimpleNamespace(cfg=cfg, id=rid, conversations=object() if rid=='npc' else None,
                                       close=lambda: closed.append(rid))
            return SimpleNamespace(id=rid, config=cfg, priority=0, open=open_lib,
                                   conversations=Path('catalog.json') if rid=='npc' else None)
        class Fake:
            policy = 'precision'
            def __init__(self, lib, display, **kwargs): self.lib, self.d = lib, display
            def reset(self): resets.append(self.lib.id); self.d.line=Timeline()
            def step(self, y, end):
                if self.lib.id=='npc' and self.policy=='completion':
                    entered.set()
                    if not release.wait(3): raise AssertionError('test release timed out')
                aid = self.lib.id+':'+self.policy
                self.d.duration=100
                self.d.cues=[(0,100,'source',aid,None)]
                self.d.line=Timeline('LOCKED',aid,3,end,end+.8,Match(aid,3,end,.9,20,0,0))
                if self.lib.id=='npc':
                    self.d.conversation=dict(npc_mode=self.policy, speech_valid_until=end+.6)
        class Complete(Fake): policy='completion'
        with patch('gamesub.multi.Engine', Fake), patch('gamesub.conversation.ConversationEngine', Fake), patch('gamesub.conversation_completion.ConversationEngine', Complete):
            engine = MultiEngine([resource('radio'), resource('npc')])
            try:
                for ch in engine.channels: self.assertTrue(ch.ready.wait(3)); self.assertEqual(ch.error, '')
                engine.submit(np.ones(30000,'float32'),11025,100)
                eventually(lambda: all(ch.processed_windows==1 for ch in engine.channels))
                self.assertIn('npc:precision', engine.snapshot(100)['translated_text'])
                radio, npc = engine.channels
                radio_generation = radio.generation
                engine.set_npc_mode('completion',1)
                self.assertEqual(engine.snapshot(100)['translated_text'], 'radio:precision')
                engine.submit(np.ones(30000,'float32'),11025,100.5)
                self.assertTrue(entered.wait(3))
                engine.set_npc_mode('precision',2)
                release.set()
                eventually(lambda: npc.processed_windows==2)
                self.assertEqual(engine.snapshot(100.5)['translated_text'], 'radio:precision')
                engine.submit(np.ones(30000,'float32'),11025,101)
                eventually(lambda: npc.processed_windows==3 and radio.processed_windows==3)
                self.assertIn('npc:precision', engine.snapshot(101)['translated_text'])
                self.assertEqual(radio.generation, radio_generation)
                self.assertEqual(resets.count('radio'), 1)
                self.assertCountEqual(opens, ['radio','npc'])
                generation = npc.generation
                engine.set_npc_mode('precision',4)  # A→B→A can be coalesced by the receiver.
                self.assertGreater(npc.generation, generation)
                self.assertEqual(engine.snapshot(101)['translated_text'], 'radio:precision')
            finally:
                release.set()
                engine.close()
        self.assertCountEqual(closed, ['radio','npc'])

    def test_resource_reload_keeps_the_selected_mode(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            db,_=make_library(root)
            first=Resource('radio',db,Config())
            engine=MultiEngine([first])
            try:
                engine.set_npc_mode('completion',1)
                replacement=Resource('radio',db,Config(),revision='2')
                engine.reconfigure([replacement])
                self.assertEqual(engine.channels[0].npc_mode, 'completion')
                self.assertEqual(engine.npc_mode_revision,1)
            finally: engine.close()


if __name__=='__main__':
    unittest.main()
