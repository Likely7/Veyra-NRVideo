from contextlib import closing
import hashlib
import gc
import json
from contextlib import closing
from pathlib import Path
import sqlite3
from tempfile import TemporaryDirectory
import unittest

from gamesub.compact_postings import build
from gamesub.config import Config
from gamesub.fingerprint import Library
from gamesub.resources import load_resources
from test_spectral_templates import ShortSpectralTemplatesTests
populate_template_fixture = ShortSpectralTemplatesTests().populate
del ShortSpectralTemplatesTests

try:
    from stage_gamesub_resources import plan_resources, stage_resources
except ModuleNotFoundError:
    from scripts.stage_gamesub_resources import plan_resources, stage_resources


class FlatResourceStageTests(unittest.TestCase):
    def test_optional_story_bank_follows_music_and_respects_recognition_only(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            (root/'tracks.sqlite').touch()
            (root/'bank.json').write_text(json.dumps(dict(version=2, edits=[], scenes=[])))
            source = root/'source.json'
            source.write_text(json.dumps(dict(version=1, resources=[
                dict(id='music', database='tracks.sqlite', mission_lyrics='bank.json'),
                dict(id='radio', database='tracks.sqlite')])))
            manifest, _ = stage_resources(source, root/'full')
            music, radio = load_resources(manifest, 'es-419')
            self.assertEqual(music.mission_lyrics, root/'full/recognition/music/mission-lyrics.json')
            self.assertEqual(music.lyric_language, 'es-419')
            self.assertIsNone(radio.mission_lyrics)
            manifest, _ = stage_resources(source, root/'base', recognition_only=True)
            self.assertEqual(load_resources(manifest)[0].mission_lyrics,
                             root/'base/recognition/music/mission-lyrics.json')
            plain = json.loads(source.read_text())
            del plain['resources'][0]['mission_lyrics']
            manifest = root/'plain.json'
            manifest.write_text(json.dumps(plain))
            data = manifest.read_bytes()
            music, radio = load_resources(manifest, language_roots=[root/'full'])
            self.assertEqual(music.mission_lyrics, root/'full/recognition/music/mission-lyrics.json')
            self.assertIsNone(radio.mission_lyrics)
            self.assertEqual(data, manifest.read_bytes())
            (root/'bank.json').write_text(json.dumps(dict(version=2, edits=[dict(cues={})])))
            with self.assertRaisesRegex(ValueError, 'without embedded lyrics'):
                plan_resources(source, recognition_only=True)

    def test_four_channels_group_recognition_files_and_separate_subtitles(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp)
            def file(relative):
                p=root/relative;p.parent.mkdir(parents=True,exist_ok=True);p.write_text(relative);return relative
            def bundle(relative, names):
                for name in names:file(f'{relative}/{name}')
                return relative
            def index(relative):
                return bundle(relative,('index.json','counts.npy','offsets.npy','packed.npy'))
            def template(relative):
                return bundle(relative,('templates.json','entries.npy','packets.bin'))
            metadata=file('police-metadata.sqlite')
            radio_sub=file('radio/2026-12-04/cht.sqlite')
            source=root/'old.json'; rows=[
                dict(id='radio',backend='compact',database=file('radio/2026-12-04/tracks.sqlite'),
                     index=index('radio/2026-12-04/postings'),revision='old-radio-revision',
                     subtitles={'zh-Hant':radio_sub,'default':radio_sub}),
                dict(id='music',backend='compact',database=file('music/2026-12-04/tracks.sqlite'),
                     index=index('music/2026-12-04/postings'),config=file('music/2026-12-04/engine.json')),
                dict(id='npc',database=file('npc/2026-12-04/fingerprints.sqlite'),
                     conversations=file('npc/merged/2026-12-04/conversations.json')),
            ]
            # Subtitle discovery now validates the radio pair. Other placeholders
            # are only used to check path staging and manifest coverage.
            for relative in (rows[0]['database'], radio_sub):
                path = root/relative
                path.unlink()
                with closing(sqlite3.connect(path)) as db, db:
                    db.executescript("CREATE TABLE meta(key TEXT PRIMARY KEY,value TEXT); "
                                     "INSERT INTO meta VALUES ('resource_id','radio'),('audio_revision','audio-v1');")
                    if relative == radio_sub:
                        db.executescript("INSERT INTO meta VALUES ('language','zh-Hant'); "
                                         "CREATE TABLE subtitle_cue(audio_id,a,b,src,zh,speaker);")
            # load_resources parses on-disk engine configs.
            (root/rows[1]['config']).write_text('{}')
            for police,part in [('police_dispatch','dispatch'),('police_officers','officers'),('police_radio_supplement','supplement')]:
                old=f'police/{part}'
                rows.append(dict(id=police,backend='police_target',database=file(old+'/fingerprints.sqlite'),
                    index=index(old+'/compact-postings'),templates=template(old+'/dct'),
                    spectral_templates=template(old+'/spectral'),police_metadata=metadata))
            (root/rows[0]['database']).unlink()
            (root/radio_sub).unlink()
            for name, extra in ((rows[0]['database'], ''), (radio_sub, """
                    CREATE TABLE subtitle_cue(audio_id,a,b,src,zh,speaker);""")):
                with closing(sqlite3.connect(root/name)) as db, db:
                    db.executescript("""
                        CREATE TABLE meta(key TEXT PRIMARY KEY,value TEXT);
                        INSERT INTO meta VALUES ('resource_id','radio'),('audio_revision','r1');
                    """+extra)
            rows[3]['police_reset_audio'] = file('legacy-reset-audio.sqlite')
            source.write_text(json.dumps(dict(version=1,resources=rows)))
            output=root/'build'/'GameSub'; manifest,count=stage_resources(source,output)
            self.assertEqual({p.name for p in output.iterdir() if p.is_dir()},{'recognition','languages'})
            self.assertEqual({p.name for p in (output/'recognition').iterdir()},{'police','music','npc','radio'})
            self.assertEqual(count,len([p for p in output.glob('*/*/*') if p.is_file()]))
            data=json.loads(manifest.read_text())
            self.assertEqual(data['resources'][0]['revision'],'old-radio-revision')
            self.assertEqual(set(data['resources'][0]['subtitles'].values()),{'languages/zh-Hant/radio.bundled.sqlite'})
            self.assertEqual({r['police_metadata'] for r in data['resources'] if r['id'].startswith('police_')},
                             {'recognition/police/police-metadata.sqlite'})
            self.assertTrue((output/data['resources'][3]['police_reset_audio']).is_file())
            self.assertEqual(len(load_resources(manifest,language='zh-Hant')),6)
            self.assertEqual(len(load_resources(source,language='zh-Hant')),6)
            self.assertTrue((root/radio_sub).is_file())
            with self.assertRaises(FileExistsError):stage_resources(source,output)
            (output/'recognition/police/dispatch.spectral.entries.npy').unlink()
            issues=[];self.assertEqual(len(load_resources(manifest,issues=issues)),5)
            self.assertEqual(issues,[{'channel':'police_dispatch','part':'spectral_templates',
                'path':str(Path('recognition/police/dispatch.spectral.entries.npy'))}])

    def test_recognition_only_stage_reuses_user_language_packs_without_changing_the_manifest(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            with closing(Library(root/'source.sqlite', Config())) as lib, lib.db:
                lib.db.execute("INSERT INTO tracks(id,title,duration,info) VALUES ('clip','Demo',5,'{}')")
                lib.db.executemany('INSERT INTO meta VALUES (?,?)', [('resource_id','radio'),('audio_revision','r1')])
            source = root/'source.json'
            source.write_text(json.dumps(dict(version=1, resources=[dict(id='radio',
                database='source.sqlite', subtitles={'default':'not-staged.sqlite'})])))
            output = root/'GameSub'
            language = output/'languages/zh-Hans/radio.sqlite'
            language.parent.mkdir(parents=True)
            with closing(sqlite3.connect(language)) as db, db:
                db.executescript("""
                    CREATE TABLE meta(key TEXT PRIMARY KEY,value TEXT);
                    INSERT INTO meta VALUES ('resource_id','radio'),('audio_revision','r1'),('language','zh-Hans');
                    CREATE TABLE subtitle_cue(audio_id,a,b,src,zh,speaker);
                    INSERT INTO subtitle_cue VALUES ('clip',0.5,2,'Hello','你好','');
                """)
            before = language.read_bytes()
            manifest, _ = stage_resources(source, output, recognition_only=True)
            original_manifest = manifest.read_bytes()
            radio, = json.loads(original_manifest)['resources']
            self.assertNotIn('subtitles', radio)
            self.assertEqual(radio['database'], 'recognition/radio/tracks.sqlite')
            self.assertEqual(language.read_bytes(), before)
            fingerprints = output/radio['database']
            expected = fingerprints.read_bytes()
            for translation in ('你好', '您好'):
                with closing(sqlite3.connect(language)) as db, db:
                    db.execute('UPDATE subtitle_cue SET zh=?', (translation,))
                with closing(load_resources(manifest)[0].open()) as lib:
                    self.assertEqual(lib.cues('clip'), [(0.5, 2, 'Hello', translation, '')])
            self.assertEqual(manifest.read_bytes(), original_manifest)
            self.assertEqual(fingerprints.read_bytes(), expected)

    def test_real_flat_postings_dct_and_spectral_readers_keep_the_same_references(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp)
            spec=populate_template_fixture(root)
            db=sqlite3.connect(spec.database)
            try:
                db.execute('INSERT INTO fp(h,n,t) VALUES(317,1,4)')
                db.commit()
            finally:
                db.close()
            listings=root/'postings'
            build(spec.database,listings,spec.config,hashlib.sha256(spec.database.read_bytes()).hexdigest())
            source=root/'old.json'
            source.write_text(json.dumps(dict(version=1,resources=[dict(id='police_dispatch',
                backend='police_target',database=spec.database.name,index=listings.name,
                templates=spec.templates.name,spectral_templates=spec.spectral_templates.name)])))
            old_spec=load_resources(source)[0]
            manifest,_=stage_resources(source,root/'GameSub');flat_spec=load_resources(manifest)[0]
            # The fixture's DCT/spectrum binding is held in its SQLite metadata.
            # Resource.id identifies this row; it is not part of the physical filenames.
            old=old_spec.open();flat=flat_spec.open();before=after=None
            try:
                from numpy.testing import assert_array_equal
                assert_array_equal(old.references('clip'),flat.references('clip'))
                before,after=old.spectral_references(1),flat.spectral_references(1)
                for field in ('shape','motion','active'):
                    assert_array_equal(getattr(before,field),getattr(after,field))
                self.assertEqual(old.posting_index.meta,flat.posting_index.meta)
                self.assertEqual(flat.posting_index.lookup(317).tolist(),[[1,4]])
            finally:
                old.close();flat.close()
                old=flat=before=after=None
                gc.collect()  # Release mapped arrays before Windows removes the fixture.

    def test_development_original_audio_is_never_packaged(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp);source=root/'input.json'
            source.write_text(json.dumps(dict(version=1,resources=[dict(id='police_dispatch',
                backend='police_target',references='original-bank')])))
            with self.assertRaisesRegex(ValueError,'original references'):plan_resources(source)
            self.assertEqual(list(root.iterdir()),[source])


if __name__=='__main__':unittest.main()
