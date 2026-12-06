# Veyra Launch V1 Backlog

## Currently the only queue: 2026-09-08 Optimization Goal

Performed as per user's latest request with docs/QUALITY_OPTIMIZATION_PLAN_2026-09-08.md; export integrity checks remain current for up to 300 seconds per test. The history queue is not deleted, and unfinished items are not rewritten as completed.

- [x] **Q0 control baseline synchronization - executed after user confirmation, preflight 71/71**: The only preflight failure README hash, from the authorized f79ef95 document update; the original proposal and the execution after authorization are recorded in logs/optimization-goal-20260908/; construction has resumed.
- [ ] **Q1 input size**: Unify the 3840×2160/even size rejection, adapt to vertical images, long images, odd sizes and actual GPU/model capabilities; do not secretly crop or pretend to be native processing.
- [ ] **Q2 Professional Preview Zoom**: Hover the screen to zoom without grabbing the settings panel to scroll, without changing the enhancement/export resolution, without restarting the source or NGX.
- [ ] **Q3 Color and Time**: duration/metadata/reset, RGB transfer loss, PNG channel swap; export checks not extended.
- [ ] **Q4 SR Contract**: exposure, logo, motion texture/units, subrect/reset; real GPU comparison.
- [ ] **Q5 UI Protection**: The GPU determines the area protection, and private resources are rechecked separately first; distinguish between NR/SR/FG and experimental items.
- [ ] **Q6 motion/FG**: Credibility, lens cutting and history, real 2X/3X/4X scheduling; A/B two-way verification based on cost, no increase in default C frame waiting.
- [ ] **Q7 Candidate Benefits**: RTX Video SR and Depth are independently verified according to the plan. Unproven benefits do not default to the heap model, and lack of dependencies/terms are truthfully recorded.
- [ ] **Q8 Software Access Control and Independent Read-Only Review**: Handle old end frame contract differences without reducing verification; real short test, Reviewer, local checkpoint; real card/distribution will be kept in separate files.

## Historical delivery queue (F6, 2026-09-07)

- [x] Real shared input/NR guidance/resource repair, Win32 player, WIC picture, D3D12 NVENC video, DirectShow input implementation.
- [x] User confirmed default real-time internal processing file, retain native 4K optional/native 4K export.
- [x] The joint software short test passed in 31.59 seconds. For evidence, see DELIVERY_STATUS.
- [x] New context read-only Reviewer: 3 P1 fixes PASS after re-examination, see REVIEW_F6.
- [x] The machine delivers Veyra.cmd and documents; the actual card is handed over to the user, without waiting for hardware access and without false reporting of actual measurements.

The following original stage queues are retained as historical specifications, and the long-term test cannot be rerun by bypassing the new order of user authorization mentioned above.

> 2026-09-06 Revision of user authorization takeover: current advancement, five-minute short test and user actual card acceptance `../docs/ACTIVE_DELIVERY_PLAN.md` shall prevail, replacing the old strict serial construction/30-minute test/missed equipment blocking all delivery rules below. Historical records are not proof of current adoption.

state:`TODO / DOING / BLOCKED / GATE_PASS / REVIEW_PASS / DONE`. Maker only processes the first TODO that is satisfied by the current phase in each cycle. If an item is clearly marked as BLOCKED due to external permission/hardware, it can continue with the TODO that is independent of it after the same Phase; the final gate of this Phase still cannot pass.

## Phase 0–4 - Proven Basics

- [x] Phase 0: D3D12 device, 4-slot command ring, runtime identity/probe. checkpoint `1fb7afa5779a6c6a0a585d4ecf18a640260a2fcf`. 
- [x] Phase 1: signed-snippet Feature 18 Create; 300/300 Evaluate; true non-black output. checkpoint `1dcf834f56986d334a2a6256b196fa1d878ad9b1`. 
- [x] Phase 2: parity encode/decode CPU/GPU golden and complete Feature 18 pipeline. checkpoint `e0250b5431ee6677a0917b97af821c5579e61d77`. 
- [x] Phase 3: FFmpeg D3D12VA decode, YUV→linear, seek/endurance. checkpoint `2c9f2f19d818e7dd34fa6df4cf7d7c88ee12792a`. 
- [x] Phase 4: DLSS SR absolute path repair, 1080p→4K 30 Evaluate, resize. checkpoint `8cdf1ea2f9b0bb1331f9219a2305cef5efd3c8d8`. 

These checkpoints are basic evidence and do not represent the completion of the three V1 modes. The old Phase 5 Zero-only gate evidence is invalidated due to product boundary changes.

## Phase 5 - Product-level quality core repair (currently, reopening on 2026-09-06)

history `c4ee3f3` and its logs are retained only as evidence of the component. Old Phase 5 gate accepts manifest-only depth, second 1080p endurance posing as 4K location evidence, and `EnhanceGraph` Only increments the count so the old gate/Reviewer/checkpoint no longer satisfies the current Product Spec.

- [x] **R0.0 adversarial status audit**: Confirm preflight 70/70, Release build exit 0; Confirm Phase 0–4 is valid; Confirm Phase 5 is falsely passed, Phase 6 does not submit assets, about 31 worktree status entries, tracked test pieces are deleted, no UI/Capture/Export; the user decides to continue experimenting with Feature 18. (2026-09-06)
- [x] **R0.1 New Maker takes over fingerprint**: Rerun preflight/build/git status/diff-check; record `git diff --binary` hash; itemized classification of currently uncommitted files as keep/repair/obsolete; reset/clean/checkout is not allowed; rerun NVOF/FG/audio/player narrow probe with new run-id.
- [x] **R1.1 phase5 gate rebuilt and first red**: rewritten `scripts/gates/phase5.ps1`;remove manifest-only depth and fake 4K; restore 30 minute threshold; require product library, real extent/hash/timing/VRAM/queue/reset; current implementation must exit due to specific missing items 1.
- [x] **R1.2 Deterministic corpus**: Use `veyra_clip_gen` Generate 1080p60/4K60 translation, occlusion, cut/flash/duplicate, particles, UI in ignored run directory; record generation command/SHA256; gate no longer relies on deleted tracked MP4.
- [x] **R2.1 FramePacket**: Migrated to `include/veyra/pipeline`;Add rational/100ns PTS, duration, ColorDescription, FrameFlags, SourceKind, GPU resource state/owner fence/slot; the compatibility layer is only used during the migration period.
- [x] **R2.2 FrameWindow/GuidanceFrame**: Fixed prev/current/next and lookaheadFrames 0/1/2, deleted unbounded vector; motion=current→previous working pixels, depth R32F, confidence R8, provenance/age/sourceSequence/reset reason.
- [x] **R2.3 ResetCoordinator tests**: open/seek/cut/drop/resize/source-switch/pause-resume/device-lost Eight types of events in the same epoch; negative/missing PTS, cross-epoch history, window upper limit and fence ownership tests Debug/Release passed.
<!-- 2026-09-06 Goal cycles 030-033: R0.1 takeover fingerprint 61feb89b + probes r0-*; R1.1 gate 42-check fail-closed proven red 34/42; R1.2 corpus 10 clips + SHA256 manifest (corpus:* green); R2.1-R2.3 delivered as one contract family include/veyra/pipeline + PipelineContractTests 50/50 debug+release (rational PTS, 8 reset reasons at frame boundaries, cross-epoch rejection, window cap, fence ownership). Checkpoints: bb9c5361/7ec1e0c/c7d6414/07eb66d. -->
- [x] **R3.1 CMake Product Library**: Building and actually linking `veyra_pipeline`, `veyra_guidance`, `veyra_sources`, `veyra_sinks`; Empty targets or interface-only targets are not allowed.
- [x] **R3.2 True EnhanceGraph**: Submit the real D3D12VA/YUV, SR, scene, NVOF/confidence, parity encode, Feature18, parity decode, optional FG, post mix from `player_probe`/harness moves in the shared graph; main path readback=0.
- [x] **R3.3 probe deduplication**:`player_probe` Only do parameters, assembly, scenario, JSON; target less than 800 rows and do not retain the second set of NGX/NVOF/barrier/resource lifetime. The headless test and player probe produce the same count/output hash for 300 frames.
- [ ] **R4.1 NVOF provider**: Reuse existing SDK 5.0.7 and `NvOfSession`;Reserved B8G8R8A8, SHORT2 `/32`, grid4, cost, 10/10 displacement and release evidence in reverse order; the first frame/reset does not consume old history.
- [ ] **R4.2 Guidance validator**: GPU cost+luma warp residual+out-of-frame/occlusion; Buffered/Export increases forward/back consistency; confidence smooth decay motion; visualization and P05/P50/P95.
- [ ] **R4.3 Depth dependency verification**: Check the URL/version/hash/license/names/shape/opset of DAV2 Small FP16 and ML runtime; the manifest only passes the identity check and cannot be completed by marking the provider.
- [ ] **R4.4 DepthAnythingProvider**: Same as adapter, sequential, fixed shape, GPU binding; P02/P98+EMA, motion reprojection, age/residual; missing/late/stale/inconsistent clear Auto→Motion Only; render thread non-synchronized whole frame readback/upload.
- [ ] **R4.5 Scene/reset integration**: The existing analyzer is connected to the real histogram/SAD/PTS/sequence/NVOF confidence; hard cut reset, flash does not cut by mistake, duplicate/cross-cut history=0; all temporal backends are the same as epoch.
- [ ] **R4.6 Quality Matrix**: Same corpus output off/zero/motion/motion+depth/auto, save input/config/runtime/output hash, flow/depth/confidence/reset timeline, GPU p50/p95; don’t write unsubstantiated "better than Magpie".
- [ ] **R5.1 Phase 5 endurance/gate**: 1080p60/native 4K60 30 minutes each on shared graph; NR/NVOF/depth/fallback counts true; queue/resource/memory/VRAM bounded; headroom≥1.5GiB; deviceRemoved=0; phase5 exit 0.
- [ ] **R5.2 Reviewer/checkpoint**: New context Reviewer reruns independently, gate+review after repairing P0/P1; local checkpoint; STATE can only be Phase5 passed/Phase6 unlocked.

## Phase 6 - DLSSG 2X and real-time engine (locked; existing assets to be migrated)

- [x] **Historical component evidence retention**: DLSSG capability/Create/Evaluate/Release; 60 real→59 generated; non-duplicate/non-blend/midpoint/cut reset; WASAPI event probe; NVOF real execute; Present/teardown s10 fix. They are not phase gates.
- [ ] **R6.1 GBV id=938**: Locate according to command list/root parameter/descriptor index; all descriptor-table slots are written with valid or explicit null descriptors; L2 runtime/teardown/final 0 ERROR/CORRUPTION, filtering or turning off GBV is prohibited.
- [ ] **R6.2 Query-heap GPU timing**: p50/p95 of upload/YUV/SR/NVOF input+execute+densify/confidence/parity/NR/decode/FG/composite/present; asynchronous resolve, no waiting for each frame.
- [ ] **R6.3 Performance/Resource Pool**: Eliminate duplicate 4K blits/color conversions/per-pass waits/temporary textures; 4–6 command slots; resource pool/VRAM spikes; teardown retention drainQueue with NVOF unregister→texture release→destroy/unload.
- [ ] **R6.4 A/V scheduler**: WASAPI audio master; seek atomic flush/re-anchor/reset; Player does not drop real source frames; 1080p/4K drift P95≤50ms, underrun/overrun=0, late/source drop=0.
- [ ] **R6.5 bounded modes**: NR Low Latency=0, FG Low Latency=1, Buffered Quality=2; Capture mailbox=1, history≤3, Player backpressure; lookahead and internal delay are itemized in JSON.
- [ ] **R6.6 product FG truth**: Shared engine proves that generated non-adjacent frames/non-blend, PTS midpoint, cut/duplicate/drop do not cross boundaries, 60→59.
- [ ] **R6.7 Player scenarios**: true 1080p→4K and native 4K H.264/HEVC+audio; play/pause/10 seek/resize/loop; NR/SR/FG toggle; 0 readback; L0/L1/L2/no-feature all natural return.
- [ ] **R6.8 endurance/gate**: 30 minutes each for 4K30/60; no backlog for 4K60 NR; FG internal timeline ≥ 110Hz; queue ≤ 4, WS growth < 512MiB, VRAM headroom; phase6 exit 0.
- [ ] **R6.9 Reviewer/checkpoint**: Independent Reviewer, repair P0/P1, re-gate, and local checkpoint to unlock Phase7.

## Phase 7 - Three initial products closed loop (locked)

- [ ] **R7.1 app/controller**: Create `apps/veyra` Win32 program, single render engine, UI-safe command queue, unified lifecycle; when runtime is missing, settings/diagnostics can be turned on but the function fails closed.
- [ ] **R7.2 Player tab**: MediaFileSource, Present, WASAPI, open/play/pause/seek/loop/fullscreen, NR/SR/FG/quality, external SRT+first embedded text subtitle (FG post-synthesis), real-time diagnosis.
- [ ] **R8.1 CaptureCardSource**: FFmpeg avdevice dshow + DirectShow friendly-name/media-type enumeration; return actual codec/color/size/fps; 1080p/2160p 30/60 SDR video+audio; HDR fail closed; mailbox=1, drop reset.
- [ ] **R8.2 Capture tab**: Device/format/audio/output, three-latency mode, NR/SR/FG, start/stop/fullscreen, lookahead/drop/latency/fallback are visible.
- [ ] **R8.3 real hardware gate** BLOCKED until device present: real 4K60 SDR+HDMI audio 30 minutes; window/virtual camera cannot be replaced.
- [ ] **R9.1 ImageSource/Sink**: WIC PNG/JPEG, EXIF orientation, sRGB, single-frame reset, optional SR+NR, partial+decode-back+atomic rename, no coverage.
- [ ] **R10.1 Video Codec SDK dependency** BLOCKED: Users officially obtain SDK 13.1 to `third_party_local/nvidia/Video_Codec_SDK_13.1.0`;Check header/sample/version/hash/EULA.
- [ ] **R10.2 NvencD3D12Encoder**: System nvEncodeAPI64.dll, H.264/HEVC/4K capability, 4–8 slot, D3D12 NV12 resource registration, input/output fences, only returns CPU compressed bitstream.
- [ ] **R10.3 VideoExportSink**: shared graph, MP4/MKV CFR, optional FG2X, audio remux/AAC, subtitle policy, cancel/crash partial recovery, ffprobe+self-decode; H.264/HEVC all passed.
- [ ] **R11.1 Export tab**: Picture/video input/output/size/FPS/codec/quality/start/cancel/progress/error, real call R9/R10.
- [ ] **R11.2 Product Recovery**: First dependency check, settings and recent files/devices, source reconnect, device lost, residual job/partial prompts, log package export and exclude runtime/SDK/media.
- [ ] **R11.3 Error/fallback UI**: Unsupported/MissingAsset/InvalidMedia/RuntimeFailure/DeviceLost/Cancelled; software decode, Zero, depth off, FG unavailable are all explicitly stated.
- [ ] **R12.1 phase7 joint gate first red and then green**: 4K30/60 Player, real 4K60 Capture, PNG/JPEG, 4K H.264/HEVC Export, UI/recovery will fail if one of the five groups is missing; all evidence is bound to this hash/run-id.
- [ ] **R12.2 Magpie homologous A/B**: at least five types of the same machine with the same input and output; only scene-limited conclusions are recorded.
- [ ] **R12.3 License/Distribution Audit**: Git/candidate package has no proprietary/local assets; THIRD_PARTY_NOTICES; external runtime process does not claim to resolve authorization; distribution_blocked if not cleared.
- [ ] **R12.4 Reviewer/final checkpoint**: joint gate + independent Reviewer, no P0/P1; local function checkpoint; not automatically push/package/release.

## Cannot move beyond the threshold of V1

- Real physical capture device, not window/desktop capture;
- A truly interactive player, not just decoding CLI;
- Export pictures and videos, not save screenshots;
- Feature 18 True Evaluate;
- The true identity and fallback of NVOF/estimated depth;
- DLSSG generated frame authenticity;
- Audio, timing, reset, latency, memory and license evidence.
- Native 4K Player/Capture/Export, no need for 1080p harness, still pictures or virtual camera impersonation;
- D3D12 NVENC H.264/HEVC, no need to use raw-frame pipe to pretend to be the first export;
- First run, setting up persistence, device recovery, partial job recovery and log export.
