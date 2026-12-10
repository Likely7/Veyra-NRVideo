"""NPC native calculation must preserve the existing library's evidence."""
from collections import defaultdict
import ctypes
from dataclasses import asdict
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import numpy as np

from gamesub.config import Config
from gamesub.fingerprint import Library
from gamesub.resources import Resource


class NpcNativeBufferTests(unittest.TestCase):
    def test_variable_native_result_lengths_do_not_grow_the_ctypes_type_cache(self):
        from gamesub.npc_native import _array

        values = np.arange(8192, dtype=np.int64)
        pointer = values.ctypes.data_as(ctypes.POINTER(ctypes.c_int64))
        def array_pointer_types():
            return {key for key in ctypes._pointer_type_cache
                    if isinstance(key, type) and issubclass(key, ctypes.Array)}
        before = array_pointer_types()
        for rows in range(301, 601):
            view = _array(pointer, rows, 2)
            self.assertEqual(view.shape, (rows, 2))
            self.assertEqual(int(view[-1, -1]), rows*2-1)
            self.assertTrue(np.shares_memory(view, values))
        self.assertEqual(len(array_pointer_types() - before), 0)


class NpcNativeTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.path = Path(self.temp.name)/'路人.sqlite'
        self.cfg = Config(max_postings=24)
        self.base = Library(self.path, self.cfg)
        with self.base.db:
            self.base.db.executemany('INSERT INTO tracks VALUES(?,?,?,?,?)',
                [(n, str(n), str(n), 18., '{}') for n in range(1, 9)])
            rng = np.random.default_rng(1205)
            rows = {(h, int(n), int(t)) for h in range(75)
                    for n,t in zip(rng.integers(1,9,size=h%33), rng.integers(0,400,size=h%33))}
            self.base.db.executemany('INSERT INTO fp VALUES(?,?,?)', sorted(rows))
        self.base.close()
        self.base = Library(self.path, self.cfg, readonly=True)
        self.native = None

    def tearDown(self):
        if self.native is not None:self.native.close()
        self.base.close()
        self.temp.cleanup()

    def open_native(self):
        from gamesub.npc_native import open_npc_library
        self.native = open_npc_library(self.path,self.cfg)
        if self.native is None:self.skipTest('Build the NPC native backend for equivalence checks')
        return self.native

    def test_resource_selects_native_npc_calculation_by_default(self):
        # This catches a built DLL that is packaged but never used by NPC.
        from gamesub.npc_native import _backend
        if _backend() is None:self.skipTest('Build NPC native backend')
        self.native = Resource('npc', self.path, self.cfg).open()
        self.assertEqual(type(self.native).__name__, 'NativeNpcLibrary')

    def compare_votes(self, query, tracks=None):
        a,b = ((self.base._votes(query),self.native._votes(query)) if tracks is None else
               (self.base.scoped_votes(query,tracks),self.native.scoped_votes(query,tracks)))
        av,bv = (a[0],b[0]) if tracks is None else (a,b)
        self.assertEqual(list(av),list(bv))
        for key in av:self.assertEqual(av.get(key),bv.get(key))
        self.assertIsNone(bv.get((999,999)))
        if tracks is None:
            self.assertEqual(a[1].most_common(),list(b[1].most_common()))
            for key in a[1]:self.assertEqual(a[1][key],b[1][key])
            self.assertEqual(b[1][999,999],0)

    def test_randomized_votes_ties_scoped_caps_and_missing_hashes(self):
        self.open_native()
        rng=np.random.default_rng(81205)
        for i in range(25):
            query={int(h):set(map(int,rng.integers(-4,140,size=5))) for h in rng.permutation(80)}
            query[-1]={0};query[10000000]={1}
            self.compare_votes(query)
            self.compare_votes(query,[1,2,5])
        self.compare_votes({});self.compare_votes({},[])
        self.compare_votes({31:{0}},[1])  # globally hot may be eligible in one scene

    def test_reference_ranges_and_fresh_support_equal_sqlite(self):
        self.open_native()
        query={h:{0,10,40,80,100} for h in range(75)}
        for n in (1,3,8,99):
            for first,last in ((0,400),(80,110),(-10,0),(20,19)):
                for h in (0,17,31,74):
                    self.assertEqual(self.base.scoped_times(h,n,first,last),
                                     self.native.scoped_times(h,n,first,last))
            for center in (-20,0,50):
                self.assertEqual(self.base.scoped_support(query,n,center,1.2),
                                 self.native.scoped_support(query,n,center,1.2))

    def test_hashes_are_identical_to_original_for_stereo_views_and_signals(self):
        self.open_native()
        rng=np.random.default_rng(823)
        from gamesub.fingerprint import audio_views
        t=np.arange(round(2.35*self.cfg.rate))/self.cfg.rate
        signals=[np.zeros(2000,'float32'),rng.normal(0,.1,len(t)).astype('float32'),
                 (.2*np.sin(2*np.pi*(400*t+250*t*t))).astype('float32')]
        signals += [y for _,y in audio_views(np.column_stack((signals[1],signals[2])))]
        for density in (self.cfg.density,self.cfg.overlap_density):
            from gamesub.police_fingerprint import fast_analyzer
            from gamesub.vendor.landmark import Analyzer
            a,b=Analyzer(density),fast_analyzer(density)
            for y in signals:
                np.testing.assert_array_equal(self.base._hashes(y,a),self.native._hashes(y,b))

    def test_results_own_their_memory_across_queries_and_library_close(self):
        lib=self.open_native()
        query={h:{0,10,40,80} for h in range(75)}
        votes,scores=lib._votes(query)
        expected={k:votes.get(k) for k in votes}
        order=list(scores.most_common())
        for _ in range(5):lib._votes({2:{1}})
        lib.close();self.native=None
        self.assertEqual({k:votes.get(k) for k in votes},expected)
        self.assertEqual(list(scores.most_common()),order)

    def test_iterators_keep_temporary_native_results_alive(self):
        self.open_native()
        import gc
        query={h:{0,10,40,80} for h in range(75)}
        votes,scores=self.base._votes(query)
        keys=iter(self.native._votes(query)[0])
        ranking=self.native._votes(query)[1].most_common()
        gc.collect()
        self.assertEqual(list(keys),list(votes))
        self.assertEqual(list(ranking),scores.most_common())

    def test_missing_native_feature_keeps_original_library(self):
        from gamesub import npc_native
        with patch.object(npc_native,'_backend',return_value=None):
            self.native=Resource('npc',self.path,self.cfg).open()
            self.assertEqual(type(self.native),Library)

    def test_actual_evidence_with_offsets_and_competing_recordings(self):
        self.base.close()
        writable=Library(self.path,self.cfg)
        rng=np.random.default_rng(15)
        y=rng.normal(0,.12,round(5*self.cfg.rate)).astype('float32')
        # Put actual extracted hashes in the existing SQLite schema.
        with writable.db:
            writable.db.execute('DELETE FROM fp')
            writable.db.executemany('INSERT OR IGNORE INTO fp VALUES(?,?,?)',
                                    [(int(h),1,int(t)) for t,h in writable.hashes(y)])
        writable.close();self.base=Library(self.path,self.cfg,readonly=True)
        self.open_native()
        for start in (0.,.13,1.,2.):
            q=y[round(start*self.cfg.rate):round((start+2.35)*self.cfg.rate)]
            for expected in (None,('1',start+2.35),('2',start+2.35)):
                self.assertEqual(asdict(self.base.evidence(q,100.,expected,.5)),
                                 asdict(self.native.evidence(q,100.,expected,.5)))


if __name__=='__main__':unittest.main()
