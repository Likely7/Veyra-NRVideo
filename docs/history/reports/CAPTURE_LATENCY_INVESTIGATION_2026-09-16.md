# 2026-09-16 Comprehensive investigation of capture card delay (only investigation, product code not changed)

User: "Optimize the capture card delay problem, and even the entire player link must be optimized... Find out the reasons for our low latency and the reasons for our high latency,
Then give me an optimization plan...don't take action without permission, check carefully first."

This round** did not modify any product code**, only code audit + local measurement + historical log/document cross-validation.

## 1. Actual measurement on this machine (today, RTX 5070 / driver 32.0.16.1656)

### 1a. Real card A/B (retest after the user releases the capture card, same signal, same session)

capture card `USB3 Video`(VID_345F, AVerMedia equipment). See §3.1 for format index;`capture:<device>:<format>:-1:0`
Indicates that capturing audio is disabled. Each 12 second window, the indicator comes from `[capture-timing]`: 

| Configuration | callbackFps | callback→Present return p95 | processCpu p95 | gpuReady p95 | dropped frames |
| --- | --- | --- | --- | --- | --- |
| **YUY2 1080p60 (native direct connection)** | 60.01 | **2.640 ms** | 0.412 ms | 0.637 ms | 0 |
| **MJPEG 1080p60 (compatible decoding)** | 60.02 | **4.121 ms** | 2.160 ms | 0.576 ms | 0 |
| YUY2 3840x2160@18 | 18.00 | 3.889 ms | 1.186 ms | 0.873 ms | 0 |
| MJPEG 3840x2160@18 | 18.02 | **11.011 ms** | **7.036 ms** | 1.052 ms | 0 |
| YUY2 1080p60 + NR+SR | 60.01 | **13.121 ms** | 1.600 ms | 10.449 ms (Sr 3.16 / Nr 6.35 / Flow 1.18) | 0 |
| YUY2 1080p60 + NR+SR+FG 2X | 60.01 | **17.467 ms** | 1.845 ms | 12.971 ms (FgBatch 2.84) | 0 |
| YUY2 1080p60 + capture card WASAPI audio | 60.01 | **2.644 ms** | 0.426 ms | 0.714 ms | 0 |

That time with audio `[live-audio-sync]` the whole process `compensationMs=0.000` (`endpointMs=22.0`, 
`audioIngressMapMs=17.0`, `skewMs≈-43…-50`), indicating that the automatic A/V compensation under this configuration does not add a wait to the video;
`[present]` Also confirmed `vsync=0 tearing=1`. 

### 1b. Virtual camera (same code path, NV12 1440p60)

(During the first troubleshooting, the real card was exclusively occupied by OBS, and we used the OBS virtual camera to measure our own pipeline overhead)

Measured with OBS virtual camera (NV12 2560x1440@60, using the same DirectShow native path)** Our own
Pipeline overhead** (12 second window per bin):

| Configuration | processed fps | callbackFps | callback→Present return p95 | dropped frames | Remark |
| --- | --- | --- | --- | --- | --- |
| No special effects | 60.00 | 60.15 | **12.45 ms** | 0 | 583 frames |
| NR + SR | 60.00 | 60.11 | **24.44 ms** | 0 | processCpuP95 2.02ms |
| NR + SR + FG 2X | 59.00 | 60.09 | 20.35 ms | 0 | schedulingWait 6.0ms |
| NR + SR + `--realtime` | 60.00 | 60.08 | **12.51 ms** | 0 | 601 frames |

Historical actual card data (`docs/CAPTURE_LATENCY_FIX_2026-09-07.md`, MJPEG 1920x1080@50 real card):
Fully off **3.67 ms** / NR 4.77 ms / NR+FG **16.28 ms**. The same indicator and the same machine indicate that "our own
That bit" is only about 1/4 of a frame on 1080p50.

**Key correction from 1a**: Under actual measurement on this machine, MJPEG is only 1.5ms longer than YUY2 at **1080p60** (4.12 vs 2.64),
7ms more in **4K18** (11.0 vs 3.9, mainly processCpu: system decode + color conversion + CPU copy).
So "MPEG = hundreds of milliseconds" doesn't hold true for us; our decoding fallback path adds almost no additional delay at 1080p60.

Notice:`callback→Present return` **Not** HDMI→End-to-end delay of screen photons (internal timing of software, also in UI
label). End-to-end can only be measured using external methods (§6).

## 2. Why we are lower than OBS / PotPlayer (code evidence)

1. **Native endpoint filter replaces SampleGrabber** (`src/source/NativeCaptureSink.cpp`): self-implementing
   `IBaseFilter/IPin/IMemInputPin`, annotate the original text "no legacy SampleGrabber orientation/VideoInfo2
   restriction, conversion filter or extra queue", the callback ** borrows ** sample and does not queue additionally.
2. **`ConnectDirect` Direct connect, converter is 0**: log `native ConnectDirect subtype=... hr=0x0
   converters=0`. Color conversion/scaling/decoding filters are often inserted into the same link of OBS/PotPlayer, each with its own buffer.
3. **latest-frame mailbox with capacity 1 + double own buffer**: logs `mailbox=1 ownedBuffers=2`;Callback to frame
   Immediately return the driver sample after copying its own AVFrame; when the consumer is slow, it overwrites the frames to be fetched instead of backlogging them. Historical real card verification:
   During the 300ms pause period, the reader received 16 callbacks, covering 14 frames, and when it resumed, it read the **latest** frame (age 8.9ms).
4. **Wait until everything is ready before Run**(`deferredRun=1`): 2026-09-07 Fixed "Run first and then build NGX, causing a backlog of old frames"
   (At that time, the measured 29 frames/4 seconds, single wait 940.79ms) no longer exists.
5. **Unequal absolute source PTS**: None FG submits the latest frame immediately; FG waits at most **half input interval** according to host-time anchor point
   (hard cap 33.33ms).
6. **Fixed System Clock**(`CLSID_SystemClock` + `SetSyncSource`), avoid DirectShow "live source"
   Implicit waits caused by clock drift.
7. **Rendering Strategy**: flip model 3 buffer + `VideoPresenter` inside `d.vsync=false` + When supported
   `DXGI_PRESENT_ALLOW_TEARING` → `SyncInterval=0`, without waiting for vblank to queue (log `vsync=0 tearing=1`). 
8. **The enhancement overhead is measured** (table above). When the GPU cannot keep up, it will drop **expired frames** to prevent the delay from increasing indefinitely.

## 3. Why is there a group of users with very high latency (stratified, sorted by likelihood)

### 3.1 Capture card internal encoding ("MPEG" batch) - the most likely main reason

> **Measurement correction (see §1a)**: On 1080p60, MJPEG only gave us 1.5ms more; on 4K18 it was 7ms more (CPU decoding + conversion).
> So "MPEG makes **us** slow by hundreds of milliseconds" doesn't hold. The mechanism that will really lead to high latency is the following **backpressure chain**:
> On-card encoding → We use CPU decoding/conversion (4K measured 7ms/frame) → Most of the single frame budget (16.7ms) is eaten up on a weak CPU →
> **UVC driver/card side buffer is filled** (we can’t consume it) → The card continues to hand over **old frames** to us →
> `readAgeMs` become bigger,`callbackFps` Below nominal frame rate → Motion-perceptive lag builds up.
> Our mailbox can only discard **its own** old frames, but cannot save the backlog on the card/driver side. **The criterion is what is in the log
> `readAgeMs` and `callbackFps`** (§4). 

Enumeration of the same card (native `veyra_capture_tests.exe --list`): 

```
FORMAT 0:0 1920x1080@60 YUY2 [format 0] ← Native path: ConnectDirect, converters=0
FORMAT 0:22 3840x2160@18  YUY2   [format 22]
FORMAT 0:24 1920x1080@60 MJPEG [format 24] ← Compatibility/Decoding Path
FORMAT 0:46 3840x2160@18  MJPEG  [format 46]
```

When selecting MJPEG/H.264/HEVC (many cards are called MPEG), take the compatible path. Original log text:

```
[capture] explicit RGB32 compatibility path subtype=0x47504A4D diagnostic=false
          (decoder/color converter may be inserted)
```

Right now `Devices → System Codecs → Color Converter → SampleGrabber(RGB32, CPU Copy) → NullRenderer`. 
Source of delay: ① The card's own hardware encoder (MJPEG each frame is independent, H.264/HEVC has GOP and reordering, 1~several frames in the card);
② The reordering buffer of the system decoder (H.264/HEVC default is not low latency, it may be more than 3 frames, we have not requested
`CODECAPI_AVLowLatencyMode`); ③ One more color conversion and CPU copy; ④ NullRenderer is held according to rendering time
sample. A total of 100–300ms is common and corresponds to "very high latency".

Format default selection logic (`CapturePanel.cpp`): `restore = formats.empty() ? -1 : 0` ——
**Remember the last selection, otherwise take the 0th item in the list**. The 0th item of this card happens to be YUY2; but many cards rank MJPEG/H.264 first.
Or users can only choose MJPEG/H.264 for 4K60. This is "some people follow the same software, and some people are very sticky."

### 3.2 Automatic A/V synchronization compensation "waits" the video

`CaptureSyncTarget` will align the video timeline to the audio observations (confidence band 80ms, target upper limit 1500ms),
`setSync(mode,offset)` Manual offset ±250ms, default `audioSync=Automatic`. If the capture audio itself is late
(The card's digital audio buffer is large, or the user has selected the WASAPI endpoint), the engine will **actively wait for the video** to align the audio --
This part of the delay is added to the somatosensory feeling and is not reflected in the `callbackToPresentReturn` inside**.
`AudioSyncMode::Off`/Manual can be eliminated directly (at the cost of possible A/V desynchronization or manual calibration).

### 3.3 Enhanced load and GPU competition

Today's measured NR+SR made the pipeline go from 12.45ms → 24.44ms (1440p60 virtual camera); the historical 1080p50 real card only +1.1ms.
When high resolution + high frame rate + full-on, our section will become significantly longer; when the GPU is full, we will take the dropped frames path (the delay will not increase but there will be pauses).

### 3.4 Display/Synthesis and Refresh Rate Phase

flip chain + DWM compositing: even `SyncInterval=0`, DWM is also displayed at the next synthesis point (usually refreshed by +1);
Source 60fps and display 59.94Hz/120Hz will periodically push 1 more frame when phase drifting. OBS/PotPlayer also eats this,
But exclusive full screen will be one less layer.

### 3.5 User side and card firmware side

USB speed reduction/hub/cable poor → UVC retransmission (shown as `callbackFps` fluctuation,`captureDropped>0`); 
The "low latency mode" of the card is not turned on (some cards are called Instant Gameview); the post-processing of the host/TV (TV game mode is not turned on)
--We can’t see this part but users will blame us.

## 4. Three-line positioning method (let feedback users directly give conclusions)

1. `[capture] configured ... upstreamSubtype=0x...` → `0x32595559`=YUY2, `0x47504A4D`=MJPG, 
   `0x34363248`="H264", `0x43564548`="HEVC"; **If it is MJPEG/H264/HEVC, handle it according to §3.1 first**.
2. `[present] present-sink: ... vsync=? tearing=?` → should be `vsync=0 tearing=1`; Otherwise, the environment does not support
   tearing or going out of compatibility mode.
3. `[capture-timing] ... callbackFps=? dropped=? callbackToPresentReturnP95Ms=? gpuNrP95Ms=? ...`
   → Distinguish between "card not giving frames" (callbackFps low) and "we process slowly" (p95/NVOF/NR high).
4. Two additional settings are added: capture audio synchronization mode, and whether the capture audio device is the digital audio of the card.

## 5. Optimization plan (sorted by cost-effectiveness; not implemented in this round)

**P0 (low risk first)**

1. **Format selection "low latency first" sorting/marking**: native (YUY2/NV12/P010) is ranked before MJPEG/H.264; list is marked directly
   "Native (lowest delay)/In-card encoding (+1~3 frames)/Requires system decoding (higher)"; when users choose the latter, they are prompted to change to native mode.
   Real card data support: 1080p60 YUY2 on our side 2.64ms, MJPEG 4.12ms; 4K18 MJPEG CPU decoding takes 7ms/frame.
2. **Low latency in decoding path**: MFT settings for the inserted decoder `CODECAPI_AVLowLatencyMode=1` And record whether you accept it.
3. **Video pin buffer negotiation**: Adjust the video output pin like audio `IAMBufferNegotiation::
   SuggestAllocatorProperties`, press cBuffers/cbBuffer to the minimum feasible value (1080p60 YUY2 single frame under USB3
   ~4MB can fit perfectly).
4. **Audio synchronization compensation upper limit**: Automatic mode adds an explicit upper limit (such as ≤40ms) to "waiting for video". If it exceeds, the audio will be chased and in the status
   The column shows the current wait amount.
5. **Backpressure/Backlog Alarm (new, measured correction from §1a/§3.1)**: When `readAgeMs > 1 frame` or
   `callbackFps < nominal frame rate × 0.9` When the status bar prompts "capture card is buffering: delay increases", it is recommended to reduce the resolution/
   Change to native format; at the same time, change `readAgeMs`, `callbackFps`, `compensationMs`, `skewMs` Displayed in the capture diagnostic panel.

**P1 (moderate changes)**

5. ** capture delay panel **: three lines display "card → us (callbackFps/dropped) / we process (CPU+GPU each segment p95) /
   We → Display (Present returns)" and give suggestions (such as "4K60 MJPEG is recommended to be changed to 1080p60 YUY2");
   Line 4 shows the card side evidence (`readAgeMs`/`callbackFps`/`compensationMs`). 
6. **Audio buffer level**: Now request 10ms (actual measurement negotiated 22ms); add "low latency (5ms)" file and mark the stability risk.
7. **Exclusive full screen (capture low latency) option**: bypasses DWM and saves ~1 more frame; turned off by default (alt-tab/HDR/OSD risk).

**P2 (major project, physical card verification required)**

8. **capture uses Media Foundation + D3D11 texture sharing instead**:`MF_LOW_LATENCY`, 
   `MF_SA_MINIMUM_OUTPUT_SAMPLE_COUNT=1`, GPU pass-through (removing CPU copy and NullRenderer).
9. **In-card H.264/HEVC is decoded in hardware** (NVDEC/D3D11VA), bypassing the software reordering delay of MS MFT.

## 6. Actual measurements to be made up (requires user cooperation, no code changes)

1. ~~Release the capture card for format A/B~~ **Completed (§1a)**, the command is saved for future reference:

```
out/build/audio-continuity-repair-20260915/veyra_capture_tests.exe --list
out/build/audio-continuity-repair-20260915/veyra.exe "capture:0:0:-1:0"  --smoke-seconds 12 --no-nr --no-sr --no-fg
out/build/audio-continuity-repair-20260915/veyra.exe "capture:0:24:-1:0" --smoke-seconds 12 --no-nr --no-sr --no-fg
```

   contrast `callbackToPresentReturnP95Ms`, `callbackFps`, `captureDropped`. 
2. **End-to-end (glass to glass)**: 240fps slow motion on the mobile phone simultaneously captures the host screen and monitor (or the host runs a millisecond timer),
   Shoot OBS preview and PotPlayer again under the same conditions. This is the only evidence that answers "how many milliseconds are we below OBS".
3. Ask 2–3 "high latency" users to provide the log line §4 + card model + whether to use the Hub.

## 7. Current round boundary

- No product code has been changed; OBS has not been forced to seize the capture card; no claim is made that it is "already faster".
- The actual measurement of this machine is direct A/B of virtual camera (NV12 1440p60) and historical real card 1080p50; real card YUY2 vs MJPEG
  Two measurements with end-to-end photon delays remain to be §6.
