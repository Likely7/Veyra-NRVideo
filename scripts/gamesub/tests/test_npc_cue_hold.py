"""A confirmed NPC natural segment remains visible until its own cue end."""
from dataclasses import replace
from pathlib import Path
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from gamesub.config import Config
from gamesub.fingerprint import Match
from gamesub.live import Display
from gamesub.multi import Channel, MultiEngine
from gamesub.tracker import Timeline
from gamesub import veyra_worker as worker


def display(mode='precision', admission='matched', position=1., stamp=101., token=1):
    d = Display()
    d.source_kind = 'npc'
    d.title = 'NPC'
    d.duration = 4.
    d.cues = [(0., 2., 'First sentence.', '第一句自然断句。', None),
              (2., 4., 'Next sentence.', '第二句自然断句。', None)]
    aid = 'npc-prediction:one' if admission == 'predicted' else 'npc-one'
    match = Match(aid, position, stamp, .9, 24, 0, 0.)
    d.line = Timeline('LOCKED', aid, position, stamp, stamp+.2, match)
    d.presentation_token = token
    d.conversation = dict(npc_mode=mode, mode=admission, speech_valid_until=stamp+.2)
    return d


def channel(d):
    ch = Channel.__new__(Channel)
    ch.cv = threading.Condition()
    ch.resource = SimpleNamespace(config=Config(), id='npc', priority=20, conversations=Path('catalog.json'))
    ch.npc_probe_capable = ch.npc_startup = False
    ch.npc_discovery = ch.npc_result = None
    ch.npc_mode = d.conversation['npc_mode']
    ch.generation = 0
    ch.pending = ch.last_submitted = None
    ch.closed = False
    ch.error = ''
    ch.processed_windows = ch.replaced_windows = 0
    ch.published = d
    ch.presentation = ch.presentation_token = ch.npc_caption = None
    return ch


class NpcCueHoldTests(unittest.TestCase):
    def test_matched_and_context_cues_finish_in_both_modes_without_new_pcm(self):
        for mode in ('precision', 'completion'):
            for admission in ('matched', 'context'):
                with self.subTest(mode=mode, admission=admission):
                    ch = channel(display(mode, admission))
                    first = ch.caption(101.1, 0.)
                    self.assertEqual(first['valid_until_us'], 102_000_000)
                    self.assertEqual(ch.caption(101.9, 0.), first)
                    self.assertIsNone(ch.caption(102., 0.))
                    self.assertIsNone(ch.caption(102.1, 0.))
                    self.assertIsNone(ch.caption(103., 0.))

    def test_first_publication_after_acoustic_expiry_still_shows_remaining_segment(self):
        ch = channel(display())
        self.assertEqual(ch.caption(101.6, 0.)['translated_text'], '第一句自然断句。')
        self.assertEqual(ch.npc_caption[1]['valid_until_us'], 102_000_000)
        # Presentation must not extend the recognizer's own evidence lifetime.
        self.assertEqual(ch.published.line.expires, 101.2)
        self.assertEqual(len(ch.published.cues), 2)

    def test_loss_silence_and_presentation_token_change_do_not_cut_current_segment(self):
        ch = channel(display())
        first = ch.caption(101.1, 0.)
        ch.published = display(admission='searching', token=2)
        ch.published.line = Timeline('LOST')
        ch.published.conversation['speech_valid_until'] = None
        self.assertEqual(ch.caption(101.8, 0.), first)
        self.assertIsNone(ch.caption(102., 0.))

    def test_new_match_corrects_deadline_but_republishing_cannot_extend_it(self):
        ch = channel(display())
        first = ch.caption(101.1, 0.)
        ch.published = display(position=1.5, stamp=101.7, token=2)
        corrected = ch.caption(101.8, 0.)
        self.assertEqual(corrected['translated_text'], first['translated_text'])
        self.assertEqual(corrected['valid_until_us'], 102_200_000)
        self.assertEqual(ch.caption(102.1, 0.), corrected)
        # Re-publishing this observation cannot revive the finished segment.
        self.assertIsNone(ch.caption(102.3, 0.))

    def test_new_match_shows_its_own_segment_without_waiting_for_old_deadline(self):
        for mode in ('precision', 'completion'):
            with self.subTest(mode=mode):
                ch = channel(display(mode))
                first = ch.caption(101.1, 0.)
                ch.published = display(mode, position=2.2, stamp=101.9, token=2)
                following = ch.caption(101.95, 0.)
                self.assertEqual(following['translated_text'], '第二句自然断句。')
                self.assertEqual(following['valid_until_us'], 103_700_000)
                self.assertIsNone(ch.caption(103.7, 0.))

    def test_unconfirmed_and_predicted_cues_do_not_receive_confirmed_hold(self):
        for mode in ('precision', 'completion'):
            ch = channel(display(mode, admission='predicted'))
            self.assertEqual(ch.caption(101.1, 0.)['valid_until_us'], 101_200_000)
            self.assertIsNone(ch.npc_caption)
            self.assertIsNone(ch.caption(101.3, 0.))
            ch = channel(display(mode))
            ch.published.line = replace(ch.published.line, state='SEARCHING')
            self.assertIsNone(ch.caption(101.1, 0.))
            self.assertIsNone(ch.npc_caption)

    def test_offset_reset_mode_change_and_close_clear_cached_segment(self):
        ch = channel(display())
        ch.caption(101.1, 0.)
        updated = ch.caption(101.3, .25)
        self.assertEqual(updated['valid_until_us'], 101_750_000)
        self.assertIsNone(ch.caption(101.75, .25))
        for action in ('reset', 'mode', 'close'):
            ch = channel(display())
            self.assertIsNotNone(ch.caption(101.1, 0.))
            if action == 'reset':
                ch.reset()
            elif action == 'mode':
                ch.set_npc_mode('completion')
            else:
                ch.close(wait=False)
            self.assertIsNone(ch.npc_caption)
            self.assertIsNone(ch.caption(101.3, 0.))

    def test_held_segment_is_published_through_multi_resource_wire_and_expires(self):
        ch = channel(display())
        engine = MultiEngine([])
        engine.channels = [ch]
        stream = worker._Stream(Config())
        stream.epoch = 1
        with patch.object(worker, '_write') as output:
            stream.publish(engine, 101_100_000)
            first = output.call_args.kwargs
            self.assertEqual(first['translation'], '第一句自然断句。')
            self.assertEqual(first['valid_until_us'], 102_000_000)
            self.assertEqual(first['channels'][0]['valid_until_us'], 102_000_000)
            ch.published = display(admission='searching', token=2)
            ch.published.line = Timeline('LOST')
            stream.publish(engine, 101_800_000)
            self.assertEqual(output.call_args.kwargs['translation'], '第一句自然断句。')
            stream.publish(engine, 102_000_000)
            self.assertEqual(output.call_args.kwargs['translation'], '')


if __name__ == '__main__':
    unittest.main()
