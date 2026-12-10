import json
from contextlib import closing
from pathlib import Path
import sqlite3
import tempfile
import unittest
from unittest.mock import patch

import numpy as np

from gamesub.config import Config
from gamesub.multi import MultiEngine
from gamesub.police_metadata import PoliceCatalog, PoliceState
from gamesub.police_reset_audio import RATE, PoliceResetAudio
from gamesub.resources import load_resources
from gamesub.veyra_worker import _Stream


class PoliceResetTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.bank = self.root/'reset-audio.sqlite'
        self.rng = np.random.default_rng(47)
        self.pcm = self.rng.normal(0, .12, RATE).astype('<f4')
        self.arrest = self.rng.normal(0, .12, RATE).astype('<f4')
        with closing(sqlite3.connect(self.bank)) as db, db:
            db.executescript('PRAGMA user_version=1; CREATE TABLE police_reset_template(id TEXT PRIMARY KEY, event TEXT, rate INT, pcm BLOB);')
            db.executemany('INSERT INTO police_reset_template VALUES(?,?,?,?)', (
                ('test-wasted', 'wasted', RATE, self.pcm.tobytes()),
                ('test-busted', 'busted', RATE, self.arrest.tobytes())))
        self.detector = PoliceResetAudio.load(self.bank)

    def test_matches_with_background_and_deduplicates_overlapping_windows(self):
        clip = self.rng.normal(0, .035, 2*RATE).astype(np.float32)
        clip[RATE//2:3*RATE//2] += .55*self.pcm
        hit = self.detector.observe(clip, RATE, 3)
        self.assertAlmostEqual(hit[0], 2.5, places=3)
        self.assertEqual(hit[1], 'wasted')
        self.assertIsNone(self.detector.observe(np.pad(clip,(0,RATE//4)), RATE, 3.25))
        self.detector.reset()
        self.assertAlmostEqual(self.detector.observe(clip, RATE, 3)[0], 2.5, places=3)
        background = self.rng.normal(0,.1,2*RATE).astype(np.float32)
        self.assertIsNone(self.detector.observe(background, RATE, 6))
        background[:RATE//2] = self.pcm[:RATE//2]
        self.assertIsNone(self.detector.observe(background, RATE, 9))
        self.assertEqual(self.detector.observe(self.arrest, RATE, 12)[1], 'busted')

    def test_optional_bank_does_not_disable_radio_when_file_missing(self):
        for name in ('radio.sqlite','metadata.sqlite'):
            (self.root/name).touch()
        manifest = self.root/'resources.json'
        manifest.write_text(json.dumps(dict(version=1, resources=[dict(id='police', database='radio.sqlite',
            police_metadata='metadata.sqlite', police_reset_audio='missing.sqlite')])))
        rows = load_resources(manifest)
        self.assertEqual(rows[0].police_reset_audio, (self.root/'missing.sqlite').resolve())
        with patch('sys.stderr'):
            self.assertIsNone(MultiEngine._load_police_reset_audio(rows))

    def test_death_publishes_empty_then_new_pursuit_and_rejects_late_old_report(self):
        engine = MultiEngine([], priority_verify=False)
        self.addCleanup(engine.close)
        engine.police_reset_audio = self.detector
        stream = _Stream(Config(), stack_police=True)
        stream.epoch = 7
        old = dict(confirmed=True, channel='radio', occurrence=1, asset_id='old-radio', updatedAt=10.,
                   startedAt=9., updates=dict(visual=dict(state='visual'),
                   mobility=dict(mode='car',model='old car'),location=dict(place='old location')))
        engine.police.apply(old)
        engine.police.status.update({k:{} for k in ('_appearanceKnowledge', '_visualContacts',
            '_directVisual', '_threats', '_multiplePeople', '_clearedFacts')})
        with patch('gamesub.veyra_worker._write') as write:
            stream.publish(engine,11_000_000)
            engine.submit(np.pad(self.pcm,(0,RATE//4)), RATE, 12.25)
            engine.police.apply(dict(old, updatedAt=12.5))
            self.assertEqual(engine.police.status,{})
            self.assertEqual(engine.police.tokens,{})
            self.assertEqual(engine.police._history,[])
            stream.publish(engine,12_500_000)
            stream.publish(engine,12_750_000)
            engine.police.apply(dict(old, occurrence=2, asset_id='new-radio', updatedAt=13., startedAt=12.7,
                                     updates=dict(mobility=dict(mode='foot'))))
            stream.publish(engine,13_000_000)
        police = [call.kwargs for call in write.call_args_list if call.args == ('police',)]
        self.assertEqual(len(police), 3)
        self.assertEqual(police[0]['status']['mobility']['model'], 'old car')
        self.assertEqual(police[1]['reason'], 'wasted')
        self.assertIsNone(police[1]['status'])
        self.assertEqual(police[2]['status']['mobility']['mode'], 'foot')
        self.assertNotIn('location', police[2]['status'])
        self.assertNotIn('visual', police[2]['status'])
        self.assertTrue(all(not x.kwargs.get('source') and not x.kwargs.get('translation')
                            for x in write.call_args_list if x.args == ('caption',)))

    def test_only_reviewed_or_consistent_native_suspect_down_ends_pursuit(self):
        dbfile = self.root/'metadata.sqlite'
        rows = (
            ('one-subject', 'Subject is down.', '42f6722a'),
            ('remaining-subject', 'Final suspect is down.', '6ff3ab17'),
            ('he-down', "He's down!", None), ('one-down', 'One down!', None),
            ('officer-down', 'Officer down.', 'da5e833c'),
            ('pinned', "He's pinned down!", None), ('helicopter', 'Air one down!', None),
            ('command', 'Take him down!', None), ('location', 'Suspect down there.', None),
            ('flat', 'Suspect is down a tire.', None),
        )
        with closing(sqlite3.connect(dbfile)) as db, db:
            db.executescript('PRAGMA user_version=3; CREATE TABLE audio_metadata(asset_id TEXT PRIMARY KEY, metadata_json TEXT);'
                             'CREATE TABLE pursuit_reset_audio(asset_id TEXT PRIMARY KEY,event TEXT);')
            for asset,text,native in rows:
                conf=dict(utterance_en=text,native_rule_hashes=[native] if native else [])
                doc=dict(category='dispatch_central' if native else 'police_radio',
                         metadata_status='verified_grammar_no_event_id',confirmed=conf)
                db.execute('INSERT INTO audio_metadata VALUES(?,?)',(asset,json.dumps(doc)))
            for asset, refs in (
                ('recovered', ['native:data.rpf@1ad43000:42f6722a:0']),
                ('ambiguous', ['native:data.rpf@1ad43000:42f6722a:0', 'native:data.rpf@1ad43000:da5e833c:0']),
            ):
                doc = dict(category='dispatch_central',metadata_status='unlinked_resource_subtitle',
                           confirmed=dict(utterance_en='Subject is down.'),ui_annotation=dict(
                               review_status='accepted',review_policy='single_agent',reviewers=['s'],
                               association_basis='exact_resource_text_native_grammar_match',
                               review_refs=refs,ui_relevance='caption_only',effects=[]))
                db.execute('INSERT INTO audio_metadata VALUES(?,?)',(asset,json.dumps(doc)))
            db.executemany('INSERT INTO pursuit_reset_audio VALUES(?,?)',[
                ('he-down','suspect_down'),('one-down','suspect_down')])
        catalog = PoliceCatalog(dbfile)
        self.addCleanup(catalog.close)
        for index,(asset,text,_) in enumerate(rows):
            with self.subTest(asset=asset):
                state=PoliceState()
                old=dict(confirmed=True,updatedAt=10.,startedAt=9.,occurrence=1,
                         updates=dict(location=dict(place='old')))
                state.apply(old)
                report=catalog.resolve((asset,))
                self.assertEqual(report['utterance_en'],text)
                result=state.apply(dict(report,updatedAt=12.,startedAt=11.,occurrence=2))
                if index<4:
                    self.assertEqual(result,'suspect_down')
                    self.assertIsNone(state.snapshot())
                    self.assertFalse(state._history)
                    state.apply(dict(old,updatedAt=13.))
                    self.assertIsNone(state.snapshot())
                else:
                    self.assertIsNone(result)
                    self.assertEqual(state.snapshot()['location']['place'],'old')
        self.assertNotIn('pursuit_reset',catalog.resolve(('one-subject','officer-down')))
        self.assertEqual(catalog.resolve(('recovered',))['pursuit_reset'],'suspect_down')
        self.assertNotIn('pursuit_reset',catalog.resolve(('ambiguous',)))


if __name__ == '__main__':
    unittest.main()
