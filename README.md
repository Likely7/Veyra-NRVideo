# CodyKoInABox's Veyra

An experimental Windows fork of [Veyra](https://github.com/Likely7/Veyra-NRVideo), tuned for lower capture-to-display delay on one machine.

[![Windows build](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/actions/workflows/windows-build.yml/badge.svg)](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/actions/workflows/windows-build.yml)
[![License: GPL-3.0](https://img.shields.io/badge/License-GPL--3.0-blue.svg)](LICENSE)

**Docs:** [codykoinabox.github.io/Veyra-CodyKoInABox](https://codykoinabox.github.io/Veyra-CodyKoInABox/)

### This is a custom fork. Not the official Veyra project.  

### **Do not download this version unless you know what you are doing.**

----------

It is recklessly optmized and extremely experimental, **can cause serious damage to your physical hardware**.

This fork is tailored to my specific hardware, may not work well in other setups


-----
-----

## Measured against original Veyra

On the documented PC, a PlayStation 5 playing GTA 6 through a Razer Ripsaw (2016) at 1080p60, this fork was measured against original Veyra 2.2.4 with the same preset. Values are medians (p50) from one 60-second run each on 6–7 December 2026, using Settings → **Compare with original** (PresentMon and nvidia-smi).

| Metric | Original 2.2.4 | This fork | Change |
| --- | ---: | ---: | --- |
| Frame interval | 16.80 ms | 16.80 ms | Same 60 fps (worst frame 33.1 vs 18.6 ms) |
| Present to displayed (PresentMon estimate) | 3.04 ms | 0.42 ms | About 7× lower (p95 5.25 vs 0.51 ms) |
| GPU load | 29% | 24% | −5 points (−17%) |
| GPU power | 52.3 W | 45.3 W | −7.0 W (−13%) |
| GPU temperature | 44 °C | 42 °C | −2 °C |
| Process CPU (of one core) | 19.4% | 14.8% | −4.6 points (−24%) |
| RAM (working set) | 1428 MiB | 927 MiB | −501 MiB (−35%) |
| Video memory | 2401 MiB | 3320 MiB | +919 MiB (worse) |
| Present mode | Hardware Composed: Independent Flip | Hardware: Independent Flip | Direct flip, no composition step |

This is one machine and one run each. The display time is PresentMon's estimate, not a camera or photodetector reading, and GPU figures cover the whole card. To run the same comparison yourself, see [Compare with original Veyra](#compare-with-original-veyra).

## What it is

This repository is a single-user fork of [Veyra](https://github.com/Likely7/Veyra-NRVideo), merged up through **Veyra 2.2.5**. It is a Windows x64 C++ / Qt Quick player that captures live video (for example a PlayStation 5 through a capture card) and enhances it in real time with Direct3D 12 — notably VFG frame generation, standard RTX Video Super Resolution (tiers 1–4), and color adjustments.

It is **not** an official Veyra release. This fork has no GitHub Releases of its own. Official Veyra builds come only from [`Likely7/Veyra-NRVideo` Releases](https://github.com/Likely7/Veyra-NRVideo/releases).

The work here favors lowest delay first, then CPU/GPU headroom. It is written around one documented setup; other machines are out of scope.

## What this fork changes

Relative to original Veyra 2.2.5, `main` keeps a narrower live-capture path and a set of latency-oriented changes. The items below are already merged.

**A narrower product.** Audio playback and capture, recording, export, the virtual camera, subtitles, speech recognition, OCR, file playback, image export, the Linux OBS filter, DeckLink, Magewell, and streaming sources were removed. CMake also forces PS5 Remote Play, Moonlight, and Xbox support off. Frame generation is VFG only; super resolution is standard VSR tiers 1–4. The CodyKoInABox UI is English-only.

**Lower delay on the live path.** Capture uses a lower buffer floor when the frame size is known, skips the pacing hold unless VSync is explicit, holds the mailbox until the queued frame is presented, reuses decode packets, and drops an extra copy under the capture lock. Presentation avoids per-frame heap jobs, cuts extra live-path copies, can skip an SDR VSR round-trip before VFG, skips unused guidance textures, shortens the wait after a generated frame, orders direct-capture reuse on the GPU queue, and can read the next capture frame while VFG GPU work is still running.

**Scheduling and a hardware seed.** Live threads are budgeted for an 8-core machine (the documented i9-9900K). The VFG worker uses MMCSS Playback. A fresh session on an RTX 4060 Ti 8 GB seeds a 1440p SR target, tearing present, and an ultra-low capture profile. Settings includes a performance panel that shows counters the player already records. The UI poll moves the player snapshot instead of copying it twice per tick.

**Compare and measure.** Settings includes **Compare with original**. A measurement harness can also compare this build with an official install from the command line.

Those changes landed in merged pull requests [#8](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/8)–[#24](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/24), [#26](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/26), [#27](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/27), [#29](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/29)–[#32](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/32), [#34](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/34)–[#43](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/43), and [#45](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/45)–[#47](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/47) (there is no #25 or #28). Further capture-path and Release codegen work is in an open stack, [#49](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/49)–[#55](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/55), and is not in `main` until those pull requests merge.

## Requirements

Documented target machine:

- Source: PlayStation 5, 1080p60, into a Razer Ripsaw (2016). Headphones stay on the PS5. This fork does not use PC audio.
- PC: Windows 10, Intel Core i9-9900K (8 cores, 16 threads), 32 GB DDR4-2400, NVIDIA GeForce RTX 4060 Ti 8 GB
- Display: ASUS VG27AQ5A, 2560×1440, 200 Hz, variable refresh

To build from source:

- Windows x64 (the player is Windows-only; CMake accepts MSVC only)
- Visual Studio 2022 with the MSVC x64 toolset
- CMake 3.24 or later, and Ninja
- Qt 6.8 (CI uses 6.8.3)
- FFmpeg via the pinned vcpkg baseline in `vcpkg.json`

The [Windows build workflow](.github/workflows/windows-build.yml) also stages pinned SDK headers with `scripts/ci/fetch-sdks.ps1` and, for a full player build, libdovi and CUDA driver headers. Use that workflow for the exact configure flags.

## Build and run

### Easy build (recommended)

One double-click builds a ready-to-run portable folder, the same way CI does. You need Windows 10/11 x64 and an internet connection; nothing else has to be installed first.

1. Get the code: **Code → Download ZIP** on GitHub and unzip it (for example to `C:\Veyra`), or `git clone https://github.com/CodyKoInABox/Veyra-CodyKoInABox.git`.
2. Double-click **`Build-Veyra.cmd`** in that folder. It lists any missing tools (Visual Studio 2022 Build Tools, CMake, Ninja, Python, Rust, Git, OpenSSL), asks once, and installs them with `winget`. Click **Yes** on the Windows permission prompts.
3. Wait. The first run builds FFmpeg and other libraries from source; on CI that alone takes about 25–30 minutes, so plan for roughly an hour. Later runs reuse everything and are much faster.
4. When it says **Veyra is built!**, the folder `out\Veyra-portable\` opens. Double-click `veyra_qml_ui.exe`.

If a step fails, the window says which step, the likely fix, and where the log is (`out\build-veyra-easy.log`). Fix it and double-click again: finished steps are skipped. `Build-Veyra.cmd -Clean` starts over.

DLSS, XeSS and RIFE need proprietary files that this repository cannot ship. To copy them from your official Veyra install, run `Build-Veyra.cmd -OriginalVeyraDir "C:\path\to\Veyra"`. If several versions are installed, the newest one's `runtime` folder is used.

To bring your saved presets and settings from the official Veyra into this build, close both apps and run `Import-Original-Settings.cmd` (or add `-ImportOriginalSettings` to the build command). It copies them to `out\Veyra-portable\runtime_local\user-data-2.0.0`, backs up whatever the fork already had to `out\settings-backup`, and never changes the original. Add `-DryRun` to preview, or `-PresetsOnly` to copy only the saved presets. Settings are kept when you rebuild. A single preset can also be moved by hand: **Manage presets → Export** in the original, then **Import** in this build (`.vpreset` file).

**No build at all:** open [Actions → Windows build](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/actions/workflows/windows-build.yml?query=branch%3Amain), click the newest green run on `main`, and download the **veyra-windows-ci-no-gpu-runtimes** artifact at the bottom of the page. Unzip it and run `veyra_qml_ui.exe`.

### Manual build

This repository does not publish an installer. After the tools above are installed, from the repo root:

```powershell
# Resolves Visual Studio 2022 / vcvars64 and uses the tracked CMake presets.
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Root $PWD -Preset x64-release
```

The same presets can be run by hand from an MSVC x64 developer prompt, with Qt 6.8 on `CMAKE_PREFIX_PATH` and FFmpeg passed as in CI:

```powershell
cmake --preset x64-release
cmake --build --preset x64-release --target veyra_qml_ui
```

Use the `x64-debug` preset for a debug build. Output lands in `out/build/x64-release/` (or `x64-debug`). The player binary is `veyra_qml_ui.exe`.

Start a release build with `Veyra.cmd`, which runs `scripts\start-veyra.ps1` and expects `out\build\x64-release\veyra_qml_ui.exe`.

CI also builds the unit-test targets the player does not compile, then runs `ctest` (excluding a few tests that need a GPU or an audio endpoint). See the Windows build workflow for the target list.

## Usage

This fork is a live capture player, not the full upstream feature set.

1. Build and start with `Veyra.cmd`.
2. Open a capture device (for example the Ripsaw) from the home / capture flow.
3. In Pro mode, enable the effects this fork still ships: VFG, standard VSR, and color adjustments. Start with effects off, confirm the picture, then turn them on one at a time.
4. Settings includes performance diagnostics and **Compare with original**.

A banner in the UI marks this as the experimental CodyKoInABox edition, not an official Veyra release. Navigation is Minimal, Pro mode, and Settings.

## Compare with original Veyra

On the same PC, you can measure this build against an official Veyra install.

**In the app:** Settings → **Compare with original**.

1. Browse to the original install's `veyra_qml_ui.exe`. PresentMon is optional (on `PATH`, next to the program, or via Browse). Without it, only CPU, memory, and GPU load are compared.
2. Open the original, set up the same input, then **Measure**.
3. Close the original, set up the same input in this build, then **Measure this build**.
4. The page shows both sides and the difference (this build minus original). Results go to `Documents\Veyra Compare\<date>_<time>\`.

The page only reads. It starts the original executable and the samplers; it does not close Veyra or change driver, clock, capture, or picture settings. PresentMon display times are Windows estimates, not a camera measurement. `ingress_to_present_return` ends when `Present` returns — it is the software interval in the trace, not screen or HDMI delay.

**From a terminal** (60 seconds per side by default):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\measurement_harness\compare-veyra.ps1 `
  -OriginalExe 'C:\Program Files\Veyra\veyra_qml_ui.exe' -ForkExe 'D:\VeyraFork\veyra_qml_ui.exe'
```

`harness.py compare-hosts --work-dir <session folder>` writes `host-compare.md` from a session produced by either route. Details are in [`tools/measurement_harness`](tools/measurement_harness/README.md).

## Credits

This project is a fork of [Veyra](https://github.com/Likely7/Veyra-NRVideo) by [Likely7](https://github.com/Likely7). Upstream creator and tutorial links: [X · @likely2002](https://x.com/likely2002), [YouTube · @Likely7Ai](https://www.youtube.com/@Likely7Ai), [English tutorial](https://www.youtube.com/watch?v=ZJ42jzNAbik), [Chinese tutorial on Bilibili](https://www.bilibili.com/video/BV1KvsE6bEPw/).

If you want official Veyra, use [that repository](https://github.com/Likely7/Veyra-NRVideo) and its [releases](https://github.com/Likely7/Veyra-NRVideo/releases). Download only from there — a lookalike site has been reported; see [upstream issue #264](https://github.com/Likely7/Veyra-NRVideo/issues/264).

## License

[GNU General Public License v3.0](LICENSE). Third-party notices are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
