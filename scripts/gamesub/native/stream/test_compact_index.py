"""GSSTRM02/03 candidate and vote equality, encoding boundaries and bad files."""
from pathlib import Path
import os
import struct
import sys
import tempfile
import unittest
import numpy as np

HERE=Path(__file__).resolve().parent
SOURCE=HERE.parents[1]
sys.path.insert(0,str(SOURCE))
sys.path.insert(0,str(SOURCE/'python'))
from gamesub.stream_native import StreamIndex,StreamIndexBuilder,StreamNativeError,_library_path
from test_stream_native import speech
from pack_stream_index import pack,HEADER,LAYOUT

def select(path):os.environ['GAMESUB_STREAM_NATIVE_DLL']=str(path.resolve())

class CompactTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name);self.old=self.root/'v2';self.new=self.root/'v3'
        self.candidate=self.legacy=_library_path()
        self.x,self.y=speech(729),speech(37)
        select(self.legacy)
        with StreamIndexBuilder(self.old,chunk_records=37)as b:
            for n in range(4):b.add_track('music','repeat'+str(n),self.x)
            b.add_track('radio','voice',self.x)
            b.add_track('radio','other',self.y)
            b.add_track('radio','silence',np.zeros(11025,np.float32));b.finish()
        pack(self.old,self.new)

    def test_each_window_candidates_and_diagnostics_equal(self):
        from contextlib import ExitStack
        with ExitStack()as stack:
            indices=[]
            for dll,path in [(self.legacy,self.old),(self.candidate,self.new)]:
                select(dll);indices.append(stack.enter_context(StreamIndex(path)))
            self.assertEqual(indices[0].catalog,indices[1].catalog)
            for cap in (2,240):
                sessions=[stack.enter_context(i.new_session(max_postings=cap,min_votes=6))for i in indices]
                pcm=np.concatenate((self.x,self.y,np.zeros(3*11025,np.float32),self.x[123:]))
                for first in range(0,len(pcm),2756):
                    part=pcm[first:first+2756]
                    for s in sessions:s.push(part)
                    self.assertEqual(sessions[0].query(),sessions[1].query())
                    self.assertEqual(sessions[0].diagnostics,sessions[1].diagnostics)
                for s in sessions:s.reset()
                noise=np.random.default_rng(79).normal(0,.2,33075).astype('float32')
                for s in sessions:s.push(noise)
                self.assertEqual(sessions[0].query(),sessions[1].query())
                self.assertEqual(sessions[0].diagnostics,sessions[1].diagnostics)

    def test_compact_layout_rejects_truncation_bad_bits_offsets_and_directory(self):
        raw=self.new.read_bytes();h=HEADER.unpack(raw[:64]);select(self.candidate)
        damaged=[raw[:-1],raw+b'x',raw[:64],raw[:64]+struct.pack('<I',0)+raw[68:],
                 raw[:72]+struct.pack('<Q',len(raw)+8)+raw[80:]]
        # First group cannot start after row zero.
        damaged.append(raw[:h[-1]+4]+struct.pack('<I',1)+raw[h[-1]+8:])
        for n,data in enumerate(damaged):
            p=self.root/str(n);p.write_bytes(data)
            with self.subTest(n=n),self.assertRaises(StreamNativeError):StreamIndex(p)

    def test_empty_postings_preserve_complete_catalog(self):
        select(self.legacy);old=self.root/'empty';new=self.root/'empty-packed'
        with StreamIndexBuilder(old)as b:b.add_track('radio','silent',np.zeros(4096,np.float32));b.finish()
        pack(old,new);select(self.candidate)
        with StreamIndex(new)as i,i.new_session()as s:
            self.assertEqual(i.catalog,{'radio':['silent']});s.push(self.x)
            self.assertEqual(s.query(),{'radio':[]})

    def test_long_positions_and_32bit_packing_boundary(self):
        # Independent literal rows at both sides of the old ~95s frame range.
        # Last row reaches the exact packed32 limit (track=8191, frame=524287).
        old=self.root/'literal';new=self.root/'literal-packed'
        def text(s):return struct.pack('<I',len(s))+s
        cat=text(b'radio')+b''.join(struct.pack('<IQ',0,524287*256)+text(str(n).encode())for n in range(8192))
        cat+=bytes((-len(cat))%8)
        rows=[(0x125602,0,0,4095),(0x125602,0,0,4096),(0x125602,0,0,311445),(0x125602,0,8191,524287)]
        head=(b'GSSTRM02',2,11025,512,256,2,2,6,2,1,8192,len(rows),64+len(cat))
        old.write_bytes(HEADER.pack(*head)+cat+b''.join(struct.pack('<IIIi',*r)for r in rows))
        result=pack(old,new);self.assertEqual(result['anchor_bits'],19)
        raw=new.read_bytes();_,_,offset=LAYOUT.unpack(raw[64:80])
        p=struct.unpack('<4I',raw[offset:]);self.assertEqual(p,(4095,4096,311445,0xffffffff))
        select(self.candidate)
        with StreamIndex(new)as i:self.assertEqual(len(i.track_ids('radio')),8192)
        # One more track exceeds packed32: fail explicitly rather than truncate.
        head=list(head);head[10]+=1
        # Rebuild catalog, avoiding padding being interpreted as a track.
        cat=text(b'radio')+b''.join(struct.pack('<IQ',0,524287*256)+text(str(n).encode())for n in range(8193));cat+=bytes((-len(cat))%8)
        head[-1]=64+len(cat);bad=self.root/'too-many';bad.write_bytes(HEADER.pack(*head)+cat+b''.join(struct.pack('<IIIi',*r)for r in rows))
        with self.assertRaisesRegex(ValueError,'losslessly'):pack(bad,self.root/'must-not-exist')

if __name__=='__main__':unittest.main()
