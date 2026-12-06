# Claude fixes local merge and interactive acceptance

The user requested "merge some fixes made by the current branch claude into main". Integrate as a complete fix branch that has not been recently merged; historical no-merge is overwritten by this explicit authorization. No new pushes, packages, releases or shutdowns.

## Source fixed

| branch | tip | final scope |
| --- | --- | --- |
| claude/vfg-20261010 | d3803ab | VFG input history, test diagnosis, and load prompts are retained when skipping the budget group; the rate downshift and continuous CUDA experiments have been withdrawn |
| claude/pipeline-20261010 | be834fd | Present statistics, duplicate/failure group pairing calibration, synchronization instructions; swap chain pre-experiment has been withdrawn |
| claude/freeze-fix-20261010 | d0694d7 | NVIDIA floating window/game plus compatibility, engine no progress diagnosis, limited wait to exit |
| claude/dedup-cadence-20261011 | 67574f2 | CPU screen content deduplication and bounded content rhythm; hardware decoding source retains the original content |
| claude/audio-reader-20261011 | 87ca1e5 | Independent file and audio reading packets, bounded queues, and disk reading blocking diagnosis |
| claude/elgato-hdr-20261011 | 147e76c | Elgato format/tone mapping and P010 mixed chroma range |
| codex/ui-smear-handoff-20261011 | 29e33df | Software icon/dashed line cropping, keeping local updates and 33ms statistics |

The detailed reasons, failures and boundaries of each branch can be found in their own records on the same day. Candidates awaiting confirmation of the actual card will not be promoted as a cure.

## Order and protection

1. main baseline 5ba186a; independent immutable archives/merge-claude-fixes-20261011/start.json and source-before.bundle protect 54 old working trees/496 dirty files and retain each source tip. Isolate worktrees/merge-claude-fixes-20261011 and all products in E:/项目/Veyra corresponding use subdirectories.
2. Merge --no-ff complete tips in table order to prevent selection and submission from missing negative optimization reverts. AGENTS/WORKLOG independent history append conflicts use a three-party union to retain records, and source code/translation does not use a union. The source code is automatically merged for the first time, and there is no source file conflict.
3. Review the common contacts: EngineController's deduplication/pairing/watchdog, EnhanceGraph's VFG/input range, QmlPlayerBridge's status/floating window, and software UI's clip. It has been found that hangPreviousStatus read by the watchdog notification is destroyed before the watchdog member. The callback must be released after joining in the controller destructor to avoid exiting the race state.
4. Rewrite all changes and header file dependency closures, explicitly new Watchdog/DeckLink, MOC, catalog and YUV shader; check SHA and mark it truthfully when reusing verified immutable objects. The actual CMake configuration checks the new sources, test stack options and dependencies, and the configuration without turning off the function pretends to be the final GUI capability.
5. After merging, the directional coverage covers audio drag/resume/slow reading, content rhythm/60→30, Elgato color/capture contract, VFG GPU, setting rebuild/rollback/close items, life cycle, QML input layout, real GTA playback, software UI cropping and stuck diagnosis. GPU test is serial, without competitive load, and each process takes ≤300 seconds. Prioritize the reuse of existing test entrances and only add them when there are gaps in the common contacts.
6. Keep VTelemetryValue SHA, default GPU priority, and withdraw existing SR experiments; check DLL/SDK/model and original test package file-by-file SHA, and the real configuration remains unchanged. Record all failures and fix them before passing.
7. After the test passes, freeze the integration tip and merge main --no-ff to confirm that the complete Git tree is the same; the document records the source code/build/log/field boundary. The source branch/other working trees are not changed or deleted; the local main is finally clean, and the checkpoint/bundle/final receipt is preserved.
