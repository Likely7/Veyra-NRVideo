import argparse,json,os
from pathlib import Path
from dataclasses import asdict
from .config import Config

def main(argv=None):
    p=argparse.ArgumentParser(prog='GameSub')
    p.add_argument('--db',default='library.sqlite'); p.add_argument('--config')
    cli_only=os.environ.get('GAMESUB_CLI_ONLY')=='1'
    sub=p.add_subparsers(dest='cmd',required=True)
    if not cli_only:
        gui=sub.add_parser('gui')
        gui.add_argument('--host',default='127.0.0.1'); gui.add_argument('--port',type=int,default=8765)
    sub.add_parser('devices'); sub.add_parser('list')
    sub.add_parser('veyra-worker', help='从 Veyra 管道读取 PCM 并输出字幕状态')
    listen=sub.add_parser('listen', help='从音频输入实时识别并显示字幕')
    listen.add_argument('--device',type=int,required=True,help='devices 列出的指定录音端点编号')
    replay=sub.add_parser('replay', help='按实时速度读取录音并显示字幕')
    replay.add_argument('--file',required=True,help='包含游戏混音或测试信号的录音')
    for cmd in (listen,replay):
        cmd.add_argument('--offset-ms',type=int,default=0,help='字幕同步微调毫秒数，正值提前显示')
        cmd.add_argument('--captions',choices=('bilingual','zh','source'),default='bilingual',
                         help='双语（默认）、优先中文或仅原文；尚无译文时显示原文')
        cmd.add_argument('--host',default='127.0.0.1',help='OBS 浏览器源监听地址')
        cmd.add_argument('--port',type=int,default=8765,help='OBS 浏览器源端口；0 使用可用端口')
        cmd.add_argument('--no-web',action='store_true',help='不启动本地浏览器源')
        cmd.add_argument('--json',action='store_true',help='将状态和字幕按 NDJSON 输出到标准输出')
    s=sub.add_parser('add'); s.add_argument('file'); s.add_argument('--id',required=True); s.add_argument('--title')
    s=sub.add_parser('cues'); s.add_argument('id'); s.add_argument('file'); s.add_argument('--role',choices=('auto','source','translation'),default='auto')
    s=sub.add_parser('identify'); s.add_argument('file'); s.add_argument('--at',type=float,default=0); s.add_argument('--length',type=float)
    s=sub.add_parser('evaluate'); s.add_argument('audio'); s.add_argument('labels'); s.add_argument('--trace')
    s=sub.add_parser('config'); s.add_argument('output')
    a=p.parse_args(argv)
    if a.cmd=='veyra-worker':
        from .veyra_worker import run
        return run(a.db,a.config)
    c=Config.load(a.config)
    if a.cmd=='gui':
        from .gui import run
        return run(a.db,c,getattr(a,'host','127.0.0.1'),getattr(a,'port',8765))
    if a.cmd in ('listen','replay'):
        if not 0<=a.port<=65535: p.error('--port 应为 0–65535')
        from .headless import run
        return run(a.db,c,device=getattr(a,'device',None),file=getattr(a,'file',None),
                   host=a.host,port=None if a.no_web else a.port,json_output=a.json,
                   offset_ms=a.offset_ms,captions=a.captions)
    if a.cmd=='config': c.save(a.output); return 0
    if a.cmd=='devices':
        from .live import devices
        value=devices()
    else:
        from .fingerprint import Library,mono
        lib=Library(a.db,c,a.cmd not in ('add','cues'))
        try:
            if a.cmd=='list': value=list(lib.tracks.values())
            elif a.cmd=='add': lib.add(a.file,a.id,a.title); value={'audio_id':a.id}
            elif a.cmd=='cues':
                from .subtitles import install
                value={'count':install(lib,a.id,a.file,a.role)}
            elif a.cmd=='identify':
                import soundfile as sf
                with sf.SoundFile(a.file) as f:
                    if not 0<=a.at<f.frames/f.samplerate or (a.length is not None and a.length<=0): raise ValueError('无效的查询区间')
                    f.seek(round(f.samplerate*a.at))
                    y=f.read(round((a.length or c.window)*f.samplerate),dtype='float32',always_2d=True)
                    m=lib.match(mono(y,f.samplerate,c.rate),f.tell()/f.samplerate)
                    value=asdict(m) if m else None
            else:
                from .benchmark import evaluate
                value=evaluate(lib,a.audio,a.labels,a.trace)
        finally: lib.db.close()
    print(json.dumps(value,ensure_ascii=False,indent=2))
    return 0

if __name__=='__main__': raise SystemExit(main())
