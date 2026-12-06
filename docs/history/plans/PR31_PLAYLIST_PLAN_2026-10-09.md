# PR31/issue21 implementation and acceptance

User requirements: Capture audio output switching repair; playlist supports folder import, minimalist mode bottom bar entry, independent movable/zoomable window, drag order, single item removal, name sorting, continued dragging of other directory files and real playing mark. issue21 also involves time/size sorting of more than 200 files.

## Scope and Baseline

- Isolated work tree E:/项目/Veyra/worktrees/pr31-playlist-20261009, branch codex/pr31-playlist-20261009; starting point 27cf4b4 contains verified subtitle fixes for unmerged mainline.
- PR31 Source Likely7/Veyra-NRVideo, author GeT-LeFt, fixed commit a0a3c098d72bb24bb46ffbadaa86fa8c5258e684, local cherry-pick is 51591bc. Only WORKLOG appends conflicts and keeps records of both parties. Upstream reports do not serve as evidence of local acceptance.
- Immutable evidence of start of work E:/项目/Veyra/archives/pr31-playlist-20261009/start.json/source-before.bundle; protects 40 original working trees and 495 original dirty files. Execute scripts/acceptance/pr31-playlist-control.py check.
- The new build/test/log/temporary files are in E:/项目/Veyra/{build,tests,logs,tmp,reports}/pr31-playlist-20261009. Do not create test packages, do not change the user's actual configuration or Windows default device, and do not modify the original SDK/runtime/model.

## accomplish

1. The PR31 audio thread is retained to observe the endpoint generation failure and restart along the original recovery process; the actual WASAPI silent PCM verifies endpoint switching, retry and original regression. No entity capture card results when explicitly restricted.
2. The UI layer independent QAbstractListModel is responsible for metadata, stable path identity, natural name/time/size sorting, reordering, removal, deduplication and atomic persistence. The background only scans directory/file information, single worker thread, bounded tasks and lists, and does not detect media or decode file by file. Clearing invalidates old import results, and destructing stops the thread. Symlink/reparse directories are not recursive.
3. Share the existing openPath and engine transportation status, and do not add a new decoding loop. List appending does not cut the source; double-click to play, previous item/next item; only if the current file is truly Ended, the next item will be played sequentially, and manual stop/failure/picture/live broadcast will not be triggered. Sorting, removing, and late snapshots do not mislabel the current item.
4. The native Qt independent tool window avoids video HWND coverage, the title bar is moved by the system, and the system is zoomed in eight directions; ListView is virtualized, dragging the handle to rearrange, delete only remove items, and drag files/folders to append. A playlist button is added to the bottom bar of minimalist/full-screen sharing, and folders can be imported from the loading portal even when there is no video source.

## Verification and delivery

- Compile the current GUI and production model/capture audio test, and regenerate the modified Qt meta-object; use the verified subtitles FFmpeg and all ABI-related objects of the current mainline, and the old cache is read-only for verification.
- Model testing covers 200+ entries, background return/event loop, nesting/multiple folders/deduplication, natural/time/size sorting, rearrangement/current item identity, only remove without deleting disk, persistence, damaged configuration, cancellation/destroy, missing files.
- QML actual window interaction and real bridge regression verify buttons, size, rearrangement, append without interruption, play/pause mark, natural end of next item and closing behavior; test what can be proved and report what it can, and do not use pseudo models to replace real playback evidence.
- Record local commands, results, time consumption, log paths, failed repairs and unchecked items to reports and WORKLOG; final review of diff/range/original hash. The user has requested not to use the test package. In this round, only the code and acceptance results will be delivered, and no Release will be created.
