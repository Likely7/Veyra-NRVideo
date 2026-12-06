# Branch organization and 2.0.0 merge records (2026-10-01)

> User decision (2026-10-01): There are basically no major problems with 2.0.0. First, organize and merge the branches of 2.0.0 into `main`, archive, update documentation. The remaining small bugs and features will be reviewed one by one later.
> This record only describes the **local** warehouse;`nrvideo/main` Still stuck at 1.4.4, **no push, no release**.

## 1. Conclusion

- The 7 branches** of 2.0.0 all point to the same commit `53a2d31`** (`chore(ui-mig): close scope guard integrity loop`), there are no commits unique to any branch. These names are just pointers left at different stages, not seven parallel development lines.
- `main` is their direct ancestor (63 commits behind, no forks), so the merge has no conflicts.
- But all the work after P0 to 2026-09-30 (P1–P5 of Codex and Claude Code, feedback fixes, delay optimization) has never been submitted, and has always been uncommitted changes in the E drive workspace. This time, submit it as two submissions (source code/test/script; documentation), and then merge them into `main`. 
- For merging `--no-ff`, `main` There is a clear "2.0.0 merge" commit; you can cancel it as a whole if you need to `git revert -m 1`. 

## 2. Archive (before merge)

Table of contents:`E:/项目/Veyra/archives/merge-2.0.0-20261001/` (`SHA256SUMS.txt` File-by-file verification)

| document | content |
|---|---|
| `veyra-all-refs-before-merge.bundle` | Complete git bundle with all references (branch, tag, remote tracking) before merging,`git bundle verify` pass; can `git clone` or `git fetch` return |
| `refs-before.txt` / `branch-inventory-before.tsv` | SHA of each reference before merging; local branches are classified by "already in main / merged with this time / not merged" |
| `worktrees-before.txt` | Worktree list before merge |
| `eworktree-tracked-changes.patch` / `eworktree-untracked/` / `eworktree-status-before.txt` | The uncommitted status of the E drive workspace before submission (tracked file patch + untracked file original) |
| `desktop-tracked-changes.patch` / `desktop-untracked/` / `desktop-status-before.txt` | Desktop original directory (`C:/Users/123/Desktop/Veyra DLSS Video Player`) uncommitted status before merging; see §5 |

Git tags:

| Label | point to |
|---|---|
| `checkpoint/pre-merge-2.0.0-main-20261001` | before merger `main` (`df41580`, 1.4.4 Document revision submission after release) |
| `checkpoint/2.0.0-branch-tip-20261001` | 2.0.0 branch tip after commit (second parent commit of merge) |
| `checkpoint/merged-2.0.0-20261001` | After the merger `main` |

## 3. 2.0.0 branch (all before merging) `53a2d31`)

| branch | deal with |
|---|---|
| `codex/fg-fsr-xess-20260930` | **Deleted** (with `main` Same commit after merge, no unique content) |
| `codex/field-issues-20260930` | Reserved: E drive workspace `worktrees/p0-p1-r53-20260927` The current checkout is in this branch (the source of this commit and merge) |
| `codex/p0-p1-r53-20260927` | **Deleted** (with `main` Same commit after merge, no unique content) |
| `codex/p2-nr-20260927` | **Deleted** (with `main` Same commit after merge, no unique content) |
| `codex/p3-node-backend-20260927` | **Deleted** (with `main` Same commit after merge, no unique content) |
| `codex/p4-functions-20260928` | **Deleted** (with `main` Same commit after merge, no unique content) |
| `codex/ui-qml-migration-20260925` | Reserved: The original desktop directory is currently checked out in this branch, and there are uncommitted changes (see §5) |

Deletion only deletes the branch name, and the commit itself is `main` in; restore a name using `git branch <name> 53a2d31c`. These two reserved branches will no longer be used: change the desktop directory to `main` can be deleted after `codex/ui-qml-migration-20260925`, you can delete the E drive workspace after it is used up. `codex/field-issues-20260930`. 

## 4. The remaining local branches (not part of 2.0.0, not changed this time)

**Already in `main` The 55 ** in: are all repair/experimental/release branches of 1.x at various stages, and the submissions are already in `main` Historically, branch names are just pointers and can be deleted at any time without losing any commits. To avoid accidental injury, they were not deleted this time (some of them were also checked out by worktree).

<details><summary>list</summary>


`agent/av-scheduling-repair`, `agent/remoteplay-integration`, `agent/veyra-v1-loop`, `checkpoint/color-p1-archive-20260917`, `codex/5060-presets-subtitles-20260918`, `codex/5090-capture-fg-20260921`, `codex/bounded-full-chain-20260922`, `codex/capture-audio-latency`, `codex/capture-color-144beta-20260920`, `codex/capture-decode-latency-20260916`, `codex/capture-fg-clock-repair-20260914`, `codex/capture-formats-20260914`, `codex/capture-ui-sync-20260919`, `codex/color-tab-p1-20260917`, `codex/cross-monitor-20260919`, `codex/dlss-recovery-20260920`, `codex/export-mkv-d3d11-repair-20260917`, `codex/fg-backend-switch-20260919`, `codex/fg-cadence-audit-20260920`, `codex/fg-independent-repair-20260922`, `codex/fg-scheduling-repair-20260919`, `codex/fg-stability-20260921`, `codex/fg-utilization-20260921`, `codex/frame-pacing-20260918`, `codex/framegen-fsr-dolby-20260916`, `codex/fsr41-nvidia-20260918`, `codex/gpu-dis-integration`, `codex/hdr-multichannel`, `codex/media-codec-compatibility`, `codex/playback-nr-20260920`, `codex/post140-field-repair-20260917`, `codex/processing-metrics-and-app-icon`, `codex/ps5-decoded-frame-strip`, `codex/ps5-fg-overload-audio`, `codex/ps5-reconnect-repair`, `codex/ps5-sampling-repair`, `codex/ps5-scheduler-telemetry-decode`, `codex/ps5-source-quality`, `codex/ps5-stream-recovery`, `codex/release-1.0.0`, `codex/release-1.0.1`, `codex/release-1.0.2`, `codex/release-1.1.0`, `codex/release-1.1.1`, `codex/release-1.3.0`, `codex/release-p1-repair`, `codex/rtx30-nr-safe-defaults`, `codex/screen-capture-20260919`, `codex/seven-audit-20260919`, `codex/slider-reset-20260919`, `codex/smooth-motion-help`, `codex/subtitle-popup-20260919`, `codex/user-issues-repair-20260915`, `codex/video-hdr-20260918`, `main`


</details>

**Includes unique submissions, not merged `main` The 4** (leave as is, it is up to the user to decide whether to merge/discard):

| branch | tip | last commit | Number of unique commits | Notes |
|---|---|---|---|---|

| `codex/avermedia-51-switch-20260917` | `8819ca80` | 2026-09-18 | 1 | Unfinished archive of AverMedia diagnostics (with worktree `out/worktrees/avermedia-51`) |
| `codex/beta-latency-ab-20260918` | `24bc11a3` | 2026-09-18 | 1 | 1.4.2beta delayed A/B probe (with worktree `worktrees/beta-latency-ab-20260918`) |
| `codex/github-source-archive` | `2d2a3a6c` | 2026-09-08 | 2 | Branch for GitHub source code archiving (corresponding to `origin/main`) |
| `codex/smooth-motion-experiment` | `27c17ebb` | 2026-09-14 | 1 | Smooth Motion manual experiment (the regular version has been changed to only provide opening instructions) |

## 5. Desktop original directory and worktree

- **Desktop original directory** (`C:/Users/123/Desktop/Veyra DLSS Video Player`) is still detected in `codex/ui-qml-migration-20260925`, it has not been changed this time. It has 50 modified files, all of which were in the old state on 2026-09-26/27; after checking one by one, the corresponding files have updated versions on the E drive (the E drive was modified from 9-27 to 9-30, and was continued to be modified on its snapshot). A few lines of old writing were subsequently rewritten without losing functionality. It also has 3 mistakenly generated CMake build directories `veyra_preset_library_tests/`, `veyra_qml_easing_tests/`, `veyra_qml_quick_tests/`(about 375 MB, the test target name is regarded as the build directory), it is garbage, no commits have been included, and it has not been deleted.
  - Suggestion: After confirming that it is useless, execute it in the desktop directory `git checkout main`(It is likely that the changes will be rejected because of uncommitted changes. Decide how to deal with these changes first; their contents have been entered with the E disk version. `main`, the old status is saved in the archive directory).
- **worktree** (not deleted this time):`E:/项目/Veyra/worktrees/` Next 10, add desktop `out/` Next 2 sums `C:/Users/123/.codex/worktrees/` See you next 1 `worktrees-before.txt`. 
  - `p0-p1-r53-20260927`: This time’s workspace.
  - **DO NOT CLEAN**:`beta-latency-ab-20260918` and desktop `out/worktrees/avermedia-51`, they check out the branch containing the unique commit in §4.
  - The checked out branch is already in `main`(Cleaning only deletes directories and does not lose submissions):`playback-nr-20260920`, `fg-independent-repair-20260922`, `fsr41-nvidia-20260918`, `frame-pacing-20260918`, `video-hdr-20260918`. 
  - A control copy of the detached header:`v140-fg-compare-20260921`, `xess143-compare-20260921-r1`, `dlss-recovery-baseline-20260920`, and desktop `out/owner-baseline`, `.codex/worktrees/p0-p1-r53-20260927`(Codex).
  - It is up to the user to decide whether to clean it up.

## 6. How to use branches later

- `main` It's the only main line. In the future, small bugs and functions of 2.0.0 will be released separately. `main` Open a short-lived branch (such as `codex/fix-xxx-date`), close it after acceptance `main` and delete the branch name.
- "Multiple stage aliases for the same commit" are no longer preserved. Use in stages `checkpoint/*` tag (existing `checkpoint/ui-mig-*` remain still).
- Push, GitHub Release, and Runtime Pack uploads still require separate authorization in the conversation.
