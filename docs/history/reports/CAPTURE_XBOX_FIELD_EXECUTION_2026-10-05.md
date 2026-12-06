# capture frame rate and Xbox decoding recovery: field fix recording

This round is based on the last confirmed by the user `veyra-qml(28).log` Screen freezes after processing Xbox frame generation,
reserve `logs(4).7z` The capture frame rate diagnostics. 26 is a corrected local file play log, not a replacement for Xbox.
Logs, SDPs, and dumps are for evidence only; there is no connection to a user account, Xbox, or real AMD console.

## What can the evidence show?

- Xbox: RX9070XT, H.264 D3D12VA, 1080p input, 4K working size.
  The first error was reported at line 2597 of the original log, time `2026-10-05T06:35:07.516Z`;The last error is reported at line 9341,
  `06:41:00.274Z`. 487 ERRORs all
  `decoder: send_packet failed code=-22 text=Invalid argument`. 
  The independent context of FSR4 FG provider 4.0.1 is in `06:35:07.658Z` There is an initialization record,
  But decoding errors continue; the presence of sound and the established FG context does not mean that the video is still advancing.
  The total of an engine-stall is 34528.187ms and the tail is 34124.415ms.
  This evidence identifies persistent decoding failures, host recovery gaps, and does not identify the driver/FG/bitstream cause that triggered EINVAL.
- capture: RTX5080, 2560×1440 RGB24, nominal 60Hz, 4K RTX SR + 1440p NR + DLSS3X.
  59 windows of session2/revision16, the median callback FPS is 60, and the median GPU completion FPS is 55;
  The median source PTS and sample duration is 16.667ms.
  55.608s of line 5565→6363, received +3337 (60.009/s), processed +3028 (54.453/s),
  mailbox dropped +308. Source input continues at around 60Hz, consumer processing is underpowered.
  The window median of rolling GPU-ready P95 is 18.269ms. P95 cannot be regarded as the average single frame time or the P95 of each stage is added.
  Software submission/completion FPS is also not physical screen refresh rate or screen end-to-end latency.
- There is also a crash dump in 7z, the original evidence is retained, and no unlocated root cause will be attributed to it this time.

Enter the copy and manifest in `E:/项目/Veyra/logs/capture-xbox-field-20261005/input/`; 
`capture-xbox-evidence.py` Verify original SHA256 and write without SDP/credentials `field-evidence.json`. 
Raw logs and dumps do not go into Git, source packages, or user packages.

## Modification and adversarial checking

1. `XboxSessionSource.cpp` The error path originally requested only keyframes. Now after hard error and compressed AU queue overflow
   call existing `recoverAtKeyframe()` Clear the reference chain, clear the metadata to be matched, and continue to use the 500ms keyframe request current limit.
   The breakpoint of queue dropped frames is hung on the first surviving AU; repeated overflows will pass the breakpoint, and continuous input will not reset multiple times out of thin air.
2. `VideoDecodeRecovery.h` Give each connection a bounded budget: a single error clears the history; only three consecutive hard errors are allowed
   Once hardware decoding is restarted; if it continues to fail again, the software can be rolled back once. Successful frame out only clears consecutive errors and does not replenish the reopening budget.
   If the software still fails continuously, it will be clearly terminated and the old screen will not be hung in a loop. NeedInput does not count hard errors.
3. The first recovery screen with Discontinuity, reuse the SR/NR/FG/flow history of the shared graph reset; latest mailbox
   Existing flags propagation retains this breakpoint. Original RTP, arrival, audio and sequence numbers continue without remaking a 60fps timeline.
4. The session's ready/end updates, which might previously overwrite the decoder's Failed status and clear the reason, now retain the failure status and information.
   status query read atom `hardwareDecodeStatus`, do not concurrently read the worker-owned decoder that is closing/opening.
   All operations of the decoder are still in the original decoding thread; no CPU fence wait or pixel readback is added to the frame by frame.
5. `EngineController.cpp` Only remove the pacing condition of the capture diagnostic from `pairAnchoredLive` Change to actual `pairPacing`. 
   Physical capture without FG is originally ready-driven, but the log may write capture-pair; the scheduling behavior and frame rate numbers have not changed.
   The source-step cadence, dropped frames phasing and power throttling fixes done by Claude remain.

No modifications to NR/color/SR/frame generation algorithms, protocols, audio chains, or runtime library bytes.
A total of 14 scope files were added and modified: the three product files mentioned above, two existing test files, and five
`scripts/acceptance/capture-xbox-*.py`, AGENTS/WORKLOG/this round PLAN/this record.

## Build and local acceptance

working tree `E:/项目/Veyra/worktrees/capture-xbox-field-20261005`, 
branch `codex/capture-xbox-field-20261005`,starting point `33d6685a3a75d3d4e8ac5d32996b163ef1f488dc`. 
Test timeout ≤ 290s per process, build ≤ 890s; only normal load, one GPU test process once, no competition/stress program.
All TEMP/TMP are directed to E disk tasks only for child processes.

| examine | Orders and actual evidence |
| --- | --- |
| Production build | `py -3.11 -B scripts/acceptance/capture-xbox-build.py build7`; QML app, Xbox, codec, scene, timing five targets exit 0. Inherits field-fixes/B's patched FFmpeg + dav1d, Qt6.8.3, static libass, retains existing third-party compilation warnings, and does not call warnings zero.`logs/.../build7.log`.  |
| Xbox local agreements and budgets | `capture-xbox-tests.py xbox1 xbox`: 97 checks / 0 failures, including new recovery strategy/queue breakpoint counterexample and native loopback WebRTC. Not passed on `--live-device-code`, there is no remote login. |
| Existing scene rhythm | `capture-xbox-tests.py scene1 scene`: 18 / 0, the real break is still reset, and the preview jump source frame does not cause pseudo-rhythm break. |
| Existing capture/real-time scheduling contract | `capture-xbox-tests.py timing1 timing`: 78 PASS, including nominal interval, true source PTS, missing B input to retain the old complete pair, mailbox boundaries, actual FPS attenuation, etc. |
| H.264 real decoding | final `codec10`(no B)/`codec11`(B2) ALL PASS 0; use existing GTA6 fragments to generate 1080p30/4s, GOP30 local fixtures on drive E, specify the transmission media parameters, and do not accept SKIP. Verify EAGAIN retransmissions, D3D11VA repeated open/close, soft/hardware decoding, pixel/PTS of keyframes after losing AU, flush after bad packets, hardware decoding reopening and software replacement, and holding old D3D12 AVFrame lease across close/open. No B outputs 120/120; B2 outputs 118/118 under the real-time interface that does not send EOF, and the complete EOF packet-retry compares 120 frames. The recovery IDR PTS for both backends is 10000000. |
| Complete carrying case | final `smoke-AMD3` / `smoke-NVIDIA3` both PASS/exit0; clean PATH, independent `--data-dir`, MKV ASS events=5, embedded font container=1, no Qt/product ERROR. AMD packages only verify bootable and base paths on RTX and do not pretend to be AMD NR/FSR4 inference. |
| Production frame generation /NR regression | final `hot-NVIDIA3` 43.828s/PASS: FSR3.1→XeSS2X→DLSS2X→FSR3.1→off, actual provider and source locations continue; Then test the original NR two-layer strength 5, style 1 automatic/style 2 manual and PNG, Main.qml is injected into finally the original bytes are restored. Actual software submission readings are all 60FPS, not physical screen or real Xbox readings. |

The above script is run from this working tree:

```powershell
py -3.11 -B scripts/acceptance/capture-xbox-control.py
py -3.11 -B scripts/acceptance/capture-xbox-evidence.py
py -3.11 -B scripts/acceptance/capture-xbox-tests.py codec10 codec 'E:/项目/Veyra/tests/capture-xbox-field-20261005/recovery-h264-1080p30-b0.mp4'
py -3.11 -B scripts/acceptance/capture-xbox-tests.py codec11 codec 'E:/项目/Veyra/tests/capture-xbox-field-20261005/recovery-h264-1080p30-b2.mp4'
py -3.11 -B scripts/acceptance/capture-xbox-tests.py smoke-AMD3 smoke 'E:/项目/Veyra/test-packages/capture-xbox-field-20261005/Veyra-2.0.3-streamfix1-AMD-win64-portable'
py -3.11 -B scripts/acceptance/capture-xbox-tests.py smoke-NVIDIA3 smoke 'E:/项目/Veyra/test-packages/capture-xbox-field-20261005/Veyra-2.0.3-streamfix1-NVIDIA-win64-portable'
py -3.11 -B scripts/acceptance/capture-xbox-tests.py hot-NVIDIA3 hot 'E:/项目/Veyra/test-packages/capture-xbox-field-20261005/Veyra-2.0.3-streamfix1-NVIDIA-win64-portable'
py -3.11 -B scripts/acceptance/capture-xbox-package.py finalize
```

### Failure and test criterion modification

- `codec1` Because the ANSI argv of the inherited test entry cannot open the Chinese absolute path and SKIP, the runner clearly fails;
  Change to the ASCII relative file name under the independent cwd of the E drive, and hash to verify the fixture copy.
- `codec2` The old 12s long GOP/B frame fixture is not suitable for this bounded recovery verification; the original assertion also treats the current input packet PTS as
  Reorder output PTS. Change to multi-IDR fixture of GOP30, press one IDR's own PTS check, don't cheat by changing product PTS.
- `codec4/5` Want to make nine hard errors with consecutive bad packets, but NONKEY discard will legitimately turn some bad packets into NeedInput.
  Keep failure records; the CPU budget test verifies continuous error decisions, and the real codec test verifies flush and
  decoder replaces/old frame lifetime without falsely reporting waiting for input as an error. The local bad packet is InvalidData, and AMD's EINVAL trigger is not copied.
- `hot-NVIDIA1` Waiting for a fixed 5s to stop misjudging the DLSS source location; the record shows that the context was created for 9293.573ms,
  Asserts that a real/generated frame has been committed before exiting. After changing to provider ready, observe the continuous advancement of the position and retain the total period of 180s;
  Do not regard the first initialization time as a permanent stuck, nor change the frame generation algorithm accordingly.`hot-NVIDIA2` The correction criterion has been passed.
- The first staging copied five local configurations later generated by the old NVIDIA package. The copy is moved from the current round candidate to the current round private logs
  Next quarantine; the original package and configuration will not be modified. Packaging now only copies the payload listed in the original manifest, explicitly excluding user-data.
  The refresh was aborted because the new configuration of the source package did not exist in the candidates and was not passed by ignoring the runtime hash; this bug has been fixed.

## Delivery, archiving and remaining gaps

New candidates are in `E:/项目/Veyra/test-packages/capture-xbox-field-20261005/`, the same EXE for AMD/NVIDIA,
Version `2.0.3-streamfix1`, the final SHA256/source code commit/all payload hashes are in this directory `DELIVERY.json` shall prevail.
PRODUCTION EXE SHA256 `0450db056d0611cb416d5594981fa1ac6e28128fc5b0e4ef5e1f14b96e1c0ddb`, 
Main.qml SHA256 `d33df73b6f84efd7109e4dcfd428453740d04b9d8538e37800a19c49c98a4632`. 
The final packaging is executed after the above checks are passed, and the short test of the local machine is not called a verified real host.
The local acceptance archive label is `checkpoint/capture-xbox-field-code-verified-20261005`; 
The final identity of the source ZIP, verified final bundle, and two-pack ZIP is logged in the external DELIVERY/log.
finalize is only executed when git clean, the test corresponds to the same EXE, QML original bytes are restored, and all component hashes are consistent.
And verify ZIP CRC with SHA256 of each payload. SOURCE/code acceptance is reported separately from the actual Xbox unchecked boundaries.

Inherited runtime component original bytes: NVIDIA 215 items, AMD 686 items; no new proprietary runtime, model, DLL modifications.
The old AMD template predates libass, and is supplemented with eight audited libass/font dependency copyright notices for the same EXE;
Keep the original dependency source code download address and vcpkg `30ef65cad9` The libass corresponding build instructions.
The new application source ZIP only contains tracked files; the final bundle is verified separately, and the original media/logs/SDK are not included.

start `source-before.bundle` SHA256 `6169096ddd64ad7a4728f8d348c41b3781fdac6b542060be40e7411c01a81f51`. 
immutable `start.json` SHA256 `c18ad29c8cc6664a408dbcefdf455a23d626d79196d21b40f32b371733926bd5`, 
All guards maintain the HEAD/status/diff/untracked content identity of another 18 worktrees, including desktop and main.
The products are in the build/tests/logs/tmp/test-packages/archives directory of this task, and the build and necessary failure evidence are retained;
No new merge, push, release, shutdown or child agents.

The short test of the native RTX5070 is not equivalent to the RX9070XT + Xbox real machine acceptance. Software rollbacks may increase CPU usage and decoding latency,
After exhaust recovery, the actual end of the remote session and the human verification of the UI prompt are still not performed; only the local policy and codec/resource contract are proven.
NR style protection effect, AMD NR no effect are not the second item this time, do not claim to have been repaired by this repair.
Capture has not made new image quality/magnification reduction or scheduling optimization, and there is no guarantee that the original NR+4K SR+3X combination will reach 60fps.
Next step: Affected users reconnect to Xbox with new AMD candidates and retest according to the original failed FSR/XeSS switch.
Keep the new one if it's still stuck `xbox-decode-recovery` Action and recovery out-of-frame logs.
