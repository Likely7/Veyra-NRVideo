"""Song timing must keep advancing through brief acoustic dropouts."""
from types import SimpleNamespace
import threading
import unittest
import numpy as np
from gamesub.config import Config
from gamesub.fingerprint import Evidence, Match
from gamesub.live import Display, Engine

class Library:
    cfg = Config(window=6, warmup=2.35)
    tracks = {1: ('song-a', 'Song A', 180), 2: ('song-b', 'Song B', 180)}
    by_id = {'song-a': 1, 'song-b': 2}
    db = None
    def __init__(self):
        self.next = Evidence()
        self.db = SimpleNamespace(execute=lambda *a: SimpleNamespace(fetchone=lambda: ('{"categories":["music"],"title":"Song"}',)))
    def evidence(self, *args): return self.next
    def cues(self, audio_id):
        return [(i, i+.85, f'Line {i}', f'翻译{i}', '') for i in range(180)]
    def close(self): pass

def hit(now, pos, audio_id='song-a'):
    return Evidence(discovery=Match(audio_id, pos, now, .95, 31, 1, .55), can_switch=True)

class MusicContinuityTest(unittest.TestCase):
    def setUp(self):
        self.lib, self.display = Library(), Display()
        self.engine = Engine(self.lib, self.display, song_channel=True)
    def step(self, now, evidence=None, silent=False):
        self.lib.next = evidence or Evidence()
        self.engine.step(np.zeros(66150, np.float32) if silent else np.ones(66150, np.float32)*.1, now)
    def lock(self):
        self.step(2, hit(2, 10)); self.step(2.5, hit(2.5, 10.5))
        self.assertEqual(self.display.line.audio_id, 'song-a')
    def test_no_flash_between_half_second_queries(self):
        self.lock()
        self.assertIsNotNone(self.display.snapshot(2.99)['music'])
    def test_four_second_miss_keeps_timed_lyrics(self):
        self.lock()
        for now in np.arange(3, 6.01, .5):
            self.step(float(now))
            song = self.display.snapshot(float(now)+.1)['music']
            self.assertIsNotNone(song, f'blank at {now}')
            self.assertEqual(song['current_index'], int(8+now))
        self.step(6.5, Evidence(continuation=Match('song-a',14.5,6.5,.7,6,0,.1)))
        self.assertEqual(self.display.line.audio_id, 'song-a')
    def test_gap_between_cues_keeps_player_context(self):
        self.lock()
        song=self.display.snapshot(2.9)['music']
        self.assertEqual(song['current_index'],-1)
        self.assertEqual([c['index'] for c in song['cues']],[10,11,12])
        # A pre-positioned row must keep its identity when singing resumes.
        resumed=self.display.snapshot(3.0)['music']
        self.assertEqual(resumed['current_index'],11)
        self.assertEqual(song['cues'],resumed['cues'])

    def test_interlude_skips_blank_rows_without_changing_cue_ids(self):
        self.lock()
        self.display.cues=[(10.,10.5,'First','第一句',''),(10.5,10.9,'',' ',''),
                           (12.,12.3,'Next','下一句',''),(12.4,12.5,'','',''),
                           (14.,14.5,'Later','再下一句','')]
        for now,index in ((2.4,0),(2.5,-1),(3.95,-1),(4.,2),(4.3,-1)):
            with self.subTest(now=now):
                song=self.display.snapshot(now)['music']
                self.assertEqual(song['current_index'],index)
                expected=[0,2] if now<2.5 else [2,4] if now>=4.3 else [0,2,4]
                self.assertEqual([r['index'] for r in song['cues']],expected)

    def test_lyrics_have_dim_context_during_intro_break_and_outro(self):
        self.lock()
        self.display.cues = [(10.75,10.85,'Before the host','主持人开口前',''),
                             (11.,11.1,'','',''),
                             (13.,13.8,'After the host','主持人说完后','')]
        original=self.display.snapshot(2.8)['music']
        self.assertEqual(original['current_index'],0)
        for now, expected in ((2.6,[0]),(3.5,[0,2]),(6.3,[2])):
            with self.subTest(now=now):
                song=self.display.snapshot(now)['music']
                self.assertEqual(song['audio_id'],'song-a')
                self.assertEqual(song['current_index'],-1)
                self.assertEqual([c['index'] for c in song['cues']],expected)
        resumed=self.display.snapshot(5.2)['music']
        self.assertEqual(resumed['current_index'],2)
        self.assertEqual(resumed['valid_until_us'],original['valid_until_us'])
    def test_one_challenger_does_not_flash_and_confirmed_switch_wins(self):
        self.lock(); self.step(3,hit(3,50,'song-b'))
        self.assertEqual(self.display.snapshot(3.05)['music']['audio_id'],'song-a')
        self.step(3.5,hit(3.5,50.5,'song-b'))
        self.assertEqual(self.display.snapshot(3.55)['music']['audio_id'],'song-b')
    def test_silence_grace_and_stop(self):
        self.lock(); self.step(3,silent=True)
        self.assertIsNotNone(self.display.snapshot(3.1)['music'])
        for now in (3.5,4,4.5): self.step(now,silent=True)
        self.assertIsNone(self.display.snapshot(4.6)['music'])
    def test_expiry_and_reset_are_bounded(self):
        self.lock(); self.step(7.5)
        self.assertIsNone(self.display.snapshot(7.5)['music'])
        self.engine.reset()
        self.assertIsNone(self.display.snapshot(13.1)['music'])
    def test_five_second_tolerance_is_measured_from_fresh_evidence(self):
        self.lock()
        expires = self.display.line.expires
        self.assertAlmostEqual(expires, 2.5 + 5. - .55)
        self.step(expires - .01)
        self.assertIsNotNone(self.display.snapshot(expires - .001)['music'])
        self.step(expires)
        self.assertIsNone(self.display.snapshot(expires)['music'])
        self.assertIsNone(self.engine.tracker.expected(7.51))
    def test_music_resource_can_start_after_one_second(self):
        from pathlib import Path
        from gamesub.resources import Resource
        resource = Resource('music', Path('unused'), self.lib.cfg)
        self.assertEqual(resource.config.warmup, 1.0)
        self.assertEqual(resource.config.interval, self.lib.cfg.interval)
        self.assertEqual(resource.config.min_votes, self.lib.cfg.min_votes)
        self.assertEqual(resource.config.margin, self.lib.cfg.margin)
        self.assertEqual(resource.config.confirm, self.lib.cfg.confirm)
        self.assertEqual(resource.config.signature(), self.lib.cfg.signature())
        radio = Resource('radio', Path('unused'), self.lib.cfg)
        self.assertEqual(radio.config.warmup, 2.35)
    def test_first_second_can_start_confirmation_without_increasing_query_rate(self):
        from pathlib import Path
        from gamesub.resources import Resource
        from gamesub.multi import AudioWindow, Channel
        cfg = Resource('music', Path('unused'), self.lib.cfg).config
        self.lib.cfg = cfg
        self.lib.evidence = lambda y, now, *args: hit(now, 10 + now)
        resource = SimpleNamespace(id='music', config=cfg, open=lambda: self.lib)
        channel = Channel(resource)
        try:
            self.assertTrue(channel.ready.wait(2))
            self.assertEqual(channel.error, '')
            def submit(now):
                samples = np.full(round(now * cfg.rate), .1, np.float32)
                channel.submit(AudioWindow(samples, cfg.rate, now))
            submit(1.)
            with channel.cv:
                self.assertTrue(channel.cv.wait_for(lambda: channel.processed_windows == 1, timeout=2))
            self.assertIsNone(channel.music(1., 0.))  # One observation cannot lock.
            submit(1.25)
            self.assertEqual(channel.last_submitted, 1.)  # Keep the shipped 0.5 s cadence.
            submit(1.5)
            with channel.cv:
                self.assertTrue(channel.cv.wait_for(lambda: channel.processed_windows == 2, timeout=2))
            self.assertEqual(channel.music(1.5, 0.)['audio_id'], 'song-a')
        finally:
            channel.close()
    def test_short_song_queries_keep_full_window_fallback(self):
        calls = []
        def evidence(y, *args):
            calls.append(len(y))
            return self.lib.next
        self.lib.evidence = evidence
        self.step(2, hit(2,10))
        self.assertEqual(calls, [round(self.lib.cfg.rate * 1.5)])
        calls.clear()
        self.step(2.5)
        self.assertEqual(calls, [round(self.lib.cfg.rate * 1.5), 66150])
    def test_song_deadline_does_not_clear_at_every_cue_end(self):
        self.lock()
        song=self.display.snapshot(2.6)['music']
        self.assertGreater(song['valid_until_us'], 6_000_000)

class MusicRadioCoexistenceTest(unittest.TestCase):
    def test_radio_voice_keeps_music_timeline_and_both_channels(self):
        from gamesub.multi import MultiEngine
        from gamesub.tracker import Timeline
        music=SimpleNamespace(resource=SimpleNamespace(id='music', priority=15), cv=threading.Condition(), published=Display())
        radio=SimpleNamespace(resource=SimpleNamespace(id='radio', priority=10), cv=threading.Condition(), published=Display())
        for channel in (music,radio):
            channel.error='';channel.processed_windows=channel.replaced_windows=0
        music.published.line=Timeline('LOCKED','song-a',10.5,2.5,12,Match('song-a',10.5,2.5,.95,31,1,.1))
        music.published.music=dict(title='Song A',artist='Artist',instrumental=False)
        music.published.duration=180
        music.published.cues=Library().cues('song-a')
        music.caption=lambda *args,**kwargs:None
        music.music=lambda now,offset,**kwargs:music.published.snapshot(now,**kwargs)['music']
        radio.music=lambda *args,**kwargs:None
        def caption(now,offset,**kwargs):
            return dict(audio_id='programme',source_kind='radio',channel='radio',priority=10,
                        source_text='Host speaking over music.',translated_text='主持人在背景音乐上说话。',
                        capture_timestamp=3.,valid_until_us=4_000_000) if now<4 else None
        radio.caption=caption
        engine=MultiEngine([]);engine.channels=[music,radio]
        radio.published.source_kind='radio'
        radio.published.line=Timeline('LOCKED','programme',0,3,3.8,Match('programme',0,3,.9,40,0,.1))
        snapshot=engine.snapshot(3.1)
        self.assertEqual(snapshot['music']['audio_id'],'song-a')
        self.assertEqual(snapshot['captions'][0]['audio_id'],'programme')
        self.assertEqual(snapshot['music']['current_index'],11)
        radio.published=Display()
        resumed=engine.snapshot(4.2)
        self.assertEqual(resumed['captions'],[])
        self.assertEqual(resumed['music']['audio_id'],'song-a')
        self.assertEqual(resumed['music']['current_index'],12)

    def test_dialogue_channel_cannot_publish_song_state(self):
        from gamesub.multi import MultiEngine
        radio=SimpleNamespace(resource=SimpleNamespace(id='radio',priority=10),cv=threading.Condition(),
                              published=Display(),caption=lambda *_,**kwargs:None,
                              music=lambda *_,**kwargs:{'audio_id':'programme'},error='',
                              processed_windows=0,replaced_windows=0)
        engine=MultiEngine([]);engine.channels=[radio]
        self.assertIsNone(engine.snapshot(10.)['music'])

class BroadcastSpeechContinuityTest(unittest.TestCase):
    def setUp(self):
        self.lib, self.display = Library(), Display()
        self.lib.db = SimpleNamespace(execute=lambda *a: SimpleNamespace(fetchone=lambda: ('{"categories":["podcast"]}',)))
        self.lib.cues = lambda _: [(19.,20.6,'First sentence','',''),(20.8,22.,'Next sentence','','')]
        self.engine = Engine(self.lib, self.display, speech_channel=True)
        self.pcm = np.full(20000, .1, np.float32)
        for now in (9.5,10.):
            self.step(now,Evidence(discovery=Match('song-a',now+10,now,.95,31,0,.1)))
        self.assertEqual(self.display.snapshot(10.)['source_text'],'First sentence')

    def step(self, now, evidence=None, silent=False):
        self.lib.next = evidence or Evidence()
        self.engine.step(np.zeros_like(self.pcm) if silent else self.pcm,now)

    def test_next_cue_runs_on_the_verified_clock_during_one_missed_window(self):
        revision = self.engine.tracker.revision
        self.step(10.5)
        self.assertEqual(self.display.snapshot(10.81)['source_text'],'Next sentence')
        self.assertEqual(self.engine.tracker.revision,revision)
        self.assertEqual(self.display.snapshot(11.4)['source_text'],'')

    def test_silence_keeps_the_anchor_but_requires_fresh_audio_for_new_cues(self):
        revision = self.engine.tracker.revision
        self.step(10.5,silent=True)
        self.assertEqual(self.display.snapshot(10.81)['source_text'],'')
        self.assertEqual(self.engine.tracker.expected(11.),('song-a',21.))
        self.step(11.,Evidence(continuation=Match('song-a',21.,11.,.95,31,0,.1)))
        self.assertEqual(self.display.snapshot(11.)['source_text'],'Next sentence')
        self.assertEqual(self.engine.tracker.revision,revision)
        self.step(13.5,silent=True)
        self.assertIsNone(self.engine.tracker.expected(13.5))
        self.assertEqual(self.display.snapshot(13.5)['source_text'],'')

if __name__=='__main__': unittest.main()
