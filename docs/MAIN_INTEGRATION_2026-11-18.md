# 2026-11-18 main integration and project finishing results

Users are authorized to organize and repair Claude/Codex branches and merge functions into main. original main `54aa357`, virtual camera working tree baseline`bf596e1`, complete as-is product snapshot`740534e`(72 files, including Codex access and Claude beat repair), main has been fast-forwarded, no code conflicts; 3 existing README/release notes documents have been submitted and retained. This round of single Agent self-review, no independent Reviewer acceptance, no push/new release/shutdown.

## What does this round include?

- Processed full-size virtual camera, record side switch, four-language setup, SDR compatible output, standalone 32/64-bit device and security system component installer.
- Claude protocol 2 six-frame ordered sharing ring, consumer automatic frame rate, GPU completion event wake-up, release in recording order, stable adaptive delay and OBS beat alignment, updated components and 3X→60 rhythm prompts.
- The previous refinement of optical flow, playback/F9/microphone, capture monitoring/recording decoupling, browser full-screen XeSS repair, dual GPU, AMF FRC, FSR4 rollback, full effects elimination editing, sunset/music repair, etc. are all in main, and old files are not re-folded. All local branches and working trees were checked, and the product file history blob of the old dirty tree was also checked; the old UI file has been subsequently integrated and the original tree is retained.
- Lecram's two lines continue to be suspended; AverMedia's unfinished diagnosis and native audio driver prototype are still isolated and will not be incorporated as completed product functions.

## This actual verification

From the only main source code`E:/项目/Veyra/worktrees/main-claude-anr-20261113`New configuration, build tasks`codex-main-integration-20261118`; 10 goals, 641 steps, 325.3 seconds, passed. The script is`build-recording-handoff.py --task codex-main-integration-20261118 --root <main source code> --label 2.1.9-main-integration-test --jobs 2`, including product, QtQuick/UI contract, camera GPU/transport/probe/cadence, playback/timing/repair contract targets. Attach Win32 transport/probe build pass; retain patched FFmpeg dependency.

| verify | Results of this round |
|---|---|
| QtQuick | 209 passed, 0 failed/skipped |
| Camera GPU | 523 items, D3D12 debug error 0; Color/HDR Proxy/Odd Size/Lifecycle/Dynamic Rhythm |
| transmission | x64/x86 passed with 73 items each |
| playback buffer | 37 passed/0 failed |
| repair contract | 328 items/0 failed; Timing and UI contract exit 0 |
| translate | 2939 entries, 0 traditional Chinese/English/Japanese are missing, 0 placeholder issues; 4 existing abandoned music startup keys are only reported and not modified. |
| Product 4X→60 | 420 steady-state samples, 59.99 FPS, 0 repeat/reverse; uniform translation step size 4px |
| Product 4X→120 | 839 steady-state samples, 119.99 FPS, 0 repeat/reverse; uniform translation step size 2px |
| Camera + recording + playback | Successfully enabled at the same time, recording 267 frames/playing back 275 frames, 1080p, the two files are independently and completely decoded without errors; the material is 30FPS, muted, and does not pretend to be 60 source images or capture audio acceptance |
| shader | This time, 89 SHAs are synchronized one by one, with no inconsistencies; the test QML probe has been restored |

The actual program dynamic frame test uses this new EXE/DLL and 30FPS texture translation film, DirectShow direct consumer, and does not rerun the OBS recording in this round; Claude's OBS frame-by-frame results in the front wheel are in [VIRTUAL_CAMERA_CADENCE](VIRTUAL_CAMERA_CADENCE_2026-11-17.md), two types of evidence are clearly distinguished. This round EXE SHA256 `6c1a1fc16bb534d2b11fca3843df96726e28a9c9a5de3b0e24f70ca3c795a8c1`. The native RTX5070 short test does not extend to AMD/Intel/user 5090, real cards, other live broadcast software, long-term live broadcast or physical screen delay. The administrator's OBS loading of new system components has not yet been verified in this round; the old system modules are retained, and you need to "update components" at the setting point and confirm the Windows administrator interface.

## Project organization and preservation

45 merged branches reference archives, of which 23 clean E-disk working trees exited; check branch tips, status, untracked/ignored local files, reparse, and active processes before removal. recovery package`archives/codex-main-integration-20261118/completed-branches.bundle`45 refs have been verified and checked, 94032300 bytes; SHA256 `eef0c536c80c1fd4ead3ee5a9bfa89cd43b7f68820a12b8f700bac7b871a960a`. 9 dirty working trees are retained, 4 isolated branches are retained, and the original camera tree is retained for source code comparison. The source path bytes are reduced by 2100030553; this is path statistics, not the actual number of physical disk recycling, and it does not offset the new additions in this round of build.

AGENTS, CURRENT_STATUS, and DEVELOPMENT are collapsed into a single current entry, and the old full text is moved to docs/history; the current entry AGENTS has been added to the E disk root and the old text is preserved. Complete the seven modified files of OBS/libdshowcapture and extract the source description of the HRESULT help function. The original fixed submission/hash/license is retained, and the runtime library/SDK/model is not added to Git.

Restore the package-manifest.json that was mistakenly written by the test hard link in the old 2.1.9 NVIDIA release directory: take the original bytes from the original ZIP and replace them atomically, and restore the SHA `fb19ef3c6a8945a94910b37430a9c01040fb98406a38b39f34b48069ebb092ef`, leave a report for old incorrectly written content; ZIP SHA `4225ecb11a8e96c2826b4b0b798feb811d7ae237f3edf0b627f3b6895c79f362`Consistent with existing SHA256SUMS. The JSON writing in qa.py uses atomic replacement to prevent recurrence. The spelling error of the first encoding name utf8-sig in the recovery script has been fixed and the retention failed; the final registration verification script used an incorrect test GUID/command output encoding, and then changed the correct GUID and Unicode winreg and actually removed the x64/x86 temporary registration for this task. The system HKLM and original user configuration have not been changed.

## Current entrance

- main source code:`E:/项目/Veyra/worktrees/main-claude-anr-20261113`
- Build:`E:/项目/Veyra/build/codex-main-integration-20261118`
- Local test start:`E:/项目/Veyra/tests/codex-main-integration-20261118/Start main integration test.cmd`, the private manual-profile is copied from the confirmed HDMI audio test configuration, the original configuration is not changed, and the source is not automatically connected.
- Acceptance/Archiving/Restore:`E:/项目/Veyra/reports/codex-main-integration-20261118/FINAL.json`, the same task REGRESS/NATIVE-REGRESS/APP-CADENCE/PARALLEL-CAPTURE/MANIFEST-REPAIR/ARCHIVE-RESULT; for archive recovery, see [BRANCH_ARCHIVE](BRANCH_ARCHIVE.md). 

The application is still 2.1.9-main-integration-test; the original official ZIP/virtual camera additional ZIP will not be reprinted, and the current QA running directory will not be used as a new release package. Subsequent tasks continue from this main and this round of construction.
