"""Cross-checks of full-length, positioned music entry and ambiguity; no game resources needed."""
import json
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest

import numpy as np
import soundfile as sf

from gamesub.config import Config
from gamesub.fingerprint import Library
from gamesub.live import Display
from gamesub.multi import AudioWindow
from gamesub.broadcast_stream import BroadcastFront, BroadcastStreamEngine, catalog_digest, lead, verify_landmarks
from gamesub.stream_native import StreamIndexBuilder, _library_path, StreamNativeError

SR=11025

def audio(seed, frames):
    rng=np.random.default_rng(seed)
    x=np.zeros(frames*256,dtype='f')
    for start in range(0,len(x),7*256):
        t=np.arange(min(12*256,len(x)-start))/SR
        x[start:start+len(t)] += (.15*np.hanning(len(t))*sum(
            np.sin(2*np.pi*f*t) for f in rng.choice(np.arange(200,4100,37),4,replace=False))).astype('f')
    return x

class MusicStreamTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try: _library_path()
        except StreamNativeError: raise unittest.SkipTest('stream native DLL is not built')
        cls.dir=tempfile.TemporaryDirectory()
        base=Path(cls.dir.name); cls.path=base/'music.gs'
        cls.lib=Library(base/'music.sqlite',Config(window=6.,warmup=1.,interval=.5))
        chorus=audio(19,160)
        cls.x=np.concatenate((audio(1,110),chorus,audio(2,160),chorus,audio(3,180),audio(9,160)))
        sf.write(base/'song.wav',cls.x,SR,subtype='FLOAT')
        cls.lib.add(base/'song.wav','song',info={'categories':['music'],'title':'Test song'})
        cls.lib.db.execute("insert into meta values('audio_revision','v1')")
        cls.lib.db.execute("insert into cue values(1,0,30,'lyric','歌词','')")
        cls.lib.db.commit()
        with StreamIndexBuilder(cls.path) as builder:
            builder.add_track('music','song',cls.x); builder.finish()
        cls.binding=cls.path.with_suffix('.gs.bindings.json')
        cls.binding.write_text(json.dumps({'music':'v1','_coverage':{'kind':'full'},
                                          '_music':{'catalog_sha256':catalog_digest(cls.lib.tracks)}}))
    @classmethod
    def tearDownClass(cls):
        cls.lib.close(); cls.dir.cleanup()

    def test_repeated_chorus_keeps_two_positions_competing(self):
        with self.index() as eng:
            for end in range(12,47,6):  # both choruses have exactly the same PCM
                self.feed(eng,430,end)
                self.assertIsNone(eng.d.snapshot(end*256/SR)['music'])
            rows=eng.front.sessions['mid'].query()['music']
            self.assertGreaterEqual(len(rows),2)
            self.assertEqual(rows[0]['audio_id'],rows[1]['audio_id'])
            self.assertGreater(abs(rows[0]['position_seconds']-rows[1]['position_seconds']),5)
            self.assertIsNone(lead(rows,eng.lib.cfg))
    def test_mid_song_returns_lyrics_at_correct_offset_and_reset_clears_votes(self):
        with self.index() as eng:
            for end in range(18,94,9):
                self.feed(eng,601,end)
            song=eng.d.snapshot(end*256/SR)['music']
            self.assertIsNotNone(song); self.assertEqual(song['audio_id'],'song')
            self.assertAlmostEqual(song['position_seconds'],(601+end)*256/SR,delta=.09)
            self.assertEqual(song['cues'][0]['translation'],'歌词')
            self.assertGreaterEqual(eng.stream_accepts,2)
            eng.reset()
            self.assertIsNone(eng.d.snapshot(5)['music'])
            eng.front.epoch+=1
            self.feed(eng,601,3)
            self.assertFalse(eng.tracker.expected(3*256/SR))
    def test_fresh_confirmation_requires_audio_since_previous_observation(self):
        samples=self.x[600*256:660*256]; end=60*256/SR
        self.assertIsNotNone(verify_landmarks(self.lib,samples,('song',660*256/SR),end,None))
        self.assertIsNone(verify_landmarks(self.lib,samples,('song',660*256/SR),end,end-.001))
    def test_one_native_seed_does_not_interrupt_two_legacy_observations(self):
        from unittest.mock import patch
        from gamesub.fingerprint import Evidence,Match
        with self.index() as eng:
            def obs(samples,end,expected,elapsed):
                return Evidence(discovery=Match('song',4+end,end,.9,22,1,.03))
            def front(w):
                hit=dict(audio_id='song',position_seconds=4+w.end,distinct_hashes=27,fresh_ends=4,
                         support_span_seconds=.6,latest_support_age=.03)
                return (1,w.samples,{'mid':{'music':[hit] if w.end==1.25 else []}},0.)
            with patch.object(self.lib,'evidence',side_effect=obs), patch.object(eng.front,'read',side_effect=front), \
                 patch('gamesub.broadcast_stream.verify_landmarks',return_value=.03):
                for t in [1.,1.25,1.5]:
                    eng.step_window(AudioWindow(np.ones(round(t*SR),np.float32)*.2,SR,t))
            self.assertEqual(eng.stream_accepts,1)
            self.assertEqual(eng.legacy_steps,2)
            self.assertEqual(eng.d.line.state,'LOCKED')
            self.assertAlmostEqual(eng.d.line.pos,5.5)
    def test_plausible_embedded_clip_needs_independent_global_agreement(self):
        from unittest.mock import patch
        from gamesub.fingerprint import Evidence
        with self.index() as eng:
            def shared(w):
                r=dict(audio_id='song',position_seconds=4+w.end,distinct_hashes=30,
                       fresh_ends=3,support_span_seconds=.5,latest_support_age=.03)
                return (1,w.samples,{'mid':{'music':[r]}},0.)
            with patch.object(self.lib,'evidence',return_value=Evidence(ambiguous=True)), \
                 patch.object(eng.front,'read',side_effect=shared), \
                 patch('gamesub.broadcast_stream.verify_landmarks',return_value=.03):
                for t in [.5,.75,1.]:
                    eng.step_window(AudioWindow(np.ones(round(t*SR),np.float32)*.25,SR,t))
            self.assertEqual(eng.stream_accepts,3)
            self.assertIsNone(eng.d.snapshot(1.)['music'])
    def test_stereo_is_mixed_before_legacy_and_global_agreement_checks(self):
        from unittest.mock import patch
        from gamesub.fingerprint import Evidence
        with self.index() as eng:
            seen=[]
            def original(samples,end,expected,elapsed):
                seen.append((end,samples.copy()))
                return Evidence(ambiguous=True)
            def shared(w):
                r=dict(audio_id='song',position_seconds=4+w.end,distinct_hashes=30,
                       fresh_ends=3,support_span_seconds=.5,latest_support_age=.03)
                return (1,w.samples.mean(axis=1),{'mid':{'music':[r]}},0.)
            with patch.object(self.lib,'evidence',side_effect=original), \
                 patch.object(eng.front,'read',side_effect=shared), \
                 patch('gamesub.broadcast_stream.verify_landmarks',return_value=.03):
                for t in [.5,.75,1.]:
                    x=np.column_stack((np.full(round(t*SR),.2,np.float32),
                                       np.full(round(t*SR),.4,np.float32)))
                    eng.step_window(AudioWindow(x,SR,t,3))
            self.assertGreaterEqual(eng.stream_accepts,2)
            self.assertTrue(seen)  # global guard and fallback both ran
            for _,samples in seen:
                self.assertEqual(samples.ndim,1)
                np.testing.assert_allclose(samples,.3,atol=1e-7)
            self.assertIsNone(eng.d.snapshot(1.)['music'])

    def test_front_extracts_one_actual_mix_for_stereo_and_surround(self):
        for channels,mask in [(2,3),(6,63)]:
            with self.subTest(channels=channels), self.index() as eng:
                rng=np.random.default_rng(340+channels)
                pcm=rng.normal(0,.1,(SR,channels)).astype('float32')
                # Surround speaker bits: FL,FR,FC,LFE,BL,BR. LFE/rears do
                # not enter the existing voice-oriented mid downmix.
                expected=(pcm.mean(axis=1) if channels==2 else
                          .1875*pcm[:,0]+.1875*pcm[:,1]+.625*pcm[:,2])
                for end in [.5,.75,1.]:
                    w=AudioWindow(pcm[:round(end*SR)],SR,end,mask)
                    w.sample_end=round(end*SR)
                    eng.front.read(w)
                self.assertEqual(set(eng.front.sessions),{'mid'})
                self.assertEqual(eng.front.views_processed,3)
                self.assertEqual(eng.front.history.ndim,1)
                np.testing.assert_allclose(eng.front.history,expected,atol=2e-8)

    def test_slow_worker_keeps_original_windows_and_phase(self):
        import threading
        from gamesub.multi import Channel
        opening=threading.Event()
        def suspended_open():
            opening.wait(3)
            raise RuntimeError('end suspended test worker')
        res=SimpleNamespace(id='music',config=self.lib.cfg,open=suspended_open)
        c=Channel(res,broadcast=BroadcastFront(self.path))
        def submit(t):
            w=AudioWindow(np.zeros(round(t*SR),np.float32),SR,t)
            c.submit(w)
        try:
            for n in range(4,11): submit(n/8)
            self.assertEqual(c.pending[1].end,1.)  # 1.25 must not evict the ordinary 1.0s job
            with c.cv: c.pending=None; c.tracking_broadcast=True
            submit(1.375)
            self.assertIsNone(c.pending)
            submit(1.5); submit(1.75)
            self.assertEqual(c.pending[1].end,1.5)
            submit(2.)
            self.assertEqual(c.pending[1].end,2.)
        finally:
            c.close(wait=False);opening.set();c.thread.join(3)
    def test_invalid_broadcast_index_preserves_existing_channel(self):
        from gamesub.multi import Channel
        from contextlib import closing
        resource=SimpleNamespace(id='music',config=self.lib.cfg,
            open=lambda:Library(Path(self.dir.name)/'music.sqlite',self.lib.cfg,readonly=True))
        with closing(Channel(resource,broadcast=BroadcastFront(Path(self.dir.name)/'missing.gs'))) as c:
            self.assertTrue(c.ready.wait(5))
            self.assertFalse(c.error)
            self.assertIsNone(c.broadcast)
            self.assertIn('stream_error',c.stream_stats)
            self.assertEqual((c.interval,c.warmup),(self.lib.cfg.interval,self.lib.cfg.warmup))
    def test_one_front_serves_song_and_radio_without_pooling_positions(self):
        import importlib.util
        from contextlib import ExitStack, closing
        script=Path(__file__).resolve().parents[1]/'merge_broadcast_indices.py'
        spec=importlib.util.spec_from_file_location('merger',script)
        mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod)
        with tempfile.TemporaryDirectory() as folder, ExitStack() as stack:
            folder=Path(folder); radio=stack.enter_context(closing(Library(folder/'radio.db',self.lib.cfg)))
            voice=audio(298,300)
            sf.write(folder/'voice.wav',voice,SR,subtype='FLOAT')
            radio.add(folder/'voice.wav','dj',info={'categories':['banter']})
            radio.db.execute("insert into meta values('audio_revision','r1')")
            radio.db.execute("insert into cue values(1,0,60,'intro','口播','DJ')")
            radio.db.commit()
            single=folder/'radio.gs'
            with StreamIndexBuilder(single) as builder:
                builder.add_track('radio','dj',voice);builder.finish()
            Path(str(single)+'.bindings.json').write_text(json.dumps({'radio':'r1','_coverage':{'kind':'full'},
                    '_radio':{'catalog_sha256':catalog_digest(radio.tracks)}}))
            combined=folder/'all.gs';mod.merge(self.path,single,combined)
            front=BroadcastFront(combined)
            music=stack.enter_context(closing(BroadcastStreamEngine(self.lib,Display(),front,'music')))
            dj=stack.enter_context(closing(BroadcastStreamEngine(radio,Display(),front,'radio')))
            # Source positions deliberately differ; both resources use the same mid mix.
            pcm=np.column_stack((self.x[605*256:705*256],voice[140*256:240*256]))
            ticks=0; searching_ticks=0
            for end in range(21,100,10):
                w=AudioWindow(pcm[:end*256],SR,end*256/SR)
                w.sample_end=end*256
                searching_ticks+=int(any(e.tracker.expected(w.end) is None for e in (music,dj)))
                music.step_window(w);dj.step_window(w);ticks+=1
            self.assertLess(searching_ticks,ticks)  # locked channels stop asking for new proposals
            self.assertEqual(front.windows_processed,searching_ticks)
            self.assertEqual(front.views_processed,searching_ticks)
            self.assertEqual(music.d.line.audio_id,'song');self.assertEqual(dj.d.line.audio_id,'dj')
            self.assertAlmostEqual(dj.d.line.pos,(140+end)*256/SR,delta=.09)
            self.assertEqual(dj.d.snapshot(end*256/SR)['translated_text'],'口播')
            self.assertAlmostEqual(music.d.line.pos,(605+end)*256/SR,delta=.09)
            self.assertIsNone(dj.d.snapshot(end*256/SR)['music'])
    def index(self):
        from contextlib import closing
        return closing(BroadcastStreamEngine(self.lib,Display(),BroadcastFront(self.path),'music'))
    def feed(self,eng,start,frames):
        samples=self.x[start*256:(start+frames)*256]
        window=AudioWindow(samples,SR,len(samples)/SR)
        window.sample_end=len(samples)
        eng.step_window(window)
