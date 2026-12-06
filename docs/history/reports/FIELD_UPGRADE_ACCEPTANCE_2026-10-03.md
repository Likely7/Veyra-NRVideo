# Local acceptance of five repairs (2026-10-03)

> 2026-10-04 Correction: According to the actual FileVersion/ProductVersion and SHA256 verification of RTSS.exe, the original 7.3.7 version record in this article is inaccurate; the current user installation and previous test copies are both 7.3.5.28314 (84E6E439...6736). This round also found that the old test only exited the main RTSS and missed the subloader, causing users to receive false prompts; see RTSS_RESTART_LOOP_PLAN_2026-10-04.md for details. This article corrects the version and cleans up the record, and does not claim to have re-completed all the old tests of this article.

branch `codex/field-upgrade-20261003`, starting point main `66cd3e5`. Create first
`checkpoint/pre-field-upgrade-20261003`, Git bundle/desktop modification archive and construction plan,
Modify the product again. Not merged, pushed or published publicly.

## Restoration and Evidence

| project | Implementation with native results | Not verified yet |
|---|---|---|
| Xbox no sound | The output thread is not started after configuring 48k stereo float; change to configure + start to record the first block of Opus and the startup results. Real WASAPI chain 250 20ms float blocks passed. | The test gain=0 does not prove that the console sound has been heard; a real Xbox sound acceptance is required. |
| Xbox disconnects | Log 16 continues for approximately 17 minutes after receiving KickForServerShutdown. Retain the specific reason, network loss/server shutdown/expiration, up to 3 reconnections, 1/2/3 second backoff, can be canceled; 30 seconds of continuous decoding to restore the quota, reconnection atomic reset graph history. | Local ICE/DTLS/SCTP/RTP peer 90 checks passed; no Xbox stable test, cannot prevent the server from shutting down or ensure that Wi-Fi never loses packets. |
| AMD NR | MIT independent runtime, shared NR graph and GPU-based UI access; user 0.39 package verification passed, 186 weight/2 mapping/62 HIP core completion, real DLL API and module layout verification passed. | RTX5070 does not have RX9000 HIP inference/image quality/performance/long-term stability measurement; only 1080p pixel budget, HDR/native 4K AMD NR export is not supported. |
| Export bit rate | Valid typing is submitted instantly, drafts are not overwritten by other exportChanged, unified 1–300 Mbps, specific validate errors and frozen parameters are logged. Both reproductions of the real bridge/worker/NVENC pass. | Native driver 616.56; user 616.92 Not tested directly. |
| RTSS transparent background | The software uses Rectangle/Image for drawing, and the Window is opaque; the real RTSS 7.3.5.28314 is automatically compatible, RTSSHooks64 has been injected, and the screenshot has dark alpha=255. | Not all RTSS/OBS versions, injection combinations, and display configurations are enumerated. |
| NVIDIA plug-in miscalculation | Removed nvppex/NvPresent risk classification, detection and crash attribution; old device/nvppex markers no longer trigger NVIDIA App prompts, and real GPU errors are still recorded. | We do not claim that all third-party plug-ins are safe; we no longer judge crashes based solely on the existence of modules. |

## Automated testing and real export

- Fresh work tree compilation and final increment successful:
  `E:/项目/Veyra/logs/field-upgrade-20261003/build-final-contracts.log`. 
- `E:/项目/Veyra/tests/field-upgrade-20261003/final/summary.json`: Qt Quick
  39 passed, Xbox loopback 90 checks, WASAPI float output passed, AMD ABI/identity
  GPU-copy 62 checks, all 0 failures. The test provider does not have HIP/NR and is not distributed with the candidate.
- Audio: 48k float stereo, 5 seconds of 250 20ms blocks; video RTP epoch with audio from zero PTS
  Do not use the existing video-arrival fallback (35ms) at the same time, and do not forge the same clock domain.
  Buffer count is not speaker/screen end-to-end latency, gain=0 has no audible evidence.
- `field-upgrade-ui.py rtss --rtss` Passed on RTX5070/616.56.
  Input AVI at 2560×1440, 30fps, MPEG-4 Part 2, 0.8 seconds, 24 frames; NR enabled,
  RTX Video SR quality 4, target 4K HEVC. Export is still performed according to the native NR contract,
  Do not pretend that the previewed 1080p internal file is exported as downsampled.
- Enter 18 Mbps VBR and then change to HEVC/4K/container and start again. In the second copy, enter 24 Mbps CBR directly.
  At first, 24/24 frames, 3840×2160 HEVC were successfully output. worker encoder received 18/24,
  After startup the UI changes to 7/8 without changing the frozen tasks. log/ffprobe:
  `E:/项目/Veyra/logs/field-upgrade-20261003/production-rtss/`. 
- Short ffprobe averages about 20.745/27.311 Mbps. VBR scales with complexity, CBR starts/buffers
  Affected by short samples; this proof set reaches the encoder and there is no guarantee that the actual average will equal the target bit by bit.
- RTSS screenshots at
  `E:/项目/Veyra/tests/field-upgrade-20261003/production-rtss/software-background.png`, 
  Background sampling (37,37,41,255), (16,16,20,255), (8,8,10,255). Three-level background pixel check
  Also in Qt Quick regression. Only the RTSS started in this round is closed, and the user RTSS/OBS configuration is not edited.
- Source guard and git diff --check pass. legacy delivery.ps1 explicitly only supports legacy
  Win32 and QML use the above targeted production tests and do not pass the old gate.

## Failure repair and boundaries

Initial AMD adapter compilation found st scope, fixed. MSVC supports upstream GNU noinline,
Windows min/max and user32 need to be explicitly adapted, and the versioned recipe is successfully rebuilt (lmxxf-recipe.log).
Qt failed to test the initial process path/Unicode argv0/offscreen plugin and changed it to absolute executable
+ Relative to argv0, pass after clarifying the Qt platform plugin path; failure will not be counted as a pass.
The initial 0.40 download has no link and the 0.39 image has not been obtained. The user zip has filled the gap.
RTSS normal startup needs to be improved. This round, the current user RunAsInvoker is used to start the test copy and the injection is successful.
There is no privilege escalation or system configuration modifications. Without the acceptance of RX9000 or real Xbox, we don’t pretend to be stable for all models.

## local candidate

Final candidate Veyra-2.0.2-field-20261003-win64-portable.zip, 766558374 bytes,
SHA256 `099751e596b4a7de814ddc2af9cdaa527817d1a422861cdcee5a6be77877c679`. 
Code archive `c80662f344032ca3adac42277b1ab6726609cde6`, the corresponding source code ZIP is provided separately.
2054 payload files passed the verification. After clean decompression, start in GPU D3D12 and software mode.
Home/pro/node/exp/set/min six pages, 12 screenshots, background pixels and normal exit all passed;
Evidence E:/项目/Veyra/logs/field-upgrade-20261003/clean-smoke/summary.json.
Finally multi-language and AMD NR preset/list/node session persistence regression passed, see ui-final.

output `E:/项目/Veyra/test-packages/field-upgrade-20261003/`;The software version is still 2.0.2,
Candidate names are identified by field. AMD puts runtime/amd-nr, independent manifest/license is included in the package;
The 43 enhanced running components of the original 2.0.2 retain their original identities. No SDK, test doubles, PDB, test media,
Credentials or user configuration. Final package audit/clean boot added in WORKLOG; hardware not verified with AMD functionality
Boundaries are retained with the package, and source code/model/runtime library continue to be isolated. Public asset uploads are not authorized in this round.
