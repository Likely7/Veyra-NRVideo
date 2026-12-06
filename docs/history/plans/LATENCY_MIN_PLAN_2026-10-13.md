# Extreme low-latency (no tearing) repair solution (Claude, 2026-10-13)

User request: "We already have a vertical synchronization button and we want to make it the same as vertical synchronization. We want it to be the same as the original one. The first requirement of our software is to minimize the delay. Now we are rewriting the repair plan. The delay must be as low as possible! But don't allow tearing."

branch `claude/latency-min-20261013`(from main 7571919), archive tag `checkpoint/pre-claude-latency-min-20261013`. Products are unified in `E:/项目/Veyra/{build,tests,logs,tmp,reports}/claude-latency-min-20261013`. Do not merge main, do not push, do not publish, unless otherwise authorized by the user; do not change the runtime library/model/driver/user configuration; each test takes ≤300 seconds, and the build takes ≤900 seconds.

## 1. Status quo problem (see reports/claude-latency-20261013 for evidence)

1. 2.0.6 (ef2069f) Change "auto" from `Present(0,0)`(New frames replace old frames that are not shown) Change to `Present(1,0)`(vertical sync). Frames are queued when the output frame rate exceeds the refresh rate: 4K NR+XeSS 2X optical latency 112ms at 60Hz PBP (33ms with effects off).
2. The native path "queue 1 frame during vertical synchronization" does not actually take effect: the maximum delay is set to 1, but in the default mode no one is waiting for the waitable object. The actual measurement of the mini program is 7 frames; 320Hz real card DLSS 6X (360fps) present → on-screen P50 increased from 5.6ms of 4X to 11.8ms. The existing "low latency queue" and "follow the monitor upper limit" cannot be suppressed.
3. XeSS path: XeLL on the N card does not do "frame generation time limit to half refresh and align VSync" (Intel documentation states only Intel graphics cards); XeSS and NR share the GPU queue; the "GPU does not complete the second frame without stacking" gate is closed for XeSS; XeLL cycle misalignment (the XeLL sleep of the next frame starts before the previous frame is present).
4. When the output exceeds the refresh rate, the frames of the frame generation are either queued and delayed, or they are replaced on the display side for free.

## 2. Design principles

1. **Never queue**: Frames that cannot be displayed on the monitor are either not generated or replaced by updated frames before being displayed; there is no backlog at any level of the swap chain, Intel present layer, GPU queue, or scheduler.
2. **No tearing**: Only the user explicitly selects "Allow tearing" `DXGI_PRESENT_ALLOW_TEARING`. 
3. **Throttling only before reading the frame**: If you need to wait, just wait before reading the capture frame; after reading, there is no need to wait for the whole process of processing and present (GPU executes in queue order).
4. **Frame generation only pays the principle cost**: The real frame only waits for (multiple −1)/multiple source intervals plus frame generation calculation, and there is no other waiting.
5. **Not limited by time**: When the output is lower than the refresh rate (for example, 2X/4X at 320Hz) the picture and rhythm are the same as now.

## 3. Stage

| Stage | content | expected | verify |
|---|---|---|---|
| **A1 "automatic" recovery** (this authorization has been implemented) | `presentationVsync()` Returns true only for "vertical sync"; "auto" =`Present(0,0)`, both native and XeSS paths are effective; the status bar and setting prompts are rewritten; "Vertical Sync" and "Allow tearing" remain unchanged | No more queuing when the output exceeds the refresh rate (originally measured 7 frames → about 1 frame); the delay remains unchanged regardless of time limit | 320Hz DLSS 6X scene present → on-screen back to about 2–5ms; 2X/4X, XeSS 2X, only NR unchanged; Present parameter log sync=0 flags=0; 60Hz PBP optically remeasured by user |
| **A2 Diagnosis** (comes with A1) | Records presentsAhead (GetLastPresentCount − PresentCount presented) every second; "auto" mode also counts present → on-screen (only press the frame to confirm on-screen) | In future logs, you can directly see whether there is a queue or not. | The log field exists and the value is reasonable |
| **B1 XeSS "Submit is present"** (implemented) | When XeSS reads frames → processes → immediately tags and presents, the scheduler no longer waits for the GPU to complete before sending; it is completed within one XeLL cycle, sleep → read input → submit → present; XeSS also obeys "the GPU does not read the next frame until it is completed" | Remove CPU and other GPU time and polling jitter; XeLL cycle alignment | Screen capture XeSS 2X: cycle misalignment 922/960→0, callback→ present P95 3.8→3.0ms; capture card +NR actual measured device to be online |
| **B2 frame generation output budget → prompt** (10-14 users changed to prompt only) | Original implementation: Automatically reduce the multiplier when the source cannot fit in the screen/bypass when the source fills the screen. The user decides to "do not automatically downshift, but makes a reminder": the multiple remains selected by the user, and the prompt below the status bar and "Magnification" states "The current frame rate N fps exceeds the screen refresh rate M Hz. It is recommended to reduce it to KX (or turn off frame generation) to get a better latency experience"; the rules are the same as the original budget (XeSS can also recommend 2–4X), which lasts for 1.5 seconds before updating. | Users choose between latency and smoothness | Real card: DLSS 6X@320Hz maintains 6X (289 times/second), prompts and recommends 4X, present → on-screen 4.9/8.9ms (reduced to 4X to 5.0/6.9ms); XeSS simulates 60Hz, prompts to turn off frame generation, XeSS is still 120/s |
| **B3 "Vertical Sync" is also not queued** (implemented) | Only explicit vertical synchronization throttling: when enabled, clears the accumulated count of waitable objects and releases one frame; when the live broadcast is not frame generation, the screen capacity is obtained before reading the capture frame, and the capacity is also obtained before each present (frame interpolation waits up to ≤2ms, otherwise it is given to the next frame); automatic/tearing never waits; "low latency queue" = only retains one frame during processing + Reflex when not frame generation; XeSS agent does not set a maximum delay (Intel: XeLL Delay means other than | Queuing limit in vertical sync mode 1 frame | Playback 6X super refresh: present → on-screen 18.4→5.8ms; probe source 5% faster: 7.3→2.5 refreshes; no fallback for normal configuration; capture card measured device to be online |
| **C1 variable refresh switch** (10-14 implementation) | "Display" adds a "Variable Refresh" switch, which turns gray when the screen does not support it (NVAPI display capability supportVRR=0); press G-SYNC/FreeSync + V-SYNC to present when VRR is on and VRR is available and display synchronization is "Auto" (B3 one-frame queue, no tearing flag); whether the status display is effective and why | Wait 0–1 refresh less in variable refresh range (average about 8ms at 60Hz) | The local screen does not support it (switch gray);`VEYRA_TEST_VRR_LEVEL` Simulation verifies configuration and interface; real VRR requires user verification on supported screens |
| **C2 independent flip confirmation** (actually measured) | No administrator is needed: Press present → on-screen to determine the presentation mode | Clarify the conditions for "full screen is lower" | Real program: 4.79ms for window, 1.94ms for full screen with control bar hidden (independent flip, 1 less refresh), 5.17ms with control bar shown (back to composition) |
| **C3 capture copy** (research, not implemented) | The callback copy is the only CPU copy (written to the upload buffer) | 4K NV12 ~1.2–2.1ms (user log) | Multi-thread copy is invalid (single thread has reached the bandwidth limit of 19–20GB/s); zero copy requires a self-built allocator, which is driver-related and the capture card cannot be verified offline, so it is recorded as a subsequent option |

Implementation sequence: A1+A2 → B1 → B2 → B3 → C*. Each step is submitted independently, and the test switch can return to the old behavior for A/B; negative optimization can be directly returned and recorded.

## 4. Theoretical latency and acceptance targets (4K60 NV12 source, RTX 5070, relative to HDMI direct connection)

Composition: capture card ~15ms (hardware/USB, software cannot be changed) + Veyra base ~3ms + NR ~7ms + frame generation calculation 2–3ms (VFG ~15ms) + frame generation principle wait (multiple −1)/multiple × source interval (60fps 2X 8.3ms) + wait refresh 0–1 refresh (~0 under VRR).

| scene | off effect | NR only | NR+2X |
|---|---|---|---|
| 320Hz daily | ≈20ms | ≈27ms | ≈37–42ms |
| 60Hz PBP, 60fps source | 33ms (actual measurement, phase determined) | ≈33–50ms | After A1 ≈45–55ms; after closing frame generation as prompted = NR only |
| 60Hz PBP, 30fps source | ≈33ms | ≈33–50ms | ≈50–60ms |

At 60Hz, the processing time will be quantized by refresh (the same processing may fall in the gap where it was originally supposed to wait, or it may miss a refresh). 320Hz behavior extrapolation, ultimately subject to user optical measurements.
