"""The 8dB gate follows each matched recording, not whole-mix loudness."""
from contextlib import contextmanager
from dataclasses import replace
import hashlib
from pathlib import Path
from tempfile import TemporaryDirectory
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import numpy as np
import soundfile as sf

from gamesub.config import Config
from gamesub.fingerprint import Library, Match
from gamesub.live import Display
from gamesub.media_balance import MediaStereoGate, matched_stereo_difference, media_stereo_suppressed
from gamesub.multi import AudioWindow, MultiEngine
from gamesub.resources import Resource
from gamesub.tracker import Timeline
from gamesub import veyra_worker as worker


RATE = 8000
CFG = Config(rate=RATE)


def reference(seed, lo, hi):
    rng = np.random.default_rng(seed)
    result = np.zeros(8*RATE, np.float32)
    for _ in range(150):
        start = int(rng.uniform(0., 7.7)*RATE)
        t = np.arange(round(rng.uniform(.08, .25)*RATE))/RATE
        f = rng.uniform(lo, hi)
        result[start:start+len(t)] += (.15*np.hanning(len(t))*np.sin(
            2*np.pi*(f*t+rng.uniform(-200, 200)*t*t))).astype('float32')
    return result


class Nominations:
    """Known proposals exercise the real stream verifier and final ID witness."""
    epoch = 0
    windows_processed = 0

    def bind(self, lib, rid):
        pass

    def release(self):
        pass

    def read(self, window):
        self.windows_processed += 1
        def row(rid):
            return dict(audio_id=rid+'-audio', position_seconds=window.end-100.,
                        distinct_hashes=40, fresh_ends=5, support_span_seconds=.5,
                        latest_support_age=.01)
        return (0, window.pcm(CFG), {'mid': {rid: [row(rid)] for rid in ('radio', 'music')}}, 0.)


class MediaStereoGateTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = TemporaryDirectory()
        cls.root = Path(cls.directory.name)
        cls.sources = {'radio': reference(71, 500, 1400),
                       'podcast': reference(73, 500, 1400),
                       'music': reference(79, 2200, 3200)}
        for rid, source in cls.sources.items():
            wav = cls.root/(rid+'.wav')
            sf.write(wav, source, RATE, subtype='FLOAT')
            lib = Library(cls.root/(rid+'.sqlite'), CFG)
            lib.add(wav, rid+'-audio', info=dict(categories=['talk' if rid == 'radio' else rid],
                                                title='Track', artist='Artist'))
            with lib.db:
                lib.db.execute('INSERT INTO cue VALUES(?,?,?,?,?,?)',
                               (lib.by_id[rid+'-audio'], 0., 8., rid+' original', rid+' translation', ''))
            lib.close()

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    @contextmanager
    def engine(self, rids=('radio', 'music'), stream=False, dialogue=False, compact=False):
        with patch.dict('os.environ', {'GAMESUB_BROADCAST_STREAM_INDEX': ''}):
            engine = MultiEngine([], priority_verify=False)
            if stream:
                engine.broadcast = Nominations()
            engine.channels = [engine._new_channel(Resource(rid, self.root/(rid+'.sqlite'), CFG,
                backend='compact' if compact else 'landmark',
                index=self.root/(rid+'-index') if compact else None)) for rid in rids]
            try:
                for channel in engine.channels:
                    self.assertTrue(channel.ready.wait(3))
                    self.assertEqual(channel.error, '')
                if dialogue:
                    for rid in ('npc', 'police_dispatch'):
                        caption = dict(channel=rid, priority=10, audio_id=rid, source_kind=rid,
                            source_text=rid, translated_text=rid, capture_timestamp=102., valid_until_us=110_000_000)
                        engine.channels.append(SimpleNamespace(resource=SimpleNamespace(id=rid),
                            cv=threading.Condition(), published=Display(), error='', processed_windows=0,
                            replaced_windows=0, caption=lambda *args, c=caption, **kwargs: c, submit=lambda *args: None,
                            set_npc_mode=lambda *args, **kwargs: None, reset=lambda: None,
                            close=lambda *args, **kwargs: None))
                yield engine
            finally:
                engine.close()

    def feed(self, engine, pcm, end):
        channels = [c for c in engine.channels if hasattr(c, 'thread')]
        before = [c.processed_windows for c in channels]
        first, last = max(0, round((end-CFG.window)*RATE)), round(end*RATE)
        engine.submit(pcm[first:last], RATE, 100.+end)
        for channel, count in zip(channels, before):
            with channel.cv:
                if channel.last_submitted != 100.+end:
                    continue  # A locked stream keeps the original query cadence.
                self.assertTrue(channel.cv.wait_for(lambda: channel.processed_windows > count or channel.error, timeout=3))
                self.assertEqual(channel.error, '')
        return engine.snapshot(100.+end)

    def lock(self, engine, pcm):
        for end in (2., 2.5):
            snapshot = self.feed(engine, pcm, end)
        for channel in engine.channels:
            if hasattr(channel, 'thread'):
                self.assertEqual(channel.published.line.state, 'LOCKED')
        return snapshot

    @staticmethod
    def measurement(engine, rid):
        return next(c for c in engine.channels if c.resource.id == rid).published.line.match

    def test_threshold_is_absolute_and_exactly_eight_is_allowed(self):
        for db, blocked in [(0., False), (5., False), (7.99, False), (8., False),
                            (-8., False), (8.01, True), (-8.01, True)]:
            match = SimpleNamespace(media_stereo_difference_db=db)
            self.assertEqual(media_stereo_suppressed(match), blocked)
        self.assertFalse(media_stereo_suppressed(None))
        self.assertFalse(media_stereo_suppressed(SimpleNamespace(media_stereo_difference_db=None)))

    def test_estimated_threshold_and_left_right_swap_use_target_points(self):
        source = self.sources['radio'][:2*RATE]
        lib = Library(self.root/'radio.sqlite', CFG, True)
        try:
            hits = [(int(h), int(t)) for t, h in lib.hashes(source)]
        finally:
            lib.close()
        for db, blocked in [(7.9, False), (8., False), (-8., False), (8.1, True), (-8.1, True)]:
            with self.subTest(db=db):
                pcm = np.column_stack((source, source*10**(-db/20)))
                difference, count = matched_stereo_difference(AudioWindow(pcm, RATE, 102.), CFG, len(source), hits)
                self.assertGreaterEqual(count, 4)
                self.assertAlmostEqual(difference, abs(db), places=5)
                self.assertEqual(media_stereo_suppressed(SimpleNamespace(media_stereo_difference_db=difference)), blocked)

    def test_compact_library_provides_the_same_target_scoped_gate(self):
        from gamesub.compact_postings import build
        path = self.root/'radio.sqlite'
        build(path, self.root/'radio-index', CFG, hashlib.sha256(path.read_bytes()).hexdigest())
        source = self.sources['radio']
        pcm = np.column_stack((source, source*10**(-10/20)))
        with self.engine(('radio',), compact=True) as engine:
            snapshot = self.lock(engine, pcm)
            self.assertGreater(self.measurement(engine, 'radio').media_stereo_difference_db, 8.)
            self.assertEqual(snapshot['captions'], [])

    def test_multichannel_uses_declared_front_pair_and_rejects_unknown_layouts(self):
        source = self.sources['radio'][:2*RATE]
        lib = Library(self.root/'radio.sqlite', CFG, True)
        try:
            hits = [(int(h), int(t)) for t, h in lib.hashes(source)]
        finally:
            lib.close()
        pcm = np.column_stack((source, source*10**(-8/20), source*30,
                               source*20, source*10, source*10))
        difference, count = matched_stereo_difference(
            AudioWindow(pcm, RATE, 102., 0x3f), CFG, len(source), hits)
        self.assertAlmostEqual(difference, 8., places=5)
        self.assertGreaterEqual(count, 4)
        for samples, mask in ((pcm, 0), (pcm[:, :2], 0x3f), (pcm[:, :2], 0xc)):
            with self.subTest(channels=samples.shape[1], mask=mask):
                self.assertEqual(matched_stereo_difference(
                    AudioWindow(samples, RATE, 102., mask), CFG, len(source), hits), (None, 0))

    def test_nonmedia_display_is_not_gated_by_media_measurement(self):
        for kind in ('npc', 'police'):
            display = Display()
            display.source_kind = kind
            display.duration = 8.
            display.cues = [(0., 8., 'Speech', '对白', '')]
            match = Match(kind, 2., 102., .9, 20, 0, 0., media_stereo_difference_db=30.)
            display.line = Timeline('LOCKED', kind, 2., 102., 103., match)
            self.assertEqual(display.snapshot(102.)['translated_text'], '对白')

    def test_legacy_caption_reading_hold_does_not_bypass_media_rejection(self):
        display = Display()
        display.source_kind = 'radio'
        display.duration = 8.
        display.cues = [(0., 8., 'Radio programme', '电台节目', '')]
        match = Match('radio-audio', 2., 102., .9, 20, 0, 0.)
        display.line = Timeline('LOCKED', match.audio_id, 2., 102., 108., match)
        stream = worker._Stream(CFG)
        stream.epoch = 1
        with patch.object(worker, '_write') as output:
            stream.publish(display, 102_000_000)
            display.line = replace(display.line, match=replace(match, media_stereo_difference_db=10.))
            stream.publish(display, 102_100_000)
            caption = [call for call in output.call_args_list if call.args[0] == 'caption'][-1]
            self.assertIsNone(caption.kwargs['valid_until_us'])
            self.assertEqual(caption.kwargs['reason'], 'media_stereo')
            self.assertEqual(display.line.audio_id, 'radio-audio')
            stream._accept(worker.FrameType.CONFIG, 1, 0, b'{"media_stereo_filter":false}')
            stream.publish(display, 102_125_000)
            self.assertEqual(output.call_args.kwargs['source'], 'Radio programme')
            stream._accept(worker.FrameType.CONFIG, 1, 0, b'{"media_stereo_filter":true}')
            stream.publish(display, 102_150_000)
            self.assertIsNone(output.call_args.kwargs['valid_until_us'])
            display.line = replace(display.line, match=replace(match, media_stereo_difference_db=0.))
            stream.publish(display, 102_200_000)
            caption = [call for call in output.call_args_list if call.args[0] == 'caption'][-1]
            self.assertEqual(caption.kwargs['source'], 'Radio programme')

    def test_loud_unrelated_left_engine_does_not_hide_balanced_media(self):
        source = self.sources['radio']
        engine_noise = 2*np.sin(2*np.pi*100*np.arange(len(source))/RATE)
        pcm = np.column_stack((source+engine_noise, source)).astype('float32')
        raw_difference = abs(10*np.log10(np.mean(pcm[:, 0]**2)/np.mean(pcm[:, 1]**2)))
        self.assertGreater(raw_difference, 15.)
        with self.engine(('radio',)) as engine:
            snapshot = self.lock(engine, pcm)
            match = self.measurement(engine, 'radio')
            self.assertIsNotNone(match.media_stereo_difference_db)
            self.assertLess(match.media_stereo_difference_db, .5)
            self.assertGreaterEqual(match.media_stereo_points, 4)
            self.assertEqual([c['channel'] for c in snapshot['captions']], ['radio'])

    def test_balanced_background_cannot_hide_a_biased_target_from_the_gate(self):
        source = self.sources['podcast']
        background = 2*np.sin(2*np.pi*100*np.arange(len(source))/RATE)
        pcm = np.column_stack((source+background, source*10**(-10/20)+background)).astype('float32')
        raw_difference = abs(10*np.log10(np.mean(pcm[:, 0]**2)/np.mean(pcm[:, 1]**2)))
        self.assertLess(raw_difference, 1.)
        with self.engine(('podcast',)) as engine:
            snapshot = self.lock(engine, pcm)
            self.assertGreater(self.measurement(engine, 'podcast').media_stereo_difference_db, 8.)
            self.assertEqual(snapshot['captions'], [])

    def test_same_mix_can_keep_radio_and_hide_only_music_in_both_paths(self):
        radio, music = self.sources['radio'], self.sources['music']
        pcm = np.column_stack((radio+music, radio+music*10**(-10/20))).astype('float32')
        for stream in (False, True):
            with self.subTest(stream=stream), self.engine(stream=stream, dialogue=True) as engine:
                if stream:
                    # Stop at the second early confirmation, before the normal
                    # cadence would lock: the real stream witness carries the gate.
                    for end in (.75, 1., 1.25):
                        snapshot = self.feed(engine, pcm, end)
                    self.assertTrue(any(c.stream_stats.get('stream_accepts', 0) for c in engine.channels))
                else:
                    snapshot = self.lock(engine, pcm)
                self.assertLess(self.measurement(engine, 'radio').media_stereo_difference_db, 1.)
                self.assertGreater(self.measurement(engine, 'music').media_stereo_difference_db, 8.)
                self.assertIsNone(snapshot['music'])
                ids = {c['channel'] for c in snapshot['captions']}
                self.assertEqual(ids, {'radio', 'npc', 'police_dispatch'})

    def test_gain_transition_hides_and_restores_without_resetting_the_song(self):
        source = self.sources['music']
        gains = np.ones(len(source), np.float32)
        gains[round(2.5*RATE):round(3.5*RATE)] = 10**(-10/20)
        pcm = np.column_stack((source, source*gains))
        with self.engine(('music',)) as engine:
            self.assertIsNotNone(self.lock(engine, pcm)['music'])
            self.assertIsNone(self.feed(engine, pcm, 3.)['music'])
            self.assertEqual(self.measurement(engine, 'music').audio_id, 'music-audio')
            self.assertIsNone(self.feed(engine, pcm, 3.5)['music'])
            for end in (4., 4.5, 5.):
                self.assertIsNone(self.feed(engine, pcm, end)['music'])
            restored = self.feed(engine, pcm, 5.5)
            self.assertIsNotNone(restored['music'])
            self.assertAlmostEqual(restored['music']['position_seconds'], 5.5, delta=.06)
            engine.reset()
            self.assertIsNone(engine.snapshot(104.)['music'])

    def test_no_target_points_and_mono_do_not_fall_back_to_mix_balance(self):
        source = self.sources['radio'][:2*RATE]
        pcm = np.column_stack((source, source*.1))
        difference, count = matched_stereo_difference(AudioWindow(pcm, RATE, 102.), CFG, len(source), [])
        self.assertIsNone(difference)
        self.assertEqual(count, 0)
        with self.engine(('radio',)) as engine:
            snapshot = self.lock(engine, self.sources['radio'])
            self.assertIsNone(self.measurement(engine, 'radio').media_stereo_difference_db)
            self.assertEqual([c['channel'] for c in snapshot['captions']], ['radio'])

    def test_rejected_media_stays_hidden_when_measurement_is_missing(self):
        for rid in ('radio', 'podcast', 'music'):
            source = self.sources[rid]
            pcm = np.column_stack((source, source*10**(-10/20)))
            for stream in ((False, True) if rid != 'podcast' else (False,)):
                with self.subTest(rid=rid, stream=stream), self.engine((rid,), stream=stream) as engine:
                    self.assertEqual(self.lock(engine, pcm)['captions'], [])
                    with patch('gamesub.media_balance.matched_stereo_difference', return_value=(None, 0)):
                        for end in (3., 3.5, 4.):
                            snapshot = self.feed(engine, pcm, end)
                            self.assertIsNone(self.measurement(engine, rid).media_stereo_difference_db)
                            self.assertEqual(snapshot['captions'], [], 'unknown balance reopened rejected media')
                            self.assertIsNone(snapshot['music'])

    def test_recovery_rejects_old_evidence_and_is_scoped_to_playback(self):
        gate = MediaStereoGate(CFG)
        def match(end, difference, aid='radio', pos=None):
            return Match(aid, end-100. if pos is None else pos, end, .9, 20, 0, 0.,
                         media_stereo_difference_db=difference)
        self.assertTrue(gate.update(match(102., 10.), 102.))
        balanced = match(102.5, 0.)
        self.assertTrue(gate.update(balanced, 102.5))
        self.assertTrue(gate.update(balanced, 104.))  # A retained match is not fresh balance.
        self.assertTrue(gate.update(None, 104.5))
        self.assertTrue(gate.update(match(105., 0.), 105.))
        self.assertTrue(gate.update(match(107., 0.), 107.))  # A skipped interval breaks recovery.
        self.assertFalse(gate.update(match(107.5, None, aid='other'), 107.5))
        self.assertTrue(gate.update(match(108., 10., aid='other'), 108.))
        self.assertFalse(gate.update(match(108.5, None, aid='other', pos=1.), 108.5))
        self.assertTrue(gate.update(match(109., 10., aid='other', pos=1.5), 109.))
        gate.reset()
        self.assertFalse(gate.update(match(109.5, None, aid='other', pos=2.), 109.5))

    def test_rejected_media_needs_recent_balanced_support_before_restore(self):
        source = self.sources['radio']
        pcm = np.column_stack((source, source*10**(-10/20)))
        with self.engine(('radio',)) as engine:
            self.assertEqual(self.lock(engine, pcm)['captions'], [])
            observations = [(3., None), (3.5, 7.9), (4., 8.1), (4.5, 8.),
                            (5., 8.), (5.5, None), (6., 0.), (6.5, 0.), (7., 0.), (7.5, 0.)]
            for end, difference in observations:
                with self.subTest(end=end, difference=difference), patch(
                        'gamesub.media_balance.matched_stereo_difference',
                        return_value=(difference, 4 if difference is not None else 0)):
                    snapshot = self.feed(engine, pcm, end)
                    self.assertEqual(bool(snapshot['captions']), end >= 6.5)
            self.assertAlmostEqual(self.measurement(engine, 'radio').offset_seconds, 7.5, delta=.06)

    def test_reentry_restores_normal_media_despite_interleaved_missing_measurements(self):
        for rid in ('radio', 'podcast', 'music'):
            source = self.sources[rid]
            gains = np.ones(len(source), np.float32)
            gains[:round(2.5*RATE)] = 10**(-10/20)
            pcm = np.column_stack((source, source*gains))
            with self.subTest(rid=rid), self.engine((rid,)) as engine:
                self.assertEqual(self.lock(engine, pcm)['captions'], [])
                for end, difference in [(3., 0.), (3.5, None), (4., 0.), (4.5, None),
                                        (5., 0.), (5.5, None), (6., 0.)]:
                    with patch('gamesub.media_balance.matched_stereo_difference',
                               return_value=(difference, 8 if difference is not None else 0)):
                        snapshot = self.feed(engine, pcm, end)
                    self.assertEqual(bool(snapshot['captions']), end == 6., (rid, end))
                    if rid == 'music':
                        self.assertEqual(snapshot['music'] is not None, end == 6.)
                self.assertAlmostEqual(self.measurement(engine, rid).offset_seconds, 6., delta=.06)

    def test_recovery_cannot_borrow_expired_balance_or_ignore_new_rejection(self):
        gate = MediaStereoGate(CFG)
        def observe(end, difference):
            match = Match('radio', end-100., end, .9, 20, 0, 0.,
                          media_stereo_difference_db=difference)
            return gate.update(match, end)
        self.assertTrue(observe(102., 10.))
        for end in (102.5, 103., 103.5):
            self.assertTrue(observe(end, 0.))
        for end in (104., 105., 106., 107., 108.):
            self.assertTrue(observe(end, None))
        for end in (108.5, 109.):
            self.assertTrue(observe(end, 0.))
        self.assertTrue(observe(109.5, 10.))
        for end in (110., 111., 112.):
            self.assertTrue(observe(end, 0.))
        self.assertFalse(observe(113., 0.))

    def test_protocol_can_toggle_target_lyrics_while_other_channels_continue(self):
        source = self.sources['music']
        gains = np.ones(len(source), np.float32)
        gains[round(2.5*RATE):] = 10**(-10/20)
        pcm = np.column_stack((source, source*gains))
        with self.engine(('music',), dialogue=True) as engine:
            self.lock(engine, pcm)
            stream = worker._Stream(CFG)
            stream.epoch = 1
            with patch.object(worker, '_write') as output:
                stream.publish(engine, 102_500_000)
                self.feed(engine, pcm, 3.)
                stream.publish(engine, 103_000_000)
                stream._accept(worker.FrameType.CONFIG, 1, 0, b'{"media_stereo_filter":false}')
                stream.publish(engine, 103_025_000)
                stream._accept(worker.FrameType.CONFIG, 1, 0, b'{"media_stereo_filter":true}')
                stream.publish(engine, 103_050_000)
            songs = [call.kwargs['music'] for call in output.call_args_list if call.args[0] == 'music']
            self.assertEqual([song is not None for song in songs], [True, False, True, False])
            self.assertEqual(songs[2]['audio_id'], songs[0]['audio_id'])
            self.assertGreater(songs[2]['position_seconds'], songs[0]['position_seconds'])
            captions = [call for call in output.call_args_list if call.args[0] == 'caption']
            unaffected = {'npc', 'police_dispatch'}
            self.assertEqual([{c['channel'] for c in call.kwargs['channels']} for call in captions],
                             [unaffected | {'music'}, unaffected, unaffected | {'music'}, unaffected])


if __name__ == '__main__':
    unittest.main()
