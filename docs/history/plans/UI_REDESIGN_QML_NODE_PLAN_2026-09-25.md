# Historical plan: Veyra interface redo plan (not executable)

> This document retains the identified design requirements and revisions and is evidence of requirements and is not a legacy construction queue that can be directly executed. 2026-09-27 For the latest complete roadmap, please see [2.0.0 Complete Upgrade and Recovery Plan](UI_V2_0_0_MASTER_PLAN_2026-09-27.md): Restore the complete UI and new features, R5.3 takes priority. The current code safety lock is still retained. Complete the new plan P0 first, and then construct according to the unified queue; do not directly perform the following historical steps, and do not equate UI-only stop loss with canceling the original demand.

# Veyra interface redesign plan: Qt Quick/QML, three pages and node mode (historical content)

Date: 2026-09-25
Status: Read-only research and projects. The product code has not been modified, Qt has not been installed, the program has not been built or run, and the browser prototype has not been started.
The plan still needs to be confirmed by the user; this document does not mean that it has been authorized for construction, merger or release.

> **2026-09-25 User supplement (covering conflicting content below)**:
> - Magpie only refers to its underlying effect chain (effect chain data model, parameter metadata, execution order), and the UI does not;
> - Use the latest version of Qt directly;
> - Added a new independent **Settings page**, which changes to minimalist/professional/export/settings;
> - Used for page switching `Sidebar.jpg` That kind of black icon bar, but not necessarily placed on the side, the prototype provides three floating positions: left/top/bottom;
> - The new logo already has a transparent bottom original (`C:\Users\123\Desktop\UI\new logo.png`, 1536×1024, with Alpha), the "transparent logo required" in §7 is invalid;
> - The browser design prototype is placed on the infinite canvas with a white background, and the position is `prototypes/ui-redesign-2026-09-25/index.html`. 
>
> **2026-09-25 Second round of user revisions (covering conflicting content in §3–§5)**:
> - The rounded corners of the window frame use the Windows default small rounded corners, and the video images are always at right angles (rounded corners will crop the screen);
> - Place the switching bar in the center of the top, shrink it, and hide it normally. The mouse will not pop up until it touches the top edge; click the logo to return to the homepage (select the empty status page of the video source);
> - The three film source entrances (capture card / PS5 / screen capture) on the homepage each have setting windows; subtitles and audio tracks each have detailed setting windows;
> - Added "Default page when opening" in settings: Home / Minimalist / Professional / Last;
> - Change "image quality" in minimalist mode to "preset", and only select the presets saved in professional mode; the screen will fill the window without leaving black borders around it;
> - **Professional list does not allow adjustment of the order**: Fixed to the existing link (super resolution → NR → Protection → HDR → frame generation), only NR layers can be added, and the new layer is inserted after the last layer of NR; keep the "Processing Order" bar and click to locate;
> - The color page maintains the existing color page structure (Light/Color/Curves/Color Mixer/Color Grading/Calibration/LUT), only changing the style and no longer adding effects;
> - **Node mode is an independent second mode**, not another display of the list: the picture is on top, and the node canvas is on the bottom; all parameters are adjusted directly on the node (refer to Blender); the node can be placed aside without being connected, and then dragged to the connection to insert, or it can be disconnected; multiple nodes of the same type can be added (such as one for color adjustment at the beginning and the end), and the type of problem is limited to one; the first version is still a single link.
> - Therefore, the statement in §5.2 and §6.1 that "list and node editing use the same EffectChain" is invalid: the two modes save configurations separately, and the engine side still uses the same chain description format for execution.
>
> **2026-09-25 Third round of user revisions**:
> - Minimalist mode is only for watching movies: the window is adapted to the video frame (no upper and lower black borders), and is completely black when there is no video source; half of the large rounded playback bar is pressed against the bottom edge of the screen; performance readings are removed; the top switching bar remains the same.
> - The reading at the bottom of the professional list must not exceed the window; the frame rate area first displays "Show fps" (the system needs to display the event, and the mark "Untested" cannot be obtained), followed by "Submit fps".
> - The frame generation page is based on existing software: DLSS frame generation up to 6X, Intel XeSS up to 4X; AMD FSR frame generation remains hidden; strict frame generation cadence (frame synchronization), optical flow source / AMD performance profile / motion estimation quality / content cadence, low latency queue, display synchronization, output cap (off / follow the monitor / customize any frame rate), Smooth Motion instructions.
> - Default: Save as pop-up window lists the content to be saved and names it; the management page can rename/copy/delete/set startup default. **List presets are completely separate from node presets. **
> - Node mode is an independent second set of links: switching requires confirmation, and switching back to the list restores the original settings of the list; nodes have all parameters (color adjustment including curves, color mixers, color grading, calibration, LUT); readings are displayed in the empty space at the bottom of the screen; each node is timed, and the color bar at the bottom splits the link time by node; nodes are automatically pushed apart after being put down without overlapping.
> - Export: Only select from presets (list or node preset), no longer set frame generation separately; code rate can be filled in arbitrarily.
> - Settings removes the capture card page; the capture card window "tempo" replaces the existing "limit input frame rate" (device frame rate, 0 = inherit format).

Prerequisite documentation: [`QT_QML_UI_MIGRATION_RESEARCH_PLAN_2026-09-24.md`](QT_QML_UI_MIGRATION_RESEARCH_PLAN_2026-09-24.md)
(Window integration and stop conditions are still valid, and this document expands on it to the overall revamp, effects chain revamp, and node mode).

## 0. One sentence conclusion

The order proposed by the user is: first make a browser prototype, then modify the link, and finally migrate the UI. This is the right direction. It is recommended to make three adjustments:

1. **Add a 1–2 day Qt window probe to the front. ** First confirm whether the Qt window can stably host the existing video window; if not, all subsequent QML designs will have to be changed, so verify it first.
2. **Link reconstruction is divided into two steps. ** In the first step, only the "effect chain data model + effect registry" is added, and the output is consistent with the current pixel-by-pixel; in the second step, the actuator is split, the sequence and the NR stack are released. The first step is low risk and the new UI must be based on it.
3. **The node mode is done last and is first limited to "single link free sorting". ** The real directed graph (DAG) such as branching and mixing will be left for later.

Reason: The minimalist and professional (list) pages do not rely on node capabilities and can be moved to QML first and delivered; node mode requires the engine to support variable order, which has the greatest risk. Put it last so as not to drag down the front.

## 1. Research facts (verification in this round)

### 1.1 Veyra Current Situation

| project | status quo | Impact on this program |
| --- | --- | --- |
| UI technology | Pure Win32 control subclassing, self-drawn with GDI+, background is DWM acrylic (`GlassMaterial.h`, `DWMWA_SYSTEMBACKDROP_TYPE=3`); no Direct2D and Qt | Whole replacement, not partial skin transplantation |
| UI scale | `AppShell.cpp` 1360 lines,`SettingsWindow.cpp` Line 1991, plus capture, PS5, screen capture, subtitles and other panels and about 20 header files | There are many functions to be migrated and a peer list is required. |
| model | The code is `Mode::Daily / Professional` Two kinds (`UiSessionState.h`); switching only moves the layout, does not re-open the source or submit the settings. | This "switching without touching the engine" rule continues to be retained |
| animation | only `WorkspaceTransition`, 240 ms smoothstep; delay about 390 ms during animation `ResizeBuffers` | The animation of the new UI must also comply with "Video area size changes cannot be frame-by-frame ResizeBuffers" |
| UI↔Engine Boundary | UI only calls `EngineController`, no direct reference `EnhanceGraph`. exception:`engine` is a global static object,`SettingsWindow` own `PresetStore`, a small number of rules are repeatedly implemented in the UI | The border is basically clean, suitable for wrapping with one layer `PlayerUiFacade` |
| Snapshot | `PlayerSnapshot` ~70 flat fields; UI polls every 100 ms / 250 ms, engine does not actively push | On the QML side, it is changed to "Update attributes according to differences" and does not copy the entire copy. |
| Set up submission | `requestSettings` Overall verification; revision+1 when video configuration changes; complete rollback if failed. "What changes need to be rebuilt" by `EngineController.cpp:855` A long list of handwritten conditions nearby determines | Change it to be automatically derived from the effect registry to avoid changing this string of conditions every time an effect is added. |
| reinforcement chain | `EnhanceGraph` is a class of about 2190 lines,`EnhanceGraphDesc` It is a set of Boolean switches, the order is hard-coded: SR→NR→Residual→(Video HDR)→FG, the low latency mode is NR→SR→FG | Both node mode and NR stackup require changing "fixed order" to "chain of data descriptions" |
| NR single instance | The entire graph has only one set of NR handles, parameter blocks and textures, and only one copy of the time domain history;`DlssNrRuntimeAdapter` The IAT hook is protected by the process global flag, and the comment states that only one adapter session can be occupied at the same time. | NR overlay requires engine modification, and it must first be verified whether an adapter can create multiple NGX features |
| color | Color grading and 3D LUTs merged into imported shaders | If the node mode allows moving "color" nodes, it needs to be split into independent passes. |
| Preset storage | Custom text format `VEYRA_PRESETS` v21, put in `runtime_local/`, migrate version by version (mode 6 → RTX VSR high-end is here) | Added JSON effect chain format, retaining the reading and migration of the old format |
| historical decision | "NR stack-up hold" (`WHOLE_PRODUCT_ISSUE_LEDGER_2026-09-22.md` Z1, `CURRENT_STATUS.md`); "Multiple NRs are not used in this plan" (`QUALITY_OPTIMIZATION_PLAN_2026-09-08.md`) | This time the user proposes to restore the NR overlay, which is a new decision and needs to be made clear by the user when confirming this plan. |
| Qt | No `find_package(Qt*)`, nor `.qml`;The Qt toolchain is not detected natively | You need to select the Qt version and installation location (placed according to rules `E:\项目\Veyra\deps\`) |

### 1.2 Magpie (SAOG0721 experimental branch)

Viewed commit: branch `experimental` latest commit `3841698348bfb246623d4acf791984c8b68a577b`; upstream `Blinue/Magpie` for `69d6105d56a74d9160716adb4359c3f80909f971`. Both are GPLv3.

- **Data Model**: A "zoom mode" is a sequence of ordered effects, each effect is recorded `{name, parameter list (float), scaling method (Normal/Fit/Absolute/Fill), scaling value}`, all exist `config.json` inside.
- **Strictly linear chain**:`Renderer::_BuildEffects()` Pass a texture through all effects in sequence. single `.hlsl` There can be multiple passes and multiple inputs inside, but effects cannot be branched or mixed. **Magpie does not have a node editor. **
- **Parameter metadata**: Parameters are used in effect files `//!PARAMETER`, `LABEL`, `DEFAULT`, `MIN`, `MAX`, `STEP` A statement from which the UI is automatically generated. This branch also adds:
  - `//!GROUP` grouping,`//!OPTION` drop-down options;
  - Rules to conditionally show or hide parameters (`EffectParameterRules.h`); 
  - "Changes require restarting to take effect" parameter queue (`EffectParameterRestart.h`). 
- **Interaction**: "Add Effect" selector searched by category; one card for each effect, parameters are placed in the pop-up panel; self-drawn drag handle sorting (not up and down buttons); parameters can be adjusted in real time on the toolbar, and the slider can be reset by double-clicking.
- **New effects added to this branch**:`DLSSNR_AI_Filter` Up to 3 serial passes, configurable for residual, anti-flash, optical flow (None/AMDOF/NVOF); and VSR/ denoising /HDR for DLSS SR/FG, XeSS FG, FSR2/3/4 and RTX Video.
- **UI Technologies**: UWP XAML (WinUI 2, XAML Islands) plus C++/WinRT. **Interface code cannot be directly ported to QML. **

**Can be moved**:
- The idea of effect "registry + parameter metadata";
- Conditional display and parameter annotation of "real-time/needs reconstruction";
- Category search-style adding effects;
- JSON storage format for linear chains;
- DLSSNR implementation of multiple serial passes (as a technical reference for NR stacking).

According to project rules, the source repository, fixed commits, licenses and changes of the transplanted code must be recorded in `THIRD_PARTY_NOTICES.md`. 

**What you need to do yourself**: The node canvas itself, and Veyra's D3D12 executor. Magpie uses D3D11, and the NGX connection method is also different.

### 1.3 Qt related capabilities (official documents)

- **`WindowContainer`(Qt 6.7+)**: You can put external native windows (`QWindow::fromWinId`) into a QML scene and synchronize position, size, visibility and cropping. The official statement clearly states: The embedded window is **always covered on the QML scene**. No sibling or sub-level Item can cover it. To cover it, you can only open another sub-window.
  [document](https://doc.qt.io/qt-6/qml-qtquick-windowcontainer.html) ·
  [Window embedding blog](https://www.qt.io/blog/window-embedding-in-qt-quick) ·
  [Example](https://doc.qt.io/qt-6/qtdoc-demos-windowembedding-example.html)
- **`Popup.popupType: Popup.Window`(Qt 6.8+)**: Menus, prompts, and drop-downs can be displayed as independent top-level windows. The appearance is still drawn by QML, so they can float above the video window.
  [document](https://doc.qt.io/qt-6/qml-qtquick-controls-popup.html) ·
  [blog](https://www.qt.io/blog/popups-and-menus-in-qt-quick-6.8)
- **QuickQanava**: Qt6/QML Node Library, BSD-3 licensed (GPLv3 compatible), minimum Qt 6.5.
  [storehouse](https://github.com/cneben/QuickQanava)

**The resulting version requirements**: at least Qt 6.8. The specific version is fixed according to the LTS at that time during the probe stage.

## 2. Overall visual direction

### 2.1 Tone

- **Background**: Removed DWM acrylic and translucent glass, changed to deep black with very light gradient. For example, from the top left `#101014` radial transition to `#08080A`, the brightness difference is controlled at 3–4%.
  - **Requires minimal noise or jitter**: Dark gradients on 8-bit displays are prone to banding.
- **Level**: Use "cards" uniformly:
  - background color `#16161A`, 1 px stroke `rgba(255,255,255,0.06)`, rounded corners 16–20 px;
  - Brighten the stroke when hovering; use accent color for the stroke when selected;
  - No need to blur large areas.
- **Text**: Use only three levels of transparency, 92% for primary text, 60% for secondary, and 38% for disabled or suggested text.
  - The font size converges to five levels: 12 / 13 / 15 / 20 / 28;
  - Use tabular figures for numbers to avoid jittery readings.
- **Font**: The package comes with open source fonts (such as Noto Sans SC / Siyuan Heidi + Inter, both OFL), which does not depend on whether there is "Microsoft Yahei" in the system.
- **Accent Color**: Keep the current orange as the only accent color; there are also semantic colors: success green, warning yellow, error red, and experimental purple. Node ports are colored by data type: SDR picture white, HDR picture amber, optical flow blue.
- **Icon**: Continue to use existing Lucide (ISC licensed), unified 1.5 px line width.
- **Logo**: New pixel handle logo for startup animation and top of sidebar. **Question**: Current `new logo.png` It is a 1536×1024, black background, 1.2 MB bitmap. A vector version (SVG) with a transparent background or at least a transparent PNG is required, otherwise the small size of the sidebar will be blurry and the halo will bring out the black background.

### 2.2 Reference picture correspondence

| Reference picture | What to take | Not taking anything |
| --- | --- | --- |
| `Sidebar.jpg` | Pure black narrow icon bar surrounds the rounded content area; icons are single color; selected items are circled with a background color | Pixel cloud background |
| `Professional mode.jpg` | The large video area is on the upper left, a column of information cards on the right, and a card strip on the bottom; the spacing and rounded corners between cards | Translucent information blocks superimposed on the video (see §7-1 for technical limitations); decorative instruments such as drone compasses |
| `Performance icon.jpg` | Vertical circular readout inside black "Fluid Groove" side label, gear below; circular progress plus percentage | Color wallpaper |
| `Node reference.jpg` | Capsule tabs at top; thin lines connecting cards; "timeline" overview of links | medical content |
| `Node reference (2).jpg` | Dot matrix infinite canvas; dark node card; left and right colored port points; Bezier connection; parameters placed directly in the node; output preview card on the right; floating toolbar at the bottom | Multi-person collaboration cursor |

## 3. Three pages and switching

### 3.1 Navigation skeleton

```text
┌──┬──────────────────────────────────────────────┐
│◉ │                                              │
│  │                                              │
│▶ │ Current page content (minimalist / professional / export) │
│⚙︎ │                                              │
│⇪ │                                              │
│  │                                              │
│──│                                              │
│♡ │                                              │
│⋯ │                                              │
└──┴──────────────────────────────────────────────┘
 56px black icon bar
```

- **Icon Bar** (56 px, solid black, reference `Sidebar.jpg`): 
  - The top is Logo, **Viewing (minimalist)**, **Professional**, **Export**;
  - At the bottom are **Settings** (Global Preferences, Component Page, About), **Support** (Communication Group/Sponsorship/Feedback), and **Diagnosis**.
- **Full Screen**: The icon bar is hidden, leaving only the full screen control bar.
- **Page switching**: The selected indicator block of the icon bar slides to the new icon with elastic displacement animation; the content area makes a "shared element" transition:
  - The video area is zoomed to the new position in place instead of fading out and then fading in;
  - The right panel and bottom card strips slide in elastically, and the cards appear one after another with a 30–40 ms stagger between them.
- **Switching Rules**: Following the existing convention, switching pages will not re-source, submit settings, or change revisions.

**Why not use the top tab**: In the future, there will be more and more functions. The vertical column can accommodate more entrances without occupying the width of the video, which is consistent with the reference picture.

**About naming**: It’s called Daily in the code, and it’s called "Minimalist" on the interface. The internal enumerations are renamed simultaneously to avoid inconsistency between documents and code.

### 3.2 Film source entrance (three pages shared)

"Open file/capture card/PS5/screen capture" is the **film source**, and the three **workspaces** of "minimalist/professional/export" are two different things and are not placed in the icon bar.

- **Minimalist page**: Place it in an empty state and in the "Source" button in the bottom column.
- **Professional page**: Place it in the source card on the upper left.
- **Export page**: Place it in "Select Input".
- Call the same source panel component in three places, do not write three copies.

## 4. Minimalist mode (watch movies/quickly start playing)

Keep the current layout: large screen with playback bar at the bottom. Words, buttons and status expressions have been redone.

### 4.1 Empty state (when there is no video source)

```text
            [Pixel handle logo, breathing halo]

   ┌──────────┐ ┌──────────┐ ┌──────────┐
   │ Open video │ │ capture card │ │ PS5 streaming │
   └──────────┘ └──────────┘ └──────────┘

   Continuing from last time: Elgato 4K60 · 1080p60 · YUY2 [Start ▶]
   Recent files: xxx.mkv yyy.mp4
```

- **"Continue last time"**: Give gamers one click to return to the last capture device and format, which is the core of quick play.
- **Three entrance cards**: When hovering, they float slightly and add a stroke light. After clicking, the corresponding panel pops up (elastic expansion).

### 4.2 Playing

```text
┌──────────────────────────────────────────────┐
│                                              │
│ Video │
│                                              │
├──────────────────────────────────────────────┤
│ ▶  00:12:03 ━━━━━━━●──────────── 01:45:10     │
│ 🔊━━ subtitle audio track [ image quality: balanced ▾] [ frame generation: 2X ▾] ⛶ │
└──────────────────────────────────────────────┘
```

- ** image quality capsule **: one-click gear `Off/Smooth/Balanced/Extreme/My Presets...`. The gears are just switching presets, but there is still the same effect chain behind it, which is interoperable with professional mode.
- **frame generation capsule**:`Off / 2X / 3X / 4X...`, only lists the magnifications actually available for the current graphics card.
- **Status dot**: The small dot on the left side of the capsule indicates the status: green = effective, yellow = in application, red = failed and rolled back (hover to display the reason). Replaces the current full line of technical text.
- **Performance Mini Ring**: Optional "Fluid Groove" label on the side, containing 2–3 rings, ref. `Performance icon.jpg`, folded by default.
  - Can display: GPU usage, enhancement time-consuming percentage of frame budget, software submission frame rate/target.
  - Each ring must clearly state what is measured, and "software submission FPS" cannot be written as the screen refresh rate.
- **Play bar interaction**:
  - Play/pause icon deformation animation;
  - The progress bar is bold and displays a preview when hovered;
  - The volume slider rebounds;
  - Button clicks have a compression scaling of 0.96.

### 4.3 Full screen

Keep auto-hide and Ctrl+L locked. The appearance of the control bar is consistent with the window mode. It must be an independent window covering the video. See §7-1 for technical instructions.

## 5. Professional mode

### 5.1 List view (default)

```text
┌──┬─────────────────────────────┬──────────────────┐
│ │ │ [ image quality ][ frame generation ][color][sound][display] │
│ │ Video │ ─────────────── │
│ │ │ Effect chain ▸ super resolution → NR×2 → HDR │
│  │                             │                  │
│ ├─────────────────────────────┤ ▾ super resolution resolution [on] │
│ │ Source 1080p60 │ Output 4K │ Performance │ RTX VSR · 4K · High │
│ │ Delayed Decomposition │ Optical Flow NVOF │ ... │ ▾ NR Layer 1 [On] ≡ │
│ └────────────────────────────┘ Original version · Strength 0.8... │
│ │ ▸ NR Layer 2 [On] ≡ │
│ │ [+ Add NR layer] │
│                                 │ ▸ RTX Video HDR    │
└──┴─────────────────────────────┴──────────────────┘
```

*At the top of the right inspector** is a row of capsule classification labels: image quality / frame generation / color / sound / display. **Presets** and **Screenshots** are to the right of the Inspector title bar. The export has been separated into pages.

** image quality page ** Solutions to "too much stuff":

- **Link overview bar**: A thin link overview at the top, such as "super resolution → NR×2 → HDR", style reference `Node reference.jpg` of connected capsules. Click on a section, scroll below to expand the corresponding card.
- **Accordion Cards**: One card per effect.
  - Title row: switch, name, one-line summary (e.g. "Original · Strength 0.80 · Live"), drag handle ≡, more menu (Copy/Delete/Restore Default).
  - After expansion: put the commonly used parameters first, "fine adjustment" and then collapse one layer; the experimental parameters have a purple "experiment" label.
  - Expand and collapse: elastic height animation, arrow rotation, content fades in and moves up slightly.
- **NR Stackup**:
  - "+ Add NR layer" At the end of the NR deck, the new layer pops up and expands from the button position;
  - Each layer is folded independently and can be dragged, sorted, copied, and deleted;
  - The upper limit of the number of layers is first determined by the engine capability (§6.4), and the UI is not hard-coded 4.
- **Disabled Items Retained**: Effects that do not support the current graphics card will still display the title and reason (such as "requires RTX 40 or above"), and will not disappear directly, making it easier for users to find.

**Bottom Card Band** Reference `Professional mode.jpg`, is a read-only instrument:

- Source information: resolution, frame rate, color;
- output size;
- GPU time consumption of each pass (inheriting the existing GPU timestamp);
- Software queuing and display events (following the 09-18 frame synchronization caliber);
- Optical flow backend.

The bottom card is only displayed on professional pages and is updated at 2–4 Hz.

** frame generation page, color page, sound page, display page**: Inherited `PROFESSIONAL_UI_LAYOUT_PLAN_2026-09-11.md` Approved categories and copy sheets will only be replaced with new card styles.

### 5.2 Node view (switching in professional mode)

There is a "List ⇄ Node" switch in the upper right corner of the professional page. After switching to the node view, the main area becomes an infinite canvas.

```text
┌──┬──────────────────────────────────────┬───────────┐
│ │ · · · · · · · · · · · · · · · · · ·│ Preview (Video)│
│  │ ┌────┐   ┌──────┐   ┌──────┐  ┌────┐ │           │
│ │ │Input ●──▶●│ super resolution │●──▶●│ NR 1 │●─▶●│Output│ │ │
│  │ └────┘   │RTX VSR│   │0.8 ▾ │  └────┘ │───────────│
│ │ └──────┘ └──────┘ │ Select node parameters│
│ │ Right click: Add effect ▸ image quality / color / ... │ (Inspector) │
│ │ [Adapt] [Grid Adsorption] [Auto Arrange] [Undo] │ │
└──┴──────────────────────────────────────┴───────────┘
```

**Canvas Interaction**:

- Scroll wheel to zoom, middle key or space drag to pan, frame selection;
- Right-click to open the category search menu to add effects (refer to Magpie’s effect selector);
- Drag wires from ports to connect;
- Dragging a node onto an existing connection will automatically insert it;
- Double-click the node to expand the embedded parameters;
- Commonly used parameters can be adjusted directly in the node card (like `Node reference (2).jpg`), complete parameters are in the inspector on the right.

**Animation**: New nodes are flexibly placed; connections use streamer animation to indicate the "data direction", **only played during editing, and static during video playback** to avoid continuous consumption of the GPU.

**Fixed Node**: The input node is on the left and the output node is on the right. Neither can be deleted. The frame generation is placed in a dedicated slot before the output and cannot be placed in the middle (see §6.3 for the reason).

**Where to place the video** is the biggest design issue for node views, see §7-4. It is recommended to dock a fixed "Preview" panel on the right side to display the real playback screen. Below is the inspector for the selected node; the preview panel can be resized using the divider bar, or it can pop up as an independent window.

**The first version only allows a single link**: There is only one path from input to output, which can be ordered, inserted, deleted, and bypassed arbitrarily. Branching and two-way mixing are not allowed; the UI prompts "Mixed nodes will be supported in the future".

- **Reason**: A single link can be mapped back to the list view losslessly, and the two views always edit the same data; branching requires the executor to support multiple inputs, and the GPU overhead will also increase exponentially.
- **Illegal connection**: The connection turns red and the reason is explained, such as "frame generation must be the last step" and "cannot be connected after HDR output. Only SDR effects are supported."

**Relationship between the two views**: List view and node view are the same `EffectChain` two display modes. Node coordinates are saved as "layout metadata", and dragging nodes does not commit settings or add revisions.

## 6. Link transformation (laying the foundation for node mode and overlay)

Principle: The decoding, audio, capture, PS5, Present, frame synchronization, and export encoding links will not move. Only change `EnhanceGraph` Internally "how effects are described and strung together". Each step must be compared pixel by pixel with the output before transformation.

### 6.1 Step one: Effect chain data model + effect registry (does not change behavior)

- **`EffectChain`**: an ordered `EffectInstance` List, each item contains `{instanceId, typeId, enabled, parameters (by type), version}`;There are also global items, such as processing size strategy and HDR output.
- **`EffectRegistry`**: Each effect registers the following metadata (refer to Magpie’s metadata practice):
  - Name, category, icon;
  - Parameter table: type, minimum/maximum/step/default, grouping, options, display conditions;
  - Whether each parameter is "effective in real time" or "requires reconstruction";
  - Input and output capabilities: SDR/HDR, whether to change resolution, whether optical flow/historical frames are required;
  - Position constraints: must be at the end, at most one in each chain, mutually exclusive with whom;
  - Hardware requirements: RTX 30/40/50, AMD, Intel.
- **Bidirectional conversion**:`EffectChain` with existing `EnhancementSettings` Convert each other. Testing requires that all existing presets (including v20 mode 6 migrations) be "rolled over and back" exactly the same.
- **Automatically derive reconstruction conditions**:`EngineController` The reconstruction judgment is changed to be derived from the registry, replacing `:855` Nearby handwritten list. The old list is retained for comparison testing and then deleted after alignment.
- **Storage**: Added JSON default format (`veyra.chain` schema v1), reserved `VEYRA_PRESETS` Reading and migration for v21. Node layout is stored separately.
- **Benefits**: New effects in the future only need to "register metadata + implementation pass", and the list view, node inspector, preset storage and reconstruction judgment will all automatically follow. The UI no longer has to hand-write a bunch of controls every time. This is the root cause of the current UI becoming more and more messy as it changes.

### 6.2 Step 2: Executor splitting

- **Remove pass**: Put `EnhanceGraph` Each pass hard-coded in it is separated into independent ones. `IEffectPass`, the unified interface is `create(size, format)`, `execute(command list, input, output, frame context)`, `reset()` and GPU timing.
- **The order will not be changed in the initial stage**: The actuator is first assembled in strict accordance with the existing fixed order. The output pixels, GPU time of each pass, reset behavior and logs must be consistent or within the recorded error compared to before the transformation.
- **Re-opening sequence**: After passing the verification, you can press `EffectChain` The order is executed, and the illegal order is directly rejected and rolled back during the submission phase.
- **Color Independent**: Colors/LUTs are now merged into imported shaders. Only when the user moves the color node out of the starting position, an independent pass is required; the default position continues to follow the merge path, and the performance remains unchanged.
- **Unchanging rules**: The reset rules (clear all history of seek, source change, resize, scene cut, etc.) are changed to be executed one by one for each instance on the chain; the export continues to freeze a chain snapshot.

### 6.3 Sequence constraints (node patterns must also comply)

- ** frame generation (DLSSG / XeSS FG / FSR FG) is fixed at the end**: XeSS / FSR FG is originally in Present Sink, OSD and subtitles are synthesized after frame generation. This is the boundary specified by AGENTS and the node mode cannot break it.
- **Two orders of SR and NR** have been implemented (default/low latency). Other arrangements need to be verified one by one for image quality and temporal stability before being marked as "verified".
- **After RTX Video HDR** only effects that support HDR are allowed to be connected.
- **Allowed but unverified combinations**: Node mode can be released, but it must be marked "unverified" and image quality improvement cannot be claimed.

### 6.4 NR stack (separate technology and image quality probe)

This matter has been postponed before, and it is recommended that UI designers follow this, but **engine capabilities must first be confirmed with probes**:

1. **Ability**: Same `DlssNrRuntimeAdapter`(Global IAT hook, single occupancy flag) Is it possible to create 2–4 NR features and execute them one by one? If not, another way is to execute the same feature serially multiple times like the Magpie branch, but in this way the parameters of each layer cannot be independent and can only partially meet the requirements.
2. **History**: independent time domain history for each layer,`kReset` and anti-flash status.
3. **Cost**: GPU time and memory per layer. Can the 1080p internal processing of two layers be overlaid in real time? Is it feasible in 4K native mode? The results are used to determine how many layers are allowed for the default cap and live/export respectively.
4. ** image quality **: Is overlay really better, or will it be over-sharp, oil-painted, and flickering? Use the same material for 1/2/3 layer comparison, and the user will decide whether to expose this function based on the effect.

When probe fails: UI retains "NR layers" structure but caps it at 1, or only allows multiple layers in export.

## 7. Problems and risks (what users need to know)

1. **QML cannot cover the video window. ** Video is D3D12 drawn directly on a native child window. Qt officially states that embedded native windows are always on top of QML, therefore:
   - Translucent information blocks, rounded corner masks, frosted glass, etc. on the video `Professional mode.jpg` The superposition effect cannot be achieved with ordinary QML;
   - The full-screen control bar, subtitles, right-click menu, and drop-down box must be independent small windows. Menu classes available for Qt 6.8 `Popup.Window`;The full-screen control bar must be made into a separate transparent QML window, or the native one must be retained first;
   - Video rounding on the professional page: either accept right angles (video border, outline with card stroke), or draw a rounding mask in the final output shader. The latter will encounter the Present path, and although the changes are small, they must be accepted separately. **Right angle recommended. **
2. **Video area size animation. ** Every time the video window size is changed, the GPU queue must be cleared and then `ResizeBuffers`, will cause stutter. This is the existing practice of only moving/stretching during the animation, and then doing a real resize at the end. "Elastic animation" can only use short and restrained curves for the video area, and rebound cannot make the video become larger or smaller repeatedly.
3. **UI animations and enhancements compete with the GPU. ** Qt Quick only redraws when the screen changes, but long-term looping of glow, streamer, and breathing animations will make it redraw every frame. The rules are as follows:
   - The UI should be still while playing;
   - Key transitions are used in Animators executed on the rendering thread;
   - Performance readings are refreshed at low frequency;
   - "Reduce animation" is available in the settings;
   - Compare commit interval and GPU time when UI animation is on/off using the same footage.
4. **Where to place the video in the node view. ** Putting the video into the canvas (such as the output node) means that when panning and zooming the canvas, you have to keep moving/changing the size of the video window, and it will also be stuck by the node occlusion relationship; drawing thumbnails requires GPU→CPU readback, which is a restricted area of the normal playback path. Therefore, it is recommended: fixed docked preview panel + pop-up independent preview window, and only nodes are placed on the canvas.
5. **The greater the node freedom, the more test combinations. ** For each additional sortable effect, the number of combinations increases exponentially. Single link + constraint + "unverified" label is a controllable range; branching and mixing have to wait for the executor and testing to catch up.
6. **Changing the connection will trigger a rebuild. ** It may take hundreds of milliseconds to create an NGX feature, and the screen will pause briefly. Parameters are divided into two categories:
   - Real-time parameters: take effect immediately when dragging;
   - Structural changes (adding, deleting nodes, changing order): Submit after letting go, and it will display "Applying". If it fails, the entire set will be rolled back to the previous available chain.
7. **Two editors, one data. ** List and node must be edited in the same `EffectChain`; Presets, minimalist page image quality levels, and export freeze settings are also based on it. There cannot be "one set in node mode and another set in list".
8. **The boundary of the exported page after it is independent. ** The old plan said that "the project needs to be completed to still be able to be viewed during export". This round has not checked whether it has been implemented. You must confirm it before exporting the page. You cannot use UI hiding to pretend to be a background export.
9. **Full screen with HDR, OBS, multi-monitor. **After switching to Qt host, these must be retested:
   - Independent flipping qualifications;
   - HDR output status;
   - OBS window capture level;
   - Drag across DPI (U2 has experienced cross-screen freezes).
10. **Volume, launch and licensing. **
    - The Qt Quick runtime library increases by approximately tens of MB (in actual `windeployqt` The result shall prevail).
    - To compile QML when loading it for the first time, use `qt_add_qml_module` Precompilation and caching can alleviate this.
    - Most of Qt's modules are LGPLv3/GPL, which is compatible with Veyra's GPLv3, but they need to be checked module by module (especially special effects modules), dynamically linked, and written into `THIRD_PARTY_NOTICES.md`;You cannot use modules with commercial licenses only.
11. **The testing system needs to be rebuilt. ** Existing `veyra_ui_contract_tests`, `veyra_settings_layout_tests` etc. are for Win32 and need to be changed to:
    - C++ unit testing of Facade/Model;
    - Qt Quick Test page test;
    - Keep the automatic check of "UI operations do not trigger restart, seek, revision, graph reset".
12. **Two sets of UI during the transition period. ** Keep the old Win32 UI as a build option and fallback until the QML version is functionally equivalent to the old version, not removed in one go.
13. **Dark gradient ribbon. ** See §2.1, add jitter, and take a look at both real machine 8-bit and HDR desktops.
14. **language. ** All text from day one `qsTr`, there is no need to rework when making an English version in the future.

## 8. Phased plan

| Stage | content | Output / passing standards | scale |
| --- | --- | --- | --- |
| **P0 Qt window probe** | isolate branches;`qt_ui_probe` Target; Qt top-level window + `WindowContainer` Host existing videos `HWND`, then true `EngineController`;Test resize, full screen,`Popup.Window` Menu cover video, subtitle window, DPI, HDR status | Answer 5 questions in the 09-24 document; stop if there is repeatable degradation and take another route | Small |
| **P1 Browser Prototype** | Pure HTML/CSS/JS (no need for npm, download and open, or publish it as a private web page link for the internal test group to see); make minimalist, professional lists, professional nodes, export, settings and all transition animations; use real effects and parameter lists to make fake data | The user confirms page by page; freezes the design variables (color, spacing, rounded corners, font size, animation duration and elastic parameters), exports it to a JSON, and directly generates a QML theme later | 中 |
| **P2 Effect Chain Model + Registry** | §6.1 | All existing presets are consistent round-trip; reconstruction judgment is consistent with old and new; build + existing regression passes; **does not change any screen output** | 中 |
| **P3a NR stacked probe** | §6.4 | Whether multiple instances are feasible, cost table, and 1/2/3 layer comparison materials are left to the user’s judgment. | Small – Medium |
| **P3b executor split** | §6.2 | The pixel-by-pixel/GPU time under the fixed order is the same as before the transformation; the verifiable order is opened again; the stack is connected according to the P3a conclusion | big |
| **P4 QML minimalist + professional list + export** | `PlayerUiFacade` + `EffectChainModel` / `EffectCatalogModel`;Migrating features item by item (peer list includes capture, PS5, screen capture, subtitles, comparison, screenshots, presets, diagnostics, component page, support page); old UI retained as fallback | The functional equivalence list is all checked; UI command P95 ≤ 16 ms; additional submission interval for page switching ≤ 100 ms (inherited from 09-08 target, actual measurement required); HDR / full screen / OBS / multi-screen regression | big |
| **P5 Node View (Experimental)** | Canvas (evaluate QuickQanava first, if not suitable then write your own based on Qt Quick Shapes); single link editing; constraint verification; right-click to add; dock preview | Consistent with the list view in both directions; all illegal connections are intercepted and the reasons are given. | Medium – Large |
| **P6 Ending** | Remove old Win32 UI; Packaging manifest and licensing; Bilingual README | Separately authorized according to publishing rules | 中 |

illustrate:

- P1 and P0 can be executed simultaneously and are independent of each other.
- After P2 is completed, P3 and P4 can theoretically run in parallel, but it is recommended that P3b be merged before P4 or at least first to avoid conflicts caused by major changes on both sides at the same time.
- Each stage is completed in an independent branch, and the save point is opened first; the product is placed in `E:\项目\Veyra\` Corresponding subdirectory; merging main requires user acceptance.
- According to the rule of "move directly if there is a mature open source": Node Canvas gives priority to evaluation QuickQanava (BSD-3), parameter metadata, conditional display and effect selector reference and transplant the Magpie branch (GPLv3, see §1.2 for fixed submissions) as needed, and register the source item by item.

## 9. Decisions that require user confirmation

1. **Page**: Confirm that the three workspaces are "Minimalist/Professional/Export", and the film source (File/Capture/PS5/Screen) is used as the entrance to the three-page sharing and is not placed in the icon bar.
2. **Node mode range**: Will the first version only do single-link free ordering (recommended), or will it be branched and mixed from the beginning?
3. **Video in node view**: dock the preview panel + pop up an independent window (recommended), or have other ideas?
4. **NR Stackup**: Revert to the previous decision to "hold on hold" and do the P3a probe first before deciding on the upper limit (recommended)?
5. **Professional Page Video Rounded Corners**: Right angles (recommended, don’t touch Present), or rounded corners in the output shader?
6. **Accent color**: Continue to use orange, or change to a neutral color scheme with a white halo as the new logo?
7. **Dependencies**: Whether to accept the introduction of Qt 6.8+ (increased package body, LGPL module, need to be installed into `E:\项目\Veyra\deps\`)? 
8. **Logo Material**: Can you provide a transparent background or vector version of the new logo?
9. **Execution order**: Do you agree that the P0 probe goes first (in parallel with the P1 prototype), and then advances by P2 → P3 → P4 → P5?

## 10. Record of this round

- **Read Only Check**:
  - UI file structure,`EngineController` / `PlayerSnapshot` / `EnhancementSettings` boundary,`EnhanceGraph` Sequential and NR single-instance, preset storage formats;
  - Existing UI solutions (09-08 dual mode, 09-11 professional layout, 09-24 Qt survey) and problem ledger U1/U2/F1/Z1;
  - `C:\Users\123\Desktop\UI` Next 6 reference pictures.
- **Remote Read Only**: Read via GitHub API `SAOG0721/Magpie` (`3841698…`) and upstream `Blinue/Magpie` (`69d6105…`), not downloaded or built.
- **Online View**: Qt `WindowContainer`, `Popup.popupType` Official documentation and blog, QuickQanava repository instructions.
- **Not executed**: The code has not been changed, no branches have been created, Qt has not been installed, not built, and not run; all performance, HDR, OBS, and full-screen conclusions are risks to be verified, not test results.
