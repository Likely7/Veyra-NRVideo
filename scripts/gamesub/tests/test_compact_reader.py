"""Read both packed index formats using synthetic, content-free fixtures."""
from contextlib import closing
import hashlib
import json
import os
from pathlib import Path
import shutil
import sqlite3
from tempfile import TemporaryDirectory
import unittest

import numpy as np

from gamesub.compact_postings import HASHES, CompactPostings, build
from gamesub.config import Config
from gamesub.fingerprint import Library
from gamesub.resources import load_resources


class CompactReaderTest(unittest.TestCase):
    def test_song_index_loads_after_copy_and_preserves_reference_only_hashes(self):
        cfg = Config(max_postings=3)
        with TemporaryDirectory() as td:
            root = Path(td)
            original = root/'original.sqlite'
            source = Library(original, cfg)
            with source.db:
                source.db.execute("INSERT INTO tracks VALUES(1,'fixture','Test track',30,'{}')")
                source.db.execute('DROP TABLE fp')
            source.close()
            library = root/'tracks.sqlite'
            shutil.copyfile(original, library)
            postings = root/'postings'
            postings.mkdir()
            counts = np.zeros(HASHES, np.uint16)
            counts[11], counts[13] = 1, 4
            offsets = np.zeros(HASHES+1, np.uint32)
            np.cumsum(counts, dtype=np.uint32, out=offsets[1:])
            np.save(postings/'counts.npy', counts)
            np.save(postings/'offsets.npy', offsets)
            np.save(postings/'packed.npy', np.array([25, 17, 18, 19, 20], np.uint32))
            meta = dict(signature=cfg.signature(), cap=cfg.max_postings, storage='packed32', frame_bits=4,
                        full_postings=True, query_analyzer='stock', binding='metadata_sha256',
                        metadata_bytes=original.stat().st_size,
                        metadata_sha256=hashlib.sha256(original.read_bytes()).hexdigest())
            (postings/'index.json').write_text(json.dumps(meta))
            manifest = root/'resources.json'
            manifest.write_text(json.dumps(dict(version=1, resources=[dict(id='music', backend='compact',
                database=library.name, index=postings.name, config=dict(max_postings=3))])))
            resource = load_resources(manifest)[0]
            reader = resource.open()
            try:
                self.assertEqual(reader.by_id, {'fixture': 1})
                self.assertEqual(reader._postings(11), [[1, 9]])
                self.assertEqual(reader._postings(13), [])
                self.assertEqual(reader.index.reference_rows(1, 2, 9).tolist(),
                                 [[9, 11], [2, 13], [3, 13], [4, 13]])
                self.assertFalse(reader.db.execute("SELECT 1 FROM sqlite_master WHERE name='fp'").fetchone())
            finally:
                reader.close()
            del reader
            with closing(sqlite3.connect(library)) as db, db:
                db.execute("UPDATE tracks SET title='Bad source' WHERE n=1")
            with self.assertRaisesRegex(ValueError, 'metadata checksum differs'):
                resource.open()

    def test_legacy_index_still_reads_and_checks_source_mtime(self):
        cfg = Config(max_postings=3)
        with TemporaryDirectory() as td:
            root = Path(td)
            library, postings = root/'source.sqlite', root/'legacy'
            source = Library(library, cfg)
            with source.db:
                source.db.executemany('INSERT INTO fp VALUES(?,?,?)', [(11, 2, 3), (11, 1, 9)])
            source.close()
            build(library, postings, cfg, hashlib.sha256(library.read_bytes()).hexdigest())
            index = CompactPostings(postings, library, cfg)
            self.assertEqual(index.lookup(11).tolist(), [[1, 9], [2, 3]])
            stat = library.stat()
            os.utime(library, ns=(stat.st_atime_ns, stat.st_mtime_ns + 2_000_000_000))
            with self.assertRaisesRegex(ValueError, 'differ from the library'):
                CompactPostings(postings, library, cfg)
            del index
