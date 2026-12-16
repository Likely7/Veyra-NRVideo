import json
from contextlib import closing
from pathlib import Path
from tempfile import TemporaryDirectory
import sqlite3
import threading
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import numpy as np
import soundfile as sf
from scipy.signal import chirp

from gamesub.config import Config
from gamesub.fingerprint import Library, Match
from gamesub.multi import AudioWindow, MultiEngine
from gamesub.resources import Resource, load_resources
from gamesub.tracker import Timeline
from gamesub import veyra_worker as worker
from scripts.split_resource_pack import split


def eventually(predicate, timeout=5):
    limit=time.monotonic()+timeout
    while time.monotonic()<limit:
        if predicate():return
        threading.Event().wait(.005)
    raise AssertionError('condition timed out')


def make_library(root, aid='clip'):
    cfg=Config()
    t=np.arange(11025*5)/11025
    rng=np.random.default_rng(17)
    y=(.25*chirp(t,220,t[-1],2600)+.08*rng.normal(size=len(t))).astype('float32')
    wav=root/(aid+'.wav');sf.write(wav,y,11025,subtype='FLOAT')
    db=root/(aid+'.sqlite');lib=Library(db,cfg)
    lib.add(wav,aid)
    with lib.db:lib.db.execute('INSERT INTO cue VALUES(?,?,?,?,?,?)',(lib.by_id[aid],0,5,'hello','你好',None))
    lib.close();return db,y


class ResourceTests(unittest.TestCase):
    def test_split_keeps_fingerprints_and_independently_updates_subtitles(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp);db,y=make_library(root)
            split(db,root/'pack','npc','v1')
            spec=load_resources(root/'pack/resources.json')[0]
            original=Library(db,Config(),True);separate=spec.open()
            expected = original.match(y[:30000],30000/11025)
            self.assertEqual(expected,separate.match(y[:30000],30000/11025))
            self.assertEqual(original.cues('clip'),separate.cues('clip'))
            original.close();separate.close()
            fingerprints=(root/'pack/fingerprints.sqlite').read_bytes()
            with closing(sqlite3.connect(root/'pack/subtitles.zh-Hans.sqlite')) as s, s:s.execute("UPDATE subtitle_cue SET zh='更新后的字幕'")
            separate=spec.open();self.assertEqual(separate.cues('clip')[0][3],'更新后的字幕');separate.close()
            self.assertEqual(fingerprints,(root/'pack/fingerprints.sqlite').read_bytes())
            with closing(sqlite3.connect(root/'pack/subtitles.zh-Hans.sqlite')) as s, s:s.execute("UPDATE meta SET value='wrong' WHERE key='audio_revision'")
            with self.assertLogs('gamesub.resources', 'WARNING'), closing(spec.open()) as separate:
                self.assertIsNone(separate.subtitle_db)
                self.assertEqual(expected, separate.match(y[:30000],30000/11025))

    def test_configuration_rejects_duplicate_ids_and_disabled_paths_are_optional(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp);db,_=make_library(root)
            p=root/'resources.json'
            p.write_text(json.dumps(dict(version=1,resources=[dict(id='npc',database=db.name),dict(id='police',enabled=False,database='missing')])))
            self.assertEqual([s.id for s in load_resources(p)],['npc'])
            p.write_text(json.dumps(dict(version=1,resources=[dict(id='npc',database=db.name),dict(id='npc',database=db.name)])))
            with self.assertRaises(ValueError):load_resources(p)

    def test_shared_features_are_identical_and_computed_once(self):
        from gamesub.vendor.landmark import Analyzer
        y=np.random.default_rng(9).normal(size=25000).astype('float32')
        window=AudioWindow(y,11025,3)
        an=Analyzer(70)
        with patch.object(an,'find_peaks',wraps=an.find_peaks) as fn:
            a=window.hashes(y,Config(),an);b=window.hashes(y.copy(),Config(),an)
            self.assertIs(a,b);self.assertEqual(fn.call_count,1)

    def test_actual_two_library_matching_and_independent_expiry(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp);db,y=make_library(root)
            engine=MultiEngine([Resource('radio',db,Config()),Resource('npc',db,Config())])
            try:
                for ch in engine.channels:self.assertTrue(ch.ready.wait(5));self.assertEqual(ch.error,'')
                for end in [2.,2.5,3.]:
                    previous=[ch.processed_windows for ch in engine.channels]
                    engine.submit(y[max(0,round((end-2.35)*11025)):round(end*11025)],11025,100+end)
                    eventually(lambda:all(ch.processed_windows>v for ch,v in zip(engine.channels,previous)))
                snap=engine.snapshot(103.)
                self.assertEqual(snap['translated_text'],'你好') # cross-pack duplicate suppression
                self.assertEqual(len(snap['captions']),1)
                self.assertEqual(engine.snapshot(110.)['captions'],[])
                engine.reset();self.assertEqual(engine.snapshot(103.)['captions'],[])
            finally:engine.close()

    def test_slow_channel_does_not_block_fast_and_reset_discards_inflight(self):
        entered=threading.Event();release=threading.Event();closed=[]
        cfg=Config()
        def resource(rid):
            def open_lib():return SimpleNamespace(cfg=cfg,close=lambda:closed.append(rid),id=rid)
            return SimpleNamespace(id=rid,config=cfg,priority=0,open=open_lib)
        class FakeEngine:
            def __init__(self,lib,display,**kwargs):self.lib,self.display=lib,display
            def reset(self):self.display.line=Timeline()
            def step(self,y,end):
                if self.lib.id=='slow':entered.set();release.wait(4)
                d=self.display;d.duration=100;d.cues=[(0,100,'hello',self.lib.id,None)]
                d.line=Timeline('LOCKED',self.lib.id,3,end,end+.8,Match(self.lib.id,3,end,.9,20,0,0))
        with patch('gamesub.multi.Engine',FakeEngine):
            engine=MultiEngine([resource('slow'),resource('fast')])
            try:
                for ch in engine.channels:ch.ready.wait(2)
                engine.submit(np.ones(30000,'float32'),11025,100)
                self.assertTrue(entered.wait(2))
                eventually(lambda:engine.channels[1].processed_windows==1)
                self.assertEqual(engine.snapshot(100)['translated_text'],'fast')
                for end in [100.5,101,101.5]:engine.submit(np.ones(30000,'float32'),11025,end)
                self.assertGreaterEqual(engine.channels[0].replaced_windows,2)
                engine.reset();release.set()
                eventually(lambda:engine.channels[0].processed_windows==1)
                self.assertEqual(engine.snapshot(100)['captions'],[])
            finally:release.set();engine.close()

    def test_reload_restarts_only_changed_resource(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp);db,y=make_library(root)
            first=Resource('radio',db,Config());second=Resource('npc',db,Config())
            engine=MultiEngine([first,second])
            try:
                old=list(engine.channels)
                engine.reconfigure([first,Resource('npc',db,Config(),revision='2')])
                self.assertIs(engine.channels[0],old[0]);self.assertIsNot(engine.channels[1],old[1])
                self.assertTrue(old[1].closed)
            finally:engine.close()

    def test_shared_source_uses_priority_even_when_subtitle_editions_differ(self):
        engine=MultiEngine.__new__(MultiEngine)
        engine.offset=0.
        engine.police=SimpleNamespace(apply=lambda report:None,snapshot=lambda:None)
        def channel(rid,priority,aid,source,translation):
            caption=dict(channel=rid,priority=priority,audio_id=aid,source_text=source,
                         translated_text=translation,valid_until_us=101000000)
            return SimpleNamespace(resource=SimpleNamespace(id=rid,priority=priority),caption=lambda now,offset,**kwargs:caption,
                                   music=lambda now,offset,**kwargs:None,
                                   cv=threading.Condition(),published=SimpleNamespace(police_report=None),
                                   error='',processed_windows=1,replaced_windows=0)
        engine.channels=[channel('npc',20,'audio_same','Yeah.','是的。'),
                         channel('police_officers',30,'audio_same','Yeah!','对！'),
                         channel('radio',10,'audio_other','Different source.','另一条音源。')]
        result=engine.snapshot(100.)
        self.assertEqual([c['channel'] for c in result['captions']],['police_officers','radio'])
        self.assertEqual(result['translated_text'],'对！\n另一条音源。')

    def test_simultaneous_channels_have_separate_deadlines_and_failure_isolation(self):
        cfg=Config()
        def resource(rid,priority=0):
            def open_lib():
                if rid=='broken':raise ValueError('bad optional resource')
                return SimpleNamespace(cfg=cfg,close=lambda:None,id=rid)
            return SimpleNamespace(id=rid,config=cfg,priority=priority,open=open_lib)
        class FakeEngine:
            def __init__(self,lib,display,**kwargs):self.lib,self.display=lib,display
            def reset(self):self.display.line=Timeline()
            def step(self,y,end):
                duration=.2 if self.lib.id=='npc' else .6
                d=self.display;d.duration=100;d.cues=[(0,3+duration,'source '+self.lib.id,self.lib.id,None)]
                d.line=Timeline('LOCKED',self.lib.id,3,end,end+.8,Match(self.lib.id,3,end,.9,20,0,0))
        with patch('gamesub.multi.Engine',FakeEngine):
            engine=MultiEngine([resource('radio'),resource('npc',10),resource('broken')])
            try:
                for ch in engine.channels:ch.ready.wait(2)
                engine.submit(np.ones(30000,'float32'),11025,100)
                eventually(lambda:all(c.processed_windows==1 for c in engine.channels[:2]))
                s=engine.snapshot(100)
                self.assertEqual([c['channel'] for c in s['captions']],['npc','radio'])
                self.assertEqual(s['translated_text'],'npc\nradio')
                self.assertEqual(s['valid_until_us'],100200000)
                self.assertEqual(engine.snapshot(100.3)['translated_text'],'radio')
                self.assertEqual(engine.snapshot(101)['translated_text'],'')
                self.assertIn('bad optional resource',s['diagnostics']['broken']['error'])
            finally:engine.close()

    def test_combined_protocol_expiry_and_channels(self):
        cfg=Config();stream=worker._Stream(cfg);stream.epoch=1
        captions=[dict(channel='npc',capture_timestamp=1.,valid_until_us=1500000)]
        display=SimpleNamespace(snapshot=lambda now,**kwargs:dict(captions=captions,source_text='source',translated_text='中文',audio_id='npc:1',state='LOCKED',valid_until_us=1500000))
        with patch.object(worker,'_write') as output:
            stream.publish(display,1200000)
            self.assertEqual(output.call_args.kwargs['channels'],captions)
            self.assertEqual(output.call_args.kwargs['valid_until_us'],1500000)


if __name__=='__main__':unittest.main()
