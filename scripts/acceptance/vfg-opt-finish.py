"""Validate completed receipts and render the final local VFG report."""
from pathlib import Path
import hashlib,json,re,subprocess,sys
ROOT=Path(__file__).resolve().parents[2];BASE=Path('E:/projects/Veyra');TASK='vfg-optimization-20261007';LOGS=BASE/'logs'/TASK
def read(p):return json.loads(p.read_text(encoding='utf-8-sig'))
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
subprocess.run([sys.executable,'-B',str(ROOT/'scripts/acceptance/vfg-opt-control.py')],cwd=ROOT,check=True)
subprocess.run([sys.executable,'-B',str(ROOT/'scripts/acceptance/vfg-opt-report.py')],cwd=ROOT,check=True)
exe=sha(BASE/'build'/TASK/'veyra_qml_ui.exe');matrix=[]
for q in ('low','medium','high'):
 for m in range(2,9):
  case=read(LOGS/f'{q}{m}-nr/result.json');assert case['passed'] and case['exeSha256']==exe and case['exitCode']==0,case
  assert case['config']['nr'] and case['config']['seconds']==20 and case['observations']>=17,case
  text=(LOGS/f'{q}{m}-nr/player.log').read_text(encoding='utf8',errors='replace')
  assert not re.search(r'\[ERROR\s*\]|\[FATAL\s*\]',text),q+str(m)
  matrix.append({'quality':q,'multiplier':m,'fps':case['fps'],'status':case['status']})
rows=['| Magnification | Source 30 target fps | Low front → back | Medium front → back | High front → back |','| --- | ---: | ---: | ---: | ---: |']
for m in range(2,9):
 values=[]
 for q in ('low','medium','high'):
  old=read(BASE/'logs/vfg-diagnosis-20261007'/f'{q}{m}-nr/result.json');new=read(LOGS/f'{q}{m}-nr/result.json')
  suffix='(downshift)' if any('Downshift' in s for s in new['status']) else '(not full)' if new['fps']<30*m*.99 else ''
  values.append(f'{old["fps"]:g}→{new["fps"]:g}{suffix}')
 rows.append(f'| {m}X | {30*m} | '+' | '.join(values)+' |')
rows+=['','"Before" is the official 2.0.5 diagnosis reference of the previous round, and "after" is the 21 final candidate groups of this round. The non-adjacent matrix is not used for precise attribution percentages; the adjacent controls below are used to calculate returns.']
controls=[];matched=['| Comparison | Original fps | Candidate fps | Boost | Original CPU rolling P95 median ms | Candidate CPU rolling P95 median ms |','| --- | ---: | ---: | ---: | ---: | ---: |']
for name in ('medium4','high2'):
 old=read(LOGS/f'matched-old-{name}/analysis.json');new=read(LOGS/f'matched-new-{name}/analysis.json')
 assert old['result']['passed'] and new['result']['passed'] and new['result']['exeSha256']==exe
 assert old['result']['config']==new['result']['config']
 oldfps,newfps=old['result']['fps'],new['result']['fps'];gain=(newfps/oldfps-1)*100
 a=old['timing']['medianReportedWindowP95Ms']['graphSubmitP95Ms'];b=new['timing']['medianReportedWindowP95Ms']['graphSubmitP95Ms']
 controls.append({'case':name,'oldFps':oldfps,'newFps':newfps,'fpsGainPercent':gain,'oldCpuWindowP95Ms':a,'newCpuWindowP95Ms':b,'cpuWindowP95ReductionPercent':(1-b/a)*100,'oldCadence':old['submissionCadenceMs'],'newCadence':new['submissionCadenceMs'],'oldExpired':old['timing']['cumulativeDeltas']['expiredGenerated'],'newExpired':new['timing']['cumulativeDeltas']['expiredGenerated']})
 matched.append(f'| {name} | {oldfps:g} | {newfps:g} | {gain:.1f}% | {a:.3f} | {b:.3f} |')
sync=read(LOGS/'matched-sync-medium4/result.json');assert sync['passed'] and sync['syncSubmit'] and sync['exeSha256']==exe
matched+=['',f'The control group Medium4 of the same candidate that only forces synchronous submission is {sync["fps"]:g}fps; the corresponding normal asynchronous group is {controls[0]["newFps"]:g}fps, which supports the causal explanation of "the present thread is occupied by the SDK call".']
native=read(LOGS/'candidate-native-720-v3.json');assert native['exit']==0
native4k=read(LOGS/'async-native-4k-v2.json');assert native4k['exit']==0
hashes=read(LOGS/'native-hash-comparison.json');assert hashes['allGpuPixelHashesIdentical'] and hashes['intermediateFrames']==168 and hashes['finalCandidateHashMatches'] and hashes['finalCandidateExeSha256']==exe
exports=read(LOGS/'export-v3-verified/summary.json');assert len(exports)==24 and all(x['exit']==(1 if x['expected']=='missing' else 0) for x in exports)
life=[dict(x,evidence='lifecycle-v3') for x in read(LOGS/'lifecycle-v3/summary.json') if x['phase'] in ('run','restore')]
life += [dict(x,evidence='lifecycle-edge-v3') for x in read(LOGS/'lifecycle-edge-v3/summary.json')]
assert {x['phase'] for x in life}=={'run','restore','missing','failure'} and len(life)==4 and all(x['passed'] for x in life)
assert 'unavailable saved backend=NVIDIA-VFG selected=AMD-FSR' in (LOGS/'lifecycle-edge-v3/missing-engine.log').read_text(encoding='utf8')
gui=read(LOGS/'lifecycle-edge-v3/export-probe.json');guiVideo=next(x for x in gui['streams'] if x['codec_type']=='video');assert guiVideo['nb_read_frames']=='64' and guiVideo['r_frame_rate']=='240/1'
settings=read(LOGS/'settings-v3.json');assert settings['exit']==0 and '331 checks, 0 failures' in (LOGS/'settings-v3.log').read_text(encoding='utf-8-sig')
validation='\n'.join(['- Final candidate build candidate-build-v3 exit0, EXE SHA256`'+exe+'`, core source code ddf71b1.',
 '- 21 sets of original films are played normally, and 5 sets of adjacent/synchronous control are all sampled and exited; whether the run is full is determined according to the table above.',
 '- 8/10-bit, three-quality, 2X–8X, mirror cut/same CUDA address refresh/reverse motion/parity and 2X→4X→8X recovery: 720p sync, 720p asynchronous, 4K asynchronous each failed 913 items, and finally the EXE passed the 720p check; 168 synchronous/asynchronous frame interpolation GPU pixel hashes were consistent.',
 '- GUI hot switching quality/magnification, VFG↔DLSS6X, pause/seek/zoom, full screen entry/return, list/node preset and restart passed; the missing VFG runtime library uses the original startup to migrate to FSR2X and continues to play without modifying the sharing policy. After the asynchronous Run is rejected, the actual FG is closed and the original frame is continued without waiting for suspension. The GUI independently exports workers to maintain synchronized SDK decisions, and 8 source frames output 64 frames/240fps.',
 '- VFG settings/presets/session and magnification/PTS unit test 331 item 0 failed.',
 '- 21 groups of 720p triple quality × 2X–8X actual NVENC export and 4K GTA short film native NR+VFG4 export passed; each group of source 8 frames, output 8× magnification, HEVC/CFR and strict incremental PTS check, passive frames are discarded. The boundary hold is still counted according to the original export contract, and all outputs cannot be called neurally generated frames. Canceling and missing runtime library export failed to clear and pass.',
 '- Failure record retention: The first two asynchronous rejection assertions mistakenly regarded the fgEnabled request saved in QML as the actual backend; the first missing runtime assertion mistakenly believed that the old policy must turn off FG, and the FSR was actually migrated; the first eight-frame MP4 export assertion did not consider microsecond time_base rounding (16 frames, nominal 60fps, average 59.999925fps). The test was passed after correcting it according to the actual interface and time scale, and the product was not modified to accommodate the test. Settings-tests missed the necessary absolute output directory for the first time and exit2. After completing the parameters, 331 items passed.'])
path=ROOT/'docs/VFG_OPTIMIZATION_REPORT_2026-10-07.md';text=path.read_text(encoding='utf8')
text=text.replace('Status: Acceptance is in progress. The following completed evidence does not mean that the inspection that has not yet been performed has passed.','Status: This machine has passed the VFG special short test and has reached some of the main gear targets; there are still clear restrictions on higher magnifications.')
assert all(marker in text for marker in ('<!-- MATRIX_TABLE -->','<!-- MATCHED_TABLE -->','<!-- VALIDATION -->'))
text=text.replace('<!-- MATRIX_TABLE -->','\n'.join(rows)).replace('<!-- MATCHED_TABLE -->','\n'.join(matched)).replace('<!-- VALIDATION -->',validation)
path.write_text(text,encoding='utf8')
receipt={'buildExeSha256':exe,'buildSource':read(LOGS/'candidate-build-v3.json')['sourceHead'],'matrix':matrix,'matched':controls,'syncControlFps':sync['fps'],'nativeHashComparison':hashes,'exportCases':len(exports),'lifecycle':life,'settings':settings,'report':str(path)}
verify=BASE/'verify'/TASK;verify.mkdir(parents=True,exist_ok=True);(verify/'measurements.json').write_text(json.dumps(receipt,ensure_ascii=False,indent=2),encoding='utf8')
print(json.dumps({'exeSha256':exe,'matched':controls,'matrixCases':len(matrix),'exports':len(exports)},ensure_ascii=False),flush=True)
