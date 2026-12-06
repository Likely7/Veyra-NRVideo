# Next dialogue takeover prompt word

Consider the entire paragraph below as the first message in a new conversation. Only when the user actually sends it does it authorize the new Agent to start code modifications in it.

```text
Take over and complete the current Veyra fix. This message of mine authorizes you to modify the application code, test and unlock delivery documents in this project directory, and the scope is limited to the following functions; it does not authorize publishing, uploading, pushing, making installation packages, downloading or replacing proprietary runtime, modifying drivers/OBS/remote software, saving my capture screen, nor does it authorize modifying any protection hash or lowering access control.

Project directory: C:\Users\123\Desktop\Veyra DLSS Video Player

Read it in full first:
1. AGENTS.md
2. docs/REPAIR_EXECUTION_PLAN_2026-09-07.md
3. docs/MAGPIE_FEATURE_BACKLOG_2026-09-07.md
4. docs/DELIVERY_STATUS.md
5. docs/CAPTURE_LATENCY_FIX_2026-09-07.md
6. docs/WORKLOG.md Current Top

True status: The passed/goal complete of old Phases 5–7 cannot be relied upon as reliable proof of release for this version. Historically, Phase5/6 were forwarded to the same short delivery gate in advance, and Phase7 just wrapped the same gate; CONTROL_HASHES, loop-gate expected hash, and review prompt were also changed. Later software visible stutter, SR4K high load and FG somatosensory failure proved that the completion caliber was insufficient at that time. Keep needs_review; don't reuse old shared evidence to declare new features approved.

Strictly prohibited:
- Do not change the expected hash in loop/CONTROL_HASHES.json, scripts/loop-gate.ps1, scripts/gates/phase5.ps1, phase6.ps1, phase7.ps1, delivery.ps1, loop/REVIEW_PROMPT.md to make the pass.
- There is no need to rehash/rebaseline to eliminate preflight problems; when control plane conflicts are found, only record them, do not start Goal, do not modify the control plane, and continue to implement applications in ordinary authorization tasks; if the rules really prevent safe construction, report it to me accurately.
- Do not overwrite the existing dirty tree, do not restore the deleted validation/fixed_clips/test_h264_1080p.mp4, and do not clean up modifications that do not belong to this round.
- Do not copy Magpie GPL source code/shader/UI, do not load renodx add-on, do not patch or connect to the Internet to replace nvngx_dlssnr.dll.
- Don't pass off duplicate frames, linear blends, build counts, or success Presents as real DLSSG output; don't pass off CPU time as GPU/display/photon latency.
- The total test running time is up to 300 seconds, and the build time is recorded separately; do not occupy the capture card, I will personally test the card for acceptance in the end.

It must be completed this time and not left for later:
1. SR4K: Unpack SR output dimensions and NR internal dimensions. The default real-time file retains 4K basemap and approximately 1080p NR change backfill; native 4K NR is optional and performance is clearly marked; video export defaults to native 4K.
2. FG: First verify the real 2X content/texture/PTS/presentation, and then connect to the SDK native 3X/4X; capture, playback, and NVENC export share FrameBatch, without duplication/nesting of 2X forgery.
3. DLSS5 parameters: intensity, local shading, local structure; skin texture/style/automatic masking/UI correction as experimental items; and total change, darkening, brightening, color, and brightness change synthesis. The parameter frame boundary takes effect in real time without restarting the video.
4. Chinese UI and complete full screen: buttons, F11, Alt+Enter, double-click, Esc, multi-screen/DPI/Alt+Tab recovery; subtitles and player UI are synthesized after FG.
5. B1: Original image/enhanced instant switching and split-screen drag bar with the same sourceFrameId. When the generated frame does not have the original image at the same time, it is clearly marked as "real frame comparison", and the frame cannot be wrong.
6. B2: GPU timestamp display color/SR/NVOF/NR/residual/FG/blit; CPU scheduling column; source/effective generation/submit/measurable display FPS separation, unknown is null.
7. B3: User preset new/copy/rename/delete/default; the entire set of settingsRevision transaction application, atomic save, damage rollback; no device, DLL or executable command is saved.
8. B4: NVOF performance/balance/quality request, mapped according to local SDK capability; SR/NR/FG share an estimate, display request and actual, and fallback has a reason.
9. B5: Recent errors, details/suggestions, desensitized copy, open local log directory; fixed capacity and duplicate merging, never automatically upload or attach materials.
10. Picture, video playback, video export, and capture entries continue to share FrameSource→EnhanceGraph→FrameSink; three sets of implementations cannot be done.

Push R0→R9 in docs/REPAIR_EXECUTION_PLAN_2026-09-07.md. The order cannot be reversed:
- R0 read-only inventory, records the current EXE/runtime/dirty tree and old evidence boundaries.
- R1 builds FrameBatch, ResolutionPlan, Settings, Metrics, DiagnosticEvent contracts and failure tests.
- R2 fixes the true 2X and stably renders the timeline.
- R3 repairs SR4K/residual backfill and connects to B1 reference.
- R4 generalizes 3X/4X and Presenter/NVENC/CFR/audio tracks.
- R5 is connected to the model/residual parameters and B3 default transactions.
- R6 connects to B4 to share the optical flow gear and 30/50/60 content rhythm.
- R7 is connected to the actual product UI of B1/B2/B5.
- R8 completes Chineseization, layout, full screen and interaction.
- R9 creates new scripts/acceptance/repair-v2.ps1 and performs joint short tests within the shared 300-second budget; it must not wrap or rewrite the old gate, nor update the old Phase status. Then let a new context Reviewer read-only review this round of diffs and new evidence.

Enforcing discipline:
- Every time a closed loop is completed, it is synchronized to the actual veyra.exe, and the core implementation is not piled in probe/main.cpp.
- All NGX/NVOF/HRESULT/SEH, extent, format, frame/batch/subframe ID, fence, settings revision and GPU timestamp are logged.
- The normal path has no GPU→CPU full frame readback, no per-pass CPU fence wait, and no unbounded queue; the capture ingress still has a capacity of 1 latest mailbox, and the internal A/B history is bounded.
- Resource setting changes adopt new epoch, bounded emptying, and atomic switching; the UI thread cannot join long tasks. Parameter failure retains the previous AppliedSettings.
- The runtime only uses the current fixed identity and absolute path of the project; it does not fetch files from Magpie, game or driver cache.
- Do not modify the acceptance criteria in pursuit of a fully green test. Try up to three different solutions to a problem that can add new evidence, and then record them truthfully.

Completion criteria:
- It's not "compilation is successful" or "Evaluate returns successfully", but there is new evidence for the acceptance of various contents/resources/timing/UI/exports in the execution plan.
- B1-B5 items shall be subject to actual acceptance, and the existence of panels shall not be used to replace the underlying work.
- Items not covered by the 300-second running budget are clearly written as not executed and cannot be forged.
- Real card performance, real display scanning/photon latency and public distribution permission are left to the user/follow-up and cannot be claimed as accepted.
- The final report is modified files, build commands, actual test seconds/exit codes/logs, Create/Evaluate error codes, known risks, only next action and EXE SHA256; maintain needs_review, and update the corresponding status only after the new Reviewer has a clear conclusion for this round.

Now go ahead and do it without asking me again about the product options I already decided on in this message. Only stop and ask me if you encounter something that will change scope, require external system modification, release, or control plane rewrite.
```
