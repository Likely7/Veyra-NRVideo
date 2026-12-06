# Interface code and responsibility boundaries

This round is a structural reorganization that maintains behavior, without replacing processing algorithms, configuration formats or public QML interfaces. The engine, pipeline, capture/decoding, audio, runtime and shaders are unchanged.

## C++: Stable QML entry, implementation separated by domain

`include/veyra/ui/QmlPlayerBridge.h`Continue to define the original properties, methods and signals.`src/ui/QmlPlayerBridge.cpp`Only keep startup, life cycle and polling wiring (about 640 lines);`src/ui/QmlPlayerBridge_p.h`Centrally save the original private state, internal shared declarations and stateless text conversion, not a new public API.

| Implementation file (src/ui/bridge) | Responsibilities |
|---|---|
| Hardware.cpp | Adapters, capability detection and caching, available backend selection |
| Capture.cpp | capture format/audio settings and asynchronous queries, screen capture and game mode wiring |
| RemotePlay.cpp | PS5/PC/Xbox streaming and controller control entrance |
| Playback.cpp | File/network playback, source opening and playback commands |
| Enhancement.cpp | NR/SR/AA/beauty and other enhanced parameter mapping and verification |
| FrameGeneration.cpp | frame generation backend, magnification, optical flow, display synchronization/VRR selection |
| Colour.cpp | Color correction parameter table, curves, LUT and color look |
| Subtitles.cpp | Subtitle loading/style synchronized with audio; GDI+ initialization still only has one instance |
| Recording.cpp | Real-time recording interface control and status release |
| Export.cpp | Image/video export settings, tasks and status |
| Chain.cpp | Process chain/node editing and preset operations |
| Preferences.cpp | Preferences, shortcut keys, component information and extended history/export line interface entrance |
| Status.cpp | GPU/stage time consumption, load and running status |
| View.cpp | Protection area, contrast and screen layout selection |

Each file is an independent compilation unit and participates in the build through an explicit CMake manifest. Stateful hardware caching, GDI+ initialization, and lifecycle ownership are not copied to header files; shared state layout and method bodies are maintained. For subsequent function changes, you should first find the corresponding domain file, and then decide whether you need to further dismantle the private state/service, and do not pile the implementation back into the startup file.

## QML: Dialog box independent, page reuse widgets

- `DialogHost.qml`(About line 134) Only do routing, masking and unified hosting;`DialogLayer.qml`Maintain original dimensions, animations, and native video occlusion contracts.
- Network/capture/PS5/PC/Xbox/screen entries are each in a named SourceDialog; subtitles, audio, save and manage presets each have one component. through explicit`dialogHost`and the capture page`legacyPicker`Rely on shared hosting and do not change dialog actions or control names.
- `DialogSection/Group/Note/TextField`It is a unified appearance widget.`DialogHost.VTextField`Compatibility names are reserved.
- `ProPage.qml`Dropped from 3213 lines to about 2144 lines. The audio and display panels are respectively`ProAudioPanel`, `ProDisplayPanel`, HDR coverage observation is still subject to page/tab/card visibility.
- The status bar, performance ball, presentation selection and layer button each have reused components with Pro prefix; old`ProPage.PerfOrb/PerfOrbs/StatusSummary/PresentationRows`When the entry remains compatible with the packaging, the node page will continue to be reused.

## Translation and verification

Translation Extractor Override`src/ui`Subdirectory and bridge private status headers; 2681 translations and their three-language content are consistent. Structural migration verification compares 681 bridge method bodies before and after migration method by method, and QML copywriting and objectName multiple collections are maintained.

Structural consistency is not a substitute for operational verification. This round also includes product builds, 16 combination/unit checks, 117 QtQuick items, four real renderer/preference launches, as well as software/GPU mode dialogs, professional tabs, preset restoration and playback checks. For actual results and failure handling, see [Execution Record](PROJECT_MAINTENANCE_EXECUTION_2026-10-27.md). 
