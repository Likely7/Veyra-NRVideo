"""Exercise the runtime protocol independently and against the real language-pack builder."""
from contextlib import closing
import gzip
import hashlib
import json
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile
from unittest.mock import patch

from gamesub import subtitle_updates as updates
from gamesub.data_updates import data_update
from gamesub.update_workflow import install_guard


def write_json(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False) + '\n', encoding='utf-8')


def select_rows(path):
    with closing(sqlite3.connect(path)) as db:
        return db.execute('SELECT * FROM subtitle_cue ORDER BY a').fetchall()


class SubtitleUpdater(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(TemporaryDirectory()))
        self.target = self.root / 'install/languages/ko/radio.sqlite'
        self.target.parent.mkdir(parents=True)
        self.release = self.root / 'release'
        self.release.mkdir()
        self.row = dict(resource_id='radio', locale='ko', tier='approved', audio_revision='audio1',
                        structure_sha256='f' * 64, resource_revision=1, patches=[])
        self.make_baseline(1, '첫 문장')

    def make_asset(self, name, raw, start, end):
        data = gzip.compress(raw, mtime=0)
        (self.release / name).write_bytes(data)
        return dict(filename=name, url='', sha256=hashlib.sha256(data).hexdigest(), bytes=len(data),
                    uncompressed_bytes=len(raw), from_revision=start, to_revision=end)

    def make_baseline(self, revision, text):
        p = self.root / 'source.sqlite'
        if p.exists():
            p.unlink()
        with closing(sqlite3.connect(p)) as db, db:
            db.executescript("""
                CREATE TABLE meta(key TEXT PRIMARY KEY,value TEXT);
                CREATE TABLE subtitle_cue(audio_id TEXT,a REAL,b REAL,src TEXT,zh TEXT,speaker TEXT,
                    cue_id TEXT UNIQUE,source_rev INTEGER);
            """)
            db.executemany('INSERT INTO meta VALUES (?,?)', dict(
                resource_id='radio', audio_revision=self.row['audio_revision'], language='ko',
                pack_tier='approved', subtitle_db_format='1', resource_revision=str(revision),
                structure_sha256=self.row['structure_sha256']).items())
            db.executemany('INSERT INTO subtitle_cue VALUES (?,?,?,?,?,?,?,?)', [
                ('clip', 0, 2, 'First', text, 'host', 'cue1', 1),
                ('clip', 3, 4, 'Second', '두 번째', 'host', 'cue2', 1),
            ])
        self.row.update(baseline=self.make_asset('full.gz', p.read_bytes(), revision, revision),
                        resource_revision=revision)

    def patch(self, revision, changes, **override):
        raw = json.dumps(dict(updates.binding(self.row), patch_format=1, from_revision=revision,
                              to_revision=revision+1, changes=changes) | override).encode()
        asset = self.make_asset(f'patch-{revision}.gz', raw, revision, revision+1)
        self.row['patches'].append(dict(asset, changes=len(changes)))

    def update(self):
        return updates.update_resource(self.root / 'install', self.row, self.release)

    def test_install_then_skip_two_versions_and_idempotently_refresh(self):
        self.assertEqual(self.update()['mode'], 'baseline')
        before = select_rows(self.target)
        self.make_baseline(3, '')
        self.patch(1, [dict(op='set_translation', cue_id='cue1', source_rev=1, text='고친 문장')])
        self.patch(2, [dict(op='clear_translation', cue_id='cue1', source_rev=1)])
        answer = self.update()
        self.assertEqual((answer['mode'], answer['revision']), ('patch', 3))
        after = select_rows(self.target)
        self.assertEqual(after[0], (*before[0][:4], '', *before[0][5:]))
        self.assertEqual(after[1], before[1])
        self.assertEqual(self.update()['mode'], 'current')
        # Resource revision and all changed rows were committed together.
        self.assertEqual(self.update()['revision'], 3)

    def test_corruption_wrong_binding_and_bad_cue_recover_or_roll_back(self):
        cases = ('missing', 'hash', 'binding', 'cue', 'wrong-source-revision')
        for case in cases:
            with self.subTest(case=case):
                self.row['patches'] = []
                self.make_baseline(1, '첫 문장')
                self.target.unlink(missing_ok=True)
                self.update()
                before = self.target.read_bytes()
                self.make_baseline(3, '복구')
                self.patch(1, [dict(op='set_translation', cue_id='cue1', source_rev=1, text='do not keep')])
                changes = [dict(op='clear_translation', cue_id='missing' if case == 'cue' else 'cue2',
                                source_rev=2 if case == 'wrong-source-revision' else 1)]
                self.patch(2, changes, **({'audio_revision': 'other'} if case == 'binding' else {}))
                filename = self.release / 'patch-2.gz'
                if case == 'missing':
                    filename.unlink()
                if case == 'hash':
                    filename.write_bytes(b'corrupt')
                full = self.release / 'full.gz'
                original = full.read_bytes()
                full.write_bytes(b'incomplete baseline')
                with self.assertRaises((OSError, ValueError)):
                    self.update()
                self.assertEqual(self.target.read_bytes(), before)
                full.write_bytes(original)
                self.assertIn('recovered_from', self.update())
                self.assertEqual(select_rows(self.target)[0][4], '복구')

    def test_chain_gap_and_cost_select_full_and_do_not_downgrade(self):
        self.update()
        self.make_baseline(3, '새 문장')
        self.patch(2, [dict(op='clear_translation', cue_id='cue1', source_rev=1)])
        self.assertEqual(self.update()['mode'], 'baseline')
        self.row['patches'] = []
        self.make_baseline(1, '이전')
        self.assertEqual(self.update()['mode'], 'newer')
        self.assertEqual(select_rows(self.target)[0][4], '새 문장')
        self.make_baseline(4, '다음')
        self.patch(3, [dict(op='set_translation', cue_id='cue1', source_rev=1, text='다음')])
        self.row['patches'][0]['bytes'] = self.row['baseline']['bytes'] + 1
        self.assertEqual(self.update()['mode'], 'baseline')

    def test_legacy_file_gets_new_baseline_and_rejects_wrong_audio(self):
        with closing(sqlite3.connect(self.target)) as db, db:
            db.executescript('CREATE TABLE meta(key,value); CREATE TABLE subtitle_cue(audio_id,a,b,src,zh,speaker);')
        index = self.release / 'index.json'
        write_json(index, dict(schema_version=1, update_format=1, minimum_player_api=1, packs=[self.row]))
        recognition = self.root / 'recognition.sqlite'
        with closing(sqlite3.connect(recognition)) as db, db:
            db.executescript("CREATE TABLE meta(key,value); INSERT INTO meta VALUES "
                             "('resource_id','radio'),('audio_revision','wrong');")
        manifest = self.root / 'resources.json'
        write_json(manifest, dict(version=1, resources=[dict(id='radio', database=recognition.name)]))
        before = self.target.read_bytes()
        self.assertEqual(updates.update(manifest, self.root/'install', 'ko', str(index))['radio']['mode'],
                         'incompatible-audio')
        self.assertEqual(self.target.read_bytes(), before)
        with closing(sqlite3.connect(recognition)) as db, db:
            db.execute("UPDATE meta SET value='audio1' WHERE key='audio_revision'")
        self.assertEqual(updates.update(manifest, self.root/'install', 'ko', str(index))['radio']['mode'], 'baseline')
        self.assertEqual(select_rows(self.target)[0][4], '첫 문장')

    def test_settings_check_is_language_scoped_read_only_and_supports_legacy_feed(self):
        index = self.release / 'index.json'
        write_json(index, dict(schema_version=1, packs=[]))
        args = (self.root / 'resources.json', self.root / 'install', 'es-419', str(index))
        self.assertEqual(updates.player_update(*args)['status'], 'legacy')
        write_json(index, dict(schema_version=1, update_format=1, minimum_player_api=1,
                               locales={'en': 'English', 'ko': '한국어'},
                               packs=[self.row, dict(self.row, locale='en')]))
        self.assertEqual(updates.player_update(*args)['status'], 'unpublished')
        self.assertEqual(updates.player_update(*args)['locales'][1], {'id': 'ko', 'label': '한국어'})
        self.assertFalse(self.target.exists())
        args = (*args[:2], 'ko', args[3])
        with patch.object(updates, 'audio_revisions', return_value={'radio': 'wrong'}):
            self.assertEqual(updates.player_update(*args)['resources']['radio']['mode'],
                             'incompatible-audio')
        with patch.object(updates, 'audio_revisions', return_value={'radio': 'audio1'}):
            with patch.object(updates, 'fetch', side_effect=AssertionError('check downloaded an asset')):
                self.assertEqual(updates.player_update(*args)['resources']['radio']['mode'], 'available')
                self.assertFalse(self.target.exists())
                self.assertFalse((self.target.parent / '.subtitle-update-lock.sqlite').exists())
            self.assertEqual(updates.player_update(*args, install=True)['resources']['radio']['mode'],
                             'baseline')
            self.assertEqual(updates.player_update(*args)['resources']['radio']['mode'], 'current')
            self.assertFalse((self.root/'install/languages/en').exists())
            before = select_rows(self.target)
            self.make_baseline(2, '바뀐 문장')
            self.patch(1, [dict(op='set_translation', cue_id='cue1', source_rev=1, text='바뀐 문장')])
            write_json(index, dict(schema_version=1, update_format=1, minimum_player_api=1,
                                   packs=[self.row]))
            offer = updates.player_update(*args)['resources']['radio']
            self.assertEqual(offer['bytes'], self.row['patches'][0]['bytes'])
            self.assertEqual(select_rows(self.target), before)
            self.assertEqual(updates.player_update(*args, install=True)['resources']['radio']['mode'],
                             'patch')
            self.assertEqual(select_rows(self.target)[0][4], '바뀐 문장')

    def test_shared_entry_pins_subtitle_selection_and_serializes_writes(self):
        manifest = self.root/'resources.json'
        write_json(manifest, dict(version=1, resources=[]))
        index = self.release/'index.json'
        write_json(index, dict(schema_version=1, update_format=1, minimum_player_api=1, packs=[self.row]))
        args = dict(locale='ko', resource='radio', install_root=self.root/'install', index=str(index))
        with patch.object(updates, 'audio_revisions', return_value={'radio': 'audio1'}):
            info = data_update('check', 'subtitles', manifest, **args)
            self.assertEqual(info['activation'], 'worker-paused')
            asset = info['resources']['radio']
            self.assertEqual(asset['method'], 'baseline')
            self.assertFalse((self.root/'.updates').exists())
            with install_guard(self.root):
                with self.assertRaisesRegex(ValueError, 'already running'):
                    data_update('install', 'subtitles', manifest, expected_selection=asset['selection'], **args)
            self.assertFalse(self.target.exists())
            self.make_baseline(2, '다른 버전')
            write_json(index, dict(schema_version=1, update_format=1, minimum_player_api=1, packs=[self.row]))
            answer = data_update('install', 'subtitles', manifest, expected_selection=asset['selection'], **args)
            self.assertEqual(answer['resources']['radio']['mode'], 'failed')
            self.assertFalse(self.target.exists())
            chosen = data_update('check', 'subtitles', manifest, **args)['resources']['radio']['selection']
            answer = data_update('install', 'subtitles', manifest, expected_selection=chosen, **args)
            self.assertEqual(answer['resources']['radio']['mode'], 'baseline')
            self.assertEqual(select_rows(self.target)[0][4], '다른 버전')

    @unittest.skipUnless(os.environ.get('GAMESUB_TRANSLATIONS_REPO'), 'cross-repository checkout not supplied')
    def test_published_wire_contract(self):
        repo = Path(os.environ['GAMESUB_TRANSLATIONS_REPO'])
        from gamesub.resources import LOCALE_FALLBACKS
        registry = json.loads((repo/'config/locales.json').read_text(encoding="utf-8"))['locales']
        self.assertEqual({tag.lower(): tuple(row['fallback']) for tag, row in registry.items() if row['fallback']},
                         LOCALE_FALLBACKS)
        workspace = self.root / 'data'
        shutil.copytree(repo / 'examples', workspace)
        fixture = next((workspace / 'l10n').rglob('*.jsonl'))
        def build(version, previous=None):
            output = self.root / f'dist{version}'
            args = [sys.executable, str(repo/'tools/build_pack.py'), '--root', str(workspace), '--out', str(output),
                    '--revision', f'release-{version}', '--updates', '--bundle-only']
            if previous:
                args.extend(['--previous-dir', str(previous)])
            for command in (args, [sys.executable, str(repo/'tools/verify_pack.py'), str(output)]):
                process = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                self.assertEqual(process.returncode, 0, process.stdout.decode('utf-8', errors='replace'))
            return output
        initial = build(1)
        with ZipFile(initial / 'pack.es-419.zip') as bundle:
            bundle.extractall(self.root / 'install/languages')
        db_path = self.root/'install/languages/es-419/radio.sqlite'
        before = select_rows(db_path)
        translations = [json.loads(line) for line in fixture.read_text(encoding="utf-8").splitlines()]
        translations[0]['text'] = 'Una frase revisada.'
        fixture.write_text(''.join(json.dumps(r, ensure_ascii=False) + '\n' for r in translations), encoding='utf-8', newline='\n')
        second = build(2, initial)
        index, parent = updates.read_index(str(second/'index.json'))
        row, = index['packs']
        self.assertEqual([p['changes'] for p in row['patches']], [1])
        self.assertEqual(updates.update_resource(self.root/'install', row, parent)['mode'], 'patch')
        after = select_rows(db_path)
        self.assertEqual(after[0][4], 'Una frase revisada.')
        self.assertEqual(after[1:], before[1:])
        # Withdraw through the canonical data; the patch keeps source and timing.
        fixture.write_text(''.join(json.dumps(r, ensure_ascii=False) + '\n' for r in translations[1:]), encoding='utf-8', newline='\n')
        third = build(3, second)
        row, = updates.read_index(str(third/'index.json'))[0]['packs']
        self.assertEqual(updates.update_resource(self.root/'install', row, third)['mode'], 'patch')
        self.assertEqual(select_rows(db_path)[0][:5], (*before[0][:4], ''))
        # Changing the source invalidates its translation and requires a baseline.
        cues = next((workspace / 'catalog').rglob('cues.jsonl'))
        source = [json.loads(line) for line in cues.read_text(encoding="utf-8").splitlines()]
        source[1]['source_text'], source[1]['source_rev'] = 'Revised source', 2
        cues.write_text(''.join(json.dumps(r, ensure_ascii=False) + '\n' for r in source), encoding='utf-8', newline='\n')
        fourth = build(4, third)
        row, = updates.read_index(str(fourth/'index.json'))[0]['packs']
        self.assertEqual(row['patches'], [])
        self.assertEqual(updates.update_resource(self.root/'install', row, fourth)['mode'], 'baseline')
        self.assertEqual(select_rows(db_path)[1][3:5], ('Revised source', ''))
