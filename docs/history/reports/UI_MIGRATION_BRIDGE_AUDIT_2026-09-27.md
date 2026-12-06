# QML Bridge read-only audit (2026-09-27)

## Audit identity

- Branch:`codex/ui-qml-migration-20260925`
- HEAD: `53a2d31c6b34f74b7b6d2953ee2caaec63d44e1d`
- scope:`include/veyra/ui/QmlPlayerBridge.h`, `src/ui/QmlPlayerBridge.cpp`, `apps/veyra-qml/main.cpp`, `qml/Veyra/**`
- Methods: Read-only retrieval of Q_PROPERTY, Q_INVOKABLE, signals, and QML consumption points; no modifications to engine, pipeline, source, sink, media, shader, or CMake.

This audit only answers "what can be called in the new interface now and what is missing". It does not redefine the existing back-end capabilities of the bridge into UI migration work, nor does it turn the gap into a back-end construction task.

## Already have a real interface

| UI surface | Current bridge / QML entry | evidence and boundaries |
|---|---|---|
| Playback and film sources | `openPath`, `openUrl`, play/pause, stop,`seekTo`, `seekBy`, frame by frame, screenshot, drag and drop, recent files | `QmlPlayerBridge.h:473-507`, `Main.qml:216-223`;The command is executed asynchronously through facade/engine, and the UI does not directly obtain frames or GPU resources. |
| Film source status | `statusText`, position/duration, size, source FPS, rotation, aspect ratio, thumbnail generation | `QmlPlayerBridge.h:121-145,331-352`;Unknown values are kept unknown by bridge and are not guessed by QML |
| native video window | QML entry creates native video window, bridge receives HWND | `QmlPlayerBridge.h:461-471`, `apps/veyra-qml/main.cpp`;The video will not be changed to QML scene graph |
| NR/SR/FG and low latency | Set properties, FG backend/multiplier/strict mode/low queue, effect enabled status and status readout | `QmlPlayerBridge.h:62-67,164-187`;Only consume existing `EnhancementSettings`/facade, you cannot use UI migration to change the processing order. |
| color page | Color switch, parameter directory, grouping, read/write by name/reset | `QmlPlayerBridge.h:249-257,457-459`;The page only displays the exposed parameters of engine |
| Effect Chain/Node | chain, catalog, verification results, node mode; add, delete, move, enable, position editing | `QmlPlayerBridge.h:189-197,409-414,512-521`;Display notice when validator rejects, without bypassing constraints |
| Default | Apply, save, copy, rename, delete, set default, export default selection | `QmlPlayerBridge.h:200-212,241-247,523-531`;The default library already has branching capabilities. The UI only calls it and does not continue to expand the data model. |
| capture card | Device enumeration, device selection, Force SDR, vertical flip, start entry | `QmlPlayerBridge.h:94-107`, `DialogHost.qml:167-219`;Unexposed fields such as format/color/buffer are not forged |
| screen capture | Target enumeration, selection, refresh, start entry | `QmlPlayerBridge.h:103-107`, `DialogHost.qml:272-311`;Currently using the existing whole target capture capability |
| PS5 streaming portal | host, PIN, status and open dialog | `QmlPlayerBridge.h:114-116,304,320-323`;The dialog only consumes existing entries |
| Audio | Track enumeration/selection, volume, mute, audio offset | `QmlPlayerBridge.h:181-184,205-206,406-407`, `DialogHost.qml:331-429`;The output device still follows the system default |
| Export | Select path, single file/queue entry, pause/cancel, progress, count, ETA, encoding strategy, trim, SR target | `QmlPlayerBridge.h:214-240,499-507`;QML does not change exported executor semantics |
| Diagnostics and Components | Diagnostic reports, replication, component inventory, status warnings | `QmlPlayerBridge.h:88-92,537-541`, `SettingsPage.qml:270-336`;Show real report without handwriting "Loaded" |

## Confirmed gaps

The following items are current facts and are not back-end tasks to be completed in this round:

1. There is no engine/bridge status for subtitle tracks, external subtitles, font/font size/stroke/background/position/delay.`CineBar.qml:355-372` and `DialogHost.qml:314-328` Explicitly disable and prompt "Not yet connected".
2. There is no bridge interface for output device selection and stereo downmixing, and currently follows the system default device.`DialogHost.qml:393-429` Clearly marked.
3. There is no UI interface for PS5 encoding, request bitrate, DualSense forwarding, gyroscope calibration, and external network streaming details.`DialogHost.qml:245-269` Only existing host/PIN is retained.
4. There is no UI interface for screen capture mouse pointer, cropping, fill window, frame rate cap and capture method selection.`DialogHost.qml:288-311` Only use existing target enumerations.
5. `resumeCaptureSession()` Currently, only the prompt "capture session recovery has not been connected yet" is issued, and there is no action to reopen it.`src/ui/QmlPlayerBridge.cpp:963-980`;The homepage continue line cannot be counted as a recovery pass.
6. `openProjectPage()` Currently, only the prompt "Open project page has not been accessed" is issued.`src/ui/QmlPlayerBridge.cpp:434-437`;About page buttons cannot be counted as real page navigation.
7. Node presets can currently be saved and managed, but when the export executor encounters a node preset, it will prompt "The node preset has not yet been connected to the export executor."`src/ui/QmlPlayerBridge.cpp:1277-1283`;Export results from list presets cannot be extrapolated to node presets.
8. `displayFpsKnown` Fixed to false,`displayFps` Return 0.`src/ui/QmlPlayerBridge.cpp:191-195`, `ProPage.qml:312-313`; "Untested" is the correct result, and the submission FPS or source FPS cannot be used to pretend to display the refresh rate.

## U1 Conclusion

- U1 read-only inventory: **Passed**. There are already bridge capabilities and gaps registered.
- There is currently no need to modify engine/pipeline/source/sink/media/shader/CMake to complete QML pages.
- The behavior of QML when discovering a gap is fixed to: display the true unconnected state, save the log, and stop the interaction point; no false setters, default values, or second states may be added.
- If it is later discovered that the bridge itself has UI thread, signal life cycle or serialization errors, it is only allowed to be repaired within the QML bridge file, and the repair record proves that the calling target and engine behavior have not changed.

## Subsequent acceptance constraints

1. Run first in each round `scripts/acceptance/ui-migration-scope-guard.ps1`; Stop on failure.
2. U2-U4 only use `VEYRA_BUILD_QML_UI=ON`, `veyra_qml_ui.exe` and the same QML staging.
3. Any gaps cannot be "filled in" by modifying frozen links; additional back-end plans and authorizations must be opened if additional capabilities are required.
4. `displayFps`The four items of, capture recovery, node preset export and project page must maintain the fact that they have not passed/not connected in the acceptance report and must not be written as covered by the 2.0.0 UI.
