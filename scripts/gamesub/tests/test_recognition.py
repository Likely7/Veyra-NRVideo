import json
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest

import numpy as np
import soundfile as sf
from scipy.signal import chirp

from gamesub.benchmark import evaluate
from gamesub.config import Config
from gamesub.fingerprint import Evidence, Library, Match
from gamesub.live import Display, capture_end_time, replay_windows
from gamesub.tracker import Tracker


def hit(pos, stamp, audio_id='radio', age=.1):
    return Match(audio_id, pos, stamp, .95, 31, 1, age)


def match(*args, **kwargs):
    return Evidence(discovery=hit(*args, **kwargs),can_switch=True)


class TimelineTest(unittest.TestCase):
    def test_confirm_seek_and_switch(self):
        tracker = Tracker(Config())
        self.assertEqual(tracker.update(match(10, 2), 2).state, 'SEARCHING')
        self.assertEqual(tracker.update(match(10.5, 2.5), 2.5).state, 'LOCKED')
        # The same ID with a different reference time must confirm afresh.
        line = tracker.update(match(50, 3), 3)
        self.assertEqual(line.state, 'SWITCHING')
        self.assertIsNone(line.audio_id)
        line = tracker.update(match(50.5, 3.5), 3.5)
        self.assertEqual((line.audio_id, line.pos), ('radio', 50.5))
        self.assertEqual(tracker.update(match(10, 4, 'news'), 4).state, 'SWITCHING')
        self.assertEqual(tracker.update(match(10.5, 4.5, 'news'), 4.5).audio_id, 'news')

    def test_silence_loss_and_recovery(self):
        tracker = Tracker(Config())
        tracker.update(match(10, 2), 2)
        self.assertEqual(tracker.update(match(10.5, 2.5), 2.5).state, 'LOCKED')
        self.assertEqual(tracker.update(Evidence(), 3).state, 'LOCKED')
        self.assertEqual(tracker.update(Evidence(), 3.5).state, 'LOST')
        tracker.update(match(20, 4), 4)
        self.assertEqual(tracker.update(Evidence(), 4.5, silent=True).state, 'LOST')
        self.assertEqual(tracker.update(match(21, 5), 5).state, 'LOST')
        self.assertEqual(tracker.update(match(21.5, 5.5), 5.5).state, 'LOCKED')
        self.assertEqual(tracker.update(Evidence(), 6, silent=True).state, 'LOST')

    def test_shared_candidate_cannot_switch_and_weak_evidence_cannot_acquire(self):
        tracker = Tracker(Config())
        weak=Evidence(continuation=hit(10,2))
        self.assertEqual(tracker.update(weak,2).state,'SEARCHING')
        tracker.update(match(10.5,2.5),2.5)
        tracker.update(match(11,3),3)
        for t in (3.5,4.0):
            shared=Evidence(discovery=hit(50+t,t,'rerun'),continuation=hit(8+t,t))
            self.assertEqual(tracker.update(shared,t).audio_id,'radio')
        # If the current programme is no longer supported, blank the display.
        self.assertIsNone(tracker.update(Evidence(discovery=hit(54.5,4.5,'rerun')),4.5).audio_id)
        self.assertEqual(tracker.expected(5),('radio',13))
        self.assertEqual(tracker.update(Evidence(continuation=hit(13,5)),5).audio_id,'radio')
        tracker.update(Evidence(),5.5,silent=True)
        self.assertIsNone(tracker.expected(5.5))

    def test_tracking_hint_does_not_keep_captions_visible_indefinitely(self):
        tracker=Tracker(Config())
        tracker.update(match(10,2),2)
        tracker.update(match(10.5,2.5),2.5)
        self.assertEqual(tracker.update(Evidence(),3.5).state,'LOST')
        self.assertEqual(tracker.expected(3.5),('radio',11.5))
        self.assertIsNone(tracker.expected(5))
        self.assertEqual(tracker.update(Evidence(continuation=hit(13,5)),5).state,'LOST')

    def test_capture_clock_and_cue_window(self):
        times = SimpleNamespace(inputBufferAdcTime=150.1, currentTime=150.3)
        stamp = capture_end_time(times, 480, 48000, received=975)
        self.assertAlmostEqual(stamp, 974.81)
        tracker = Tracker(Config())
        tracker.update(match(10, stamp-.5), stamp-.5)
        display = Display()
        display.line = tracker.update(match(10.5, stamp), stamp)
        display.duration = 30
        display.cues = [(10.65, 11.1, 'on air', '', '')]
        result = display.snapshot(now=975)
        self.assertAlmostEqual(result['offset_seconds'], 10.69)
        self.assertEqual(result['capture_timestamp'], stamp)
        self.assertEqual((result['cue_start_seconds'], result['cue_end_seconds']), (10.65, 11.1))
        self.assertIsNone(display.snapshot(now=975.45)['cue_start_seconds'])
        self.assertEqual(display.snapshot(now=stamp+.8)['state'], 'LOST')

    def test_on_time_match_renews_timeline_with_brief_expiration(self):
        tracker = Tracker(Config())
        tracker.update(match(10, 2, age=.55), 2)
        old = tracker.update(match(10.5, 2.5, age=.55), 2.5)
        self.assertLess(old.expires, 3)
        line = tracker.update(match(11, 3), 3)
        self.assertEqual((line.state, line.pos), ('LOCKED', 11))

    def test_fractional_blocks_end_on_last_sample(self):
        with TemporaryDirectory() as tmp:
            path = Path(tmp)/'clip.wav'
            sf.write(path, np.ones(11025*2, dtype='float32'), 11025)
            with sf.SoundFile(path) as f:
                measured = list(replay_windows(f, Config()))
            self.assertEqual([round(t*11025) for t, _ in measured], [5512, 11025, 16538, 22050])
            self.assertIsNone(measured[1][1])
            self.assertEqual(len(measured[2][1]), 16538)

    def test_benchmark_penalizes_a_correct_id_with_wrong_time(self):
        with TemporaryDirectory() as tmp:
            path = Path(tmp)
            cfg = Config()
            lib = Library(path/'library.sqlite', cfg)
            try:
                sr = cfg.rate
                sf.write(path/'clip.wav', np.full(sr*3, .25, dtype='float32'), sr)
                lib.tracks[1] = ('radio', 'radio', 100)
                lib.by_id['radio'] = 1
                lib.evidence = lambda y, t, expected, elapsed: match(30+t, t)
                (path/'truth.json').write_text(json.dumps([
                    dict(start=0, end=3, audio_id='radio', offset=1, scenario='seek', event='seek')
                ]), encoding='utf-8')
                report = evaluate(lib, path/'clip.wav', path/'truth.json')
            finally:
                lib.db.close()
            group = report['groups']['all']
            self.assertEqual(group['correct_ticks'], 0)
            self.assertGreater(group['wrong_timeline_ticks'], 0)
            self.assertEqual(group['wrong_ticks'], group['wrong_timeline_ticks'])
            self.assertEqual(report['missed_regions'], [0])


class FingerprintTest(unittest.TestCase):
    def test_recent_shared_landmarks_do_not_count_as_a_switch(self):
        cfg = Config()
        samples = np.ones(round(cfg.window*cfg.rate), dtype='float32')
        duration = len(samples)/cfg.rate
        frame = 256/cfg.rate
        # Deliberately bias the global score toward the rerun despite shared
        # recent sound. These are (query frame, packed landmark hash) pairs.
        shared = [(t, (i<<6)|9) for i,t in enumerate((71,73,75,77,79),1)]
        rerun_extra = [(t, (i<<6)|9) for i,t in enumerate(range(64,94,2),10)]
        distinct = [(t, (i<<6)|9) for i,t in enumerate(range(64,94,2),40)]

        with TemporaryDirectory() as tmp:
            lib = Library(Path(tmp)/'test.sqlite',cfg)
            try:
                lib.tracks={1:('current','Current episode',100),2:('rerun','Other episode',100)}
                lib.by_id={'current':1,'rerun':2}
                lib.db.executemany('insert into fp values(?,?,?)',
                    [(h,1,200+t) for t,h in shared]
                    +[(h,2,900+t) for t,h in shared+rerun_extra+distinct])
                playhead=('current',duration+200*frame)
                lib.hashes=lambda y: shared+rerun_extra
                shared_match=lib.evidence(samples,10,playhead)
                self.assertEqual(shared_match.discovery.audio_id,'rerun')
                self.assertEqual(shared_match.continuation.audio_id,'current')
                self.assertFalse(shared_match.can_switch)
                self.assertFalse(shared_match.can_confirm_switch)

                lib.hashes=lambda y: distinct
                different=lib.evidence(samples,10.5,playhead)
                self.assertIsNone(different.continuation)
                self.assertTrue(different.can_switch)
                # A short interval before this observation means the two
                # overlapping windows have not heard any new cue landmarks.
                held=lib.evidence(samples,10.51,playhead,.01)
                self.assertEqual(held.discovery.audio_id,'rerun')
                self.assertFalse(held.can_confirm_switch)

                lib.hashes=lambda y: shared
                self.assertIsNone(lib.match(samples,11))
                self.assertEqual(lib.evidence(samples,11,playhead).continuation.audio_id,'current')
            finally:
                lib.db.close()

    def test_identical_passage_at_two_offsets_requires_distinct_audio(self):
        cfg = Config()
        rate = cfg.rate
        rng = np.random.default_rng(542)
        t = np.arange(round(.23*rate))/rate

        def passage(seconds):
            samples = np.zeros(seconds*rate, dtype='float32')
            for i in range(seconds*8):
                f = rng.uniform(300, 1700)
                burst = (chirp(t, f, .23, f+rng.uniform(-150, 150))
                         + .4*chirp(t, 2*f, .23, 2*f-80))*np.sin(np.pi*t/.23)**2
                start = round(i*.12*rate)
                end = min(start+len(t), len(samples))
                samples[start:end] += .3*burst[:end-start]
            return samples

        before, repeated, middle, after = passage(5), passage(6), passage(5), passage(7)
        recording = np.concatenate([before, repeated, middle, repeated, after])
        with TemporaryDirectory() as tmp:
            path = Path(tmp)
            sf.write(path/'clip.wav', recording, rate, subtype='FLOAT')
            lib = Library(path/'library.sqlite', cfg)
            try:
                lib.add(path/'clip.wav', 'one-recording')
                width = round(cfg.window*rate)
                self.assertIsNone(lib.match(recording[7*rate:7*rate+width], 50))
                result = lib.match(recording[23*rate:23*rate+width], 50)
                self.assertIsNotNone(result)
                self.assertEqual(result.audio_id, 'one-recording')
                self.assertAlmostEqual(result.offset_seconds, 23+cfg.window, delta=.035)
            finally:
                lib.db.close()


if __name__ == '__main__':
    unittest.main()
