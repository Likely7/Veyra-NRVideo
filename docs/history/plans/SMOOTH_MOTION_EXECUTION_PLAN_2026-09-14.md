# Switch execution plan within Smooth Motion software

Latest status: Users reported that the native Smooth Motion is effective and stable, and then the regular version solution was clearly simplified to "only provide opening instructions, no driver management, and no overlay restrictions." For the current implementation, see [Normal Version Description Record](../reports/SMOOTH_MOTION_HELP_2026-09-14.md). The following is a historical design that has been superseded by new decisions that no longer enforce enforced mutual exclusion, DRS write configuration, or dedicated switch entries.

## 1. Goal and technical judgment

Professional mode "frame generation mode" adds "Smooth Motion·Drive Experiment". Users can initiate configuration from Veyra, and the algorithm is executed by the installed NVIDIA driver, which does not require users to manually move the DLL. The first goal is to stabilize 2X preview, without committing to 3X/4X, export frame generation, or lower latency than existing FG.

Recommended route: **Manage Veyra exclusive driver configuration + reuse the current D3D12 rendering path**. No public Smooth Motion texture input/generated frame output SDK was found; the DRS interface management configuration of NVAPI is not equivalent to providing an algorithm calling interface. Successful setting alone does not count as successful frame generation.

Official description: Smooth Motion generates a frame between adjacent rendered frames. It is opened through the NVIDIA App for compatible DX11/DX12/Vulkan programs and supports the RTX40/50 series. Veyra is currently Windows x64/D3D12, CreateSwapChainForHwnd, default FLIP_DISCARD, has an experimental basis, but is not verified for compatibility. [NVIDIA Function Description](https://www.nvidia.com/en-us/geforce/news/nvidia-app-global-dlss-overrides-rtx-40-series-smooth-motion/), [Enable instructions](https://nvidia.custhelp.com/app/answers/detail/a_id/5621). 

Existing DLSS/XeSS also belongs to AI frame generation. The significance of the new solution is that the comparison driver is responsible for the effects and scheduling of frame generation, not to upgrade existing non-AI algorithms to AI.

## 2. Links and mutual exclusion

```text
video/capture card/PS5
  → Decoding and color conversion
  → NR, SR (follow the order of normal/low latency mode)
  → Veyra submits D3D12 scenes according to the real source frame time
  → NVIDIA drives Smooth Motion to calculate intermediate frames and arrange display
  → Monitor
```

- NR and SR are retained; the optical flow required by the existing NR is retained, and the guidance of NR is not turned off by closing the internal FG.
- Smooth Motion is mutually exclusive with internal DLSS FG and XeSS FG. The internal graph does not create FG feature, XeSS presenter, or generate frame queue; the user's previous internal FG selection is restored when exiting experimental mode.
- Strictly distinguish between "source frame/internal processing target" and "driving desired display magnification". For example, when inputting at 30fps, Veyra still submits 30 original frames, without stuffing the 60fps target, false 60fps PTS or duplicate frames into the real-time scheduler to avoid erroneous overload/frame skipping.
- Native 60fps input can explore 120fps display; capture 60Hz can reuse existing 60 to 30 settings when hosting 30fps games, otherwise repeated frames will affect frame interpolation opportunities. Whether it is improved or not is determined by actual testing.
- After the driver processing is submitted to Veyra, Veyra cannot obtain these frames through the existing generated texture interface. Screenshots/exports still follow the current software path and do not claim to include Smooth Motion results.

## 3. Development sequence and nodes

### A: First verify that the driver really takes over Veyra

1. Create the codex/smooth-motion-experiment branch and checkpoint from the commit that has completed the capture fix, keeping the current portable version comparison.
2. Record GPU, driver, Windows/HAGS/VRR/HDR status, screen refresh rate, Veyra EXE real path and original program configuration. HAGS/VRR is not regarded as an unverified hard requirement, nor does it automatically change the system switch.
3. First use NVIDIA App or do a close/on comparison only for Veyra's DRS configuration, **do not copy, replace, or load the privately specified NvPresent64.dll**.
4. The first group uses a local fixed 30fps, no NR/SR/FG, SDR, 120Hz or higher refresh rate screen; first verify the real frame interpolation, then add NR/SR, and finally verify capture and PS5.
5. The initial detection includes the default window and full-screen video; if it fails, check the driver configuration, actual rendering frequency, swap chain, and window/DWM path. Only if the evidence shows that it is really needed, the existing live broadcast compatible swap chain should be tried; do not directly replace the global display architecture.

Completion threshold: The program runs stably and there is evidence of actual frame interpolation of the driver. The presence of DLL, DRS read ON or frame rate multiplied by two cannot be used as evidence. If the driver does not take over Veyra, the failure path is recorded, and a user option that pretends to be available is not added at this stage.

### B: Packager configuration management

It is recommended to add`include/veyra/runtime/SmoothMotionProfile.h`, `src/runtime/SmoothMotionProfile.cpp`and unit testing. NVAPI development files are still placed in the ignored local dependency directory, and the system NVAPI is loaded from a restricted absolute path; the SDK header files or driver DLL are not submitted to Git/release.

Public DRS call route: NvAPI_Initialize → DRS_CreateSession → DRS_LoadSettings → FindApplicationByName/Find or create an independent profile → GetSetting/SetSetting → SaveSettings → New session re-Load/Get verification → DestroySession. Rollback uses save the original value or DeleteProfileSetting to restore the original unset state. [NVIDIA exposes NVAPI header files](https://github.com/NVIDIA/nvapi/blob/main/nvapi.h). 

The community settings definition is taken from [Profile Inspector CustomSettingNames.xml](https://github.com/Orbmu2k/nvidiaProfileInspector/blob/2f50c388b3a4d661cade66b32746bec096d1eee1/nvidiaProfileInspector/CustomSettingNames.xml), the master submission for this round of verification is 2f50c388b3a4d661cade66b32746bec096d1eee1:

| Field | ID | use |
| --- | --- | --- |
| Smooth Motion Enable | 0xB0D384C0 | Program level switch 0/1 |
| Enabled APIs | 0xB0CC0875 | DX12 bit; does not exist, usually allows all, do not blindly write new API values |
| Debug Bars | 0xB01B8B02 | Only development verification generates frame identification and ends recovery. |
| Debug Log Level | 0xB053C379 | Isolate diagnosis only, end recovery |

These setup IDs come from community data and are not considered official stable SDK contracts. When implementing, re-verify current driver support and enumeration values; do not copy all flip rhythm, frame rate limits and delay options in the warehouse.

Configuration management must implement:

- It only works on Veyra and does not touch the global profile or OBS, editing software, or games. Check the actual behavior of DRS matching by EXE name/path; do not assume that the API accepts full paths and must isolate by full paths. If the existing profile is associated with other applications, the conflict will be reported explicitly and the shared profile will not be changed silently.
- Before the first write, the original state is atomically saved: profile/app identification, whether the setting exists, inheritance source, original value, planned write value and transaction phase. Directory where user data is stored, not the source or portable default configuration.
- Re-read and confirm after SaveSettings is successful; rollback if failed and do not modify the "Applied" status.
- Distinguish between "originally not set" and "originally explicitly closed" when restoring. Automatically restore only when the current value is still equal to the value we last wrote to avoid overwriting the user's subsequent modifications in the NVIDIA App.
- Multi-instance mutual exclusion, handles unfinished transactions after EXE path change/upgrade, driver update, and application abnormal exit. Conflicts cannot be resolved by starting an unconditional rewrite every time.
- First try with normal permissions; if a permission error is actually returned, provide clear restricted configuration operations/user-set paths to prevent the player from running as a long-term administrator.

Completion threshold: new/existing profile, not set/closed/on, external modification, save failure, permission failure, crash recovery, dual instance testing; mock only proves configuration transactions, not GPU frame generation.

### C: Software options and restart status

involving`include/veyra/engine/EnhancementSettings.h`, `apps/veyra/SettingsWindow.cpp`and set serialization,`EngineController.cpp`, `VideoPresenter.cpp`, `PresentSink.cpp`, search and locate based on actual symbols, without continuing to pile logic into AppShell.

"Frame generation methods" side by side: DLSS frame generation / XeSS frame generation / Smooth Motion · Drive experiment. The default setting is to maintain the original settings. After selecting Smooth Motion, the 2X target is displayed, the 3X/4X is hidden, and the internal FG resources are turned off.

Switch to restart on demand ** Entire Veyra process ** As a first version of the contract: the driver may decide whether to take over when the device is created/process is started. Merely rebuilding the graph or swapchain cannot claim immediate effect without verification. Do not automatically interrupt the capture or PS5 you are watching; the button clearly prompts "Configured, will take effect next time you start", allowing users to actively "save and restart". The resume playback portal does not save/leak the PS5 key and does not automatically impersonate the user to re-pair.

The status at least distinguishes:

1. Not supported/read failed.
2. The request is open and is being written.
3. The configuration has been written and is waiting to be restarted.
4. The driver configuration has been enabled, but the actual effect has not been confirmed.
5. The current session has credible evidence to confirm that it takes effect (displayed only after reliable detection is achieved).
6. Configuration failed/external modification detected.

Exiting Smooth Motion and changing back to the internal FG must also be handled according to the restart rules: the same session cannot immediately superimpose two FGs just because the UI option is switched back. The request settings saved by the GUI and the actual running settings of the current process are displayed separately.

The floating description suggested: "Let the graphics card driver add a frame at the end, and NR and super resolution will work as usual. The switch may need to be restarted; if it is turned on with other frame generations, it is easy for everyone to grab the steering wheel."

### D: Statistics, audio, screenshots and live broadcast

The main panel "Processing Output" continues to display the actual data processed/submitted by Veyra. When the driver generates frames without a reliable counting interface, "Driver Display Frame Rate: Temporarily Unmeasurable" is displayed and cannot be filled in at 2 times the theoretical value; existing optical flow/NR/SR GPU timing continues to be valid, and the internal FG consumes time and displays "Driver Processing, Temporarily Unmeasurable". "Total enhancement processing time" indicates that the driver Smooth Motion is not included, and leaving 0 blank pretends to be free processing.

The existing sound compensation only follows the software measurable time and does not repeatedly superimpose the existing software delay. The driver's additional delay cannot be reliably obtained initially, the 1/source FPS compensation is not automatically applied, and the driver is not chased to indicate that it is expected to pause the audio frame by frame. First measure the actual audio/video difference; if the user can reproduce the deviation stably, then reuse the existing manual offset function for calibration. Boundaries for automatic synchronization that do not include unknown driver delays must be stated.

Screenshots still save the original frames that Veyra has processed; exports still use the existing controllable frame generation backend. The Smooth Motion preview option cannot secretly change the export algorithm or output frame rate.

OBS/WGC, game capture, and monitor-seen frames may be in different stages of capture, and recordings containing driving in-between frames cannot be pre-committed. Check the actual independent frames, screen output and audio/video synchronization recorded by WGC respectively; if it is only valid for local viewing, clearly mark it, and there will be 2X inferring that the live broadcast does not look smooth on the screen.

## 4. Verification matrix and stopping conditions

All automatic/manual short tests are less than or equal to 300 seconds. GPU tests are not performed when users are editing. Fixed the same input, enhancement parameters, display refresh rate and observation interval, compared to off / existing DLSS2X / XeSS2X / Smooth Motion, not superimposed at the same time.

| project | evidence needed |
| --- | --- |
| basic frame interpolation | 30→60, 60→120 scenarios, drive debug bars/reliable counting and external display observation to check each other; if the logo disappears, it will automatically determine that it has not taken effect. |
| Follow NR/SR | NR/SR timing, actual processing FPS, GPU load, generated frame artifacts, and additional display latency are recorded separately |
| stability | Daily/professional, full screen, drag/resize, pause/seek, source cut, disconnection/reconnection without old frame playback or deadlock |
| overload | The 30fps source can only handle 15–25fps with constant audio, bounded queue, no false reporting of 60fps, and no overlay of internal frame generation. |
| SDR/HDR | SDR passes first; native HDR and HDR conversion to SDR are tested separately. Untested combinations are not open or clearly unavailable. |
| Recoverable | Turn on→Restart→Close→Restart, the driver configuration is restored, and normal DLSS/XeSS takes effect again. |
| software capture | Can OBS WGC/Recording get generated frame independent recording; BitBlt legacy limitation not attributed to Smooth Motion |
| hardware | First test of native RTX5070; RTX40 will be tested separately by users/feedbackers, pass without 5070 and pretend to be 4060 |

Frame interpolation is not proven solely by in-game FPS, Present call times, DLL loading, or increased GPU utilization. External claims of delay improvement require clear measurement caliber; when there is no screen-side measurement, only internal time-consuming and display observations are reported, and internal timing cannot be used for key-to-screen delay.

In the event of long-term old frames, flickering, UI/video swap chain conflicts, and non-rollback configurations, stop opening user options and retain the existing frame generation. Do not introduce external injection frameworks, modify driver DLLs, or globally reset the display configuration in order to "connect". Compatibility failures in other projects in different architectures are only used as risk clues and cannot be directly used as a conclusion for the cost project.

## 5. Delivery and current next steps

Node A real machine feasibility, node B configuration transactions, node C product switching, node D statistics/capture/acceptance create Git archives and update WORKLOG respectively. Only submit your own source code/tests/documents; any NVAPI SDK, driver DLL, test media, and running configuration will not enter the source code Git. If you refer to/reuse a third-party implementation, first check the license and add THIRD_PARTY_NOTICES; this solution currently only references public interfaces and setting definitions.

The only next step at present: **When the user is not editing, use the installed driver to conduct a rollback program-level Smooth Motion feasibility test on Veyra**. Confirm the true frame generation before making the complete switch in the software. This round of new releases has not yet been authorized or performed; this document is not proof of feature completion.
