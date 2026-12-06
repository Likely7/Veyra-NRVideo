"""Local overlay with exact corresponding source; no runtime/SDK/model upload."""
from pathlib import Path
import hashlib,io,json,os,shutil,subprocess,zipfile
ROOT=Path(__file__).resolve().parents[2];BASE=Path('E:/projects/Veyra');TASK='fg-flash-fix-20261009'
OUT=BASE/'test-packages'/TASK;OUT.mkdir(parents=True,exist_ok=True)
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
assert not subprocess.check_output(['git','status','--porcelain'],cwd=ROOT)
commit=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,encoding='ascii').strip()
exe=BASE/'build'/TASK/'veyra-hdr-flash-fix.exe'
receipt=json.loads((BASE/'logs'/TASK/'build/receipt.json').read_text(encoding='utf8'))
assert sha(exe)==receipt['executables'][str(exe)]['sha256']
productSources={rel.replace('\\','/'):digest for rel,digest in receipt['sources'].items() if rel.replace('\\','/').startswith(('src/','include/'))}
assert set(productSources)=={'include/veyra/engine/VideoPresenter.h','src/engine/VideoPresenter.cpp','src/engine/EngineController.cpp','src/engine/EngineControllerImage.cpp'}
for rel,digest in productSources.items():assert sha(ROOT/rel)==digest,rel
source=OUT/'Veyra-2.0.6-HDR-flash-fix-source.zip';assert not source.exists()
subprocess.run(['git','archive','--format=zip','--prefix=Veyra-hdr-flash-fix/','--output='+str(source),'HEAD'],cwd=ROOT,check=True)
with zipfile.ZipFile(source) as z:
 assert z.testzip() is None
 for n in z.namelist():assert Path(n).suffix.lower() not in ('.dll','.lib','.exe','.pdb','.onnx','.cubin','.hipfb'),n
 for rel,digest in productSources.items():
  assert z.read('Veyra-hdr-flash-fix/'+rel).replace(b'\r\n',b'\n')==(ROOT/rel).read_bytes().replace(b'\r\n',b'\n'),rel
stage=OUT/'overlay';stage.mkdir(exist_ok=False)
shutil.copy2(exe,stage/'veyra_qml_ui.exe')
shutil.copy2(ROOT/'scripts/diagnostics/Start-HDR-Flash-Fix.ps1',stage/'Start-HDR-Flash-Fix.ps1')
os.link(source,stage/source.name)
for name in ('LICENSE','LICENSE.md','LICENSE.txt','THIRD_PARTY_NOTICES.md'):
 if (ROOT/name).is_file():shutil.copy2(ROOT/name,stage/name)
for name,variant in [('01-Test-Compatible.cmd','Compatible'),('02-Test-Direct-Control.cmd','Direct')]:
 (stage/name).write_text('@echo off\npowershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Start-HDR-Flash-Fix.ps1" -AppDirectory "%~dp0." -Variant '+variant+'\npause\n',encoding='ascii')
text='''Veyra 2.0.6 · HDR frame generation flash black compatible candidate (2026-10-09)

This is a candidate for rollback testing, and the local verification has passed; whether the black flash on the user's RTX5090/capture card disappears still needs to be retested, and it cannot be considered to have been cured.

use:
1. Close all Veyra. First copy veyra_qml_ui.exe in the original directory to veyra_qml_ui.original.exe.bak and keep it, and then cover this package to the complete 2.0.6 NVIDIA portable directory. Do not change the EXE name, and do not put it in an empty directory that lacks Qt/runtime library and run it directly.
2. The original saves the same input and image quality / frame generation settings in advance. Double-click 01-Test-Compatible.cmd and use the original 4K HDR capture, source timestamp and frame generation settings that will flash. By default, it will not exit regularly. You can close it manually after testing.
3. Double-click 02-Test-Direct-Control.cmd and test again with the same input/settings. It runs the same EXE, same path, and just closes the new copy path. Both launchers are copied from the original settings to the private directory, and modifications within the test will not be written back to the original settings; do not change the driver configuration between times.
4. Logs and receipts are automatically packaged in logs/hdr-flash-*.zip, which only contains logs and does not include private configurations/credentials. Feedback the two ZIPs together with the result of whether to flash or not. Only if Compatible does not flash and Direct flashes does it support the presentation path hypothesis; if both do not flash, it still cannot be considered a cure.

Change: NVIDIA HDR10 + DLSS/VFG/application-side FSR frame generation, first GPU synthesizes to independent texture and then copies to swap chain. Default SDR, no frame generation, AMD, XeSS maintain direct rendering. There's no pixel sampling, extra CPU waiting, or automatic downscaling. 4K additional textures are fixed at approximately 31.9MiB.
Native GTA6 4K input/1080p original NR/DLSS2X test: two-path playback rate 1.000, jump source 0; 1280×720 synthetic GPU window P95 median 0.034→0.039ms. This data cannot be extrapolated to 5090 or panel scans.

Based on the current main, including VFG optimization that has been merged before. Direct only represents the current main original rendering path and cannot completely replace the old 2.0.6 whole package comparison.
There is no change of runtime library/model, no modification of NVIDIA App/RTSS or driver settings. If the problem persists only after changing the EXE name, you need to check the program-level configuration separately, which cannot be attributed to this candidate.

Rollback: Close Veyra and copy the backup EXE back to veyra_qml_ui.exe; the DLL and original user settings will remain. A standard double-click on the EXE will use the original settings as per normal product behavior, and the two test launchers will use private copies.
Accurate and complete source code: Veyra-2.0.6-HDR-flash-fix-source.zip from the same package; see hdr-flash-fix-manifest.json for source code and build identity. All 2.0.6 dependencies/licenses remain in the original package.
'''
(stage/'Instructions for use.txt').write_text(text,encoding='utf-8-sig')
shutil.copy2(ROOT/'docs/FG_FLASH_FIX_REPORT_2026-10-09.md',stage/'Troubleshooting and testing report.md')
manifest={'kind':'local-hdr-flash-compatibility-candidate','version':'2.0.6','sourceCommit':commit,'baseMain':'dbfceabee804cd81bac4a4781f0b7b4cf272902e','baseProduct':'71723e0249a17764696796fd204a6eb69d6da276','executableSha256':sha(exe),'sourceArchive':source.name,'sourceSha256':sha(source),'runtimeIncluded':False,'pixelProbeIncluded':False,'field5090Validated':False}
(stage/'hdr-flash-fix-manifest.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2),encoding='utf8')
files={p.name:sha(p) for p in stage.iterdir() if p.is_file()}
target=OUT/'Veyra-2.0.6-HDR-flash-fix-test.zip';assert not target.exists()
with zipfile.ZipFile(target,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=6) as z:
 for name in sorted(files):z.write(stage/name,name,compress_type=zipfile.ZIP_STORED if name.endswith('.zip') else zipfile.ZIP_DEFLATED)
with zipfile.ZipFile(target) as z:
 assert z.testzip() is None
 for name,digest in files.items():assert hashlib.sha256(z.read(name)).hexdigest()==digest,name
 assert z.namelist().count('veyra_qml_ui.exe')==1
 assert json.loads(z.read('hdr-flash-fix-manifest.json'))==manifest
assert sha(stage/'veyra_qml_ui.exe')==sha(BASE/'tests'/TASK/'app/veyra_qml_ui.exe')
result={'sourceCommit':commit,'package':{'path':str(target),'bytes':target.stat().st_size,'sha256':sha(target),'files':files},'source':{'path':str(source),'bytes':source.stat().st_size,'sha256':sha(source)},'passed':True}
(BASE/'reports'/TASK/'package-check.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf8')
print(json.dumps({k:v for k,v in result.items() if k!='package'},ensure_ascii=False));print('Package:',target.stat().st_size,sha(target))
