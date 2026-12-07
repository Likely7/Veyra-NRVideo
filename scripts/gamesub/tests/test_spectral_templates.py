import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import numpy as np
from scipy import signal

from gamesub.config import Config
from gamesub.fingerprint import Library, Match
from gamesub.resources import Resource, load_resources
from gamesub.spectral_templates import (BINDING_KEYS, ENTRY, FILES, FORMAT, RATE,
    SpectralReferences, decode, encode, verify)
from gamesub.target_fingerprint import TargetOptions, WaveformVerifier
from test_waveform_templates import bank as waveform_bank


def signals():
    rng=np.random.default_rng(39)
    samples=signal.sosfilt(signal.butter(3,(340,3000),btype='bandpass',fs=RATE,output='sos'),
        rng.normal(0,.07,int(1.25*RATE))).astype(np.float32)
    query=np.zeros(round(2.35*RATE),np.float32)
    start=((len(query)-round(1.21*RATE))//22)*22
    query[start:]=samples[:len(query)-start]
    return samples,query,(len(query)-start)/RATE


def spectral_bank(folder, db, packets):
    folder.mkdir()
    values=np.empty(len(packets),dtype=ENTRY)
    size=0
    with (folder/FILES[2]).open('wb') as stream:
        for i,(n,packet) in enumerate(sorted(packets.items())):
            values[i]=(n,size,len(packet));stream.write(packet);size+=len(packet)
    np.save(folder/FILES[1],values,allow_pickle=False)
    observed=dict(db.execute('SELECT key,value FROM meta'))
    meta={k:observed[k] for k in BINDING_KEYS}
    (folder/FILES[0]).write_text(json.dumps(dict(format=FORMAT,rate=RATE,**meta,tracks=len(values),packet_bytes=size)))


class ShortSpectralTemplatesTests(unittest.TestCase):
    def test_fresh_samples_are_required_and_previous_time_differences_cannot_vote(self):
        samples,query,position=signals()
        ref=decode(encode(samples));options=TargetOptions()
        view=verify(query,ref,position,.25,options)
        self.assertIsNotNone(view)
        self.assertGreaterEqual(view['fresh_first_sample'],view['fresh_boundary_sample']+12)
        self.assertGreaterEqual(view['fresh_feature_frames'],3)
        self.assertLessEqual(view['fresh_last_sample'],len(query)-12)
        self.assertGreaterEqual(view['fresh_overlap'],.08)
        self.assertIsNone(verify(query,ref,position,.04,options))
        # Preserve exactly the matching old portion while deleting everything
        # that arrived after the seed. This cannot re-confirm that seed.
        query[view['fresh_boundary_sample']:]=0
        self.assertIsNone(verify(query,ref,position,.25,options))

    def test_packet_mismatch_and_oversized_decompression_are_rejected(self):
        packet=encode(signals()[0]);self.assertEqual(decode(packet).samples,len(signals()[0]))
        for bad in (packet[:8],b'BAD!'+packet[4:],packet[:-1],packet+b'extra'):
            with self.assertRaises(ValueError):decode(bad)
        with self.assertRaises(ValueError):encode(np.ones(4*RATE))

    def populate(self,root):
        cfg=Config();database=root/'library.sqlite';old=Library(database,cfg)
        old.db.execute('INSERT INTO tracks VALUES(1,"clip","clip",1.25,"{}")')
        old.db.execute('INSERT INTO tracks VALUES(2,"long","long",2.30,"{}")')
        old.db.executemany('INSERT INTO meta VALUES(?,?)',[('resource_id','police'),('audio_revision','v1')])
        old.db.commit()
        short=signals()[0];primary=root/'wave';primary.mkdir()
        waveform=WaveformVerifier(RATE,TargetOptions())
        waveform_bank(primary,old.db,[waveform._filter(short),np.zeros(round(2.3*RATE),np.float32)])
        features=root/'spectral';spectral_bank(features,old.db,{1:encode(short)})
        old.close()
        return Resource('police',database,cfg,backend='police_target',templates=primary,spectral_templates=features)

    def test_resource_uses_spectrum_only_after_dct_failure_on_short_seed(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp);spec=self.populate(root)
            with patch('gamesub.compact_postings.CompactPostings',return_value=None), patch('gamesub.target_fingerprint.AssetReferences') as original:
                lib=spec.open()
            original.assert_not_called()
            try:
                _,query,position=signals()
                seed=Match('clip',position-.25,2.,.8,11,0,0.)
                long=Match('long',position-.25,2.,.8,11,0,0.)
                with patch.object(lib,'spectral_references',side_effect=AssertionError('spectrum called before DCT failed')):
                    evidence=lib.verify_candidate(query,2.25,seed)
                    self.assertTrue(evidence.candidate_verified)
                    self.assertNotIn('representation',lib.last_diagnostics['verification'])
                real=lib.spectral_references
                with patch.object(lib,'candidate_verifier',return_value=None), patch.object(lib,'spectral_references',wraps=real) as fn:
                    self.assertIsNone(lib.verify_candidate(query,2.25,long).discovery)
                    fn.assert_not_called()
                    evidence=lib.verify_candidate(query,2.25,seed)
                    self.assertTrue(evidence.candidate_verified)
                    self.assertTrue(evidence.can_lock)
                    self.assertEqual(evidence.discovery.audio_id,'clip')
                    self.assertEqual(evidence.discovery.matched_hash_count,0)
                    self.assertEqual(lib.last_diagnostics['verification']['representation'],'spectral')
                    fn.assert_called_once_with(1)
                with patch.object(lib,'spectral_references',side_effect=AssertionError('first stage read the spectrum')):
                    lib.last_diagnostics={'candidates':[]}
                    m=lib._verify([dict(n=1,count=11,score=11.,position=position,hits=set(),age=0.)],query,2.25)
                    self.assertEqual(m.audio_id,'clip')
            finally:
                lib.close()

    def test_binding_rejects_stale_revision_and_wrong_short_id_set(self):
        with TemporaryDirectory() as tmp:
            spec=self.populate(Path(tmp))
            with patch('gamesub.compact_postings.CompactPostings',return_value=None):
                lib=spec.open()
            try:
                self.assertIsNone(lib.spectral_references(2))
                self.assertIsNotNone(lib.spectral_references(1))
                index=spec.spectral_templates/FILES[1]
                a=np.load(index);a['track'][0]=2;np.save(index,a)
                with self.assertRaisesRegex(ValueError,'Incomplete spectral template bank'):
                    SpectralReferences(lib.db,spec.spectral_templates,RATE,lib.tracks)
                a['track'][0]=1;np.save(index,a)
                meta_path=spec.spectral_templates/FILES[0];meta=json.loads(meta_path.read_text());meta['audio_revision']='wrong'
                meta_path.write_text(json.dumps(meta))
                with self.assertRaisesRegex(ValueError,'differ from the library'):
                    SpectralReferences(lib.db,spec.spectral_templates,RATE,lib.tracks)
            finally:
                lib.close()

    def test_optional_in_older_manifests_but_required_if_configured(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp);spec=self.populate(root);index=root/'index';index.mkdir()
            for name in ('index.json','counts.npy','offsets.npy','packed.npy'):(index/name).touch()
            path=root/'resources.json';row=dict(id='police',backend='police_target',database='library.sqlite',index='index',templates='wave')
            def load(**fields):
                path.write_text(json.dumps(dict(version=1,resources=[dict(row,**fields)])))
                return load_resources(path)
            self.assertIsNone(load()[0].spectral_templates)
            self.assertEqual(load(spectral_templates='spectral')[0].spectral_templates,spec.spectral_templates.resolve())
            with self.assertRaisesRegex(FileNotFoundError,'missing spectral_templates'):
                load(spectral_templates='absent')
            with self.assertRaisesRegex(ValueError,'require the police DCT'):
                load(spectral_templates='spectral',templates=None)


if __name__=='__main__':unittest.main()
