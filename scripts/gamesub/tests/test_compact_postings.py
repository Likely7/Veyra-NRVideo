"""The data optimization must preserve SQL rows and the exact fanout boundary."""
import gc
import hashlib
import json
import os
from pathlib import Path
import shutil
import sqlite3
from tempfile import TemporaryDirectory
import unittest
import numpy as np

from gamesub.compact_postings import CompactLibrary, CompactPostings, build, grouped_votes
from gamesub.config import Config
from gamesub.fingerprint import Library


class CompactPostingsTest(unittest.TestCase):
    def test_vote_sorting_matches_independent_sql_loop_on_ties_and_offsets(self):
        from types import SimpleNamespace
        rng = np.random.default_rng(20261205)
        for _ in range(24):
            postings = {h: np.unique(np.column_stack((rng.integers(1, 9, 30),
                rng.integers(0, 300, 30))), axis=0).astype(np.uint32) for h in range(20)}
            query = {int(h): set(rng.integers(-5, 150, 5).tolist())
                     for h in rng.permutation(20)}
            index = SimpleNamespace(lookup=lambda h: postings[h])
            baseline = Library.__new__(Library)
            baseline._postings = lambda h: postings[h].tolist()
            votes, scores = baseline._votes(query)
            fast_votes, fast_scores = grouped_votes(query, index)
            self.assertEqual(list(fast_scores.most_common()), scores.most_common())
            for pair, hits in votes.items():
                self.assertEqual(fast_votes.get(pair), hits)
            for pair in scores:
                self.assertEqual(fast_scores[pair], scores[pair])

    def test_revision_binding_survives_copy_timestamps_and_rejects_wrong_revision(self):
        cfg=Config(max_postings=3)
        with TemporaryDirectory() as td:
            path,out=Path(td)/'source.sqlite',Path(td)/'compact'
            lib=Library(path,cfg)
            with lib.db:
                lib.db.execute('insert into fp values(11,1,9)')
                lib.db.executemany('insert into meta values(?,?)',[
                    ('resource_id','test'),('audio_revision','audio-v1'),('postings_revision','postings-v1')])
            lib.close()
            meta=build(path,out,cfg,hashlib.sha256(path.read_bytes()).hexdigest())
            meta.update(binding='resource_revision',resource_id='test',audio_revision='audio-v1',postings_revision='postings-v1')
            (out/'index.json').write_text(json.dumps(meta))
            relocated=Path(td)/'copied.sqlite';shutil.copyfile(path,relocated);os.utime(relocated,ns=(1,2))
            self.assertEqual(CompactPostings(out,relocated,cfg).lookup(11).tolist(),[[1,9]])
            with sqlite3.connect(relocated) as db:
                db.execute("update meta set value='postings-v2' where key='postings_revision'")
            db.close()  # sqlite3 connections are not closed by the with-block; explicit close releases the file lock
            with self.assertRaises(ValueError):CompactPostings(out,relocated,cfg)
            gc.collect()  # release mmap/file handles before temp cleanup on Windows

    def test_full_reference_rows_and_portable_metadata_only_database(self):
        cfg = Config(max_postings=3)
        with TemporaryDirectory() as td:
            path, out = Path(td)/'source.sqlite', Path(td)/'compact'
            lib = Library(path, cfg)
            lib.db.executemany('INSERT INTO tracks VALUES(?,?,?,?,?)',
                               [(n,str(n),str(n),30.,'{}') for n in range(1,5)])
            lib.db.executemany('INSERT INTO fp VALUES(?,?,?)',
                [(11,2,3),(11,1,9),(12,1,0),(12,2,0),(12,3,0),
                 (13,1,1),(13,2,2),(13,3,3),(13,4,4)])
            lib.db.commit()
            meta = build(path, out, cfg, hashlib.sha256(path.read_bytes()).hexdigest(), full_postings=True)
            metadata = Path(td)/'metadata.sqlite'
            db = sqlite3.connect(metadata)
            lib.db.backup(db)
            db.execute('DROP TABLE fp');db.commit();db.execute('VACUUM');db.close()
            meta.update(binding='metadata_sha256',metadata_bytes=metadata.stat().st_size,
                        metadata_sha256=hashlib.sha256(metadata.read_bytes()).hexdigest())
            (out/'index.json').write_text(json.dumps(meta))
            relocated = Path(td)/'relocated.sqlite'
            shutil.copyfile(metadata,relocated)
            index = CompactPostings(out,relocated,cfg)
            self.assertEqual(index.packed.size,9)
            self.assertEqual(index.counts.dtype.name,'uint16')
            self.assertEqual(index.offsets.dtype.name,'uint32')
            self.assertEqual(len(index.lookup(13)),0)
            for n in range(1,5):
                for a,b in [(-5,100),(0,2),(3,9),(100,200)]:
                    expected=lib.db.execute('SELECT t,h FROM fp WHERE n=? AND t BETWEEN ? AND ?', (n,a,b)).fetchall()
                    self.assertEqual(index.reference_rows(n,a,b).tolist(),[list(v) for v in expected])
            compact=CompactLibrary(relocated,cfg,index)
            self.assertEqual(compact.by_id,lib.by_id if lib.by_id else {str(n):n for n in range(1,5)})
            self.assertEqual(compact.an.__class__,lib.an.__class__)
            compact.close();lib.close()
            with sqlite3.connect(relocated) as db:
                db.execute("UPDATE tracks SET title='changed' WHERE n=1")
            db.close()  # sqlite3 connections are not closed by the with-block; explicit close releases the file lock
            with self.assertRaises(ValueError):
                CompactPostings(out,relocated,cfg)
            del index, compact
            gc.collect()  # release mmap/file handles before temp cleanup on Windows

    def test_popular_boundary_order_and_wrong_configuration(self):
        cfg = Config(max_postings=3)
        with TemporaryDirectory() as td:
            path, out = Path(td)/'source.sqlite', Path(td)/'compact'
            lib = Library(path, cfg)
            lib.db.executemany('INSERT INTO fp VALUES(?,?,?)',
                [(11, 2, 3), (11, 1, 9), (12, 1, 0), (12, 2, 0), (12, 3, 0),
                 (13, 1, 1), (13, 2, 2), (13, 3, 3), (13, 4, 4)])
            lib.db.commit()
            lib.db.close()
            original = path.read_bytes()
            meta = build(path, out, cfg, hashlib.sha256(original).hexdigest())
            index = CompactPostings(out, path, cfg)
            self.assertEqual(index.lookup(11).tolist(), [[1, 9], [2, 3]])
            self.assertEqual(index.lookup(12).tolist(), [[1, 0], [2, 0], [3, 0]])
            self.assertEqual(len(index.lookup(13)), 0)
            self.assertEqual(len(index.lookup(14)), 0)
            self.assertEqual(meta['lookup_differences'], 0)
            self.assertEqual(path.read_bytes(), original)
            sql = Library(path, cfg, readonly=True)
            try:
                # Include negative offsets, several query times per hash, and
                # tied score peaks. Compare with the independent original loop.
                query = {11: {-2, 0, 1, 9}, 12: {1, 4}, 13: {0}, 99: {1}}
                votes, scores = sql._votes(query)
                fast_votes, fast_scores = grouped_votes(query, index)
                self.assertEqual(list(fast_scores.most_common()), scores.most_common())
                for k, hits in votes.items():
                    self.assertEqual(fast_votes.get(k), hits)
                for k in scores:
                    self.assertEqual(fast_scores[k], scores[k])
                self.assertEqual(fast_scores[999, -999], 0)
            finally:
                sql.db.close()
            with self.assertRaises(ValueError):
                CompactPostings(out, path, Config(max_postings=4))
            del index
            gc.collect()  # release mmap/file handles before temp cleanup on Windows


if __name__ == '__main__':
    unittest.main()
