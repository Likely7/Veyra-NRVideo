"""Encode short police references for offline second-pass spectral confirmation."""
import argparse
from concurrent.futures import ProcessPoolExecutor
import json
import os
from pathlib import Path
import shutil
import sqlite3
import sys
from tempfile import mkdtemp

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
PYTHON = Path(__file__).resolve().parent/'python'
sys.path.insert(0,str(PYTHON if (PYTHON/'gamesub').is_dir() else ROOT))
from gamesub.resources import load_resources
from gamesub.spectral_templates import (BINDING_KEYS, ENTRY, FILES, FORMAT, RATE,
    SHORT_SECONDS, SpectralReferences, decode, encode)
from gamesub.target_fingerprint import AssetReferences


def build_bank(spec, output):
    dest=output/spec.id
    with sqlite3.connect(spec.database.as_uri()+'?mode=ro',uri=True) as db:
        observed=dict(db.execute('SELECT key,value FROM meta'))
        binding={k:observed[k] for k in BINDING_KEYS}
        if binding['resource_id']!=spec.id:
            raise ValueError(f'Resource ID does not match its fingerprint database: {spec.id}')
        rows=db.execute('SELECT n,id,duration FROM tracks WHERE duration>0 AND duration<? ORDER BY n',(SHORT_SECONDS,)).fetchall()
        tracks={n:(aid,aid,seconds) for n,aid,seconds in rows}
        if dest.is_dir():
            bank=SpectralReferences(db,dest,RATE,tracks)
            bank.close()
            return spec.id,len(rows),(dest/FILES[2]).stat().st_size
        # Publish the entire new bank directory together. A failed encoder
        # cannot replace an existing bank or leave a loadable partial one.
        temporary=Path(mkdtemp(prefix=f'.{spec.id}-',dir=output))
        try:
            references=AssetReferences(db,spec.references,RATE)
            entries=np.empty(len(rows),dtype=ENTRY)
            offset=0
            with (temporary/FILES[2]).open('xb') as stream:
                for i,(n,aid,_) in enumerate(rows):
                    raw=references(aid)
                    if raw is None:
                        raise ValueError(f'Short reference missing: {aid}')
                    packet=encode(raw)
                    if decode(packet).samples!=len(raw):
                        raise ValueError(f'Spectral template length differs: {aid}')
                    entries[i]=(n,offset,len(packet))
                    stream.write(packet);offset+=len(packet)
                    if (i+1)%4000==0:
                        print(f'{spec.id}: {i+1}/{len(rows)} short references',flush=True)
                stream.flush();os.fsync(stream.fileno())
            np.save(temporary/FILES[1],entries,allow_pickle=False)
            manifest=dict(format=FORMAT,rate=RATE,**binding,tracks=len(rows),packet_bytes=offset)
            (temporary/FILES[0]).write_text(json.dumps(manifest,indent=2)+'\n',encoding='utf-8')
            bank=SpectralReferences(db,temporary,RATE,tracks)
            bank.close()
            temporary.rename(dest)
        finally:
            if temporary.exists():shutil.rmtree(temporary)
    return spec.id,len(rows),offset


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--resources',type=Path,required=True,help='Development manifest with original references paths')
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--workers',type=int,choices=(1,2),default=2)
    args=parser.parse_args()
    specs=[r for r in load_resources(args.resources) if r.backend=='police_target']
    if not specs or any(r.references is None or r.config.rate!=RATE for r in specs):
        parser.error('Use police development resources with original references and 11025 Hz matching')
    args.output.mkdir(parents=True,exist_ok=True)
    with ProcessPoolExecutor(max_workers=args.workers) as pool:
        jobs=[pool.submit(build_bank,r,args.output) for r in specs]
        for job in jobs:
            rid,count,size=job.result()
            print(f'{rid}: {count} short references, {size} packet bytes',flush=True)


if __name__=='__main__':main()
