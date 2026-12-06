# Historical handover prompt words (2026-09-26, abolished)

> This document only retains the historical handover content, and you may not continue to operate according to the instructions in it. For the latest complete roadmap, see [2.0.0 Complete Upgrade and Recovery Plan](../plans/UI_V2_0_0_MASTER_PLAN_2026-09-27.md), please see the unified progress `UI_MIGRATION_EXECUTION_2026-09-25.md`. The full scope is no longer reduced to UI-only, but the current code safety lock must be explicitly migrated before P0 can be constructed in slices; the first project gate is still the original R5.3, and the old Goal will not be restored.

# Historical prompt for Claude on the desktop (not executable)

---

Front-end migration of Veyra DLSS Video Player requires you to make the Qt/QML interface consistent with the design draft. I'll explain the current situation first, please don't skip any section.

## Where are you

Code base:`C:\Users\123\Desktop\Veyra DLSS Video Player`
Branch:`codex/ui-qml-migration-20260925`
Handover archive:`checkpoint/ui-mig-wip-handoff`

**Read this file first, it writes all the environment, commands, pitfalls that have been stepped on and the current status: **
`docs/UI_HANDOFF_DESKTOP_2026-09-26.md`

**Mandatory rules for re-reading projects:** `AGENTS.md`(Red line: No fake completions, no fake controls, archive tags for each step, large product writing `E:\项目\Veyra\`). 

## Target

The user-approved design draft is in `prototypes/ui-redesign-2026-09-25/`, **It is the only authority**. The problem with the current QML interface is: **"ugly and completely inconsistent with the design draft"**. You need to make the 17 screens consistent with it screen by screen: layout, hierarchy, control style, spacing, animation, and icons.

See the screen list of the design draft `prototypes/ui-redesign-2026-09-25/board.js` inside `FRAMES` surface. Open with browser `index.html` You can watch it screen by screen.

## The most important thing: you have a screen, I don't

The last round was done by me (Claude in the terminal), and the biggest failure was that I couldn't see the interface for a long time - the screenshots captured were editor or taskbar thumbnails. So I have been blindly revising, and I have not been able to fix a single layout bug after more than ten rounds of revisions.

**Your biggest advantage is that you can see the screen. Please use it**:
- Every time you make a change, run the screenshot script and **look at the picture** before making a judgment.
- Only change one variable at a time, not three at a time
- Don't rely on reading the source code to infer "what effect it should have", **see the actual effect**

Screenshot command (fixed, can capture windows that are not at the front):
```powershell
$app='E:\项目\Veyra\tests\ui-qml-migration-20260925\qml-app'
Copy-Item 'E:\项目\Veyra\build\qt-probe-20260925\veyra_qml_ui.exe' $app -Force
Copy-Item 'C:\Users\123\Desktop\Veyra DLSS Video Player\qml\Veyra\*' "$app\qml\Veyra\" -Recurse -Force
& 'C:\Users\123\Desktop\Veyra DLSS Video Player\tools\qt_probe\capture-window.ps1' -Page pro -Clip 'C:\Users\123\Desktop\Veyra DLSS Video Player\loop\local\fixed_clips\test_av_1080p.mp4'
```

Build:
```powershell
& "C:\Users\123\Desktop\Veyra DLSS Video Player\scripts\build-qt-probe.ps1" -Targets veyra_qml_ui
```

## First thing: repair `VGroup` Rows overlap

The grouping rows on the right side of the export page and settings page are stacked in the same position. Measured data: each sub-item is highly correct, but all `y=0`, inner layout `implicitHeight` Is 0 - the container is not doing layout.`VAccordion` The same rows are arranged normally, so the problem is `VGroup` The container itself.

I changed it `VGroup`/`VCard`/`VRow` It has not been repaired for several rounds, and the reason is unknown.

**Minimum replication has been written but has not been run**, run it first and locate it once:
`E:\项目\Veyra\tmp\ui-qml-migration-20260925\min\Test.qml`
(can be used `E:\项目\Veyra\deps\qt\6.8.3\msvc2022_64\bin\qml.exe` run directly)

## The second thing: compare the design draft screen by screen

After fixing the above bug, do it screen by screen. **Every screen must leave a comparison record of design draft screenshots and implementation screenshots**.

Known specific gaps (not complete, you have to check it yourself):
- The icon uses emoji, and the design draft is a linear SVG icon (`prototypes/ui-redesign-2026-09-25/icons.js` There are ready-made paths)
- Professional page: The "Processing Order" chain bar of the design draft is **single line**, and now it has a new line; the instrument card is missing **mini line chart**
- Minimalist mode: The design draft is a control bar **across the lower edge of the screen**. Because the native video window is always overlaid on QML, I changed the bar to be below the screen. **The design draft states that it requires an "independent small window" to be able to do edge pressing** - This is a real problem. You can try to make an independent window, but first make sure that it will not increase the rendering delay.
- Missing screen:`f-min169`(16:9 state) etc.
- Color page missing **Curves Canvas, Color Mixer, Color Wheel, Calibration, LUT**
- Node mode: Missing links are connected, and nodes pop up when they are pressed.

## Hard constraints you must know

**There is a large chunk of the backend that has not been completed**, so many controls in the design draft have nothing to connect to:

| Unfinished backend | Block what? |
|---|---|
| S2.2 independent color grading pass | Color adjustment in node mode cannot place the beginning/end of the chain. |
| **S2.3 Sequable Executor** | **Free sorting of node modes - the core selling point of the design draft** |
| S2.4 node chain operation | Depends on S2.3 |
| S2.5 Export completion | Export queue, clip range, bit rate control, custom resolution |
| S2.6 Minor items | Audio output device, aspect ratio, thumbnail, playback position memory |

**Engineering disciplines (must be followed)**: For capabilities that the engine does not have, the interface must **clearly state "not yet connected"**, and **you are not allowed to draw a fake control that does not respond after modification**. Existing QML is full of honest placeholders like this - don't delete them to create a nice looking fake interface. This is a hard requirement of users.

If you determine that a control **must have backend support**, then clearly state "This requires backend X" in the report instead of pretending that it works.

## Delivery requirements

1. After each step is completed, mark the archive tag:`git tag -a checkpoint/ui-mig-<step>`
2. The report must be **truthful**: write "not executed" if it has not been verified, and "complete" is not allowed.
3. Screen-by-screen comparison requires **screenshot evidence**
4. When you encounter something that "can't be done", write clearly **why it can't be done** (lack of backend? Qt limitation?), don't be vague about it

## please do it first

1. read `docs/UI_HANDOFF_DESKTOP_2026-09-26.md` and `AGENTS.md`
2. Run a build + screenshot and **see with your own eyes what it looks like**
3. Open the design draft and **see with your own eyes what it should look like**
4. build `VGroup` bug (run the smallest reproduction first)
5. Then compare screen by screen, starting from the four main screens of Home/Minimalist/Professional/Node
