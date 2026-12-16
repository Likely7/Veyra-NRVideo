"""Police reading lifetime is separate from acoustic identity confidence."""
import json
import unittest
from unittest.mock import patch
from gamesub.config import Config
from gamesub.fingerprint import Match
from gamesub.tracker import Timeline
from gamesub import veyra_worker as worker

class PoliceReadingTest(unittest.TestCase):

    def police_display(self, text='嫌犯穿深灰色上衣，衣物有染料标记。', audio='police', stamp=17.):
        display = worker.Display()
        display.duration = 120
        display.source_kind = 'police'
        display.cues = [(10, 10.2, 'Suspect description.', text, None)]
        display.line = Timeline('LOCKED', audio, 10, stamp, stamp+20,
                                Match(audio, 10, stamp, .9, 24, 0, 0))
        return display

    def test_police_reading_hold_survives_cue_end_without_renewal(self):
        stream = worker._Stream(Config()); stream.epoch = 3
        display = self.police_display()
        with patch.object(worker, '_write') as emit:
            stream.publish(display, 17_100_000)
            first = emit.call_args.kwargs
            self.assertGreater(first['valid_until_us'], 21_000_000)
            self.assertTrue(first['presentation_id'])
            stream.publish(display, 17_400_000)
            stream.publish(display, first['valid_until_us']-1)
            self.assertEqual(emit.call_args.kwargs, first)
            stream.publish(display, first['valid_until_us'])
            self.assertEqual(emit.call_args.kwargs['source'], '')
            stream.publish(display, first['valid_until_us']+1)
            self.assertEqual(emit.call_args.kwargs['source'], '')

    def test_new_police_broadcast_immediately_preempts_reading_hold(self):
        stream = worker._Stream(Config()); stream.epoch = 3
        with patch.object(worker, '_write') as emit:
            stream.publish(self.police_display(), 17_100_000)
            previous = emit.call_args.kwargs
            stream.publish(self.police_display('空中单位已到场。', 'air', 17.15), 17_160_000)
            current = emit.call_args.kwargs
            self.assertEqual(current['translation'], '空中单位已到场。')
            self.assertNotEqual(current['presentation_id'], previous['presentation_id'])
            self.assertLess(17_160_000, previous['valid_until_us'])

    def test_new_radio_keeps_the_full_voice_plus_two_seconds(self):
        stream = worker._Stream(Config(), stack_police=True)
        stream.epoch = 3
        long = self.police_display('在路口。', 'long', 17.)
        long.cues = [(10, 18, 'At the junction.', '在路口。', None)]
        with patch.object(worker, '_write') as emit:
            stream.publish(long, 18_000_000)
            first, = emit.call_args.kwargs['channels']
            self.assertGreaterEqual(first['valid_until_us'], 28_000_000)
            stream.publish(self.police_display('收到。', 'short', 26.), 26_100_000)
            short, held = emit.call_args.kwargs['channels']
            self.assertEqual(held, first)
            self.assertEqual(short['audio_id'], 'short')
            self.assertEqual(emit.call_args.kwargs['valid_until_us'], short['valid_until_us'])
            stream.publish(worker.Display(), first['valid_until_us'])
            self.assertEqual(emit.call_args.kwargs['channels'], [short])
            stream.publish(worker.Display(), short['valid_until_us'])
            self.assertEqual(emit.call_args.kwargs['source'], '')

    def test_fourth_radio_replaces_oldest_and_never_reappears_from_old_lane(self):
        from types import SimpleNamespace

        stream = worker._Stream(Config(), stack_police=True)
        stream.epoch = 3
        def cue(i, start, duration=8_000_000):
            return dict(source_kind='police', audio_id=str(i), channel='dispatch',
                        presentation_id=f'cue-{i}', capture_timestamp=start/1e6,
                        police_dwell_us=duration, police_started_us=start,
                        valid_until_us=start+duration, source_text='Call', translated_text='呼叫')

        live = [cue(2, 20_200_000), cue(1, 20_100_000, 40_000_000), cue(3, 20_300_000, 4_000_000)]
        display = SimpleNamespace(snapshot=lambda now, **kwargs: dict(captions=live, source_text='Call',
            translated_text='呼叫', audio_id='dispatch', state='LOCKED', valid_until_us=0))
        with patch.object(worker, '_write') as emit:
            stream.publish(display, 20_400_000)
            self.assertEqual([c['audio_id'] for c in emit.call_args.kwargs['channels']], ['3','2','1'])
            live.append(cue(4, 20_500_000))
            stream.publish(display, 20_500_000)
            self.assertEqual([c['audio_id'] for c in emit.call_args.kwargs['channels']], ['4','3','2'])
            stream.publish(display, 25_000_000)
            self.assertEqual([c['audio_id'] for c in emit.call_args.kwargs['channels']], ['4','2'])
            stream._accept(worker.FrameType.GAP, 3, 0, b'')
            self.assertFalse(stream.police_stack.visible)
            self.assertFalse(stream.police_stack.recent_cues)

    def test_same_acoustic_cue_after_relock_does_not_emit_a_second_plate(self):
        # The observed re-lock arrived 2.375 s later and advanced exactly
        # 2.375 s through the same recording. Only the tracker revision changed.
        stream = worker._Stream(Config(), stack_police=True)
        stream.epoch = 3
        display = self.police_display('路口注意。', 'shared')
        display.cues = [(0., 3.4737708333333335, 'Watch the junction.', '路口注意。', None)]

        def publish(captured_at, position, revision):
            match = Match('shared', position, captured_at, .9, 24, 0, 0)
            display.line = Timeline('LOCKED', 'shared', position, captured_at,
                                    captured_at + .8, match, revision=revision)
            stream.publish(display, round((captured_at + .08)*1e6))

        with patch.object(worker, '_write') as emit:
            publish(20., .7214512471109629, 1)
            first, = emit.call_args.kwargs['channels']
            display.line = Timeline('LOST')
            stream.publish(display, 21_400_000)
            publish(22.375, 3.096451247110963, 2)
            self.assertEqual(emit.call_args.kwargs['channels'], [first])
            self.assertEqual(emit.call_count, 1)
            # A real repeat of this exact asset during the first plate's
            # reading hold starts from a different point on the audio clock.
            publish(23.6, .7214512471109629, 3)
            new, original = emit.call_args.kwargs['channels']
            self.assertNotEqual(new['presentation_id'], original['presentation_id'])
            self.assertEqual(original, first)

    def test_police_hold_is_cleared_by_reset_gap_and_offset(self):
        for kind,payload in [(worker.FrameType.RESET,b''),(worker.FrameType.GAP,b''),
                             (worker.FrameType.CONFIG,b'{"offset_ms":100}')]:
            with self.subTest(kind=kind), patch.object(worker, '_write'):
                stream = worker._Stream(Config()); stream.epoch = 3
                stream.publish(self.police_display(), 17_100_000)
                self.assertIsNotNone(stream.presented_police)
                stream._accept(kind,3,0,payload)
                self.assertIsNone(stream.presented_police)
                self.assertIsNone(stream.presented_cue)

    def test_police_source_is_explicit_and_reading_hold_is_bounded(self):
        from gamesub.live import track_source_kind
        self.assertEqual(track_source_kind('{"categories":["police"]}'),'police')
        self.assertEqual(track_source_kind('{"source_kind":"police"}'),'police')
        self.assertEqual(track_source_kind('{"title":"police radio"}'),'')
        self.assertEqual(worker._police_reading_us('', '短句'),4_000_000)
        self.assertEqual(worker._police_reading_us('', '长'*1000),60_000_000)

    def test_multi_channel_presenter_keeps_the_police_reading_deadline(self):
        from gamesub.multi import channel_presentation
        presenter = channel_presentation(Config())
        display = self.police_display()
        presenter.publish(display,17_100_000)
        first = dict(presenter.caption)
        presenter.publish(display,17_500_000)
        self.assertEqual(presenter.caption,first)
        presenter._clear('gap')
        self.assertIsNone(presenter.caption)

    def test_same_police_text_in_a_new_presentation_is_emitted_with_other_channels(self):
        from types import SimpleNamespace
        stream = worker._Stream(Config()); stream.epoch = 3
        captions = [dict(channel='radio',capture_timestamp=17.,valid_until_us=20_000_000),
                    dict(channel='police',capture_timestamp=17.,valid_until_us=25_000_000,presentation_id='first')]
        display = SimpleNamespace(snapshot=lambda now, **kwargs:dict(captions=captions,source_text='same source',
            translated_text='同一译文',audio_id='same recording',state='LOCKED',valid_until_us=20_000_000))
        with patch.object(worker, '_write') as emit:
            stream.publish(display,17_100_000)
            captions[1]=dict(captions[1],presentation_id='second',valid_until_us=26_000_000)
            stream.publish(display,17_200_000)
            self.assertEqual(emit.call_count,2)
            self.assertEqual(emit.call_args.kwargs['channels'][1]['presentation_id'],'second')

    def test_fresh_confirmed_cue_can_start_after_acoustic_expiry(self):
        stream=worker._Stream(Config());stream.epoch=3
        display=self.police_display(stamp=17.)
        display.line=Timeline('LOCKED','police',10.,17.,17.05,
                              Match('police',10.,17.,.9,24,0,0))
        with patch.object(worker,'_write') as emit:
            stream.publish(display,17_100_000)
            self.assertEqual(emit.call_args.kwargs['translation'],display.cues[0][3])
            self.assertGreaterEqual(emit.call_args.kwargs['valid_until_us'],21_100_000)
        # An old result cannot start a brand new reading interval.
        stream=worker._Stream(Config());stream.epoch=3
        with patch.object(worker,'_write') as emit:
            stream.publish(display,17_600_000)
            self.assertEqual(emit.call_args.kwargs['source'],'')

    def test_silence_keeps_confirmed_text_but_unconfirmed_candidate_never_starts_hold(self):
        stream=worker._Stream(Config());stream.epoch=3
        display=self.police_display()
        with patch.object(worker,'_write') as emit:
            stream.publish(display,17_100_000);first=dict(emit.call_args.kwargs)
            display.line=Timeline('LOST')
            stream.publish(display,18_000_000)
            self.assertEqual(emit.call_args.kwargs,first)
        stream=worker._Stream(Config());stream.epoch=3
        display.line=Timeline('SWITCHING','police',10.,17.,20.)
        with patch.object(worker,'_write') as emit:
            stream.publish(display,17_100_000)
            self.assertEqual(emit.call_args.kwargs['source'],'')
            self.assertIsNone(stream.presented_police)

    def test_target_library_explicitly_labels_legacy_police_assets(self):
        from gamesub.target_fingerprint import TargetLibrary
        self.assertEqual(TargetLibrary.source_kind,'police')

    def test_fresh_confirmation_at_source_end_starts_reading_last_cue(self):
        for position in [10.2,10.25,10.4]:
            with self.subTest(position=position),patch.object(worker,'_write') as emit:
                stream=worker._Stream(Config());stream.epoch=3
                display=self.police_display();display.duration=10.2
                display.line=Timeline('LOCKED','police',position,17.,17.8,
                    Match('police',10.2,17.,.9,24,0,0))
                stream.publish(display,17_100_000)
                self.assertEqual(emit.call_args.kwargs['translation'],display.cues[0][3])
                self.assertEqual(emit.call_args.kwargs['playout_us'],17_000_000)
                self.assertGreaterEqual(emit.call_args.kwargs['valid_until_us'],21_100_000)

    def test_confirmed_replay_of_same_words_gets_a_new_reading_interval(self):
        stream=worker._Stream(Config());stream.epoch=3
        first=self.police_display()
        replay=self.police_display(stamp=18.)
        replay.line=Timeline('LOCKED','police',10.,18.,38.,
                             Match('police',10.,18.,.9,24,0,0),revision=2)
        with patch.object(worker,'_write') as emit:
            stream.publish(first,17_100_000);old=dict(emit.call_args.kwargs)
            stream.publish(replay,18_100_000);new=emit.call_args.kwargs
            self.assertNotEqual(new['presentation_id'],old['presentation_id'])
            self.assertGreater(new['valid_until_us'],old['valid_until_us'])
            self.assertEqual(new['translation'],old['translation'])

if __name__=='__main__':unittest.main()
