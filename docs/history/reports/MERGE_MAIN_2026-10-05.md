# 2026-10-05 Performance optimization and Claude field repair merged into local main

The user explicitly requested "merge to main first, and then there will be other fixes waiting for you to do". This time, only the inheritance repair submission, local merging, archiving and progress synchronization were completed. There was no push or release, and no new fixes were implemented.

## Merge results

- main working tree:`E:/项目/Veyra/worktrees/main-merge-20261002`. 
- Main before merging:`354b1c6e39ba0f62b2e6aac4c161f682dea9c2ff`. 
- Source working tree:`E:/项目/Veyra/worktrees/field-fixes-20261005`, branch `claude/field-fixes-20261005`, inherit HEAD `2dbf26c`,Include `codex/perf-nr-20261004` A complete history of performance optimizations.
- 29 unsubmitted documents were submitted as `6e9d8273c1d3ae5182d07cfec8c370b68bb4da23`, covering warm-up default off/set classification, capture cadence and power throttling, AMD NR normalization, libass ASS subtitles, GPU timing after graph reconstruction, and acceptance documentation.
- main is the source branch ancestor;`git merge --no-ff -m "Merge verified NR performance optimization and Claude field fixes" claude/field-fixes-20261005` No conflicts, merge commit `f7ced91d920f072fb9637e95811e701b7e1bd876`, the two parent commits are the main and source fix commits mentioned above.
- merge trees `b35201b90e1911da492f4aecf92ed59a41092d41` Identical to the source commit; subsequent main commits only update AGENTS/CURRENT_STATUS/WORKLOG/FIELD_FIXES/this merge record.

## Archives and Tags

Run: `merge-20261005T063850Z-1b5fef`. All new R&D products in this round are in `E:/项目/Veyra/`: 

- `archives/merge-main-20261005/merge-20261005T063850Z-1b5fef/`: Before merger `before.bundle`, `before.json`, the original byte ZIP, binary patch/index patch and SHA list were not submitted; the incremental bundle and final receipt were merged.
- `logs/merge-main-20261005/merge-20261005T063850Z-1b5fef/`: Command-by-command log, bundle verification, progress JSON and independent merge verification.
- `tmp/merge-main-20261005/merge-20261005T063850Z-1b5fef/`: Merge/verify fixtures and commit text, subprocess TEMP/TMP are also here.
- `before.bundle` SHA256: `15b44fccbd73f090d05c894b62035a34560ae0113059fdc6bc2660fc8a6f984b`. 
- `checkpoint/pre-merge-perf-field-main-20261005` → `354b1c6`. 
- `checkpoint/perf-field-branch-tip-20261005` → `6e9d827`. 
- `checkpoint/merged-perf-field-main-20261005` → `f7ced91`. 

## Validation and Boundaries

For verification that has actually been completed before the merger, see `FIELD_FIXES_2026-10-05.md` Section 6, the evidence is `E:/项目/Veyra/logs/claude-handoff-20261005/takeover-20261005T061823Z-1ad4ac/`: The existing build-6 is successful; the second version of NVIDIA ZIP CRC/1578 payload/1605 corresponding source code/123 running component is reviewed and passed; five related tests exit 0; about 45 seconds seven-stage real playback switching, cache hit and GPU timing passed. The main program SHA256 is `09b439d8faf4df121a0749b6eaaccf71de0b8c344d144feb1ea743cc7d973a14`. 

Use this round `py -3.11 -B <this round tmp>/merge-local.py commit-source|merge|tag-merge` Complete the operation,`verify-merge.py pre-docs-v2` Confirmed merging of parent commits/trees, cleaning of both target worktrees, and file-by-file SHA preservation of desktop and remaining 14 worktrees. The initial verification failed only because the directory folding in the desktop untracked state was different from the file-by-file enumeration caliber of the archive; the original failed JSON was retained and changed to the same `--untracked-files=all` After passing, no files were changed or byte assertions were relaxed. After the final document is submitted, the five allowed document differences, source code consistency, clean status and other work tree protections are verified, and the incremental bundle is verified.

There is no need to rebuild this time: there is no new product code, the merged Git tree is the same as the built/retested version; the historical build is not pretended to be this round of recompilation. No new runtime/SDK/model has been submitted; the existing test package remains unchanged, and the branches and working trees are retained.

Newly connected OBS after suspension, user capture card background issues, RX9000 real card, other RTX life cycles and optional size subjective image quality are still unchecked. Claude's original performance acceptance is still conditional pass; the local merge does not rewrite these conditions to pass. HDR/Dolby Vision PR, old Win32 deletion, push and release do not have this authorization.
