"""Packed NPC storage must preserve SQLite order, hot hashes, ranges and evidence."""
from dataclasses import asdict
from pathlib import Path
import gc
import json
import sqlite3
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
import hashlib

import numpy as np

from gamesub.config import Config
from gamesub.fingerprint import Library
from gamesub.npc_native import open_npc_library


def packed_index(db,cfg):
    rows=db.execute('SELECT h,n,t FROM fp ORDER BY h,n,t').fetchall()
    size=max((h for h,n,t in rows),default=0)+1
    counts=np.bincount([h for h,n,t in rows],minlength=size).astype(np.uint32)
    offsets=np.r_[0,np.cumsum(counts,dtype=np.uint64)]
    bits=max(1,max((t for h,n,t in rows),default=0).bit_length())
    packed=np.asarray([(n<<bits)|t for h,n,t in rows],np.uint32)
    return SimpleNamespace(counts=counts,offsets=offsets,packed=packed,frame_bits=bits,
                           cap=cfg.max_postings,meta={'full_postings':True},track_postings=None)


class NpcPackedTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.root=Path(self.temp.name)
        self.cfg=Config(max_postings=24);self.path=self.root/'source.sqlite'
        self.base=Library(self.path,self.cfg)
        with self.base.db:
            self.base.db.executemany('INSERT INTO tracks VALUES(?,?,?,?,?)',
                [(n,str(n),str(n),28.,'{}')for n in (1,2,8,35485)])
            rng=np.random.default_rng(61205)
            rows={(h,int(n),int(t))for h in range(60)for n,t in zip(
                rng.choice([1,2,8,35485],size=h%33),rng.integers(0,973,size=h%33))}
            self.base.db.executemany('INSERT INTO fp VALUES(?,?,?)',sorted(rows))
        self.base.close();self.base=Library(self.path,self.cfg,readonly=True)
        self.index=packed_index(self.base.db,self.cfg)
        self.meta=self.root/'metadata.sqlite'
        out=sqlite3.connect(self.meta)
        self.base.db.backup(out);out.execute('DROP TABLE fp');out.commit();out.close()
        self.native=None

    def tearDown(self):
        if self.native is not None:self.native.close()
        self.native=self.index=None;self.base.close();gc.collect();self.temp.cleanup()

    def open(self,index=None):
        self.native=open_npc_library(self.meta,self.cfg,index=index or self.index)
        if self.native is None or type(self.native).__name__!='NativeNpcLibrary':
            # Without the native backend, opening falls back to the Python
            # compact matcher, which cannot observe packed-storage faults.
            if self.native is not None:self.native.close();self.native=None
            self.skipTest('Build the native NPC backend')
        return self.native

    def test_metadata_without_fp_uses_cpp_packed_lookup_and_identical_votes(self):
        lib=self.open();self.assertEqual(type(lib).__name__,'NativeNpcLibrary')
        self.assertEqual(lib.db.execute("SELECT count(*)FROM sqlite_schema WHERE name='fp'").fetchone()[0],0)
        rng=np.random.default_rng(231205)
        for _ in range(20):
            query={int(h):set(map(int,rng.integers(-4,160,size=5)))for h in rng.permutation(65)}
            a,b=self.base._votes(query);x,y=lib._votes(query)
            self.assertEqual(list(a),list(x));self.assertEqual(b.most_common(),list(y.most_common()))
            for key in a:self.assertEqual(a.get(key),x.get(key))
            for ids in ([1],[8,2,1],[35485,1,35485],[],[-1,10000000]):
                a=self.base.scoped_votes(query,ids);x=lib.scoped_votes(query,ids)
                self.assertEqual(list(a),list(x))
                for key in a:self.assertEqual(a.get(key),x.get(key))

    def test_directed_times_and_fresh_support_do_not_need_sql_fp(self):
        lib=self.open();query={h:{0,20,80,100}for h in range(60)}
        for n in (1,35485,99,-1):
            for h in (0,20,30,59,999,-1):
                for first,last in ((0,972),(-10,0),(64,200),(972,1000),(973,2000),(20,19)):
                    self.assertEqual(self.base.scoped_times(h,n,first,last),lib.scoped_times(h,n,first,last))
            for center in (-15,0,100,950):
                self.assertEqual(self.base.scoped_support(query,n,center,1.1),lib.scoped_support(query,n,center,1.1))

    def test_bad_directory_is_rejected_and_owned_results_survive_close(self):
        from gamesub.native_compat import NativeCompatError
        index=self.index;index.offsets=index.offsets.copy();index.offsets[3]+=1
        with self.assertRaises(NativeCompatError):self.open(index)
        self.index=packed_index(self.base.db,self.cfg);lib=self.open()
        votes,scores=lib._votes({h:{0,10,40}for h in range(60)})
        keys=list(votes);ranking=list(scores.most_common());lib.close();self.native=None
        self.assertEqual(list(votes),keys);self.assertEqual(list(scores.most_common()),ranking)

    def test_real_file_integer_widths_are_supported(self):
        self.index.counts=self.index.counts.astype(np.uint16)
        self.index.offsets=self.index.offsets.astype(np.uint32)
        lib=self.open();query={h:{0,15,80}for h in range(60)}
        a,b=self.base._votes(query);x,y=lib._votes(query)
        self.assertEqual(list(a),list(x));self.assertEqual(b.most_common(),list(y.most_common()))
        for key in a:self.assertEqual(a.get(key),x.get(key))

    def write_disk_index(self):
        from gamesub.compact_postings import build
        folder=self.root/'building'
        meta=build(self.path,folder,self.cfg,hashlib.sha256(self.path.read_bytes()).hexdigest(),full_postings=True)
        with sqlite3.connect(self.meta)as db:
            db.execute("INSERT INTO meta VALUES('npc_postings','npc.postings.index.json')")
        meta.update(binding='metadata_sha256',metadata_bytes=self.meta.stat().st_size,
                    metadata_sha256=hashlib.sha256(self.meta.read_bytes()).hexdigest())
        for name in ('counts.npy','offsets.npy','packed.npy'):
            (folder/name).replace(self.root/('npc.postings.'+name))
        (self.root/'npc.postings.index.json').write_text(json.dumps(meta))

    def test_existing_manifest_auto_detects_metadata_and_preserves_cpp_backend(self):
        from gamesub import npc_native
        if npc_native._backend() is None:self.skipTest('Build the native NPC backend')
        from gamesub.resources import Resource,load_resources
        self.write_disk_index()
        path=self.root/'resources.json';path.write_text(json.dumps(dict(version=1,resources=[dict(
            id='npc',backend='landmark',database=str(self.meta),config=asdict(self.cfg))])))
        resource,=load_resources(path)
        self.assertEqual(resource.backend,'compact')
        self.assertEqual(resource.index,(self.root/'npc.postings.index.json').resolve())
        self.native=resource.open()
        self.assertEqual(type(self.native).__name__,'NativeNpcLibrary')
        self.assertIsNotNone(self.native.index)
        self.native.close();self.native=None;gc.collect()
        # An orphan sidecar next to an unconverted database must not change it.
        self.native=Resource('npc',self.path,self.cfg).open()
        self.assertIsNone(self.native.index)

    def test_no_dll_can_read_the_same_compact_data_with_the_original_python_matcher(self):
        from gamesub import npc_native
        self.write_disk_index()
        with patch.object(npc_native,'_backend',return_value=None):
            self.native=open_npc_library(self.meta,self.cfg)
        self.assertEqual(type(self.native).__name__,'CompactLibrary')
        self.assertEqual(self.native.scoped_times(20,1,0,972),self.base.scoped_times(20,1,0,972))

    def test_release_staging_copies_the_declared_index_from_an_old_manifest(self):
        from stage_gamesub_resources import stage_resources
        from gamesub.resources import load_resources
        self.write_disk_index()
        path=self.root/'resources.json';path.write_text(json.dumps(dict(version=1,resources=[dict(
            id='npc',backend='landmark',database=str(self.meta),config=asdict(self.cfg))])))
        manifest,count=stage_resources(path,self.root/'release')
        self.assertEqual(count,5)
        resource,=load_resources(manifest)
        self.assertEqual(resource.backend,'compact')
        self.native=resource.open()
        self.assertIsNotNone(self.native.index)
        self.assertEqual(self.native.scoped_times(20,1,0,972),self.base.scoped_times(20,1,0,972))

    def test_actual_evidence_and_reference_rescue_equal_original_without_reverse_index(self):
        from tests.test_stereo_resources import reference
        self.base.close();writable=Library(self.path,self.cfg)
        y=reference(491,self.cfg.rate)
        with writable.db:
            writable.db.execute('DELETE FROM fp')
            writable.db.executemany('INSERT OR IGNORE INTO fp VALUES(?,?,?)',
                [(int(h),1,int(t))for t,h in writable.hashes(y)])
        writable.close();self.base=Library(self.path,self.cfg,readonly=True)
        self.write_disk_index();self.native=open_npc_library(self.meta,self.cfg)
        self.assertIsNone(self.native.track_postings)
        matches=rescues=0
        for start in (0.,.13,1.,2.):
            q=y[round(start*self.cfg.rate):round((start+2.35)*self.cfg.rate)]
            for expected in (None,('1',start+2.35),('2',start+2.35)):
                a=self.base.evidence(q,100.,expected,.5);b=self.native.evidence(q,100.,expected,.5)
                self.assertEqual(asdict(a),asdict(b));matches+=a.discovery is not None
            center=round(start*self.cfg.rate/256)
            a=self.base._verify_position(1,q,center);b=self.native._verify_position(1,q,center)
            self.assertEqual(a,b);rescues+=a is not None
        self.assertGreater(matches,0);self.assertGreater(rescues,0)


if __name__=='__main__':unittest.main()
