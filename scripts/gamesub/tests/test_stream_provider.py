from contextlib import closing
import sqlite3
from pathlib import Path
from types import SimpleNamespace
from tempfile import TemporaryDirectory
import unittest
import numpy as np
from gamesub.config import Config
from gamesub.recognition_groups import SharedFrontend
from gamesub.stream_provider import PoliceStreamProvider


class Session:
    def __init__(self): self.n=0
    def push(self,x): self.n+=len(x)
    def query(self):return {}
    @property
    def diagnostics(self):return dict(samples_seen=self.n,libraries={})
    def close(self):pass


class Index:
    def __init__(self,ids):
        self.catalog={'police_dispatch':ids};self.sessions=[]
    def track_ids(self,name): return self.catalog[name]
    def new_session(self,**kwargs):
        s=Session();self.sessions.append(s);return s
    def close(self):pass


class StreamProviderTest(unittest.TestCase):
    def setUp(self):
        self.temp=TemporaryDirectory();self.addCleanup(self.temp.cleanup)
        path=Path(self.temp.name)/'corpus.sqlite'
        with closing(sqlite3.connect(path)) as c, c:
            c.executescript("""CREATE TABLE tracks(id TEXT UNIQUE); INSERT INTO tracks VALUES ('a'),('b');
                CREATE TABLE meta(key,value); INSERT INTO meta VALUES('audio_revision','r2');""")
        self.r=SimpleNamespace(id='police_dispatch',database=path,config=Config())
        self.bind={'police_dispatch':'r2'}
    def test_partial_catalog_is_never_a_full_replacement(self):
        provider=PoliceStreamProvider([self.r],Index(['a']),self.bind)
        self.assertEqual(provider.complete_resources,set());provider.close()
        with self.assertRaisesRegex(ValueError,'unknown tracks'):
            PoliceStreamProvider([self.r],Index(['a','z']),self.bind)
        with self.assertRaisesRegex(ValueError,'revision'):
            PoliceStreamProvider([self.r],Index(['a','b']),{'police_dispatch':'old'})
    def test_all_ids_with_prefix_only_audio_do_not_replace_full_discovery(self):
        bindings=dict(self.bind,_coverage={'kind':'prefix','sample_rate':11025,'max_samples':13781})
        provider=PoliceStreamProvider([self.r],Index(['a','b']),bindings)
        self.assertEqual(provider.complete_resources,set())
        provider.close()

    def test_hw_sample_cursor_wins_over_playout_clock_jitter(self):
        idx=Index(['a','b']);p=PoliceStreamProvider([self.r],idx,self.bind)
        self.assertEqual(p.complete_resources,{'police_dispatch'})
        f=SharedFrontend()
        samples=np.ones(16538,dtype=np.float32)
        for stop,end in [(11025,10.),(13781,10.254),(16538,10.496)]:
            w=f.window(samples[:stop],11025,end);w.sample_end=100000+stop
            p.propose('police',w,[self.r])
        self.assertEqual([s.n for s in idx.sessions],[16538])
        p.reset();p.close()
