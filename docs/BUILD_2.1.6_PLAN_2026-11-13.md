# 2.1.6 Local integration and delivery plan

Users requested to take over Claude's unfinished fixes/features, organize branches and merge them into main and build 2.1.6. Only local build and delivery, no push/release, no shutdown. Starting point main3682f8a, checkpoint/pre-main-2.1.6-20261113; isolation codex/integrate-2.1.6-20261113, source code worktrees/integrate-2.1.6-20261113.

## Saved construction content

- Refinement of optical flow: Claude's original 10 file has not been submitted, the changes have been snapshotted and submitted to 7bacdb0 as it is. DLSS/FSR/ANR is connected to the existing refined optical flow, and the VFG path is maintained; unimplemented UI automatic protection or canceled automatic coding research is not mixed in.
- Instant replay and microphone: Claude's original 25 files have not been submitted, the changes have been snapshotted and submitted to 6061d90. Corresponding to the last N seconds/minute storage of Issue103, optional microphone and independent audio track of Issue101, the original program can be constructed but lacks actual operation acceptance.
- The HEAD/status/change file SHA of 29 original working trees has been recorded; the original dirty tree remains. The historical merged product branches are checked according to ancestors and dirty files. Lecram's two pause lines, AVerMedia diagnostics and native audio driver prototypes will continue to be retained, and the undo experiment will not be restored.

## must be completed

1. Review threads/resources/shutdown, GOP and memory limits, audio/video timeline, encoding/save errors and UI persistence; fix actual defects and make necessary regressions.
2. The official numerical version, display version, and PE are all 2.1.6/2.1.6/2.1.6.0; single Agent, concurrency 2, build ≤900s, each test ≤300s.
3. CPU/QtQuick, refined optical flow GPU and time-consuming, full effect elimination return; real program playback/recording coexistence, F9/game shortcut key, setting save/restart, audio track mixing and independence, turn off silence/disconnect recovery, cut source/size/pause/seek, save concurrency/failure and exit.
4. Independent decoding and saving results verify IDR beginning, frame and PTS, audio track/sync, subtitle metadata boundaries and HDR; synthetic microphone testing and real device acceptance are reported separately.
5. The current build shader is synchronized and checked SHA by SHA. The released 2.1.5 immutable ZIP is used as the NVIDIA/AMD running donor, with source code/binary separation; ANR is still a local experiment and has a non-public distribution license.
6. Archive and check the original construction tree before merging main; organize merged branches that can be safely retired to protect dirty trees and unique data. Delivery of two complete portable packages/source code/summary/startup portal, ZIP file-by-file verification, minimum PATH decompression and cold start. Record actual failures, untested items, and product paths.

All new products in this round are located in E:/项目/Veyra/{build,tests,logs,reports,tmp,archives,test-packages,verify}/codex-build-2.1.6-20261113. The final facts are subject to the execution records and reports of the same task FINAL.json.
