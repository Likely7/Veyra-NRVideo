# Project Compilation and Execution Records (2026-10-27)

The user is explicitly authorized to perform all tasks 1–4 as per PROJECT_MAINTENANCE_PLAN_2026-10-27.md: product cleanup, branch/work tree collapse, document archiving, bridging and QML organized by responsibility. This authorization covers the historical "only plan/no deletion/no change of product structure" restrictions within these clear scopes; Lecram continues to be suspended, the running components/models/drivers and real configurations are not changed, and the assets are officially released and the corresponding source code is protected. Not pushed or published.

Construction on existing E disk tree, branches `codex/project-maintenance-20261027`, baseline main `7bf02d4`. Local integration back to main after build/return. Single Agent, MSVC build concurrency 2, each test ≤300 seconds; the product is on the same E disk.

## Continuation entry

- Hands-on/recovery checklist:`E:/项目/Veyra/reports/project-maintenance-execution-20261027`. 
- Git bundle, raw bytes of dirty files, retired product evidence:`E:/项目/Veyra/archives/project-maintenance-execution-20261027`. 
- Current reusable builds:`E:/项目/Veyra/build/claude-screen-recording-20261022`. 
- Keep the official version:`E:/项目/Veyra/releases` Official assets/source code in 2.0.7 and later; current 2.1.1 donors will be retained first.

## schedule

1. Current main baseline and processes rechecked; no running Veyra or build processes found.
2. All 609 references and 101 working tree states have been saved; 6 dirty trees and 516 states have original byte ZIP SHA verification one by one; source-before.bundle has been verified and all original references have been overwritten.
3. For retired products, first preserve scripts/configurations/logs/source code records and use EXE. The first preparation check found that six old builds contained runtime junctions and refused to be processed as ordinary directories; they have been changed to record link targets and prune without traversing. During execution, only verified link entries are deleted and their targets are never recursed.
4. The retired product evidence ZIP is 341,177,909 bytes, and 12,160 files are saved and verified by SHA one by one; cleanup_native.ps1 reviews 54,827 file identities/mtime/size and deletes 43 directories, and the E volume is idle by 24,123,240,448 bytes. This is the deletion phase reading, and the overall net change is additional.
5. retire_native.ps1 first checks each tip of the bundle, the actual HEAD/working tree status and the ignored list, removes 89 clean working trees on drive E, and retires 122 old branch references to the bundle. C drive trees with unique ignored content, 6 dirty trees, Lecram two lines and Codex hosted detached branch trees are retained; release tags and remote refs are unchanged. The initial JSON parsing case conflict failed before execution and was completed after changing to a case-sensitive Hashtable; no security removal was bypassed.

## Document completed

- 611 historical documents/original rules are moved into history; plans, reports, releases, rules, status and log classifications, PATH_MAP.json records old → new, and Markdown relative links are corrected. The 8 previously expired old running product links are clearly marked as retirement paths, and the originals are not forged; the current and historical links are checked for missing objects.
- The current root AGENTS is about 7KiB, WORKLOG is changed to a short log, CURRENT_STATUS only retains the current facts; README/DEVELOPMENT/ARCHITECTURE/BRANCH_ARCHIVE provides daily entry.
- Retain 10/20 user confirmations from the original document correction branch: NV memory growth has been resolved, and there are no problems in actual testing by AMD users; there will be no expansion of new hardware verification in this round.
- Historical guard/start and GPL corresponding source code/running components are retained, and the desktop shared Git library will not be migrated.

## Code completion and build

- QmlPlayerBridge.cpp is split from 9233 lines into about 640 lines of startup/life cycle wiring, original private status headers and 14 independent field compilation units; the public headers remain unchanged. The hardware cache is still a single definition, and the GDI+ initialization is still a single instance.
- DialogHost is split from 2277 lines into about 134 lines of routing, unified DialogLayer and various source/setting dialog boxes. Host dependencies are explicitly passed in; the original VTextField compatible entry is retained.
- ProPage has been reduced from 3213 lines to approximately 2144 lines, and the display/audio panel, presentation line, performance ball, status and overlay controls have been extracted, and the original ProPage compatible types and HDR observation visibility contracts have been retained.
- The translation extractor reads the bridge subdirectory and private header, and 2681 translations and three languages are consistent item by item; 681 bridge method bodies are the same SHA item by item, and the QML copy and objectName set are consistent.
- The first compilation found that the shared ensureGdiplus was still in the subtitle anonymous namespace and had been changed to private declaration + unique external definition; the method body was not copied or modified. After the fix, the product build passed in 52.7 seconds, and the subsequent 10-target build passed in 23.2 seconds. Logs logs/codex-project-maintenance-20261027/build-*.
- The automatic migration verification found that three objectNames were mistakenly changed by broad host replacement. They have been changed to rename only lexical identifiers, protected strings and member fields, and all original names have been restored. Finally, the QML/structure check passed again.

## Actual verification

- A total of 16 groups of run_checks.py passed; QtQuick passed 117/0 failed/1 skipped; UI/translation/repair contract, effect chain, asynchronous display query, preset/configuration, rendering/preview/geometry, capture capability and playlist checks all passed. The initial fixture of the Playlist missed the transmission of the new directory exit2. It was passed after being completed according to the tool contract, and the initial JSON was retained.
- ui-renderer-default.py has completed four real starts using a single task running directory and private configuration. The software/GPU/compatible restart and the selected SR model save and restore passed without QML errors.
- Finally, shell_check opens five tabs and ten dialog boxes in each software/GPU mode, and completes the 37% NR ratio preset saving → changing the value → restoring and checking that the effect is still closed, and there is no creation/binding error; the screenshot has been viewed. The entire process does not connect to the capture card or real streaming host.
- The software/GPU's two private configuration file playbacks actually rendered 290 frames each, exited at 0, had no QML/D3D errors, and the configuration sentinel was retained. There is no duplication of real card capture or NR/GPU full hardware inference/performance testing, and the relevant engines and runtime libraries have not been changed.
- The current status and final inspection of protection items, mainline integration and final space reading are in the same task FINAL.json; the follow-up will only close the document and will not expand the product scope.
