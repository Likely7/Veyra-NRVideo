"""Separate stable fingerprints from small, independently replaceable subtitles."""
import argparse
import hashlib
import json
from pathlib import Path
import sqlite3
import struct


def split(source, out, resource_id, revision):
    source, out = Path(source).resolve(), Path(out).resolve()
    if out.exists():
        raise FileExistsError(out)
    out.mkdir(parents=True)
    index = out/'fingerprints.sqlite'
    captions = out/'subtitles.zh-Hans.sqlite'
    original = sqlite3.connect(source.as_uri()+'?mode=ro', uri=True)
    audio = sqlite3.connect(index.with_suffix('.building'))
    original.backup(audio)
    identity = hashlib.sha256()
    identity.update(original.execute("SELECT value FROM meta WHERE key='fingerprint'").fetchone()[0].encode())
    for row in original.execute('SELECT n,id,duration FROM tracks ORDER BY n'):
        identity.update((json.dumps(row, separators=(',', ':'))+'\n').encode())
    for h,n,t in original.execute('SELECT h,n,t FROM fp ORDER BY h,n,t'):
        identity.update(struct.pack('<III',h,n,t))
    audio_revision = identity.hexdigest()
    sub = sqlite3.connect(captions.with_suffix('.building'))
    sub.executescript('CREATE TABLE meta(key TEXT PRIMARY KEY,value TEXT); CREATE TABLE subtitle_cue(audio_id TEXT,a REAL,b REAL,src TEXT,zh TEXT,speaker TEXT); CREATE INDEX cue_time ON subtitle_cue(audio_id,a);')
    with sub:
        sub.executemany('INSERT INTO subtitle_cue VALUES(?,?,?,?,?,?)', original.execute(
            'SELECT t.id,c.a,c.b,c.src,c.zh,c.speaker FROM cue c JOIN tracks t ON t.n=c.n ORDER BY t.id,c.a'))
        sub.executemany('INSERT INTO meta VALUES(?,?)', [('resource_id',resource_id),('audio_revision',audio_revision),('subtitle_revision',revision)])
    with audio:
        audio.execute('DELETE FROM cue')
        audio.executemany('INSERT OR REPLACE INTO meta VALUES(?,?)', [('resource_id',resource_id),('audio_revision',audio_revision)])
        # Group translations and role provenance are subtitle metadata, not acoustic index data.
        for table in ('npc_group','npc_group_clip','npc_group_cue','npc_cue_origin'):
            schema = original.execute("SELECT sql FROM sqlite_master WHERE type='table' AND name=?",(table,)).fetchone()
            if schema:
                sub.execute(schema[0])
                columns = len(original.execute(f'SELECT * FROM {table} LIMIT 1').description)
                sub.executemany(f'INSERT INTO {table} VALUES({",".join("?"*columns)})', original.execute(f'SELECT * FROM {table}'))
                # These tables retain original n IDs; stable audio revision binds the mapping.
                audio.execute(f'DROP TABLE {table}')
        sub.commit()
    for db in (audio,sub):
        db.execute('VACUUM')
        assert db.execute('PRAGMA integrity_check').fetchone()==('ok',)
    expected = original.execute('SELECT count(*) FROM cue').fetchone()[0]
    assert sub.execute('SELECT count(*) FROM subtitle_cue').fetchone()[0]==expected
    audio.close();sub.close();original.close()
    index.with_suffix('.building').replace(index)
    captions.with_suffix('.building').replace(captions)
    document=dict(version=1,resources=[dict(id=resource_id,revision=revision,enabled=True,backend='landmark',
        database='fingerprints.sqlite',subtitles={'zh-Hans':'subtitles.zh-Hans.sqlite','default':'subtitles.zh-Hans.sqlite'})])
    (out/'resources.json').write_text(json.dumps(document,ensure_ascii=False,indent=2)+'\n')
    result=dict(resource_id=resource_id,audio_revision=audio_revision,cues=expected,
                fingerprint_bytes=index.stat().st_size,subtitle_bytes=captions.stat().st_size)
    (out/'verification.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n')
    return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
    p.add_argument('--id',required=True);p.add_argument('--revision',required=True)
    a=p.parse_args();print(json.dumps(split(a.source,a.out,a.id,a.revision),ensure_ascii=False))
