"""Fresh acoustic timing must supersede a held NPC caption's older clock."""
import unittest

from test_npc_cue_hold import channel, display


class NpcTimingTests(unittest.TestCase):
    def test_fresh_match_of_next_segment_supersedes_old_hold(self):
        for mode in ('precision', 'completion'):
            with self.subTest(mode=mode):
                ch = channel(display(mode))
                self.assertEqual(ch.caption(101.1, 0.)['translated_text'], '第一句自然断句。')
                # A new acoustic observation puts this same recording in its
                # next phrase. Waiting for the old deadline shows a late line.
                ch.published = display(mode, position=2.3, stamp=101.5)
                actual = ch.caption(101.6, 0.)
                self.assertEqual(actual['translated_text'], '第二句自然断句。')
                self.assertEqual(actual['valid_until_us'], 103_200_000)

    def test_fresh_same_segment_corrects_early_or_late_deadline(self):
        for position, expected in ((1.8, 101_800_000), (1.2, 102_400_000)):
            with self.subTest(position=position):
                ch = channel(display())
                ch.caption(101.1, 0.)
                ch.published = display(position=position, stamp=101.6)
                updated = ch.caption(101.7, 0.)
                self.assertEqual(updated['valid_until_us'], expected)
                # Re-publishing the same observation cannot keep renewing it.
                self.assertEqual(ch.caption(101.75, 0.), updated)
                self.assertIsNone(ch.caption(expected/1e6, 0.))

    def test_new_recording_does_not_wait_for_previous_long_sentence(self):
        ch = channel(display())
        ch.caption(101.1, 0.)
        d = display(position=2.4, stamp=101.5, token=2)
        from dataclasses import replace
        d.line = replace(d.line, audio_id='another-npc',
                         match=replace(d.line.match, audio_id='another-npc'))
        ch.published = d
        self.assertEqual(ch.caption(101.6, 0.)['audio_id'], 'another-npc')


if __name__ == '__main__':
    unittest.main()
