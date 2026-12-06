# 2026-10-26 Interface default software drawing (Claude)

Users decide based on GPU/software interface A/B: the default interface is changed to software drawing, "GPU drawing" is retained in the settings (requires restart), and the automatic compatibility logic remains unchanged. Starting from main 68def10 `claude/software-ui-default-20261026`, starting point label `checkpoint/pre-software-ui-default-20261026`, start-up status `archives/claude-software-ui-default-20261026/start.json`. Single Agent, all E disks, multiplexing `build/claude-screen-recording-20261022`(-j2, ≤900 seconds), single test ≤300 seconds; no changes to the runtime library/model/driver/real configuration, no merge/push/Release, and Lecram is paused. previous branch `claude/vrr-event-query-20261025` Reserved, not incorporated.

## in accordance with

`reports/claude-ui-renderer-ab-20261026/ab.json`: RTX 5070, 4K30 + VFG 2X, 2400×1300 window, 320 Hz, GPU/Software/Software/GPU quad.
- The GPU interface process memory is 469 MiB, and the software interface is 105 MiB.
- When the interface is stationary, the GPU usage is the same (about 19%); when continuously switching tabs, the GPU interface uses about 30% and the software interface uses about 15%.
- The software interface uses approximately 6.6% more single-core CPU when switching. All four rounds of video are 60 fps, 0 frame skips.
- Field problems (RTSS device removal, NVIDIA floating window/game plus deadlock, Douyin Live Companion stuck, OBS catching the interface background, the interface and video sharing D3D12 device stopped together when the GPU is stuck) all come from the swap chain or device of the GPU interface.

## plan

1. new preferences `uiRenderer`: `software`(default, invalid value) or `gpu`,Depend on `main.cpp` Read before Qt starts. Launch selection extraction as Qt-free `include/veyra/ui/InterfaceRenderer.h`: 
   - OBS Game Capture Compatible: Software (unchanged).
   - Monitoring software is compatible (auto + detects RTSS/NVIDIA floating window/Game Plus/Douyin Live Companion, or has accepted compatible restart and has not been set `VEYRA_UI_RHI`): software (judgment remains unchanged).
   - Set up `VEYRA_UI_RHI`: Press it to select the GPU interface (unchanged).
   - Rest: press `uiRenderer`, the default software.
   - When choosing a GPU, D3D12 is still given priority; RTSS OSD environment variables, restart prompts for late arrival floating windows, etc. still only depend on "whether it is an actual software interface."
2. Settings → Compatibility: Added "Interface Drawing: Software/GPU" (needs to restart, use the existing restart confirmation). The prompt explains the current actual renderer, and the reason for OBS/monitoring software compatibility override GPU selection. The "monitoring software compatible" prompt and restart judgment are changed to only be meaningful when a GPU is selected. Add "interface drawing" to the grouping description.
3. bridging:`setPreference` accept `uiRenderer`;Add constant attribute `softwareUiActive`. New copywriting supplements Traditional Chinese/English/Japanese translation.
4. The video rendering, drawing details of the software interface, OBS compatible effects, 33ms/250ms refresh and GPU priority remain unchanged.

## verify

- UI contract testing adds new startup selection combinations: Default, GPU, GPU + monitoring software detected (auto/off), GPU + compatible restart, OBS, forced RHI.
- Build `veyra_qml_ui` and related tests, running UI contracts, Repair contracts, translations, QtQuick, and `scripts/i18n/extract.py --check`. 
- Start the private configuration on the real machine (confirm that there are no other Veyra processes) and see the actual renderer in the log:
  - New configuration → software;
  - Select GPU in settings and restart → D3D12;
  - GPU + `--overlay-compat-restart` → Software (compatible);
  - Select the software again and restart → Software.
  - Also take screenshots of the two states of the "Compatibility" group on the settings page.

product:`E:/项目/Veyra/{tests,logs,tmp,reports,archives}/claude-software-ui-default-20261026`. 
