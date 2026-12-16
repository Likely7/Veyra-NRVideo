import argparse,json
from pathlib import Path
from dataclasses import asdict
from .config import Config
from .audio import device_id


def _locale(value):
    from .resources import is_valid_locale
    if not is_valid_locale(value):
        raise argparse.ArgumentTypeError('expected a BCP-47 locale such as zh-Hans or es-419')
    return value


def main(argv=None):
    p=argparse.ArgumentParser(prog='GameSub')
    p.add_argument('--db',default='library.sqlite'); p.add_argument('--config')
    p.add_argument('--resources',help='Independent recognition-resource manifest')
    p.add_argument('--language',default='zh-Hans',type=_locale)
    p.add_argument('--language-root',action='append',default=[],help='GameSub root for local packs, in priority order')
    sub=p.add_subparsers(dest='cmd',required=True)
    sub.add_parser('devices'); sub.add_parser('list')
    from .subtitle_updates import DEFAULT_INDEX
    updates = sub.add_parser('update-subtitles', help='Update a language pack while the player is closed')
    updates.add_argument('--index', default=DEFAULT_INDEX)
    updates.add_argument('--install-root', required=True, help='GameSub folder containing languages/')
    updates.add_argument('--resource', help='Update just this resource')
    updates.add_argument('--tier', default='approved', choices=('approved', 'community'))
    updates.add_argument('--force-full', action='store_true', help='Repair by reinstalling the baseline')
    from . import resource_updates
    resource_updates.arguments(sub.add_parser('update-recognition', help='Apply or roll back a recognition update'))
    sub.add_parser('veyra-worker', help='从 Veyra 管道读取 PCM 并输出字幕状态')
    listen=sub.add_parser('listen', help='从音频输入实时识别并显示字幕')
    listen.add_argument('--device',type=device_id,required=True,help='devices 列出的录音编号或扬声器回环 ID（loopback:编号）')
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
        return run(a.db,a.config,a.resources,a.language,language_roots=a.language_root)
    if a.cmd == 'update-recognition':
        try:
            print(json.dumps(resource_updates.run(a), ensure_ascii=False, indent=2))
        except resource_updates.ERRORS as exc:
            p.exit(1, f'error: {exc}\n')
        return 0
    if a.cmd == 'update-subtitles':
        import sqlite3
        from .subtitle_updates import update
        if not a.resources:
            p.error('update-subtitles requires --resources before the subcommand')
        try:
            result = update(a.resources, a.install_root, a.language, a.index, a.tier, a.resource,
                            force_full=a.force_full)
        except (OSError, EOFError, ValueError, sqlite3.Error) as exc:
            p.exit(1, f'error: {exc}\n')
        print(json.dumps(result, ensure_ascii=False, indent=2))
        return int(any(item['mode'] == 'incompatible-audio' for item in result.values()))
    if a.resources:
        p.error('--resources is supported by veyra-worker and update-subtitles')
    c=Config.load(a.config)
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
