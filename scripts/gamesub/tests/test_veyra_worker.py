from contextlib import closing
import json
from pathlib import Path
import os
import queue
import sqlite3
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import patch

import numpy as np

from gamesub.config import Config
from gamesub.fingerprint import Evidence, Library, Match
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
    def test_multi_status_keeps_healthy_library_and_recovers_when_missing_files_arrive(self):
        with tempfile.TemporaryDirectory(prefix='gamesub-resource-status-') as tmp:
            root = Path(tmp)
            lib = Library(root/'radio.sqlite', Config())
            with lib.db:
                lib.db.execute("INSERT INTO tracks(id,title,duration,info) VALUES ('clip','clip',1,'{}')")
                lib.db.executemany("INSERT INTO meta VALUES (?,?)",
                                   [('resource_id', 'npc'), ('audio_revision', 'v1')])
            lib.close()
            manifest = root/'resources.json'
            manifest.write_text(json.dumps(dict(version=1, resources=[
                dict(id='radio', database='radio.sqlite'),
                dict(id='npc', database='npc.sqlite', subtitles={'zh-Hans': 'npc-subs.sqlite'}),
                dict(id='police', enabled=False, database='unused.sqlite'),
            ])), encoding='utf-8')
            args = [sys.executable, '-m', 'gamesub', '--resources', str(manifest), 'veyra-worker']
            with subprocess.Popen(args, cwd=ROOT, env=dict(os.environ, GAMESUB_OBS_PORT='0'),
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as p:
                events = queue.Queue()
                def read_events():
                    for line in p.stdout:
                        events.put(json.loads(line))
                threading.Thread(target=read_events, daemon=True).start()
                def next_matching(predicate):
                    deadline = time.monotonic() + 8
                    while time.monotonic() < deadline:
                        event = events.get(timeout=max(.001, deadline-time.monotonic()))
                        if predicate(event):
                            return event
                    self.fail('resource status did not arrive')

                try:
                    ready = events.get(timeout=8)
                    self.assertEqual(ready['event'], 'ready')
                    self.assertTrue(ready['reports_resource_status'])
                    self.assertEqual(ready['channels'], ['radio'])
                    missing = next_matching(lambda e: e['event']=='resource_status' and e['loaded']==1)
                    self.assertEqual(missing['issues'], [
                        dict(channel='npc', part='database', path='npc.sqlite'),
                    ])
                    # The files arrive without changing the running manifest.
                    (root/'npc.sqlite').write_bytes((root/'radio.sqlite').read_bytes())
                    incoming = root/'incoming.sqlite'
                    with closing(sqlite3.connect(incoming)) as sub, sub:
                        sub.executescript("""
                        CREATE TABLE meta(key TEXT PRIMARY KEY,value TEXT);
                        INSERT INTO meta VALUES ('resource_id','npc'),('audio_revision','v1');
                        CREATE TABLE subtitle_cue(audio_id TEXT,a REAL,b REAL,src TEXT,zh TEXT,speaker TEXT);
                        """)
                    incoming.rename(root/'npc-subs.sqlite')
                    complete = next_matching(lambda e: e['event']=='resource_status' and e['loaded']==2)
                    self.assertEqual((complete['loading'], complete['issues']), (0, []))
                    p.stdin.write(frame(QUIT))
                    p.stdin.flush()
                    self.assertEqual(p.wait(timeout=8), 0)
                finally:
                    if p.poll() is None:
                        p.kill()
                        p.wait(timeout=8)

    def test_unusable_subtitle_db_does_not_disable_recognition(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            lib = Library(root/'tracks.sqlite', Config())
            with lib.db:
                lib.db.execute("INSERT INTO tracks(id,title,duration,info) VALUES ('clip','clip',1,'{}')")
                lib.db.executemany("INSERT INTO meta VALUES (?,?)",
                                   [('resource_id', 'radio'), ('audio_revision', 'v1')])
            lib.close()
            with closing(sqlite3.connect(root/'subs.sqlite')) as sub, sub:
                sub.executescript("""
                CREATE TABLE meta(key TEXT PRIMARY KEY,value TEXT);
                INSERT INTO meta VALUES ('resource_id','radio'),('audio_revision','v1');
                """)
            manifest = root/'resources.json'
            manifest.write_text(json.dumps(dict(version=1, resources=[
                dict(id='radio', database='tracks.sqlite', subtitles='subs.sqlite'),
            ])), encoding='utf-8')
            # Keep stdin open: closing it would ask the worker to exit before the
            # background resource has reported its actual open result.
            args = [sys.executable, '-m', 'gamesub', '--resources', str(manifest), 'veyra-worker']
            with subprocess.Popen(args, cwd=ROOT, env=dict(os.environ, GAMESUB_OBS_PORT='0'),
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE) as p:
                events = queue.Queue()
                def read_events():
                    for line in p.stdout:
                        events.put(json.loads(line))
                threading.Thread(target=read_events, daemon=True).start()
                try:
                    deadline = time.monotonic() + 8
                    while True:
                        loaded = events.get(timeout=max(.001, deadline-time.monotonic()))
                        if loaded.get('loaded') == 1:
                            break
                    issue, = loaded['issues']
                    self.assertEqual(issue['channel'], 'radio')
                    self.assertEqual(issue['path'], 'subs.sqlite')
                    self.assertIn('subtitle_cue', issue['message'])
                    p.stdin.write(frame(QUIT))
                    p.stdin.flush()
                    self.assertEqual(p.wait(timeout=8), 0)
                finally:
                    if p.poll() is None:
                        p.kill()
                        p.wait(timeout=8)

    def test_independent_backend_versions_and_legacy_config(self):
        stream = worker._Stream(Config())
        for settings in ({'offset_ms': 50}, {'protocol': 1, 'offset_ms': 70, 'future_optional_field': True}):
            stream._accept(worker.FrameType.CONFIG, 0, 0, json.dumps(settings).encode())
            self.assertEqual(stream.offset_ms, settings['offset_ms'])
        for incompatible in (0, 2, None, True, '1', 1.5):
            with self.subTest(version=incompatible), self.assertRaises(worker.ProtocolError):
                stream._accept(worker.FrameType.CONFIG, 0, 0,
                               json.dumps({'protocol': incompatible, 'offset_ms': 99}).encode())
            self.assertEqual(stream.offset_ms, 70)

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
                    self.assertEqual(events[0]['event'], 'ready')
                    self.assertEqual(events[0]['protocol'], 1)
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
        self.assertEqual(events[0], {'event':'ready', 'protocol':1, 'audio_protocols':[1,2]})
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
        _, end_us, received, _ = window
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

    def test_short_forward_gap_keeps_recognition_generation_and_never_splices_pcm(self):
        stream = worker._Stream(Config(window=.6, interval=.1, warmup=.25))
        original = np.ones(1600, dtype='<f4')
        resumed = np.full(1600, 2, dtype='<f4')
        start = 10_000_000
        with patch.object(worker, '_clock_us', return_value=start), patch.object(worker, '_write') as emit:
            for i in range(4):
                stream._receive_audio(3, start + i*100_000, original)
            before = stream.generation
            for i in range(4):
                stream._receive_audio(3, start + 620_000 + i*100_000, resumed)
            self.assertEqual(stream.generation, before, '220 ms must not reset the confirmed timeline')
            emit.assert_not_called()
            old = stream.window(start + 400_000, 0)
            self.assertTrue(all(np.all(x == 1) for x in old[0]), 'queued pre-gap PCM remains playable')
            self.assertIsNone(stream.window(start + 820_000, old[2]))
            parts, end, cursor, segment = stream.window(start + 920_000, old[2])
            self.assertEqual(end, start + 920_000)
            self.assertEqual((cursor, segment), (14720, 9920))
            self.assertEqual(sum(map(len, parts)), 4800)
            self.assertTrue(all(np.all(x == 2) for x in parts), 'the query must contain only real post-gap PCM')
            stream._receive_audio(3, start + 1_520_000, resumed)
            self.assertEqual(stream.generation, before + 1, '500 ms must still reset recognition')

    def test_broadcast_uses_confirmed_position_to_verify_after_a_short_gap(self):
        from types import SimpleNamespace
        from gamesub.broadcast_stream import BroadcastStreamEngine
        from gamesub.multi import AudioWindow

        cfg = Config()
        seen = []

        def evidence(samples, end, expected, elapsed):
            seen.append(expected)
            return Evidence(continuation=Match('radio', 12.72, end, .9, 24, 0, .03))

        lib = SimpleNamespace(cfg=cfg, evidence=evidence)
        front = SimpleNamespace(epoch=0, bind=lambda *_: None, read=lambda _: None)
        engine = BroadcastStreamEngine(lib, worker.Display(), front, 'radio')
        engine.loaded = 'radio'
        locked = Match('radio', 11, 17, .9, 24, 0, .03)
        engine.tracker.accept_verified(locked, 17.)
        revision = engine.tracker.revision
        engine.clock_end = 17.
        engine.clock_layout = (cfg.rate, (), 0)
        engine.clock_epoch = engine.clock_segment = 0
        window = AudioWindow(np.full(round(1.5*cfg.rate), .2, dtype='<f4'), cfg.rate, 18.72)
        window.pcm_segment = 2048  # The window begins after a 220 ms hole.
        engine.step_window(window)
        self.assertEqual(len(seen), 1)
        self.assertEqual(seen[0][0], 'radio')
        self.assertAlmostEqual(seen[0][1], 12.72)
        self.assertEqual(engine.d.line.state, 'LOCKED')
        self.assertEqual(engine.tracker.revision, revision)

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
        lib.cues = lambda aid: db.execute('SELECT a,b,src,zh,speaker FROM cue WHERE n=? ORDER BY a',
                                         (lib.by_id[aid],)).fetchall()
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

    def test_config_rejects_out_of_range_or_noninteger_offsets(self):
        stream = worker._Stream(Config())
        for invalid in (-5001, 5001, False, "250", 250.5, None):
            with self.subTest(invalid=invalid), self.assertRaisesRegex(worker.ProtocolError, 'offset_ms'):
                stream._accept(worker.FrameType.CONFIG, 3, 0, json.dumps({'offset_ms': invalid}).encode())
        self.assertIsNone(stream.epoch)
        self.assertEqual(stream.offset_ms, 0)
