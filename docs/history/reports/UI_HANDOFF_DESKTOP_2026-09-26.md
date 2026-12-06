# Historical handover plan: Front-end migration · Desktop-side takeover (2026-09-26, abolished)

> This file only retains historical desktop session records and may not be continued with fixed staging, old thresholds, or old commands. For the latest complete roadmap, see [2.0.0 Complete Upgrade and Recovery Plan](../plans/UI_V2_0_0_MASTER_PLAN_2026-09-27.md), see progress `UI_MIGRATION_EXECUTION_2026-09-25.md`;P0 first, and then prioritize the original R5.3, which includes the complete UI and new features. The current code security lock has not been released and unattended has not been restored this round.

# Front-end migration · Desktop-side takeover plan (historical content)

> This document is a handover document. The code base is at `C:\Users\123\Desktop\Veyra DLSS Video Player`, branch `codex/ui-qml-migration-20260925`, handover archive `checkpoint/ui-mig-wip-handoff`. 

## 0. Target (user’s original words)

> **"The front end must be done well. The current one can be said to be ugly and completely inconsistent with the design draft"**

The design draft approved by the user is in **`prototypes/ui-redesign-2026-09-25/`**. It is the only authority. The final interface should be consistent with it: layout, hierarchy, control style, spacing, animation.

**Don’t rely on memory or impressions to create an interface. Each screen must be made against the design draft and compared with screenshots. **

## 1. Environment and commands (all verified and available)

### Build
```powershell
# Build the Qt front end (CMake independent build directory, do not leave the product build tree)
& "C:\Users\123\Desktop\Veyra DLSS Video Player\scripts\build-qt-probe.ps1" -Targets veyra_qml_ui
```

- Build directory:`E:\项目\Veyra\build\qt-probe-20260925`
- Qt: `E:\项目\Veyra\deps\qt\6.8.3\msvc2022_64`(including windeployqt)
- The build will also `qml/` Copy next to exe

### Run and screenshot (**Key tools**)
```powershell
# Synchronize exe and QML to the running directory
$app='E:\项目\Veyra\tests\ui-qml-migration-20260925\qml-app'
Copy-Item 'E:\项目\Veyra\build\qt-probe-20260925\veyra_qml_ui.exe' $app -Force
Copy-Item 'C:\Users\123\Desktop\Veyra DLSS Video Player\qml\Veyra\*' "$app\qml\Veyra\" -Recurse -Force

# Take a screenshot of a certain page (using PrintWindow, you can take a screenshot even if the window is not at the front)
& 'C:\Users\123\Desktop\Veyra DLSS Video Player\tools\qt_probe\capture-window.ps1' -Page pro -Clip 'C:\Users\123\Desktop\Veyra DLSS Video Player\loop\local\fixed_clips\test_av_1080p.mp4'
# Output: E:\项目\Veyra\logs\ui-qml-migration-20260925\qml-shots\qml-<page>.png
# -Page Optional: home/min/pro/node/exp/set
```

**The pitfalls you have stepped on (all written in the script comments, don’t repeat them)**:
- use `CopyFromScreen` Taking a screenshot will capture the IDE or taskbar thumbnail, not the application window. **Required `PrintWindow`**(The script has been modified).
- `Get-Process.MainWindowHandle` A 136×40 taskbar preview will be returned. The script is changed to enumerate all top-level windows of the process and choose the largest one.
- Pass the path with spaces to `Start-Process -ArgumentList` It must be **quoted**, otherwise it will be opened and the application will report "the file does not exist".
- `.ps1` The file** must have UTF-8 BOM**, otherwise the Chinese path will be garbled `E:\椤guier\`. 
- Comments in PowerShell are `#` no `//`,use `//` will let `param()` Block failed.
- `$args` It is a PowerShell reserved variable and cannot be assigned a value.

### View design draft (browser)
```powershell
# Overview of design drafts
start "C:\Users\123\Desktop\Veyra DLSS Video Player\prototypes\ui-redesign-2026-09-25\index.html"
```
The design draft has 17 screens, see `board.js` inside `FRAMES` Table (**the only authoritative screen list**). The top toolbar can jump to any screen.

## 2. Current status (honest version)

### The part that can run (verified)
- All six pages loaded, **zero QML errors**
- Video can be played: log confirmation `video window 852x512 parent=true`, `opened 1920x1080`
- Screenshots of professional pages and minimalist pages looking at **structural pairs**
- The main window hosts the native D3D12 video window - 499/499 measured Present successes, 0.205 ms

### Known broken parts

**① `VGroup` Overlapping rows (most important, blocking three pages)**
The grouped rows on the right side of the export page and settings page are stacked in the same position. Measured data:
```
children=5  innerH=0  innerIH=0  groupH=6
  [0 y=0 h=50] [1 y=0 h=50] [2 y=0 h=50] [3 y=0 h=50] [4 y=0 h=0]
```
The children are individually highly correct, but **all `y=0`**, and the inner layout `implicitHeight` Yes **0** - The container is not doing layout.
`VAccordion` The same rows are arranged normally, so the difference is `VGroup` this container.
**I have changed it `VGroup`/`VCard`/`VRow` It went several rounds without being repaired, and the reason remains unknown. **
Minimal replica has been written but **not run**:`E:\项目\Veyra\tmp\ui-qml-migration-20260925\min\Test.qml`

**② There is almost no screenshot comparison** - only professional pages and minimalist pages.

**③ The interface is still rough**: the icons use emoji (the design draft is a linear SVG icon), the screen is missing, and the status is missing.

### Backend gap (determines how far the interface can go)

**This is a hard constraint, no matter how beautiful the interface is, it cannot be circumvented**:

| Plan item | state | Impact on the interface |
|---|---|---|
| S2.2 independent color correction pass (multiple instances) | **Not done** | Color adjustment in node mode cannot place the beginning/end of the chain. |
| S2.3 Orderable Executors | **Not done** | **Node mode is freely sorted, and the core selling points of the design draft are all empty** |
| S2.4 node chain operation | **Not done** | Depends on S2.3 |
| S2.5 Export completion | **Not done** | There are no exported queues, clipping ranges, bit rate controls, or custom resolutions. |
| S2.6 Completion of minor items | part | Audio output device, aspect ratio, thumbnail, playback position memory are not available |

**Engineering disciplines (project rules, must be followed)**: For capabilities that the engine does not have, the interface must **clearly state "not yet connected"**, and you are not allowed to draw a fake control that does not respond after modification. Existing QML is full of honest placeholders like this - don't delete them to create a fake interface.

## 3. Suggestions on working methods (for "the screen can be seen on the desktop")

1. **Prerequisite `VGroup`**: Run the minimum recurrence and locate it once. Stop guessing.
2. **Then work on the design draft screen by screen**: Open the design draft → View QML → Screenshot → Compare → Modify. **Leave comparison screenshots on each screen**.
3. **Only change one variable at a time**, take a screenshot immediately after changing. This was my biggest mistake last time - making three changes at once and not knowing which ones worked.
4. **Don’t change the interface without seeing it. ** You can see the screen, this is your biggest advantage, use it fully.

## 4. Priority

| priority | Task |
|---|---|
| P0 | build `VGroup` Overlapping rows (blocking three pages) |
| P0 | Screen-by-screen screenshot comparison, compare first `f-home` / `f-min` / `f-pro` / `f-node` Four main screens |
| P1 | Replace emoji icons with linear icons of the design draft (`icons.js` There are SVG paths to copy) |
| P1 | Fill in the missing screens and states (`f-min169` wait) |
| P1 | Professional page: chain bar single line without line breaks, instrument card supplementary mini line chart |
| P2 | Detailed comparison of export page/setting page layout after repair |
| P2 | Color page missing curve canvas, color mixer, color wheel, calibration, LUT (**requires new controls and may also require backend**) |
| P3 | Node mode: link routing, node pop-up, time-consuming bar |

## 5. Project red lines (must read `AGENTS.md`)

- **Do not delete user files**, do not submit SDK/DLL/models to Git
- **Don't say "not verified" as "completed"**: write "not executed" if it hasn't been run.
- The engine does not have the ability, the interface says "not yet connected", **do not make fake controls**
- Label each step as archive:`git tag -a checkpoint/ui-mig-xxx`
- Big product wrote `E:\项目\Veyra\`, do not scatter on the desktop

## 6. Key documents

| document | effect |
|---|---|
| `qml/Veyra/Theme.qml` | Design token, **value-by-value copied from the design draft `app.css`**, first look here to change the style |
| `qml/Veyra/V*.qml` | 15 components, one-to-one correspondence with the design draft CSS classes |
| `qml/Veyra/Main.qml` | Shell: page switching, top dock, video window rectangle calculation |
| `qml/Veyra/*Page.qml` | six pages |
| `qml/Veyra/DialogHost.qml` | seven dialog boxes |
| `include/veyra/ui/QmlPlayerBridge.h` + `src/ui/QmlPlayerBridge.cpp` | QML's only backend interface |
| `apps/veyra-qml/main.cpp` | Entry: Create/mount native video window |
