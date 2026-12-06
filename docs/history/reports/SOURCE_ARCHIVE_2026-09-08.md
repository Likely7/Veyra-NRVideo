# 2026-09-08 Source code archive

Target repository: [Likely7/Veyra-DLSS-Video-Player](https://github.com/Likely7/Veyra-DLSS-Video-Player). The user explicitly authorizes this source code upload. This record describes the scope of the archive and does not imply that the finished installation package or proprietary components are approved for distribution.

## The relationship between two histories

- The local development baseline is `c557d5f6237164610f323634594026ac7b7b42b1`, the complete development history is retained on the local machine `agent/veyra-v1-loop`. 
- After updating the README this time, retaining the existing remote GPL v3 LICENSE, adding this document and work log, a new local checkpoint will be created.
- The open source archive uses the same file tree, and the parent commit is only the one that exists on the remote end. `8556fc7e5c03797f557a955c0172ceacc2a0b0b5`;The local branch is named `codex/github-source-archive`, the target is the remote `main`. 
- The local development branch has a different commit identity than the public archive branch. The source tree is consistent, but the old local history is not connected to the public branch through merge; there is no need to rewrite or delete the local history.

This is done because there is a removed test video and local depth manifest among the 94 local historical submissions. The current 248 files do not contain these paths; ignoring the rules can only prevent new files from being entered into the database, but cannot make old submitted files disappear from history.

## Inclusions and Exclusions

Contains the current product source code, shader, test/build scripts, development documents, 23 Lucide SVGs and complete notifications, and GitHub's original LICENSE. README describes actual functionality, build dependencies, test evidence, and unfinished items.

Do not upload NVIDIA DLL/SDK, RenoDX add-on, FFmpeg binaries, test media, screenshots, run logs, personal configurations, build artifacts, or complete local history. No workflows for creating installation packages, GitHub Releases, or automatically uploading artifacts.

Existing development documents retain their historical content, including the status that has been subsequently revised, the local path and old submission number at that time; the current status is based on the README and the latest delivery report. local `logs/` The reference is not a public attachment, and the old local commit number is not guaranteed to be resolved in the public repository.

## Physical inspection and location of evidence

- `git status --short`, `git log`, `git rev-list --objects HEAD` and `git cat-file`: Clean initial workspace; checks 661 historical blobs, file types and restricted paths.
- Scan historical blobs for patterns such as common tokens, private key headers, and credential URLs, and only output paths/rules, not credential content; no matches were found this time. result:`logs/github-archive/preflight-audit.json`. 
- `gh repo view`, `git ls-remote` and readonly `fetch`: The target is a public warehouse where the user has ADMIN permissions, original `main` Only README and GPL v3 LICENSE.
- The root directory and staged NR SHA256 and RenoDX add-on SHA256 are consistent with the fixed identity; these files are not modified.
- Check README relative links, code fences,`git diff --check`, icon SHA256 and remote license raw bytes. Check the publicly submitted reachability history and file tree before uploading; check the remote HEAD, file tree and README blob after uploading.
- Original audit and final commit mappings remain in the ignore directory `logs/github-archive/`;The records themselves are not uploaded.

This is documentation and source code archiving work, and no build, RTX/NGX, capture card or performance testing has been re-executed. Recent real-world GPU Create / Evaluate evidence see [UI v4 Delivery Report](UI_CONTROLS_V4_DELIVERY_2026-09-08.md). Overall still Phase 7/needs_review.

## Subsequent synchronization

Continue local development to keep the original branch. Before the next upload, you should check the remote changes and the current source tree again, and add the checked changes from the public branch's existing history; do not directly merge the complete local development branch into the public `main`, also do not use `git push --all`, `--mirror`, `--tags` or force push.

This repository inherits the GPL v3 LICENSE that existed when it was initialized. Discussions of closed-source reuse in historical documents are within the constraints and records of that time, and do not change existing licenses on the remote end, nor do they add distribution rights for NVIDIA or other third-party components.
