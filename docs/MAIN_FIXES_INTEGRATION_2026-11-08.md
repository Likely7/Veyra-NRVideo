# 2026-11-08 Local main repair and integration

This round merges current fixes as requested by users. main baseline `0079ed9`, the acceptance combination code is `77d6c09`. The anti-flicker scheme is suspended.

| source | Incorporate content |
|---|---|
| `claude/volume-dual-sr-20261108`, `84e2cb5` | Automatically save and restore volume, DLSS SR/FSR/RTX video super resolution can be mixed and executed twice super resolution |
| `claude/record-hdr-dlaa-20261108`, `8123c82` | Recording shortcut key duplication prevention and trigger logging, HDR wide color gamut recovery, DLAA and 11 review repairs. This commit contains volume and double super resolution branches |
| `claude/nr-reuse-20261107`, `a375afa` | The original 39 working tree files are submitted according to their contents when they were taken over. Contains NR multiplexing, color temperature correction, submission frame rate and 1% low, NR interface and icons turned off by default |

Old branches are checked by Git ancestry and previous integration records. Incorporated cache, HIP self-test, full screen progress bar and RTX SR without replay. The historical dirty tree remains intact, and the Lecram and AverMedia diagnostic archives remain independent. Users authorize local main integration, and GitHub still uses the original release version.

## combinatorial conflict

- `docs/WORKLOG.md` Preserve the common baseline and append to both sides.
- `EnhanceGraph.cpp` Memory estimates total NR multiplexing, DLAA, and HDR recovery. DLAA reads the optical flow of adjacent frames and completes the source size stage first, and NR can rewrite the cross-frame motion for its own historical reasoning. DLAA uses a dedicated adaptation texture when new dimensions are required.

## acceptance

- Reuse `E:/项目/Veyra/build/claude-screen-recording-20261022`,Label `2.1.3-main-fixes-test`, 16 target build in 147.7 seconds. receipt `E:/项目/Veyra/logs/codex-main-fixes-20261108/build-20261108-214335/receipt.json`. 
- `verify.py` Among the 25 checks, QtQuick exited abnormally for the first time `0xC0000409`, the event record points to Qt6Core in the test directory. Rerun the same executable with fixed Qt SDK, independent data directory and logs, 175/0/0. The first log is retained, the reason is unconfirmed.
- NR mux unit and GPU, color temperature meter, render timing, presets and settings, translation, settings transactions passed. AMD emulation link 128/0, D3D12 error 0, synthetic contract applies.
- DLAA 1440p optical flow adaptation, dual instance, HDR, DLSS SR/FSR HDR and 5 groups of HDR dual super resolution passed. The real program turns on 4K super resolution, DLAA and NR on a 1440p source, multiplexing 1 frame every 2 frames, all three are effective at the same time, and there is no engine ERROR. Volume 29% Reboot recovery.
- Actual 4K hybrid export of FSR→DLSS SR complete output 60 frames with frame by frame adjacent alignment comparison misalignment of 0.
- The shared test run directory is still `E:/项目/Veyra/tests/codex-claude-merge-20261106/app`. 88 interface files are consistent, 101 running DLL hashes are maintained. Reuse the existing build and run directories, and only add targeted test evidence and private test configurations.

Test entrance `E:/项目/Veyra/tests/codex-main-fixes-20261108/Start main combination test.cmd`,independent `manual-profile`. final receipt `E:/项目/Veyra/reports/codex-main-fixes-20261108/FINAL.json`. The real enhanced acceptance is for RTX 5070, and the root causes of field recording false triggers and the conclusions of AMD's actual card are inherited from the corresponding repair records.
