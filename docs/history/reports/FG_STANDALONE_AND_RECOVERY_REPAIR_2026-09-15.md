# Independent frame generation and remaining code gap fixes

## User reports and root cause

User report: When all effects are turned off, directly selecting frame generation is invalid. First turn on NR and then turn off NR before it works properly. After checking, the direct cause lies in the UI master switch, not the lack of a forced optical flow initialization call.

`SettingsWindow::liveField(202)`It turns out that general parameter submission is used;`AppShell::applySettings`Only the draft is saved when total enhancement is turned off, so the FG request is not fed to the EngineController. The NR/SR button sends independent messages and can turn on the total enhancement; turning on NR once also enables the previously saved FG configuration. Ground floor `initNvof()` / `runMotion` It originally contains independent dependencies on DLSS and XeSS.

Now the FG magnification selection and the NR/SR button follow the same explicit switch transaction: selecting 2X and above allows the total enhancement to be turned on, and selecting to turn off frame generation will not turn on the total enhancement; the parameter check and transaction rollback are still retained. After the modification, when the actual DLSS and XeSS are started from full shutdown, NR is never executed, and the workaround of "running NR secretly first" is not used.

## Gap to deal with together

- `FgRecoveryBudget::complete`Accepts missing GPU time and does not add CPU polling time when missing. Existing samples will expire; each candidate is still judged according to the real deadline, and unknowns are not treated as zero or overload protection is cancelled.
- Non-NVIDIA NR/SR/DLSS requests are normalized to the actual supported state before mapping, the processing size is recalculated and applied settings/warnings are synchronized, and XeSS selection is retained. Actual AMD/Intel hardware is still pending acceptance; user optical flow backends will not be automatically replaced.
- The panel no longer displays "Processing Overload" when frame generation is turned off but processing is under-paced, and "Frame generation limited" is no longer displayed.
- Capture audio adds independent PCM progress monitoring: judged by packet count, silent packets continue to arrive without triggering recovery; after 3 seconds of no progress, press 1 to 5 seconds to back off and retry the original DirectShow audio endpoint. Reuse the original connection and format negotiation functions without duplicating two sets of audio access.
- Stop before rebuilding the audio pin in the DirectShow shared image. If it fails, the image will not be changed. If it succeeds, the video filter and format will be retained. Remove the old audio branch and then reconnect, restore the volume/synchronization settings, and run. Stop/remove/resume HRESULT recording; the next video frame is explicitly marked Discontinuity and the source epoch is added to prevent the old optical flow history from being connected.
- The audio fix will briefly pause the sharing of DirectShow images and does not guarantee that the video will be completely uninterrupted. WASAPI continues to use its own endpoint recovery; it does not change to the default microphone or other devices. The final shutdown of the driver Stop exception still relies on the driver release behavior, and recording errors does not mean that it has been proven that any faulty driver can exit safely.

## Review of XeSS values

The user's description of "old version/can be displayed on other machines" does not yet have a corresponding version and screenshot. Searched history `9057d2f`, `83f90ba` The panel codes all clearly show "unmeasured" for the XeSS FG time consumption. XeSS 3.0.2 header files used natively `xefg_swapchain_present_status_t`Provides framesPresented, frameGenResult, and isFrameGenEnabled. There is no internal GPU time-consuming field in the current access.

This evidence cannot infer that the user did not see the numbers, nor can it infer that all historical versions are the same. What can currently be read is the number of frames/generation status reported by the SDK, as well as the time spent on Veyra's own GPU stage and CPU Present call; they are not the same metric. Different machine capabilities will not change the conditions under which this UI automatically displays "untestable". Before obtaining evidence corresponding to the old version, do not use CPU time or cache values to pretend to be accurate XeSS GPU time.

## verify

candidate directory `out/build/audio-continuity-repair-20260915`;Entrance `out/start-user-issues-candidate.cmd`. Final EXE SHA256:`00DD5FD72B1849006F86041723B150E9EDF3D19575DFBCC5B0E47CE2BF86AD8E`. The original runtime and patched FFmpeg remain unchanged.

Actual execution:

1. `cmd.exe /c out\build\veyra-build-x64-release.cmd` Both times ended up exit0. main build `logs/fg-standalone-recovery-build-20260915.log` 79/79; After adding explicit Discontinuity and FG log tags `logs/fg-standalone-recovery-build-final-20260915.log` 30/30. 
2. `veyra.exe <User 4K video> --no-nr --no-sr --no-fg --smoke-fg-only --smoke-seconds 30`, limited by run-short-test to 55 seconds, exit0. New `FgOnlyChecks.h`Pass the actual control CBN_SELCHANGE path and do not call the engine directly to bypass the faulty UI. Confirm the full shutdown, DLSS actual generation, total shutdown enhancement, and XeSS actual generation in order. Both backends have NVOF and the NR evaluation is 0. log `logs/fg-only-selector-test-20260915.log`. NVOF CreateInstanceD3D12/CreateOpticalFlowD3D12 status 0; XeSS Init/GetSwapChain/Present result 0, continuous framesPresented=2. This short test is before the last audio-only breakpoint/log label modification.
3. `veyra_repair_contract_tests.exe`: 144 checks / 0 failures, including new non-NVIDIA settings normalization and PCM progress recovery strategy, exit0,`logs/fg-recovery-contract-20260915.log`. 
4. `veyra_presentation_worker_tests.exe`:exit0, including new missing GPU time without polluting the budget, still rejected after expiration,`logs/fg-recovery-budget-20260915.log`. The first time it was mistakenly written as non-existent veyra_live_gpu_scheduler_tests.exe, the command was not executed; it passed after correcting it according to the CMake target name, and that failure was not adopted as the test result.
5. final candidate rerun `--smoke-transport --smoke-seconds 18`, run-short-test upper limit 45 seconds, exit0,`logs/fullscreen-transport-isolated-20260915.log`. Professional/daily full-screen complete hit area, no hiding/no advance seeking when long-pressing and dragging, release target presentation, left and right pause for 10 seconds, volume focus full-screen shortcut key, and window volume key isolation all passed. The failure of the front wheel automatic test will be retained; this independent pass and user confirmation together constitute the fifth piece of evidence.

DirectShow audio branch hot recovery has not been tested on the real card of the commentator; the recovery strategy contract does not pretend to be real unplugging and sound recovery. Non-NVIDIA processing only does contract verification. Native NR/DLSS/XeSS evidence does not extend to 4070/4070Ti or other devices.

6. final execution `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/audio-continuity-repair-20260915`,exit0,result `logs/delivery/1987bb07e103441591d6dacf2e632cac/result.json`. Actual NR/NVOF, native 4K, GUI play/pause seek, picture, H.264/HEVC 4K 2X frame rate/audio track/cancel check passed; capture still clearly awaiting_user_capture_test. This result corresponds to the final candidate hash, without erasing the actual card boundary.

## residual boundary

Native Dolby Vision and XeSS internal precise timing are not implemented. The problem mapping of HDR to SDR requires corresponding material/output routing support, and gamma cannot be changed based on "graying". OBS/PS5 and 40 series overloads and original problem file exports are still subject to the 14-item audit retention problem equipment acceptance requirements; they are not marked and eradicated due to the addition of new recovery codes. Source code submission and local candidate delivery do not constitute release authorization.
