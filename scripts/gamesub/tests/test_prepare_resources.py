from contextlib import closing, redirect_stdout
import io
import importlib.util
import json
from pathlib import Path
import shutil
import sqlite3
import tempfile
import unittest

import numpy as np

from gamesub.prepare_resources import (
    CANDIDATE, DELTA, DISTRIBUTION, HASHES, READY, REQUEST, TRACK, prepare,
)
from stage_distribution import write_distribution
from stage_gamesub_resources import stage_resources


@unittest.skipUnless(importlib.util.find_spec('zstandard'), 'optional compact distribution dependency')
class PrepareResourcesTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        source = self.root/'source'
        source.mkdir()

        def file(name, content=b'test'):
            (source/name).write_bytes(content)
            return name

        def sql(name):
            with closing(sqlite3.connect(source/name)) as db, db:
                db.execute('CREATE TABLE example(value TEXT)')
                db.execute('INSERT INTO example VALUES (?)', ('游戏字幕',))
            return name

        # Hash 1 exceeds the query cap; n=0 and n=3 have no postings.
        file(TRACK[0], b'{}\n')
        np.save(source/TRACK[1], np.array([0,0,2,4,4,6], '<u4'))
        np.save(source/TRACK[2], np.array([1, (1<<20)|4, 1, (3<<20)|6, 1, (2<<20)|4], '<u4'))
        file(CANDIDATE[0], b'{"source_rows":6,"stored_rows":3,"cap":2,"frame_bits":2}\n')
        counts = np.zeros(HASHES, '<u4')
        counts[[1,4,6]] = [3,2,1]
        np.save(source/CANDIDATE[1], counts)
        offsets = np.zeros(HASHES+1, '<u8')
        offsets[5:7] = 2
        offsets[7:] = 3
        np.save(source/CANDIDATE[2], offsets)
        np.save(source/CANDIDATE[3], np.array([5,18,11], '<u4'))

        manifest = dict(version=1, resources=[
            dict(id='police_dispatch', backend='police_target', database=sql('tracks.sqlite'),
                 index=CANDIDATE[0], track_index=TRACK[0], templates=file('dct.templates.json'),
                 police_metadata=sql('metadata.sqlite'),
                 subtitles={'zh-Hans':sql('subtitles.sqlite')}),
        ])
        for name in ('dct.entries.npy','dct.packets.bin'):
            file(name)
        spec=source/'manifest.json'
        spec.write_text(json.dumps(manifest))
        self.full=self.root/'full'
        self.small=self.root/'small'
        stage_resources(spec,self.full)
        stage_resources(spec,self.small,compact=True)

    def test_first_launch_restores_identical_runtime_files(self):
        self.assertTrue((self.small/REQUEST).is_file())
        self.assertFalse((self.small/'resources.json').exists())
        self.assertFalse((self.small/'recognition/police/dispatch.postings.packed.npy').exists())
        self.assertFalse((self.small/'recognition/police/police-metadata.sqlite').exists())
        self.assertTrue((self.small/'languages/zh-Hans/police_dispatch.bundled.sqlite').exists())
        output = io.BytesIO()
        with io.TextIOWrapper(output, encoding='cp1252') as stdout, redirect_stdout(stdout):
            prepare(self.small)
            self.assertIn(b'Preparing offline GameSub resources...', output.getvalue())
        self.assertEqual((self.small/READY).read_bytes(),(self.small/REQUEST).read_bytes())
        for f in self.full.rglob('*'):
            if f.is_file():
                self.assertEqual(f.read_bytes(),(self.small/f.relative_to(self.full)).read_bytes(),f)
        existing=self.small/'recognition/police/dispatch.tracks.sqlite'
        stamp=existing.stat().st_mtime_ns
        prepare(self.small)
        self.assertEqual(existing.stat().st_mtime_ns,stamp)

    def test_replace_legacy_police_and_restore_unified_bytes(self):
        source = self.root/'source'
        legacy = json.loads((source/'manifest.json').read_text())
        unified = dict(legacy['resources'][0], id='police_unified', backend='police_unified')
        (source/'unified.json').write_text(json.dumps(dict(version=1, resources=[unified])))
        # The base manifest is in a different directory. Its old police files
        # no longer exist; the replacement must resolve only the new police paths.
        base = self.root/'player.json'
        base.write_text(json.dumps(dict(version=1, resources=[
            dict(id='radio', backend='landmark', database='source/tracks.sqlite'),
            dict(id='police_dispatch', backend='police_target', database='retired.sqlite')])))
        full, compact = self.root/'combined-full', self.root/'combined-compact'
        stage_resources(base, full, unified_police=source/'unified.json')
        stage_resources(base, compact, compact=True, unified_police=source/'unified.json')
        doc=json.loads((full/'resources.json').read_text())
        self.assertEqual([r['id'] for r in doc['resources']], ['radio','police_unified'])
        self.assertEqual(doc['resources'][1]['database'], 'recognition/police/unified.tracks.sqlite')
        recipe=json.loads((compact/DISTRIBUTION/'recipe.json').read_text())
        self.assertEqual(set(recipe['postings']), {'recognition/police/unified.'})
        self.assertEqual(set(recipe['sqlite']), {'recognition/police/unified.tracks.sqlite',
            'recognition/police/police-metadata.sqlite'})
        prepare(compact)
        for file in full.rglob('*'):
            if file.is_file():self.assertEqual(file.read_bytes(), (compact/file.relative_to(full)).read_bytes())

    def test_bad_download_never_activates_and_retries_with_good_data(self):
        blob=self.small/DISTRIBUTION/('recognition/police/dispatch.'+DELTA)
        original=blob.read_bytes()
        blob.write_bytes(original[:-1]+bytes([original[-1]^1]))
        with self.assertRaisesRegex(ValueError,'checksum'):
            prepare(self.small)
        self.assertFalse((self.small/READY).exists())
        self.assertFalse((self.small/'resources.json').exists())
        self.assertFalse((self.small/'recognition/police/dispatch.track-postings.packed.npy').exists())
        blob.write_bytes(original)
        shutil.copyfile(self.full/'recognition/police/police-metadata.sqlite',self.small/'recognition/police/police-metadata.sqlite')
        prepare(self.small)
        self.assertTrue((self.small/READY).is_file())

    def test_refuses_an_unrelated_existing_file(self):
        target=self.small/'recognition/police/dispatch.tracks.sqlite'
        target.write_bytes(b'other pack')
        with self.assertRaisesRegex(ValueError,'checksum'):
            prepare(self.small)
        self.assertFalse((self.small/'resources.json').exists())
        self.assertEqual(target.read_bytes(),b'other pack')


    def test_old_flat_compact_download_still_restores_at_its_original_paths(self):
        legacy = self.root/'legacy'
        (legacy/'police').mkdir(parents=True)
        old_subtitles = 'police/dispatch.subtitles.zh-Hans.sqlite'
        manifest = json.loads((self.full/'resources.json').read_text())
        row, = manifest['resources']
        for field in ('database', 'index', 'track_index', 'templates', 'police_metadata'):
            row[field] = row[field].removeprefix('recognition/')
        row['subtitles']['zh-Hans'] = old_subtitles
        sources = {Path('police')/file.name: file for file in (self.full/'recognition/police').iterdir()}
        sources[Path(old_subtitles)] = self.full/'languages/zh-Hans/police_dispatch.bundled.sqlite'
        removed = write_distribution(manifest, sources, legacy)
        for name, file in sources.items():
            if name not in removed:
                shutil.copyfile(file, legacy/name)
        prepare(legacy)
        self.assertEqual(json.loads((legacy/'resources.json').read_text()), manifest)
        for name, file in sources.items():
            self.assertEqual((legacy/name).read_bytes(), file.read_bytes(), name)


if __name__ == '__main__':
    unittest.main()
