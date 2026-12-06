# VFG Local Candidate Delivery Receipt

The final package, corresponding source code and ZIP all passed the actual cold start; candidate display version `2.0.6-vfg-next`, branch `codex/vfg-next-20261007`. Production code submission `ba38f7e`, archive/final build commit `e18942096bb65789a1701f0468acdc64f1be415e`;The final submission after this receipt only changes the document.

| document | byte | SHA256 |
| --- | ---: | --- |
| Veyra-2.0.6-VFG-next-NVIDIA-win64-portable.zip | 714397291 | 736d225935450f85755860b51faa15813e8691868591809e8261e24a1d0bd7ee |
| Veyra-2.0.6-VFG-next-source.zip | 70511685 | 44d51be86fa6b7ffd2083663c23a77bbe74fbc9d048fe7932600425e23db23fa |
| veyra_qml_ui.exe | See package list | c007c7fc9072a6114eb2479b1880b65f5386a5fd445e6c58513faf3c1328a2b2 |

Full ZIP, unzipped runnable directory, source ZIP and SHA256SUMS:`E:/项目/Veyra/test-packages/vfg-next-20261007`. The package only updates the official 2.0.6 EXE, new description and package list; 1614 items of payload / 1065157082 bytes, the original runtime library, model, QML, shader and license original bytes remain. Source code and binary are separated.

`vfg-next-stage.py` Independently copy and verify the original package file by file, archive the corresponding source code, and generate a complete ZIP/CRC;`vfg-next-cold.py` Safely decompress the final ZIP and check the full file and 95 PE import closures. The actual cold start time is 30.875 seconds. All 26 Qt/codec modules are loaded from the package. The original 1080NR+VFG4 and ordinary GPU class 2 are normal.`vfg-next-close.py` Then check the final ZIP file SHA256/CRC, source code archive all 587 compilation input, 16 Python syntax, 13 playback cases/three sets of 1033 GPU checks/24 exports/four GUI stage receipts, passed.

Final machine-readable receipt:`E:/项目/Veyra/verify/vfg-next-20261007/final-check.json`;Measurement raw data and limitations see `VFG_NEXT_REPORT_2026-10-07.md` And the same task logs/verify directory. In the end, the same EXE high 3X 70→74fps, medium 8X 209→216fps; high 8X request expired 215→38 in 40 seconds, and still fell back to 2X about 60fps, and the low-frequency retest was still late. The data is the frame rate submitted by the software, and the screen end-to-end delay has not been measured.

After the absolute target path has been verified, only this task is deleted `tests/.../app`, `verify/.../candidate-extracted` and `tmp/...`, cleaning 2638169718 bytes; final package, build, source code, necessary tests and failure evidence retained.`cleanup.json` Record per-target counts. Other 34 working trees/495 dirty files and 3691 published originals/evidence protection passed. main is still running at 96a7c8de; there is no merge/push/Release/shutdown.

`archives/vfg-next-20261007/source-before.bundle` Reserved with immutable start.json; the ending source-final.bundle only archives new submissions in this round and relies on the saved baseline. Subsequent document closing does not change the candidate, source ZIP, or any compilation input.
