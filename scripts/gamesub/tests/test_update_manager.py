# SPDX-License-Identifier: GPL-3.0-only
import hashlib
import io
import json
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from zipfile import ZipFile
import gamesub.update_manager as u

class UpdateTest(unittest.TestCase):
    def setUp(self):
        self.tmp = TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.cache = self.root/'.updates'
        self.cache.mkdir()
        u.write_json(self.root/'update-version.json', {'plugin': 1, 'host': '2.2.4'})
        u.write_json(self.root/'resources.json', {'resources': [{'id':'npc','revision':'old'}]})
        self.db_original = (self.root/'resources.json').read_bytes()
        body = io.BytesIO()
        with ZipFile(body, 'w') as z:
            z.writestr('GameSub/ui/Hud.qml', 'new HUD')
            z.writestr('GameSub/ui/MissionLyric.qml', 'new story display')
            z.writestr('GameSub/ui/fonts/SourceHanSans-VF.ttf.ttc', b'new font')
            z.writestr('GameSub/ui/fonts/OFL-SourceHanSans.txt', b'font license')
            z.writestr('GameSub/ui/icons/speaker-military.svg', '<svg/>')
            z.writestr('GameSub/app/gamesub/__init__.py', '# new plugin')
        self.archive = body.getvalue()
        self.plugin = {'abi':1,'revision':2,'asset':'GameSub-plugin-2.2.4-2.zip',
                       'bytes':len(self.archive),'sha256':hashlib.sha256(self.archive).hexdigest()}
        self.offer = {'sequence':2,'plugins':{'2.2.4':self.plugin},
                      'database':{'generation':2,'revisions':{'npc':'new'},'supersedes':[{'npc':'old'}]}}
        self.hud = self.root/'ui/Hud.qml'
        self.hud.parent.mkdir()
        self.hud.write_text('old HUD')
        self.layout = self.hud.with_name('hud-layout.json')
        self.layout.write_bytes(b'{"custom":true}')
        self.font = self.hud.parent/'fonts/SourceHanSans-VF.ttf.ttc'
        self.font.parent.mkdir()
        self.font.write_bytes(b'old font')
        self.icon = self.hud.parent/'icons/speaker-military.svg'

    def test_existing_install_without_plugin_marker(self):
        install = self.root / 'install'
        game_sub = install / 'GameSub'
        game_sub.mkdir(parents=True)
        (install / 'current-version.txt').write_bytes(b'2.2.2\n\n')
        self.assertEqual(u.host(game_sub), '2.2.2')
        self.assertEqual(u.installed(game_sub), u.BASE_REVISION)
        u.write_json(game_sub / 'update-version.json', {'host': '2.2.4', 'plugin': 5})
        self.assertEqual(u.host(game_sub), '2.2.4')
        self.assertEqual(u.installed(game_sub), 5)
        u.write_json(game_sub / 'update-version.json', {'host': '2.3.0.1', 'plugin': 1})
        self.assertEqual(u.host(game_sub), '2.3.0.1')

    def test_three_sources_stage_then_restart(self):
        def read(raw, host):
            self.assertEqual(host, '2.2.4')
            return dict(self.offer, sequence=json.loads(raw)['seq'])
        def read_manifest(url):
            if url.startswith(u.SOURCES[0]):
                raise OSError('offline')
            return io.BytesIO(b'{"seq":1}' if url.startswith(u.SOURCES[1]) else b'{"seq":2}')
        with patch.object(u, 'get', side_effect=read_manifest), patch.object(u,'read_offer',side_effect=read):
            answer = u.check(self.root, self.cache)
        self.assertEqual((answer['plugin'],answer['database']['version']), (2,'2'))
        self.assertEqual(u.json_file(self.cache/'offer.json'), {'seq': 2})
        def read_archive(url):
            if url.startswith(u.SOURCES[0]):
                raise OSError('offline')
            return io.BytesIO(b'not the correct archive' if url.startswith(u.SOURCES[1]) else self.archive)
        with patch.object(u, 'get', side_effect=read_archive), patch.object(u,'read_offer',return_value=self.offer):
            self.assertEqual(u.stage(self.root,self.cache,2)['status'],'staged')
            self.assertEqual(self.hud.read_text(),'old HUD')
            self.assertEqual(self.font.read_bytes(), b'old font')
            self.assertFalse(self.icon.exists())
            self.assertEqual(u.apply(self.root,self.cache)['status'],'applied')
        self.assertEqual(self.hud.read_text(),'new HUD')
        self.assertEqual(self.font.read_bytes(), b'new font')
        self.assertEqual(self.font.with_name('OFL-SourceHanSans.txt').read_bytes(), b'font license')
        self.assertEqual(self.icon.read_text(), '<svg/>')
        self.assertEqual(self.layout.read_bytes(), b'{"custom":true}')
        self.assertEqual((self.root/'resources.json').read_bytes(), self.db_original)
        self.assertEqual(u.installed(self.root),2)

    def test_extraction_refuses_non_component_files_and_traversal(self):
        for name in ('GameSub/resources.json', 'GameSub/ui/../Hud.qml',
                     'GameSub/app/gamesub/update_manager.py', 'GameSub/ui/hud-layout.json',
                     'GameSub/ui/fonts/loader.dll', 'GameSub/ui/icons/../speaker.svg'):
            with self.subTest(name=name):
                path = self.cache/'invalid.zip'
                with ZipFile(path, 'w') as bad:
                    bad.writestr(name, 'unauthorized')
                with self.assertRaises(ValueError):
                    u.extract(path,self.cache/'extracted')

    def test_recognition_notice_handles_mixed_library_revisions(self):
        u.write_json(self.root/'resources.json', {'resources': [
            {'id': 'npc', 'revision': 'old'}, {'id': 'radio', 'revision': 'not-stock'}]})
        data = dict(generation=3, resource_update_api=1,
                    revisions={'npc':'new', 'radio':'stock'},
                    supersedes=[{'npc':'old', 'radio':'stock'}],
                    resource_deltas=[dict(resource='npc', base='old', target='new',
                                          filename='npc.zip', url='https://example.com/npc.zip',
                                          bytes=1000, sha256='f'*64)])
        self.assertEqual(u.database_notice(self.root, data)['resources'], ['npc'])
        data['resource_deltas'][0]['target'] = 'different'
        self.assertEqual(u.database_notice(self.root, data), {})

    def test_recovery_command_after_process_dies_during_replace(self):
        u.write_json(self.cache/'pending.json', {'dummy': 2})
        (self.cache/'package.zip').write_bytes(self.archive)
        child = """
import json, os, sys
from pathlib import Path
from gamesub import update_manager as u

root = Path(sys.argv[1])
u.read_offer = lambda *_: json.loads(sys.argv[2])
replace = os.replace
def interrupt(source, target):
    replace(source, target)
    if target == root/'ui/Hud.qml':
        os._exit(42)
os.replace = interrupt
u.apply(root, root/'.updates')
"""
        result = subprocess.run([sys.executable, '-B', '-c', child, str(self.root), json.dumps(self.offer)])
        self.assertEqual(result.returncode, 42)
        self.assertEqual(self.hud.read_text(), 'new HUD')
        self.assertEqual(u.installed(self.root), 1)
        journal = self.cache/'transaction.json'
        self.assertTrue(journal.is_file())
        backup = self.cache/'backup/ui/Hud.qml'
        old = backup.read_bytes()
        backup.unlink()
        args = [sys.executable, '-B', u.__file__, 'recover', str(self.root)]
        failed = subprocess.run(args, capture_output=True)
        self.assertNotEqual(failed.returncode, 0)
        self.assertIn('detail', json.loads(failed.stdout))
        self.assertTrue(journal.is_file())
        backup.write_bytes(old)
        result = subprocess.run(args, check=True, capture_output=True)
        self.assertEqual(json.loads(result.stdout)['status'], 'recovered')
        self.assertEqual(self.hud.read_text(), 'old HUD')
        self.assertEqual(u.installed(self.root), 1)
        self.assertFalse(journal.exists())
        self.assertFalse((self.cache/'pending.json').exists())
        self.assertEqual(u.apply(self.root, self.cache)['status'], 'none')

    def test_partial_install_rolls_back(self):
        u.write_json(self.cache/'pending.json', {'dummy':2})
        (self.cache/'package.zip').write_bytes(self.archive)
        original = u.os.replace
        def replace(source, destination):
            if destination == self.root/'app/gamesub/__init__.py':
                raise PermissionError('another process locked this file')
            return original(source, destination)
        with patch.object(u,'read_offer',return_value=self.offer), patch.object(u.os,'replace',side_effect=replace):
            with self.assertRaises(PermissionError):
                u.apply(self.root,self.cache)
        self.assertEqual(u.installed(self.root),1)
        self.assertEqual(self.hud.read_text(),'old HUD')
        self.assertEqual(self.font.read_bytes(), b'old font')
        self.assertFalse(self.icon.exists())
        self.assertEqual(self.layout.read_bytes(), b'{"custom":true}')
        self.assertFalse((self.cache/'transaction.json').exists())
        self.assertFalse((self.cache/'pending.json').exists())

if __name__ == '__main__':
    unittest.main()
