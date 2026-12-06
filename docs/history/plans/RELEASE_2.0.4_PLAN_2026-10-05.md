# 2.0.4 Branch integration, user testing and preparation for official release

User requirements: Check other branches and Claude's new fixes, merge with current fixes into main, package 2.0.4 for user testing, and prepare for official release. This time, the local main and complete test package are executed; the user's actual test results are uploaded to the public.

## Starting point, isolation and preservation

- main starting point `de18fc4f71843049dc7fd691898598c17af308f0`, which already includes performance optimizations `2dbf26c` Fix with Claude field `6e9d827`. 
- Current Xbox/capture fix tip `81b755bf012fe7e0af55fb42e7ea1c3e8ed31ed3`, including NR intensity/picture control `9eb3b1c`, three styles of renewal `33d6685`. new branch `codex/release-2.0.4-20261005` Create from this tip.
- working tree `E:/项目/Veyra/worktrees/release-2.0.4-20261005`; All products are in the build/tests/logs/tmp/test-packages/verify/archives directory of the same name in E:/项目/Veyra according to their purpose.
- Full quote `source-before.bundle` verified, SHA256 `41787718148cee716ab790a4d12386a61409547eb260b60dc0d893f33491bf85`;immutable start SHA256 `d7e95a9341a90b1550f5764246fe18376d01785727b383bc53a5038135f007f8`, in the archives directory of the same task.
- Archive the HEAD, status, index/working binary patch, all uncommitted/untracked file raw bytes and hashes of 20 existing worktrees. The 19 checkouts outside main remain as is; the new guard is reviewed every stage.

## Other branches and Claude changes

Latest Claude session read `d79d2036-17a9-402a-8925-f9b9e0335fb2` Real user instructions and completion records, reviewed item by item `claude/ui-fixes-20261005` 18 uncommitted files, copy and archive the original bytes to this branch, and do not commit or overwrite their working trees. The user-specified default GPU real-time profile and high-level fallback when rejected by the system are retained; profiles saved by old users are not changed.

Includes draggable list panel/video area following, card spacing and export scroll bars, color switch narrow column layout, slider digital input, capsule cut mode click penetration protection, and complete frame generation page presets. The uncommitted changes of the old OBS have been implemented in main equivalent or newer, and will not be transplanted again. The remaining historical diagnosis/withdrawal experiments that have not yet been incorporated are not this product fix; the branch list and judgment are recorded in BRANCH_MAP_2026-10-05.md. HDR/Dolby PR13/14 continues to be on hold.

## Verification and delivery order

1. Minimal integration, version resources/CMake 2.0.4, bilingual instructions/Release draft, build production targets and involved CPU/GPU/Qt tests.
2. The new number input is verified by real Qt input range, percentage/decimal, Enter/Esc/defocus; actual bridge test frame generation preset save/apply/delete/cross-process recovery, list width and playback page switching; at the same time return to NR original intensity 5 style 1/2, timing hot switching, Xbox error recovery/real software hardware decoding, special effects subtitles, video export.
3. NVIDIA/AMD use the same production EXE, inherit the original bytes of the verified streamfix1 two-package component, and only update the EXE, QML, generated shader and documentation; do not copy the configuration/log generated later by the original package. Perform PE direct/delay imports, file-by-file manifest, and vendor boundary auditing.
4. Local main --no-ff merges the fully integrated branches, and the final source tree has the same identity as the actual running build; the source code ZIP is independent and relies on the corresponding source code and libass license maintenance. No new SDK/DLL/models are added to the source code.
5. Final package ZIP CRC/full payload SHA and clean decompression startup verification; retain accurate size/SHA/source code commit, main merge and bundle receipt. Users test the field first and then officially release it.

≤300 seconds per test process, ≤900 seconds per build, GPU work serial and no stress/competition load. Real RX9070XT+Xbox, RX9000 NR, 20/30/40 series, user capture card/system, physical display rhythm and subjective image quality have not been added to the actual machine verification and do not need to be replaced by the native 5070 results.
