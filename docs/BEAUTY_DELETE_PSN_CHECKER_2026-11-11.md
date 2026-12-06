# List beauty deletion and PSNTools Account ID entry

branch `codex/beauty-delete-psn-checker-20261111`, baseline `3e179db`, including the previous round of masks and Patreon source code. Users continue to add fixes, and application building is still suspended.

- List beauty deletion must be submitted to the real-time engine, and the last layer can also be deleted, leaving visible cards in case of failure.
- Removed the fade-out callback for beauty deletion and kept the card visible when the deletion was rejected; added a directly clickable trash can button and retained the menu deletion.
- Remove the built-in PSN OAuth login/callback/refresh implementation, and unify the streaming and settings pages to open the user-given page through the default browser. `https://www.psntools.com/psn/checker`. Does not come with account or pairing information.
- Account IDs are manually pasted into existing pairing fields, continuing to support numbers and 8-byte Base64, host eight-digit pairing codes, device login PINs, wake-up and saved pairing retention.
- Does not clean historical authorization files or host files in user data. The current code no longer reads or refreshes old PSN licenses.
- Updated bilingual descriptions and historical source annotations; licenses and dependencies such as Chiaki, JSON, etc. that are still in use will not be deleted.

Acceptance records QML deletion and query button regression, old version reappearance, C++ syntax and multi-language checks respectively. The web page is automatically read and HTTP 403 is returned. It cannot be claimed that the site query or actual account login has been verified. Application, GPU and real host are not running.

Reports, logs, temporary files, and test entrances are located in `E:/项目/Veyra/{reports,logs,tmp,tests}/codex-beauty-psn-20261111`. 

## Check performed

- New QML deletion test 6/0/0: The remaining layers are visible after the middle layer is deleted in the menu, the last layer that is enabled/disabled is deleted by mouse click, and the card is still visible after the engine rejects it. PS5 Pairing Window Test 5/0/0: Query button routing, Account ID edit signal, old OAuth actions gone, existing host field retained; no QML warnings for both groups, using simulated bridging, no browser/real host requests.
- from baseline `3e179db` Controls for extracting old ProPage: 3 passed, 3 failed. The old version does not have a new direct delete button (two start and stop states); the card opacity=0 after refusing to delete. The reuse hidden after deletion of the middle layer is not reproduced in this comparison, and it is not listed as a confirmed root cause. The first old version comparison lacked the import of private components in the test directory, and the above results were obtained after completing the import; the log of the first failure was retained.
- MSVC `/Zs`: Chain, RemotePlay, QuickSmokeTests, ProfileStoreTests four translation units pass, no OBJ/application is generated; the relevant units enable existing actual project macros.
- Remove the old OAuth source code, header files, product target references, bridge declarations and calls, interface login status, and expired callback-specific assertions. Preserve native pairing store testing and full pairing protocol implementation.
- There are 2803 items in multiple languages, 0 are missing in Traditional Chinese/English/Japanese, and 0 are in wrong format placeholders. QML syntax and Git diff checks are logged per round; no app is built, C++ regression is run, or actual PS5 streaming is done.

Final retest specifies QML_DISK_CACHE_PATH to task tmp. This item was not specified in the first round. Qt's default shared cache C:/Users/123/AppData/Local/qmltestrunner was found to have a total of 72 files and 1,647,592 bytes. It was not recognized as exclusive or deleted in this round. See qt-cache.json for the list.
