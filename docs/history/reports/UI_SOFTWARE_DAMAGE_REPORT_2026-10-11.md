# Software UI afterimage and super resolution icon cropping repair record

The final production changes are only main.cpp, VIcon.qml, and ProPage.qml. In the OBS/RTSS software UI, the same icon path is first rasterized into a cached SVG Image, and the ordinary Image node handles parent cropping; the GPU UI retains the original Shape. Dotted line NR adds a border and is processed in the same way. Old invalid environment variables and misleading logs are deleted, CMake, engine, NR, frame generation, GPU priority, and runtime library remain unchanged; the 33ms policy byte of VTelemetryValue remains unchanged.

## Reasons and withdrawal

Claude only removed the old variables and added two private headers, not completing the replacement implementation. Qt6Quick.dll doesn't actually read QSG_SOFTWARE_RENDERER_FORCE_PARTIAL_UPDATES, so the previous "Partial updates are off" log is not factual.

[Qt 6.8.3 Software Shape](https://github.com/qt/qtdeclarative/blob/v6.8.3/src/quickshapes/qquickshapesoftwarerenderer.cpp) Skip setClipRegion and still drawPath when empty clip; [Software RenderNode](https://github.com/qt/qtdeclarative/blob/v6.8.3/src/quick/scenegraph/adaptations/software/qsgsoftwarerenderablenode.cpp) Empty damage is handled differently than normal Image. The actual full redraw still draws super resolution stars and arrows to the fixed head, proving that full-window redraw cannot solve clipping.

Full/conditional repaint and software shape layer prototypes have been withdrawn. Although NR did not slow down after completely redrawing the prototype, one pairing CPU 0.197661 → 0.325101 CPU seconds/second, an increase of about 64.5%, there are still icons out of bounds; the layer also has position abnormalities. The prototype performance.json and withdrawn-adaptive-repaint.patch are left as failure records and cannot be used as final evidence. Finally no private QtQuick dependencies, draw hooks, new timers/animations, update/requestUpdate or full window refresh every frame. The SVG plug-in is an existing dependency of the original package.

## Actual scrolling and cropping

scripts/acceptance/ui-software-damage-test.py pixels-expanded: real Main/ProPage, 1280×800 logical size, 150% DPI, 3 NR layers/first layer expansion, 80 times scrolling from 1.25px to 100px. The independent private EXE only adds a test driver; QScreen reads the rendered window and the screenshot does not trigger rendering. After scrolling, compare with the complete redraw reference at the same position, and use a fixed head to compare with the initial image to avoid mistaking "the redraw reference itself is also out of bounds" as success.

| Software path | Residual pixels in scrolling area and edges (maximum channel difference >10) | Fixed header changing pixels after full redraw |
| --- | ---: | ---: |
| Original OBS QML | 1237 | 209 |
| Fix OBS QML | 0 | 0 |
| Fix RTSS selection path | 0 | 0 |

All 37 visible icons are Image.Ready; manual checking of super resolution/NR/HDR icons, arrows and toolbar positions found no abnormalities. The RTSS whole window difference of 62 pixels comes from the independent GPU state area, and the relevant cropping area is 0. There are only 3/6 natural state updates in 3 seconds of idle time, and no sustained high-frequency drawing is formed. The RTSS test verifies the compatible path selection, without re-injecting the RTSS DLL or redoing the actual capture of OBS streams. Records: reports have the same name/pixels-expanded.json, clipping.json; PNG has the same name as each probe.json in logs/pixels-*-raster2.

## GTA 1080p NR performance protection

Performance-final is executed sequentially, user's original GTA 4K30 video, original NVIDIA NR, single-layer internal 1080p, intensity 1/style 0, picture control/SR/FG turned off, ordinary GPU scheduling actually reads class2. RTX5070/616.56, native 320Hz display environment. Each case has 40 seconds of effective playback and 53–56 seconds of wall clock; each case has 29 valid one-second front-end samples, and NR is the median of the one-second average. CPU refers to process CPU seconds/wall clock seconds (the time caliber of a CPU core), not the percentage of the entire machine or pure UI time consumption.

| path | NR GPU ms | NR change | UI submission times/second | Process CPU seconds/second |
| --- | --- | --- | --- | --- |
| Normal GPU UI | 5.919221 → 5.898998 | -0.34% | 35 → 35 | 0.265282 → 0.270664 (+2.03%) |
| OBS software UI | 5.863204 → 5.835594 | -0.47% | 38 → 37.5 | 0.258953 → 0.223809 (-13.57%) |

The video submission FPS of both paths is 30, not the physical display refresh rate. Ordinary GPUs use the original package EXE+QML to compare with the current EXE+QML; the software path uses the same current EXE, and only switches the original/new VIcon and ProPage to isolate this QML repair. The UI did not return to 320Hz; in this short test, no NR regression was seen, and the software CPU did not increase. A small difference in NR cannot be regarded as an algorithm benefit; nor can this difference in software CPU be generalized to mean that all machines are reduced by the same ratio. There is no masking the problem by increasing priority or reducing NR image quality.

Original evidence reports the same name/performance-final.json; logs the same name/perf-final-* commands, logs, 29 samples and GPU scheduling read are completely saved. Original NR SHA e16bcf15e16e13f527491cdf7845b2fe6521a738d8f7c9c721866a8496e1fc8e; Statistics QML SHA e88541114240fad417f7d1f08bde0b8236964ff7e9005c8fc8214743c006958b.

## Build, protect and limit

ui-software-damage-build.py: The actual CMake configuration passed; only main.cpp of this change will be rewritten, and the verified immutable engine/dependent objects will be relinked, and the whole project will not be pretended to be clean and rebuilt. 9 seconds to build, 8 seconds to build with standalone probe, old cache/library input SHA unchanged. Official EXE SHA bed99662e2be2dbde65fd41fd946cb5c4a627b42f50d305e0a47127e4356273a. The production EXE does not contain test drivers.

The first SVG regression found that sourceSize.height referenced the same group of sourceSize.width, causing a binding loop, which was changed to two independent DPR expressions; failed logs/pixels-fixed-obs-raster was retained, and finally raster2 had no binding loop. In the earlier expanded pixel test, the reference position was different due to inconsistent time points. The pixels-expanded-invalid-timing.json was retained and was not counted as passed. In the end, it was changed to take a screenshot after the scrolling completion callback and check that the contentY/contentHeight was consistent.

The original package of 1626 files passed SHA verification each time; the test used private app/data-dir, and the test Main injection was restored atomically. The old 53 working tree/496 uncommitted files will be checked separately with the main protection guard. No changes to DLL/SDK/models/drivers or real user configuration. All product E disks only have a private running directory that reuses the immutable original package with a hard link; there is no new user package, main merge, push or release. The corresponding verification source SHA, build receipt/immutable input and evidence SHA are in reports with the same name/validation.json, and the final commit/bundle/guard is in final.json.

The short-term test and production page recurrence repair of this machine has been closed; the feedbacker's complete overlay environment, different DPI/theme/driver, long-term operation and all playback entrances still require field return, and we do not claim that these have been accepted. NV video memory issues are not part of this fix.


This round of temporary cache cleaning was rejected by automatic approval: the PowerShell recursive deletion of target E:/项目/Veyra/tmp/ui-smear-handoff-20261011 returned blocked by policy, and the command was not executed. 560 files/80127256 logical bytes are reserved, retry is not bypassed, and the disk is not counted as released; cleanup.json records it truthfully. Repair, build, and acceptance results are not affected.
