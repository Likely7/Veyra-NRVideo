# Branch Inventory (2026-10-02)

catch `BRANCH_MAP_2026-10-01.md`. The user requested "organize the contents of each branch and merge them into main". Only describes the **local** warehouse, no push, no release.

## main status quo

`main` = `6360b62`. Incorporated after 10-01:

| merge commit | branch | content |
|---|---|---|
| `ab1fe96` | `codex/xbox-20261001`(Including `codex/moonlight-20261001`) | PC streaming, Xbox streaming, Magewell low latency, field fixes batches 1–4 |
| `931eade` | `codex/export-page-20261002` | Export page queue, MKV/multi-audio tracks/embedded subtitles, cancel retry, completion sound |
| `fb47a14` | `codex/tooltip-nr-20261002` | Hover prompts are not blocked by the screen, list mode NR master switch, beta 7 instructions |
| `b205d29` | `codex/export-xbox-fixes-20261002`(Including `codex/gpu-monitor-20261002`) | GPU occupancy single card monitoring, exporting slow frames/graphics card reset processing, exporting default values, batch 6 |
| `6360b62` | `codex/i18n-20261002` | Traditional Chinese / English / Japanese interface language |

63 of the 68 local branches have been completely merged into main (the branch names are just old pointers, and the contents are all in main).

## Branches not merged into main (retained intentionally)

| branch | Unmerged commits | reason |
|---|---|---|
| `codex/github-source-archive` | `8556fc7` `2d2a3a6` (09-08) | The independent history of the GitHub public repository has no common ancestor with main and cannot and should not be merged. |
| `codex/smooth-motion-experiment` | `27c17eb` (09-14) | The Smooth Motion forced mutual exclusion experiment in the software has been replaced by the 09-14 user decision (only instructions for opening the NVIDIA App), AGENTS.md is required to be retained for historical archiving |
| `codex/beta-latency-ab-20260918` | `24bc11a` (09-18) | Latency comparison test added to the old 1.4.2beta engine; in main `tests/integration/CaptureLatencyComparisonTests.cpp` It’s a new version with more functions |
| `codex/avermedia-51-switch-20260917` | `8819ca8` (09-18) | The **unfinished** diagnostic probe archived when the AVerMedia 5.1 task is closed. Submitting the description is an archive, not a product function. |

## Uncommitted changes in the workspace (not merged)

| Location | content | deal with |
|---|---|---|
| Desktop original directory `C:/Users/123/Desktop/Veyra DLSS Video Player` (`codex/ui-qml-migration-20260925`) | 62 files, all stopped before 09-27 13:07: the starting point before the P0/P1 color grading work was moved to the E disk | Archived with 10-01 `archives/merge-2.0.0-20261001/desktop-tracked-changes.patch` Byte-for-byte identical; later versions are in main. According to regulations, the original directory on the desktop will not be changed. |
| `worktrees/xess143-compare-20260921-r1`(free) | 6 files: A/B comparison experiment of returning XeSS pacing control to 1.4.3 behavior | The comparison version used for troubleshooting is not a product change. |
| `worktrees/dlss-recovery-baseline-20260920`(free) | 1 test file: 1.4.3 Test adjustments on baseline | Same as above |

## Optional cleanup (not performed, requires separate consent from the user)

- Delete 63 old branch names that have been merged into main (the commits themselves are in main and can be restored from the commit number at any time).
- Delete the worktree directory of completed tasks (`worktrees/` Next 17, and Desktop `out/` the old workspace under).
