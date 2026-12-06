import json, math
from pathlib import Path
import srt, webvtt

def read(path,role='auto'):
    p=Path(path)
    text=p.read_text(encoding='utf-8-sig')
    def secs(s):
        h,m,s=s.split(':')
        return int(h)*3600+int(m)*60+float(s)
    if p.suffix.lower()=='.json':
        return json.loads(text)
    if p.suffix.lower()=='.srt':
        parts=((s.start.total_seconds(),s.end.total_seconds(),s.content,None) for s in srt.parse(text))
    elif p.suffix.lower()=='.vtt':
        parts=((secs(s.start),secs(s.end),s.text,s.voice) for s in webvtt.from_string(text))
    else: raise ValueError('请选择 SRT、WebVTT 或 JSON')
    # Untagged Latin-script cues normally carry original voices; callers can override.
    out=[]
    import re
    for a,b,v,sp in parts:
        lines=v.strip().splitlines()
        bilingual=len(lines)>1 and not re.search(r'[\u3400-\u9fff]',lines[0]) and re.search(r'[\u3400-\u9fff]',' '.join(lines[1:]))
        if role=='source': src,zh=v,''
        elif role=='translation': src,zh='',v
        elif bilingual: src,zh=lines[0],'\n'.join(lines[1:])
        elif re.search(r'[\u3400-\u9fff]',v):src,zh='',v
        else:src,zh=v,''
        out.append(dict(start_time=a,end_time=b,source_text=src,translated_text=zh,speaker=sp))
    return out

def install(lib,id,path,role='auto'):
    n=lib.by_id[id]
    rows=[]
    for x in read(path,role):
        a,b=float(x['start_time']),float(x['end_time'])
        if not (math.isfinite(b) and 0<=a<b): raise ValueError(f'字幕时间无效：{a}–{b}')
        if x.get('audio_id',id)!=id: raise ValueError('JSON 中的 audio_id 与目标不一致')
        rows.append((n,a,b,x.get('source_text',''),x['translated_text'],x.get('speaker')))
    if not rows: raise ValueError('没有可导入的字幕')
    with lib.db:
        lib.db.execute('DELETE FROM cue WHERE n=?',(n,))
        lib.db.executemany('INSERT INTO cue VALUES(?,?,?,?,?,?)',rows)
    return len(rows)
