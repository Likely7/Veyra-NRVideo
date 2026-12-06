# Joystick control panel

The Controller Mapping button for the capture card, PS5 stream, and Xbox stream will all open the right panel. The handle icon in the professional mode toolbar, full-screen control bar, and minimalist capsule can also open the panel. Ctrl+Alt+F1 is available when the mouse and keyboard are released.

## first time setup

1. Select PS5 or Xbox in "Connect", select the console after pairing or logging in. When viewing the screen with a capture card, select "Stream controller only".
2. Select physical controller or keyboard and mouse in "Method". When using a physical controller, the key and feel pages will be disabled.
3. Select Walk or Drive in "Keys". Below each controller key is the keyboard and mouse mapping of the current layout. Hover to see the complete primary and backup keys. Simply click on the button, the center of the joystick, or the direction arrows around it to enter the primary key. The backup keys are on the editing card below the picture. L3 + R3 and Xbox LS + RS are in the upper right corner of the image, and touchpad gestures, jog, menu rocker and half-throttle are in the "list". Esc cancels, Backspace clears. You can choose to migrate the original binding when hitting keys. Click "Try it" to view the input locally.
4. Confirm the mouse DPI in "Feel", and then adjust the sensitivity, horizontal and vertical linkage, smoothing, inversion and mouse control right joystick. Scoring, driving, curves and calibration can be expanded as needed.
5. Click "Start Keyboard and Mouse Control". By default, F1 releases, F2 opens quick search, and F6 switches between walking and driving. The actual key position is based on the current file. "Edit" in the quick search will open the current layout.

When the window is wide enough, the video gives way to the right. Panels in narrow windows can be folded into vertical strips. Drag the left edge to adjust the panel width from 380 to 520 logical pixels. While the mouse is controlling the game, press the release key shown on the panel to resume editing.

## Double rocker push inward and dead zone test

- The walking and driving layouts default to holding T and pushing the left stick to the right and the right stick to the left. Normal input resumes after releasing. The primary and backup keys can be modified in "Keys → List → Double joystick push inward", and F2 quick check will display the actual key positions. When the T of the old file has been used, the original binding is retained.
- Select landscape or portrait in "Feel → Game Calibration", then click "Return to game to start testing". When the camera is just moving, press space to save, and the direction keys will stop scanning for fine-tuning. Auto-calibration will rotate the lens for approximately 20 seconds. Both tests can be canceled by pressing Esc.
- "Advanced → Measure Input Latency" counts the time it takes for the joystick to be sent to the screen submission. When running frame generation, you can compare the readings with frame generation turned off and on.

## Fulfill the agreement

- Use an opaque Qt tool window that follows the main window. Position and size are updated together. When dragging the left edge, preview the width first and then apply it after letting go. The video area is only updated once.
- The panel, in-game tips, and quick fixes share controller icons, keycaps, and theme colors. The compact controller map always shows assigned keys, and longer combinations or alternate keys can be viewed by hovering; the list expands to complete primary and alternate keys. Interactive controls use visible keyboard focus and screen-reading labels.
- The layout inherits the existing archive JSON. New, rename, delete and save are handled by the input module. Changed keys to retain the old feel and unrecognized file fields. The keyboard and mouse are input into the panel window, and the game mode is still aimed at the video window.
