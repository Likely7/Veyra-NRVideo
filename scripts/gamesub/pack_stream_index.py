"""Lossless transfer of GSSTRM02 rows into grouped offsets + packed32 postings.

All rows, including globally hot fingerprints, retain their original order.
Only immutable reference storage changes; extractor and vote policy are untouched.
"""
from pathlib import Path
import argparse
import hashlib
import json
import struct
import time
import numpy as np

HEADER=struct.Struct('<8s10I2Q')
LAYOUT=struct.Struct('<IIQ')
RECORD=np.dtype([('hash','<u4'),('library','<u4'),('track','<u4'),('anchor','<i4')])
BUCKET=np.dtype([('key','<u4'),('first','<u4')])

def read_old(path):
    path=Path(path)
    with path.open('rb')as f:
        h=list(HEADER.unpack(f.read(64)))
        if h[0]!=b'GSSTRM02'or h[1]!=2 or h[-1]+16*h[-2]!=path.stat().st_size:
            raise ValueError('expected a complete GSSTRM02 index')
        def string():
            n=struct.unpack('<I',f.read(4))[0];return f.read(n).decode('utf-8')
        libs=[string()for _ in range(h[9])];tracks=[]
        for n in range(h[10]):
            lib,samples=struct.unpack('<IQ',f.read(12));tracks.append((lib,samples,string()))
        f.seek(64);catalog=f.read(h[-1]-64)
    rows=np.memmap(path,dtype=RECORD,mode='r',offset=h[-1],shape=(h[-2],))if h[-2]else np.empty(0,RECORD)
    return h,libs,tracks,catalog,rows

def pack(source,target):
    source,target=Path(source),Path(target)
    if target.exists():raise FileExistsError(target)
    began=time.perf_counter();h,libs,tracks,catalog,rows=read_old(source)
    if not 1<=len(libs)<=8 or len(rows)>0xffffffff:raise ValueError('compact directory range exceeded')
    bits=max(1,max((t[1]//h[4]for t in tracks),default=0).bit_length())
    if bits>31 or len(tracks)>1<<(32-bits):raise ValueError('track/time do not fit losslessly in packed32')
    track_lib=np.array([t[0]for t in tracks],np.uint32)
    track_frames=np.array([t[1]//h[4]for t in tracks],np.uint64)
    keys=[];starts=[];previous_key=previous_packed=None
    for first in range(0,len(rows),1_000_000):
        r=rows[first:first+1_000_000]
        if (np.any(r['hash']>=1<<24)or np.any(r['library']>=len(libs))or
            np.any(r['track']>=len(tracks))or np.any(r['anchor']<0)):
            raise ValueError('row outside compact encoding')
        if np.any(track_lib[r['track']]!=r['library'])or np.any(r['anchor']>track_frames[r['track']]):
            raise ValueError('row differs from catalog')
        k=(r['hash']<<3)|r['library'];p=(r['track']<<bits)|r['anchor'].astype(np.uint32)
        if previous_key is not None and (int(k[0])<previous_key or(int(k[0])==previous_key and int(p[0])<previous_packed)):
            raise ValueError('source is not sorted')
        if np.any(k[1:]<k[:-1])or np.any((k[1:]==k[:-1])&(p[1:]<p[:-1])):
            raise ValueError('source is not sorted')
        change=np.flatnonzero(np.r_[previous_key is None or int(k[0])!=previous_key,k[1:]!=k[:-1]])
        keys.append(k[change]);starts.append((change+first).astype(np.uint32))
        previous_key,previous_packed=int(k[-1]),int(p[-1])
    key=np.concatenate(keys)if keys else np.empty(0,np.uint32)
    start=np.concatenate(starts)if starts else np.empty(0,np.uint32)
    buckets=np.empty(len(key)+1,BUCKET);buckets['key'][:-1]=key;buckets['first'][:-1]=start
    buckets[-1]=(0xffffffff,len(rows))
    h[0],h[1],h[-1]=b'GSSTRM03',3,80+len(catalog)
    offset=h[-1]+buckets.nbytes
    temporary=target.with_name(target.name+'.partial')
    with temporary.open('xb')as f:
        f.write(HEADER.pack(*h));f.write(LAYOUT.pack(bits,len(key),offset));f.write(catalog);buckets.tofile(f)
        for first in range(0,len(rows),1_000_000):
            r=rows[first:first+1_000_000];((r['track']<<bits)|r['anchor'].astype(np.uint32)).astype('<u4').tofile(f)
    assert temporary.stat().st_size==offset+4*len(rows)
    temporary.rename(target)
    binding=Path(str(source)+'.bindings.json')
    if binding.exists():Path(str(target)+'.bindings.json').write_bytes(binding.read_bytes())
    return dict(source_bytes=source.stat().st_size,bytes=target.stat().st_size,records=len(rows),buckets=len(key),
                anchor_bits=bits,postings_offset=offset,elapsed_seconds=time.perf_counter()-began,
                format='GSSTRM03',all_source_rows_preserved=True)

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('source',type=Path);p.add_argument('target',type=Path);a=p.parse_args()
    print(json.dumps(pack(a.source,a.target),indent=2))
