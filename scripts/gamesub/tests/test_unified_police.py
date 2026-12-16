"""Public source identity must not pool or duplicate acoustic variants."""
from collections import Counter, defaultdict
from contextlib import closing
from dataclasses import replace
import json
from pathlib import Path
import sqlite3
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

import numpy as np

from gamesub.config import Config
from gamesub.fingerprint import Evidence, Match
from gamesub.live import Display, Engine
from gamesub.police_metadata import PoliceCatalog
from gamesub.resources import Resource, load_resources
from gamesub.target_fingerprint import TargetLibrary, TargetOptions
from gamesub.unified_fingerprint import IDENTITY, UnifiedTargetLibrary


def fixture(root):
    cfg = Config(interval=.25, max_postings=1000)
    path = root/'fingerprints.sqlite'
    with closing(sqlite3.connect(path)) as db, db:
        db.executescript('''
        CREATE TABLE meta(key TEXT PRIMARY KEY,value TEXT);
        CREATE TABLE tracks(n INTEGER PRIMARY KEY,id TEXT UNIQUE,title TEXT,duration REAL,info TEXT);
        CREATE TABLE fp(h INTEGER,n INTEGER,t INTEGER,PRIMARY KEY(h,n,t)) WITHOUT ROWID;
        CREATE TABLE cue(n INTEGER,a REAL,b REAL,src TEXT,zh TEXT,speaker TEXT);
        CREATE TABLE reference_sources(n INTEGER PRIMARY KEY,source_asset_id TEXT,canonical_source_id TEXT,variant TEXT,chain TEXT,voice_group TEXT);
        CREATE TABLE reference_aliases(variant TEXT,source_asset_id TEXT,n INTEGER,canonical_source_id TEXT);
        CREATE TABLE source_aliases(source_asset_id TEXT PRIMARY KEY,canonical_source_id TEXT);
        CREATE INDEX source_canonical ON source_aliases(canonical_source_id);
        ''')
        db.executemany('INSERT INTO meta VALUES(?,?)', [('fingerprint',cfg.signature()), ('reference_identity',IDENTITY)])
        for n, source, public, variant in [(1,'B','A','raw'),(2,'C','A','generic'),(3,'D','D','raw'),(4,'E','E','raw')]:
            db.execute('INSERT INTO tracks VALUES(?,?,?,?,?)',(n,variant+':'+source,source,4.,'{"source_kind":"police"}'))
            db.execute('INSERT INTO reference_sources VALUES(?,?,?,?,?,?)',(n,source,public,variant,variant,'police_radio'))
            db.execute('INSERT INTO reference_aliases VALUES(?,?,?,?)',(variant,source,n,public))
        db.executemany('INSERT INTO source_aliases VALUES(?,?)',[('A','A'),('B','A'),('C','A'),('D','D'),('E','E')])
    rng=np.random.default_rng(138)
    refs={name:rng.normal(0,.1,4*cfg.rate).astype('float32') for name in ['raw:B','generic:C','raw:D','raw:E']}
    lib=UnifiedTargetLibrary(path,cfg,references=lambda aid:refs[aid])
    return lib,refs,path


def row(n,count=12,position=2.):
    return dict(n=n,count=count,score=float(count),position=position,age=.01,d=0,hits={(i,i) for i in range(count)})


def verified(query, reference, position):
    return dict(position=position,correlation=.9,short_reference=False,can_confirm=True)


class UnifiedPoliceTest(unittest.TestCase):
    def setUp(self):
        self.tmp=TemporaryDirectory();self.root=Path(self.tmp.name)
        self.lib,self.refs,self.path=fixture(self.root)
        self.lib.verifier=Mock(side_effect=verified)
        self.lib.last_diagnostics=dict(candidates=[],ambiguous=False)

    def tearDown(self):
        self.lib.close();self.tmp.cleanup()

    def test_requires_explicit_identity_marker_and_legacy_is_unchanged(self):
        old=TargetLibrary(self.path,self.lib.cfg,references=self.lib.references)
        old.verifier=Mock(side_effect=verified);old.last_diagnostics=dict(candidates=[],ambiguous=False)
        try:
            match=old._verify([row(1),row(2,11)],np.ones(8),10.)
            self.assertIsNone(match)  # unmodified legacy per-reference margin
            self.assertFalse(hasattr(old,'identities'))
        finally:old.close()
        with closing(sqlite3.connect(self.path)) as db, db:db.execute("DELETE FROM meta WHERE key='reference_identity'")
        with self.assertRaisesRegex(ValueError,'marker'):UnifiedTargetLibrary(self.path,self.lib.cfg)

    def test_variants_are_verified_independently_then_grouped_before_margin(self):
        result=self.lib._verify([row(1,12),row(2,11),row(3,6)],np.ones(8),10.)
        self.assertEqual(result.audio_id,'A');self.assertEqual(result.reference_id,'raw:B')
        self.assertEqual(result.variant,'raw');self.assertEqual(result.matched_hash_count,12)
        self.assertEqual(result.runner_up,6);self.assertEqual(self.lib.verifier.call_count,3)
        self.assertEqual(self.lib.last_diagnostics['verified_source_positions'],2)

    def test_variant_votes_are_not_added_to_beat_an_independent_source(self):
        result=self.lib._verify([row(1,10),row(2,10),row(3,9)],np.ones(8),10.)
        self.assertIsNone(result);self.assertTrue(self.lib.last_diagnostics['ambiguous'])

    def test_different_positions_of_same_source_remain_ambiguous(self):
        self.assertIsNone(self.lib._verify([row(1,12,1.),row(2,11,2.)],np.ones(8),10.))
        self.assertTrue(self.lib.last_diagnostics['ambiguous'])

    def test_failed_stronger_variant_cannot_hide_verified_weaker_variant(self):
        def check(query,reference,position):
            return None if reference is self.refs['raw:B'] else verified(query,reference,position)
        self.lib.verifier=Mock(side_effect=check)
        result=self.lib._verify([row(1,20),row(2,12),row(3,6)],np.ones(8),10.)
        self.assertEqual(result.reference_id,'generic:C');self.assertEqual(result.matched_hash_count,12)

    def test_candidate_limit_counts_sources_without_discarding_variants(self):
        self.lib.options=replace(self.lib.options,candidate_limit=2)
        result=self.lib._limit_candidates([row(1,20),row(2,19),row(3,18),row(4,17)])
        self.assertEqual([r['n'] for r in result],[1,2,3])

    def test_catalog_preserves_sparse_track_numbers_and_public_representatives(self):
        with closing(sqlite3.connect(self.path)) as db, db:
            db.execute("UPDATE tracks SET n=20002,title='语音',duration=3.125 WHERE n=2")
            db.execute("UPDATE reference_sources SET n=20002 WHERE n=2")
        lib=UnifiedTargetLibrary(self.path,self.lib.cfg)
        try:
            self.assertEqual(list(lib.tracks),[1,3,4,20002])
            self.assertEqual(lib.by_id['A'],1)
            self.assertEqual(lib.by_id['generic:C'],20002)
            self.assertEqual(lib.tracks[20002],('generic:C','语音',3.125))
            self.assertEqual(lib.track_duration(20002),3.125)
            self.assertEqual(lib.catalog.representative(20002),1)
            self.assertEqual(lib.identities[20002],('A','generic'))
            with self.assertRaises(KeyError):
                lib.track_duration(2)
        finally:
            lib.close()

    def test_compact_global_votes_select_one_variant_and_keep_real_runner(self):
        query={((k+1)<<6)|1:{20+7*k} for k in range(12)}
        def lookup(h):
            k=(h>>6)-1;t=20+7*k+43
            return np.array([(1,t),(2,t)]+([(3,t)] if k>=8 else []),dtype='u4')
        index=SimpleNamespace(lookup=Mock(side_effect=lookup))
        self.lib.posting_index=index
        votes,scores=self.lib._votes(query)
        self.assertEqual(scores[1,43],12);self.assertEqual(scores[3,43],4)
        self.assertEqual(len(votes.get((1,43))),12)
        self.assertEqual(index.lookup.call_count,12)  # one index pass, all variants together
        found=self.lib._probe(np.ones(round(2.35*self.lib.cfg.rate)),10.,None,None,
                              lambda y:[(next(iter(ts)),h) for h,ts in query.items()]).discovery
        self.assertEqual(found.audio_id,'A');self.assertEqual(found.runner_up,4)

    def test_prior_continuation_is_public_and_retains_selected_reference(self):
        query={((k+1)<<6)|1:{20+7*k} for k in range(12)}
        def lookup(h):
            k=(h>>6)-1;t=20+7*k+43
            return np.array([(2,t)],dtype='u4')
        self.lib.posting_index=SimpleNamespace(lookup=lookup)
        duration=2.35;position=43*256/self.lib.cfg.rate+duration
        evidence=self.lib._probe(np.ones(round(duration*self.lib.cfg.rate)),10.,('A',position),.25,
                                lambda y:[(next(iter(ts)),h) for h,ts in query.items()])
        self.assertEqual(evidence.continuation.audio_id,'A')
        self.assertEqual(evidence.continuation.reference_id,'generic:C')

    def test_pending_verification_uses_the_exact_reference_id(self):
        reference=self.refs['generic:C'];rate=self.lib.cfg.rate
        position=1.70;length=round(self.lib.cfg.window*rate);origin=round(position*rate)-length
        query=np.zeros(length,'float32');query[-origin:]=reference[:length+origin]
        seed=Match('A',1.45,100.,1.,12,0,.01,'generic:C','generic')
        self.lib.references=Mock(side_effect=lambda aid:self.refs[aid])
        evidence=self.lib.verify_candidate(query,100.25,seed)
        self.assertIsNotNone(evidence.discovery);self.assertEqual(evidence.discovery.audio_id,'A')
        self.assertEqual(evidence.discovery.reference_id,'generic:C')
        self.lib.references.assert_called_once_with('generic:C')
        with self.assertRaisesRegex(ValueError,'differs'):
            self.lib.verify_candidate(query,100.25,replace(seed,reference_id='raw:D'))

    def test_subtitles_use_canonical_or_unambiguous_original_alias(self):
        self.lib.subtitle_db=sqlite3.connect(':memory:')
        self.lib.subtitle_db.execute('CREATE TABLE subtitle_cue(audio_id,a,b,src,zh,speaker)')
        cue=(0.,4.,'Hello.','你好。','Officer')
        self.lib.subtitle_db.execute('INSERT INTO subtitle_cue VALUES(?,?,?,?,?,?)',('B',*cue))
        self.assertEqual(self.lib.cues('A'),[cue]);self.assertEqual(self.lib.cues('C'),[cue])
        self.lib.cues.cache_clear()
        self.lib.subtitle_db.execute('INSERT INTO subtitle_cue VALUES(?,?,?,?,?,?)',('C',0.,4.,'Different.','不同。','Officer'))
        self.assertEqual(self.lib.cues('A'),[]);self.assertIn('A',self.lib.subtitle_conflicts)
        self.lib.cues.cache_clear()
        self.lib.subtitle_db.execute('INSERT INTO subtitle_cue VALUES(?,?,?,?,?,?)',('A',*cue))
        self.assertEqual(self.lib.cues('A'),[cue])

    def test_metadata_uses_public_aliases_without_internal_suffixes(self):
        catalog=PoliceCatalog.__new__(PoliceCatalog);catalog.resolve=Mock(return_value={'confirmed':True})
        catalog.for_track(self.lib,'generic:C')
        catalog.resolve.assert_called_once_with(('A','B','C'))

    def test_conflicting_subtitles_do_not_keep_an_entire_session_of_ids(self):
        self.lib.subtitle_db=sqlite3.connect(':memory:')
        self.lib.subtitle_db.execute('CREATE TABLE subtitle_cue(audio_id,a,b,src,zh,speaker)')
        self.lib.subtitle_db.executemany('INSERT INTO subtitle_cue VALUES(?,?,?,?,?,?)',
            [('B',0.,4.,'One.','',''),('C',0.,4.,'Two.','','')])
        # Focus the stress on retaining new conflicts rather than the fixture DB size.
        self.lib.source_aliases_for=lambda aid:(aid,'B','C')
        for i in range(1024):
            self.assertEqual(self.lib.cues(f'police:{i}'),[])
        self.assertLessEqual(len(self.lib.subtitle_conflicts),128)
        self.assertIn('police:1023',self.lib.subtitle_conflicts)
        self.assertNotIn('police:0',self.lib.subtitle_conflicts)

    def test_explicit_subtitle_source_keeps_one_complete_conflicting_alias_set(self):
        self.lib.subtitle_db=sqlite3.connect(':memory:')
        self.lib.subtitle_db.executescript('CREATE TABLE subtitle_cue(audio_id,a,b,src,zh,speaker);'
            'CREATE TABLE subtitle_sources(canonical_source_id PRIMARY KEY,source_asset_id,selection);')
        first=(0.,2.,'Hello.','你好。','Officer');second=(2.,4.,'Stop.','停下。','Officer')
        self.lib.subtitle_db.executemany('INSERT INTO subtitle_cue VALUES(?,?,?,?,?,?)',
            [('B',*first),('B',*second),('C',0.,4.,'Other.','另一套。','Officer')])
        self.lib.subtitle_db.execute('INSERT INTO subtitle_sources VALUES(?,?,?)',('A','B','lexical_alias_fallback'))
        self.assertEqual(self.lib.cues('A'),[first,second])
        self.lib.cues.cache_clear()
        self.lib.subtitle_db.execute("UPDATE subtitle_sources SET source_asset_id='D'")
        with self.assertRaisesRegex(ValueError,'alias group'):self.lib.cues('A')

    def test_variant_switch_does_not_reload_or_repeat_subtitles(self):
        self.lib.subtitle_db=sqlite3.connect(':memory:')
        self.lib.subtitle_db.execute('CREATE TABLE subtitle_cue(audio_id,a,b,src,zh,speaker)')
        self.lib.subtitle_db.execute('INSERT INTO subtitle_cue VALUES(?,?,?,?,?,?)',('A',0.,4.,'Hello.','你好。','Officer'))
        self.lib.cues=Mock(wraps=self.lib.cues)
        self.lib.verify_candidate=None
        self.lib.evidence=Mock(side_effect=[Evidence(Match('A',1.5,100.,1.,12,0,0.,'raw:B','raw')),
            Evidence(Match('A',1.75,100.25,1.,12,0,0.,'generic:C','generic')),
            Evidence(Match('A',2.,100.5,1.,12,0,0.,'raw:B','raw'))])
        display=Display();engine=Engine(self.lib,display);audio=np.ones(self.lib.cfg.rate,'float32')*.1
        for end in [100.,100.25,100.5]:engine.step(audio,end)
        self.assertEqual(display.line.state,'LOCKED');self.assertEqual(display.line.audio_id,'A')
        self.assertEqual(display.line.revision,1);self.assertEqual(display.line.match.reference_id,'raw:B')
        self.lib.cues.assert_called_once_with('A')
        self.assertEqual(len(display.cues),1);self.assertEqual(engine.police_occurrence,0)

    def test_resource_opens_one_unified_backend_with_existing_template_binding(self):
        index=SimpleNamespace(track_postings=None,meta={})
        with patch('gamesub.compact_postings.CompactPostings',return_value=index) as index_open, \
             patch('gamesub.waveform_templates.TemplateReferences',return_value=self.lib.references):
            resource=Resource('police',self.path,self.lib.cfg,backend='police_unified',
                              index=self.root/'postings',templates=self.root/'templates')
            library=resource.open()
            try:self.assertIsInstance(library,UnifiedTargetLibrary);self.assertEqual(index_open.call_count,1)
            finally:library.close()

    def test_manifest_accepts_one_unified_resource_with_spectral_templates(self):
        from gamesub.resource_files import POSTING_FILES, TEMPLATE_FILES
        for folder,names in [('postings',POSTING_FILES),('templates',TEMPLATE_FILES),('spectral',TEMPLATE_FILES)]:
            directory=self.root/folder;directory.mkdir()
            for name in names:(directory/name).touch()
        manifest=self.root/'resources.json'
        manifest.write_text(json.dumps(dict(version=1,resources=[dict(id='police',backend='police_unified',
            database=self.path.name,index='postings',templates='templates',spectral_templates='spectral',
            config=vars(self.lib.cfg))])))
        resources=load_resources(manifest)
        self.assertEqual(len(resources),1);self.assertEqual(resources[0].backend,'police_unified')


if __name__=='__main__':unittest.main()
