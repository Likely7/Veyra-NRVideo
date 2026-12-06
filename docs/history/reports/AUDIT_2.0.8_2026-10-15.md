# 2.0.8 Pre-release review (Claude, 2026-10-15)

User: "Preparing to release 2.0.8, review the entire software to see if there are any known bugs and performance defects." This round only reviews and measures, without merging or changing products; private program copies and independent configurations are used for measurement, and the products are `E:/项目/Veyra/{logs,tmp}/claude-field-20261015`. 

## in conclusion

Ready for 2.0.8. You need to merge 4 branches first (with few conflicts), and decide whether the dlssg-lite runtime library can be included in the official package. The actual measurement found 5 defects, among which "parameter slider drag stutter" and "switch disconnect binding" have the greatest impact, and the changes are small. It is recommended to repair them before release. Other known issues will be further documented in the release notes.

## A. The branch to be merged (main = 7571919 = 2.0.7)

| branch | content | Verification status |
|---|---|---|
| `claude/field-20261015`(7 commits, plus this document) | logs(18) 15474 formats are stuck; the icon disappears after the GPU is reset, automatically reconnects once, and DRED is written; the frame rate only lists commonly used frame rates + "show all available frame rates"; the original size RTX Video SR only gives compressed videos | Native regression and real card test passed; field relies on r1–r3 test package |
| `claude/fg-gpu-home-20261014`(20 included `latency-min` of 10) | DLSS performance mode (dlssg-lite runtime library), dual-card operation (corresponding to #35), full-screen Home menu, PC game mode, frame generation budget prompt/variable refresh switch/VSync statistics, PS5 controller control | r6 package users use it normally; PS5 controller control has not been connected to a real PS5; PBP and real VRR have not been retested |
| `codex/issues36-37-bmd-20261013`(5 pieces) | #36 vertical screen rotation, #37 node mode screen occlusion operation area, BMD connection memory | Codex verified |
| `codex/update-check-20261013`(5 pieces) | Check the latest version at startup and short prompt at the top (feature requested by users) | Codex has been verified; GitHub API is asynchronous, 12 seconds timeout, fails without prompt, and can be processed `-test-r2` This type of version suffix |
| `codex/latency-chain-audit-20261013`(1 piece) | Delay chain review documentation and acceptance scripts `scripts/acceptance/latency-chain-evidence.py`, do not change the product code | — |

- conflict(`git merge-tree` Trial calculation): only AGENTS.md, WORKLOG.md, i18n/catalog.json (all appended at the end), plus `QmlPlayerBridge.cpp` Preference whitelist line: fg-gpu-home added `computeOnMonitorGpu`, field added `captureShowAllFrameRates`, both are retained when merging.
- **User decision required**: The DLSS performance mode of fg-gpu-home uses a new runtime library `runtime/experimental/dlssg-lite/nvngx_dlssg.dll`(310.9.16, from NVIDIA App OTA, test package approved). According to AGENTS's Runtime Pack rules, official Release requires separate and explicit authorization.

## B. Defects of this round of actual measurement

| # | question | Severity | Actual measurement | Amend the law |
|---|---|---|---|---|
| B1 | Drag effect parameter slider stutter | high | 6 effects each time `chainChanged` Occupies 65–80 ms of the UI thread; it is the same on homepage, minimalist, professional, and node pages (professional pages and node pages are always loaded). It fires every 40 ms when the slider is dragged, and the sliders for NR Strength, Video HDR, etc. only have about 12–15 fps | Parameter editing changes to send fine-grained signals, only refreshing the corresponding layer or node; chain/nrLayers list cache; node cards use the C++ list model instead, no longer used `veyra.chain[index]` |
| B2 | During window capture, the entire image will be rebuilt as soon as the captured window is resized. | 中 | When NR + frame generation is turned on, each reconstruction freezes for about 0.6 seconds; after dragging the window continuously, there are 20 pauses of about 605 ms within 12 seconds, and the picture almost remains motionless. | Debounce size changes (rebuild after stabilization for about 300 ms), or crop after allocating according to the upper limit size |
| B3 | No upper limit on log size | 中 | `veyra-qml.log` Continuously appending across sessions, field log 129–186 MB, WeChat is difficult to send and takes up disk space | Rotate a copy if it exceeds approximately 32 MB at startup |
| B4 | Disconnect the binding with a click of the switch (GitHub #29) | 中 | `VSwitch` Click to execute `checked = !checked`, the external binding will be invalid from now on; the setting will be rejected (such as querying the BMD native) or after loading the preset, the switch display will be inconsistent with the actual one. | Click to send only `toggled`, do not change `checked`, written back by setting |
| B5 | Settings page "Components" list refreshed with 60 Hz snapshot | Low | `componentList` Check the VFG directory and read and parse the manifest every time (0.28 ms). During playback, it may be 60 times per second, and 49 lines will be reconstructed. | Only read once when opening the settings page or when the runtime changes |

Observations (not counting defects): When playing 1080p without effects, the UI thread accounts for about 18% (minimalist page) to 23% (professional page) of a core, and the engine thread accounts for about 3%. B1 and B5 will decrease after repair.

There are 111 exchange chains of about 108 ms in 5090 field log 57 (2.0.7). `ResizeBuffers`, and Present blocks occasionally for about 109 ms. This session has Game Plus and NVIDIA floating windows open at the same time. It is noted in the code that Game Plus will slow down each resize, which is an environmental factor. The log contains no errors, crashes or freezes. There are no crash handler records in any field logs.

## C. Open GitHub issues (Likely7/Veyra-NRVideo, 18)

- **2.0.8 can be turned off after being merged**: #36, #37 (Codex branch), #35 (dual card, fg-gpu-home), #18 (the author has replied and has been fixed), #21 playlist, #17 mid-speed, #10 English (all implemented).
- **Requires processing or investigation**:
  - #38 AVerMedia GC550 After checking audio monitoring, capture loops "Signal Interruption/Reconnection" (2.0.7). Two logs are attached to the issue, and user consent is required for downloading.
  - #33 Crash when changing window size during window capture (reported by 2 people). 280+ scaling natively (no effect, one round each of NR + frame generation) is not reproducible, requires logs or dumps. Rebuild Freeze See B2.
  - #32 4090 on 4K super resolution load is high. If the film source itself is 4K, it is the original size VSR that has been trimmed today; if it is 1080p→4K, it is a normal super resolution cost.
  - #28 After turning on HDR metadata, the interface overlays stutter (60 Hz).
  - #29 See B4.
  - #23 Crash dump from 10-05 not analyzed.
  - #30 DLSS frame generation The frame rate remains unchanged (the author has replied as expected).
- **Other Needs**: #2, #3, #4, #12.

## D. Known unresolved (continue to be clarified in the release notes)

- NVIDIA long-term graphics memory growth (since 2.0.5).
- The root cause of GPU stuck (TDR, log 56) is undetermined; 2.0.8 only performs recovery (icon redraw, automatic reconnection, and rewriting DRED). The rule of "getting stuck after being used for a long time" has not been established.
- PBP 60 Hz XeSS path 112 ms latency: Diagnosis and protocol pending approval.
- XeSS frame generation "jelly" remains of character limbs.
- Extended NR + DLSS hot-switch playback 31/34.
- AV1 4K high bitrate software has extremely slow rollback; there are existing limitations such as node offline export and BMD native multi-channel.
- PS5 controller control, real VRR, BMD/Elgato/AMD/Intel real cards have not been fully accepted.
- Feedback of "The 2K option is gone after 2.0.7": The code comparison did not find the path to delete the format in 2.0.7. The two versions of the local T911 are consistent, and the user's 2.0.7 logs and drop-down screenshots are required.

## E. Suggested order

1. Authorize the merge of field, fg-gpu-home, issues36-37, update-check (add document branch), and decide whether dlssg-lite will be included in the official package.
2. Repair B1, B4, and B3 (small changes, low risk), and then repair B2 and B5 if you have enough time.
3. Download and analyze both logs for #38.
4. Complete build, regression, NVIDIA/AMD packaging, cold start; close issues that can be closed after release.

## evidence

- Branches and conflicts:`git merge-tree --write-tree`(No branches have been written).
- B1: `tmp/claude-field-20261015/node_cost.py`,log `logs/claude-field-20261015/audit-{node,pro,home,min,list-pro,list-home}-*`. 
- B2 and #33:`resize_repro.py`, `audit-resize-105305`(no effect),`audit-resize-fx-105354`(NR + frame generation).
- B5: `audit-complist-*`. CPU: `thread_cpu.py`, `cpu-min-*`, `cpu-pro-*`. 
- field log:`downloads/claude-5090-perf-20261015/log57` (2.0.7), `log44` (2.0.6). 
- Finishing touches: private program copy `tests/claude-field-20261015/app`(1651 files; own 68.5 MB, and 173 hard link files totaling 974 MB are shared with the original and will not be released when deleted), 12 independent configurations and the empty run directory have been deleted; scripts,`tmp/.../out` Build output and all logs are retained. There are no new crash dumps or system TEMP remnants.

## F. User decision (2026-10-15, after review)

- No longer listed: NVIDIA long-term memory growth (no one has reported back, probably related to the system), PBP delay (fixed), XeSS frame generation limb jelly.
- PS5 controller control: Users have tested it to be normal. "2K option disappears": Not processed yet.
- GPU stuck (log 56 and field logs 1 and 2): The user confirmed that it is related to the simultaneous operation of Douyin Live Companion and requires compatibility.
- The dlssg-lite runtime library (310.9.16) has entered the official package.
- B1–B5 all fixed; fix #38 (two logs attached to the user-provided issue).
- After repairing, merge all repairs (including the Codex branch) into main, and build the 2.0.8 test package. Implementation and verification see docs/TEST_2.0.8_REPORT_2026-10-15.md.
