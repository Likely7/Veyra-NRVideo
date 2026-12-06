# When the selection box pops up, the text "shakes twice": the software draws the spring and stops when it reaches the end point (2026-11-06)

- **Branch**:`claude/menu-jitter-20261106`, working tree `E:/项目/Veyra/worktrees/claude-menu-jitter-20261106`. 
- **Baseline**: main `f1f8298`. 
- **Status**: Not committed, not merged, not pushed/Release.

**User request**: "Now when I click on the pop-up selection box, the text will always jitter twice. It looks strange. Let's see what the problem is."

**passing back and forth**:

1. The user first thought that this fix changed the spring animation, so he stopped it and asked to keep it as it is. The fix was therefore withdrawn once.
2. The user then corrected: "I made a mistake... Let's continue repairing! The repair effect is correct."
3. This article is the final result after restoration.

## reason

menu `VMenu` There are two animations when opening:

- Scaling from 0.9 to 1,450 ms, using `Theme.spring` spring curve;
- Move it up 8 px, using the same curve.

**The spring goes back and forth near the end point**: the curve rushes to 1.043 at 24%, back to 0.99 at 44.1%, 1.001 at 60.7%, and stops at 1 at 100%. So the zoom stops at about 87, 181, 266 ms across 1,450 ms.

**Software drawing puts text on whole pixels**:

- Software drawing is the default since 2.1.1. It rounds the abscissa of the text downward: as long as the text is a little to the left of the stopping position, it is drawn to a full pixel to the left.
- This is extrapolated from measurements: a scaling of 1.0001 is offset by −0.005 pixels and is drawn as −1; a scaling of 0.999 is offset by +0.05 pixels and is drawn as 0.

**The result of the superposition of the two**: The text to the left of the menu center line jumps to the left once in each of the two periods when the zoom is greater than 1, and the text to the right of the center line jumps when the zoom is less than 1. This is "shake twice".

**Why GPU drawing does not jump**: The same spring is only a smooth movement of less than half a pixel. 2.0.7 uses the same QML, and the interface is drawn by GPU, so there is no such phenomenon.

**Relationship with the fix on 2026-10-26**: What was fixed that time was a layout problem where the first line of text jumps from y=14 to 42 when it is first opened. It is not the same problem as this time, and the fix there is retained.

## change

**`qml/Veyra/VMenu.qml`**: 

- new properties `holdLanding`, use software to draw and judge:`vySoftwareUi`,or `GraphicsInfo.api === Software`. Writing method and `VIcon`, `ProAddLayerButton` same.
- When on, the scale and displacement on the interface stop at 1 and 0 after the spring reaches 1 for the first time.
- original `enter`/`exit` Transitions, curves, and durations remain unchanged; internal `motion.s`/`dy` The spring is still completely gone,`motionScale` The probe remains the same.
- Closing animation is not affected:`aboutToHide` Clear drop point markers from time to time.
- GPU drawing `holdLanding` is false, the screen is exactly the same as before.

**`tests/qml/quick/tst_menu_layout.qml`**: 

- New `test_open_spring_lands_once`, divided into two rows of data:
  - **This line of software**: Use the binding of the menu itself to confirm that the original value of the spring will still exceed 1.001; the drawn zoom and displacement will not cross the end point; the text will only approach, not move away, and will be consistent with the stopping position after landing; it will still shrink when closed.
  - **Another line**: off `holdLanding`, confirm that the value drawn is the complete spring.
  - Both lines check that the binding follows the rendering mode.
- `test_rendered_spring_text` What is captured is the screen under the specified zoom, so it is temporarily turned off during the screenshot. `holdLanding`. 

## verify

**Build**:`build/claude-menu-jitter-20261106`, as configured by main, the build step only copies QML.

**QtQuick test**, the environment is the same `scripts/acceptance/menu-amd-hdr-fix.py`: Windows platform, private temporary directory and configuration:

- The two menu tests all passed in five combinations:
  - Software 100%, 150%, 200%: 6 passes and 0 failures;
  - d3d12 100%, 150%: 5 passes each, 0 fails, and 1 item is skipped (the software-specific line).
- Full set of software drawing: 147 passed, 0 failed, 1 item skipped. The ones that need to be skipped are the screenshot directories. `test_rendered_spring_text`; It was run separately with the screenshot directory added, 3 items passed, and the text position changed with the zoom under 6-level zoom, indicating that the stopping logic was indeed turned off during the screenshot.

**Real program screen recording**:

- The program is a private copy of the 2.1.2 test package, only changed `VMenu.qml`(This is the only difference from main). Screen 320 Hz, zoom 100%.
- Use the injected probe to turn the "super resolution backend" checkbox on and off 3 times on the Pro page, ffmpeg `ddagrab` Record the menu area losslessly at 240 fps, tracking the words "DLSS SR" from frame to frame.

| Version | Software drawing | GPU drawing |
|---|---|---|
| original | 3 times at about 66–154 ms and 250–420 ms, shift left by 1 pixel and come back | Smooth, crosses the end point 0.2 pixels at about 100 ms, stops at about 250 ms |
| repair | The three times are all close together, about 50–67 ms. After that, only the fade-in is left, and −1 does not appear. | Same as original |

- In the first GPU repair video, the menu was closed about 250 ms after it was first opened, which was an accident. This fix does not work under GPU drawing; re-recording and opening it three times are all normal.

**Manual Entry**:`E:/项目/Veyra/tests/claude-menu-jitter-20261106/Start marquee repair test.cmd`. 

- Use private configuration, default software drawing. Start smoke test: exit code 0, log display software drawing.
- This entry must be pure ASCII: previous UTF-8 versions were in `chcp` After switching, it was read messed up by cmd.

## No verification part

- **Scale ratio**: The screen of the real program was only recorded at 100% zoom; the logic at 150% and 200% was only verified in the QtQuick test.
- **Other machines**: There is no actual measurement on the user's machine, RTSS or OBS compatibility mode. These two modes are also drawn by software and follow the same path.
- **Other Animations**: Dialog (`DialogLayer`, `VConfirm`), `VAccordion`, `VRise` It is also "spring + scaling/displacement", and there may be the same 1-pixel jitter under software drawing. No measurements were taken this time, and no changes were made.

## product

- **Reports and Receipts**:`E:/项目/Veyra/reports/claude-menu-jitter-20261106/`,include `FINDINGS.md`, `FINAL.json`, tracking results, probes and scripts.
- **Video**:`E:/项目/Veyra/tests/claude-menu-jitter-20261106/{base,fix}-*.mkv`. 
- **log**:`E:/项目/Veyra/logs/claude-menu-jitter-20261106/`. 
