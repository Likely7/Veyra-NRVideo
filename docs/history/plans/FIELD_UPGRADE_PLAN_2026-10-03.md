# 2.0.2 field problem fix and AMD NR access solution

User 2026-10-03 requested five tasks: Xbox has no sound and disconnects after running; AMD RX 9000 NR connected to lmxxf; export bitrate editing bounces and settings are invalid; small aircraft compatibility mode background is transparent; cancel NVIDIA App plug-in detection in screenshots. First archive, write a plan, create a branch, and then modify the product. This authorization only covers the necessary backend, QML, build, and directed acceptance touchpoints for these issues and does not continue the historical UI migration queue.

## Start-up Baseline and Isolation

- Local main based on released 2.0.2 `66cd3e50590766e5a654528ab61e491dc4d30c83`, new branch `codex/field-upgrade-20261003`. 
- workspace `E:/项目/Veyra/worktrees/field-upgrade-20261003`. The desktop old migration workspace and other workspaces remain intact.
- Start of construction archive `E:/项目/Veyra/archives/field-upgrade-20261003-start`: Full reference Git bundle (verified), desktop tracked binary diff/index diff, untracked source code, status and SHA256 manifest; tags `checkpoint/pre-field-upgrade-20261003` Points to main above. For the first time, PowerShell's git --output parameter parsing failed. The working patch 258615 bytes and index patch 0 bytes were regenerated and checked before product modification.
- Input evidence copied to `E:/项目/Veyra/logs/field-upgrade-20261003/inputs`, the original WeChat logs and screenshots will not be changed or submitted.
- New builds, tests, logs, tmp, and candidate packages are all used `E:/项目/Veyra/<purpose>/field-upgrade-20261003`. Maximum 300 seconds per test, 900 seconds maximum for a single build; set TEMP/TMP only for child processes.
- The old desktop scope guard fixes the old directory, old branch and expired main; this round of independent authorization and branches will not use it to prove the pass, nor will the old guard/baseline be modified. Check the new branch file scope before each piece is modified and tested.
- No sub-Agents will be dispatched; no main will be merged, no push will be published, no old UI will be deleted, and no user settings or RTSS/OBS configuration will be changed. The start tag is an archive explicitly requested by the user, and the code is first retained as a reviewable diff.

## Confirmed facts and unsubstantiated assumptions

1. Log 16/17 Exist Xbox `WNSError / WaitingForServerToRegister`, there are also sessions that successfully complete ICE/DTLS/SCTP, handshakes, and persistent video. The former is a server host registration failure that cannot be hidden as a success by local retries. The text of log 2 is only `device / nvppex.dll`, it only proves that the module was in the process when the error occurred, but cannot prove that it caused the error.
2. Existing code for Xbox audio generates PTS from zero by the number of decoded samples, and video generates PTS by 90 kHz RTP; need to check whether the shared real-time audio entry requires the video clock domain. It is also necessary to verify RTCP reception statistics, feedback sending and closing callbacks. You cannot just extend the timeout to call it stable.
3. Export UI/bridge accepts 0–2000 Mbps while `EnhancementSettings::validate` Maximum 300 Mbps;`VTextField` Only submitted in editingFinished, exportChanged will refresh the text binding. Both defects need to be reproduced in real interactions; the actual average bit rate of VBR is not guaranteed to be equal to the target, and it cannot be concluded that the encoder is not picking up the bit rate based on about 7000 kbps.
4. `Main.qml` window transparent; background `VBackdrop.qml` Use Qt Quick Shape/Texture fill. RTSS/OBS compatibility cuts to the software UI, which must check for unsupported draw nodes, provide a visible, opaque background path, and preserve a single D3D12 video window.
5. The NVIDIA App Injection module currently infers the cause and prompts after a device failure/last failure. Removed such detection and causality hints by user request; retained real D3D12 bugs and required compatibility mode selection for RTSS.

## Construction sequence and acceptance

### A. Export bit rate

Submit valid input key by key to prevent irrelevant exportChanged from overwriting text being edited; range is consistent with backend 1–300 Mbps, empty input/non-numbers must not silently generate invalid settings. Freeze the task using the same submitted parameters before starting the export; the error displays the specific verification reason. Check the input and then switch to encoding/container/resolution/quality/preset, click start directly, leave the page and return, CBR/VBR/CQ switching, 300 boundary and out-of-bounds input. Use the product video to export and record the actual rateControl/bitrateMbps of the worker, and then use ffprobe to check the output to distinguish the target and actual measured bit rates.

### B. RTSS Background and NVIDIA Detection

The software UI provides ordinary Rectangle/Image backgrounds and does not rely on GPU Shape/MultiEffect; no desktop leakage occurs on each page, minimalist/full screen, and different background intensities. GPU UI maintains the original rounded background. Removed NVIDIA App plug-in detection, such prompts caused by old markers, and "known to crash" attribution text, real GPU failures are still reported as actual errors. Interactive screenshots of RTSS Auto/Off and OBS compatible switches; no external software configuration changes.

### C. Xbox Audio and Sessions

First establish a session timeline from the log, and then check the protocol against the fixed Greenlight/libdatachannel source code. Audio adds packet counts, Opus errors, configuration/output counts, and clock domain diagnostics; fixes proven RTP/real-time audio domain or processing chain flaws. Network failures, server rejections, and video processing failures are recorded separately; RTCP/heartbeat/feedback must be based on the protocol and verified with real local peers. The bounded queue is retained, exceptions are not thrown during shutdown, released objects are not called back, and the audio does not stop due to slow GPU. If necessary, the number of automatic reconnections will be limited and explicitly displayed, and there will be no unbounded retries. The single test takes less than 300 seconds; the real Xbox stability and sound must be verified by the feedback of the machine, and it cannot be pretended to be the machine.

### D. AMD RX 9000 NR

Positioned upstream `https://github.com/lmxxf/dlss5-on-amd-9070xt-porting`(User wrote Imxxf/MTI). Get the official source code to the E disk deps, fix the commit and MIT original text; check `include/LmxxfNrApi.h` standalone Runtime API, GPU architecture, D3D12/HIP interop, input color/codec, asynchronous fence and session destruction rules. Prioritize calling the upstream independent Runtime, prohibit relying on ReShade/game injection, and prohibit creating another network. Source code MIT does not mean that NVIDIA-derived weights also belong to MIT; weights, HIP modules/SDK/Runtime are not included in the source code Git, nor are they added to public packages without identity and source records.

AMD backend access shares NR instances and graphs, and the list/node/picture/video exports are consistent; the NVIDIA route is retained and selected according to GPU/Runtime capabilities. gfx1200/gfx1201 of RX 9000, the same D3D12 device corresponding to the HIP device, missing DLL/model, API version mismatch, creation/execution failure, resize/reset/multi-instance/source switching all need to be handled explicitly. Don't let AMD cards try NVIDIA NGX/NVOF; existing FSR SR/FG persist. If the upstream contract cannot meet the existing synchronization/color/authorization boundaries, record the specific gaps and pretend to access without using interface stubs or UI switches. Currently there is only RTX 5070, AMD's real reasoning and performance/image quality must be unverified, and the software simulation ABI test only proves the host contract.

## Delivery record

Each slice records modification symbols, actual commands, results, failure repairs and evidence paths in this file and WORKLOG. Build a unified current branch product, and generate independent local candidates after targeted unit/QML/local WebRTC/short video GPU export and non-AMD regression pass. End checking that there is no SDK/DLL/model in source Git, the original state of main/desktop has not changed, and save the final diff and source code evidence. Projects that are not running or do not have corresponding hardware are explicitly listed and are prohibited from passing compilation, upstream declarations, or local peers as actual Xbox/RX 9000 machines.

Current status: Necessary code and native regression completed. Xbox output threading and bounded reconnection have been implemented; exporting and
Real RTSS software rendering passed; AMD standalone runtime and user 0.39 full assets plugged in. RX9000
Inference and real Xbox sound/long-term stability are still waiting for the actual machine; native 4K AMD NR/HDR is not supported. See evidence
`FIELD_UPGRADE_ACCEPTANCE_2026-10-03.md` and `AMD_NR_INTEGRATION_2026-10-03.md`. 
Only local candidates are generated and not published.
