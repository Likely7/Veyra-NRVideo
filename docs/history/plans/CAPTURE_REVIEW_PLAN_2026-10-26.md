# 2026-10-26 capture link review and anti-aliasing repair (Claude) solution

User requirements: Overall review of the connection between the capture link and each effector, eliminate things like VRR polling that slow down the software, and try to reduce latency and improve performance; fix "no change when anti-aliasing is turned on"; use the capture card to measure one round, with the effector fully turned on.

- branch `claude/capture-review-20261026`, starting point main 68def10, label `checkpoint/pre-capture-review-20261026`, starting point record `archives/claude-capture-review-20261026/start.json`. 
- User's `E:/App` The package, configuration, and process being captured are read-only and will not be stopped or grabbed. The user must give up the capture card before actual testing.
- No changes to the runtime library, model, or driver; no merge, push, release, or packaging.`claude/vrr-event-query-20261025` and `claude/software-ui-default-20261026` Reserved and not merged into this branch.

## Basis: User's current session log (read-only copy)

2560×1440 60fps P010 HDR capture, 60→30 processed VFG 2X back to 60, NR one layer of native resolution, change amount 2.04 times. Steady state P95:

| link | numerical value |
| --- | --- |
| Drive timestamp to callback | ~37 ms (driver internal, 10 buffers, requests 3 ignored) |
| Callback to submit display | 30.2 ms |
| where frame generation is queued and waiting | 17.6 ms (frame interpolation has to wait for the next frame, which is the cost of frame generation itself) |
| GPU completed | 10.6 ms (NR 5.3, optical flow 1.8, frame generation 3.1) |
| Submit display to on-screen | 2–6 ms (320 Hz) |

No slot waiting; frame generation is 99% efficient.

## Review findings and processing

1. **Anti-aliasing offset by NR**: Anti-aliasing is fixed before NR in list mode. NR will redraw the edge, and the change will be magnified to push the smoothed edge back to jagged edges. Place it after the NR group instead:
   - When NR is before super resolution, anti-aliasing is before super resolution.
   - super resolution Before NR, anti-aliasing operates at final dimensions.
   - When NR is not turned on, it is still before the source resolution and super resolution.
   - The block paths of large images are processed in the same way; the interface description is synchronized to four languages.
2. **When HDR is input, the rendering thread synchronously queries the display HDR status every 2 seconds**: Each time, the graphics card, output and output description must be enumerated. Change to the same monitor and the DXGI factory still works (`IsCurrent`), the last result will be used; it will be re-queried only when the display changes, the HDR switch or the factory fails.
3. ** Capture audio out-of-range warning WARN every 0.5 seconds**: For each message, the disk will be flushed immediately, regular analysis will be performed, and the "Recent Issues" will be refreshed. Change to one WARN for the first time, and then aggregate up to one WARN every 30 seconds without losing the count.
4. `CineBar.qml` Signal handlers rely on deprecated parameter injection: use explicit parameters instead.
5. Repeat when maximizing `setGeometry` Error reporting: Check the source of the trigger. If the changes are minor, fix them together. Otherwise, record them truthfully.

The parts that don’t change:

- The frame generation queue time of about 17 ms and the driver internal time of about 37 ms cannot be removed by software.
- 60→30 maintains the user’s decision of 10-12, which is to sample every other frame according to the timestamp.

## verify

- Build:`scripts/acceptance/build-recording-handoff.py`, reuse `build/claude-screen-recording-20261022`, -j2. 
- Targeted tests: effects chain order, anti-aliasing GPU, UI contracts, translation, QtQuick.
- Capture card actual test round: private configuration and private package copy, effects are fully turned on (NR + anti-aliasing + color correction + VFG 2X, HDR).
  - Record delays and time spent in each link.
  - Compare the screenshots of three situations when the screen is paused: anti-aliasing off, anti-aliasing before NR (node mode), and anti-aliasing after NR.
- The evidence is placed `reports/claude-capture-review-20261026`. 
