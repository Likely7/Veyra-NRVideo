# Slow-motion delay test

**Settings > Compare with original > Slow-motion delay test** measures the real delay from a button press to the picture changing on the monitor, for the original Veyra and for this build. A phone films the controller (or mouse) and the monitor together in slow motion. Veyra finds each press and the first screen change after it in the clip.

This is the only delay number that covers both apps end to end. The original Veyra exports no timings, and PresentMon only sees the last step, from present to display. The clip covers the whole chain: controller, PS5, capture card, Veyra and monitor. Everything except Veyra is the same in both clips, so the difference between the two medians is the difference between the apps.

## What you need

- A phone with a slow-motion camera. 240 fps is good, and 120 fps works at half the precision.
- Something to prop the phone on. A hand-held phone shakes, and the shake looks like a press.
- The phone's own clip file, copied to the PC. Messaging apps, cloud shares and edits often convert slow motion to a 30 fps copy that repeats frames. The page detects repeated frames and warns about them.

## Filming

1. Put the phone where it sees the button you will press and a patch of the screen that changes, both sharp. Lock focus and exposure. On an iPhone, press and hold on the picture.
2. Choose a press whose result appears at once over a large area while the game camera is still. Opening the GTA map or the pause menu works well. Rest your thumb on the button and press sharply. With a mouse, film the mouse button.
3. Record one clip with the original Veyra and one with this build. Keep the scene, preset and window or fullscreen mode the same. Make about 15 presses per clip, one every 1–2 seconds, and close the menu between presses.

## Analyzing

1. Pick **Original** or **This build**, then **Import clip…**.
2. If the file declares less than 100 fps, the page asks for the real rate. Pick 240 (or what you filmed at) under **Camera frame rate**.
3. Drag a box around the button (**Button box**), then one around the part of the screen that changes (**Screen box**).
4. Press **Analyze**. The clip is decoded once on a low-priority background thread, using at most three FFmpeg decoder threads. Progress is shown, and you can cancel. It refuses to start during a PresentMon measurement, and a measurement refuses to start while it runs.
5. Check each trial. Its strip has one column per camera frame, with the button box on top and the screen box below. Orange marks the press and blue marks the first screen change. Move either mark a frame at a time, or reject the trial. If a clip will not analyze, count frames in any frame-stepping player and use **Add a trial by hand**.

The **Result** block shows each app's median and p95, and the difference with a 95% bootstrap range. The page reports a difference only when that range excludes zero and the difference is at least one camera frame. It asks for at least 10 kept trials per app, and 20 is better.

## How exact it is

- **Camera frames:** a trial counts whole camera frames, so it is good to ± one frame: 4.2 ms at 240 fps and 8.3 ms at 120 fps.
- **Monitor scanout:** the panel draws top to bottom. Where the screen box sits adds up to one refresh (5 ms at 200 Hz). Mark the same spot in both clips, and it cancels out of the difference.
- **Game frame pacing:** the PS5 runs GTA at 30 fps, so single presses spread over about 33 ms depending on when in the game's frame they land. The median of many trials evens that out, and the bootstrap range shows how much it still moves.
- **The press itself:** the press frame is the first frame where the button box leaves its resting look. A finger that moves slowly before the click shifts that by a frame or two. Press sharply, and use the strip to check it.

## How detection works

The code is in `include/veyra/diagnostics/SlowMoDelay.h` and is tested in `tests/unit/SlowMoDelayTests.cpp`.

- Each camera frame is reduced to two luma grids of at most 32 × 32 cells, one for each box. They are sampled in the orientation the preview shows, so phone rotation tags are handled.
- **Press:** "rest" is the per-cell median of the button box over the whole clip. A press is the first frame of a rise in distance from rest that reaches a robust threshold: the median plus 8 × 1.4826 × MAD, and at least 4 luma levels. The box must have been at rest for 40 ms before the rise. A release, or a bounce within 350 ms, is not a new press.
- **Response:** the threshold is set from the frame-to-frame change in the screen box over the 300 ms before the press. A response must beat the largest change seen there by 25%, so normal game motion is not taken for it. The search walks back over frames that already beat normal activity, which keeps a partially drawn first frame. The search stops at the next press or after 600 ms. A change in the press frame itself is rejected, since it means camera shake or a box that sees the hand.

## Files

These are written in the comparison session folder (`Documents\Veyra Compare\<session>\<original|fork>\`):

| File | Content |
| --- | --- |
| `photon-camera.csv` | Kept trials only. The harness columns `trial,camera_fps,frames_from_marker_to_panel` come first, followed by `delay_ms,method,video,press_frame,response_frame`. `harness.py compare-hosts` and the in-app table read it as before. |
| `slowmo/slowmo.json` | Schema `veyra-slowmo-delay/1`: the clip, frame rates, boxes, detector settings, and every trial with its frames and the reason it was rejected. |
| `slowmo/preview.png`, `slowmo/trial-NN.png` | The preview the boxes were drawn on, and the strip for each trial. |

## Cost

Nothing runs until a clip is imported. There is no timer, thread or decoder before that. Analysis is CPU-only and off the UI thread. It never touches the capture, processing or present path. A minute of 240 fps video keeps under 30 MB of grids while the page is open.

## Not included: an on-screen flash marker

Having Veyra flash a corner patch on a hotkey would measure Veyra plus the display without the PS5. It would need drawing inside the video presenter, which is latency-critical engine code. It would also only exist in this build, so it could not compare against the original. The camera test above measures both apps the same way.
