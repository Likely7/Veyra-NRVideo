"""Offline builder. Runtime needs the fingerprint index, never the source banks."""
import argparse
from contextlib import closing
import json
from pathlib import Path
import sqlite3
import sys
import time

sys.path.insert(0,str(Path(__file__).resolve().parent/'python'))
from gamesub.resources import load_resources
from gamesub.stream_native import StreamIndexBuilder
from gamesub.target_fingerprint import AssetReferences


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--resources',required=True,type=Path)
    parser.add_argument('--references',required=True,type=Path)
    parser.add_argument('--output',required=True,type=Path)
    parser.add_argument('--resource',action='append',help='only index this resource (repeatable)')
    parser.add_argument('--bank',action='append',nargs=2,default=[],metavar=('RESOURCE','BANK'),
                        help='pilot: restrict this resource to the complete named bank(s)')
    a=parser.parse_args()
    bind=a.output.with_suffix(a.output.suffix+'.bindings.json')
    if a.output.exists() or bind.exists(): parser.error('choose a new output filename')
    banks={}
    for rid,bank in a.bank:
        if not bank or any(x not in '0123456789abcdef' for x in bank): parser.error('expected hex bank')
        banks.setdefault(rid,[]).append(bank)
    resources=[r for r in load_resources(a.resources) if r.backend=='police_target' and
               (not a.resource or r.id in a.resource)]
    selected={r.id for r in resources}
    if not selected or set(banks)-selected or set(a.resource or ())-selected: parser.error('unknown police resource')
    start=time.monotonic(); bindings={}
    with StreamIndexBuilder(a.output) as builder:
        for r in resources:
            with closing(sqlite3.connect(r.database.as_uri()+'?mode=ro',uri=True)) as db:
                bindings[r.id],=db.execute("SELECT value FROM meta WHERE key='audio_revision'").fetchone()
                refs=AssetReferences(db,a.references,11025)
                restrictions=banks.get(r.id)
                where=(' WHERE '+' OR '.join('id GLOB ?' for _ in restrictions)) if restrictions else ''
                sql='SELECT id FROM tracks'+where+' ORDER BY n'
                n=0
                for aid, in db.execute(sql,tuple('audio_'+b+'_*' for b in restrictions or ())):
                    samples=refs(aid)
                    if samples is None: raise ValueError(f'missing original: {aid}')
                    builder.add_track(r.id,aid,samples)
                    n+=1
                    if n%10000==0: print(f'{r.id} {n}',flush=True)
                if not n: raise ValueError(f'empty reference selection for {r.id}')
                print(f'{r.id}: {n} original recordings indexed',flush=True)
        builder.finish()
    bind.write_text(json.dumps(bindings,indent=2)+'\n',encoding='utf-8')
    print(f'{a.output} ({a.output.stat().st_size} bytes, {time.monotonic()-start:.1f} s)',flush=True)

if __name__=='__main__': main()
