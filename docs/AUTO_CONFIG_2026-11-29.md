# One-click adaptation and automatic configuration (2026-11-29, Claude)

- Branch:`claude/auto-config-20261129`,exist `claude/223-stabilize-20261129` Above (including all stabilization fixes). Work tree and build inheritance `worktrees/claude-223-stabilize-20261129`, `build/claude-223-stabilize-20261129`. 
- Basis: User needs (Antigravity talk cc392ac8, 11-29 09:59 UTC) and its solutions `veyra_auto_tune_blueprint.md`; User added: The capture card market has four specifications, giving priority to 60-frame capture and then deduplicating it to 30.
- Not merged with main, not pushed, not released.

## Adjustments to the Antigravity scheme

| Original plan | Current practice | reason |
|---|---|---|
| Select the format directly according to the plan slot | First, it is divided into four levels according to the **non-compressed** format actually supported by the card: entry-level 1080p60/2K30 (MS2131 type), 5G 4K30/2K60 (ITE/Realtek), 10G 4K60, flagship 4K60 full format (PCIe/20G FPGA) | The market classification given by users; the selection of solutions and the instructions given to users are all based on this classification |
| Low latency scheme color setting SDR · 709 | The SDR scheme is always "Auto", and the color range is also returned to Auto | The 8-bit format is automatically 709; "automatic" will not be misled by the metadata of a certain card, and will also clear the PQ / range coverage previously saved by device. |
| Only give 30 frames when the screen resolution does not have 60 frames | 60 frames is only available at lower resolutions, giving both "low latency (lower 60 frames)" and "native resolution (30 frames)"; 60 frames is recommended | User: 5G card equipped with 4K screen gives 2K60 low latency, you can also choose 4K30 |
| To remove duplicates, select it on the first screen of professional mode. | On the capture page, ask about the game frame rate: stable 30 → fixed 60 → 30, frames will drop → intelligent compatibility, 60 → off, uncertain → automatic recognition; applied together with format and color | User: 60 frame capture and then deduplication to 30 for lower latency; separation of formatting and deduplication makes it easy to leak |
| HDR scheme is hidden when HDR is not turned on in the system | Gray out and indicate where to open it in Windows | Users know that this option exists and how to open it |
| List all devices when using multiple cards | Only list real capture cards (virtual cameras do not have kernel DevicePath); if there is only one card, select it directly | Three of the four video devices on this machine are virtual cameras. |
| For automatic configuration, individual cost probes are first made and 6-9 sets are pruned according to the formula. | Directly according to the order of frame generation strength, up to 6 sets have been measured, and the multiple does not exceed "screen refresh rate ÷ content frame rate"; continuous downshifting for 3 s will end early. | The probe plus formula itself takes tens of seconds and cannot be estimated accurately; direct measurement is more reliable and the total duration is similar. |
| NR automatically paired with 1080p/1440p/performance tier by the engine | The checked NR / super resolution will be tested together with the user’s current settings. | The NR layer that has been adjusted by the user will not be overwritten; the matching NR specifications will be left for later |
| Lock GPU priority is high during testing | No need to deal with it separately | After stabilization, "automatic" is high, and manual is protected by engine overload in real time. |
| Collapse into corner mini progress bar | The dialog box remains (the video is still visible next to the dialog box), displays real-time frame rate, graphics card usage, and can skip the current set or stop | Make sure the process is reliable first; do the mini bar later |

## One-click adaptation (capture card dialog box)

Entrance: "One-click adaptation" at the top of the capture card dialog box (next to "How to choose the capture format?").

1. If there are multiple real capture cards, select one first; if there is one, select it directly; if there is no real capture card, you will be prompted.
2. Display: capture card name, current screen (physical resolution · refresh rate · Windows HDR switch), recognized gear.
3. Select the game frame rate (determine the deduplication method).
4. Solution card (recommended number one): low latency, HDR picture, native resolution, SDR high specification, high refresh rate, low load, only compression format; each card states the format, delay file, deduplication method and one sentence explanation. "Apply" once to write the format, color (the range returns to automatic), and deduplication; then click "Connect and Start".

The planning logic is `include/veyra/source/CaptureAutoAdapt.h`(Pure function, does not touch the device), single test `tests/unit/CaptureAutoAdaptTests.cpp`(47 items: Quad-level card + MJPEG card only + Interlaced/unsupported formats + De-remapping + Screen binning).

## Automatic configuration ("Automatic configuration" in the top bar of professional mode)

1. Prerequisite: There is a picture playing (capture card, stream, screen capture or video file).
2. Select: game frame rate (not required for video files), whether to use NR/RTX video HDR (displayed gray when the system does not turn on HDR)/AI super resolution/anti-aliasing (not recommended for host games), test duration (8/15/30 seconds per set).
3. Start by saving the current settings as a preset "Setting time before auto-configuration", then apply each set in sequence, wait 3.5 s for stabilization and then sample: average frame rate (for target = content frame rate × multiple), 1% low, expired frames, downshift/skip, dropped source frames, graphics card usage. The count is accumulated based on two adjacent samples, and it will not become a negative number after jump or loop clearing; XeSS is calculated based on the frames presented by the SDK itself, and 1% low is recorded as "-".
4. When finished (or stopped, the dialog box is closed, the screen is stopped) the original settings are restored and the backup preset is deleted. Results: low load (<55%), medium load (<80%), high load (<92%), overload (downshift, expiration ≥2% or frame rate less than 90% of the target), and then select the recommendation (the load does not exceed the first set in the strongest passing scheme of frame generation), the highest frame rate, the most economical graphics card; each set can be "applied" or "save as default".

## verify

- The build passed; single test: capture adaptation 47/0, ui_contract, ui_i18n 0 failed; 3991 vocabulary entries, 0 missing (102 new entries, 10 languages).
- Qt Quick: 307 passed, 2 failed (BeautyListDelete, also failed on the original 2.2.3 build, see the stabilization instructions supplement), 1 skipped.
- Real program (private running directory, injected driver, native HWS PCIe capture card + 2560×1440 320 Hz HDR screen):
  - One-click adaptation: only real cards are listed and automatically selected (3 virtual cameras out of 4 video devices); recognized as flagship; the solution is 2K60 NV12 (recommended, fixed 60→30), 2K60 P010 (auto HDR · PQ), 2K60 RGB32, 2K120 NV12 (automatic recognition); after application, the format, color, and deduplication are all correct.
  - Automatic configuration (4K30 video files, fast mode): 6 sets all measured in about 90 s; VFG high 2X 59.6/59.7 fps, graphics card 61% → recommended; VFG mixed 4X 119/119.5, 85% → high load; VFG medium 4X 119.4, 44% → highest frame rate; XeSS 2X 59.2, 17% → The most economical graphics card; after the end, the settings are the same as before the test, the backup presets have been deleted; the recommended solution takes effect.

## Not done / left for later

- There is no automatic configuration run on the real capture card connected to the game signal (the local card has no signal, so a video file is used instead); the frame rate judgment related to deduplication only checks the mapping, not the real 30-frame game.
- Automatic matching of NR specifications (1080p / 1440p / performance tier), RTX video super resolution gear matching, exported test reports, corner mini bars during testing.
- Candidates on AMD/Intel graphics cards (FSR 4/FSR 3.1/AMD FRC) are listed by availability only and not tested.
