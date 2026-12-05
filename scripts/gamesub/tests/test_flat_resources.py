import hashlib
import gc
import json
from pathlib import Path
import sqlite3
from tempfile import TemporaryDirectory
import unittest

from gamesub.compact_postings import build
from gamesub.resources import load_resources
from test_spectral_templates import ShortSpectralTemplatesTests
populate_template_fixture = ShortSpectralTemplatesTests().populate
del ShortSpectralTemplatesTests

try:
    from stage_gamesub_resources import plan_resources, stage_resources
except ModuleNotFoundError:
    from scripts.stage_gamesub_resources import plan_resources, stage_resources


class FlatResourceStageTests(unittest.TestCase):
    def test_all_kinds_stage_directly_under_their_four_directories(self):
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
            # load_resources parses on-disk engine configs.
            (root/rows[1]['config']).write_text('{}')
            for police,part in [('police_dispatch','dispatch'),('police_officers','officers'),('police_radio_supplement','supplement')]:
                old=f'police/{part}'
                rows.append(dict(id=police,backend='police_target',database=file(old+'/fingerprints.sqlite'),
                    index=index(old+'/compact-postings'),templates=template(old+'/dct'),
                    spectral_templates=template(old+'/spectral'),police_metadata=metadata))
            source.write_text(json.dumps(dict(version=1,resources=rows)))
            output=root/'build'/'GameSub'; manifest,count=stage_resources(source,output)
            self.assertEqual({p.name for p in output.iterdir() if p.is_dir()},{'police','music','npc','radio'})
            self.assertTrue(all(p.is_file() for d in output.iterdir() if d.is_dir() for p in d.iterdir()))
            self.assertEqual(count,len(list(output.glob('*/*'))))
            data=json.loads(manifest.read_text())
            self.assertEqual(data['resources'][0]['revision'],'old-radio-revision')
            self.assertEqual(set(data['resources'][0]['subtitles'].values()),{'radio/subtitles.zh-Hant.sqlite'})
            self.assertEqual({r['police_metadata'] for r in data['resources'] if r['id'].startswith('police_')},{'police/police-metadata.sqlite'})
            self.assertEqual(len(load_resources(manifest,language='zh-Hant')),6)
            self.assertTrue((root/radio_sub).is_file())
            with self.assertRaises(FileExistsError):stage_resources(source,output)
            (output/'police/dispatch.spectral.entries.npy').unlink()
            issues=[];self.assertEqual(len(load_resources(manifest,issues=issues)),5)
            self.assertEqual(issues,[{'channel':'police_dispatch','part':'spectral_templates','path':str(Path('police/dispatch.spectral.entries.npy'))}])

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
