# 2.1.1 Final integration, reconstruction and release records

Users requested to merge the Claude software drawing branch, change the default super resolution model to RTX video super resolution, rebuild 2.1.1 and release it to GitHub. The main release retains two complete running packages, and the corresponding source codes for applications and dependencies are on separate pages; the group announcement is only a draft. For the accurate asset URL/status/server summary, see reports/codex-release-2.1.1-final-20261027/FINAL.json. This record does not infer completion of release before release.

## Source and implementation

- eae5fd9 merges claude/software-ui-default-20261026 normally, and the original history is retained; only the rules and WORKLOG append conflicts, and both sides are retained. Existing menu first layout, AMD HDR proxy/restore, display event query, etc. have not been rolled back.
- 6055656 unified new default SR is RTX Video SR high quality 4, the list/node is consistent; SR/NR is turned off for the first time. Explicit model selections such as saved 0/4/5 are retained, and AMD/Intel hardware initialization continues to use FSR.
- 09c7fa1 will explicitly select DLSS for the same-size DLSS exclusive test to avoid relying on the old default value; RTX Video SR retains the original same-size video recovery.

## Actual build and testing

scripts/acceptance/build-recording-handoff.py --task codex-release-2.1.1-final-20261027 --root this E-tree --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.1 --jobs 2; Main wheel --reconfigure passed in 90.3 seconds, orientation in 6.2 seconds, and GPU related in 12.2 seconds, all using the same current EXE. The receipt is in logs with task/build-*.

In the end, all 13 combinations passed, QML117/0 failed/1 skipped, translation 2681/missing translation occupied 0; NR model fixture passed after completing the output directory parameters, and the old failure receipt was retained. ui-renderer-default.py --task Same task --package-dir This NVIDIA stage has completed four real starts: default software/model 4, select GPU d3d12/old model 0, restart software/0 for compatibility, and software/old FSR5 again, all with SR closed. The screenshot of the settings page has been viewed.

menu-amd-hdr-fix.py gpu --task Same task: AMD test stand-in provider + actual D3D12 image 128 combination (108 HDR)/debug0; ABI and HDR color passed. The actual NVIDIA original NR+PQ HDR20 frame passed. The relative out directory in the first round was missing, causing JXR to write 0x80070003. The output directory of this task passed 13 seconds after being rebuilt, and the product was not changed. The AMD test surrogate results are not considered AMD HIP hardware inference results.

package-2.1.1.py stage/seal/cold --task Same task: the running component continues to use the 2.1.0 controlled donor, the NVIDIA50/AMD654 line identity is the same; PE2.1.1.0/dependency closure/model boundary passes. The new stage only updates this version of EXE/QML/Translation/Shader/Description, SDK/Configuration/Log/Test Media is not included in the user ZIP; application and unchanged dependency source code is provided according to a fixed hash. ZIP file-by-file SHA/CRC pass, cold start and remote release results are also shown in the final index.

## Catalog and Publishing

Work tree E:/项目/Veyra/worktrees/screen-recording-fix-20261022, source code construction branch codex/release-2.1.1-20261027. New package test-packages/codex-release-2.1.1-final-20261027, official archive releases/release-2.1.1-final-20261027; the 2.1.1 ZIP before reconstruction is not used as this asset. Old cleanup interception operations are not performed, other tasks/branches/dirty files are not deleted, and Lecram is suspended.

## 2026-10-27 2.1.1 Official release completed

Main normally fast-forwards to 2fecacf, and the atomic push to the main line and v2.1.1/v2.1.1-sources is successful. The draft uploads two complete ZIPs of the application source code, verification file, and main version; check that the server state/size/digest are all consistent. Read the draft's published-by-tag endpoint 404, read the correct draft by release list/ID, no duplicate creation/replacement. The refs audit confirms that nrvideo/HEAD is a symbolic reference following main; other old refs/100 and other working tree HEAD remain.

According to the release ID, first publish the source code page make_latest=false, then publish the main version make_latest=true, and releases/latest actually confirms v2.1.1. The anonymous HEAD of the two running packages/two source code assets are both 200, and the double QR codes in the text are 220 each. The identity of the old running component remains unchanged; for the final full value and test results, please see reports/codex-release-2.1.1-final-20261027/FINAL.json. Archive releases/release-2.1.1-final-20261027, group announcement 517 words, only a draft has not been distributed.

Main version: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.1; source code: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.1-sources. The release label is fixed at 2fecacf; this article only issues a receipt and does not change the released package. Old cleanup interception is not retried, old branches/dirty trees are retained, and Lecram is paused.
