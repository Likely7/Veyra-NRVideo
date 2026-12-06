"""Local rotation packages. Never overwrites an existing package or donor link.

usage: python -X utf8 -B -I scripts/acceptance/package-picture-rotation.py
"""
from pathlib import Path
import hashlib,json,os,subprocess,zipfile

B=Path('E:/projects/Veyra'); T='codex-picture-rotation-20261023'
ROOT=Path(__file__).resolve().parents[2];BUILD=B/'build/claude-screen-recording-20261022'
OUT=B/'test-packages'/T;REPORT=B/'reports'/T
for p in [OUT,REPORT]:p.mkdir(parents=True,exist_ok=True)
head=subprocess.check_output(['git','-C',str(ROOT),'rev-parse','HEAD'],text=True).strip()
assert not subprocess.check_output(['git','-C',str(ROOT),'status','--porcelain'],text=True).strip(),'commit source before sealing'

def sha(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()

def replace(p,data):
    p.parent.mkdir(parents=True,exist_ok=True)
    if p.exists():p.unlink()
    p.write_bytes(data)

note='''# Veyra 2.1.0 screen rotation local beta version (rot1)

Completely unzip and run veyra_qml_ui.exe. The build follows the internal 2.1.0-rec flag, and the functionality is based on this file and manifest rot1.

- The minimalist playback bar, professional playback bar and full-screen playback bar all have small buttons that rotate clockwise, 90° each time, and four recovery times.
- The minimalist window is adjusted according to the horizontal and vertical proportions, the professional/full-screen picture is adapted to the preview area, and the controls remain in the forward direction.
- Video orientation information is already overlaid with manual rotation. Reset zoom/translation on rotation and cancel unfinished protected selections.
- Switching modes, pausing, seeking, entering and exiting full screen retains the angle; newly opened video sources are cleared.
- This function changes the playback view; screenshots, recording and exporting still use the original direction of the processed texture and do not rewrite the media.
- The out-of-situ preview strategy is used when rotating in game mode: retain the keyboard/handle and intercept misplaced mouse penetration.
- Contains last round of AMD super resolution shutdown and recording fixes, proprietary runtime libraries/models/compiled shaders remain intact.

See docs/PICTURE_ROTATION_REPORT_2026-10-23.md for local validation scope and unchecked items. Not claiming to be bug-free.
It has not yet been merged into main or released to the public, Lecram is suspended at user request.
'''
results=[]
for vendor in ['NVIDIA','AMD']:
    donor=B/'releases/release-2.1.0-20261019/runtime-base'/vendor
    pkg=OUT/f'Veyra-2.1.0-rot1-{vendor}-win64-portable'
    assert donor.is_dir() and not pkg.exists(),pkg
    for src in donor.rglob('*'):
        dst=pkg/src.relative_to(donor)
        if src.is_dir():dst.mkdir(parents=True,exist_ok=True)
        else:os.link(src,dst)
    replace(pkg/'veyra_qml_ui.exe',(BUILD/'veyra_qml_ui.exe').read_bytes())
    for folder in ['qml','i18n']:
        for src in (ROOT/folder).rglob('*'):
            if src.is_file():replace(pkg/folder/src.relative_to(ROOT/folder),src.read_bytes())
    for name in ['CLAUDE_HANDOFF_PLAN_2026-10-22.md','CLAUDE_HANDOFF_REPORT_2026-10-22.md','PICTURE_ROTATION_PLAN_2026-10-23.md','PICTURE_ROTATION_REPORT_2026-10-23.md']:
        replace(pkg/'docs'/name,(ROOT/'docs'/name).read_bytes())
    replace(pkg/'README-TEST.zh-CN.md',note.encode('utf8'))
    old=json.loads((donor/'package-manifest.json').read_text('utf8'));unchanged=[]
    for e in old['files']:
        if e['path'].lower().endswith(('.dll','.onnx','.tflite','.dxil','.hsaco')):
            assert sha(pkg/e['path'])==e['sha256'].lower()==sha(donor/e['path']),e['path']
            unchanged.append(e['path'])
    files=[dict(path=p.relative_to(pkg).as_posix(),size=p.stat().st_size,sha256=sha(p)) for p in sorted(pkg.rglob('*')) if p.is_file() and p.name!='package-manifest.json']
    manifest=dict(old);manifest.update(candidate='2.1.0-rot1-local',sourceArchiveCommit=head,productSourceCommit=head,sourceParent='4eee190617615bbd55fea2fc84d171ec14639df1',validationRecord='docs/PICTURE_ROTATION_REPORT_2026-10-23.md',exeSha256=sha(pkg/'veyra_qml_ui.exe'),files=files,localOnly=True,releaseReady=False)
    replace(pkg/'package-manifest.json',json.dumps(manifest,ensure_ascii=False,indent=2).encode('utf8'))
    archive=Path(str(pkg)+'.zip');assert not archive.exists(),archive
    with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED,compresslevel=1) as z:
        for p in pkg.rglob('*'):
            if p.is_file():z.write(p,pkg.name+'/'+p.relative_to(pkg).as_posix())
    with zipfile.ZipFile(archive) as z:assert z.testzip() is None
    result=dict(vendor=vendor,package=str(pkg),zip=str(archive),source=head,exeSha256=manifest['exeSha256'],zipSha256=sha(archive),zipBytes=archive.stat().st_size,manifestFiles=len(files),unchangedRuntimeModelShaderFiles=len(unchanged))
    results.append(result);print(json.dumps(result,ensure_ascii=False),flush=True)
(REPORT/'packages.json').write_text(json.dumps(results,ensure_ascii=False,indent=1),'utf8')
