# Qt Quick / QML front-end migration research and preliminary plan

Date: 2026-09-24
Status: Read-only research and projects; no product code has been modified, Qt installed, new programs built or run.

## in conclusion

Qt Quick/QML is suitable for high-viewing player interfaces: animation, layout, state switching and unified control styles are more direct than continuing to pile up Win32 controls. But it's not about reskinning existing programs. Veyra's D3D12 playback screen is bundled in a native Win32 `HWND` On the other hand, Qt Quick's QML scenes are drawn by Qt's window/scene graph system. If the two are to be stacked in the same window, the native window hierarchy must first be resolved; window parent-child relationships, size changes, and full-screen processes must also continue to meet the existing DXGI life cycle requirements.

There is no need to press the QML control on the video in the ordinary window: the playback bar of the current daily mode is just below the video, and the parameter area of the professional mode is on the right side of the video. The exception is full screen, where the video fills the window and the bottom control bar overlaps the screen and is automatically hidden. It is recommended that QML first take over the interface other than the video in the ordinary window, while retaining the existing native full-screen control bar and subtitle overlay; first verify whether the Qt shell can retain the hierarchy and life cycle of these HWNDs. Only when the full-screen control bar is to be changed to QML later, the QML coverage will be verified separately.

Prototype retention `EngineController`, `VideoPresenter`, `PresentSink`, decoding, audio and enhancement images. If an existing native full-screen control bar does not work reliably under a Qt shell, or if window integration causes repeatable rendering degradation, shell migration should be stopped and partial QML panels or the existing Win32/Direct2D route evaluated. We can't promise no impact on latency or stability at this time.

UI component flickering and video screen flickering are two types of problems. QML may improve the consistency of UI drawing and interaction, but will not automatically fix player scheduling, frame generation, or display synchronization issues; additional QML drawing may also increase GPU load.

## existing structure

- Projects are Windows x64, C++20, Win32, D3D12;`CMakeLists.txt` 中 `veyra` Is a Win32 executable target, currently no Qt `find_package`, QML module or Qt link configuration.
- `apps/veyra/ui/AppShell.cpp` Create the main window and multiple Win32 child controls. video controls `video` It is also a child of the main window `HWND`;Called when opening media `engine.open(video, ...)`, instead of handing the video frames to UI controls for drawing.
- `EngineController::open(HWND, ...)` Pass the video window handle to the playback side. current command interface and `PlayerSnapshot` Can be used as the basis for a new UI adaptation layer, but QML should not hold or call player internal objects directly.
- `PresentSink` Pass `IDXGIFactory::CreateSwapChainForHwnd` Bind the D3D12 queue's swap chain to the video `HWND`. When the window size changes, the rendering side will wait for the queue to be idle before calling `ResizeBuffers`. The existing code is also clearly documented: before swapchain is released, the target `HWND` must still exist.
- `docs/UI_DUAL_MODE_EXECUTION_PLAN_2026-09-08.md` The previously confirmed UI direction was to retain Win32 windows and video hosting, and improve control appearance with Direct2D/DirectWrite. This study is an evaluation of alternative routes to Qt Quick and does not automatically override this approach or authorize migration to begin.
- Problem ledger `U1` There are still acceptance boundaries for documenting UI fast scrolling, dragging, and high DPI overlays;`F1` The underspeed/frame generation flickering is listed as a player issue. Fixed UI framework not treating F1 as fixed.

## window integration route

| route | advantage | Main limitations | preliminary judgment |
| --- | --- | --- | --- |
| Qt Quick as main window, native video `HWND` as child window | QML manages the main interface other than video; the original video window and Present link can be retained | The parent-child relationship, Z order and life cycle of the video, existing native full-screen bar and subtitle window under the Qt main window must be verified | Recommended as the first prototype; ordinary windows do not require QML to cover the video, and the native control bar is retained in full screen. |
| Qt Widgets in the main window `QQuickWidget`,video `HWND` independently retained | Convenient for page-by-page migration, QML content can be used as a normal widget area to participate in layout | `QQuickWidget` First render to the off-screen texture and then synthesize, which increases GPU work; its transparent area cannot display the following content like a normal transparent widget; the Z order with the native video window still needs to be measured on Windows | It can be used in non-covered areas such as settings pages and sidebars; it cannot be assumed that it can be used as a floating layer above the video. |
| Wrap native video window outside Qt `QWindow`/`createWindowContainer` | Qt layout system manages the position and size of external windows | Qt official documentation states that the application is still responsible for the life cycle of external window handles; window containers have native window stacking restrictions. | Being able to manage geometry does not mean that QML can seamlessly cover videos. |
| Create a separate transparent QML floating layer window to cover the video | The full-screen control bar can also be migrated to QML | Possible changes to DWM compositing, independent flip eligibility, HDR/OBS capture, and full-screen performance; overlay and video may also be out of sync | Not a first-stage requirement; only prototype if you need QML full-screen bar |
| Change the video screen into part of the QML scene | QML layout and stacking are the most natural | Will change the D3D12/DXGI rendering and texture interop path, beyond the safe scope of "preserve existing playback screen link" | This round is not recommended as a migration solution |

Relevant constraints given by Qt official documentation:

- [QQuickWidget Performance Notes](https://doc.qt.io/qt-6/qquickwidget.html#performance-considerations): The scene will be drawn to the off-screen color buffer first, and then the textured quadrilateral will be drawn, increasing the burden on the GPU; the document also states that transparency `QQuickWidget` The normal widget below it does not appear as expected.
- [QWidget::createWindowContainer](https://doc.qt.io/qt-6/qwidget.html#createWindowContainer): native `QWindow` Containers are subject to window hierarchy and stacking constraints.
- [QWindow::fromWinId](https://doc.qt.io/qt-6/qwindow.html#fromWinId): The handle of the external native window is not transferred to Qt, and the application must ensure its life cycle.
- [QQuickRenderControl](https://doc.qt.io/qt-6/qquickrendercontrol.html): Off-screen rendering of Quick scenes can be controlled by the application, but this by itself will not solve the synchronization, shared resources and compositing issues with the existing D3D12 swap chain and is not suitable as a first experimental shortcut.

## Determining the impact on the playback link

If Qt is only responsible for control and window management, and the original video `HWND`, `EngineController::open(HWND, ...)`,D3D12 queue,`CreateSwapChainForHwnd` and Present calls remain unchanged, then the decoding, enhancement, audio clock, and per-frame video rendering code can remain unchanged. This makes "preserving the engine" architecturally feasible, but does not mean that window migration has no operational impact.

| risk | Influence mechanism | Solution Constraints/Prototype Checking |
| --- | --- | --- |
| `HWND` Rebuild or destroy in advance | The swapchain binding target is invalid, and records have proven that it will cause release problems. | Hold video after opening playback `HWND` The identity is stable; first stop and release the playback side resources, and then destroy the window; the mode switch does not restart the source or change the handle. |
| Video area changes continuously | resize requires queue drain and `ResizeBuffers`, which will take up playback time | QML animations do not resize the video host frame by frame; layout changes are merged into one final size submission, and existing resize throttling is inherited and verified |
| Full screen control bar and subtitle overlay video | UI in normal window can avoid video; full screen bar and subtitles require native overlay window to be above video HWND, Qt shell switching may change parent-child relationship or Z order | The existing Win32 overlay HWND will be used in the first phase; full-screen display, mouse hit, subtitles, and defocus recovery will be tested; QML overlay will be used as a subsequent independent option. |
| Standalone Qt draw load | Quick scenes increase GPU/CPU drawing and compositing work, potentially competing with D3D12 | No passing frame pixels or running enhancements in QML; small, on-demand state updates; compare commit intervals, GPU time, and dropped frames for the same media |
| Qt event loop and Win32 messages | `QApplication::exec()` Will become the UI main loop, existing Win32 window procedures and timers need to be migrated/bridged | Qt UI thread only handles UI; playback, decoding and file work remain in existing workers; UI thread is prohibited from waiting for GPU, decoding or exporting |
| HDR, full screen, DPI, OBS | The new host may change monitor recognition, window composition, or the level captured to | Individually verify HDR output status, cross DPI/monitor, full screen in and out, lock screen, OBS window capture and screenshots |
| Release volume and maintenance | Qt Quick runtime, platform plug-ins, QML modules and deployment tools added to the package; Qt components have individual licensing requirements | Determine the version, audit the module license and deployment files actually used, and then test the clean machine startup; do not copy the SDK and plug-ins from the development machine manifest into the official package |

## initial implementation phase

### 0. Protect the current baseline

Use the currently accepted version and the UI test as a comparison to save the actual media used, startup parameters, logs, program hashes and window behavior evidence. At least normal playback, pause/seek, daily/pro mode, full screen, HDR state, zoom/DPI and exit are covered. All comparisons use the same machine, the same media, and the same display settings; UI refresh performance and video submission metrics are recorded separately.

### 1. Isolation window prototype

in independent branches and `qt_ui_probe` Connect Qt Quick to the target without reconstruction `veyra_engine`. Prototypes must use real `EngineController` and real `PresentSink`, keep the same native video `HWND`, cannot be replaced by static images or QML video controls. Place QML controls outside the video rectangle in normal windows; retain the existing native control bar and subtitle overlay in full screen. Focused answer:

1. video `HWND` Whether the value remains the same from opening to stopping, and the life cycle covers the swapchain.
2. Whether the existing Win32 full-screen control bar under the Qt shell is still above the video, and whether mouse hits, auto-hide and subtitle overlay are normal.
3. Are resize, DPI, cross-screen, HDR and OBS window capture consistent with baseline.
4. Whether additional source reopening, seek, graph reset, Feature reconstruction or non-user request appear in the play log `ResizeBuffers`. 
5. Whether there is repeatable degradation in source frame submission interval, GPU/CPU time and dropped frames under the same conditions.

If you need to migrate the existing full-screen control bar to QML, add a set of full-screen overlay controls; this is not a prerequisite for ordinary window QML access.

Window and mode switching follow the temporary thresholds in the existing UI solution: UI command P95 is not higher than 16 ms, and single time is not higher than 50 ms; the additional continuous submission interval caused by pure UI layout operations under stable 60 source fps is not higher than 100 ms. Before comparison, media scene switching, user seek, enhancement setting changes and export competition must be excluded; these numbers are the goals of the original plan, not the measured results this time.

### 2. Establish UI adaptation layer

Only after the prototype is passed, add the narrow interface `PlayerUiFacade`:Will `EngineController` command as a UI action, add the required `PlayerSnapshot` Fields become QML properties/models. QML does not touch D3D12 resources, framebuffers, media decoding objects, or audio clocks, nor does it directly hold `EngineController`. Updates are merged on state changes and no full snapshot or diagnostic list is copied for each animation frame; playback control commands remain asynchronous and do not have the UI thread waiting for engine operations.

### 3. Partition migration and functional equivalence

First migrate the main frame, sidebar, settings page, status display and playback control in the ordinary window except the video rectangle. For full screen, the existing native control bar will continue to be superimposed on the video, and the subtitle overlay will also retain the existing implementation; later, the full screen bar can be replaced with QML alone and the results can be compared. If QML full-screen coverage is unreliable, retaining the native bar does not constitute a normal window migration failure, nor can the Present path be changed for coverage. Capture, PS5, subtitles, comparison, diagnosis, export and preference settings are migrated one by one and maintain the original command semantics, and their business logic cannot be rewritten in one UI rewrite.

### 4. Return and delivery threshold

Pass at least: play/pause/stop/seek, source switch, screenshot, capture connection, PS5, subtitles, compare/zoom, settings application failure rollback, HDR, full screen/multi-DPI, export life cycle, engine release during window closing; visual inspection covers small windows, normal playback, settings page, full screen, pop-up windows and light and dark status changes. Automatic checks confirm that UI operations do not increase source open, seek, set revision or graph reset. Report UI look and feel results and playback performance results without using UI test passes in lieu of actual card, HDR monitor or OBS acceptance.

## Stop condition

- Qt shell cannot be changed without changing `CreateSwapChainForHwnd` Hosting existing video HWND and native full-screen control bar with D3D12 present path: Stop shell migration and evaluate window architecture impact separately first.
- Changing the full-screen control bar to QML requires changing the Present path or getting the video frames into the CPU/QML image object: Uncheck the QML override option to retain the existing native bar; this does not prevent UIs other than video from continuing to evaluate Qt.
- Repeatable Present interval, GPU/CPU overhead, HDR, full screen or OBS regression appears in the actual measurement under the same conditions, and cannot be eliminated without changing the playback link: stop the whole shell migration.
- No reliable HWND hierarchy/input routing for normal window QML areas with video: limit QML to a standalone settings page or sidebar, and keep the Win32 playback shell, and re-evaluate whether it's worth migrating.
- The Qt version, deployment tools, actual running modules and license list must be fixed before official packaging; these audits have not been completed at present.

## Results and unfinished items of this round of inspections

- `git status --short --branch`:Start as `main...nrvideo/main`, there are no uncommitted workspace changes.
- Searching CMake and application configurations: There are currently no Qt builds or QML module hookups.
- examine `qmake`, `qmake6`, `qtpaths`, `qml`, `qmlscene` command, and `C:\Qt`, `C:\Program Files\Qt` Common directories such as: Qt toolchain not detected. This check does not prove that there is absolutely no Qt elsewhere on the machine.
- This round did not run CMake, did not install dependencies, did not compile, did not start the program, did not test Present/HDR/OBS, and did not change the engine or UI code.
- The next step requires the user to confirm whether to start an independent prototype; if so, first determine the available Qt 6 installation path and version, then create an isolated branch/target and build it according to the E drive product directory rules.
