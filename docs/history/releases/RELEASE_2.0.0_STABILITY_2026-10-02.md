> Added: User's actual measurement of OBS game capture + window scaling caused an access violation, which is a release block. Previous test results only covered the scene at that time and could not prove OBS compatibility. See OBS_RESIZE_CRASH_2026-10-02.md. Subsequent builds/packaging are paused at user request.

# Veyra 2.0.0 local stability verification - 2026-10-02

Conclusion: This machine passed the short-term regression and can be handed over to users to continue stability testing; it is not a cross-graphics card, real card capture or long-term stability guarantee. Not publicly released and does not contain the canceled RTSS/GamePP fixes.

## Build and file identity

- Product source code: main `aafdeb061e45ae8cdaebfaf68e16c3d589771c05`, product files are consistent with the baseline item by item, and only new packaging/testing scripts and documents are added.
- Independent Release build: 497/497 compiled and linked successfully; Qt 6.8.3, PS5/PC/Xbox function enabled, patched FFmpeg retained.
- ZIP: `Veyra-2.0.0-win64-portable.zip`, 414092210 bytes.
- ZIP SHA256: `2eb3d93f50cca8c67442e4d5d409bc19397240a15682eb46f7e484e701f5d8e4`. 
- Procedure SHA256:`858fb8f63d9b7dc5dff2c8bc1981a6fa997912160617a48b4bfd76a6f220d783`. 
- 1507 manifest file hashes passed and were all consistent again after independent decompression. 42 enhanced/capture run files verified source identity; 13 DLLs had signed and digital versions compliant with existing approval lists.
- Includes necessary components, licenses, and instructions to run; does not include personal configuration, credentials, test programs, private test videos, or development SDK. After the development PATH is cleared, the actual startup is successful.

## Actual results of this round

| project | result | scope |
| --- | --- | --- |
| Full build | Pass | 21 application/test targets |
| unit/component group | 19/19 Passed | Scheduling, HDR state, capture format/color, preview geometry, audio timing, QML data/component, language, streaming protocol/model, etc. |
| QML components | 29 passed | There are still undefined warnings during the destruction period of the existing test fixture, which cannot be called zero warnings. |
| True export | 10/10 passed | MP4/MKV, track select/keep, clip, PGS negative/skip, cancel retry, queue; ffprobe checks generated video and track count |
| Packaging validator | 10/10 passed | Includes corrupted files, missing licenses, self-references, unlisted files, case conflicts, out-of-bounds paths, links, and private file negatives |
| actual portable program | Passed, exit code 0 | 242.4 seconds, RTX 5070, 4K H.264; user operates the page and plays simultaneously, with NR enabled during |
| Exit normally | Pass | Graphs, NGX, sources, and GPUs are released in an orderly manner; there is no ERROR/crash log in this round |

The product runs with user interaction, pauses, and settings changes, and cannot be called sustained full load for four minutes. Among the 137 processing timing samples, the highest NR GPU P95 is about 7.8 ms, indicating that NR is indeed executed; the frame generation timing is zero and is not counted as frame generation acceptance. Video memory is about 1080–2109 MiB, last 1968 MiB; enabling NR and changing settings during the process cannot be used to determine leakage or guarantee no long-term growth.

## Untested and known limitations

- DLSS/XeSS/FSR frame generation has not been actually enabled in this round, and their long-term coexistence/stability testing has not been completed; super resolution, HDR real screen, listening and screen end-to-end delays are not proven by the above results.
- RTSS/GamePP injection not fixed. The actual verification process does not load them; existing NVIDIA overlay modules are still present. Please turn off RTSS/GamePP injection into Veyra when testing this package.
- Historical NR TDR, video memory growth of some devices, and real capture cards, PS5/Sunshine/Xbox, 30/40 series and AMD/Intel real machines still need to be individually accepted.
- windeployqt prompts that the dxcompiler/dxil DLL cannot be found; this round of D3D12 interface and NR actual playback has passed, but all driver environments cannot be extrapolated.
- Source code ZIP is a snapshot of Veyra source code/packaging materials, a collection of corresponding source codes for non-complete third-party dependencies. New dependent source codes need to be completed before public distribution; this round is only delivered locally.

## local evidence

- Build:`E:/项目/Veyra/logs/release-2.0.0-20261002/build-release.log`
- test:`E:/项目/Veyra/tests/release-2.0.0-20261002/`, including unit-regression, export-regression, product-stability, extracted-identity.json.
- Available programs without test timer:`E:/项目/Veyra/releases/2.0.0-local-20261002/Veyra-2.0.0-win64-portable/veyra_qml_ui.exe`. The four-minute timed exit of this round is only passed in through the startup parameters. Double-clicking the official package does not cause a timed exit.
