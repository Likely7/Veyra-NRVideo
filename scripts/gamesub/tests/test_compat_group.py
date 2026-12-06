"""Shared legacy discovery is lazy, complete, view-local and nomination-only."""
from collections import OrderedDict
from concurrent.futures import ThreadPoolExecutor
from dataclasses import replace
import hashlib
import json
from pathlib import Path
import threading
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import numpy as np

from gamesub import compat_group
from gamesub.compact_postings import CompactPostings, build
from gamesub.config import Config
from gamesub.fingerprint import Library
from gamesub.multi import AudioWindow
from gamesub.priority_verify import CandidateProposal
from gamesub.resources import Resource


class Tracks:
    owners = []
    def __init__(self, *args):
        self.owners.append(threading.get_ident())
        self.maximum = 1
        self.cache = OrderedDict()
        self.closed = False
    def __getitem__(self, n):
        self.cache[n] = ('target', '', 8.)
        return self.cache[n]
    def close(self): self.closed = True


class Extractor:
    raw, target, overlap_an = object(), object(), object()
    query_cache = None
    def __init__(self): self.calls = []
    def _add(self, query, samples, extractor, shifts):
        self.calls.append((samples.copy(), extractor, shifts))
        marker = round(float(samples.mean()) * 1000)
        for shift in shifts:
            query[marker + shift].add(90)
    def _hashes(self, *args): return []


def resources():
    cfg = Config(interval=.25)
    return [Resource(name, Path('unused.sqlite'), cfg, backend='police_target',
                     index=Path('unused.index.json'), subtitles=Path('must-not-open.sqlite'),
                     police_metadata=Path('must-not-open-metadata.sqlite'),
                     templates=Path('must-not-open-templates.json'))
            for name in ('police_dispatch', 'police_officers', 'police_radio_supplement')]


class CompatGroupTest(unittest.TestCase):
    def setUp(self):
        self.patches = [patch.object(compat_group, 'CompactPostings', return_value=object()),
                        patch.object(compat_group, '_Tracks', Tracks),
                        patch.object(compat_group.native_compat, '_load_library', return_value=object())]
        for item in self.patches: item.start()
        Tracks.owners = []
    def tearDown(self):
        for item in reversed(self.patches): item.stop()

    def test_constructor_and_irrelevant_or_short_windows_do_not_open_resources(self):
        rs = resources(); provider = compat_group.LegacyPoliceProvider(rs)
        self.assertEqual(provider.complete_resources, {r.id for r in rs})
        self.assertEqual(provider.libraries, {})
        window = AudioWindow(np.ones(11025, np.float32), 11025, 1.)
        self.assertEqual(provider.propose('radio', window, rs), {})
        self.assertEqual(provider.propose('police', window, rs), {})
        self.assertEqual(Tracks.owners, [])
        provider.close()

    def test_three_libraries_share_each_feature_pass_but_keep_views_distinct(self):
        rs = resources(); provider = compat_group.LegacyPoliceProvider(rs, phase='all')
        extractor = Extractor()
        y = np.tile(np.array([.1, .3], np.float32), (round(2.35*11025), 1))
        window = AudioWindow(y, 11025, 3., 3)
        calls = []
        def candidates(lib, query, duration):
            calls.append((id(lib), {h:frozenset(ts) for h,ts in query.items()}))
            return [dict(n=1,d=0,count=len(query),score=float(len(query)),position=duration,
                         age=.1,hits={(h,t) for h,ts in query.items() for t in ts})]
        with patch.object(provider, '_extractor', return_value=extractor), patch.object(
                compat_group.TargetLibrary, '_candidates', candidates):
            result = provider.propose('police', window, rs)
        self.assertEqual(len(extractor.calls), 12)  # 4 feature passes x 3 independent views, not x 3 libraries.
        self.assertEqual(len(calls), 18)  # Raw and complete rescue x views x libraries.
        self.assertEqual(provider.last_diagnostics['feature_views'], 3)
        for rid, proposals in result.items():
            self.assertEqual(len(proposals), 6)
            self.assertTrue(all(isinstance(p, CandidateProposal) for p in proposals))
            self.assertEqual({p.view for p in proposals}, {'mid','ch0','ch1'})
            self.assertTrue(all(p.switch_evidence is None for p in proposals))
            self.assertTrue(all(row['audio_id']=='target' for p in proposals for row in p.rows))
        provider.reset(); self.assertEqual(provider.last_diagnostics, {})
        opened = list(provider.libraries.values()); provider.close(); provider.close()
        self.assertTrue(all(lib.tracks.closed for lib in opened))

    def test_default_and_standard_launcher_use_their_actual_analysis_phases(self):
        rs=resources()
        for setting,expected in ((None,(0,128,64,192)),('0',(0,128))):
            with self.subTest(setting=setting), patch.dict(compat_group.os.environ,clear=False):
                if setting is None:
                    compat_group.os.environ.pop('GAMESUB_POLICE_FAST_SCAN',None)
                else:
                    compat_group.os.environ['GAMESUB_POLICE_FAST_SCAN']=setting
                provider=compat_group.LegacyPoliceProvider(rs)
                extractor=Extractor()
                try:
                    with patch.object(provider,'_extractor',return_value=extractor), patch.object(
                            compat_group.TargetLibrary,'_candidates',return_value=[]):
                        provider.propose('police',AudioWindow(np.ones(22050,np.float32),11025,2.),rs)
                    self.assertEqual([call[2] for call in extractor.calls],[expected])
                    self.assertFalse(provider.rescue_provider.fast_scan)
                finally:
                    provider.rescue_provider.close()
                    provider.close()

    def test_primary_and_rescue_are_independent_complete_workers(self):
        rs = resources(); primary = compat_group.LegacyPoliceProvider(rs)
        rescue = primary.rescue_provider
        self.assertEqual(primary.phase, 'fast')
        self.assertEqual(rescue.phase, 'rescue')
        self.assertEqual(primary.complete_resources, rescue.complete_resources)
        self.assertIsNot(primary.lock, rescue.lock)
        self.assertEqual(rescue.minimum_interval, rs[0].config.interval)
        window = AudioWindow(np.ones(22050,np.float32)*.1,11025,2.)
        extractors = Extractor(), Extractor()
        def candidates(lib, query, duration):
            return [dict(n=1,d=0,count=len(query),score=float(len(query)),position=duration,
                         age=.1,hits={(h,t) for h,ts in query.items() for t in ts})]
        with patch.object(primary,'_extractor',return_value=extractors[0]), patch.object(
                rescue,'_extractor',return_value=extractors[1]), patch.object(
                compat_group.TargetLibrary,'_candidates',candidates):
            fast = primary.propose('police',window,rs)
            slow = rescue.propose('police',window,rs)
        self.assertEqual(len(extractors[0].calls),1)  # One ordinary extraction shared by all three libraries.
        self.assertEqual(len(extractors[1].calls),4)  # Full enhancement, independently scheduled.
        self.assertTrue(all(len(p)==1 for p in fast.values()))
        self.assertTrue(all(len(p)==1 for p in slow.values()))
        for name in primary.complete_resources:
            self.assertIsNot(primary.libraries[name].tracks, rescue.libraries[name].tracks)
        primary.close()
        self.assertFalse(rescue.closed)
        rescue.close()

    def test_switch_permission_only_comes_from_the_original_probe(self):
        from gamesub.fingerprint import Evidence, Match
        lib=SimpleNamespace(cfg=Config(),by_id={'old':2})
        rows=[dict(n=1,position=1.5)]
        window=AudioWindow(np.ones(22050,np.float32),11025,2.)
        expected=('old',1.,.25)
        guard=Evidence(discovery=Match('target',1.5,2.,.9,20,0,.1),can_switch=True)
        with patch.object(compat_group.Library,'_probe',return_value=guard) as probe:
            observed=compat_group.LegacyPoliceProvider._switch_guard(lib,window.samples,Extractor(),window,expected,rows)
        self.assertIs(observed,guard)
        self.assertEqual(probe.call_count,1)
        with patch.object(compat_group.Library,'_probe') as probe:
            observed=compat_group.LegacyPoliceProvider._switch_guard(lib,window.samples,Extractor(),window,expected,[dict(n=2,position=1.1)])
        self.assertIsNone(observed)
        probe.assert_not_called()

    def test_failure_is_not_reported_as_a_complete_empty_search(self):
        rs = resources(); provider = compat_group.LegacyPoliceProvider(rs)
        window = AudioWindow(np.ones(22050, np.float32)*.1, 11025, 2.)
        with patch.object(provider, '_extractor', return_value=Extractor()), patch.object(
                compat_group.TargetLibrary, '_candidates', side_effect=RuntimeError('retrieval failed')):
            with self.assertRaisesRegex(RuntimeError,'retrieval failed'):
                provider.propose('police', window, rs)
        provider.close()

    def test_libraries_open_lazily_in_the_discovery_owner(self):
        rs = resources(); provider = compat_group.LegacyPoliceProvider(rs)
        window = AudioWindow(np.ones(22050, np.float32)*.1, 11025, 2.)
        with patch.object(provider, '_extractor', return_value=Extractor()), patch.object(
                compat_group.TargetLibrary, '_candidates', return_value=[]), ThreadPoolExecutor(1) as pool:
            owner = pool.submit(threading.get_ident).result()
            result = pool.submit(provider.propose, 'police', window, rs).result()
        self.assertEqual(set(Tracks.owners), {owner})
        self.assertEqual(result, {r.id:() for r in rs})
        provider.close()

    def test_changed_resource_requires_reconfiguration(self):
        rs = resources(); provider = compat_group.LegacyPoliceProvider(rs)
        changed = [replace(rs[0], revision='new')]
        with self.assertRaisesRegex(ValueError,'changed'):
            provider.propose('police', AudioWindow(np.ones(22050,np.float32),11025,2.), changed)
        provider.close()

    def test_native_backend_is_required_in_the_opt_in_provider(self):
        rs = resources(); provider = compat_group.LegacyPoliceProvider(rs)
        with patch.object(compat_group.native_compat, '_load_library', return_value=None):
            with self.assertRaisesRegex(RuntimeError,'requires gamesub_compat'):
                provider.propose('police',AudioWindow(np.ones(22050,np.float32),11025,2.),rs)
        provider.close()


class CandidateOnlyIndexTest(unittest.TestCase):
    def test_bound_candidate_index_opens_without_a_second_track_index(self):
        cfg = Config(max_postings=3)
        with TemporaryDirectory() as folder:
            db, destination = Path(folder)/'tracks.sqlite', Path(folder)/'postings'
            lib = Library(db,cfg)
            lib.db.execute('INSERT INTO tracks VALUES(1,?,?,?,?)',('target','',8.,'{}'))
            lib.db.executemany('INSERT INTO fp VALUES(?,?,?)',[(1,1,2),(2,1,3),(3,1,4)])
            lib.db.commit();lib.close()
            metadata = build(db,destination,cfg,hashlib.sha256(db.read_bytes()).hexdigest())
            metadata.update(binding='metadata_sha256',metadata_bytes=db.stat().st_size,
                            metadata_sha256=hashlib.sha256(db.read_bytes()).hexdigest())
            (destination/'index.json').write_text(json.dumps(metadata))
            with self.assertRaisesRegex(ValueError,'metadata binding'):
                CompactPostings(destination,db,cfg)
            index = CompactPostings(destination,db,cfg,candidate_only=True)
            self.assertEqual(index.lookup(2).tolist(),[[1,3]])
            self.assertIsNone(index.track_postings)
            with self.assertRaisesRegex(ValueError,'all source postings'):
                index.reference_rows(1,0,10)
            del index  # release Windows file mappings before removing the fixture


if __name__=='__main__':unittest.main()
