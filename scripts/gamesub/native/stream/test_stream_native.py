"""Native frontend/index/ctypes integration: compile the DLL before running."""
import os
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'python'))
from gamesub.stream_native import StreamIndex, StreamIndexBuilder, StreamNativeError


def speech(seed, seconds=6):
    rng=np.random.default_rng(seed)
    rate=11025
    t=np.arange(round(rate*seconds))/rate
    signal=np.zeros(len(t))
    for first in np.arange(0,seconds-.18,.19):
        start=round(first*rate);size=min(len(t)-start,round(.24*rate))
        tt=np.arange(size)/rate
        f=rng.uniform(250,2900);chirp=rng.uniform(-1600,1600)
        signal[start:start+size]+=(np.sin(2*np.pi*(f*tt+chirp*tt*tt))+.35*np.sin(2*np.pi*(1.6*f*tt)))*np.hanning(size)
    return signal.astype('float32')


class StreamNativeTests(unittest.TestCase):
    def setUp(self):
        self.tmp=TemporaryDirectory();self.root=Path(self.tmp.name)
        self.a=speech(42);self.b=speech(713)
        self.path=self.root/'test.bin'
        with StreamIndexBuilder(self.path,chunk_records=17) as builder:
            builder.add_track('dispatch','a',self.a)
            builder.add_track('dispatch','silent',np.zeros(1000,'float32'))
            builder.add_track('officers','b',self.b)
            builder.finish()
        self.index=StreamIndex(self.path)

    def tearDown(self):
        self.index.close();self.tmp.cleanup()

    def test_catalog_preserves_ids_without_hashes(self):
        self.assertEqual(self.index.catalog,{'dispatch':['a','silent'],'officers':['b']})
        self.assertIs(self.index.catalog,self.index.catalog)
        self.assertEqual(self.index.library_ids,('dispatch','officers'))
        self.assertEqual(self.index.track_ids('dispatch'),['a','silent'])
        with self.assertRaises(KeyError):self.index.track_ids('missing')
        with self.assertRaises(StreamNativeError):StreamIndexBuilder(self.path)

    def test_index_schema_length_and_lifetime(self):
        for suffix,data in [('truncated',self.path.read_bytes()[:31]),
                            ('schema',b'BADMAGIC'+self.path.read_bytes()[8:]),
                            ('extra',self.path.read_bytes()+b'bad')]:
            path=self.root/suffix;path.write_bytes(data)
            with self.assertRaises(StreamNativeError):StreamIndex(path)
        # A session retains the mapped index until its own close.
        session=self.index.new_session()
        self.index.close()
        with self.assertRaises(StreamNativeError):self.index.new_session()
        session.push(self.a)
        self.assertTrue(session.query()['dispatch'])
        session.close()
        with self.assertRaises(StreamNativeError):session.query()

    def test_all_silent_index_has_complete_catalog(self):
        path=self.root/'silent.bin'
        with StreamIndexBuilder(path,chunk_records=10) as builder:
            builder.add_track('dispatch','empty',np.empty(0,'float32'))
            builder.add_track('dispatch','silence',np.zeros(5000,'float32'))
            with self.assertRaises(StreamNativeError):builder.add_track('dispatch','empty',np.empty(0,'float32'))
            builder.finish()
        with StreamIndex(path) as index,index.new_session() as session:
            self.assertEqual(index.track_ids('dispatch'),['empty','silence'])
            session.push(self.a)
            self.assertEqual(session.query(),{'dispatch':[]})
            self.assertTrue(session.complete)

    def test_reference_hits_and_chunking_are_identical(self):
        with self.index.new_session(min_votes=6,max_candidates=12) as whole, self.index.new_session(min_votes=6,max_candidates=12) as blocks:
            whole.push(self.a,start_sample=0)
            first=0
            for size in (1,511,37,4096,127,512,13,2205)*20:
                if first>=len(self.a):break
                blocks.push(self.a[first:first+size],start_sample=first);first+=min(size,len(self.a)-first)
            if first<len(self.a):blocks.push(self.a[first:],start_sample=first)
            self.assertEqual(whole.query(),blocks.query())
            candidate=whole.query()['dispatch'][0]
            self.assertEqual(candidate['audio_id'],'a')
            self.assertAlmostEqual(candidate['position_seconds'],6.,delta=256/11025+1e-9)
            self.assertGreaterEqual(candidate['support_span_seconds'],.5)
            self.assertGreaterEqual(candidate['fresh_ends'],2)
            self.assertLess(candidate['latest_support_age'],.5)
            before=whole.query();status=whole.diagnostics
            for _ in range(3):self.assertEqual(whole.query(),before)
            self.assertEqual(whole.diagnostics,status)
            whole.push(np.empty(0,'float32'))
            self.assertEqual(whole.query(),before)

    def test_non_grid_aligned_excerpt_keeps_position(self):
        first=round(1.123*11025);last=round(4.5*11025)
        with self.index.new_session(min_votes=6,max_candidates=12) as session:
            session.push(self.a[first:last])
            result=session.query()['dispatch']
            self.assertTrue(result)
            self.assertEqual(result[0]['audio_id'],'a')
            self.assertAlmostEqual(result[0]['position_seconds'],4.5,delta=2*256/11025)

    def test_negative_reset_gap_and_old_votes_expire(self):
        with self.index.new_session(min_votes=9) as session:
            session.push(np.random.default_rng(981).normal(0,.2,len(self.a)).astype('float32'))
            self.assertEqual(session.query(),{'dispatch':[],'officers':[]})
            session.reset();session.push(self.a)
            self.assertTrue(session.query()['dispatch'])
            session.push(np.zeros(3*11025,'float32'))
            self.assertEqual(session.query(),{'dispatch':[],'officers':[]})
            session.gap();self.assertEqual(session.samples_seen,0)
            self.assertEqual(session.query(),{'dispatch':[],'officers':[]})

    def test_discontinuous_and_nonfinite_input_do_not_advance(self):
        with self.index.new_session() as session:
            session.push(self.a[:1024],start_sample=0)
            with self.assertRaises(StreamNativeError):session.push(self.a[:10],start_sample=1)
            with self.assertRaises(ValueError):session.push(np.array([0,np.nan],dtype='float32'))
            self.assertEqual(session.samples_seen,1024)
            with self.assertRaises(ValueError):session.push(np.zeros((2,2),'float32'))

    def test_hot_buckets_are_separate_per_library(self):
        path=self.root/'hot.bin'
        with StreamIndexBuilder(path,chunk_records=1000) as builder:
            for i in range(7):builder.add_track('dispatch',str(i),self.a)
            builder.add_track('officers','only',self.a);builder.finish()
        with StreamIndex(path) as index,index.new_session(min_votes=6,max_postings=2) as session:
            session.push(self.a)
            self.assertEqual(session.query()['dispatch'],[])
            self.assertEqual(session.query()['officers'][0]['audio_id'],'only')
            self.assertGreater(session.diagnostics['hot_buckets_skipped'],0)

    def test_budget_failure_is_explicit_and_recovers_after_window(self):
        with self.index.new_session(vote_budget=1) as session:
            session.push(self.a)
            self.assertFalse(session.complete)
            self.assertEqual(session.query(),{'dispatch':[],'officers':[]})
            session.push(np.zeros(3*11025,'float32'))
            self.assertTrue(session.complete)


if __name__=='__main__':unittest.main()
