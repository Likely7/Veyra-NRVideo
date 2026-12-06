# QML UI Target Subplan (Historical Recovery Scope)
Date: 2026-09-27
Status: For complete goals, see [2.0.0 Complete Upgrade and Recovery Plan](UI_V2_0_0_MASTER_PLAN_2026-09-27.md). This file retains the UI-only recovery record and is not the complete delivery scope; the original G/B/M01–M42 content is written in Git `53a2d31:docs/UI_FULL_GOAL_PLAN_2026-09-26.md` Evidence of fixed requirements.

R5.3 is restored as the first engineering gate of the new solution, subsequently covering R5.4/R5.5, full functionality, design, regression and official delivery; the old Goal is not restored. The current code security lock will continue to take effect and must be explicitly migrated through the new scheme P0 first. No code modifications, tests, or unattended operations have been started this round.

## Target
Deliver the QML front-end corresponding to the approved design draft: page, window, pop-up window, menu, animation, full screen, DPI, portal, and functional operations already exposed by the existing bridge are available. The backend processing chain remains as is, QML only reads status and issues commands through the existing bridge/facade; unexposed capabilities are recorded as interface gaps.

## work package
1. Boundary sealing: scope guard, branch/main/worktree records, QML and legacy build entry separation.
2. Bridge check: Confirm the fields, signals, commands and thread life cycles used by the page; only allow path adaptation in src/ui/Qml*.cpp, etc.
3. Page completion: home, minimal, professional, node, export, settings, capture/PS5/screen dialogs, preset dialogs, fullscreen overlays.
4. Behavior completion: page switching, drag-and-drop, playback control, menu, pop-up window, shortcut keys, export portal, setting save and restore; behavior must call existing capabilities.
5. Verification: QML-only tests, entry contract of the only run directory, QML smoke/U4 interaction and independent U5 17 frame design comparison.
6. Archiving and acceptance: Arrange the E disk evidence; after user acceptance, the old UI deletion and mainline integration will be decided.

## Work not performed by UI subtasks in this round
New algorithms, new shaders, new color chains, new export capabilities, new capture formats, new audio chains, new NR/FG multi-instance and performance fixes are outside the scope of this round of UI construction. The original confirmed upgrade requirements remain in `docs/UI_MIGRATION_MASTER_PLAN_2026-09-25.md` Section 2.1 and cannot therefore be marked as completed or product requirement cancelled. R5.3 is not a prerequisite for automatic page/UI testing, but multi-instance color correction upgrades that rely on it cannot skip its correctness and performance acceptance. Disables remixing it into the UI auto-execution queue.

## Stop condition
- scope guard failed;
- QML needs to modify the engine/pipeline to display certain data;
- The build entry, staging, or testing cannot prove that it is veyra_qml_ui.exe that is running;
- The design differences have not yet been located but are being passed through as an overall screenshot.
- Missing playback fixtures are not explicitly recorded as skipped, or skipped is treated as passed.
- Evidence comes from old run directories, legacy staging, or `veyra.exe`. 

Document facts and gaps after stopping, wait for new backend authorization, don't continue guesswork fixes.
