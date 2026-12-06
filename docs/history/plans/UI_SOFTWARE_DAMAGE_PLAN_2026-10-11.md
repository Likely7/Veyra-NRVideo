# Software UI scrolling afterimage, icon cropping and performance protection

Users requested to take over Claude's UI fix just now to avoid restoring the high-frequency UI drawing fallback of 2.0.4, and then added that the super resolution icon is not blocked after scrolling off the page. Only the drawing and cropping of OBS/RTSS software UI are modified; no changes are made to video, NR, frame generation, GPU priority, other Claude branches or real configuration. There is no new packaging/merging/pushing/releasing/shutdown this round.

## Take over facts and positioning

- Claude's session fea88e5a-198c-4f0f-b9db-ac275fa983ae was last actually located at 2026-10-11 14:54, and the quota was exhausted at 14:55. The original working tree only has main.cpp with unfinished edits: deletion of invalid environment variables, introduction of two Qt private headers, replacement fixes or builds not yet implemented.
- main baseline 5ba186a; independent branch codex/ui-smear-handoff-20261011. E:/项目/Veyra/archives/ui-smear-handoff-20261011/start.json Preserve 53 existing working trees, 496 uncommitted files, Claude's original patch, Git bundle and original package EXE. The old baseline/guard will not be changed.
- The current Qt6Quick.dll of Qt 6.8.3 does not implement QSG_SOFTWARE_RENDERER_FORCE_PARTIAL_UPDATES, and the old log claims that partial updates are turned off is not true.
- Fixed the Qt source code display software Shape RenderNode skipping the clipping but continuing to drawPath when the clip region is empty. The software RenderNode is different from ordinary Image/Glyph in handling empty damage. The actual production page has reproduced the residual, complete redraw and still draws the super resolution icon to the fixed head, indicating that simply expanding the redraw area is not enough to correct the cropping.
- 2.0.4 Fallback from continuous statistics animation following 320Hz screen drawing. It has been verified that VTelemetryValue.qml maintains 33ms bounded interpolation; historical GTA NR 6.964 → 6.559ms is not a gain in this round.

## final implementation

1. When software renders, VIcon generates an SVG data URI from the same Lucide PathSvg data, color/transparency, fill or stroke, and rasterizes it into a cached Image according to the screen DPR. The Qt normal Image node respects the parent clip and local damage; GPU mode retains the original Shape.
2. The dotted border of the "Add NR Layer" on the professional page uses the same software Image / GPU Shape branch. There is already a software rectangular path for VBackdrop in the Shape of other pages, so keep it as it is.
3. Delete the host's invalid environment variables and error logs, and record the actual drawing strategy. No Qt DLL modifications, new dependencies, QuickPrivate, new animation/draw timers or update/requestUpdate. QtSvg and qsvg plugins are already included in the original package.
4. Whole window redraw prototype withdrawn: In the same NR short test, the CPU increased from 0.197661 to 0.325101 CPU seconds/second, about +64.5%, and there is still a clipping out of bounds. Conditional redrawing and software Shape layer prototypes were also withdrawn; the layer also had an abnormal icon drawing position. Prototype patches/logs are retained for traceability, regardless of final approval.

## Verification and failure determination

- The private test EXE drives the actual Main/ProPage Flickable; the test driver is not compiled into the production EXE. 150% DPI, expand the first NR layer and three NR layers to form a real long list, 80 times 1.25px scroll; read the rendered window pixels through QScreen. QQuickWindow::grabWindow will be drawn automatically and cannot be used to prove that there is no afterimage.
- Compare the complete redraw reference triggered by resize after scrolling; also compare the fixed head before and after scrolling, especially check whether the super resolution icon is out of bounds after complete redraw. It is required that the pixel difference in the relevant area of the repair path is zero, the icon Image.Ready, and the two compatible paths are correct. GPU monitoring reading changes are recorded in separate areas without any artifacts.
- Use user GTA 4K video, original NR, internal 1080p, and normal GPU priority to do a short test in the same configuration sequence, recording the number of UI submissions, process CPU time, and NR GPU time. Actual read GPU scheduling class=2; does not increase priority to mask fallback.
- Keep VTelemetryValue file SHA. If continuous drawing is added, repeatable performance degradation occurs, or there are still icons out of bounds, correction/withdrawal will be made without reducing image quality in exchange for success.
- Each test process takes ≤300 seconds, and the build takes ≤900 seconds; the products are all in E:/项目/Veyra/{build,tests,logs,tmp,reports,archives}/ui-smear-handoff-20261011. Final check of the existing working tree, original package and runtime library. The actual measurement conclusion and the user field to be verified are recorded separately in the same round of REPORT.

## Fixed version basis

- [Qt 6.8.3 Empty clipping processing of software Shape](https://github.com/qt/qtdeclarative/blob/v6.8.3/src/quickshapes/qquickshapesoftwarerenderer.cpp)
- [Qt 6.8.3 Software RenderNode and damage processing of ordinary nodes](https://github.com/qt/qtdeclarative/blob/v6.8.3/src/quick/scenegraph/adaptations/software/qsgsoftwarerenderablenode.cpp)
- [Qt 6.8.3 Software rendering of damaged areas](https://github.com/qt/qtdeclarative/blob/v6.8.3/src/quick/scenegraph/adaptations/software/qsgabstractsoftwarerenderer.cpp)
- docs/STABILITY_EXPORT_PRIORITY_REPORT_2026-10-06.md
