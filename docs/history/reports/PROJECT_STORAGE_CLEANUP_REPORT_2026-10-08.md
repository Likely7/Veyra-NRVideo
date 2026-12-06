# Project cleanup and main merge receipt (2026-10-08)

Currently VFG fixes have been merged into local main. During the actual deletion phase, **183.488 GiB (197.019 GB)** free space was added to disk E, and 48 sets of outdated builds and 56,889 duplicate files were all deleted successfully. Including the new preservation archive/scan list in this round, the net increase in the entire round is approximately **183.084 GiB**; the final available E disk is approximately **885.54 GiB (950.84 GB)**.

## Merge and source code

main from `96a7c8de36bc195240161de6814739ad810722f1` Fast forward to verified `71723e0249a17764696796fd204a6eb69d6da276`, including VFG downshift group budget and severe overload recovery detection and repair; the product Git tree is completely consistent with the candidate, and the original algorithm/runtime library has not been changed. The front and back labels are `checkpoint/pre-merge-vfg-next-20261008`, `checkpoint/merged-vfg-next-20261008`. Subsequent main submissions only record this round of authorization/scheme/report/WORKLOG, and the final HEAD is in the external closure.json.

Reuse verified candidate builds with no claims for this round of recompilation. The original SHA256 of 587 compilation inputs matches the isolated source code; the ten files in the main working tree are only different in CRLF/LF, and have been compared byte-by-byte normalized and Git tree comparisons. The relevant original records are in protected-files.json. Newly ran VFG setup/budget test **353 checks, 0 failures**.

This round does not include remote push, new Release, replacement of running components or repair of video memory problems; existing officially released assets remain unchanged.

## Reasons for occupancy and changes

The E disk project accumulation by path is **572.09→193.11 GiB**; the file storage after deduplication by file ID is estimated to be **367.20→183.25 GiB**. Shared hard links make the directory accumulation significantly higher than the actual storage, and the deleted 379.28 GiB logical files cannot be regarded as the actual release amount. The difference in volume available space is the actual recycling reading in this round.

The main reason is that the complete Qt/DLL/NR/VFG model directory is copied one by one and not completed in time. There are also dozens of old builds and a large number of pixel-by-pixel frame grabs. It’s not that the source code itself occupies hundreds of gigabytes: the source code working tree on disk E totals about 3.10 GiB, and all 35 working trees are retained.

The following table shows the logical GiB accumulated by path to facilitate positioning; the unique allocation of cross-directory hard links changes with the traversal order, and physical benefits are not calculated based on sub-directory ownership. GetCompressedFileSize/File ID is estimated not to include directory/MFT, and there is also a small amount of diagnostic writing in this round during the scan.

| Table of contents | Logical GiB before cleaning | Logical GiB after cleaning |
| --- | ---: | ---: |
| tests | 333.96 | 68.22 |
| test-packages | 73.75 | 34.99 |
| logs | 41.60 | 11.87 |
| verify | 31.45 | 9.05 |
| build | 24.60 | 8.00 |
| tmp | 9.77 | 3.72 |
| releases | 34.28 | 34.28 |
| deps | 8.55 | 8.55 |
| downloads | 5.95 | 5.95 |
| archives | 5.01 | 5.23 |
| worktrees | 3.10 | 3.10 |

The C drive desktop old repository, SDK/dependencies, user material/capture and old release directories are only inventoried but not cleaned; they still have existing build references, such as patched FFmpeg, Xbox dependencies and Chiaki source code. The original junction only records, does not follow, and does not delete. There were no read errors in two valid scans, and 408 reparse points were skipped.

## Cleanup scope and preservation

- Delete 48 old CMake build directories that are confirmed to be rebuildable and have no reparse point; retain VFG-next, official 2.0.6, AMD provider builds and directories that do not meet safe cleanup conditions. Archived 2,190 old product EXE/build parameters/source code snippets, ZIP 244,941,265 bytes, CRC and SHA256 review of each content passed.
- Test/Verification/History Test Package/Temp directory only deletes DLLs, models and translations with exactly the same SHA256 donor; the original bytes of the donor are not changed. Duplicate RGBA output in NR performance logs also retains a copy of the original byte and all original path mappings. A total of 658 canonical donors passed the verification after cleaning, and no new hard links were created.
- Officially released ZIP/source code, all working trees/original references, 495 uncommitted modifications, dependencies/SDK/original runtime libraries, and original user media retained. Standalone start with dirty-files.zip in archives/project-cleanup-20261008, start SHA256 `258ad5e5c4ff7fb67d2fceb73a744cce3bc1c9737a2d6d68f20190b783fa8834`. The main branch is only advanced according to user authorization; other references and workspaces are checked item by item.
- Official 2.0.6 NVIDIA/AMD full run directory, latest VFG full candidate/ZIP/source code, currently available builds and necessary investigation records retained. 57 release archives/binary identities, 587 build inputs checked against reserved donors.

**The old test directory is no longer guaranteed to run directly after the payload is deduplicated. ** Its only EXE, QML, configuration, script, normal log and output are still there; when you need to rerun, use delete-manifest.json Zhongyuan path → donor/SHA256 mapping to copy back the missing files, or rebuild the task-specific app from the same version ZIP. Old builds can be rebuilt from saved source code and build parameters, and old product EXEs are archived separately. Restore first when historical guard references a cleaned path or establish an independent baseline for new tasks without tampering with old start/guard.

## Run verification after cleaning

Use the retained complete VFG candidate, independent E disk profile/log/TEMP/CUDA cache, and do not copy the new complete running directory. Original GTA6 4K video, NVIDIA original single layer 1080NR, Medium VFG4, normal GPU priority: Actual GUI run **21.485 seconds**, exit0; NR internal size and valid VFG generation log passed, 26 Qt/codec modules were loaded from the candidate package, no ERROR/FATAL/QML errors. All candidate manifest payload SHA256 matches before and after running. This item only proves that it runs normally after cleaning. It is not a new performance comparison or long-term stability acceptance, and does not mean that the AMD real card has passed.

Orders and detailed receipts are all there `E:/项目/Veyra/reports/project-cleanup-20261008` and `E:/项目/Veyra/logs/project-cleanup-20261008`: audit.py snapshot/scan, plan-cleanup.py, protect.py prepare/verify, execute-cleanup.ps1 preflight and -Execute, post-cleanup-smoke.py. Checks absolute path/parent, mtime/size, active processes, archives and inventory SHA before deletion; only native PowerShell Remove-Item -LiteralPath performs deletion. Listing SHA256 `03277812bf9c67f6118437efae7ab906872d8b7143bf12b0d30dac514d230246`. 

## Failures and corrections during troubleshooting

First scan with Python 3.11 Windows DirEntry.stat, dev/ino/nlink is zero; logical count is available, hard link/unique store is invalid, not used for deletion. Changed to os.stat and required non-zero identity, re-done the before-fixed valid scan; first record retained for illustration. For the first time, the planner's directory-by-directory matching was too slow and terminated before a list or archive was generated or any content was deleted. It was changed to constant-time category indexing and then completely rerun. Asset Protection failed to directly compare the main CRLF checkout with the candidate LF original bytes for the first time. After finding out that only the end of lines of the ten files differed, it was corrected by double checking the candidate original SHA + main normalized bytes/Git tree; it passed without modifying the product or the original acceptance evidence.

Subsequent tests of the same version will be dedicated to the shared task app, and only profile/log/cache will be isolated for each use case; when the app needs to be modified, it will be temporarily copied and cleaned after use. This closing rule has been added to AGENTS.md to prohibit the permanent accumulation of complete run directories for each use case.

## Additional cache cleaning restrictions

After the main cleaning, verification, document submission and running short test are completed, finally try to delete this round `E:/项目/Veyra/tmp/project-cleanup-20261008` Cached native PowerShell command, rejected by auto-approval before process creation; tool returns only `blocked by policy`, for no further reason. The command was not executed, not retried, wrapped in another script, or bypassed by using another shell. The read-only check of this directory is 70 files / 10,015,907 bytes (approximately 10 MB) and is now reserved. This additional limit is separate from the aforementioned zero failure receipts of 48 builds/56,889 duplicate files successfully removed, and does not impact the approximately 197 GB of space that has been actually reclaimed.


## Subsequent desktop cleanup

After the user added "Clear the desktop too", the historical products of the Veyra project on the desktop were cleared with an independent baseline. The above "C drive only inventory" description only refers to the previous stage; the additional stage range, cross-disk archiving cost and actual recovery can be found in [Desktop Cleanup Receipt](DESKTOP_STORAGE_CLEANUP_2026-10-08.md), does not modify the previous stage list/baseline/receipt.
