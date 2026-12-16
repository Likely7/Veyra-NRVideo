from contextlib import closing
from pathlib import Path
import hashlib
import json
import sqlite3
import tempfile
import unittest
from unittest.mock import patch

import numpy as np

from gamesub.compact_postings import CompactLibrary, CompactPostings, TrackPostings
from gamesub.config import Config
from gamesub.fingerprint import Library
from gamesub.resources import load_resources
from gamesub.target_fingerprint import TargetLibrary


class ExactTrackPostingsTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        cfg = self.cfg = Config(max_postings=2)
        self.db = self.root/'tracks.sqlite'
        old = self.root/'old.sqlite'
        with closing(sqlite3.connect(old)) as db, db:
            db.executescript('CREATE TABLE meta(key,value); CREATE TABLE tracks(n,id,title,duration);'
                'CREATE TABLE fp(h,n,t,PRIMARY KEY(h,n,t)) WITHOUT ROWID;')
            db.execute("INSERT INTO meta VALUES('fingerprint',?)", (cfg.signature(),))
            db.executemany('INSERT INTO tracks VALUES(?,?,?,?)', [(i, str(i), str(i), 5.) for i in (1, 3, 6)])
            # h=2 exceeds the global cap but matches the local NPC group and the
            # expected-track police rescue. h=5 has more hits in that group.
            db.executemany('INSERT INTO fp VALUES(?,?,?)',
                           [(2,1,1),(2,3,2),(2,6,3),(5,3,1),(5,3,2),(5,3,3),(9,6,3)])
            with closing(sqlite3.connect(self.db)) as small, small:
                for stmt in db.iterdump():
                    if not (stmt.startswith('CREATE TABLE fp') or stmt.startswith('INSERT INTO "fp"')):
                        small.execute(stmt)
        self.old = Library(old, cfg, readonly=True)
        self.addCleanup(self.old.close)
        digest = hashlib.sha256(self.db.read_bytes()).hexdigest()
        self.track_path = self.root/'exact.index.json'
        self.track_path.write_text(json.dumps(dict(version=1,rows=7,track_slots=7,maximum_frame=3,metadata_sha256=digest)))
        np.save(self.root/'exact.offsets.npy', np.array([0,0,1,1,5,5,5,7], '<u4'))
        np.save(self.root/'exact.packed.npy', np.array([(t<<20)|h for t,h in
                [(1,2),(1,5),(2,2),(2,5),(3,5),(3,2),(3,9)]], '<u4'))
        self.post = self.root/'hash.index.json'
        self.digest = digest

    def make_hash(self, full):
        counts = np.zeros(1<<20, '<u2')
        counts[[2,5,9]] = [3,3,1]
        offsets = np.r_[0, np.cumsum(counts if full else np.minimum(1, counts)*(counts == 1), dtype='<u4')].astype('<u4')
        pairs = [5,14,27,13,14,15,27] if full else [27]
        np.save(self.root/'hash.counts.npy', counts)
        np.save(self.root/'hash.offsets.npy', offsets)
        np.save(self.root/'hash.packed.npy', np.array(pairs,'<u4'))
        self.post.write_text(json.dumps(dict(signature=self.cfg.signature(),cap=self.cfg.max_postings,
            binding='metadata_sha256',metadata_bytes=self.db.stat().st_size,metadata_sha256=self.digest,
            source_rows=7,full_postings=full,storage='packed32',frame_bits=2,query_analyzer='stock')))

    def test_police_fallback_reads_hot_rows_without_sqlite(self):
        self.make_hash(False)
        with self.assertRaises(ValueError):
            CompactPostings(self.post, self.db, self.cfg)
        posting = CompactPostings(self.post, self.db, self.cfg, track_path=self.track_path)
        self.assertIsInstance(posting.track_postings, TrackPostings)
        lib = TargetLibrary(self.db, self.cfg, posting_index=posting)
        with closing(lib):
            self.check_hot_rows(lib)

    def check_hot_rows(self, lib):
        pcm = np.ones(7*256,np.float32)
        with patch('gamesub.overlap.verify_rows', side_effect=lambda rows,*_: sorted(map(tuple,rows))):
            self.assertEqual(lib._verify_position(3,pcm,0), self.old._verify_position(3,pcm,0))
        self.assertEqual(len(lib._postings(2)), 0)
        self.assertEqual(lib._postings(9), [[6,3]])

    def test_npc_scopes_before_apply_cap(self):
        self.make_hash(True)
        index = CompactPostings(self.post, self.db, self.cfg, track_path=self.track_path)
        lib = CompactLibrary(self.db,self.cfg,index)
        with closing(lib):
            self.check_scoped_rows(lib)

    def check_scoped_rows(self, lib):
        self.assertEqual(lib.scoped_postings(2,[1,3]), self.old.scoped_postings(2,[1,3]))
        self.assertEqual(lib.scoped_postings(5,[1,3]), self.old.scoped_postings(5,[1,3]))
        self.assertEqual(lib.scoped_times(5,3,2,3), self.old.scoped_times(5,3,2,3))
        self.assertEqual(lib.scoped_times(2,3,-2,-1), ())
        self.assertEqual(len(lib._postings(2)), 0)

    def test_manifest_reports_missing_compact_files(self):
        self.make_hash(True)
        manifest = self.root/'resources.json'
        manifest.write_text(json.dumps(dict(version=1,resources=[dict(id='npc',backend='compact',
            database=self.db.name,index=self.post.name,track_index=self.track_path.name,config=dict(max_postings=2))])))
        resource, = load_resources(manifest)
        self.assertEqual(resource.track_index, self.track_path)
        (self.root/'exact.packed.npy').unlink()
        issues = []
        self.assertEqual(load_resources(manifest, issues=issues), [])
        self.assertEqual([i['part'] for i in issues], ['track_index'])


if __name__ == '__main__':
    unittest.main()
