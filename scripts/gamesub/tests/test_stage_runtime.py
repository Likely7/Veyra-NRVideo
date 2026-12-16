"""Exercise the official 2.2.4 packaging interface with the full GameSub stage."""
import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
import zipfile

import stage_runtime as stage


def fake_runtime(source, dest):
    dest.mkdir()
    (dest/'python.exe').write_bytes(b'test fixture')


def fake_libs(source, dest, **kwargs):
    dest.mkdir()


class RuntimeStageTests(unittest.TestCase):
    @patch.object(stage, 'copy_runtime', fake_runtime)
    @patch.object(stage, 'copy_libs', fake_libs)
    def test_release_stage_bundles_verified_databases_and_current_hud(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            release = root/'release'; release.mkdir()
            cache = root/'db'; cache.mkdir()
            payload = b'subtitle database fixture'
            archive = cache/'test.zip'
            with zipfile.ZipFile(archive, 'w') as z:
                z.writestr('GameSub/Radio_library_CHS.sqlite', payload)
            dbs = [('test.zip', 'GameSub/Radio_library_CHS.sqlite',
                    'Radio_library_CHS.sqlite', 'unused', hashlib.sha256(archive.read_bytes()).hexdigest())]
            with patch.object(stage, 'GTAVI_DBS', dbs):
                dest = stage.stage(release, root/'python.zip', root/'libs', db_cache=cache, in_dir=True,
                                   update_host='2.3.0')
                self.assertEqual((dest/'Radio_library_CHS.sqlite').read_bytes(), payload)
                self.assertTrue((dest/'ui/Hud.qml').is_file())
                self.assertTrue((dest/'app/gamesub/multi.py').is_file())
                self.assertTrue((dest/'app/gamesub/prepare_resources.py').is_file())
                self.assertEqual(json.loads((dest/'update-version.json').read_text(encoding='utf-8')),
                                 {'host': '2.3.0', 'plugin': 1})
                with self.assertRaises(FileExistsError):
                    stage.stage(release, root/'python.zip', root/'libs', in_dir=True)
                other = root/'other'; other.mkdir()
                archive.write_bytes(b'corrupt cache')
                with self.assertRaisesRegex(ValueError, 'SHA256'):
                    stage.stage(other, root/'python.zip', root/'libs', db_cache=cache, in_dir=True)
                self.assertFalse((other/'GameSub').exists())

    @patch.object(stage, 'copy_runtime', fake_runtime)
    @patch.object(stage, 'copy_libs', fake_libs)
    def test_stable_app_layout_keeps_resources_at_portable_root(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root/'Veyra.exe').write_bytes(b'test fixture')
            (root/'portable-package.txt').write_bytes(b'VEYRA_PORTABLE_V1\nNVIDIA\n')
            app = root/'app'; app.mkdir()
            (app/'veyra_qml_ui.exe').write_bytes(b'test fixture')
            dest = stage.stage(app, root/'python.zip', root/'libs')
            self.assertEqual(dest, (root/'GameSub').resolve())
            self.assertFalse((app/'GameSub').exists())


if __name__ == '__main__':
    unittest.main()
