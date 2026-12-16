import json
import sqlite3
from contextlib import closing
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import patch

import numpy as np

from gamesub.config import Config
from gamesub.fingerprint import Library
from gamesub.mission_lyrics import MissionLyrics
from gamesub.mission_song_probe import SongProbe, bandlimited, encode
from gamesub.multi import AudioWindow, Channel
from gamesub.music import song_snapshot
from gamesub.tracker import Timeline
from gamesub.vendor.landmark import N_HOP
from gamesub import veyra_worker as worker


def fingerprints(start, number):
    return [(start + i, 64 * (number + i) + 1) for i in range(20)]


class MissionLyricsTests(unittest.TestCase):
    def setUp(self):
        cfg = Config()
        self.hop = N_HOP / cfg.rate
        self.guard = fingerprints(20, 200)
        self.jason = fingerprints(178, 240)
        self.exclusive = fingerprints(20, 10)
        self.shared = fingerprints(45, 50)
        self.cues = [[0, 2, 'Alternate lyric', '剧情字幕', '']]
        self.metadata = dict(title='Song', artist='', instrumental=False)
        self.cfg = cfg
        self.document = dict(
            version=1, fingerprint=json.loads(cfg.signature()),
            edits=[dict(id='edit', title='Song', artist='', duration=5,
                        exclusive=self.exclusive, fingerprints=self.exclusive + self.shared,
                        cues={'zh-Hans': self.cues})],
            scenes=[dict(audio_id='radio', takes=[[
                dict(scene_end=5, fingerprints=self.guard),
                dict(scene_end=5, fingerprints=self.jason)]])])
        self.bank = MissionLyrics(cfg, 'zh-Hans', self.document)

    def feed(self, clip, end, *, ref_start=0., song_start=None, revision=1):
        line = Timeline() if song_start is None else Timeline(
            'LOCKED', 'radio', end-song_start, end, end+5, revision=revision)
        if clip:
            # Use a different window start on each call; alignment must survive it.
            base = end-2.9
            shift = round((ref_start-base)/self.hop)
            rows = [(t+shift, h) for t,h in clip if t+shift >= 0]
        else:
            base, rows = end-2.9, ()
        self.bank.step(rows, base, end, line, 10.)
        return self.bank.presentation(line, self.metadata, [(2,3,'radio lyric','','')], 10, end)

    def test_music_pack_overrides_legacy_lyrics_and_keeps_radio_separate(self):
        with closing(sqlite3.connect(':memory:')) as db:
            db.execute('CREATE TABLE subtitle_cue(audio_id, a, b, src, zh, speaker)')
            db.executemany('INSERT INTO subtitle_cue VALUES (?,0,2,?,?,?)', [
                ('radio', 'Radio', '电台', ''), ('mission_edit_edit', 'Edit', '剪辑', ''),
                ('mission_scene_radio', 'Scene', '剧情', '')])
            lib = Library.__new__(Library)
            lib.subtitle_db = db
            bank = MissionLyrics(self.cfg, 'zh-Hans', self.document, lib)
            self.assertEqual(bank.edits['edit'].cues[0][2:4], ('Edit', '剪辑'))
            self.assertEqual(bank.scene_cues['radio'][0][2:4], ('Scene', '剧情'))
            self.assertEqual(lib.cues('radio')[0][2:4], ('Radio', '电台'))
            self.document['version'] = 2
            del self.document['edits'][0]['cues']
            lib.subtitle_source_only = True
            bank = MissionLyrics(self.cfg, 'ko', self.document, lib)
            self.assertEqual(bank.edits['edit'].cues[0][2:4], ('Edit', ''))
            self.assertEqual(bank.scene_cues['radio'][0][2:4], ('Scene', ''))
            db.execute("DELETE FROM subtitle_cue WHERE audio_id='mission_edit_edit'")
            with self.assertRaisesRegex(ValueError, 'language pack lacks'):
                MissionLyrics(self.cfg, 'zh-Hans', self.document, lib)

    def test_translation_fallback_keeps_the_original_task_timing(self):
        self.document['scenes'][0]['cues'] = self.document['edits'][0]['cues']
        for locale, translation in [('zh-Hant', '剧情字幕'), ('zh-hans', '剧情字幕'),
                                    ('en', ''), ('ko', ''), ('es-419', '')]:
            bank = MissionLyrics(self.cfg, locale, self.document)
            self.assertEqual(bank.edits['edit'].cues[0], (0, 2, 'Alternate lyric', translation, ''))
            self.assertEqual(bank.scene_cues['radio'], bank.edits['edit'].cues)
        self.document['edits'][0]['cues']['es'] = [[0, 2, 'Alternate lyric', 'Otra letra', '']]
        bank = MissionLyrics(self.cfg, 'es-419', self.document)
        self.assertEqual(bank.edits['edit'].cues[0][3], 'Otra letra')

    def test_shared_audio_is_not_proof_and_edit_chooses_its_own_clock(self):
        self.assertIsNone(self.feed(self.shared, 11.2, ref_start=10, song_start=8))
        override = self.feed(self.exclusive, 11.4, ref_start=10, song_start=8)
        metadata, cues, line, duration = override
        self.assertEqual((metadata['lyrics_source'], line.audio_id, duration), ('mission', 'mission:edit', 5))
        self.assertAlmostEqual(line.stamp, 10, delta=self.hop)
        self.assertEqual(cues, tuple(map(tuple, self.cues)))
        self.assertIsNotNone(self.feed(self.shared, 11.9, ref_start=10))
        self.feed(self.shared, 13.9, ref_start=12.4, song_start=12.4)
        self.assertIsNone(self.feed(self.shared, 15.4, ref_start=12.4, song_start=12.4))

    def scene(self, second_shift=0., include_first=True):
        if include_first:
            self.feed(self.guard, 31.2, ref_start=30)
        self.feed((), 33)
        self.feed(self.jason, 35, ref_start=30+second_shift)

    def test_scene_switches_only_new_playback_and_consumes_the_cue(self):
        self.scene()
        self.assertIsNone(self.feed((), 36, song_start=30))  # same song already playing
        _, cues, line, _ = self.feed((), 38, song_start=37)
        self.assertEqual((cues[0][2], line.audio_id, line.pos), ('radio lyric', 'mission:radio', 1))
        self.assertIsNone(self.feed((), 39, song_start=38, revision=2))

    def test_extra_tick_needs_the_right_cue_and_rejects_shared_music_in_preroll(self):
        self.document['scenes'][0].update(edit_ids=['edit'], allow_radio=False)
        self.document['edits'][0]['lead_in'] = 1.5
        self.bank = MissionLyrics(self.cfg, 'zh-Hans', self.document)
        def tick(rows, end):
            self.bank.step(rows, 40., end, Timeline(), 0., focused=True)
        tick(self.exclusive, 41.6)
        self.assertIsNone(self.bank.edit)
        self.scene()
        self.assertTrue(self.bank.waiting)
        tick(self.shared, 41.3)
        self.assertIsNone(self.bank.edit)
        tick(self.shared, 41.625)
        self.assertEqual(self.bank.edit, ('edit', 40., 41.625))
        self.assertFalse(self.bank.waiting)
        self.bank.reset()
        self.bank.step(self.exclusive, 40., 41.2, Timeline(), 0.)
        self.assertEqual(self.bank.edit[0], 'edit')  # distinctive lead-in

    def test_extra_tick_cannot_steal_a_different_song_or_override_an_exit(self):
        self.with_exit()
        self.bank.step(self.exclusive, 40., 41.2, Timeline(), 0., focused=True)
        self.assertIsNone(self.bank.edit)
        self.bank.step(self.bar, 40., 41.325, Timeline(), 0., focused=True)
        self.bank.step((), 41., 43., Timeline(), 0., focused=True)
        self.bank.step(self.deck, 40., 45., Timeline(), 0., focused=True)
        self.assertFalse(self.bank.waiting)

    def test_first_phrase_only_enables_its_reply_until_the_pair_is_complete(self):
        self.feed(self.guard, 31.2, ref_start=30.)
        self.assertTrue(self.bank.waiting)
        self.bank.step(self.exclusive, 31., 32.2, Timeline(), 0., focused=True)
        self.assertIsNone(self.bank.edit)
        self.assertFalse(self.bank.armed)
        self.bank.step((), 31., 33., Timeline(), 0.)
        self.bank.step(self.jason, 30.5, 35.125, Timeline(), 0., focused=True)
        self.assertFalse(self.bank.armed)
        self.bank.step(self.jason, 30., 35.25, Timeline(), 0., focused=True)
        self.assertIn('radio', self.bank.armed)
        self.assertIsNone(self.bank.clock)

    def lock_edit(self):
        self.document['edits'][0].update(duration=35, cues={'zh-Hans': [
            [0, 1.65, 'One', '一', ''], [2, 3.2, 'Two', '二', ''],
            [3.5, 7, 'Three', '三', ''], [7.5, 9, 'Four', '四', '']]})
        self.bank = MissionLyrics(self.cfg, 'zh-Hans', self.document)
        first = self.feed(self.exclusive, 11.4, ref_start=10)
        self.assertEqual(song_snapshot(*first, 0, 11.4)['current_index'], -1)
        self.assertFalse(self.bank.clock.stable)
        self.feed(self.shared, 11.9, ref_start=10)
        self.assertTrue(self.bank.clock.stable)

    def test_projection_can_start_on_line_two_and_never_replays_or_fills_gaps(self):
        self.lock_edit()
        view = self.feed((), 12.25)
        self.assertEqual([song_snapshot(*view, 0, t)['current_index']
                          for t in (12.25, 13.3, 13.6, 16.5)], [1, -1, 2, 2])
        self.feed((), 14.5)
        self.assertIsNotNone(self.feed((), 16.5))  # beyond the old 3.5 s hold
        self.assertIsNone(self.feed((), 17.6))  # a prediction cannot renew itself
        self.assertEqual(self.bank.clock.confirmed, 11.9)

    def test_projection_stops_on_reset_silence_or_different_confirmed_music(self):
        self.lock_edit()
        self.bank.reset_capture()
        self.assertIsNone(self.feed((), 12.))
        self.lock_edit()
        self.bank.step((), 10., 12., Timeline(), 0., np.zeros(self.cfg.rate))
        self.assertIsNone(self.feed((), 12.5))
        self.lock_edit()
        self.assertIsNone(self.feed((), 12.25, song_start=12.))
        self.assertIsNone(self.feed((), 12.75))

    def test_fresh_clock_change_discards_the_old_prediction(self):
        self.lock_edit()
        view = self.feed(self.exclusive, 13.4, ref_start=12)
        self.assertAlmostEqual(view[2].stamp, 12, delta=self.hop)
        self.assertFalse(self.bank.clock.stable)
        self.assertEqual(song_snapshot(*view, 0, 13.4)['current_index'], -1)

    def test_weak_support_needs_a_confirmed_clock_and_cannot_retime_it(self):
        rng = np.random.default_rng(42)
        track = rng.normal(size=10 * 5000)
        probe = SongProbe(encode(track, 5000))
        sample = bandlimited(track[10000:21000], 5000)
        self.assertTrue(probe.supports(sample, 32., 30.))
        self.assertFalse(probe.supports(sample, 32., 30.05))
        self.assertFalse(probe.supports(np.zeros_like(sample), 32., 30.))
        self.bank.follow_probes['edit'] = probe
        self.bank.step((), 30., 32., Timeline(), 0., sample)
        self.assertIsNone(self.bank.clock)

    def test_weak_music_cannot_prolong_projection_indefinitely(self):
        self.lock_edit()
        origin = self.bank.clock.origin
        self.bank.follow_probes['edit'] = SimpleNamespace(
            match=lambda *args: None, supports=lambda *args: True)
        pcm = np.ones(round(2.2 * self.cfg.rate), dtype='f')
        for end in range(13, 33):
            self.bank.step((), end-2.2, end, Timeline(), 0., pcm)
            view = self.bank.presentation(Timeline(), None, [], 0., end)
            if end <= 31:
                self.assertEqual(view[2].stamp, origin)
        self.assertIsNone(view)
        self.assertEqual(self.bank.clock.confirmed, 11.9)

    def test_shared_track_cannot_run_across_a_long_break_or_renew_from_coasting(self):
        self.scene()
        self.bank.probe_lyrics['radio'] = (self.metadata, (
            (0, 2, 'One', '一', ''), (4, 6, 'Two', '二', '')), 10.)
        self.bank.probes['radio'] = SimpleNamespace()
        self.feed((), 38., song_start=37.)
        view = self.feed((), 39.5, song_start=37.)
        self.assertEqual(view[2].expires, 41.)
        coast = Timeline('LOCKED', 'radio', 2.5, 39.5, 44.5)
        self.bank.step((), 38., 41., coast, 10.)
        self.assertEqual(self.bank.clock.confirmed, 39.5)
        self.assertIsNone(self.bank.presentation(coast, self.metadata, [], 10., 41.))
        self.assertIsNotNone(self.feed((), 42., song_start=37.))
        self.assertIsNone(self.feed((), 43., song_start=38.))

    def test_matching_edit_consumes_the_same_song_context(self):
        self.document['scenes'][0]['edit_id'] = 'edit'
        self.bank = MissionLyrics(self.cfg, 'zh-Hans', self.document)
        self.scene()
        self.assertIn('radio', self.bank.armed)
        self.assertIsNotNone(self.feed(self.exclusive, 45, ref_start=44))
        self.assertNotIn('radio', self.bank.armed)
        self.assertIsNone(self.feed((), 55, song_start=54))

    def test_scene_needs_both_aligned_phrases(self):
        self.scene(include_first=False)
        self.assertIsNone(self.feed((), 37, song_start=36))
        self.bank.reset()
        self.scene(second_shift=.5)
        self.assertIsNone(self.feed((), 37, song_start=36))

    def test_scene_waits_for_the_next_track_with_no_timeout(self):
        self.scene()
        self.bank.reset_capture()
        self.assertIsNotNone(self.feed((), 500, song_start=490.5))
        # The track ends and the following ordinary occurrence stays ordinary.
        self.assertIsNone(self.feed((), 500.5, song_start=490.5))
        self.assertIsNone(self.feed((), 505, song_start=503))

    def with_exit(self):
        self.bar = fingerprints(20, 400)
        self.deck = fingerprints(178, 440)
        self.document['scenes'][0]['cancel_takes'] = [[
            dict(scene_end=5, fingerprints=self.bar),
            dict(scene_end=5, fingerprints=self.deck)]]
        self.bank = MissionLyrics(self.cfg, 'zh-Hans', self.document)
        self.scene()

    def leave(self, shift=0):
        self.feed(self.bar, 41.2, ref_start=40)
        self.feed((), 43)
        self.feed(self.deck, 45, ref_start=40+shift)

    def test_exit_cancels_only_unused_matching_song_and_survives_worker_reload(self):
        self.with_exit()
        self.bank.armed['other'] = 25
        self.bank.probe_pending['radio'] = (36., 39.)
        with TemporaryDirectory() as directory:
            self.bank.session_path = Path(directory) / 'state'
            self.bank.persist()
            self.leave()
            self.assertEqual(self.bank.armed, {'other': 25})
            self.assertNotIn('radio', self.bank.probe_pending)
            self.bank.persist()
            restored = MissionLyrics(self.cfg, 'zh-Hans', self.document)
            restored.session_path = self.bank.session_path
            restored._restore_session()
            self.bank = restored
            self.assertIsNone(self.feed((), 501, song_start=500))
            self.feed(self.guard, 511.2, ref_start=510)
            self.feed((), 513)
            self.feed(self.jason, 515, ref_start=510)
            self.assertIsNotNone(self.feed((), 518, song_start=517))

    def test_exit_requires_its_own_aligned_pair(self):
        self.with_exit()
        self.leave(.48)
        self.assertIn('radio', self.bank.armed)
        self.feed(self.guard, 51.2, ref_start=50)
        self.feed((), 53)
        self.feed(self.deck, 55, ref_start=50)
        self.assertIsNotNone(self.feed((), 71, song_start=70))

    def test_exit_does_not_cancel_playing_story(self):
        self.with_exit()
        self.assertIsNotNone(self.feed((), 39, song_start=38))
        self.leave()
        self.assertIsNotNone(self.feed((), 46, song_start=38))

    def test_shared_edit_needs_scene_and_uses_task_clock_and_text(self):
        self.document['edits'][0]['exclusive'] = []
        self.document['scenes'][0].update(edit_ids=['edit'], allow_radio=False)
        self.bank = MissionLyrics(self.cfg, 'zh-Hans', self.document)
        self.assertIsNone(self.feed(self.shared, 11.9, ref_start=10, song_start=10))
        self.scene()
        self.assertIsNone(self.feed((), 36, song_start=35.5))
        self.assertIn('radio', self.bank.armed)
        _, cues, line, _ = self.feed(self.shared, 38, ref_start=36.2)
        self.assertEqual(line.audio_id, 'mission:edit')
        self.assertEqual(cues[0][3], '剧情字幕')
        self.assertFalse(self.bank.armed)
        self.assertIsNone(self.feed(self.shared, 55, ref_start=53.2))

    def test_same_radio_recording_can_have_different_story_translation(self):
        self.document['scenes'][0]['cues'] = {'zh-Hans': self.cues}
        self.bank = MissionLyrics(self.cfg, 'zh-Hans', self.document)
        self.scene()
        self.assertEqual(self.feed((), 39, song_start=38)[1][0][3], '剧情字幕')

    def test_other_ending_supersedes_only_pending_alternative(self):
        scene = self.document['scenes'][0]
        scene['alternative_group'] = 'credits'
        self.document['scenes'].append(dict(scene, audio_id='alternate', takes=[[
            dict(scene_end=5, fingerprints=fingerprints(20, 310)),
            dict(scene_end=5, fingerprints=fingerprints(178, 330))]]))
        self.bank = MissionLyrics(self.cfg, 'zh-Hans', self.document)
        self.bank.armed.update(alternate=20, unrelated=21)
        self.scene()
        self.assertEqual(set(self.bank.armed), {'unrelated', 'radio'})

    def test_same_radio_clock_cannot_flash_between_task_sections(self):
        self.document['scenes'][0].update(audio_id='water', radio_id='radio',
                                         edit_ids=['edit'], allow_radio=False)
        self.bank = MissionLyrics(self.cfg, 'zh-Hans', self.document)
        self.feed(self.exclusive, 11.4, ref_start=10, song_start=8)
        self.feed((), 13.4, song_start=8)
        self.feed((), 15.1, song_start=8)
        self.assertIsNone(self.bank.edit)
        self.assertTrue(self.bank.shadows(Timeline('LOCKED', 'radio', 7.1, 15.1, 18), 15.2))
        self.assertFalse(self.bank.shadows(Timeline('LOCKED', 'radio', .5, 15.1, 18), 15.2))
        self.assertFalse(self.bank.shadows(Timeline('LOCKED', 'other', 7.1, 15.1, 18), 15.2))
        self.feed((), 15.5)
        self.assertIsNone(self.bank.radio_shadow)

    def test_pre_roll_only_permitted_on_a_configured_recording(self):
        self.document['scenes'][0].update(edit_ids=['edit'], allow_radio=False)
        self.document['edits'][0].update(lead_in=1., exclusive=[])
        self.bank = MissionLyrics(self.cfg, 'zh-Hans', self.document)
        self.scene()
        self.assertIsNone(self.feed(self.shared, 35.3, ref_start=33.6))
        self.assertIsNotNone(self.feed(self.shared, 36.3, ref_start=34.6))

    def test_momentary_loss_and_capture_restart_do_not_drop_a_playing_scene(self):
        self.scene()
        self.assertIsNotNone(self.feed((), 41, song_start=36))
        self.assertIsNone(self.feed((), 42))
        self.assertIsNotNone(self.feed((), 43, song_start=36, revision=2))
        self.bank.reset_capture()
        self.assertIsNone(self.feed((), 399))
        self.assertIsNotNone(self.feed((), 400, song_start=392.5, revision=1))

    def test_scoped_signature_aligns_a_masked_recording_and_rejects_noise(self):
        rng = np.random.default_rng(41283)
        rate = 5000
        track = rng.standard_normal(12 * rate)
        clip = track[3 * rate:5 * rate] * .35 + rng.standard_normal(2 * rate) * .75
        probe = SongProbe(encode(track, rate))
        aligned = probe.match(bandlimited(clip, rate), 63., 25.)
        self.assertAlmostEqual(aligned, 60., delta=.005)
        self.assertIsNone(probe.match(bandlimited(rng.standard_normal(2 * rate), rate), 63., 25.))

    def test_full_session_reset_clears_armed_and_active_scenes(self):
        self.scene()
        self.bank.reset()
        self.assertIsNone(self.feed((), 39, song_start=38))
        self.bank.reset()
        self.scene()
        self.assertIsNotNone(self.feed((), 39, song_start=38))
        self.bank.reset()
        self.assertIsNone(self.feed((), 40, song_start=38))

    def test_verified_in_song_cut_keeps_story_subtitles_without_rearming(self):
        self.scene()
        self.assertIsNotNone(self.feed((), 45, song_start=37))
        self.bank._follow_scene(Timeline('LOCKED','radio',5,46,50),10,46,verified_probe=True)
        self.assertEqual(self.bank.scene.position, 5)
        self.bank._follow_scene(Timeline('LOCKED','radio',1,47,50),10,47,verified_probe=True)
        self.assertEqual(self.bank.scene.position, 5)  # ignore a repeated-motif probe outlier
        self.bank._follow_scene(Timeline('LOCKED','radio',1,47,50),10,47)
        self.assertIsNone(self.bank.scene)  # ordinary recognizer confirmed a new occurrence

    def test_restarting_the_worker_in_the_same_app_retains_one_shot_state(self):
        with TemporaryDirectory() as directory:
            manifest = Path(directory) / 'bank.json'
            store = Path(directory) / 'app-session.json'
            manifest.write_text(json.dumps(self.document), 'utf-8')
            self.bank = MissionLyrics.load(manifest, self.cfg, 'zh-Hans', store)
            self.scene()
            self.bank.persist()
            self.bank = MissionLyrics.load(manifest, self.cfg, 'zh-Hant', store)
            self.assertIsNotNone(self.feed((), 105, song_start=100))
            self.bank.persist()
            self.bank = MissionLyrics.load(manifest, self.cfg, 'zh-Hans', store)
            self.assertIsNotNone(self.feed((), 107, song_start=100))
            self.assertIsNone(self.feed((), 111, song_start=100))
            self.bank.persist()
            self.bank = MissionLyrics.load(manifest, self.cfg, 'zh-Hant', store)
            self.assertIsNone(self.feed((), 115, song_start=113))


class MissionSchedulerTests(unittest.TestCase):
    def test_focus_cannot_shift_or_displace_a_normal_window(self):
        resource = SimpleNamespace(id='music', config=Config(warmup=1.))
        with patch('threading.Thread.start'):
            ch = Channel(resource)
        def submit(t):
            ch.submit(AudioWindow(np.ones(16000), 16000, t))
        submit(1.)
        ch.pending = None
        submit(1.125)
        self.assertIsNone(ch.pending)
        ch.mission_waiting = True
        submit(1.25)
        self.assertTrue(ch.focus_pending)
        self.assertEqual(ch.last_submitted, 1.)
        submit(1.5)
        submit(1.625)
        self.assertEqual(ch.pending[1].end, 1.5)
        self.assertFalse(ch.focus_pending)
        self.assertEqual(ch.replaced_windows, 0)
        ch.reset()
        self.assertFalse(ch.mission_waiting)
        self.assertIsNone(ch.last_focus)

    def test_extra_capture_cursor_never_reads_a_future_block(self):
        stream = worker._Stream(Config(warmup=1.))
        stream.audio_protocol = worker.AUDIO_PROTOCOL_VERSION
        extra = []
        channel = SimpleNamespace(mission_waiting=True, submit_focus=lambda w: extra.append(w.end))
        with patch.object(worker, '_clock_us') as clock:
            for i in range(16):
                clock.return_value = 10_000_000 + i*125_000
                stream._receive_audio(1, clock.return_value, np.ones(stream.rate//8))
        cursor = 0
        normal = []
        for i in range(8, 17):
            now = 10_000_000 + i*125_000
            block = stream.window(now, cursor)
            if block:
                normal.append(block[1]/1e6)
                cursor = block[2]
            else:
                stream.submit_focus([channel], now-1, cursor)
                self.assertNotIn(now/1e6, extra)
                stream.submit_focus([channel], now, cursor)
                stream.submit_focus([channel], now, cursor)
        self.assertEqual(normal, [11., 11.5, 12.])
        self.assertEqual(extra, [11.125, 11.25, 11.375, 11.625, 11.75, 11.875])


if __name__ == '__main__':
    unittest.main()
