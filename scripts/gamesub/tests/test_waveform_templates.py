import json
import math
from pathlib import Path
import sqlite3
import struct
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
import zlib

import numpy as np

from gamesub.target_fingerprint import TargetOptions,WaveformVerifier
from gamesub.config import Config
from gamesub.fingerprint import Library
from gamesub.resources import Resource,load_resources
from gamesub.waveform_templates import ENTRY,FILTER,FORMAT,HEADER,RATE,FilteredReference,TemplateReferences,decode,encode


def bank(root, db, signals):
    entries=np.zeros(len(signals)+1,dtype=ENTRY);size=0
    with (root/'packets.bin').open('wb') as stream:
        for n,x in enumerate(signals,1):
            packet=encode(x);entries[n]=(size,len(packet));stream.write(packet);size+=len(packet)
    np.save(root/'entries.npy',entries)
    meta=dict(db.execute('SELECT key,value FROM meta'))
    (root/'templates.json').write_text(json.dumps(dict(format=FORMAT,filter=FILTER,rate=RATE,
        tracks=len(signals),max_track=len(signals),packet_bytes=size,**meta)))


class WaveformTemplatesTests(unittest.TestCase):
    def test_filter_is_not_applied_twice_and_queries_remain_filtered(self):
        verifier=WaveformVerifier(RATE,TargetOptions())
        x=np.random.default_rng(17).normal(size=RATE)
        filtered=verifier._filter(x)
        template=decode(encode(filtered),max_samples=len(x))
        self.assertIsInstance(template,FilteredReference)
        np.testing.assert_array_equal(verifier._filter(template),np.asarray(template))
        self.assertFalse(np.allclose(verifier._filter(np.asarray(template)),template))
        np.testing.assert_array_equal(verifier._filter(x),filtered)

    def test_codec_uses_exact_two_second_boundary(self):
        rng=np.random.default_rng(4)
        for n,shape in [(RATE,(176,176)),(2*RATE-1,(176,176)),(2*RATE,(352,2)),(3*RATE+7,(352,2))]:
            packet=encode(rng.normal(0,.04,n))
            magic,kind,levels,width,length,blocks,keep,bits=HEADER.unpack_from(packet)
            self.assertEqual((width,keep),shape)
            y=decode(packet,max_samples=n)
            self.assertEqual(len(y),n);self.assertTrue(np.isfinite(y).all())

    def test_corrupt_and_oversized_packets_are_rejected(self):
        packet=encode(np.ones(RATE)*.1)
        for bad in [packet[:7],b'BAD!'+packet[4:],packet[:-1],packet+b'extra']:
            with self.assertRaises(ValueError):decode(bad,max_samples=RATE)
        with self.assertRaises(ValueError):decode(packet,max_samples=RATE-1)
        header=list(HEADER.unpack_from(packet));header[3]=0
        with self.assertRaises(ValueError):decode(HEADER.pack(*header)+packet[HEADER.size:],max_samples=RATE)
        header=list(HEADER.unpack_from(packet));header[5]+=1
        with self.assertRaises(ValueError):decode(HEADER.pack(*header)+packet[HEADER.size:],max_samples=RATE)

    def test_bank_binding_missing_entries_and_close(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp);db=sqlite3.connect(':memory:')
            db.executescript('CREATE TABLE meta(key TEXT,value TEXT); CREATE TABLE tracks(n INTEGER PRIMARY KEY,id TEXT,duration REAL);')
            db.executemany('INSERT INTO meta VALUES(?,?)',[('resource_id','test'),('audio_revision','v1'),('fingerprint','sig')])
            db.execute('INSERT INTO tracks VALUES(1,"a",1.0)')
            bank(root,db,[np.random.default_rng(3).normal(0,.03,RATE)])
            reader=TemplateReferences(db,root,RATE)
            self.assertEqual(len(reader('a')),RATE);self.assertIs(reader('a'),reader('a'))
            self.assertIsNone(reader('other'));reader.close()
            with self.assertRaises(ValueError):TemplateReferences(db,root,8000)
            db.execute('UPDATE meta SET value="v2" WHERE key="audio_revision"')
            with self.assertRaises(ValueError):TemplateReferences(db,root,RATE)
            db.execute('UPDATE meta SET value="v1" WHERE key="audio_revision"')
            entries=np.load(root/'entries.npy');entries[1]['bytes']=0;np.save(root/'entries.npy',entries)
            reader=TemplateReferences(db,root,RATE)
            try:
                with self.assertRaisesRegex(ValueError,'Missing waveform template'):reader('a')
            finally:reader.close();db.close()

    def test_resource_opens_templates_without_constructing_an_asset_decoder(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp);cfg=Config();path=root/'library.sqlite';old=Library(path,cfg)
            old.db.execute('INSERT INTO tracks VALUES(1,"clip","clip",1.0,"{}")')
            old.db.executemany('INSERT INTO meta VALUES(?,?)',[('resource_id','test'),('audio_revision','v1')])
            old.db.commit();bank(root,old.db,[np.ones(RATE)*.03]);old.close()
            spec=Resource('test',path,cfg,backend='police_target',templates=root)
            with patch('gamesub.compact_postings.CompactPostings',return_value=None),patch('gamesub.target_fingerprint.AssetReferences') as assets:
                lib=spec.open()
                try:self.assertIsInstance(lib.references('clip'),FilteredReference)
                finally:lib.close()
                assets.assert_not_called()

    def test_resource_manifest_reports_missing_templates_and_rejects_dual_sources(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp);db=root/'db';db.touch();index=root/'index';index.mkdir();template=root/'template';template.mkdir()
            for name in ('index.json','counts.npy','offsets.npy','packed.npy'):(index/name).touch()
            path=root/'resources.json';row=dict(id='police',backend='police_target',database='db',index='index',templates='template')
            path.write_text(json.dumps(dict(version=1,resources=[row])))
            issues=[];self.assertEqual(load_resources(path,issues=issues),[])
            self.assertEqual({r['part'] for r in issues},{'templates'})
            row['references']='source';path.write_text(json.dumps(dict(version=1,resources=[row])))
            with self.assertRaisesRegex(ValueError,'Choose waveform templates'):load_resources(path)


if __name__=='__main__':unittest.main()
