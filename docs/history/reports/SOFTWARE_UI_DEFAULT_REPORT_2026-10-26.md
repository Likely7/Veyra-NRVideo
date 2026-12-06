# 2026-10-26 Interface default software drawing (Claude) results

branch `claude/software-ui-default-20261026`, starting point main 68def10 (label `checkpoint/pre-software-ui-default-20261026`), feature commit 41f0994. See the plan `docs/SOFTWARE_UI_DEFAULT_PLAN_2026-10-26.md`. No merge, push, release, no changes to the runtime, models, drivers or real configuration, Lecram is suspended. previous branch `claude/vrr-event-query-20261025` Reserved, not merged into this branch.

## Basis (A/B before change)

`reports/claude-ui-renderer-ab-20261026/ab.json`, the test script is in `tmp/claude-ui-renderer-ab-20261026/ab.py`. Conditions: RTX 5070, 4K30 + VFG 2X, 2400×1300 window, 320 Hz screen. Run four rounds in order of GPU, software, software, GPU, each round has a private configuration; the software interface uses the one that comes with the product. `--overlay-compat-restart` Switch, the video link remains unchanged.

| index | GPU interface | Software interface |
| --- | --- | --- |
| Process memory (when the graph is created) | 469 MiB | 105 MiB |
| GPU when interface is at rest (nvidia-smi) | 21.0 / 16.8% | 19.7 / 18.8% |
| GPU when switching tabs every 0.5 seconds | 33.5 / 27.5% | 16.7 / 14.3% |
| Process CPU (single core ratio) when switching tabs | 32.3 / 38.5% | 37.7 / 46.3% |
| video | 60 fps, 0 frame skips | 60 fps, 0 frame skips |

## What has been changed

- `include/veyra/ui/InterfaceRenderer.h`: No Qt-dependent startup selection function. The original rules remain unchanged and take precedence:
  - OBS game capture compatible → software.
  - The compatibility of the monitoring software is "automatic", and RTSS/NVIDIA floating window/Game Plus/Douyin Live Companion is detected when starting, or the software has just received a compatible restart → software.
  - Set up `VEYRA_UI_RHI` → Press it to select the GPU interface.
  - In other cases, follow new preferences `uiRenderer`, the default is software.
- `apps/veyra-qml/main.cpp`: Read at startup `uiRenderer`, use the above function instead. Write one line for each reason `[app]` Logs, the original OBS/RTSS compatible logs are retained as they are. D3D12 is still given priority when selecting GPU; the RTSS OSD environment variables and the restart prompt of the late arrival floating window still only depend on whether it is actually a software interface.
- bridging:`setPreference` accept `uiRenderer`(software/gpu); Added constant attributes `softwareUiActive`. 
- Settings → Compatibility:
  - Added "Interface Drawing: Software/GPU", which needs to be restarted, and the existing restart confirmation will be used. Only when restarting will really change the renderer, will the confirmation pop up. Compatibility rules will keep the interface from popping up when the software remains.
  - The prompt explains the current actual status and the reasons why OBS or monitoring software compatibility prevents GPU selection from taking effect.
  - The "monitoring software compatible" prompt and restart judgment are changed to only take effect when the GPU is selected. Add "interface drawing" to the grouping description.
- Translation: 8 new items have been added, including Traditional Chinese/English/Japanese, and the old grouping instructions have been removed.`scripts/i18n/extract.py --check`: 2671 items, 0 missing translations, 0 placeholder issues.

## Build and test

- Build:`py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task claude-software-ui-default-20261026 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --reconfigure --label 2.1.0-swui1 veyra_qml_ui veyra_ui_contract_tests veyra_repair_contract_tests veyra_ui_i18n_tests veyra_qml_quick_tests`, passed in 62.2 seconds. log `logs/claude-software-ui-default-20261026/build-20261026-005610`; EXE SHA256 `8e0d85d94e6e4fce1c279df0a2fdd2635bf197fc6112006557fe8ee89447c599`. The product source code has not been changed after the build.
- test(`reports/claude-software-ui-default-20261026/tests.json`): 
  - UI Contract: New startup selection combinations (default, GPU, GPU + monitoring software automatic/off, compatible restart, OBS, forced RHI) and the original 384 layout, all passed.
  - Repair Contract 272 items 0 failed; Translation 0 failed.
  - QtQuick 115 passed / 0 failed (off-screen software rendering,`-o` output file).
- Actual machine started four times (`scripts/acceptance/ui-renderer-default.py`, the same new private configuration, a hard-linked copy of the 2.1.0 NVIDIA runtime library base, without video). Each time through the settings page of the real control `picked` For signal switching, the renderer shall refer to the program log:

| times | condition | actual interface | Set operation |
| --- | --- | --- | --- |
| 1 | New configuration | Software (default) | Select GPU → Save, a pop-up will appear to confirm the restart. |
| 2 | Preference GPU | D3D12 | Select software → Restart confirmation pops up (then change back to GPU) |
| 3 | Preference GPU + `--overlay-compat-restart` | Software (compatible) | Select software → No need to restart, no confirmation pop-up |
| 4 | Preference software | Software (default) | — |

  - There were no QML errors or engine errors four times. result `reports/claude-software-ui-default-20261026/launches.json`,screenshot `tests/claude-software-ui-default-20261026/shots/settings-compat-{1..4}.png`. 
  - In the first round of scripts, an asynchronous screenshot was initiated and then clicked, causing the first screenshot to be mixed into the clicked state. Instead, I waited for the screenshot to be finished and then clicked to run it again, and still passed all four times.

## Unverified and known boundaries

- The cost of the software interface has not disappeared: the shadow, glow, and blur effects are simplified; the window background is opaque; the interface animation uses about 6–7% more single-core CPU (the above A/B conditions); the animation is not as smooth as the GPU mode on high refresh screens (inferred according to the Qt software rendering mechanism, no frame time is measured).
- A/B has only been done with one RTX 5070, one window size, and two rounds per mode. Software interface CPU overhead not measured on AMD/Intel, 4K windows, 150%/200% scaling, software interface on weak CPUs.
- Old users who have saved preferences: as long as there is no `uiRenderer` This item will become software drawing after upgrading. This is an intentional default change, if you want the old effect you need to select GPU in settings.
- This branch does not contain changes to the VRR event query of the previous branch, and they need to be integrated separately when they are merged into main.
- There is no user package and no coverage. `E:/App`. 
