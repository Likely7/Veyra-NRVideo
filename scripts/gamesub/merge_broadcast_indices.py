"""Merge complete music/radio GSSTRM02 indices, without decoding or extracting their source audio again."""
import argparse
import json
from pathlib import Path
import struct
import sys
import tempfile

import numpy as np

HEADER=struct.Struct('<8s10I2Q')
RECORD=np.dtype([('hash','<u4'),('library','<u4'),('track','<u4'),('anchor','<i4')])

def read_single(path,rid):
    path=Path(path)
    b=json.loads(Path(str(path)+'.bindings.json').read_text('utf-8'))
    if b.get('_coverage',{}).get('kind')!='full' or not b.get(rid):
        raise ValueError(f'{rid}: expected complete source coverage')
    resource=b.get('_resources',{}).get(rid) or b.get('_'+rid)
    if not resource or not resource.get('catalog_sha256'):
        raise ValueError(f'{rid}: missing installed catalog digest')
    with path.open('rb') as f:
        def u32():return struct.unpack('<I',f.read(4))[0]
        def string():return f.read(u32()).decode()
        h=HEADER.unpack(f.read(64))
        if h[0]!=b'GSSTRM02' or h[1]!=2 or h[9]!=1 or string()!=rid or h[-1]+h[-2]*16!=path.stat().st_size:
            raise ValueError(f'{rid}: resource/header/size mismatch')
        tracks=[]
        for _ in range(h[10]):
            lib,samples=struct.unpack('<IQ',f.read(12));aid=string()
            if lib: raise ValueError('non-single-library track')
            tracks.append((aid,samples))
        if (f.tell()+7)//8*8!=h[-1] or len({t[0] for t in tracks})!=len(tracks):
            raise ValueError('invalid native catalog')
    return h,tracks,np.memmap(path,dtype=RECORD,mode='r',offset=h[-1],shape=(h[-2],)),resource,b[rid]

def merge(music,radio,output):
    output=Path(output);bindings=Path(str(output)+'.bindings.json')
    if output.exists() or bindings.exists(): raise FileExistsError(output)
    output.parent.mkdir(parents=True,exist_ok=True)
    names=('music','radio');parts=[read_single(p,r) for p,r in zip((music,radio),names)]
    a,b=parts
    if a[0][:9]!=b[0][:9]:raise ValueError('different fingerprint rules')
    def text(s):
        v=s.encode();return struct.pack('<I',len(v))+v
    blob=b''.join(text(n) for n in names)
    blob+=b''.join(struct.pack('<IQ',k,samples)+text(aid)
                   for k,(_,tracks,*rest) in enumerate(parts) for aid,samples in tracks)
    blob+=bytes((-len(blob))%8)
    ntracks=len(a[1])+len(b[1]);nrecords=len(a[2])+len(b[2])
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        dst=Path(tmp)/'index'
        with dst.open('wb') as f:
            f.write(HEADER.pack(*a[0][:9],2,ntracks,nrecords,64+len(blob)));f.write(blob)
            # Contiguous hash ranges give bounded memory and sort only across
            # catalogs. On equal hash put music first (library 0).
            prev=[0,0]
            maximum=max(int(v[2][-1]['hash']) for v in parts if len(v[2]))
            for high in range(4096,maximum+4097,4096):
                stop=[int(v[2]['hash'].searchsorted(high)) for v in parts]
                x,y=[v[2][i:j] for v,i,j in zip(parts,prev,stop)];prev=stop
                if not(len(x) or len(y)):continue
                z=np.empty(len(x)+len(y),dtype=RECORD)
                k=np.arange(len(y))+np.searchsorted(x['hash'],y['hash'],side='right')
                keep=np.ones(len(z),dtype=bool);keep[k]=False
                z[keep]=x;z[k]=y;z['track'][k]+=len(a[1]);z['library'][k]=1;z.tofile(f)
        assert dst.stat().st_size==64+len(blob)+16*nrecords
        meta=dict(_coverage=dict(kind='full',tracks=ntracks,sample_rate=a[0][2]),_resources={})
        for rid,v in zip(names,parts):
            meta[rid]=v[-1];meta['_resources'][rid]=v[-2]
        marker=Path(tmp)/'bindings';marker.write_text(json.dumps(meta,indent=2)+'\n')
        dst.rename(output);marker.rename(bindings)
    return dict(tracks=ntracks,records=nrecords,bytes=output.stat().st_size)

if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    for k in ('music','radio','output'):ap.add_argument('--'+k,type=Path,required=True)
    print(json.dumps(merge(**vars(ap.parse_args()))))
