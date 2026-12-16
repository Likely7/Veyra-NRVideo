from contextlib import closing, redirect_stderr
from io import StringIO
import json
from pathlib import Path
import sqlite3
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

from gamesub.__main__ import main
from gamesub.config import Config
from gamesub.fingerprint import Library
from gamesub.resources import is_chinese_locale, is_valid_locale, load_resources, locale_candidates
from gamesub.unified_fingerprint import UnifiedTargetLibrary


class MultiLocalePacks(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.manifest = self.root/'resources.json'
        self.rows = []

    def resource(self, rid, **kwargs):
        tracks = self.root/f'{rid}-tracks.sqlite'
        with closing(Library(tracks, Config())) as lib, lib.db:
            lib.db.execute("INSERT INTO tracks(id,title,duration,info) VALUES ('clip','Demo',5,'{}')")
            lib.db.executemany('INSERT INTO meta VALUES (?,?)', [('resource_id', rid), ('audio_revision', 'v1')])
            lib.db.execute('DROP TABLE cue')
        self.rows.append(dict(id=rid, database=tracks.name, **kwargs))
        self.manifest.write_text(json.dumps(dict(version=1, resources=self.rows)), encoding='utf-8')

    def pack(self, path, rid='radio', language='es-419', translation='Hola', revision='v1'):
        path = self.root/path
        path.parent.mkdir(parents=True, exist_ok=True)
        with closing(sqlite3.connect(path)) as db, db:
            db.executescript('''
                CREATE TABLE meta(key TEXT PRIMARY KEY, value TEXT);
                CREATE TABLE subtitle_cue(audio_id TEXT, a REAL, b REAL, src TEXT, zh TEXT, speaker TEXT);
                CREATE INDEX cue_time ON subtitle_cue(audio_id, a);
            ''')
            meta = dict(resource_id=rid, audio_revision=revision, subtitle_revision='0.1.0',
                        language=language, pack_tier='approved', schema_version='1')
            db.executemany('INSERT INTO meta VALUES (?,?)', [(k, v) for k, v in meta.items() if v is not None])
            db.executemany('INSERT INTO subtitle_cue VALUES (?,?,?,?,?,?)', [
                ('clip', .25, 1.5, 'Hello', translation, 'host'), ('clip', 2., 3.5, 'Morning', '', '')])
            self.assertEqual(db.execute('PRAGMA integrity_check').fetchone(), ('ok',))
        return path

    def test_cli_validation(self):
        with patch('gamesub.veyra_worker.run', return_value=0) as run:
            for value in ('zh-Hans', 'zh-Hant', 'es-419', 'pt-BR', 'ja', 'abc-DE-1990-test'):
                with self.subTest(locale=value):
                    self.assertTrue(is_valid_locale(value))
                    self.assertEqual(main(['--language', value, 'veyra-worker']), 0)
                    self.assertEqual(run.call_args.args[3], value)
            self.assertEqual(main(['veyra-worker']), 0)
            self.assertEqual(run.call_args.args[3], 'zh-Hans')
            run.reset_mock()
            for value in ('', 'a', 'spanish', 'es/419', 'es\\419', '../es', 'es..', 'es- 419', 'es\n',
                          'es_419', 'es-éé', 'es-x', 'es-123456789', 'es-ab-cd-ef-gh', '123'):
                with self.subTest(locale=value), redirect_stderr(StringIO()) as stderr:
                    self.assertFalse(is_valid_locale(value))
                    with self.assertRaises(SystemExit) as err:
                        main(['--language', value, 'veyra-worker'])
                    self.assertEqual(err.exception.code, 2)
                    self.assertIn('BCP-47', stderr.getvalue())
            run.assert_not_called()
        self.assertEqual(locale_candidates('es-419'), ['es-419', 'es'])
        self.assertTrue(all(is_chinese_locale(tag) for tag in ('zh', 'ZH', 'zh-Hans', 'zh-Hant', 'zh-HK', 'zh-TW')))
        self.assertFalse(is_chinese_locale('es-419'))

    def test_drop_in_and_partial_coverage_using_spec_schema(self):
        self.resource('radio')
        self.resource('npc', subtitles={'default': 'npc-chs.sqlite'})
        input_manifest = self.manifest.read_bytes()
        radio_pack = self.pack('languages/es-419/radio.sqlite')
        npc_pack = self.pack('npc-chs.sqlite', 'npc', 'zh-Hans', '你好')
        with closing(sqlite3.connect(npc_pack)) as db, db:
            db.execute('CREATE TABLE npc_group (name TEXT)')
            db.execute("INSERT INTO npc_group VALUES ('fixture')")
        issues = []
        radio, npc = load_resources(self.manifest, 'es-419', issues=issues)
        self.assertEqual(issues, [])
        self.assertEqual(radio.subtitles, radio_pack)
        self.assertFalse(radio.subtitle_source_only)
        self.assertTrue(npc.subtitle_source_only)
        with closing(radio.open()) as lib:
            self.assertEqual(lib.cues('clip'), [(.25, 1.5, 'Hello', 'Hola', 'host'), (2., 3.5, 'Morning', '', '')])
            meta = dict(lib.subtitle_db.execute('SELECT key,value FROM meta'))
            self.assertEqual((meta['language'], meta['pack_tier'], meta['schema_version']), ('es-419', 'approved', '1'))
        with closing(npc.open()) as lib:
            self.assertEqual(lib.cues('clip'), [(.25, 1.5, 'Hello', '', 'host'), (2., 3.5, 'Morning', '', '')])
            self.assertEqual(lib.subtitle_db.execute('SELECT name FROM npc_group').fetchone(), ('fixture',))
        self.assertEqual(self.manifest.read_bytes(), input_manifest)

    def test_bad_drop_in_uses_manifest_or_default_and_records_issues(self):
        self.resource('radio', subtitles={'ES-419': 'manifest-es.sqlite', 'default': 'default.sqlite'})
        self.pack('languages/es-419/radio.sqlite', revision='other')
        self.pack('manifest-es.sqlite', translation='Manifest')
        self.pack('default.sqlite', language=None, translation='你好')
        issues = []
        radio, = load_resources(self.manifest, 'es-419', issues=issues)
        self.assertEqual(len(issues), 1)
        self.assertEqual({k: issues[0][k] for k in ('channel', 'part', 'path')},
                         dict(channel='radio', part='subtitles', path=str(Path('languages/es-419/radio.sqlite'))))
        self.assertIn('audio revision', issues[0]['message'])
        with closing(radio.open()) as lib:
            self.assertEqual(lib.cues('clip')[0][3], 'Manifest')
        (self.root/'manifest-es.sqlite').unlink()
        radio, = load_resources(self.manifest, 'es-419')
        with closing(radio.open()) as lib:
            self.assertEqual(lib.cues('clip')[0][2:4], ('Hello', ''))
        radio, = load_resources(self.manifest, 'zh-Hant')
        with closing(radio.open()) as lib:
            self.assertEqual(lib.cues('clip')[0][3], '你好')

    def test_case_insensitive_parent_and_revalidation_after_discovery(self):
        self.resource('radio', subtitles='default.sqlite')
        self.pack('default.sqlite', language='ES-MX', translation='Same language')
        pack = self.pack('languages/ES/radio.sqlite', language='es')
        radio, = load_resources(self.manifest, 'es-419')
        self.assertEqual(radio.subtitles, pack)
        with closing(radio.open()) as lib:
            self.assertEqual(lib.cues('clip')[0][3], 'Hola')
        pack.write_text('invalid replacement', encoding='utf-8')
        with self.assertLogs('gamesub.resources', 'WARNING'), closing(radio.open()) as lib:
            self.assertEqual(lib.cues('clip')[0][2:4], ('Hello', ''))

    def test_portable_root_precedes_bundled_for_the_same_candidate(self):
        self.resource('radio')
        self.pack('languages/es-419/radio.sqlite', translation='Bundled')
        self.pack('portable/languages/es-419/radio.sqlite', translation='Portable')
        radio, = load_resources(self.manifest, 'es-419', language_roots=[self.root/'portable'])
        with closing(radio.open()) as lib:
            self.assertEqual(lib.cues('clip')[0][3], 'Portable')

    def test_runtime_rejects_redirected_drop_in(self):
        self.resource('radio', subtitles='default.sqlite')
        self.pack('default.sqlite', language='zh-Hans', translation='你好')
        pack = self.pack('languages/es-419/radio.sqlite')
        outside = self.pack('different.sqlite', translation='Redirected')
        radio, = load_resources(self.manifest, 'es-419')
        pack.unlink()
        try:
            pack.symlink_to(outside)
        except OSError as exc:
            self.skipTest(f'symlink creation unavailable: {exc}')
        with self.assertLogs('gamesub.resources', 'WARNING'), closing(radio.open()) as lib:
            self.assertEqual(lib.cues('clip')[0][2:4], ('Hello', ''))

    def test_pack_language_must_match_its_directory(self):
        self.resource('radio', subtitles='default.sqlite')
        self.pack('default.sqlite', language='zh-Hans', translation='你好')
        self.pack('languages/es-419/radio.sqlite', language='ja', translation='こんにちは')
        self.pack('languages/es/radio.sqlite', language='es', translation='Hola de nuevo')
        issues = []
        radio, = load_resources(self.manifest, 'es-419', issues=issues)
        self.assertIn('subtitle language differs', issues[0]['message'])
        with closing(radio.open()) as lib:
            self.assertEqual(lib.cues('clip')[0][3], 'Hola de nuevo')

    def test_unified_police_keeps_preferred_alias_in_source_only_mode(self):
        pack = self.pack('police.sqlite', 'police_unified', 'zh-Hans', '你好')
        with closing(sqlite3.connect(pack)) as db, db:
            db.execute('CREATE TABLE subtitle_sources(canonical_source_id TEXT,source_asset_id TEXT)')
            db.execute("INSERT INTO subtitle_sources VALUES ('canonical','clip')")
            lib = UnifiedTargetLibrary.__new__(UnifiedTargetLibrary)
            lib.subtitle_db = db
            lib.subtitle_source_only = True
            lib.source_aliases_for = lambda _: ('canonical', 'clip')
            self.assertEqual(lib.cues('canonical')[0], (.25, 1.5, 'Hello', '', 'host'))
            lib.cues.cache_clear()


if __name__ == '__main__':
    unittest.main()
