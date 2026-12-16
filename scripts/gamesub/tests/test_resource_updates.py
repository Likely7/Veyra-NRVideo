import hashlib
import io
import json
import os
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from zipfile import ZipFile

import numpy as np

from gamesub import resource_updates as delta
from gamesub.data_updates import data_update
from gamesub.prepare_resources import HASHES
from gamesub.update_workflow import CACHE_DIR, RECOGNITION_WORK


class RecognitionUpdateTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.base = self.make_resource('old', [0, 0, 1, 2], [7, 9])
        self.target = self.make_resource('new', [0, 0, 1, 1, 4], [8, 7, 8, 10])
        self.package = self.root/'test.zip'

    def make_resource(self, revision, offsets, packed):
        folder = self.root/revision
        data = folder/'police'
        data.mkdir(parents=True)
        np.save(data/'test.track-postings.offsets.npy', np.array(offsets, '<u4'))
        np.save(data/'test.track-postings.packed.npy', np.array(packed, '<u4'))
        (data/'test.track-postings.index.json').write_text('{}')
        counts = np.zeros(HASHES, dtype='<u4')
        inverted = [[] for _ in range(11)]
        for i, (lo, hi) in enumerate(zip(offsets, offsets[1:])):
            for key in packed[lo:hi]:
                counts[key] += 1
                inverted[key].append(i << 2)
        posting_offsets = np.zeros(HASHES+1, dtype='<u8')
        numbers = np.where(counts > 1, 0, counts)
        np.cumsum(numbers, dtype='<u8', out=posting_offsets[1:])
        np.save(data/'test.postings.counts.npy', counts)
        np.save(data/'test.postings.offsets.npy', posting_offsets)
        np.save(data/'test.postings.packed.npy',
                np.array([v for members in inverted if len(members) == 1 for v in members], '<u4'))
        (data/'test.postings.index.json').write_text(
            json.dumps(dict(binding='metadata_sha256', source_rows=len(packed), stored_rows=int(posting_offsets[-1]), cap=1, frame_bits=2)))
        for name, payload in [('tracks.sqlite', b'x'*9000+revision.encode()),
                              ('metadata.sqlite', b'unchanged'), ('config.json', b'{}'),
                              ('sub.sqlite', revision.encode()), ('shot.templates.json', b'{}'),
                              ('shot.entries.npy', b'z'*4200), ('shot.packets.bin', revision.encode())]:
            (data/name).write_bytes(payload)
        item = dict(id='police_unified', backend='police_unified', revision=revision, enabled=False, priority=11,
                    database='police/tracks.sqlite', config='police/config.json',
                    police_metadata='police/metadata.sqlite', index='police/test.postings.index.json',
                    track_index='police/test.track-postings.index.json', templates='police/shot.templates.json',
                    subtitles={'zh-Hans': 'police/sub.sqlite', 'default': 'police/sub.sqlite'})
        manifest = folder/'resources.json'
        manifest.write_bytes(delta.encode(dict(version=1, resources=[dict(id='other', foo='other-lib'), item])))
        return manifest

    def build(self):
        return delta.build(self.base, self.target, self.package, 'police_unified')

    def test_sequential_updates_replace_original_files_without_version_directories(self):
        original = self.base.read_bytes()
        plan = self.build()
        with ZipFile(self.package) as archive:
            self.assertNotIn('blocks/index/data.packed.npy', archive.namelist())
            self.assertNotIn('blocks/metadata.sqlite', archive.namelist())
        root = self.base.parent
        previous = delta.slots(json.loads(original)['resources'][1], root)
        self.assertEqual(delta.change(root, self.package)['mode'], 'patch')
        row = delta.manifest(self.base)[1]['resources'][1]
        self.assertEqual(delta.manifest(self.base)[1]['resources'][0], json.loads(original)['resources'][0])
        self.assertEqual(delta.slots(row, root), previous)
        self.assertFalse(row['enabled'])
        delta.verify_files(previous, plan['after'])
        self.assertEqual(delta.change(root, self.package)['mode'], 'current')

        third = self.make_resource('third', [0, 0, 1, 2], [9, 10])
        next_package = self.root/'third.zip'
        plan = delta.build(self.target, third, next_package, 'police_unified')
        self.assertEqual(delta.change(root, next_package)['mode'], 'patch')
        updated = delta.slots(delta.manifest(self.base)[1]['resources'][1], root)
        self.assertEqual(updated, previous)
        delta.verify_files(updated, plan['after'])
        self.assertEqual(set((root/'police').iterdir()), set(previous.values()))
        self.assertFalse((root/'.resource-versions').exists())
        self.assertEqual({p.name for p in (root/CACHE_DIR).iterdir()}, {'update-lock.sqlite'})

    def test_shared_asset_and_user_subtitles_are_not_overwritten(self):
        _, doc = delta.manifest(self.base)
        row = doc['resources'][1]
        doc['resources'][0]['database'] = row['database']
        self.base.write_bytes(delta.encode(doc))
        original = self.base.parent/row['database']
        before = original.read_bytes()
        personal = self.base.parent/'languages/ko/radio.sqlite'
        personal.parent.mkdir(parents=True)
        personal.write_bytes(b'user subtitles')
        self.build()
        self.assertEqual(delta.change(self.base.parent, self.package)['mode'], 'patch')
        _, updated = delta.manifest(self.base)
        self.assertEqual(updated['resources'][0], doc['resources'][0])
        self.assertNotEqual(updated['resources'][1]['database'], row['database'])
        self.assertEqual(original.read_bytes(), before)
        self.assertEqual(personal.read_bytes(), b'user subtitles')

    def test_interrupted_replace_recovers_before_and_after_commit(self):
        self.build()
        root = self.base.parent
        original = self.base.read_bytes()
        inventory = delta.slots(json.loads(original)['resources'][1], root)
        old = {name: path.read_bytes() for name, path in inventory.items()}
        child = """
import os, sys
from pathlib import Path
from gamesub import resource_updates as delta

root, package, event = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
replace = os.replace
def interrupt(source, dest):
    replace(source, dest)
    if ((event == 'before' and Path(source).parent.name == 'stage') or
            (event == 'after' and dest == root/'resources.json')):
        os._exit(38)
os.replace = interrupt
delta.change(root, package)
"""
        for event in ('before', 'after'):
            with self.subTest(event=event):
                proc = subprocess.run([sys.executable, '-B', '-c', child, str(root), str(self.package), event])
                self.assertEqual(proc.returncode, 38)
                work = root/CACHE_DIR/RECOGNITION_WORK
                self.assertTrue((work/'journal.json').is_file())
                from gamesub.resources import load_resources
                with self.assertRaisesRegex(ValueError, 'must be recovered'):
                    load_resources(self.base)
                result = data_update('apply-pending', 'recognition', self.base, launcher_pid=os.getpid())
                self.assertEqual(result['status'], 'recovered')
                self.assertFalse(work.exists())
                if event == 'before':
                    self.assertEqual(self.base.read_bytes(), original)
                    self.assertEqual({name: path.read_bytes() for name, path in inventory.items()}, old)
                else:
                    self.assertEqual(delta.manifest(self.base)[1]['resources'][1]['revision'], 'new')
                    self.assertEqual(delta.change(root, self.package)['mode'], 'current')

    def test_reset_audio_can_be_added_replaced_and_removed(self):
        for index, (old, new) in enumerate(((None, b'new'), (b'old', b'new'), (b'old', None))):
            with self.subTest(old=old, new=new):
                manifests = (
                    (self.make_resource(f'old-{index}', [0, 0, 1, 2], [7, 9]), old),
                    (self.make_resource(f'new-{index}', [0, 0, 1, 1, 4], [8, 7, 8, 10]), new))
                base, target = (path for path, _ in manifests)
                for manifest, data in manifests:
                    if data is not None:
                        _, doc = delta.manifest(manifest)
                        doc['resources'][1]['police_reset_audio'] = 'police/reset-audio.sqlite'
                        (manifest.parent/'police/reset-audio.sqlite').write_bytes(data)
                        manifest.write_bytes(delta.encode(doc))
                package = base.parent/'update.zip'
                delta.build(base, target, package, 'police_unified')
                self.assertEqual(delta.change(base.parent, package)['mode'], 'patch')
                _, doc = delta.manifest(base)
                active = doc['resources'][1].get('police_reset_audio')
                if new is None:
                    self.assertIsNone(active)
                else:
                    self.assertEqual((base.parent/active).read_bytes(), new)
                if new is None:
                    self.assertFalse((base.parent/'police/reset-audio.sqlite').exists())
                self.assertFalse((base.parent/CACHE_DIR/RECOGNITION_WORK).exists())

    def test_delta_rejects_a_timestamp_bound_target_but_can_leave_a_legacy_base(self):
        index = self.target.parent/'police/test.postings.index.json'
        original = index.read_bytes()
        doc = json.loads(original)
        doc.pop('binding')
        doc['source_mtime_ns'] = 1
        index.write_bytes(delta.encode(doc))
        with self.assertRaisesRegex(ValueError, 'timestamp-bound'):
            self.build()
        self.assertFalse(self.package.exists())
        index.write_bytes(original)
        index = self.base.parent/'police/test.postings.index.json'
        doc = json.loads(index.read_bytes())
        doc.pop('binding')
        doc['source_mtime_ns'] = 1
        index.write_bytes(delta.encode(doc))
        self.build()
        self.assertEqual(delta.change(self.base.parent, self.package)['mode'], 'patch')

    def test_compact_bank_without_track_index_applies_file_blocks(self):
        for manifest in (self.base, self.target):
            doc = json.loads(manifest.read_bytes())
            row = doc['resources'][1]
            row.update(id='radio', backend='compact')
            row.pop('track_index')
            row.pop('templates')
            manifest.write_bytes(delta.encode(doc))
        plan = delta.build(self.base, self.target, self.package, 'radio')
        with ZipFile(self.package) as archive:
            self.assertIn('blocks/index/data.postings.packed.npy', archive.namelist())
        self.assertEqual(delta.change(self.base.parent, self.package)['mode'], 'patch')
        _, doc = delta.manifest(self.base)
        delta.verify_files(delta.slots(doc['resources'][1], self.base.parent), plan['after'])

    def test_existing_directory_bundle_keeps_its_directory(self):
        for spec in (self.base, self.target):
            _, doc = delta.manifest(spec)
            row = doc['resources'][1]
            files = delta.slots(row, spec.parent)
            bundle = spec.parent/'police/postings'
            bundle.mkdir()
            for name in delta.POSTING_FILES:
                files[f'index/{name}'].rename(bundle/name)
            row['index'] = 'police/postings'
            spec.write_bytes(delta.encode(doc))
        plan = self.build()
        self.assertEqual(delta.change(self.base.parent, self.package)['mode'], 'patch')
        row = delta.manifest(self.base)[1]['resources'][1]
        self.assertEqual(row['index'], 'police/postings')
        delta.verify_files(delta.slots(row, self.base.parent), plan['after'])

    def test_wrong_base_and_interrupted_preparation_leave_manifest(self):
        self.build()
        root = self.base.parent
        original = self.base.read_bytes()
        (root/'prepare-needed.txt').write_text('need')
        with self.assertRaisesRegex(ValueError, 'finish preparing'):
            delta.change(root, self.package)
        (root/'prepare-ready.txt').write_text('need')
        (root/'police/tracks.sqlite').write_bytes(b'tampered')
        with self.assertRaisesRegex(ValueError, 'checksum differs'):
            delta.change(root, self.package)
        self.assertEqual(self.base.read_bytes(), original)

    def test_corrupt_rebuild_does_not_activate(self):
        # The released target is authoritative. If it was built in a different
        # posting order or a damaged download changed a row this must fail closed.
        packed = self.target.parent/'police/test.postings.packed.npy'
        np.save(packed, np.array([16, 16], dtype='<u4'))
        self.build()
        original = self.base.read_bytes()
        with self.assertRaisesRegex(ValueError, 'checksum differs: index/packed'):
            delta.change(self.base.parent, self.package)
        self.assertEqual(self.base.read_bytes(), original)
        self.assertFalse((self.base.parent/CACHE_DIR/RECOGNITION_WORK).exists())

    def test_future_recognition_catalog_check_and_install(self):
        self.build()
        payload = self.package.read_bytes()
        install = self.root/'player'
        cache = install/'.updates'
        cache.mkdir(parents=True)
        offer = cache/'offer.json'
        offer.write_text('{}')
        asset = dict(resource='police_unified', base='old', target='new', filename='test.zip',
                     sha256=hashlib.sha256(payload).hexdigest(), bytes=len(payload),
                     url='https://example.com/test.zip')
        # Both a later release and a mixed installation have other banks at
        # different revisions. Only the requested bank selects the base.
        signed = {'database': dict(resource_update_api=1, revisions={'police_unified': 'new', 'npc': 'v3'},
                                   resource_deltas=[asset], url='https://example.com/full')}
        args = dict(install_root=install, resource='police_unified')
        with patch('gamesub.update_manager.read_offer', return_value=signed), \
             patch('gamesub.update_assets.build_opener') as opener:
            state = data_update('check', 'recognition', self.base, install_root=install)
            self.assertEqual(state['api'], 1)
            self.assertEqual(state['activation'], 'player-closed')
            self.assertFalse((self.base.parent/CACHE_DIR).exists())
            opener.assert_not_called()
            self.assertEqual(state['resources']['npc']['mode'], 'full-required')
            self.assertEqual(state['resources']['npc']['full_url'], 'https://example.com/full')
            chosen = state['resources']['police_unified']['selection']
            moved = dict(asset, url='https://example.com/changed.zip')
            signed['database']['resource_deltas'] = [moved]
            with self.assertRaisesRegex(ValueError, 'choice changed'):
                data_update('install', 'recognition', self.base, expected_selection=chosen, **args)
            opener.assert_not_called()
            signed['database']['resource_deltas'] = [asset]
            opener.return_value.open.return_value = io.BytesIO(payload)
            result = data_update('install', 'recognition', self.base, expected_selection=chosen, **args)
            self.assertEqual(result['resources']['police_unified']['mode'], 'patch')
            after = data_update('check', 'recognition', self.base, **args)['resources']['police_unified']
            self.assertEqual(after['mode'], 'current')
            self.assertFalse((self.base.parent/CACHE_DIR/RECOGNITION_WORK).exists())

    def test_selected_cached_offer_uses_shared_hash_verification(self):
        self.build()
        payload = self.package.read_bytes()
        offer = self.root/'offer.json'
        offer.write_text('{}')
        asset = dict(resource='police_unified', base='old', target='new', filename='test.zip',
                     sha256='0'*64, bytes=len(payload), url='https://example.com/test.zip')
        signed = {'database': {'revisions': {'police_unified': 'new'}, 'resource_deltas': [asset]}}
        with patch('gamesub.update_manager.read_offer', return_value=signed), \
             patch('gamesub.update_assets.build_opener') as opener:
            opener.return_value.open.return_value = io.BytesIO(payload)
            original = self.base.read_bytes()
            with self.assertRaisesRegex(ValueError, 'SHA-256 mismatch'):
                delta.from_offer(self.base.parent, offer, 'police_unified')
            self.assertEqual(self.base.read_bytes(), original)
            asset['sha256'] = hashlib.sha256(payload).hexdigest()
            opener.return_value.open.return_value = io.BytesIO(payload)
            self.assertEqual(delta.from_offer(self.base.parent, offer, 'police_unified')['mode'], 'patch')

    def test_player_checks_and_queues_then_launcher_installs(self):
        self.build()
        payload = self.package.read_bytes()
        root = self.base.parent
        (root/'update-version.json').write_text('{"host":"2.3.0","plugin":1}')
        pending = root/'.updates'/'recognition-pending.json'
        asset = dict(resource='police_unified', base='old', target='new', filename='test.zip',
                     sha256=hashlib.sha256(payload).hexdigest(), bytes=len(payload),
                     url='https://example.com/test.zip')
        signed = dict(sequence=2, plugins={}, database=dict(
            resource_update_api=1, revisions={'police_unified': 'new', 'npc': 'different'},
            resource_deltas=[asset], url='https://example.com/full'))
        original = self.base.read_bytes()
        with patch('gamesub.update_manager.read_offer', return_value=signed), \
             patch('gamesub.update_manager.get', side_effect=lambda _: io.BytesIO(b'{}')), \
             patch('gamesub.update_assets.build_opener') as download:
            checked = data_update('check-online', 'recognition', self.base)
            self.assertEqual(checked['resources']['npc']['mode'], 'full-required')
            self.assertEqual(checked['resources']['npc']['full_url'], 'https://example.com/full')
            picks = [('police_unified', checked['resources']['police_unified']['selection'])]
            self.assertEqual(data_update('queue', 'recognition', self.base, picks=picks)['status'], 'queued')
            self.assertTrue(pending.is_file())
            self.assertEqual(self.base.read_bytes(), original)
            download.assert_not_called()
            signed['database']['resource_deltas'] = [dict(asset, url='https://example.com/changed.zip')]
            with self.assertRaisesRegex(ValueError, 'choice changed'):
                data_update('apply-pending', 'recognition', self.base, launcher_pid=22)
            self.assertEqual(self.base.read_bytes(), original)
            self.assertFalse(pending.exists())
            download.assert_not_called()
            signed['database']['resource_deltas'] = [asset]
            data_update('queue', 'recognition', self.base, picks=picks)
            download.return_value.open.return_value = io.BytesIO(payload)
            result = data_update('apply-pending', 'recognition', self.base, launcher_pid=22)
            self.assertEqual(result['resources']['police_unified']['mode'], 'patch')
            rows = delta.manifest(self.base)[1]['resources']
            self.assertEqual(rows[0], json.loads(original)['resources'][0])
            self.assertEqual(rows[1]['revision'], 'new')
            self.assertFalse(pending.exists())

    def test_launcher_pid_does_not_exempt_a_running_player_or_update_worker(self):
        with patch.object(delta.os, 'name', 'nt'), patch.object(delta.subprocess, 'check_output') as tasks:
            tasks.return_value = b'"Veyra.exe","22","Console"\r\n'
            delta.require_closed(launcher_pid=22)
            with self.assertRaisesRegex(ValueError, 'Close Veyra'):
                delta.require_closed()
            for image in (b'veyra_qml_ui.exe', b'veyra_update_worker.exe'):
                tasks.return_value = b'"' + image + b'","22","Console"\r\n'
                with self.assertRaisesRegex(ValueError, 'Close Veyra'):
                    delta.require_closed(launcher_pid=22)


if __name__ == '__main__':
    unittest.main()
