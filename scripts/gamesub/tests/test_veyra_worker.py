import json
from pathlib import Path
import os
import queue
import sqlite3
import struct
import subprocess
import sys
import threading
import time
import unittest
from unittest.mock import patch

import numpy as np

from gamesub.config import Config
from gamesub.fingerprint import Evidence, Match
from gamesub.tracker import Timeline, Tracker
from gamesub import veyra_worker as worker

ROOT = Path(__file__).resolve().parents[1] / 'python'
# Written independently of the worker's parser using Veyra's C++ wire layout.
HEADER = struct.Struct('<4sIQqII')
CONFIG, RESET, AUDIO, QUIT, GAP = 1, 2, 3, 4, 5
INPUT_RATE = 16000


def frame(kind, epoch=0, playout_us=0, pcm=b''):
    return HEADER.pack(b'VASR', kind, epoch, playout_us, len(pcm), 0)+pcm


def clock_us():
    if sys.platform != 'win32':
        return time.monotonic_ns()//1000
    import ctypes
    qpc, frequency = ctypes.c_longlong(), ctypes.c_longlong()
    ctypes.windll.kernel32.QueryPerformanceCounter(ctypes.byref(qpc))
    ctypes.windll.kernel32.QueryPerformanceFrequency(ctypes.byref(frequency))
    return qpc.value*1_000_000//frequency.value


class WorkerProtocolTest(unittest.TestCase):
    def test_all_database_filenames_open_without_renaming_or_writing(self):
        import tempfile
        from gamesub.fingerprint import Library
        with tempfile.TemporaryDirectory(prefix='gamesub-字幕-') as tmp:
            for name in ('Radio_library_CHS.sqlite', 'Radio_library_CHT.sqlite', 'library.sqlite'):
                with self.subTest(name=name):
                    db = Path(tmp) / name
                    lib = Library(db, Config())
                    with lib.db:
                        lib.db.execute("insert into tracks(id,title,duration,info) values ('x','x',1,'{}')")
                    lib.db.close()
                    original = db.read_bytes()
                    args = [sys.executable, '-m', 'gamesub', '--db', str(db), 'veyra-worker']
                    process = subprocess.run(args, input=frame(QUIT), capture_output=True,
                                             cwd=ROOT, timeout=12,
                                             env=dict(os.environ, GAMESUB_OBS_PORT='0'))
                    self.assertEqual(process.returncode, 0, process.stderr)
                    events = [json.loads(line) for line in process.stdout.splitlines()]
                    self.assertEqual(events[0], {'event': 'ready'})
                    self.assertEqual(db.read_bytes(), original, 'live recognition must leave the library untouched')
                    self.assertEqual(list(Path(tmp).glob(name+'-*')), [])

    def test_reset_invalidates_match_in_flight_but_input_keeps_its_credit(self):
        entered = threading.Event()
        release = threading.Event()
        events = queue.Queue()

        class Engine:
            def __init__(self, lib, display):
                self.display = display

            def reset(self):
                self.display.line = Timeline()

            def step(self, pcm, end):
                entered.set()
                if not release.wait(5):
                    raise AssertionError('test did not release a blocked match')
                d = self.display
                d.duration = 600
                d.cues = [(0, 600, 'stale source', '失效译文', None)]
                d.line = Timeline('LOCKED', 'old', 10, end, end+10,
                                  Match('old', 10, end, .9, 24, 0, 0))

        def record(event, **fields):
            events.put(dict(event=event, **fields))

        # A fixed clock lets the test fill a match window in one write without
        # sleeping. The child-side reader and recognition still run separately.
        from types import SimpleNamespace
        fake = SimpleNamespace(cfg=Config(interval=.04, warmup=.05, window=.1, fresh=.08))
        start_us = 1_000_000
        fd_read, fd_write = os.pipe()
        try:
            with (patch.object(worker, 'Engine', Engine), patch.object(worker, '_write', record),
                  patch.object(worker, '_clock_us', return_value=start_us+410_000)):
                failure = queue.Queue()

                def serve():
                    try:
                        worker._serve(fake, fd_read)
                    except Exception as exc:
                        failure.put(exc)

                thread = threading.Thread(target=serve, daemon=True)
                thread.start()
                self.assertEqual(events.get(timeout=4)['event'], 'ready')
                pcm = np.ones(1600, dtype='<f4').tobytes()
                os.write(fd_write, frame(RESET, 7))
                self.assertEqual(events.get(timeout=4)['reason'], 'reset')
                os.write(fd_write, frame(AUDIO, 7, start_us+100_000, pcm))
                self.assertEqual(events.get(timeout=4), {'event':'credit','bytes':len(pcm)})
                self.assertTrue(entered.wait(3))
                os.write(fd_write, frame(RESET, 8))
                clear = events.get(timeout=4)
                self.assertEqual((clear['event'], clear['epoch'], clear['source'], clear['translation']),
                                 ('caption', 8, '', ''))
                # An older-epoch block that completes after reset is refunded,
                # while its content must not feed the new timeline.
                os.write(fd_write, frame(AUDIO, 7, start_us+200_000, pcm))
                self.assertEqual(events.get(timeout=4), {'event':'credit','bytes':len(pcm)})
                release.set()
                os.write(fd_write, frame(QUIT, 8))
                clear = events.get(timeout=4)
                self.assertEqual((clear['reason'], clear['source']), ('quit', ''))
                thread.join(4)
                self.assertFalse(thread.is_alive())
                self.assertTrue(failure.empty())
                self.assertTrue(events.empty())
        finally:
            release.set()
            os.close(fd_write)
            os.close(fd_read)

    def test_bad_frame_reports_protocol_error_after_ready(self):
        # Empty headers with an invalid magic should fail before consuming payload.
        import tempfile
        from gamesub.fingerprint import Library
        with tempfile.TemporaryDirectory() as tmp:
            db = Path(tmp)/'input.sqlite'
            lib = Library(db, Config())
            with lib.db:
                lib.db.execute("insert into tracks(id,title,duration,info) values ('x','x',1,'{}')")
            lib.db.close()
            args = [sys.executable, '-m', 'gamesub', '--db', str(db), 'veyra-worker']
            p = subprocess.run(args, input=b'x'*HEADER.size, capture_output=True, cwd=ROOT, timeout=12)
        self.assertEqual(p.returncode, 2, p.stderr)
        events = [json.loads(line) for line in p.stdout.splitlines()]
        self.assertEqual(events[0], {'event':'ready'})
        self.assertEqual((events[-1]['event'], events[-1]['message']), ('error', 'invalid VASR header'))

    def test_subtitle_and_translation_use_same_playout_deadline(self):
        stream = worker._Stream(Config())
        stream.epoch = 3
        display = worker.Display()
        display.duration = 120
        display.cues = [(10, 10.2, 'Hello.', '你好。', 'Announcer')]
        display.line = Timeline('LOCKED', 'radio', 10, 17, 17.5, Match('radio', 10, 17, .9, 24, 0, 0))
        with patch.object(worker, '_write') as emit:
            stream.publish(display, 17_100_000)
        self.assertEqual(emit.call_args.args, ('caption',))
        fields = emit.call_args.kwargs
        self.assertEqual((fields['source'], fields['translation'], fields['speaker']),
                         ('Hello.', '你好。', 'Announcer'))
        self.assertEqual(fields['offset_ms'], 0)
        self.assertEqual((fields['playout_us'], fields['valid_until_us']), (17_000_000, 17_200_000))

    def test_maximum_capture_compensation_is_carried_by_the_pcm_clock_once(self):
        stream = worker._Stream(Config())
        samples = np.ones(800, dtype='<f4')
        ingress_us, compensation_us, width_us = 10_000_000, 1_500_000, 50_000
        with patch.object(worker, '_clock_us') as clock:
            for i in range(30):
                clock.return_value = ingress_us + i*width_us
                stream._receive_audio(3, clock.return_value + compensation_us, samples)
        first_complete_us = ingress_us + compensation_us + 30*width_us
        self.assertIsNone(stream.window(first_complete_us-1, 0))
        window = stream.window(first_complete_us, 0)
        self.assertIsNotNone(window, 'Veyra may timestamp capture PCM 1500 ms into the future')
        _, end_us, received = window
        self.assertEqual((end_us, received), (first_complete_us, 30*len(samples)))

        display = worker.Display()
        display.duration = 60
        display.cues = [(5, 5.2, 'On schedule', '', None)]
        end = end_us/1_000_000
        m = Match('radio', 5, end, .9, 24, 0, 0)
        display.line = Timeline('LOCKED', 'radio', 5, end, end+.8, m)
        with patch.object(worker, '_write') as emit:
            stream.publish(display, first_complete_us)
            caption = emit.call_args.kwargs
        self.assertEqual((caption['source'], caption['playout_us'], caption['valid_until_us']),
                         ('On schedule', first_complete_us, first_complete_us+200_000))

    def test_current_cue_survives_weak_matches_and_finishes_after_lock_is_lost(self):
        cfg = Config()
        obs = worker._ObsView()
        stream, display, tracker = worker._Stream(cfg, obs), worker.Display(), Tracker(cfg)
        stream.epoch = 3
        display.duration = 30
        display.cues = [(9, 12.5, 'On the air.', '正在播出。', None),
                        (12.5, 15, 'Unverified next cue', '', None)]

        def match(t, age=.1):
            return Evidence(discovery=Match('radio', t+7, t, .95, 31, 1, age))

        with patch.object(worker, '_write') as emit, patch.object(worker, '_clock_us') as clock:
            def publish(t):
                clock.return_value = round(t*1_000_000)
                stream.publish(display, clock.return_value)
                return emit.call_args.kwargs

            tracker.update(match(2), 2)
            display.line = tracker.update(match(2.5), 2.5)
            first = publish(2.5)
            display.line = tracker.update(match(3, age=.55), 3)
            publish(3)
            self.assertEqual(display.snapshot(3.3)['state'], 'LOST')
            self.assertEqual(publish(3.3)['translation'], '正在播出。')
            self.assertEqual(obs.snapshot()['translated_text'], '正在播出。')
            display.line = tracker.update(match(3.5), 3.5)
            self.assertEqual(publish(3.5), first)  # The same cue never has to be shown again.
            display.line = tracker.update(Evidence(), 4.5)
            self.assertEqual(display.line.state, 'LOST')
            self.assertEqual(publish(5.49)['translation'], '正在播出。')
            self.assertEqual(obs.snapshot()['translated_text'], '正在播出。')
            self.assertEqual(first['valid_until_us'], 5_500_000)
            self.assertEqual(publish(5.5)['source'], '')
            self.assertEqual(obs.snapshot()['source_text'], '')

    def test_confirmed_switch_uses_the_new_tracks_position_after_the_visible_cue(self):
        cfg = Config()
        obs = worker._ObsView()
        stream, display = worker._Stream(cfg, obs), worker.Display()
        stream.epoch = 3
        from types import SimpleNamespace
        db = sqlite3.connect(':memory:')
        self.addCleanup(db.close)
        db.executescript("""
            CREATE TABLE tracks(n INTEGER, info TEXT);
            CREATE TABLE cue(n INTEGER, a REAL, b REAL, src TEXT, zh TEXT, speaker TEXT);
            INSERT INTO tracks VALUES (1,'{"refs":[{"category":"talk"}]}'),(2,'{"categories":["podcast"]}');
            INSERT INTO cue VALUES (1,9,11,'Current','现在播出',NULL),
                (2,20,20.8,'Obsolete by handoff','',NULL),(2,20.8,22,'Live podcast','',NULL);
        """)

        lib = SimpleNamespace(cfg=cfg, db=db, by_id={'radio': 1, 'podcast': 2},
                              tracks={1: ('radio', 'Radio', 30), 2: ('podcast', 'Podcast', 60)})
        engine = worker.Engine(lib, display)
        pcm = np.ones(2000, dtype=np.float32)

        def step(track, t, pos):
            m = Match(track, pos, t, .95, 31, 1, .1)
            lib.evidence = lambda *_: Evidence(discovery=m, can_switch=True)
            engine.step(pcm, t)

        with patch.object(worker, '_write') as emit, patch.object(worker, '_clock_us', return_value=3_500_000):
            step('radio', 2, 9)
            step('radio', 2.5, 9.5)
            stream.publish(display, 2_500_000)
            self.assertEqual(emit.call_args.kwargs['source_kind'], 'radio')
            self.assertEqual(obs.snapshot()['source_kind'], 'radio')
            step('podcast', 3, 20)
            self.assertEqual(display.line.state, 'SWITCHING')
            stream.publish(display, 3_000_000)
            self.assertEqual(emit.call_args.kwargs['source'], 'Current')
            step('podcast', 3.5, 20.5)
            self.assertEqual(display.line.audio_id, 'podcast')
            stream.publish(display, 3_500_000)
            self.assertEqual(emit.call_args.kwargs['source'], 'Current')
            self.assertEqual(obs.snapshot()['source_kind'], 'radio')
            stream.publish(display, 4_000_000)
            self.assertEqual([c.kwargs['source'] for c in emit.call_args_list], ['Current', 'Live podcast'])
            self.assertEqual(emit.call_args.kwargs['audio_id'], 'podcast')
            self.assertEqual(emit.call_args.kwargs['source_kind'], 'podcast')
            self.assertEqual(obs.snapshot()['source_kind'], 'podcast')

    def test_finished_cue_only_reappears_on_a_confirmed_replay(self):
        cfg = Config()
        stream, display, tracker = worker._Stream(cfg), worker.Display(), Tracker(cfg)
        stream.epoch = 3
        display.duration = 120
        display.cues = [(10, 10.2, 'Already read', '', None)]

        def step(t, pos):
            m = Match('radio', pos, t, .9, 24, 0, 0)
            display.line = tracker.update(Evidence(discovery=m, can_switch=True), t)

        with patch.object(worker, '_write') as emit:
            step(16.5, 9.5)
            step(17, 10)
            stream.publish(display, 17_100_000)
            stream.publish(display, 17_201_000)
            step(17.21, 10.08)
            self.assertEqual(display.snapshot(17.21)['source_text'], 'Already read')
            stream.publish(display, 17_210_000)
            self.assertEqual([c.kwargs['source'] for c in emit.call_args_list], ['Already read', ''])
            step(18, 9.5)
            step(18.5, 10)
            stream.publish(display, 18_500_000)
            self.assertEqual(emit.call_args.kwargs['source'], 'Already read')

    def test_config_changes_cue_and_expiry_without_changing_playout_clock(self):
        stream = worker._Stream(Config())
        display = worker.Display()
        display.duration = 120
        display.cues = [(9.75, 10.0, 'Previous', '', None),
                        (10.0, 10.2, 'Current', '', None),
                        (10.3, 10.6, 'Next', '', None)]
        display.line = Timeline('LOCKED', 'radio', 10, 17, 17.5, Match('radio', 10, 17, .9, 24, 0, 0))
        with patch.object(worker, '_write') as emit:
            for offset, source, expires in [(0, 'Current', 17_200_000),
                                             (250, 'Next', 17_350_000),
                                             (-250, 'Previous', 17_250_000)]:
                stream._accept(worker.FrameType.CONFIG, 3, 0, json.dumps({'offset_ms': offset}).encode())
                stream.publish(display, 17_100_000)
                fields = emit.call_args.kwargs
                self.assertEqual((fields['offset_ms'], fields['source'], fields['valid_until_us']),
                                 (offset, source, expires))
                self.assertEqual((fields['epoch'], fields['offset_seconds'], fields['playout_us']),
                                 (3, 10.1, 17_000_000))
            stream._accept(worker.FrameType.RESET, 4, 0, b'')
            fields = emit.call_args.kwargs
            self.assertEqual((fields['epoch'], fields['offset_ms'], fields['source'], fields['valid_until_us']),
                             (4, -250, '', None))
            stream._accept(worker.FrameType.CONFIG, 3, 0, b'{"offset_ms":5000}')
            stream._accept(worker.FrameType.CONFIG, 4, 0, b'{}')
            self.assertEqual(stream.offset_ms, -250)

    def test_config_offset_change_is_reported_even_if_cue_expiry_is_unchanged(self):
        stream = worker._Stream(Config())
        display = worker.Display()
        display.duration = 120
        display.cues = [(4, 5.5, 'Same cue', '', None),
                        (9, 10.5, 'Same cue', '', None),
                        (14, 15.5, 'Same cue', '', None)]
        display.line = Timeline('LOCKED', 'radio', 10, 17, 17.5, Match('radio', 10, 17, .9, 24, 0, 0))
        with patch.object(worker, '_write') as emit:
            for offset in (0, -5000, 5000):
                stream._accept(worker.FrameType.CONFIG, 3, 0, json.dumps({'offset_ms': offset}).encode())
                stream.publish(display, 17_100_000)
            self.assertEqual([event.kwargs['offset_ms'] for event in emit.call_args_list], [0, -5000, 5000])
            self.assertTrue(all(event.kwargs['valid_until_us'] == 17_500_000 for event in emit.call_args_list))
            stream.publish(display, 17_150_000)
            self.assertEqual(emit.call_count, 3)

    def test_config_rejects_out_of_range_or_noninteger_offsets(self):
        stream = worker._Stream(Config())
        for invalid in (-5001, 5001, False, "250", 250.5, None):
            with self.subTest(invalid=invalid), self.assertRaisesRegex(worker.ProtocolError, 'offset_ms'):
                stream._accept(worker.FrameType.CONFIG, 3, 0, json.dumps({'offset_ms': invalid}).encode())
        self.assertIsNone(stream.epoch)
        self.assertEqual(stream.offset_ms, 0)
