# DLSS performance mode / dual-card computing / full-screen Home panel 2026-10-14 (Claude)

branch `claude/fg-gpu-home-20261014`,based on `e550f96`(above latency-min). The product is in
`E:/项目/Veyra/{build,tests,logs,tmp}/claude-fg-gpu-home-20261014`. 
Only plan for transparent transmission: [PC_GAME_PASSTHROUGH_PLAN_2026-10-14.md](../plans/PC_GAME_PASSTHROUGH_PLAN_2026-10-14.md). 

## 1. DLSS frame generation performance mode

- **Mechanism:** NVIDIA App 11.0.9's "DLSS Frame Generation Performance Mode (Beta)" will deliver DLSS-G 310.9.16 via OTA
   (`nvapp_override` Model). The schema itself is created with parameters `DLSSG.LiteCandidateBlendingEnabled=1` Open,
  Frame by frame settings are invalid. Search by string, only the DLL of 310.9.16 has this parameter name; 310.9.1, 310.7 and driver
  There is no built-in version.
- **Runtime library:** The user selects "Package into runtime library". 310.9.16 put `runtime/experimental/dlssg-lite/nvngx_dlssg.dll`, 
  Identity: 310.9.16.0, 7,506,544 bytes, SHA256 `CADEE1AA…1BEA72`, NVIDIA signature is valid.
  When the switch is turned on, the function path of NGX first looks for this directory and then `runtime/experimental`. 
  Keys for the NGX core cache are added to this directory, and toggling will rebuild the core.
- **scope:**
  - Only used for RTX 50. The 40/30 multi-frame unlock patch only recognizes 310.9.1, and prompts "Currently only supports the RTX 50 series" on these two generations of cards.
  - Off by default; export still uses standard mode.
  - When the software package does not include this runtime library, the switch turns gray and the reason is explained.
- **Interface:** When the "frame generation mode" of the frame generation card is DLSS, the "DLSS Performance Mode" switch appears, both on the list page and the node page.
  Preference key `dlssgPerformance`. 
- **Actual measurement** (RTX 5070, T911 2K60 NV12 + NR, steady-state median):

  | magnification | frame generation GPU P95 | expired frame | present → on-screen P95 | callback → present P95 |
  |---|---|---|---|---|
  | 6X Standard → Performance Mode | 8.1 → 3.3 ms | 7.7 → 1.0 times/second | 9.59 → 7.45 ms | 31.5 → 26.8 ms |
  | 4X Standard → Performance Mode | 5.6 → 2.8 ms | — | 7.01 → 6.36 ms | — |

## 2. Dual card: use this graphics card for computing at the same time

- **Settings:** Settings → Performance, add "Also use this graphics card for computing" under "GPU Usage Monitoring" (preference key `computeOnMonitorGpu`). 
  When a specific graphics card is selected above, enhancement, frame generation and export are all run on this card; when "Auto" is selected, the card with the strongest performance is still used.
- **accomplish:**
  - `gfx::setPreferredAdapterLuid` Write environment variables `VEYRA_COMPUTE_ADAPTER_LUID`, the exported child process will inherit it.
  - `D3D12DeviceContext` Use this card first, return to the default order if it cannot be found, and write a log.
  - If the preheated device is not on this card, the rebuild will be discarded.
  - The interface determines whether the effect is available (`effectGpu`, VFG judgment), the same card is used.
- **Boot Sequence Fix:** The computing card is determined before sampling capabilities and restoring the last link. In the previous sequence, the AMD computing card still displayed
  DLSS frame generation and NVOF optical flow.
- **Switching during operation:** Migrate settings according to the rules at restart:
  - DLSS is changed to the available frame generation method;
  - NVOF changed to FidelityFX optical flow;
  - The effect that the new card cannot run is turned off, and the parameters are retained;
  - The migration results are saved.
- **Actual measurement:**
  - AMD Core Graphics Computing: Adapter `used=yes`, 60 times/second present, no errors; frame generation automatically for FSR 3.1 2X + AMD FidelityFX optical flow.
  - Switch DLSS 4X to AMD during operation: change to FSR 2X on the spot, 120 times/second present, no errors.
  - Switch back to "Off": Keep FSR and don't automatically change back to DLSS.

## 3. Full screen Home adjustment panel

- **Minimalist full screen:** Press Home, the professional page switches to the current page under the full screen screen (no animation is played), and the adjustment panel is displayed;
  Press Home or Esc again to exit full screen and return to minimalism.
- **Node Mode**(`veyra.nodeMode===1`): Call out the canvas in the lower half of the node page as the panel at the bottom of the screen
  (Height max(260, 42%)), dug out from the native video window, with a prompt "Home Close" in the upper right corner.
- **Actual measurement** (PostMessage sent to Home, PrintWindow screenshot):
  - Minimalism → List panel → Return to minimalism;
  - Node → Bottom Canvas → Esc exits full screen and returns to minimalism;
  - Page log `leaving=` Empty means there is no animation flickering.
  - When the panel is open and the user changes the page (such as switching between minimalist/professional), the panel ends on that page and will not jump back to the original page; it can be opened by pressing Home once next time.

## 4. Return

- repair 259/0; UI contract passed; realtime preview 0 failed.
- Rhythm Test: Playback 6X VSync, Lifecycle, Screen XeSS, Screen DLSS 4X all passed.

## 5. Not done/waiting for users

- The RTX 40/30 real card has not been tested (the performance mode is not enabled in these two generations).
- Real dual independent graphics have not been tested (this machine only has RTX 5070 + AMD core graphics).
- Transparent transmission is waiting for a decision according to the plan.


## 6. Round 2 (User: "Add a switch in the capture...take care of what you didn't notice, and take a look at the VFG")

- **Game Mode (Penetration)**: Implemented, see [PC_GAME_MODE_2026-10-14.md](PC_GAME_MODE_2026-10-14.md). 
  Monitor capture is corrected in two ways at the same time: the yellow border is removed; the control bar is no longer captured into the screen.
- **Dual-SIM switchback restores frame generation settings**: DLSS 4X which was replaced by FSR 2X on AMD, is restored to DLSS 4X after switching back.
  - Remember only in list mode, preference key `computeFgMemory`, it will be cleared after one use.
  - Actual measurement `switch-back-151042`. 
- **Dual SIM Code Review**:
  - VFG selects the CUDA device according to the D3D12 adapter LUID; NVOF, NGX, and NVENC all use the same D3D12 device.
  - Only the default values for the new configuration (NR runtime library, FSR super resolution default values) are still selected according to the card with the strongest performance, and the rest follow the computing card.
- **310.9.16 Release preparation**: After verifying the identity, copy to `E:/项目/Veyra/releases/runtime-staging/dlssg-lite-310.9.16/`, 
  attached `runtime-lock-row.json`. 
  - The packaging method of 2.0.x is "version runtime lock + previous version package as runtime source". Just add this line next time you install the NVIDIA package.
  - main warehouse `runtime_local` Not moving: among them `nvidia/nvngx_dlssg.dll` is 310.7,`package-portable.ps1`
    It is not the packaging path of 2.0.x.
- **VFG**: No new version from NVIDIA.
  - PyPI and pypi.nvidia.com `nvidia-vfx` The latest is 0.2.0.0 (2026-09-30); VFX SDK Samples latest v1.3.0.1,
    Same as current integrated version.
  - There is no OTA for VFG in the NGX model directory.
  - Official documentation: every time `NvVFX_Run` Generate one frame, only batch 1 is supported; there are only three levels of Low / Medium / High, and no performance parameters.
  - Actual measured time consumption of each GPU (RTX 5070, CUDA event):
    - 4K: Low 1.10 ms, Medium 3.2 ms, High 17.3–17.5 ms; 
    - 1080p: Medium 2.9 ms, High 15.1–15.4 ms. 
  - High is about 5 times that of Medium and almost does not change with resolution. The overhead is in the model itself. Deep digging on 10-11 has confirmed that subframes are not reused,
    The calling method is not wasteful, and the benefits of multiple instances are small.
  - Conclusion: There is no way to go faster on the Veyra Sidebar High itself. Optional practices:
    - Use the existing "High + Medium / High + Low" mixed settings;
    - High 2X for 60fps sources already fills up the graphics card, so 30fps sources are suitable;
    - Waiting for NVIDIA’s new SDK (approximately one version every 2–6 months in the past year).

Regression: repair 259/0, UI contract, realtime preview 0 failed; cadence 4 passed;`veyra_screen_capture_tests`
5 RGB color checks failed, as did the vanilla code (native HDR desktop), see game mode log.
