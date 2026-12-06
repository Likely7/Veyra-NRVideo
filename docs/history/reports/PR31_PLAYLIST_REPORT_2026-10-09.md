# PR31 and issue21 native implementation results

## result

Already in `codex/pr31-playlist-20261009` Complete code access, current GUI construction and directed regression. There is no test package produced, no push or release, and no changes to main/other working trees in this round. Starting point 27cf4b4 already contains the last round of verified subtitle fixes. This branch cannot be mistaken as a mainline patch that only contains playlists.

PR31: https://github.com/Likely7/Veyra-NRVideo/pull/31. Author GeT-LeFt, original submission a0a3c098d72bb24bb46ffbadaa86fa8c5258e684, local access 51591bc, retain the original author. It is a GPLv3 source code contribution of this project and does not introduce external runtime libraries. Only WORKLOG appends conflicts and keeps complete records of both parties.

issue21: https://github.com/Likely7/Veyra-NRVideo/issues/21. This time, the user-added minimalist bottom bar entrance, independent floating window, drag-in append and playback mark are implemented, which is not only the directory list of the original issue.

## PR31 adaptation

After the new audio output was originally selected, failure of the WASAPI endpoint generation will not necessarily cause the event to wait or fill the buffer to report an error, so the capture audio thread continues to use the old output. Supplementary examination `renderer.lastError()`, along with the original recovery function, at the restart point of the audio thread, file playback has similar checks.

Native silent PCM/WASAPI session verification A→B→A→system default, select the same device without re-initialization; input continues to increase, buffering after recovery is bounded. Endpoint loss, slow start, transient transitions and Xbox float/RTP origin return passed. No changes to the Windows system default device, no video queuing, no modifications to the capture screen, NR, frame generation or driver. Native testing is the synthesis of PCM into the real output and is not equivalent to end-to-end delay acceptance of all physical capture cards, USB speakers or hardware. The hardware/time consumption of the upstream WORKLOG is the author's historical evidence and does not pretend to be native results.

## playlist

- There are entrances to both the homepage and the minimalist/full-screen shared bottom bar, and the list can be opened even if the video is not open.
- The independent Qt tool window is owned by the main player, the title bar calls the system movement, and the four sides/corners call the system scaling; closing the list only hides it, and reopening it retains the position/size of this run.
- Imported folders contain subfolders; adding files or dragging files/multiple files/folders are appended. Dragging a single file to the main video area still follows the original drag and drop opening behavior, and dragging multiple files/folders into the main window enters the list.
- `ListView`Virtualization; double-click to play, left handle drag sequence and support edge automatic scrolling, single item removal/clearing only changes the list; buttons for up/next item and positioning the current file.
- Bidirectional sorting by natural name order (2 before 10) and reverse order, modification time, and file size. Path identity does not change by sorting/removing other rows.
- The status comes from the real engine session, distinguishing between opening/playing/paused/finished/failed/picture viewing; removing the currently playing item does not stop the video, nor does it mistakenly mark the next line as playing.
- The automatic next item after playing can be turned off. It is turned on by default and only responds to the actual Ended of the current file; manual stop, failure, pictures and live broadcasts are not triggered. Old session snapshots do not skip the next part, and the end of the list does not automatically cycle.
- `playlist.v1.json`Atomicly save the order, metadata and resumption options in the existing application data directory; restart the recovery list without forging the playing status; retain entries for missing files and clearly prompt them.
- A cancelable background thread only reads directory/file metadata, up to 10,000 entries, 16 import tasks, and 100,000 directory entry checks in a single task. Skip reparsing/linking directories, clearing them will invalidate old results. No per-file media decoding/cover detection, no new player loops.
- Supplement Simplified Chinese/Traditional Chinese/English/Japanese copywriting.

## Current build vs. native evidence

All products are in `E:/项目/Veyra/`, the command is executed in the current isolated working tree.

| Order | Results and evidence |
| --- | --- |
| `py -3.11 -B scripts/acceptance/pr31-playlist-build.py` | GUI, audio test, production model and window test all compile/link successfully; 28.250 seconds. Regenerate two Q_OBJECT meta-objects; retain all necessary objects of current HDR/BMD and subtitles, and read-only hash verification of the original cache. |
| `py -3.11 -B scripts/acceptance/pr31-playlist-test.py` | All 7 items exit0: model/window/endpoint-switch/endpoint-loss/slow-start/transient/xbox-float-rtp. |
| `py -3.11 -B scripts/acceptance/pr31-playlist-gui-test.py all` | The four actual player use cases of functional/next/english/empty all exit0, 36 checks, and no QML/engine errors. |
| `py -3.11 -B scripts/i18n/extract.py --check` | The 41 new source keys all have three translations and the placeholders are error-free; the remaining 30 untranslated keys in the entire project are consistent with the 27cf4b4 baseline and have not been expanded or modified. |
| `py -3.11 -B scripts/acceptance/pr31-playlist-control.py …` | 40 The existing working tree and 495 dirty files remain unchanged, and this round of changes are in the whitelist; see the reports directory for final review. |

Current GUI SHA256:`357C3583D54DC8193421D3348B1548230F81B2A159279AF1E30411C1E0F60119`. 

- Build receipt:`E:/项目/Veyra/logs/pr31-playlist-20261009/build-20261009-144612/receipt.json`. 
- Native test receipt:`E:/项目/Veyra/logs/pr31-playlist-20261009/tests-20261009-144657/receipt.json`. 
- The model passed 1642 assertions, including fixture generation, line-by-line inspection of 321 items, metadata sorting, persistence line-by-line consistency, deletion but not deletion of files, cancellation/destroy/deduplication/missing/damaged configurations, etc.; it is not 1642 independent functional scenarios. It takes 0ms to submit the import call, 9ms to scan the 321 file in the background, and the UI timer continues to run during the import. Represents native hot cache directory metadata testing only, not media decoding or all hard drive performance.
- 24 window inspections passed, using real production models, Qt mouse events and native URL drag and drop events, covering rearrangement, double-click, delete, folder/multi-file/single-file drag-in, size adaptation, close and reopen, and closing of the associated window.
- GUI evidence:`gui-functional-20261009-144744`, `gui-next-20261009-144751`, `gui-english-20261009-144757`, `gui-empty-20261009-144803`, both in the same logs directory. The input is a hard link to an existing 20-second test video, using private configuration and private app; the hash of the original portable package 1614 file remains unchanged each time.

## Corrections and boundaries during troubleshooting

1. Git CRLF conversion of new working tree results in old build source byte hash being different. The build script only allows reuse where the original receipt hash matches and the contents are exactly equal after byte-by-byte normalization and line breaks, without bypassing source code identity verification.
2. The first version of the window test passed the native C++ QQuickWindow to the QML Window property, and the types did not match. The test host was changed to a real QML Window, and then the actual window interaction was verified; this failure was not treated as a pass.
3. When using QVariantList for the QML→C++ conversion dragged in by the native URL, no entries were added; instead, it was changed to a clear QList<QUrl>, folder/multi-file/single-file native events all pass. The main window also uses the same explicit type.
4. The total number in the old import summary will expire after removal. The summary is now cleared when removed; JSON values are read using safe integers to avoid abnormal value conversion.
5. In the final confrontation review, it was found that the indexAt return of -1 for the line spacing would be mistaken for a list endpoint; adjacent line parsing was supplemented, and a new use case of real mouse dragging into the line gap was passed.
6. It has not yet been measured in real-life capture card swapping output, operating system title bar continuous dragging/four-corner dragging, multi-monitor/DPI combination and all media formats. Verified system API wiring, program-resized layout, and native GUI are not enlarged to pass for the full device.

GUI/test/script source files and corresponding receipts have been retained; no SDKs, DLLs, models, user configurations or private media have entered the source code Git.
