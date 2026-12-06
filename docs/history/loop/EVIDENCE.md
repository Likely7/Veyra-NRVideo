# Veyra Gate Evidence

## 2026-09-10 SR targets / AMD NR research, not a gate

Report: `docs/SR_TARGETS_AMD_NR_PLAN_2026-09-10.md`; extends the XeSS/AMD OF plan. Pinned GitHub source/README/license/release records confirm three different AMD NR approaches; no new backend was executed. Local read-only checks confirm the original NR hash/signature and unchanged UI-repair EXE. CIM shows RTX5070 and 9700X integrated AMD graphics, not the RX9070XT used by upstream tests. Research texts are ignored under `logs/amd-nr-research-20260910/`. No build, 2K/8K SR Create/Evaluate, AMD inference, capture or phase acceptance; implementation starts at planned S0. Documentation checks are recorded separately from GPU evidence.

## 2026-09-10 Native control paint repair

Scoped build/UI checks PASS: native control21, popup14, actual RTX settings, resize24/move24/menu4, FPS3 layouts. Report with exact commands/failure evidence: `docs/UI_PAINT_REPAIR_2026-09-10.md`. Initial fixed1s settings wait failed during feature teardown; bounded actual-log wait passes. No full delivery rerun, physical capture, long desktop recording or independent Reviewer; no phase advancement. User reproduction confirmation remains pending.

## 2026-09-10 FPS / capture60-to30

Release build exit0; CPU41, worker11, preset roundtrip PASS; actual RTX engine replay half-rate19 PASS with ~30 completed FPS and return to ~60. UI daily/professional/small visible bounded live FPS and pause-zero PASS. Original delivery23 PASS45.317s: `logs/delivery/910fe667d2574babaa3b02a7aa9bb3e2/result.json`. Full commands, hash and failure records: `docs/HANDOFF_2026-09-10.md`. No new physical capture or independent Reviewer verdict. Phase7 remains in_progress; known FRUC reset pixels unresolved; no claim of scanout FPS or end-to-end latency. Runtime hash/signature unchanged, local Git only.

## 2026-09-08 optimization Goal startup — preflight FAIL

Executed `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate preflight`: exit1, 2.604 seconds, sole failure control:README.md. Other controls and both binary identities passed. README matches user-authorized f79ef95; manifest expects earlier README. Full output is in the task tool record; logs/optimization-goal-20260908/control-rebaseline-proposal.json is explicitly an observation/proposal, not fabricated gate output. Proposal is unexecuted; see cycle49/INBOX. No product build/Create/Evaluate this cycle; previous Phase7 records do not approve the new Goal's changes.

## Current capture fix candidate — 2026-09-07 (not independently approved)

EXE4A9BA4B321DEEC17C5E3562AF03EF75A316856200A8708FA8E692475A05B59C9. Actual real-card source FPS~49.4–49.8 atMJPEG1080p50,0capture drops; final NR195/NVOF193/FG193. Logs `logs/capture-fix-20260907/`. Visible file/image/export gate `logs/delivery/01b72df768524af9ab0aa8d2e3dbb59e/result.json`,47.309s,21 checks. Full evidence/caveats `docs/CAPTURE_LATENCY_FIX_2026-09-07.md`. Reviewer attempt ended without verdict, needs_review; old PASS below only applies to its old binary. Do not mark physical latency/audio/FG display cadence verified.

## Historical delivered binary / independent PASS — 2026-09-07

Current EXE SHA256 70DD23C44337004FC734FBAE8BB6139E185C52370AE97CCE6C3432A3C6F30DE1. New-context Reviewer preflight/phase5 (consolidated delivery) exit0/0, PASS, no reviewer source mutations. logs/delivery/9be0614da5d642e394a35c71d80f6207/result.json,40.31s. Initial3 P1 fixed and independently reproduced correction: image4K dimensions, cancel callback lifetime43encodes exit3/partial only, audio fail-closed code review. Review persisted docs/REVIEW_F6.md. Local contract only; awaiting_user_capture_test and distribution_blocked remain.

## F6 consolidated local delivery — 2026-09-07

Build x64-release exit0. `scripts/gates/delivery.ps1 -Root .` exit0, run d28879b01b5c44dd86cad33d6f386d90, 31.59s, 16 checks. Full current evidence in logs/delivery/{run}/result.json and per-command stdout/stderr/JSON/media. Actual 1080 NR60 + NVOF motion + GBV0, native4K NR12, 4K-input realtime FG source264/generated263/absolute-latenessP95 14.88ms, paused seek/resume/JPEG, PNG application run, native4K H264 and HEVC23 frames each + audio fully decoded by ffprobe. EXE900DD752D749036EC482B3B9557AD23D12C60D58A58E37B44C1C960D5DC1B747. New read-only reviewer pending. No capture hardware or endurance PASS.

Raw GPU segmentation logs/f6-profile-split.* proves NR22–23ms versus decode/output0.28ms. User explicitly accepted default realtime processing profile with optional native4K. New controls/doc hash rebaseline records this subsequent user authorization, not a hidden lowering of native4K quality/output correctness.

> 2026-09-06 Revision of user authorization takeover: current advancement, five-minute short test and user actual card acceptance `../docs/ACTIVE_DELIVERY_PLAN.md` shall prevail, replacing the old strict serial construction/30-minute test/missed equipment blocking all delivery rules below. Historical records are not proof of current adoption.

Only real evidence of access control is registered here. Fixed format:

## Phase 3 / phase3 / 2026-09-03T01:20:00+08:00

- Commit: The verification content checkpoint is to be registered in STATE.phases[3].commit
- Command: `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate phase3`
- Exit code: 0 (outer 70; inner 41 checks, run-id a122c9f792e14ceeb117d07a0e08ff91)
- Build configuration: x64-debug + x64-release are both real builds; FFmpeg 9.0.1 (vcpkg 30ef65ca baseline, C:\veyra-deps)
- Hardware/runtime identity: RTX 5070 / D3D12VA shared Veyra device / AV_PIX_FMT_D3D12 / Feature 18 via signed snippet
- Logs/captures: logs/phase3/a122c9f792e14ceeb117d07a0e08ff91/ (software+d3d12va+seek-storm+debug); logs/phase3/endurance-30min.{json,log} (60 cycles×900 frames)
- Quantitative result: **software 300 frames PTS full monotone zero readback; d3d12va 300 frames nrEvaluateCount=300/300 + shaderDispatches=300 + AV_PIX_FMT_D3D12 + sharedVeyraDevice=true + gpuReadbackCount=0; seek-storm 10/10 no stale; debug infoqueue active 0 errors; endurance 60 loops=54000 frames nrEvaluate=54000/54000 workingSetGrowth=94.4MB<256 commitGrowth=-46.5MB<256**
- Reviewer: First round of FAIL (5×P1+8×P2) → Repair (GPU queue wait/AVFrame lifetime waitIdle/measured maxInFlight/NR per frame 54000/30min endurance+memory) → Review **PASS** (independent run 768dd095...all passed; endurance JSON↔log cross-consistency; 8+1 P2 remains non-blocking)
- Open P0/P1: none
- Conclusion: Playbook §16 Phase 3 All threshold machine verification passed and reviewed by independent Reviewer; Phase 3 is closed and enters Phase 4

## Phase 2 / phase2 / 2026-09-02T23:05:00+08:00

- Commit: Verification content checkpoint will be registered after Reviewer; gate runs in the working tree after 220d6ba+f477948
- Command: `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate phase2`
- Exit code: 0 (outer 70; inner phase2.ps1 35/35, run-id 32fb351bb11b49d2b718027bbfdb33f4, 5.0s)
- Build configuration: x64-debug + x64-release are both real builds; CPU golden test dual configuration 12/12 0 failures; Release parity run real execution 16 frames Evaluate
- Hardware/runtime identity: RTX 5070 / Feature 18 via signed snippet (Init_Ext/Create 0x1); debug run with ID3D12InfoQueue zero errors
- Logs/captures: logs/phase2/85da38334fd0488b816bccb14635f782/ (gate run after repair); logs/phase2/debug-parity-run.{log,json} (persistence debug parity run); captures/phase2/<runId>/(seven files)
- Quantitative result: **GPU vs CPU encode maxCodeDelta=1 (≤1) maxAlphaDelta=0**; **GPU vs CPU decode: beyondOneUlpCount=0 (each channel ≤max(0.002, 1×FP16 storage ulp)), maxAbsError=0.00390625 (exactly 1 ulp@[4,8)), nanInf=0**; debug parity run infoqueue active=true stored=0 errors=0 (persistence); neutral baseline 1.0/1.0/1.0 + addon SHA-256 measured matching (addon is never loaded); rawDlssnr≠final; stageLuma (JSON): proxy/raw/final machine statistics replace handwritten values
- Reviewer: not run yet (scheduled immediately after gate passes for the first time)
- Open P0/P1: none known
- Conclusion: Playbook §16 Phase 2 All thresholds (CPU golden, ≤1 code, ≤0.002, four-stage real capture, neutral baseline+addon hash record, raw/final distinguishable) machine verification passed

Debug records: 5 defects are located by debug layer infoQueue - SRV MipLevels=0 triggers RemoveDevice; UAV range double offset out of bounds; NGX post-shared resource DATA_STATIC bind conflict (DESCRIPTORS_VOLATILE+pre-barrier); decode tolerance contains FP16 quantization (expected post-quantization comparison). CPU gold math zero changes.

Tolerance ruling record (Reviewer first round of P1/P2 repair, 2026-09-02): ①P1 - "debug parity run infoQueue zero error" originally had no persistence product; it has been changed to unconditional drain + counting into JSON and true persistence of debug run (logs/phase2/debug-parity-run.log: stored=0 errors=0). ② Actual measurement after changing the quantizer to RNE (consistent with GPU storage) revealed: the inherent intermediate difference (~0.05%) between fp32 and double in the highlight amplification area (UpgradeToneMap ratio≈4.26×) will cross the FP16 bucket boundary (example has been archived: cpu=4.00763→RNE 4.0078125, GPU fp32≈4.0055→storage 4.00390625; 5038/2M pixels distributed at ±1 ulp, all exactly 1 ulp). Ruling: Representable regions (<4.0) are verbatim equivalent to the original 0.002 bounds; ≥4.0 regions are ruled to be exactly 1 stored ulp due to absolute 0.002 being mathematically inaccessible to the correct fp32 pipeline. Final acceptance by independent reviewer (PASS).

## Phase 1 / phase1 / 2026-09-02T22:20:00+08:00

- Commit: The verification content checkpoint is registered in STATE.phases[1].commit after the Reviewer passes; the gate runtime working tree is a8feb21 + the environment change of the user installing Graphics Tools
- Command: `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate phase1`
- Exit code: 0 (outer layer 70 checks; inner phase1.ps1 55/55, run-id 7a535572145b4d73b25da192adf847ee, 9.1s)
- Build configuration: x64-debug (with D3D12 debug layer, running 10 frames and zero state error) + x64-release (300 frames) are all built through build.ps1
- Hardware/runtime identity: RTX 5070 / 0x10DE / driver 32.0.16.1656 / FL 12_2; staged nvngx_dlssnr.dll 165840496 / E16B...FC8E / Valid / NVIDIA; NGX SDK 310.7 official GitHub clone
- Logs/captures: logs/phase1/7a535572145b4d73b25da192adf847ee/ (harness-release.{log,json}, harness-debug.{log,json}, captures/)
- Quantitative result: **Release 300/300 Evaluate success 0 failure**; output meanLuma=0.49425 min=0.05098 max=0.94397 stddev≈0.327 allZero=false constant=false; baseline=1BD84180... style1=B5294CB6... intensity05=8A621726...(three hashes are different from each other); GPU timestamps nonZero=true avgMs=6.32; teardown release=0x1 snippetShutdown=0x1; deviceRemoved=false; **Debug run debugLayer=true and log 0 state/descriptor errors**
- Reviewer: First round of FAIL (1×P1: no-state-errors is idle grep, debug layer message has no capture channel; 5×P2) → After repair (ID3D12InfoQueue real access + gate two failable assertions + literal /containment/SEH/nanCount/debug30 frames) **PASS** (2026-09-02; independent run-id 0ede6908f036462f99ced2ccfe48f169 dual configuration fresh build; release 300/300, debug 30/30 infoqueue active 0 error; three hashes are exactly the same as the previous three runs; runId/exeSha256 is consistent with the independent Get-FileHash; control plane 1fb7afa..HEAD has zero changes; Reviewer work tree has zero mutations)
- Open P0/P1: none (P2 has three remaining records JOURNAL Cycle 017: teardown segment infoqueue drain, containment suffix vs prefix, and 200 retrieval limit - all are not blocked and will be processed incidentally in subsequent phases)
- Conclusion: Playbook §16 Phase 1 All thresholds (Init_Ext/Create successful, 300/300, non-black and non-constant, parameter variable hash, GPU timing, clean release, debug layer no state error [true assertion by ID3D12InfoQueue], capture exists) machine verification passed and reviewed by an independent Reviewer; Phase 1 is closed and enters Phase 2

Iteration record: 2026-09-02T21:56 First run 54/55 (the only red item is debug-layer-enabled, Graphics Tools is not installed on this machine); this run 55/55 after the user installs Windows graphics tools. For evidence of the previous process, see the JOURNAL Cycle 016 and WORKLOG Phase 1 entries. ## Phase N / Gate name / timestamp

- Commit:
- Command:
- Exit code:
- Build configuration:
- Hardware/runtime identity:
- Logs/captures:
- Quantitative result:
- Reviewer:
- Open P0/P1:
- Conclusion:

When the command is not executed, the artifact does not exist, or the Reviewer is not running, the field must clearly write not run / not available, and it is prohibited to use assumed, should pass or theoretical results instead.

## Bootstrap / preflight / 2026-09-01T17:16:32+08:00

- Commit: not available (local Git has not been initialized yet)
- Command: powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate preflight
- Exit code: 0
- Build configuration: not applicable; the application project has not been established yet
- Hardware/runtime identity: nvngx_dlssnr.dll size/hash/signature/signer passed; renodx add-on size/hash/NotSigned identity passed
- Logs/captures: command standard output; no Phase capture
- Quantitative result: 45/45 baseline checks passed, 0 failed; contains 8 protected control plane files SHA-256
- Reviewer: not run; bootstrap is not Phase gate
- Open P0/P1: none for Loop bootstrap
- Conclusion: Loop preflight available; Phase 0 still not passed

Checking in reverse: the same entry run with -Gate phase0, exit 1, accurately reports that Git is not initialized and scripts/gates/phase0.ps1 is missing.

## Audit / preflight / 2026-09-01T21:48:25+08:00

- Commit: not available (local Git has not been initialized yet)
- Command: `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate preflight`
- Exit code: 0
- Build configuration: not applicable; the application project has not been established yet
- Hardware/runtime identity: The size/SHA-256/signature verification of the two local files passed; this document review did not impersonate the GPU/driver probe of P0.1
- Logs/captures: command standard output; no Phase capture
- Quantitative result: 54/54 baseline checks; nine protected control file hashes, STATE sequence/evidence/bounds, ignore rules and binary identity all passed; source-snapshot memory single test was 17 files / 0 false changes / README mutation detected
- Reviewer: not run; this is a handover control plane review, not a Phase gate
- Open P0/P1: none for the control-plane audit; application Phase 0 has not yet started
- Conclusion: The cleaned Loop preflight is available, but no Phases are marked complete.

Contrary evidence:`phase0` exit 1 (Git and phase0 gate missing);`phase1` exit 1 (and hit requested=1/current=0);`cycle.completed=80,status=ready` exit 1 (state-loop-bounds); unlock Phase 1 exit 1 (state-phase-sequence) early. Both temporary STATE modifications were reverted and forward preflight was performed again.

## Phase 0 / phase0 / 2026-09-02T21:09:09+08:00

- Commit: gate runs on the 639fd48d working tree (including gate repair, running when not submitted); the verification content checkpoint is registered in STATE.phases[0].commit after the Reviewer passes
- Command: `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate phase0`
- Exit code: 0 (outer layer 70 checks; internal phase0.ps1 61 checks all passed, run-id a5fd6348b3084b44857b1f1ffc96a449, total time 308.3s)
- Build configuration: x64-debug (VEYRA_ENABLE_D3D12_DEBUG=ON) and x64-release (OFF) both pass scripts/build.ps1 real configure+build; probe exe sha256 debug=E75D22D04A9DCAADC31451FD6CA14A90CC86B5D1C2C736016BD2A47FE9EA683F,rel ease=0C1AB463E94588998D8BD1E4E11CAC5DBE6C44A9B97CD05308D6146401C9ED2C (JSON Self-reporting is consistent with gate independent calculation)
- Hardware/runtime identity: NVIDIA GeForce RTX 5070 / vendor 0x10DE / LUID 0x00000000:0x000000005D5F2320 / dedicatedVideoMiB 11943 / driver 32.0.16.1656 (registry nvlddmkm.sys) / featureLevel 12_2 / OS 10.0.26200; staged nvngx_dlssnr.dll 165840496/E16B...FC8E/310.8.0.0/Valid/NVIDIA Corporation; System32 nvofapi64.dll 32.0.16.1656
- Logs/captures: logs/phase0/a5fd6348b3084b44857b1f1ffc96a449/ (probe-debug.log/json, probe-release.log/json)
- Quantitative result: exports 5/5; Debug window 3s/303 frames; **Release window 300s/30002 frames, deviceRemoved=false, reason=0x00000000**; git ignore 7/7 probe passed; git-sensitive-files none tracked; D3D12 debug layer Not available on this machine (0x887A002D, INBOX has been recorded, non-Phase 0 access control item)
- Reviewer: PASS (2026-09-02, new context read-only sub-Agent; independent re-run preflight exit 0 / phase0 exit 0, self-built run-id a55d5fb41b164abc88fc2760f0b635ec, 300s/30003 frames; BASE_COMMIT 2086282 verified by cat-file; control plane nine files diff is zero; runId/exeSha256 anti-stale mechanism verification is valid; 4 P2 reinforcement suggestions, no P0/P1; working tree fingerprints are consistent e69de29b)
- Open P0/P1: none
- Conclusion: Playbook §16 Phase 0 All threshold machine verification passed and reviewed by independent Reviewer; Phase 0 is closed and enters Phase 1

Iteration record: 1st run exit 1 (runtime:fileversion area comma format); 2nd exit 1 (SwitchParameter string conversion of -Clean:$false); 3rd exit 1 (ignore match of non-existent directory); 4th exit 0. None of the three repairs lowered any thresholds.

## Goal Cycle 001 / preflight / 2026-09-02T20:23:27+08:00

- Commit: not available (local Git has not been initialized yet and belongs to the P0.2 scope)
- Command: `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate preflight`
- Exit code: 0
- Build configuration: not applicable; the application project has not been established (P0.4 scope)
- Hardware/runtime identity: nvngx_dlssnr.dll size/SHA256/Valid NVIDIA signature passed; renodx add-on size/SHA256/NotSigned passed;`nvidia-smi` Measured NVIDIA GeForce RTX 5070 / 616.56 / 12227 MiB / compute 12.0; System32 nvofapi64.dll 32.0.16.1656; Windows 10.0.26200.9168
- Logs/captures: Command standard output (recorded in loop/JOURNAL.md Cycle 001); no Phase capture
- Quantitative result: 54/54 checks passed, 0 failed; tool chain actual test MSVC 14.44.35207 (cl 19.44.35226), CMake 3.31.6-msvc6, Ninja 1.12.1, DXC 1.8-1.8.2502.11, Git 2.53.0.windows.2, all with Playbook §1.4 Record consistency
- Reviewer: not run; preflight is not Phase gate
- Open P0/P1: none
- Conclusion: P0.1 acceptance is established - Goal Agent personally captured the preflight + tool chain/GPU/driver evidence to replace the handover baseline; Phase 0 has not yet passed (P0.2–P0.9 has not been completed)

## Fast-track control rebaseline / preflight / 2026-09-03T15:59:14+08:00

- Commit: not yet checkpointed; working tree based on `7b85752`
- Command: `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate preflight`
- Exit code: 0
- Build configuration: x64-release configure/build also executed, exit 0 (`ninja: no work to do`)
- Hardware/runtime identity: root `nvngx_dlssnr.dll` size/hash/Valid NVIDIA signature all rechecked by preflight; RenoDX add-on size/hash/NotSigned identity rechecked; no addon loaded
- Logs/captures: command output only; this is control-plane evidence, not a Phase 5 runtime gate
- Quantitative result: 68/68 preflight checks; protected control set is exactly 10 files; final manifest hash `332DB6AA1D5F109F8D6CA729985F2110FAB5AD57C086B155D5BBFDE0015D7A75`; STATE ledger 0–7 valid; sensitive Git paths none tracked
- Adversarial consistency pass: fixed the sole SR/Guidance graph-order contradiction; Product Spec, Playbook and competitor audit now all require `ingress -> optional SR(Zero) -> post-SR Guidance -> Feature 18 -> FG`
- Local DLSSG source identity recorded: SDK 310.7.0 `nvngx_dlssg.dll`, 7,519,856 bytes, SHA256 `135EAF0733C1E37381A8C28ABCF7A862404A54132B81787C04E35D09EFC5E36F`, valid NVIDIA signature; not yet staged or executed
- Reviewer: not run; P5.0 is a user-authorized control rebaseline, not the Phase 5 completion gate
- Open P0/P1: old `scripts/gates/phase5.ps1` is obsolete and must be replaced before Phase 5 can pass; recorded as next backlog task
- Conclusion: Fast-track control plane is internally consistent and fail-closed; no new Feature 18/NVOF/DAV2/DLSSG/Capture/Export success is claimed

## Launch V1.2 4K control rebaseline / preflight / 2026-09-03T16:53:03+08:00

- Commit: not checkpointed; working tree based on `7b85752`
- Command: `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate preflight`
- Exit code: 0
- Build: x64-release configure/build exit 0 (`ninja: no work to do`)
- Quantitative result: 70/70 preflight checks; protected control set exactly 10 files; manifest SHA256 `77A9414588B0EF09156CB97EDF3618AF36D63DF12C5E2E3F8E15743292B96921`; cycle limit 24/120; four external/distribution blockers recorded
- New invariants: native 4K Player/Capture/Export; A/B and A/B/C windows bounded at 2/3; lookaheadFrames is not fabricated latency; D3D12 NVENC H.264+HEVC; release-candidate/distribution-blocked consistency checks
- Runtime scope: control-plane only. Native-4K Feature 18/NVOF/DAV2/DLSSG/Capture/NVENC were not executed and are not marked passed
- Reviewer: not run; P5.0b is a user-authorized scope/control rebaseline, not Phase 5 completion
- Conclusion: Launch V1.2 control plane is fail-closed and ready for P5.1

## Phase 6 - DLSSG 2X and real-time engine (2026-09-04, session partial)

### fg-cap (manual-cap1)
- FG.Available=true (Get(ull)=0x1 Get(i)=0x1), FeatureInitResult=1, NeedsUpdatedDriver=false,
  MultiFrameCountMax=5, MinDriver 520.0; GPU=RTX 5070 driver 32.0.16.1656; HwSchMode Default=system default.
- logs/phase6-manual/fg-cap.{log,json}

### fg-test true and false proof (regression-fg / manual-fg3)
- translation: realFrames=60 usableGenerated=59 dup=0 disableFlag=0; minBlendResidual=1.058
  (baseline 1.106, threshold 0.664); maxTrueResidual=0.171 (threshold 0.553); maxMidpointErrorPx=1.27;
  directionCorrect=true; ptsMonotonic=true; generatedMeanLuma=60.2. 
- cut: usable=58 (58..58), crossCutGenerated=false, resetIssued=true. 
- mvecConventionWinner=pixels-scaled-1-over-w; createResult=0x1; NeverProvided=0xB8. 
- Self-calibration description: The blend criterion is not a fixed threshold, but a precise intermediate frame rendered by the CPU as a baseline. Requirements |gen-blend|>0.6×baseline
  and |gen-truth|<0.5×baseline - blend impersonation (residual ≈ 0) and repeated frames (hash equal) will FAIL.
- logs/phase6-manual/fg-regression.{log,json}, captures in fg-truth runs.

### audio-test (audio4)
- eventMode=true 48000Hz buffer=1056; framesPlanned=192000 framesWritten=192000;
  underrunsSteady=0; maxAbsDriftMs=0.015 (LSQ slope n=349, offset range [-10.26,-10.22]ms is
  IAudioClock quantization); pauseFlushWorks=true. exit=0.
- logs/phase6-manual/audio4.{log,json}

### player probe scene (pp-run11 1080p / pp-4k1 4K)
- 1080p: exit=0; playPause/seek(10)/resize=true; maxAvDriftMs=32.0; nrToggle=true fgToggle=true;
  presents=1306 fg=1156 nr=953 sr=953(1080p→4K); normalPathReadback=0;
  mvecSource=zero-motion-fallback (NVOF frame is blocked by the injection layer, see WORKLOG system discovery).
- 4K: exit=0; full toggle true(SR 1:1 bypass); nr=1080 fg=1068 drift=32.0 maxInFlight=7.
- logs/phase6-manual/pp-run11.{log,json}, pp-4k1.{log,json}

### Endurance (officially 5min×2) - running, will be recorded after completion

### Durability(Added on 2026-09-04)
- 15s smoke: 4K30 internal=59.07Hz(fg 505), 4K60 internal=111.87Hz(fg 778) - engine timelines are correct.
- 5min×2 formal (endurance-full): FG generates health (13290+12998, ~44/s), NR 26299, drift 38ms, readback=0,
  But presents drops to 10.5/7.2Hz and WS grows to 4.8GB → FAIL (honest record).
- Leak positioning matrix (all GRAPH_OFF+PRESENT_OFF pure paths, pace samples):
  4K+audio +150KB/frame; 4K without audio +150KB/frame (audio excluded); 1080p +16KB/frame (proportional to frame bytes);
  The decoder is disabled for global reconstruction every 400 frames; NR/FG/GPU graphics/rendering are all excluded (decode-only is also leaked).
  → Leak in in-process allocation of FFmpeg sw decoding path, suspected to be related to the allocator hook of the injection layer (or the vcpkg build behavior).
- Present upper limit: Each time the injected layer false alarm device-removed Present ~17ms → display link upper limit ~59Hz;
  The 120Hz internal timeline of 4K60 has shown that the link is unreachable (44+44=128/s events on the engine side have reached the standard).
- D3D12VA: Turning on +pool warmup (before view) is successful, but intra-frame decoding is dragged to ~8fps → fallback to software decoding (VEYRA_HW_DECODE=1 can be retested).
- logs/phase6-manual/{endurance-full,diag-*,recycle-test}.{log,json}

### Phase 6 Component Conclusion
- Verified (green): P6.0 gate fail-closed; P6.1 FG capability/create/eval/release; P6.2 FG true or false
  (Self-calibration blend baseline); P6.4 WASAPI; P6.3 PresentSink (flip-discard+graphic presentation+window zoom fallback);
  P6.5 engine (bounded queue/late discard/seek resynchronization); P6.6 dual scene player probe exit=0.
- Blocking (red, system level): 5min 4K durable memory growth and rendering rate cap; NVOF in-frame boot (DLSSG degrades with zero boot,
  JSON mvecSource explicit annotation).

## Phase 6 session 2 Supplementary Recording of Evidence (2026-09-04)

### AVPacket leak eradication (src/media/FFmpegDemuxer.cpp av_packet_unref explicit)
- FFmpeg-only 40s(VEYRA_GRAPH_OFF+PRESENT_OFF+NR/FG/AUDIO off; sampling every 10s pace):
  4K+audio 536/536/536MB; 4K without audio 537/538MB; 1080p 523MB - all stable (logs/phase6-manual/leak-{avaudio,decode,1080}.log)
- Control: 4K 5-minute WS growth of 4835MB before repair (endurance-full.json).

### phase6 gate self-test
- gate:self-control-chars::clean (the script contains CR/LF/TAB external control characters, which is FAIL).
- Repair lines: 178/179 (clip path U+000C) and 182 (ffmpeg bin path U+000B/U+0008/'installedd'), byte level repair.

### Present failure discrimination matrix (same binary, 600 times/round)
| Configuration | result |
|---|---|
| Naked (window + swap chain + clear screen) | ok=600 |
| +NGX core / +snippet / +capability / +FG create | ok=600 ×4 |
| +SRV writes directly to the visible heap | ok=0 (all DEVICE_REMOVED, INVALID_CALL, no DRED) |
| +SRV writes directly to the invisible heap | ok=600 |
| +UAV / +CBV write directly to the visible heap | ok=600 ×2 |
| +SRV copied by staging | ok=600(retest×2) |
| Same semantic probe but different address (stage13,mask=0..64) | ok=0 (retest × 2; vsync=1 both failed) |
| Engine (no view) | 681 presents 0 failed |
| Engine + UAV only / raw-SRV only | Lost to resize+1s after 440/439 times |
| Engine + any texture SRV | Lost on the 1st time |
| Process module scan | Only NvTelemetry×2 is a foreign module |
Log: logs/phase6-manual/{bare-s*,mtx-s*,r9-*,r13*,b13-*,kn-*,vg-*,bis*,nofeat-*,nopso-*,small-sink}.*

### state
- Wait for user A/B (close the capture/coverage software and then rerun the stage13 probe) → determine the root cause of the overlay software hook or driver defect.

## Phase 6 session 3 Evidence (2026-09-04)

### descriptor_present_probe (standalone, no NGX/FFmpeg/NVOF/WASAPI; diagnostics fully on)
7 cases × 3 rounds PASS(exit 0,presentSucceeded=600,presentFailed=0,removedReason=S_OK,
errMessages=0,corruptionMessages=0):
A bareClear / B nonVisibleSrv / **C directVisibleSrv** / D copiedVisibleSrv / E boundHeapNoDraw /
F sampledSrvDraw / G uavThenSample. logs/phase6-manual/dpp/r{1,2,3}c{A..G}.{log,json}

### Root cause real hammer
- nr_harness/parity_compare.cpp:543 Existing comment "MipLevels = 1; // 0 is invalid; the debug layer removes
  the device" - the old makeSrv happens to have MipLevels=0 (illegal) → device removal is shown on Present. All old matrices are thus closed.

### Player after repair
- 1080p(fixed-1080):Present FAILED=0;NVOF 305/0;FG 305;NR 331;SR 353;mvecSource=nvof;WS +206MB;
  seek 10/10;resize OK;drift 262ms (exceeding the standard, pacing needs to be repaired).
- 4K(fixed-4k):Present FAILED=0;NVOF 288/0;FG 288;all toggle OK;drift 262ms (same as above).

### void correction
- The stage9/stage13 discriminant matrix of the previous session, "staging workaround effective", "driving 616.56 defect/injection layer" conclusions
  All are invalid (nested brackets cause stage9 to not be executed, false positive).

## Phase 6 session 4 evidence (2026-09-04, user command s5)

### P0.1 Audio acceptance (A short test)
- p4b-1080.json: audioUnderruns=0, audioOverruns=0, audioBufferedMsEnd=1007.3,
  audioClockPtsMsEnd=55382.7 (60s consistent ending), audioSeekCount contains 10 seek.
- The old decodeUntil absolute time comparison bug (16974 overrun) has been eradicated.

### P0.2 drift quantile (no truncation)
- p0-1080.json: driftMinMs=-1049.0 p50=853.2 p95=3776.6 p99=4402.9 max=4502.5,
  latenessSampleCount=565 (all records before present).
- p4b-1080(NVOF grid-4 rear): p50=821.4 p95=2844.6. droppedLatePresents=0.

### P0.4 NVOF S10.5/grid-4/direction
- nvof-dots.json + log: random dots +8px(grid-4 SHORT2): dx p50=-32.06(raw=-1026)dy=0;
  Pixel unit=raw/(32*gridSize) (actually measured 4 times factor); direction current->previous (negative).
- caps: nvOFGetCaps is called successfully but the grids list returns empty, min=max=32 (recorded truthfully, parameters to be checked).

### P0.5 pass GPU (serial fence+QPC,VEYRA_GPU_TS=1)
- ts-1080.log gpu-pass-ms: upload 0.01 | yuv 0.00 | sr 0.00 | encode 0.00 |
  nvof_call 0.18 | nr 2.34/2.75 | decode_blit 24.68/26.01 | fg 2.37/2.70 (p50/p95, ms)

### P0.3/P0.6
- PresentItem resource binding/epoch/fence is in the source code (present uses item.textureSlot;seek++resetEpoch);
- ResizeBuffers: queue-idle fence + reference release + hard fail (no DWM fallback).

## Phase 6 session 8 Evidence (s9, 2026-09-05)

### fault-injection(nvof-fault-inject.json,exit 0)
7/7 REJECTED-CLEAN(null-device/inputA/inputB/flowOut/costOut/inFence/outFence, one example each,
All return false + InvalidArgument + initialized=false, no crash, no NVOF side effects).

### InfoQueue three stages (iso11-full-L1)
startup: stored-cleared=1 | runtime: stored=3178 retrieved=3178 failures=0 err=0 corr=0
warn=0 info=3178 cap=unlimited saturated=0 | (The teardown stage has not been reached due to the swap chain crash).
Old bug comparison: failures==stored at capacity 1024 (two-stage retrieval fails completely under GBV) - fixed.
### message-ID sample
All 3178 entries are INFO level (debug layer general tracing); ERROR/CORRUPTION=0. Representative ID histogram at
JSON diagHistogram (read on demand).

## s10 — NVOF/GPU/InfoQueue teardown ownership — 2026-09-05T01:45:00+08:00

**Task**: Fix and verify NVOF/GPU/InfoQueue teardown ownership (user session-8 command s10-I~V).

**Result**: All natural return; matrix 8/8; three root causes repair (non-suppression).

### Release order (implementation)
- in-scope:lastNvofSignal save → stub JSON(INCOMPLETE) → stop producer/audio → ring-wait-idle →
  nvof-out-fence-drain(HRESULT+waitResult check, hard failure)→ ring-wait-idle-2 → queue-final-drain
  → NR/FG/SR release → nvof-unregister (texture alive) → release-nvof-resources (4 textures, DLL loading)
  → nvof-shutdown(destroy+FreeLibrary)→ nvof-event-close → ngx-params-destroy → iat-shim-restore
  → ngx-core-shutdown → staged resources are explicitly released (rtvHeap/passes/guidance/frame/working/upload).
- Scope end: Natural destruction of resources (device survival).
- post-scope: sink-shutdown (swap chain before queue; backbuffers→swapchain→window→factory)→
  ring-shutdown → teardown scan → ReportLiveDeviceObjects → final scan → InfoQueue.Reset →
  context-shutdown → demuxer/decoder → final JSON (processCompleted=true only before natural return).

### root cause evidence
1. NVOF texture FreeLibrary post-Release SEGV:t10-L0-r2(17:11)"before release-nvof-resources"
   Post-crash; post-fix same-group tag passed. Ownership rules have been written to NvOfSession.h.
2. 0x87D:WER event 1000(exception 0x0000087D,KERNELBASE.dll);PowerShell Start-Process
   Actual measurement TRUE_EXIT=2173(0x87D); After SEH capture, the InfoQueue immediately sweeps out the trigger message:
   id=921 ID3D12Resource final-release with GPU operations in-flight on Command Queue. 
   Root cause = last Present is submitted after the final fence signal, waitIdle is not overridden. drainQueue after repair
   L1/L2 three-stage 0 ERROR (repair non-suppression; irrelevant to NVOF, s9 three-party interaction conclusion withdrawn).
3. NF empty handle: NR evaluate seh=0xC0000005(nrHandle==nullptr)→ break skip in-scope teardown
   → Reverse the destruction order on return SEGV. toggle press nrHandle Post-Gating NF Natural 12.

### Matrix (all natural return, ExitProcess prohibited)
| run | exit | nvof exec/fail | diag rt/td/fin err |
|---|---|---|---|
| L0-r1/r2 | 12/12 | 450/0 | off |
| L1-r1/r2 | 12/12 | 450-451/0 | 0/0/0 |
| L2-r1/r2 | 12/12 | 427-430/0 | 1764-1772(runtime GBV id=938)/0/0 |
| NF-r1/r2 | 12/12 | 0/0 | off |
- fence drain every round expected==completed==lastSignal waitResult=0;mvecSource=nvof.
- New blocker:L2 GBV id=938 GPU_BASED_VALIDATION_DESCRIPTOR_UNINITIALIZED (engine runtime,
  Non-teardown;Samples in JSON diagErrorSamples;verdict correct FAIL).

**Original log**: logs/phase6-manual/t10/{L0,L1,L2,NF}-{r1,r2}.{log,json};L1-r3.json is before repair
INCOMPLETE stub crash sample.

## Control rebaseline audit / 2026-09-06T13:50:17+08:00

- Type: read-only implementation/status audit plus user-authorized control-document rebaseline; **not a Phase gate**.
- Pre-change preflight: 70/70, exit 0.
- Current Release build: exit 0, Ninja no work to do.
- Valid retained evidence: Phase 0–4 checkpoints; historical Feature 18/SR/parity/NVOF/DLSSG/WASAPI/Present component artifacts.
- Invalidated conclusion: historical Phase 5 product-level pass. Exact reasons: `src/core/EnhanceGraph.cpp` is metrics-only; old phase5 gate accepts a depth manifest without a provider; its second “4K” endurance run uses the same 1080p source/path.
- Current Phase 6 truth: t10 L0/L1/L2/NF matrices naturally tear down, but every scenario verdict is FAIL. Example `logs/phase6-manual/t10/L0-r2.json`: driftP95=2828.229ms versus 50ms threshold, NVOF execute/fail=450/0, FG=450, readback=0. L2 has 1764–1772 runtime GBV id=938 errors.
- Product artifact check: no `apps/veyra`, CaptureCardSource, ImageExportSink, VideoExportSink or working DAV2 provider; `tools/player_probe/main.cpp` is 3641 lines.
- Worktree check: 31 porcelain entries before the control update and 44 after it; uncommitted Phase 6 code preserved; no reset/clean/checkout performed.
- Dependency correction: `third_party_local/nvidia/Optical_Flow_SDK_5.0.7` exists; Video Codec SDK 13.1 remains absent.
- State action: Phase 5 reopened; Phase 6/7 locked; lastGoodCommit restored to Phase 4 content checkpoint `8cdf1ea2f9b0bb1331f9219a2305cef5efd3c8d8`.
- No new RTX runtime test, phase gate, Reviewer or checkpoint was claimed in this audit.
- Post-rebaseline preflight: 70/70, exit 0; final control manifest hash `45A54E674D32A8055B338C0AE9B77F4A6440D7BC08D4BCF00D27CE8E01D556BF`; phase sequence/state/evidence/Git-pointer checks all passed.

## Repair v2 handoff — 2026-09-08
Current evidence and unresolved review findings: docs/REPAIR_PROGRESS_2026-09-08.md. Latest joint: logs/repair-v2/joint-bb22bfa233ee455ca030ba0eccdf5a86/result.json (15 software cases exit0; final static review NOT passed). Budget ledger: logs/repair-v2/runtime-budget.json, 260.5401069 seconds spent. User requested stop and new-session continuation; no new Phase pass.

## Repair v2 final known-fix delivery 2026-09-08
Joint joint-a077b89fd39348e4a49f4195c9d4e416: 18/18 software checks, 71.0278864s. EXE 1DFE9A6A6963A73350B7677392516DFB23E6C208FABF4514388457183DDDA266. Read-only review_known_fixes PASS in scoped fixes; global needs_review and old Phase fields unchanged. Per-invocation <=300 seconds; cumulative 346.3985650s preserved. Full evidence, failures and performance limits: docs/REPAIR_V2_DELIVERY_2026-09-08.md. No capture or publication.

## 2026-09-08 UI0–UI9 final software record

Baseline ddc515d. Current EXE 2DE33230CD3A6556BC8E1399DD93BB8959B8EF37B2BACEF23D1486590AA4D3C6. Final app build logs/ui-dual-mode/build-upload-direct.log exit0; source-only integration test build build-threaded-test.log exit0. UI logs/ui-dual-mode/de337338b71e43618c4beaa488d54afb/result.json: 15 subprocesses exit0/109.583s; switch40 P95 4.2ms/max13.591, 446 submissions/epoch1/maxgap20.3844ms/no Create/reset/open; GDI/handle stable. Repair logs/repair-v2/joint-91436d0b0f4145c2b6fe6794ff146c68/result.json:18 exit0/70.7119369s subprocess sum, lifetime ledger487.6690411 preserved. Current-CFR supplement logs/ui-dual-mode/4k-f764b1a5ef894f46b050cbbf728103ec/result.json:23 checks/14.178107s PASS, actual 1-vs-4-thread 4K H264/HEVC B-frame first read and post-EOS seek0 reread, effective YUV pixel Adler32 and PTS equal, native4K 12+11+1=24frames/120fps/0.2s/AAC/decode/cancel.

Protected gate logs/delivery/39c5c9d100234c92beaf7eb5d5cab1c0/result.json remains FAIL at legacy23 assertion, 34.736374s. Earlier runs de8ddbf1e89c41d78543802c299f3a3a and 64e5c18cc8834dfba5f991549d726477 failed player lateness at45.95/55.68fps. Historical1080 flow/FG/output gate cannot prove current full4K performance. Bounded four-thread file decode, fenced direct YUV upload and .2ms FG readiness polling preserve full4K base/flow/FG/output, NR1080; current59.55fps/P951.77ms, NR248/NVOF247/FG247, Create/Evaluate0x1 Success. Never weakened protected assertions or lowered extents. Root/staged NR and addon hashes match; seven protected hashes unchanged; deleted user test video remains absent. No capture or publication.

Visual checks via native UI: same EXE daily-current.jpg/professional-current.jpg in logs/ui-dual-mode/visual-candidate, transparent bilingual subtitles, complete four-card Pro repaint. Other visual states from prior same-UI candidate include capture setup only, export, diagnostics, 800x600 drawer, 2560x1440 fullscreen, and edit focus. Earlier subtitle/layout/mode-latency failures retained and repaired. Readonly review_dual_mode reviewed code and evidence; exact final conclusion in docs/REVIEW_UI_DUAL_MODE_2026-09-08.md. Historical Phase fields are not UI proof. User authorized normal shutdown after local task completion; final checkpoint and shutdown dispatch recorded separately.

Next: user visual/capture audio/latency acceptance. Report docs/UI_DUAL_MODE_DELIVERY_2026-09-08.md.


## 2026-09-08 UI repair v3 final software record
Baseline b6b251d; build16 exit0, EXE B1892C51E8AFC27D7223E271D48D93107C34CAA96BC4014DFF6F45FDE0D7BF74. Native logs/ui-repair-v3/3fb66a3472264eb4abc1fc61917839a8/result.json:11 commands PASS/81.0014012s. UI logs/ui-dual-mode/13e2d933fe66477797a71b32612af303/result.json:15 commands PASS/141.1874955s. Repair logs/repair-v2/joint-f3c40457ea02481c87dfce0739f51c74/result.json:18 cases PASS/70.4781915s subprocess sum; cumulative558.1472326s retained. Current4K logs/ui-dual-mode/4k-719b7f3002fa42b88abbad8ba0262137/result.json:23 checks PASS/13.7508573s. Every invocation <=300s. Actual RTX Feature18 Create/Evaluate0x1 and actual SR PNG/video dimensions/decode recorded. Switch40 P958.191ms/max9.963ms;442 submissions/epoch1/maxgap18.1116ms;GDI12 andhandles721 stable. Independent readonly review_ui_v3 PASS scoped fixes; see docs/REVIEW_UI_REPAIR_V3_2026-09-08.md.
True DWM red/blue desktop proof in desktop-red-final.jpg/desktop-blue-final.jpg (build14 material main path unchanged); actual finalbuild16 Daily/Pro/scroll/diagnostic/fullscreen-hidden screenshots in logs/ui-repair-v3/acrylic-*-final.jpg; Ctrl+A/0.75 input/copy/paste verified. Video and subtitles remain opaque/sharp, empty video black. Removed simulated application artwork. Native reject bfc72 FAIL preserved; corrected observer begins500ms after backend rollback; final log independently shows checkboxfalse->true with draft always preserved. Earlier export cold-start timeout and old-gradient performance failures preserved in report.
Protected delivery04388 FAIL legacy23 assertion; protected7 unchanged and fixed root/stagedNR/addon match. Old global Phase7 needs_review retained; no capture, public package/push or shutdown. Next: user visual/capture acceptance. Full report docs/UI_REPAIR_V3_DELIVERY_2026-09-08.md.


## 2026-09-08 UI controls v4 (interactive; not a new Goal)

User requested direct bottom controls, a free consistent icon set, and glass app selectors. Baseline97ccd19; single writer retained. Native toolbar + Lucide ISC/MIT subset + accessible list/combo popup implemented. Fixed DeferWindowPos hide/show merge, SR effective-state sync, popup synchronous cancel and focus/notification lifetimes. True desktop acrylic and opaque video retained.

Final executable7EEA31511FFA649F3E6B0829F5D1D3A5D454010167A70137786D4430F71E9514: controls/14popup cases PASS1.312s, switch40 PASS15.008s, nativeNR/SR/NaN/bottom controls PASS25.858s. Previous build differs by12DIP compactSR width: fullUI PASS141.503s; image/video/SR/export PASS80.914s. Evidence is version-qualified in docs/UI_CONTROLS_V4_DELIVERY_2026-09-08.md, not combined into a fake Phase7 pass. Actual1280/720 and popup keyboard screenshots retained locally. Independent readonly review scope recorded in docs/REVIEW_UI_CONTROLS_V4_2026-09-08.md. Protected hashes unchanged. No capture stream, runtime change, upload, packaging or shutdown. Global needs_review unchanged. Next: user UI and original capture acceptance.

## 2026-09-08 optimization blocked audit 2

Previous Goal turn classified progress (identified preflight failure and exact authorized-README origin). This automatic continuation is no progress, not a verified process wait: README still F226D0A7 versus expected 781FAFD8; manifest still 26559334; no STOP and no explicit authorization received. Proposal unchanged, no product or control edits. Same blocker for second consecutive Goal turn; goal remains active under the three-turn blocked threshold. No build/GPU/gate rerun performed.

## 2026-09-08 optimization blocked audit 3 — Goal blocked

Previous and current continuation classified no progress, not verified process waits. Read-only revalidation confirms unchanged README F226D0A7 / manifest expectation 781FAFD8, manifest hash 26559334; no explicit authorization for the exact two-hash synchronization. Same blocker for three consecutive Goal turns including startup. Under the explicit control-plane stop rule there is no permitted independent implementation remaining. Mark Goal blocked, retain full Q0–Q8 scope and unapplied proposal; no product/control edits, build or GPU test. Resume requires explicit authorization recorded in INBOX, then exact synchronization and fresh preflight. Not complete.

## 2026-09-08 Q1a RGB / odd dimensions and static NR isolation

Phase 7 optimization remains in progress. Q1b large-image tiling, Q2 zoom and Q3-Q7 quality work are not passed. Real capture remains unexecuted.

Changes: ResolutionPlan/EnhanceGraph accept odd extents up to actual single-texture 16384; WIC arbitrary 8192 guard removed with checked UINT byte bounds; RGB upload and RgbToLinear avoid 4:2:0 conversion; PNG negotiated BGRA packing fixed; ScaleBlit exact 1:1 load avoids long-image floating-point interpolation error. Static images skip NVOF and FG capability/Create/warmup, reject FG enable, normalize image settings to 1X. Product per-export integrity checks unchanged.

Build command: powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release (exit0; logs/optimization-goal-20260908/build-static-final.log).
Image command: powershell.exe -NoProfile -ExecutionPolicy Bypass -File logs/optimization-goal-20260908/run-image-tests.ps1 (latest image-c17dd1e5813b494e9d25344ebd0c93e1, exit0,4.4185s; EXE 60EEF44E1E36B97182D0EE53A09A782444D7AA01864CD1B617D5677703CF9008).
Five NR-off cases 1x1,257x513,97x9001,4097x257,257x4097 have max RGB error0 and exact PNG readback. 257x513 and97x9001 real NR: Feature18 Create0x1 Success,handle non-null,SEH0,Evaluate1,nonblack output. FG capability/Create absent; direct enable and 2X apply rejected. This proves execution/dimensions, not NR quality equivalence.

Historical failures retained: image-ece8... missing shader dependency (fixed CMake); image-fe18... long1:1 error6 (fixed ScaleBlit). phase7-rgb failed old 23-frame assertion: actual 12source+11generated+1hold=24,120Hz,0.2sec,audio preserved. Developer delivery gate now checks all those identities/duration/rate for H264/HEVC; it does not change export behavior or add product scans.

Gate command: powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/loop-gate.ps1 -Gate phase7. Q1a run4c37adc29e6e406c9f7e398fd2a286cd passed; independent reviewer run3af42697442443a6b79e3aab2e78c04b passed41.461s. Static-FG fix runb3c3df19f8b94d3eae6bcfde6aa68679 exit0 preceded final controller normalization/test assertions, so do not claim identical final executable coverage. Independent review_rgb_foundation scoped PASS with P2 static-FG finding subsequently fixed; this subsequent fix awaits review.

Next: Q1b bounded tiles using the same EnhanceGraph, full-size image export and viewport rendering. Inputs beyond single-texture limit still fail explicitly; memory/model/codec limits are real and arbitrary input support is not complete. No runtime replacement, push, artifact upload, packaging or shutdown.

## 2026-09-08 Q1b tiles and Q2 preview candidate (cycles 53–54)

Previous turn classified progress, not wait/no-progress. Fresh preflight passed; STOP absent. Q1a static FG isolation integrated into Q1b. Added TiledImageProcessor using shared EnhanceGraph (1280 core,128 context halo,64 overlap feather; spatial tiles reset independently). Real full-sized CPU result retained for image save. EngineControllerImage presents bounded viewport sampled from full result, reprocesses on settings only, supports original comparison, cancel and rollback. Normal presentation uses PreviewView UVs; professional wheel anchors cursor, middle pan/right reset; new media/daily reset fit. Product video export integrity unchanged.

Release build: scripts/build.ps1 -Root . -Preset x64-release, exit0; logs/optimization-goal-20260908/build-q1b-final.log. Current app SHA256 0409DACD716950F3B674D0B105AAC9972B1B85A8AAC8362EECAA27314166F0E6. Shader identities recorded separately; EXE hash alone does not prove shader identity.

Tests: image-55da6ef7d941450cbbb8d934852191a0, exit0,6.400s (run-image-tests.ps1,275s watchdog). NR-off single texture five sizes exact; 17001x17 and17x17001 tiled14 each, maxError0 including independent half-transparent white->188/transparent->black fixtures; cancellation after first tile returns no output. Real NR97x17001:14 tiles,14 Evaluates, full dimensions,PNG exact readback (pixel quality/equivalence not asserted). Earlier single257x513 and97x9001 real NR remain covered. UiContractTests pass includes pointer anchoring/inverse wheel/pan math.

Application --smoke-zoom --smoke-seconds 9/10 tests: zoom-large-5ae8f78c7c5442ca982871c5638d7c82 (17x17001 NRoff) saved same PNG SHA3E3331C3FF73E636F4F37467F8F0175EE2F1158772E24A5EB0AC1F1A69F525C1 despite zoom; zoom-nr-7918200c1f554761b4af22d7ffd68db4 normal257x513 NR1 unchanged; final app zoom-large-nr-0b7a2fdd8cef4cc1855094d3d3cedbe8 NR14 unchanged,97x17001 full save. Session/revision/output extent preserved; zoom/pan/reset/daily flags pass. App processes bounded25s. Runtime output/dimensions covered; screenshot pixel comparison and real pointer hover routing still need stronger evidence.

Final phase7: powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/loop-gate.ps1 -Gate phase7 exit0; logs/delivery/bb35fca4c4e64b269caa7a5eb4243a2d/result.json 41.140s, same app0409..., all software checks pass. Prior run0ff376...41.203s is older app1B943... . Software gate is not full Goal approval. Q1 video model/codec edge limits and tiled visual seams/quality still need review; Q3–Q7 remain. No capture hardware claim, publishing or shutdown.

### Cycle55 reviewer P2 recovery fix — 2026-09-08

review_tiles_zoom independently passed software gates (3637158bbc434cb3aa6af32f9d62935c40.906s; image-bb9100790cf54d5c85237c8afc1da9d0 6.465s) but scoped verdict FAIL for unhandled save allocation exception and presenter-before-drain unwind. Finding accepted and repaired, not dismissed by green gates.

All-exit cleanup guard now drains shared queue before presenter/graph destruction. Large-image save and settings exceptions retain last successful result; ordinary image saves also preserve playback. WIC channel packing is bounded to row bands instead of another full-size image; existing decode-back extent verification remains unchanged. Partial file is CREATE_NEW-owned and removed after WIC closes on failure, or disarmed after successful rename. No new integrity scans or video-export changes.

Fault injection is opt-in VEYRA_TEST_LARGE_IMAGE_SAVE_THROW=1, once after actual WIC WritePixels (partial exists), not actual system memory exhaustion. App save-recovery-15610c7429934b15803b3e0a5cbc6751 9s smoke/25s watchdog: exception caught; session/output retained; same-path retry success; no partial remains; saved SHA equals source3E3331...525C1. Zoom session/revision/output assertions still pass.

Build scripts/build.ps1 -Root . -Preset x64-release exit0 (build-save-recovery-final.log/build-save-tests.log). Final app SHA5E7BC723B647903851C4DD0265F6CDC1A16BBDCE9AEEF07D6E213808F49BE95E. Image integration image-98845305ab6045a79311ef503ecfee9d exit0,6.515s: prior cases, cancellation, new PNG/JPEG multiple-band1024x3073 solid RGB fixtures pass. Final phase7 via scripts/loop-gate.ps1 exit0; logs/delivery/04815e94852a435a83840eaa45ba0ac1/result.json41.246s matches final app. Reviewer recheck pending.

Read-only Q3 diagnosis: CaptureCardSource packet duration is still default known0; downstream clamp selects83333 ticks incorrectly. Source colorInfo defaults BT709/SD601 but graph reads unresolved AVFrame fields and uses different transfer/matrix defaults. Capture RGB32 also leaves transfer/matrix unspecified and alpha is not guaranteed meaningful. Next Q3 must resolve once, carry actual sample/nominal duration, and retain explicit fallback logging; no Q3 code changes yet.

Independent recheck PASS for implemented Q1a/Q1b/Q2 and cycle55 save recovery; see docs/REVIEW_IMAGES_PREVIEW_2026-09-08.md. Current Phase7/Goal remains in_progress. Prepare local checkpoint only; next close remaining input/preview evidence, then Q3–Q7.

## 2026-09-08 cycles56–61: input/preview evidence, duration and color

Prior turn progress checkpoint3b2806b; clean startup and preflight passed, no STOP. Phase7 optimization remains active.

Two-dimensional2561x2561 image tests:3x3 tiles,NRoff maxError0 including intersections;NRon9 real Evaluates. Final combined image matrix image-97a039da3acf457b91046ba4e93831e1 exit0,9.532s. Earlier image4a730...9.300s before color changes. This verifies coverage/execution; natural-image neural seam/context equivalence still not asserted.

Actual VideoPresenter GPU framebuffer geometry: preview-pixels-96eb8b4f9f9b44668dcfb3cb7a935ede,exit0,<1s/25s watchdog. Fit/zoom/pan/reference/reset pixel assertions passed; fit.png/zoom.png viewed. readPresentedFrameForTest is explicit diagnostics only and has no production callers. Normal playback/video export do not read pixels back. Root-window queued hover/focus test --smoke-hover: hover-0579d93ffdf14b3db425da4da6dfc553 exit0,9s,actual WindowFromPoint route with focus on ModeSwitch button;zoom/pan/reset/session/revision pass. Initial hover-fe036...failed because smoke checked in same timer before posted message could run;log shows actual route immediately afterwards. Fixed smoke's150ms post-message wait, not product logic.

Actual H264 YUV444 video import: video-dimensions-4790082c088444288795325b778e400a,257x513 and1280x2561 each6frames,NR6/NVOF5,app exit0,6s smoke/25s watchdog. Old even and2160-height import guards no longer block these inputs. Does not promise unlimited model/codec dimensions or extend export codec contract.

Q3 duration: CaptureTiming derives duration from complete IMediaSample GetTime;missing stop uses negotiated nominal;unknown stays unknown. FramePacket default duration is unknown. Scheduler rejects zero/invalid duration as measured interval and uses explicit nominal fallback;clamps before integer conversion. Unit14 checks pass:30/60fps,knownzero,missing/invalidsample,huge duration. Initial build-duration.log failed Windows max macro;parenthesized numeric_limits(max) fixed. No physical capture test in this run.

Q3 color: shared ColorMetadata resolver combines declared AVFrame fields with source fallback (per-frame explicit wins,assumed values adapt to decoded format),SD601/HD709,YUV709/RGBsRGB defaults with assumed logs. Source metadata and graph swscale/shader share it;player and video export pass packet colors. Captured RGB32 source reports same resolved metadata. Explicit BT2020 conversion rejected instead of misinterpreted as709;HDR policy unchanged. GPU YUV neutral128 gives142(BT709),130(sRGB),189(linear);SD601red254,0,0 within golden tolerance. File parser defaults now use resolver. Capture RGB still traverses NV12 and remains a Q3 optimization task.

Commands: scripts/build.ps1 -Root . -Preset x64-release exit0 (build-color-capture.log); veyra_live_timing_tests.exe14 PASS (duration-unit.log); run-image-tests.ps1 (275s bound) and explicit25s-bounded PreviewGeometry/app tests. Latest phase7 via scripts/loop-gate.ps1 -Gate phase7 exit0; logs/delivery/f3fbdc84e9c54e718e03a94066df28bc/result.json41.453s appCDD4A16CC66A462A907EFA9EB82C10D22AA58A7B057BAEFDFAF4FB0EC055DC4F. Earlier duration gate e2fee...41.489s was previous app9A5C... . Latest small metadata-format changes covered by gate; GPU color goldens precede those small changes and await independent rerun. No new export integrity checks, publish, runtime change or shutdown. Independent review pending; Q4–Q7 open.

Cycles56-61 independent review_color_timing PASS: docs/REVIEW_COLOR_TIMING_2026-09-08.md. Full Goal still open.

Cycle62 RGB capture: image-1660346e66504f8bac949030915d7398 11.706s PASS, exact saturated color / opaque BGR0, cut1 NR4 NVOF2. phase7 8211c4bf969647d099f62cd3cd11d96a PASS; app410EE473... Review pending; real capture unexecuted.

Cycle62 independent scoped PASS: docs/REVIEW_CAPTURE_RGB_2026-09-08.md; full Goal not approved.

Cycle63 SR fixed image87b550aa16.462s and motion60c12206415.8s PASS; diagnostic failurebd4905c3 root-caused/repaired actual texture sizes. Official linear flags0x41; same-size/height-only validated. WORKLOG details; review pending.

Cycle63 reviewer scoped PASS: docs/REVIEW_SR_CONTRACT_2026-09-08.md. FullQ4 visual reconstruction and Q5-Q7 remain.

Cycles64-65 protection GPU imagea812c02d19.450s PASS, presets migration PASS, phase7b9de57f741.751s PASS, finalactualbuttons329fc51e UI9s PASS. App098F6950... NR-only, feather quality/SR/FG/natural andQ6Q7 open. WORKLOG details.

Protection P2 fixed; actualUIcd4088559s PASS dirty draft+master-off same revision indicators. App0654C61F... independent recheckpending.

Protection final independent scopedPASS: docs/REVIEW_NR_PROTECTION_2026-09-08.md; app0654C61F... phase7a178db7f41.477s. P2closed withdirty/master-off regressions; Q5b/Q6/Q7 stillopen.

## Cycle 66 - protection boundary diagnostics (2026-09-08)

Scoped test-only change in tests/integration/ImageDimensionTests.cpp: feather 2/32 pixels, disjoint regions, and partial 2561x2561 mask spanning central horizontal/vertical tile seams. No product code, export integrity or runtime changed.

Commands: scripts/build.ps1 -Root "$PWD" -Preset x64-release; scripts/loop-gate.ps1 -Gate preflight; logs/optimization-goal-20260908/run-image-tests.ps1 (275s watchdog); scripts/loop-gate.ps1 -Gate phase7. Build log build-protection-boundaries-final.log. Initial runs image-eeba5f9f5a934480ab91d3307fbdc74a (17.620s) and image-97deff3da67c4a3e94c731e561377964 (17.654s) failed a new test assertion: unsigned 192-x subtraction misclassified exterior pixels. Diagnostic per-mode evidence isolated the assertion; changed to 192.f-x, no product adjustment.

Maker image-262e170a7cef4014b6287f6c4c022f22 passed 21.828s. Independent review_protection_boundaries PASS with no introduced P0/P1/P2: preflight71; phase7 logs/delivery/d8846bbfe5d54b41b7b14327e8897975/result.json 41.695s/75checks; image-e8c7b9377cd94f68bd50fb189bd8b49c 21.916s. Actual Feature18 Create0x1 non-null SEH0; seven protection evaluations with original/baseline error0. Feather2/32 has 1581/15725 mixed channels, envelope error0. Partial nine-tile/nine-NR interior/exterior error0, envelope error1. Baseline comes from same run, dimensions verified.

Image-test SHA256 052F7DE99BB622DDF05F977D5431C8257F26330119CF7760072126C3DC655481. App remains 0654C61F11D9FC50436B964F385E4028E6458C4B9D186B6DCD5B0796C383B4F5. Reviewer tracked fingerprint f80219622037f7671d65046e14313267f9bb85ce unchanged.

Limits: these assertions prove endpoints and bounded nontrivial blending, not exact smoothstep or perceptual smoothness. Central seams covered, not every seam with a protected region. Moving HUD/temporal behavior, natural quality, SR/FG protection and private resource effectiveness remain unverified. Phase7 and full Goal remain in_progress. Next atomic task: moving-background/static-HUD protection matrix, then isolated optional NR resource contract; Q6 motion confidence/FG and Q7 candidate ROI remain pending.

## Cycles 67–68 - temporal protection and private-resource decision

Previous Goal turn was progress (3d73860 boundary evidence). Cycle67 normal temporal graph synthetic moving background/static HUD/caption replacements: final logs/optimization-goal-20260908/image-0f6adfcbc36b4eafb785d67f7a15e926/result.json26.004s PASS; 12NR/11NVOF/11motion frames per sequence, reset1/cut0, protected/outsideerror0. Positive controls changed1800777background and467773HUD channels;28350captionchannels genuinely changed to current input at frames4/8. Four actual captures saved per sequence; frame4 protected viewed. This is synthetic hard-mask proof, not natural footage or moving-mask/feather temporal quality.

Cycle68 adds an unset-by-default diagnostic NR parameter callback (EnhanceGraph.h/.cpp) and explicit optional-resource probe in ImageDimensionTests.cpp. No normal-path pixel readbacks, export checks or UI resource binding. Full private-resource expected contract FAIL is retained, not converted to PASS: R8 12.736s andRGBA8 12.912s exit1; Create/Evaluate successful/debug0, but ControlMask-one differs57 and UIAlpha-unprotected differs2 in final8-bit output. Raw protected output matches proxy while parity final differs8 from original. Diagnostic-state bug corrected; signedI32 andRGBA8 hypotheses did not fix mismatch. Full trail and primary citations: docs/NR_OPTIONAL_RESOURCE_FINDINGS_2026-09-08.md. Stop repeated hypotheses without new evidence; retain exact post-NR protection, proceed Q6. Final image executableF574508156F15E51B1E9FB932BBA3F96589E7B8A4B3DCA85DE71D046A3B6F6B0. Build via scripts/build.ps1 -Root "$PWD" -Preset x64-release, log build-nr-optional-format.log. Tests use run-image-tests.ps1 with275secondwatchdog; optional flags separately retain exit1. Independent review pending.

## Cycles67–68 independent review and checkpoint

review_nr_temporal_optional final scoped PASS; no introduced P0/P1/P2. Preflight71, phase7 logs/delivery/2b2498a58135471e981779c989390d31/result.json41.739s/75 checks; normal image6508c7ccffcc45c6a46ca158e14fe0d7 exit0/26.855s. Optional R8 image-d5f8d7387035495f95d22bc04d705857 exit1/12.753s andRGBA image-d997436007bd4a3c9214adbd550f0dd8 exit1/12.526s independently reproduce expectation mismatch with debug0. Optional failure is retained; no private resource integration approved. Reviewer actual frame4 protected PNG viewed; callback product-default-disabled and resource lifetime/state transitions verified. Diff fingerprint9bdf08fe0712eb335c4e1f027b450b2a3de0cfd8 unchanged. AppB48EB58A70FCB1B25014AD27688B7A3DA90058DD2BD8A0ED4AC383E57E2D0F1C, imageEXEF574508156F15E51B1E9FB932BBA3F96589E7B8A4B3DCA85DE71D046A3B6F6B0.

Existing P2 diagnostic gap found: tests/integration/RepairShaderTests.cpp still uses8 residual constants, actual shader requires24. Current graph image matrix uses24 correctly, but that old standalone harness cannot prove the current contract. Next atomic task fixes and validates this harness, then Q6 adds bounds/photometric motion checks and measuresFG; Q7 and natural comparisons remain open. FullGoal/Phase7in_progress; no practical capture/long-term/distribution acceptance claimed.

## Cycles69–70 - residual harness and fused motion validation

Cycle69 fixes existing P2 RepairShaderTests root constant layout8->24; actual GPU downsample and residual identity at strengths0/1/2 PASS, log shader-cycle69.log (60s watchdog); build-cycle69.log; gate-cycle69.log75PASS. Prior turn classified progress d2921d2.

Cycle70 NvofDensify now uses existing previous/current source-space encoded RGB with raw current->previous vectors. Cost>=32 rejects as before. When validation enabled, out-of-bounds reprojection clears confidence/motion; bilinear previous-luma vs current-luma mismatch smoothsteps trust from error.03 to.15, attenuating motion and existing cost confidence. This is a bounded heuristic, not a probability or safe history-exclusion guarantee. It fuses into existing dispatch (4SRV+2UAV); graph transitions A/B toSRV thenCOMMON after NVOF fence synchronization. No new textures, models, CPU readbacks or source-frame waiting. Default enabled; --legacy-motion is quality-probe-only A/B with distinct configHash and motionValidation0/3 JSON.

Standalone GPU matrix (before product GPU integration): known+2,+2.5,-2.5pixel displacement, high-cost cells, both-side out-of-frame, strong mismatch and partial mismatch. Final motion-shader-final.log: legacy128rejected/896retained; validated416rejected/408retained/200attenuated; errors0. Source geometry analytically known, not inferred fromNR outputs. Build-motion-validation/final/fractional.log exit0.

Actual SR60/NVOF59/NR60 plusGBV: motion-final-158d0996302841c68344adf749bda65f vs motion-final-legacy-af959ca76cb740a19ccada074c5d6a13, failures0. GPU command-list P50 3.7572vs3.8628ms, P95 24.8223vs24.5440ms, duration5.3vs5.5s; these noisy mixed-command measurements do not prove speedup or isolated shader cost. VRAM headroom7882MiB both. Normal image+temporal protection matrix image-e306179d8fa74490a54d50745f69db3a27.397s PASS; protected/outsideerror0 and freshcaption28350 retained. Each invocation<=275s. Export integrity unchanged. Final gate/review pending. Q6 still needs occlusion/scene/FG/natural corpus and A/B bidirectional ROI; Q7 remains pending.

## Cycles69–70 independent review

review_motion_validation scopedPASS, no introducedP0/P1/P2. Independent preflight71; phase7 logs/delivery/240031138e804d7f84a42a57a2069759/result.json41.996s/75PASS. Initial reviewer environment missingWindowsPowerShellmodulepath/Get-FileHash fixed; first failure retained, not product failure. Motion/repaired residual GPU tests PASS, logs review-motion_validation.out.log and review-repair_shader.out.log. Image29e690f3e6ba4492aab270cbbdefc06825.692s PASS, current protected/outsideerror0/captionfresh28350. Quality review-motion-2041c730446f48f9a4a5f846d13e8074 and legacy045036253b284931b5d5f3a7b4f61d98 bothSR60/NR60/NVOF59/GBV0/failures0,5.4/5.5s; Create0x1Success/SEH0. No speedup claim. All paths under logs/optimization-goal-20260908 unless explicit delivery.

AppD14DFB94A933E1BE85B9972CADB628BC58E320C26D53B4887F2102BFA2E48D46; quality21A265B0645BD8FA5556E527776155FD26AB7F65DF2EBAC9E523CF653D0988F1; motiontestC5F3AE03B74EB56B106C070FD275095811DE0CE18599411B564C1F2B85C25428. Reviewer trackedfingerprinte3db68bd6d230d63b0752d9f5d6fa84be6837252 unchanged. Product export integrity remains unchanged.

Limits: encoded-luma.03/.15 heuristic cannot detect isoluminant mismatch or repetitive wrong matches; shortened/zero motion does not prove safe model history exclusion. Unit matrix currently horizontalpositive/negative/fractional only; next atomic task extends nonzerovertical/top-bottom/cost31-32/intermediateconfidence, then actual occlusion/cut/FG comparisons and A/B bidirectional cost/benefit. Natural footage/Q7/physical acceptance remain pending. Phase7/Goalin_progress; scopedpass only.

## Cycles71-73 scoped scene repair candidate
See docs/SCENE_MOTION_CORPUS_2026-09-08.md. Motion vertical/cost GPU checks and scene14 checks PASS. Fixed all3 authored cuts missed by old .3 SAD threshold; actual shared graph logs150/300/301/302/450,600NR/594NVOF/debug0. Four other600frameclips zero new boundaries. Actual1080p2X export fg-scene-b1e15c6c88b64b00aee2b6af5f8c4990 exit0:600source/594generated/6hold/1200output; full diagnosticdecode1200,5boundaryholds matchpreviousYmean<=.049/255. Buildcycle73exit0. No exportintegrity change, no naturalquality conclusion. Frozen gate/review pending.

## Cycles71-73 independent scoped PASS
review_scene_boundaries no introducedP0/P1/P2; docs/REVIEW_SCENE_BOUNDARIES_2026-09-08.md. Independentpreflight71/phase7delivery55725c1cd58846c59342d5e62456277341.568s75PASS. Freshreview-scene-fc558d881d0b404fbe51e5f6f2ebd6e0:scene14/motionbothaxesdebug0;RTXNR600NVOF594/Create0x1SEH0;actualFG600source594generated6holds1200output andindependentfull1200decode. BoundarypreviousYerror<=.048694/255. Trackedfingerprint4343fa50af201ad1393b6bec4228e3c18fb4447dunchanged. Q6/Q7/natural/physical/long-term/distribution not passed.

## Cycle74 bidirectional candidate evidence
Shared optional BOTH session and realGPU diagnostic; defaults unchanged. docs/BIDIRECTIONAL_FLOW_EXPERIMENT_2026-09-08.md. Finalbidir-matrix-e47ef77e21b44baaa4eace596d6080cd360p/1080p/4Kall exit0/debug0, known+8/-8EPE.0442px.1080pnovelwrongaccept6330->12, correctbackground101392unchanged;4K25992->44/correct432992unchanged. Fixed-pair warmedthroughput1080p.836->1.510ms,4K2.974->5.571ms; notlatency/P95/naturalquality. Default remainsforward; no graph/exportintegrity/newmodel changes. Frozen gate/review pending.

## Cycle74 independent final scopedPASS
review_bidirectional_candidate: initialP2diagnosticfootprintalignmentFAIL repaired; independent640x129all4casesPASS/debug0 (novel191->73,good1411unchanged). Initial1080/4KindependentmatrixPASS remainsvalid. Finalphase7aea3d88148bf4e6b9c793cd99f95f7fb75PASSexit0; docs/REVIEW_BIDIRECTIONAL_FLOW_2026-09-08.md. Reviewerfinalfingerprint2d3745d722cd9931e12d9ec6200d14d4d66f9924unchanged. Optionalsharedcapabilityonly; defaultforward, no graph/shader/exportintegrity/model changes. Retaincandidatependingnatural/changingframeNR/FGROI; fullGoalopen.

## Cycle75 NR depth controlled response candidate
Newdiagnostictarget only. docs/NR_DEPTH_RESPONSE_2026-09-08.md; finaldepth-response-b8490565d1374d1c9a28a93ecc12b54dexit0/39.416s/debug0. Default/replacement/residentdepth0,1,gradient,checker:rawNRandfinalRGBchanged0;singleframe andall12temporalframes. Intensity0positiveandMVscale0/-1changemillionsofRGBchannels; explicit.5/repeatbaselineexact;NR12/NVOF11/motion11/reset1. Resident originaltexturecontentsmutated afterframe0 toexclude simplepointercacheexplanation. No basisfordefaultNRdepthmodel; SR/FGdepth nottested. Frozen gate/review pending.

## Cycle75 independent scopedPASS
review_nr_depth_response nointroducedP0/P1/P2. Independentpreflight71/phase7e67dc13783b24976a68fd1118c43a18841.694s75PASS. Actualreview-depth-9678e01163c949b999231759f1fe6fc6exit0/40.440s:all24casesreproduce,depthzerochange/intensityandMVpositive,NR12NVOF11motion11reset1/debug0. Raw/residentcopy/pointer/per-frame comparisonreviewed; no universaldepthignoredclaim. docs/REVIEW_NR_DEPTH_RESPONSE_2026-09-08.md. Trackedfingerprintca90e967b7f2c588749b2eaf8dc516fed4b7eaadunchanged; exe0A0CA21053F6CDE55CB023A6AD3D71A24EEEE1C91BA6B91E2E57B894A4D8859A. Do notadddefaultNRdepthmodelwithoutnewbenefitevidence. SR/FGdepth/naturalreconstructionremainopen.

## Cycle76 candidate final matrix
18 cases actual RTX PASS, srfg-final-b3590fc9f2b1478ab4e205897cb2ef2f exit0 31.988s/debug0; SR12 or FG11/NVOF11/reset1; all generated PTS checked. SR depth RGB unchanged, FG ordinal near-depth MAE .237438->.237343, insufficient default model justification. docs/SR_FG_DEPTH_RESPONSE_2026-09-08.md. Build final exit0; frozen gate/review pending. Export integrity unchanged.

## Cycle76 independent final PASS
Initial P2 incomplete-FG-sample assertion repaired; independent18cases review-srfg-final-e1efc4f1b8124f8f9bea0aa7423b8345 exit0/32.210s, actual Create/Evaluate0x1 SEH0/debug0. Finalpreflight71 and phase7 bf527e55e4914c8aa93451ec78121f18 41.408s/75PASS. docs/REVIEW_SR_FG_DEPTH_RESPONSE_2026-09-08.md. Defaultdepthmodel remains absent; no verified cost/quality case for adding it. Next: known4K reconstruction against spatial baseline, then natural/changing-frame quality. RTX Video SDK absent from project and filename-targeted Downloads search. Export integrity unchanged; fullGoal open.

## Cycle77 reconstruction candidate
Actual1080->4K sharedgraph two24frame scenes: final0-b240e19c658c43d2bc06b06c4f4442ea17.030s andfinal1-42eb27fb292f4be0814b1e6d2c42de0819.956s exit0, NR/FGoff SR24/NVOF23/reset1/debug0, SRrepeat exact. SR lowers spatialMAE but increases temporalerrorandmaxerror; docs/SR_RECONSTRUCTION_2026-09-08.md. No naturalquality or defaultreplacement claim. Buildcycle77finalexit0; frozen gate/reviewpending.

## Cycle77 independent final PASS
review_sr_reconstruction: full24frameSR/spatial metrics reproduced, SRrepeat exact; twoactualRTXinvocations17.861/22.122s, debug0; docs/REVIEW_SR_RECONSTRUCTION_2026-09-08.md. Independentpreflight71/phase7 268ee4b316bf4604bedafcd9b747b09c41.718s75PASS. DocumentationP2 initializationFGwarmup distinction fixedandreadonlyrereadclosed. No default/product/export change. Next isolate exactmotion vsestimated SR guidance, and natural material; recent-app source exists (ffprobe H2641920x1080,30000/1001,limitedBT709,56.689s), not native4K reference. FullGoalopen.

## Cycle78 SR motion response candidate
Actual two8mode 4K matrices final0-978ea39fa951411f9a3f9d82f2239c4148.652s andfinal1-f755274a89804bd19d4da245b3a712b255.509s exit0; resource width/format/disabled negativecontrols reject; SR24/NVOF23/reset1/debug0 andestimated/exact repeats identical. Exactmotion improveserrors, zero/inverseworsen spatial; defaultfilter slightlyworse thanlegacy onbothsyntheticcases. docs/SR_MOTION_RESPONSE_2026-09-08.md. NewSR-only borrowedprobe unsetinproduct; no defaults/export change. Frozen gate/reviewpending.

## Cycle79 — professional move/resize callback stack repair (2026-09-08)
User WER dump 33456: C000041D at module RVA BB0F7, same-object linker MAP identifies __chkstk; AppShell WndProc reserves0x36A28 bytes, nested layout/control/modal callbacks exhaust stack. Move 32768-wchar per-operation path buffers to vector heap storage; retain path capacity and independent modal lifetime. Fixed compiler reservation0x6A48 bytes. No STACK linker increase or exception swallowing.
Build: scripts/build.ps1 -Root <project> -Preset x64-release, exit0 (logs/optimization-goal-20260908/build-cycle79.log). Native bounded regression scripts/acceptance/ui-window-resize.py: empty18.265s (resize-1788881542706216600), playback18.578s (resize-1788881522216906600), each24moves/24sizes/4selectors, clean shutdown. Playback600NR/599NVOF, failed=false, P951.63ms. These are Win32 scripted operations, not physical mouse acceptance. Early old-binary probe did not reliably reproduce crash; old exit0 without smoke marker is not accepted evidence; final script requires actual completed smoke.
Preflight71PASS; phase7FAIL player-sync in logs/delivery/966863bd15a54bd58849984c73b5105d/result.json. Prior independentCycle78 alsoFAIL54.38ms, preceding this UI edit. No overall gate pass or latency fix claimed. Review pending; no checkpoint marking product passed.

Cycle79 final independent scopedPASS: review_window_stack found no remainingP0/P1/P2 in product fix or regression. Final empty regression logs/optimization-goal-20260908/resize-1788881908641248600/result.json:18.234s,24moves,24sizes,4selectoropens,cleanSmoke=true,exit0. Prior same-binary playback resize-1788881714808561400:18.594s,600NR/599NVOF,failed=false. SHA25686E1EE322C86B539FC7C280F10726AC721F05FF322D5C0CA778EE1F9608C5D45. External25s supervisor+5s cleanup; forced timeout inspected not fault-injected. User mouse acceptance remains; full Phase7 not passed, no product-completion checkpoint. Latest gate concurrent usercapture means no clean latency conclusion.

Cycle80 capture whitelist removed and labels identify native subtype. ActualUSB SS(noSSPlus), firmware UVC2x12 frame entries no1440p. 4K18 YUY2/MJPEG source testsPASS andapp107NR106NVOF,callback18.02fps,0drops. Details/commands/failures docs/CAPTURE_CARD_AUDIT_2026-09-08.md. User resumedcapture0:22:0 after update; no further exclusivehardware tests while in use. Independent scopedreview pending.

Cycle80 independent scopedPASS: metadata list + offline rawUSBdescriptor independently verified, code and actualsource/NRlogs agree, noP0/P1/P2. Preflight71PASS. FullPhase7notretested while user4Kcaptureactive; priorlatenessissueunresolved. Finalexe2587E014D349402254C23C8B82108539B4C586E2C4C1D2C558BC636EB4AB34EB. Audit report contains complete evidence.

## Cycle81 — video SDK trial 2026-09-09
RTX5070 FRUC standalone natural-pan test generated 3 distinct intermediates; Create/Register/Process/Unregister/Destroy=0. Synthetic tests repeated frames and correctly failed. Evidence and build commands: docs/RTX_VIDEO_FRUC_TRIAL_2026-09-09.md. Each invocation external25s watchdog, final exit0. Player PID20272 remained running, no performance conclusion. RTX Video SDK requires official login and was not executed. No product changes or phase advancement; existing Phase7 timing failure remains. Next: SDK acquisition and isolated comparison before integration.

## Cycle82 — RTX Video D3D12 trial
User SDK received and safely extracted ignored. Actual RTX5070 Init/Create/Evaluate0x1 Available1; 1080p->4K all5quality outputs nonblack/different. Warm static8sample GPU medians q1=1.374ms q2=1.774ms q4=5.857ms; not end-to-end/capture comparison. Debug errors0 with retained warnings. Build/readback/timing/logs/limits in docs/RTX_VIDEO_FRUC_TRIAL_2026-09-09.md. Preflight71PASS; per-process25s watchdog. No product code/default changes, Phase7 timing failure unchanged. Next optional shared backend and same-source A/B, not automatic default replacement.

## Cycle83 independent final scoped PASS
Independent review_video_sr: no remaining introduced P0/P1/P2; original backend-switch P1 and draft-loss P2 closed. Independent low->medium->DLSS->low:3 applied transitions, VSR Create/Evaluate/Release3/401/3 all0x1/SEH0; DLSS Create1. Draft0.314159 retained across all3 changes, never secretly applied. Preset v2 protection/feather and defaultquality0 retained; v3quality2 roundtrip and invalid5 rejection pass.
Preflight71PASS; phase7 delivery a76caae2b03b4a96aaed4e4e1ab4eb71 45.295s/75PASS. Initial reviewer environment PSModulePath failure retained; fixed module search and reran. Evidence logs/video-sdk-trial-20260909/review-ui-switch.stdout.log, review-app-switch.log, review-preset.log. Tracked fingerprint98da728f82273048c095e9a12b2fe63c3114def9 unchanged during review; no tracked proprietary assets.
Final exeSHA37574BF6ACCA4E78A26EF10BE0D3AD0CDD90470D8A2353C6D551ACC798006A5B. User can choose Professional/Enhancement/RTX Video SR low or medium, enable SR with realtimeNR; test FGoff then2X. Physicalcard not enumerated this turn, onlyOBS; physical capture/naturalquality/longstability/unresolved historical intermittenttiming remain unaccepted. No overallGoal completion or distribution approval; no new integratedGBV claim.

## Cycle84 physical capture diagnosis
Same userPID22300 USB3Video1920x1080YUY2/60 examined without reopening. NativeNR+highestVSR is bottleneck: NR22.911ms vs realtime6.100ms; same-source realtime/low restores59.51fps vs native/highabout30fps. Temporary q4/realtime,q1/realtime,q1/realtime/FGoff comparisons each13s; originalquality4/nativeNR/FG2 restored. No code/binary change. NRdial is not total latency; rolling1200sample P95 mixes prior settings, so noFGofflatency conclusion frommixedwindow. Report docs/PHYSICAL_CAPTURE_DIAGNOSIS_2026-09-09.md; evidence logs/video-sdk-trial-20260909/physical-*. FullGoal open. Next revise metric windows/UI clarity and user chooses realtime/low forlive60fps.


## Cycle85 — settings page submission isolation: independent PASS
User anomaly log revision29 NR3840x2160 median22.135ms -> revision30 NR1920x1080 median6.154ms; RTX Video SR quality1/output4K unchanged. Historical exact clicks not logged. SettingsWindow FG apply previously submitted hidden enhancement fields; now FG and enhancement reads/submissions and dirty drafts are isolated. No GPU stage order change.
Changed product file: apps/veyra/SettingsWindow.cpp. Regression: scripts/acceptance/ui-settings-page-scope.py. Build command: powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root <project> -Preset x64-release; PASS, logs/video-sdk-trial-20260909/build-cycle85.log. Maker and independent command: python scripts/acceptance/ui-settings-page-scope.py; PASS (independent stdout logs/video-sdk-trial-20260909/review85-ui.stdout.log; app logs/settings-page-scope-72281e89bf974ce3a6f143945181cf2e.log). Independent actual revision4 intensity1/multiplier2 keeps nativeNR; revision5 applies realtimeNR with fg=1 and435 valid generated frames.
Independent commands: powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/loop-gate.ps1 -Gate preflight (71 PASS), same command -Gate phase7 (75 PASS,42.678s), logs/delivery/c2bd451c2bb844448b60e78a61714558/result.json. Reviewer review_video_sr: no new P0/P1/P2; no tracked writes. Frozen code fingerprint8f3ebcf6d5f68c02592f52a0194674b7b3f776ae. EXE SHA25688AE23C12616355858AE85A6F8D11E0AC441872A5117665578DF626CAA48306A. Actual RTX execution performed; proprietary assets remain untracked.
Correction superseding Cycle84 restoration claim: nativeNR and VSRquality4 restored, but originalFG2 was left OFF (revision22 multiplier1). Hidden legacy checkbox was stale and was an invalid restoration source. User notified; future comparisons must use applied settings.
Phase7 overall optimization remains in_progress. Scope PASS does not resolve historical intermittent timing or prove physical display latency. NR dial measures NR stage only; rolling windows still mix settings. Next task: configuration-specific timing windows and unambiguous metric display, followed by user real-card acceptance. User app was closed normally for rebuild; reopen updated app for real-card retest.


Cycle86 safety stop: build passed (logs/video-sdk-trial-20260909/build-cycle86.log), but preflight reports file:loop/GOAL_PROMPT.md and control:loop/GOAL_PROMPT.md missing. This deletion was present before Cycle86 edits. Per AGENTS control-plane rule, stopped before GPU regression, independent review and checkpoint; no manifest/gate rebaseline and no restoration of user deletion. UI changes remain unverified candidate. Ask user to authorize restoring the exact tracked GOAL_PROMPT.md from HEAD, then resume verification/documentation/local checkpoint.


## Cycle86 final independent acceptance and handover

Read only review_video_sr limited range PASS, no new P0/P1/P2. preflight69 PASS, phase7 73 PASS, actual command `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/loop-gate.ps1 -Gate preflight` / `-Gate phase7`; delivery `logs/delivery/9f7468b334bc457db4b8bf125d4f5ddb/result.json`. The two reduced items are only the existence/hash check of GOAL_PROMPT files explicitly deleted by the user, and the remaining 10 control file identities are maintained.

Actual RTX standalone UI regression passed (`python scripts/acceptance/ui-settings-page-scope.py`); Additional regression confirms master-off save.55/style1/FG2, re-open the real application; invalid text in the focus is retained, and out-of-focus is restored; style1 is rolled back after the injection of style2 fails and the button status is synchronized; the scroll wheel does scroll the page but does not adjust parameters; restoration to default takes effect. evidence `logs/video-sdk-trial-20260909/review86-ui.stdout.log`, `review86-extra-final.stdout.log`, `logs/settings-page-scope-79d029d4883e42fea08d53eecfcc65c6.log`. The 1-second wait for the first supplementary test is insufficient. It is changed to a maximum of 5 seconds to observe the actual rollback and then passes. The fixed short wait is not used and falsely reports product failure.

EXE SHA256: `3BD470D51AD43F7C461F23AB6F9F9B7234DC6F33D84C9DDEB35A463663264E2C`. Build log `logs/video-sdk-trial-20260909/build-cycle86.log`;Track fingerprints before and after independent review `9d45fe7ff6b19a67b3a42db2215928b1aecf5b4f`No change, only the handover record will be updated thereafter. Each test lasted less than 300 seconds. Cycle86 repairs can be submitted to local actual testing; the overall Phase7 optimization is still in_progress, and the existing statistical window/intermittent timing/real card experience/long-term stability risks are not claimed to have disappeared. For the next task, see the statistics window related to HANDOFF priority processing configuration.

Local Git checkpoint includes Cycles78–86 verified source code, usage guide, handover report and authorized GOAL_PROMPT deletion; it does not include runtime/SDK/personal media and does not push. The actual submission ID is this time `git log -1` To avoid creating self-referential hashes in commit content.


## Cycle87–88 FRUC/high-FPS candidate

User requested1000fps support andFRUC2/3/4. Source timing admission120→1000, exact timestamp validation retained. OptionalFRUC behind sharedgraph, UI/preset/export propagated, DLSS retained. Same-process multiinstance required per-instanceCUDAcontext; destroy/recreate repeatedlyRegister4/warpSEH, so stopped that approach and isolated runtime in hidden ownedworker with GPUsharedtextures/fence. No normal pixelreadback. Fullreset freshworker is correct in triple-reset tests but has startupcost/capture-drop feedbackrisk. Maker pixel/PTS2/3/4PASS; playbackknownpan valid 5/10/15 subframes and actual playback count, NVENC24/36/48frame output, 1000fps2000frames/999.34processedfps and UI switching PASS. Specificcommands/logs/failures in docs/FRUC_INTEGRATION_2026-09-09.md. Finally, lazy creation candidates are waiting for independent review/preflight/phase7; the overall Phase7 is not completed and will not be pushed.


## Independent review and user feedback supplement

Independent review_fruc has reported that CPU16+27 items/preset, actual 2/3/4pixel/PTS/continuous reset, UI full backend switching and its own worker process failure test passed, and there are no new confirmed P0/P1/P2 messages. preflight69 PASS; its actual phase7 log `logs/video-sdk-trial-20260909/review-fruc-gate-phase7.log` For 73 PASS, delivery `logs/delivery/1c195ef6d3684879b220fc8c13439e83/result.json`. The Reviewer subsequently exhausted its quota and did not return the final overall conclusion; therefore, the record was independent_checks_passed / final_verdict_unavailable, and the final Reviewer PASS was not forged. The user then made it clear that "I have tested it and there was no problem", recording that the user's experience passed, without extrapolating its unspecified configuration and long-term stability. Program SHA256 BD76BA1F3D66DF30286E450AD1742E773F48989B5815C175BDC0A297ABF4E94D; workerSHA256 B6F267C3B1C73DE0CB99C4BAD4B5DA9355C42DF7E7F37F21C9891B02B80412A3.


## New user request: GitHub performance attribution

7 warehouse heads have been fixed, read-only source code/official documents + existing GPU logs; report docs/GITHUB_PERFORMANCE_AUDIT_2026-09-09.md. It is confirmed that the native 4KNR hard budget and software synchronization/log/reset/statistics issues coexist, and the unmeasured proportion is not provided. Competing products are not running, runtime/product codes are not changed, and real cards are not occupied. Next task: Configure revision isolation statistics, and then wait and calculate the A/B positioning of the same source item by item; it is not recommended to change the card first.

## 2026-09-09 Competitive product comparison improvement plan (document only)

The user paused intermittent stutter field tracking and asked to first write an improvement plan based on existing competing products. Added docs/COMPETITOR_IMPROVEMENT_PLAN_2026-09-09.md, organized by fixed GitHub audit, current controller/FRUC source code, old quality plan and completed special projects. Statistics/log/bounded scheduling and reset are performed first, and then CUDA FRUC, hardware decoding and copy reduction experiments are performed; depth/cache is not added to the default path. Clarify each piece of evidence, action, acceptance, and rollback, and retain export integrity checks and single 300-second commitments. The latest natural logs do not contain evidence of the processing of the stutter described by the user, and no definite attribution is given to the periodic stutter. Synchronized HANDOFF index and STATE document entries without changing product code/dependencies/default settings or protection gates. No new builds/GPU/real card tests were run, no Phase 7 was advanced or Reviewer conclusions were rebuilt.
## 2026-09-09 Basic image quality audit - Executed scope

New handover docs/BASELINE_QUALITY_PERFORMANCE_REPAIR_2026-09-09.md; local evidence logs/obs-magpie-rootcause-20260909/audit-manifest.json. Real GPU synthesis RGB/BGR0 without enhanced bypass: python logs/obs-magpie-rootcause-20260909/build_probe.py, final build/run exit 0, two items maxError8=0; only covers the compiled shared graph, and does not include real card conversion and VideoPresenter/DWM. No new implementation of NR/SR/FG, performance of competing products under the same conditions, delivery or independent Reviewer. The metadata gap and display scaling of native YUY2 forced conversion to RGB32 are the priority for troubleshooting; the root cause of the ribbon is not closed, and the product has not been repaired.

Magpie local logs show majority 1440p processing, which cannot be inferred by GPU60% at the same 4K speed. User authorization must be compatible with OSS module reuse, and attribution/license and runtime separation must be maintained. The remote v0.0.1 has been published and confirmed by gh query, and has not been changed this round. Phase7 is still in_progress; the next R1 is positioned in four segments of the same frame.

## 2026-09-09 Native YUY2 and real-time rendering repair delivery

The user withdraws the real card A/B ("No need to test this, I can be sure it is YUY2 conversion"), and the capture device is not opened this round. See docs/BASELINE_REPAIR_IMPLEMENTATION_2026-09-09.md for the actual implementation: native YUY2/NV12 DirectShow reception, one-time GPU YUY2→linearFP16, color metadata/stride/direction correction, same-size blit/copy reduction, asynchronous capture rendering of two batches, revision isolation statistics and batch file logging. Save/pause/reconfigure/exit still drains by lease/fence. It cannot be said that the actual measurement in the same frame has proved that all color bands have only one root cause.

Release build final-build4.log exit0; CPU contract 26 items, worker 11 items; YUY2 601/709×full/limited, native 4K and RGB range GPU benchmark maximum error <=1/255, display error 0. YUY2 eight-frame NR includes 7 times of NVOF/7 frames of motion; the actual Engine file playback live worker's DLSS2X/4X/pause and resume/setup/exit 10 PASS, FRUC's known 15fps panning material also has 10 PASS. There is no accounting card. Each item has an external timeout of 290 seconds.

Delivery final logs/delivery/37bd4fedc5604642a2a2afeeca46c99e/result.json, 23 items PASS, 42.569 seconds; NR/NVOF/GBV zero error, 4K playback, 4K image, NVENC H264/HEVC audio and 2X CFR, cancellation check passed. All function checks of the first delivery passed, but in the end the Get-FileHash module was not loaded and exited1. The 2d62b4ad log was retained. It was only packaged and imported into the platform Utility module and re-run without changing the original gate. The failures and corrections of omission of early compilation header files and failure to enable NVOF configuration in temporal tests are also retained.

Independent review_native_capture final limited review: The mentioned dynamic format/RGB range/asynchronous statistics issues are all closed, and there are no other unfixed P0/P1/P2 in the review scope; it checks the source code and real logs, does not execute the GPU or real card by itself, and does not record the overall Phase7 PASS.

It was also found that the old path migration resulted in the local FRUC running directory missing NvOFFRUC.dll and its direct dependence on cudart64_110.dll. Copy the two fixed SHA/valid NVIDIA signatures from the existing local SDK to gitignored runtime_local without modifying the file content. Add fixed cudart dependency to the packaging allowlist; only syntax checking, packaging or publishing is not performed. The actual FRUC panning playback passes; the general test_av material returns failed retention of repeated=true, which is not effectively generated. Published old packages are not updated.

EXE SHA256: 61618AF18F7B985BD4C1FECA06EBE7A07C30EAA01B2CC0682A217E89EAD3C372. The original NR fixed SHA is consistent. The existing control surface drift is retained, AGENTS/README/CONTROL_HASHES is not changed, and preflight is not claimed to pass. The overall Phase7 is still in_progress; the next task is for the user to measure the new YUY2 path on the local machine, and then continue performance optimization based on the same size and configuration evidence. There are still boundaries for FRUC interoperability/reconstruction waiting, GPU critical sections, natural motion effects, and long-term stability. Not pushed or re-released.
