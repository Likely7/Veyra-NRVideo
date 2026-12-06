# 1% low of frame rate card and color temperature cold end correction (2026-11-07)

**branch**:`claude/nr-reuse-20261107`, reused in the same working tree as NR inference, separated at commit time.

**Source**: Two pieces of feedback from user 11-07.

## 1. "Show fps" has not been tested → Submit fps + 1% low instead

**Phenomena**: The "Display fps" of the frame rate card always displays "Untested". Users found that after small aircraft (RTSS) injection, the frame rate and 1% low could be measured.

**reason**:

- in code `displayFps()` It keeps returning "Unknown". Note that this build does not have access to display event counts, and the actual panel scan frame rate is never measured.
- Overlay tools such as RTSS and PresentMon are timed by hooking the Present call of the program. What they count is the speed of the program "submitted to the screen", which is the same amount as our "submitted fps", not the actual number of frames displayed on the screen.
- Their 1% low is also calculated using the Present interval, and we can calculate it ourselves.

**change**:

- New `FramePaceWindow` (`include/veyra/engine/FrameRateWindow.h`): 
  - The interval between each Present record and the previous one is only kept for the last 10 seconds;
  - Take the 99th percentile interval and convert it into a frame rate, that is, 1% low, which is consistent with the RTSS percentile algorithm;
  - No counting will be given if there are less than 100 intervals;
  - Intervals exceeding 0.5 seconds are considered pauses or jumps and are not counted, and counting starts again from the next Present.
- data `FrameFlowMetrics::presentLow1Fps` → Engine Snapshot `submissionLow1Fps` → bridging layer `submitLowFps` / `submitLowFpsKnown` sent to the interface.
  - When the XeSS SDK renders itself, we cannot observe the gap between those frames, so "-" is displayed.
- delete `displayFps` / `displayFpsKnown` Two attributes. The three interfaces are changed to "Submit fps" plus "1% low":
  - Professional page frame rate card: Submit fps amplification as the main number;
  - Node page status bar;
  - display panel.

**verify**:`veyra_live_timing_tests` 5 new items added:
- Unknown if there are less than 100 intervals;
- Stable 60 Hz gives 60;
- 50 ms stutter every 50 frames gets 20;
- The 3-second pause is not counted;
- Only view the last 10 seconds.

The actual program results are shown in the execution record below.

## 2. When the cold end of the color temperature is full, the picture "explodes"

**Phenomena**: When the "Color Temperature (relative)" of the color adjustment panel is pulled to −100, the entire screen becomes blue.

**Root cause**:`planckianXy` Using the cubic approximation of the Planck curve of Kim et al., where the constant term of the y formula for the period 2222–4000 K is written as −0.0316772744, the correct value is −0.16748867.

- The white point below 4000 K is therefore biased toward yellow-green; when adapted back to D65, blue is amplified approximately 23 times at −100 (3250 K), doubling the brightness.
- The slider suddenly jumps from blue ×1.8 to ×7 at about −70 (4000 K).

| color temperature | Old (wrong formula) | After correcting the formula |
|---|---|---|
| −70 (4001 K) | R 0.61, G 1.07, B 1.80 | same |
| −71 (3974 K) | R 1.02, G 0.74, B 6.99 | R 0.60, G 1.07, B 1.82 |
| −100 (3250 K) | R 0.18, G 0.43, B 23.4 | R 0.38, G 1.12, B 2.62 |

The table shows the channel values of white (1,1,1) after white balance matrix.

**change**:

1. **Correction coefficient**: Change the y constant term to the correct value, and fill in the y formula in the 1667–2222 K section.
2. **Cold end and warm end are symmetrical**: When only modifying the formula, −100 is still the tungsten lamp correction of 3250 K (blue × 2.6), while +100 is only (red × 1.19, blue × 0.6), and the strength difference between the two ends is doubled.
   - Now the warm end maintains the original curve of 6500 K × 2^(t/100), +100 = 13000 K, unchanged at all;
   - The cold end is mirrored according to Meyer, the white point offset of −100 is the same as +100, that is, 4333 K, and the white color is about (0.68, 1.06, 1.59);
   - −50 changes from 4596 K to 5027 K.

**Impact**: Saved negative color temperature presets will be milder than before; positive color temperature will not change at all.

**verify**:`veyra_color_grade_tests` 3 new items added:
- Each step from 0 to −100 increases monotonically, and the adjacent difference does not exceed 6%;
- −100 and +100 offsets are equally powerful;
- At −100, each channel of 18% gray is still within 2 times.

## Execution record

Native RTX 5070, 320 Hz. built on `build/claude-nr-reuse-20261107`, with 9 targets, 107.4 seconds.

**test**:

| test | result |
|---|---|
| `veyra_live_timing_tests` | 164 all passed, including 1% low 5 new items |
| `veyra_color_grade_tests` | Passed all 54 items, including 3 new items for color temperature |
| `veyra_color_grade_gpu_tests` | Pass |
| `veyra_effect_slot_regression_tests` | 12/12 in the running directory, including use cases with color temperature −22 |
| QtQuick complete set | 172/0/1 |
| translate | 0 missing |

Running the slot test directly in the build directory will result in missing `ngx-local.json` Failure, it's an environmental issue.

**real program** (running directory `tests/claude-nr-reuse-20261107/app`): 

- Frame rate card says "60.0 submitted fps | 39.5 1% low", screenshot `logs/claude-nr-reuse-20261107/ui/window-half.png`. 
  - The 1% low appears after 100 intervals have been accumulated; in the 10-second window after switching gears, there are still slow frames that could not be kept up with before, and then increased from 38.8 to 45.7.
- Color temperature screenshots of real game screens (`logs/claude-nr-reuse-20261107/ui/veyra-*.png`): 
  - −100: It is obviously colder, the red leaves are still visible, and they are not bursting;
  - +100: warmer, equivalent to the cold end;
  - −50, 0 normal.

**Not verified**:
- Frame-by-frame comparison with RTSS readings: This machine is not equipped with RTSS;
- Color temperature under other graphics cards, HDR.
