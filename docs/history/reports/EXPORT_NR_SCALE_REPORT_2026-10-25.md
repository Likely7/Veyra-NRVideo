# 2026-10-25 NR video export size: community patch access and percentage compatible

Already from 038beac in`codex/export-nr-scale-20261025`After accessing and verifying, the final output size remains the export settings, and NR is processed internally at a layer-by-layer fixed file or 25%–100%. For example, when 1080p/50% is selected for 4K, NR runs at 1920x1080, and the output is still 4K; when 25% is selected for 8K, NR runs at 1920x1080, and the output is still 8K. The internal NR scale cannot be regarded as the video encoding size. The old code actively forced Native through three historical policies, and the default fields were not saved.

## Community contributions and local adaptation

The attachment is saved as is in`E:/项目/Veyra/archives/export-nr-scale-20261025`, original patch SHA256 `E4D92E28A35DFE64AE309D6B238B1061CBCDF85A1D25EA04A797C9F9F2480598`, description SHA256 `35FB5FC6F5BA9ECF95CC58D5AEA08A700B9515D04E1A891956E503A8296DD04A`. No author name is provided, no attribution is fictitious; sources are credited to THIRD_PARTY_NOTICES.

`git apply --check`Confirm that GraphDescription/EffectChain conflicts with the existing manual proportion contact, and other files can be accessed. Keep the community's corrections to fixed files, Auto, export logs, four-language descriptions and old test expectations, and manually adapt conflicts. Applying the patch directly will reset the AMD manual policy (nrHeightLimit returns 0) to 1080p, and will also change the illegal policy into a legal AMD profile, both of which have been corrected.

- `ExportFeaturePolicy.h`Keep the fixed file/manual 125..200 encoding, Auto is fixed at the highest 1440p in the task snapshot, and the AMD fixed file is still limited to 1080p. Manually enter superior percentages within AMD budget; illegal strategies remain illegal.`freezeExportSettings`The original default is not changed, the POD field is not added, or the export IPC protocol is changed.
- new share`exportNrProcessingExtent`It is used for both GraphDescription and layer-by-layer compilation to avoid description reduction but actually still create Native. Retain offline base/flow/output semantics; NVIDIA optical flow remains at the source size, AMD maintains the original 1080p guidance budget, and each layer's NR size is independent. The picture is full size, and the list export retains the existing SR precedence rules; the node video export is still rejected according to the original UI restrictions, and there is no false claim that the node export has been accessed.
- `VideoExportJob.cpp`Added actual layer-by-layer input/internal/output logs;`ExportJobManager.cpp`Updated freeze instructions. QML and four-language description synchronized manual scale are also available for video export.`ResolutionPlan.h`and NR/optical flow/shader core implementation are unchanged, FG1 background VRR query and full frame generation scheduling are unchanged.

## Real GPU, real sub-process export

Native RTX5070, existing SF runtime (Ampere slot, performance model), SDR synthesized short film, 6 frames per example.`NrExportSizeTests.cpp`Only the product ExportJobManager is called; the child process calls the original product runExportWorker/exportVideo, D3D12 NVENC, mux, and the test does not have NR or coding alternative implementation. Check the NR model Create size case by case, execute the size layer by layer, and successfully CreateFeature18 `result=0x1`, source/encoded frame number, ffprobe fully decodes 6 frames and the intermediate frame is not black. All the following 9 cases passed:

| input/output | SelectedNR | Actual NR size of each layer | coding |
| --- | --- | --- | --- |
| 3840x2160 | Fixed 1080p | 1920x1080 | H.264 |
| 3840x2160 | Manual 50% | 1920x1080 | HEVC |
| 3840x2160 | Manual 37% | 1420x798 | HEVC |
| 3840x2160 | Manual 100% | 3840x2160 | HEVC |
| 3840x2160 | Two layers 720p/50% | 1280x720, 1920x1080 | HEVC |
| 3840x2160 | Auto | 2560x1440 | HEVC |
| 7680x4320 | Fixed 1080p | 1920x1080 | HEVC |
| 7680x4320 | Manual 25% | 1920x1080 | HEVC |
| 3840x2160 | Manual 37% + optical flow | 1420x798, guide source 3840x2160 | HEVC |

Two 8K outputs are identical byte-for-byte, SHA256 `ff4de85bf384342daeebb602fefe91b479978fbaf1e9970ec1f02458b7bebe40`. They use zero motion input; the other 4K optical flow export actually has NVOF enabled and was successfully executed 5 times, with non-black output passing through, and zero motion samples cannot be passed off as 8K optical flow.

Also through the real QML/bridge/preset path: save the 37% list preset, select it as the export preset, then change the current preview to 100% and turn off NR; after starting the export, change the current slider to 25%. The worker still creates 1420x798 NR and outputs 4K/6 frames, and the export does not tamper with the current preview by 25%/turn off NR. Measured application EXE SHA256 `251ed807f2a45fcd5b2274d61797e4f6e71c9b62cffe8aece5cc57f0915d9905`. 

`NrVideoQualityProbe`Two real GPU examples:`stack1-percent-still`50% of the strategies are still created/executed NR2 times at 1920x1080 full size;`stack2-percent-export`Create the texture according to the independent percentage of the two layers, perform NR4 times, compare the photos layer by layer in the same frame, etc. Two cases of D3D12 debug errors=0. The former certifies the GPU contract for complete processing of picture modes, without claiming actual PNG encoding or HDR full-chain acceptance.

## CPU/Interface and Failure Logging

All six contracts finally passed: EffectChain (including 1008 size/context combination and 8K/ultrawide/small input/SR/disabled layer), NrModelSettings (all 76 integer percentages of NVIDIA/AMD 8K export sizes and freeze/archive compatibility, illegal value rejection), UI i18n, Repair272, UI384 layout, QtQuick110 passed/0 failed. No changes to the old 0..6 file IDs or 125..200 manual encoding.

The first round of two tests failed, and both retained evidence: the new growth structure local fixture in the community patch overflowed the default 1MiB stack of the EffectChain test (0xC00000FD), and only expanded the test target stack to 32MiB, which is consistent with the existing large contract test; the new test misread the cleared array after the single-layer freeze, and instead used the existing nrLayer(0) to access the normalized single-layer fields. Product logic is not accommodated by testing by relaxing size/validation. The two tests passed after the correction; the original contracts-initial.json and failure log are retained.

Order:`python -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-export-nr-scale-20261025 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --reconfigure --label 2.1.0-nre1...`, the first round is 65.5 seconds; the directional test target construction is 19.8 seconds, the GPU probe is 21.5 seconds, the final QML/interface target is 5.9 seconds, and finally the optical flow test target is added alone for 3.2 seconds, both -j2 and single time are well below 900 seconds.

Acceptance script`nr-export-size.py`(8 cases for the first time, again`--case 4k-flow`), `nr-export-preset.py`and`NrVideoQualityProbe`Two examples. A single test takes <=300 seconds, all are executed sequentially on the GPU, other processes are not stopped, real capture/streaming/pairing hosts are not connected, and real user configuration or runtime libraries are not changed. The old Win32 script only updates the size contract and is not executed in this round.

evidence root`E:/项目/Veyra/reports/export-nr-scale-20261025`: contracts.json, gpu-exports-all.json, gpu-exports-4k-flow.json, ui-preset-export.json, image-flow-probes.json. Original log`logs/export-nr-scale-20261025`, the worker log is in the only private app`tests/export-nr-scale-20261025/app/logs`. QtQuick results 110 items; the log uses UTC, and the acceptance occurred on October 25th for user America/Los_Angeles.

## Scope and Delivery

AMD budget/percentage only passed the CPU contract, not the actual AMD card; without the user's original 8K black field material, the synthesized 6-frame short film cannot prove that the black field flickering has been eliminated, and the long-term image quality or stability has passed. HDR, other graphics cards/NR running versions, audio tracks, and 8K NVOF are not accepted in this round. Reducing the internal size of the NR may change the effect, not equivalent to the native size image quality.

local update`Veyra-2.1.0-nre1-NVIDIA-update.zip`Requires the complete 2.1.0 NVIDIA base package: close the player, decompress the file and overwrite the original package root directory. Contains manual scaling, NR video export repairs and previous fg1/rotation/recording changes; no DLL/model/SDK/configuration/test media. For source submission, ZIP SHA and file-by-file verification, see update-package.json. Before main/push/Release is closed, Lecram is suspended. Share a private test app, do not copy the entire project, and retain the current build/delivery and necessary evidence at the end.

The tmp subdirectory of this task is about 105MiB (including CUDA cache and private process status, non-runtime library entity copy). Native PowerShell was requested to delete only the generated cache named cuda under this task, with absolute path boundaries/reparse points/active process guards. Automatic approval was rejected as blocked by policy before execution. No detailed reason was provided. It was not executed, and was not deleted or moved to bypass by other methods. The cache is retained. See cache-cleanup.json. The acceptance script subsequently shares the task-level CUDA cache to avoid repeated caching on a case-by-case basis.
