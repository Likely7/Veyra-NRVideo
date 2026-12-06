# Current branch merge and check (2026-10-16)

The user requested that all branches, including Claude's work, be organized and merged into the local main. In this round, we first check the submission ancestor relationship, Claude's latest session, uncommitted file content and historical stop decisions, and then determine whether merging is needed. No new features, pushes, releases or repackaging tasks.

## result

Check the baseline main as `0cfa8a8c8770bd394ed9df923c8d86724590e560`. GitHub `nrvideo` The remote branch query only has main and points to the same commit. Among the 89 local branches, the tips of 84 branches are already in the main ancestor chain, including 18 Claude branches; the details of the other 5 branches are shown in the table below. **No missing merges were found in the currently completed fixes, and no new product code merges were added in this round. **

Read Claude's latest two main sessions:`15638198-4910-4628-aab4-c96c62aebd18` Finally stopped at 2.0.8 telemetry regression; its subsequent fixture repair, build and test delivery have entered main, see [2.0.8 takeover report](TEST_2.0.8_REPORT_2026-10-15.md). `283ff08e-8858-480a-b6d6-d6177d1414ce` It is a troubleshooting of controller timing status from 10-14, user interruption, no new submissions or unsubmitted content changes.

## Merged primary sources

The following tips are provided by `git merge-base --is-ancestor <tip> main` Verified as included; the merge is not re-executed this round.

| source branch | tip | content |
|---|---|---|
| `claude/release-2.0.8-20261015` | `f074e40` | Claude's 2.0.8 integration and review wrap-up |
| `claude/field-20261015` | `18fa6f3` | capture format/frame rate, icon recovery, GPU failure recovery, and full-size VSR strategies |
| `claude/fg-gpu-home-20261014` | `6a97dc1` | DLSS performance mode, computing GPU, game mode, home panel and controller forwarding |
| `claude/latency-min-20261013` | `e550f96` | Delayed links, XeSS timing, and variable refresh |
| `codex/issues36-37-bmd-20261013` | `345f87f` | Node interface, rotation and BMD input settings fixed |
| `codex/update-check-20261013` | `4d944de` | Manual/startup update check with top tips |
| `codex/latency-chain-audit-20261013` | `f91c771` | Delayed diagnosis and documentation of evidence |
| `claude/xess-flow-tune-20261012` | `e46bbdf` | XeSS optical flow and edge processing |
| `claude/cadence-exact-20261012` | `8d11cad` | Content pacing and 60→30 fixes |
| `codex/pr34-capture-settings-20261012` | `49eb6bd` | True capture format and settings saved |
| `claude/vfg-mixed-20261011` | `1d4c33f` | VFG mixed gear |
| `codex/test-2.0.8-handoff-20261015` | `3107e00` | Take over the acceptance of fixtures, testing and delivery closing |

## 5 preserved historical branches

| branch | Unique submission | Basis for processing |
|---|---|---|
| `claude/rtss-compat-20261003` | `218c983`, `460aea9` | Unique submissions only involve `PERF_PLAN_NR_2026-10-03.md`;This document for main is verbatim consistent with the branch and has been `37bc0c0` income. There is no missing content and no need to merge again. |
| `codex/avermedia-51-switch-20260917` | `8819ca8` | The user ended the project on 09-18 and submitted it exclusively for retaining the unfinished AVerMedia diagnostic probe; the WORKLOG has a clear closing record. |
| `codex/beta-latency-ab-20260918` | `24bc11a` | A legacy lag checker built to keep the 1.4.2beta engine unchanged and not a current product fix. |
| `codex/github-source-archive` | `8556fc7`, `2d2a3a6` | An old public source code archive that has no common ancestor with development main; its documentation clearly states the independent historical relationship, see [source code archive record](SOURCE_ARCHIVE_2026-09-08.md).  |
| `codex/smooth-motion-experiment` | `27c17eb` | Users have changed to NVIDIA App to enable instructions and allow self-overlay; the old experiment's forced mutual exclusion and independent program policies have been replaced, see [Current Instructions](SMOOTH_MOTION_HELP_2026-09-14.md).  |

All branches and working trees are retained, history is not rewritten, and old experiments are not deleted.

## Content protection not submitted

77 working trees were checked one by one; 5 working trees totaled 509 uncommitted/untracked files, and `archives/release-2.0.8-20261015/start.json` The status is exactly the same as file-by-file SHA-256, with no new changes. The rest of the historical working tree HEAD is also consistent.

| working tree | Number of files |
|---|---:|
| Desktop old QML migration work tree | 466 |
| `dlss45-sr-20261011` | 9 |
| `jelly-latency-20261012` | 5 |
| `obs-resize-20261002` | 11 |
| `ui-fixes-20261005` | 18 |

The files are still old drafts that remain in situ and have not been submitted as new restorations. The complete list of branches and SHAs is in the E disk mission evidence.

## This round of verification and boundaries

Actual execution of branch enumeration, ancestor relationship checking,`git cherry`, unique commit/difference checks for 5 historical branches, 77 work-tree states and 509 file hash comparisons, Claude session reads and `git ls-remote --heads nrvideo`. Only append this record and WORKLOG, and check the differences, mainline clean status, and all other branches/working tree protection after submission.

There are no changes to product code, QML, shaders, build configurations or runtime libraries, so no re-builds and no GPU/capture/playback regressions are performed in this round; the existing 2.0.8 acceptance results and their known limitations are still understood according to the original report, and no new pass statement is added. No push, release, repackage or shutdown operations.

Evidence path:`E:/项目/Veyra/reports/branch-integration-20261016/{audit,final}.json`;Starting status:`E:/项目/Veyra/archives/branch-integration-20261016/start.json`;Read-only verification script:`E:/项目/Veyra/tmp/branch-integration-20261016/audit.py`. 
