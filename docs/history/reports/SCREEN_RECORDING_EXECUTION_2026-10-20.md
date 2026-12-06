# Real-time recording function execution record - 2026-10-20

## 1. Scope

User requirements: record **processed images**, set the **position and bit rate** on the settings page, and add a recording button next to the screenshot button in professional mode
(**Animation + 3-second countdown**), and the **new test version** actual measurement is given.

For plans and trade-offs, see [SCREEN_RECORDING_PLAN_2026-10-20.md](../plans/SCREEN_RECORDING_PLAN_2026-10-20.md). 

## 2. Branching and archiving

- branch `codex/screen-recording-20261020`,starting point `nrvideo/main` `4ae285b`; 
- working tree `E:\项目\Veyra\worktrees\screen-recording-20261020`; 
- Archive Tags `checkpoint/pre-screen-recording-20261020`; 
- submit:`2c80233`(Function),`99bfc43`(First round of compilation error correction),`65fe7ef`(interface layout correction);
- Not merged into main, not pushed, not published, not modified in any Release or tag on GitHub.

## 3. Construction

The build follows the same set of fixed dependencies and CMake options as the 2.1.0 official package
 (`logs/pr64-avermedia-20261019/build-20261019-094942/receipt.json` of `dependencies`), 
script `E:\项目\Veyra\tmp\screen-recording-20261020\build.py`, build directory
`E:\项目\Veyra\build\screen-recording-20261020`, parallel -j2.

**The first round of full build (step 548) failed at 431/548**, three compilation errors and corrections:

| mistake | reason | Correction |
| --- | --- | --- |
| `NvencD3D12Encoder.cpp(36): C2065 "p" not declared` | The drain timeout is written as `p.drainTimeoutMs`,but `drain()` exist `Impl` Internally, members have direct access to | Change to `drainTimeoutMs` |
| `EngineController.cpp(1565): C2065 "RecordingOptions" not declared` | The engine is used `RecordingOptions/RecordingSnapshot`,and `LiveRecorder.h` Here is `RecordingSettings/RecordingStatus` | unified as `RecordingSettings/RecordingStatus`(Including `QmlPlayerBridge.cpp`) |
| `EngineController.cpp(1206): C2059 syntax error` | Session exit hook `OnExit{...}` After adding one more statement, there is one missing right curly brace. | repair `}}}` |

Corrected incremental rebuild passed in **44.8 seconds** with all 5 targets produced:

| Target | SHA256 |
| --- | --- |
| `veyra_qml_ui.exe` | `016366feec4c22b4c20971404e9934f8dd9fdce867a4ed49d77fdd9049355bb3` |
| `veyra_qml_quick_tests.exe` | `c2abd79e275f81d488deb161a3baec4d39a211873a53568ab343412444d3aaa1` |
| `veyra_ui_i18n_tests.exe` | `ea0cf211488cd179b6562c7eb2062d67a57bc37a62398dccabc236e6900ead69` |
| `veyra_ui_contract_tests.exe` | `3cf42aca6bcd419a6879c4c5505a48f906168ad57e889282f6d3d99c878c0897` |
| `veyra_qml_data_tests.exe` | `bb9b6693f34d3a4c66578ec61f08040fc93dab41ce4df2820e70d0f1b864b40d` |

## 4. Return

`E:\项目\Veyra\tmp\screen-recording-20261020\run_tests.py`, the log is in
`E:\项目\Veyra\logs\screen-recording-20261020\`: 

| Group | result |
| --- | --- |
| `veyra_qml_quick_tests`(The modified ProPage will actually be instantiated) | 105 passed / 0 failed |
| `veyra_qml_data_tests` | PASS |
| `veyra_ui_i18n_tests` | 0 failures (2637, all in four languages) |
| `veyra_ui_contract_tests` | PASS |

`scripts/i18n/extract.py --check`: 2637 entries, 0 missing translations, 0 placeholder issues.

**Cold start caught two real QML errors** (`logs/screen-recording-20261020/cold-console.log`), 
Fixed and rebuilt:

1. Recording controls in the header `RowLayout` Used in `anchors` → Change to `Layout.alignment` / `Layout.preferredWidth`; 
2. `easing.type: Theme.spring` Treat linear easing as an enum → change to `easing: Theme.spring`. 

After correction, repackage and cold start, these two errors no longer appear in the log.

## 5. Test package

The donor is the delivered 2.1.0-test NVIDIA package (the running component bytes remain unchanged), only replacing the program body, QML and documentation.
The manifest was re-audited by the actual files in the package (1734 files).

- package directory `E:\项目\Veyra\test-packages\screen-recording-20261020\Veyra-2.1.0-rec-NVIDIA-win64-portable`
- Compressed package `Veyra-2.1.0-rec-NVIDIA-win64-portable.zip`
- Cold start: extract from the compressed package to `E:\项目\Veyra\verify\screen-recording-20261020\NVIDIA`, check the manifest file by file
  Started after hashing, exit code 0

## 6. Function verification (real recording)

`scripts/acceptance/screen-recording-control.py` + `scripts/acceptance/screen-recording-ui.qml`: 
Copy the packaged test version of this task to a separate directory, inject control QML into **formal Main.qml**, and use **production bridge**
Open a synthetic test piece (`testsrc2` 1280x720 30fps, 20 seconds),`veyra.startRecording()` Start recording,
After recording about 5 seconds `veyra.stopRecording()` Stop, then check the files written by the engine.

result(`logs/screen-recording-20261020/recording-console.log` and `recording-files.json`): 

| item | Actual measurement |
| --- | --- |
| Interface notification | Recording has ended:.../recordings/Veyra-2026-10-20-201734.mp4 |
| Encoder frame number | 160 frames, dropped frames 0 |
| Recording duration | 5.216 seconds |
| output file | 9,966,597 bytes |
| ffprobe | h264 / 1280x720 / 160 frames / duration 5.249 seconds |

That is: **After processing, the picture is indeed recorded into playable MP4**, and the link of recording-stop-drop runs through the production code.

## 7. Unverified and Boundary

- The recording link has been run through this machine (see Section 6), but ** image quality looks and feels, long-term recording stability, frame generation whether the frame enters the file,
  The actual capture card and streaming scenarios** are still confirmed by actual user testing.
- This machine uses the NVIDIA NVENC path; AMD/Intel uses the system Media Foundation encoder, and there is no real card verification this round.
- Recording **does not include audio**; does not continue to write new frames when paused; changing the enhancement settings will end the recording (enhanced image reconstruction will replace the texture).
- XeSS holds its own swap chain, its frame generation generates frames that are not in the enhanced graph, and recording only takes real frames (consistent with export restrictions).
- Main is not merged, not pushed, not released;`docs/CURRENT_STATUS.md` The external README has not been changed in this round.
