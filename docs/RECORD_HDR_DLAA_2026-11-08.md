# Recording trigger, HDR super resolution and DLAA (2026-11-08)

## User scope and takeover

Original requirements: troubleshoot the repeated switching of recording, fix the failure of super resolution and HDR being turned on at the same time, and add DLAA anti-aliasing. working tree `E:/项目/Veyra/worktrees/claude-record-hdr-dlaa-20261108`, branch `claude/record-hdr-dlaa-20261108`, baseline `84e2cb5`(Inherited volume saving with full backend dual super resolution). It does not match main, does not push, does not publish, does not change the actual configuration, running components or drivers. The user requested to shut down the computer after completing the report.

After Claude completed the main body, his quota was exhausted, and he stopped at the suite acceptance of the new DLAA interface test. Codex first reads the original chat, logs and differences, and saves 23 file SHA256 snapshots `reports/claude-record-hdr-dlaa-20261108/CODEX-TAKEOVER.json`, continue to fill in the relevant gaps found in acceptance and inspection.

## realize the contract

- Recording shortcut keys disable long-press auto-repeat; all recording start/stop recording trigger sources, shortcut keys also record the actual key, scan code, virtual key, repeat and event interval; record effective mapping when starting and changing keys. Only the keystrokes that triggered recording are recorded, and daily input content is not output.
- Native HDR no longer directly skips FSR, processes linear scRGB (BT.709, 1=80nits) in HDR context, and retains the brightness contract. FSR, DLSS SR and DLAA share GPU recovery for negative components exceeding BT.709 to avoid clipping to BT.709; dual FSR recovers independently each time.
- DLAA operates through the DLAA mode of the original DLSS backend, with the input and output having the same size; retaining the 1:1 bypass of the original SR. Shared optical flow, independent history per instance, explicit zero motion and reset when motion is not available. The video does not have the game engine's jitter sampling, true geometric motion and depth, and cannot be promoted as an in-game DLAA equivalent.
- DLAA is juxtaposed with FXAA/SMAA/MLAA in the anti-aliasing editor. It is grayed out according to DLSS capabilities, and the original node insertion position is still supported. The static image is passed as it is and the reason is displayed; using the global K/M/L model, the model and optical flow switching must be rebuilt, and the ordinary slider maintains the original hot update rules.
- DLAA preset library v20, pattern session v15 and `.dlaa` Keep old files as side files; source code Git does not include runtime libraries, models or SDKs.

## field evidence and judgment boundary

input is user `E:/wechat/xwechat_files/wxid_kcmlgkgv70mv22_d585/msg/file/2026-11/logs.zip`. The log is extracted to this task logs/field, RTX3060Ti, 1440p60 NV12, 165Hz HDR monitor. The recording repeatedly receives stop requests with null reasons, and the file ends normally. This cannot be explained as an encoder crash or the capture card stops streaming. The original log does not have button/key source and valid shortcut key mapping, so it is impossible to determine which external operation triggered it.

The graph configuration in the same field log is always sr=0. This cannot prove that an enabled SR backend fails under HDR. Officially 2.1.3 does not yet include the QML content cache isolation that has been repaired in the local main; it can only be listed as relevant background, and the root cause of this case cannot be determined based on this.

## Codex completion items

When DLAA is independently enabled, the model/optical flow parameters are kept valid and error hot updates are rejected in the running graph; independent zero motion and 0.9 constant depth are explicitly uploaded; HDR additional textures and DLAA's own SDK reservations are included in the video memory budget, and only DLAA's own budget is increased in addition to segmented SR. FSR HDR's recovery of wide color gamut negative components is independent of brightness reconstruction, preventing the same negative component from being added twice.

## Acceptance record

Run first after taking over `python -X utf8 -B E:/项目/Veyra/reports/claude-record-hdr-dlaa-20261108/quick_run.py suite`: 174 passed, 0 failed, 1 skipped (need to explicitly output the menu raster comparison of the directory). Rerun after complete repair, 175 passed, 0 failed, and 0 skipped.

Reuse of all new products `E:/项目/Veyra/{build,tests,logs,tmp,reports}/claude-record-hdr-dlaa-20261108`, only set TEMP/TMP and independent data-dir for the test sub-process. NR inference reuse branches remain independent.


## Handling of 11 review opinions

| serial number | Repair and acceptance |
|---|---|
| 1 | Use existing FlowAdapt scaling vectors in the absence of same-size optical flow. 1440p input is equipped with 1080p optical flow and 4K super resolution, DLAA is completed in all 4 frames, and motion information is used in the 3 frames after the first frame. |
| 2 | Remove dependent DLAA when NGX core and optical flow fail. DLAA execution failure marks an independent component and enters existing recovery or settings rollback. The setting contracts for all three types of recovery are approved, and FXAA/SMAA/MLAA are retained. |
| 3 | `dual-any-hdr` and `dual-any-sdr` Supports independent operation of algorithm pairs. 8 groups of HDR double super resolution passes, each group has 3 frames and 6 times of super resolution. The SDR combinations of the four supplementary tests all passed in zero motion and optical flow modes. Setting transaction passed alone, D3D12 error 0. |
| 4 | For complete acceptance, failure evidence and paths, please see this document, WORKLOG, two copies of AGENTS and `FINAL.json`.  |
| 5 | DLSS SR single and dual recover scRGB negative components beyond BT.709. The average difference of saturated color patches is 0.000151 scRGB, and the brightness ratio is 1.000283. The average difference of FSR for the same block is lower than the output accuracy and brightness ratio 1.000000. |
| 6 | DLAA only adds its own textures and an SDK estimate of 256 MiB per instance. Existing segment super resolution still reserves NR, VFG and 20% margin according to its independent rules. |
| 7 | `ShortcutOverride` The recipient can be a Qt Quick item. Record the key events that match the configuration in the last second; distinguish between binding and measured events when the corresponding event is not received. Real window F8 captures both start and stop `QQuickRootItem`, VK `0x77`,twice `ageMs=0`.  |
| 8 | The default library test uses independent scratch each time, and the same TEMP passes twice. |
| 9 | Anti-aliasing QML use case in cleanup restores original simulation capability table, complete QtQuick 175/0/0. |
| 10 | DLAA, DLSS SR, and FSR share resources, descriptors, and GPU dispatch for HDR recovery. |
| 11 | Static, non-NVIDIA, or enhanced DLAA bypass only creates output textures and does not reserve guide texture and model space. Static images are consistent byte-for-byte, and DLAA evaluates to 0. |

## final acceptance

- Native RTX 5070. 10 target build passed in 72.3 seconds, tags `2.1.3-record-hdr-dlaa-test`, see WORKLOG for the command. Program, 88 QML/JS module files and 66 shaders verified against current source/build.
- `audit_checks.py` All 30 independent calls passed. Includes 10 GPU graph use cases, 8 sets of HDR dual super resolution, 4 sets of SDR dual super resolution (two motion strategies each), setup transactions and unit tests. Settings and compatibility 274/0, 0 missing translations and placeholder issues in the dictionary. Original merge dual use case timeout in `logs/claude-record-hdr-dlaa-20261108/codex/dual-any-hdr.txt` Reserved; passed according to algorithm after isolation.
- Two layers of DLAA with the same size actually process 12 frames and accumulate 24 evaluations. All 3328 original negative component pixels of HDR DLAA are retained, and the brightness ratio of the synthesized bright color block is 1.0022. The D3D12 debug layer of the GPU graph does not report an error.
- Eventually the launcher actually opens the test video. F8 starts and stops, enters full screen in the middle, and exits full screen after finishing. There are only two recording triggers in total. H.264 recording 1280×720, 431 frames, ~14.39 seconds, discarding 0.`ffprobe -count_frames` Read back 431 frames. See the operation and results `AUDIT-RECORDING.json`. 
- The old field log has 27 starts, 27 stops, and 28 normal ending files, one of which was segmented due to HDR format changes. The old log lacks a specific trigger source, and the field accidental triggering still needs to be confirmed by the new version of the log. No field capture card or AMD real card was used for re-testing.

## delivery location

- start up `E:/项目/Veyra/tests/claude-record-hdr-dlaa-20261108/Start recording HDR and DLAA test.cmd`, use independent `manual-profile`. 
- `E:/项目/Veyra/reports/claude-record-hdr-dlaa-20261108/FINAL.json` For final receipt. The original 11 entries are `CLAUDE-REVIEW.json`, the result one by one is `AUDIT-RESOLUTION.json`. 
- Test evidence is saved under task logs `audit-20261108-174250`, `manual` and `quick-suite-software-audit.txt`. The existing build and app are used, and a recording evidence and test log of about 9.1 MB are added. There is no new complete package.
- `app213` Is a 1632 file check copy consistent with the official ZIP CRC, logical 1,079,122,186 bytes. Deletion request was rejected by automatic approval, reason `blocked by policy`, is still reserved and the space has not been reclaimed.
