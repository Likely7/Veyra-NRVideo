"""Build/resume packed offline police templates from immutable source assets."""
import argparse
from concurrent.futures import ProcessPoolExecutor, as_completed
import json
import os
from pathlib import Path
import shutil
import sqlite3
import sys
import time

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
PYTHON = Path(__file__).resolve().parent/'python'
sys.path.insert(0,str(PYTHON if (PYTHON/'gamesub').is_dir() else ROOT))
from gamesub.resources import load_resources
from gamesub.target_fingerprint import AssetReferences, TargetOptions, WaveformVerifier
from gamesub.waveform_templates import ENTRY,FILTER,FORMAT,RATE,decode,encode


def save(path, value):
    temporary=path.with_suffix(path.suffix+'.tmp')
    temporary.write_text(json.dumps(value,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    temporary.replace(path)


def binding(db):
    meta=dict(db.execute('SELECT key,value FROM meta'))
    return {key:meta[key] for key in ('resource_id','audio_revision','fingerprint')}


def worker(job):
    folder=Path(job['folder']);folder.mkdir(parents=True,exist_ok=True)
    status=folder/'progress.json';data=folder/'packets.bin';index=folder/'entries.npy'
    db=sqlite3.connect(Path(job['database']).as_uri()+'?mode=ro',uri=True)
    assert binding(db)==job['binding']
    start,stop=job['start'],job['stop']
    reference=AssetReferences(db,job['references'],RATE)
    prefilter=WaveformVerifier(RATE,TargetOptions())._filter
    if status.is_file():
        state=json.loads(status.read_text())
        assert state['format']==FORMAT and state['filter']==FILTER
        assert state['binding']==job['binding'] and (state['start'],state['stop'])==(start,stop)
        if state['complete']:return state
        entries=np.load(index,mmap_mode='r+',allow_pickle=False)
        assert entries.dtype==ENTRY and entries.shape==(stop-start+1,)
        entries[state['last']-start+1:]=0
        stream=data.open('r+b',buffering=1024*1024);stream.truncate(state['bytes']);stream.seek(state['bytes'])
    else:
        assert not data.exists() and not index.exists()
        entries=np.lib.format.open_memmap(index,mode='w+',dtype=ENTRY,shape=(stop-start+1,));entries[:]=0
        stream=data.open('xb',buffering=1024*1024)
        state=dict(format=FORMAT,filter=FILTER,binding=job['binding'],start=start,stop=stop,last=start-1,tracks=0,bytes=0,
            seconds=0.,short_tracks=0,short_seconds=0.,short_bytes=0,complete=False)
    began=time.monotonic();initial=state['tracks']
    def checkpoint():
        stream.flush();os.fsync(stream.fileno());entries.flush()
        state['elapsed_session']=round(time.monotonic()-began,3)
        state['tracks_per_second_session']=(state['tracks']-initial)/max(.001,time.monotonic()-began)
        save(status,state)
    try:
        checkpoint()
        for n,aid in db.execute('SELECT n,id FROM tracks WHERE n>? AND n<=? ORDER BY n',(state['last'],stop)):
            raw=reference(aid)
            if raw is None:raise ValueError('Missing source '+aid)
            filtered=prefilter(raw);packet=encode(filtered)
            restored=decode(packet,max_samples=len(filtered))
            if len(restored)!=len(filtered) or not np.isfinite(restored).all():
                raise ValueError('Invalid encoded waveform '+aid)
            entries[n-start]=(state['bytes'],len(packet));stream.write(packet)
            state['bytes']+=len(packet);state['tracks']+=1;state['last']=n;state['seconds']+=len(filtered)/RATE
            if len(filtered)<2*RATE:
                state['short_tracks']+=1;state['short_seconds']+=len(filtered)/RATE;state['short_bytes']+=len(packet)
            if state['tracks']%2000==0:checkpoint()
        expected=db.execute('SELECT count(*) FROM tracks WHERE n>=? AND n<=?',(start,stop)).fetchone()[0]
        assert state['tracks']==expected
        state['complete']=True;checkpoint()
    finally:
        stream.close();entries._mmap.close();db.close()
    return state


def assemble(resource, folder, jobs):
    if (folder/'templates.json').is_file():return json.loads((folder/'templates.json').read_text())
    db=sqlite3.connect(resource.database.as_uri()+'?mode=ro',uri=True)
    count,maximum=db.execute('SELECT count(*),max(n) FROM tracks').fetchone();meta=binding(db);db.close()
    output=folder/'packets.bin.partial';index=folder/'entries.npy.partial'
    # These are exclusively this builder's unfinished assembly files. Shards
    # are retained until final completion so an interrupted merge is recoverable.
    entries=np.lib.format.open_memmap(index,mode='w+',dtype=ENTRY,shape=(maximum+1,));entries[:]=0
    offset=0;stats=dict(tracks=0,bytes=0,seconds=0.,short_tracks=0,short_seconds=0.,short_bytes=0)
    with output.open('wb') as out:
        for job in sorted(jobs,key=lambda j:j['start']):
            part=Path(job['folder']);state=json.loads((part/'progress.json').read_text())
            assert state['complete'] and state['binding']==meta
            block=np.load(part/'entries.npy',allow_pickle=False)
            assert (part/'packets.bin').stat().st_size==state['bytes']
            valid=block['bytes']>0;block['offset'][valid]+=offset
            entries[job['start']:job['stop']+1]=block
            with (part/'packets.bin').open('rb') as stream:shutil.copyfileobj(stream,out,8*1024**2)
            offset+=state['bytes']
            for key in stats:stats[key]+=state[key]
        out.flush();os.fsync(out.fileno())
    assert np.count_nonzero(entries['bytes'])==count==stats['tracks'] and offset==stats['bytes']
    entries.flush();entries._mmap.close()
    output.replace(folder/'packets.bin');index.replace(folder/'entries.npy')
    result=dict(format=FORMAT,filter=FILTER,rate=RATE,**meta,tracks=count,max_track=maximum,packet_bytes=offset,stats=stats)
    save(folder/'templates.json',result)
    return result


def main():
    p=argparse.ArgumentParser();p.add_argument('--resources',type=Path,required=True);p.add_argument('--output',type=Path,required=True)
    p.add_argument('--workers',type=int,default=2,choices=(1,2));args=p.parse_args()
    args.output.mkdir(parents=True,exist_ok=True)
    resources=[r for r in load_resources(args.resources) if r.backend=='police_target']
    assert resources and all(r.references is not None and r.config.rate==RATE for r in resources)
    jobs=[]
    for r in sorted(resources,key=lambda r:r.id=='police_dispatch'):
        folder=args.output/r.id;folder.mkdir(exist_ok=True)
        db=sqlite3.connect(r.database.as_uri()+'?mode=ro',uri=True)
        count,maximum=db.execute('SELECT count(*),max(n) FROM tracks').fetchone();bound=binding(db);db.close()
        assert count==maximum
        ranges=[(1,maximum//2),(maximum//2+1,maximum)] if r.id=='police_dispatch' else [(1,maximum)]
        for i,(start,stop) in enumerate(ranges):
            jobs.append(dict(resource=r.id,database=str(r.database),references=str(r.references),binding=bound,
                folder=str(folder/f'part-{i:02d}'),start=start,stop=stop))
    save(args.output/'build-status.json',dict(state='encoding',jobs=jobs))
    started=time.monotonic()
    with ProcessPoolExecutor(max_workers=args.workers) as pool:
        future_jobs={pool.submit(worker,j):j for j in jobs}
        for future in as_completed(future_jobs):
            state=future.result();job=future_jobs[future]
            print(job['resource'],job['start'],job['stop'],'complete',state['tracks'],'tracks',state['bytes'],'bytes',flush=True)
    results={r.id:assemble(r,args.output/r.id,[j for j in jobs if j['resource']==r.id]) for r in resources}
    save(args.output/'build-status.json',dict(state='complete',elapsed_seconds=time.monotonic()-started,resources=results))
    print(json.dumps({key:dict(tracks=v['tracks'],bytes=v['packet_bytes']) for key,v in results.items()}),flush=True)


if __name__=='__main__':main()
