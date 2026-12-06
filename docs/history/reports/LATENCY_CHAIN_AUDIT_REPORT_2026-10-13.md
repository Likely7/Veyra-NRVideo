# 4K capture NR+XeSS visible delay troubleshooting (2026-10-13)

Two rendering behaviors have been identified in the software that deserve correction and verification: "auto" for display synchronization actually enables VSync; and the XeSS-specific branch skips the shallow queue setting for normal playback. They provide specific troubleshooting directions, but this round did not complete optical A/B in the same 60Hz environment, cannot declare that all root causes of approximately 112ms have been resolved, and no product fixes have been implemented.

The user did not manually turn on vertical synchronization, which does not conflict with the above conclusion. **The baseline for the off effect also uses sync=1, so the latency difference cannot be entirely attributed to the VSync switch itself. The point is that the queuing behavior is different after XeSS takes over rendering. ** Measured GPU time for NR itself was ~5.5ms, the change from ~33ms to ~112ms cannot be explained alone.

## Input, version and measurement boundaries

- Specify session:`01a13328-397f-7621-920e-303cb1c737b0`, titled "Analysis of Veyra Latency Test Footage." This round read its report and checked two analyzed screenshots, but did not decode all 15,638 video frames again.
- Original report:`C:/Users/123/Desktop/Delay/analysis/Veyra_Frame-by-frame analysis report of three videos.md`. Three original films are in `E:/material/261013/`, taken on the evening of October 12th.
- Find the corresponding running log:`E:/项目/Veyra/tests/claude-cadence-exact-20261012/Veyra-2.0.7-test-cadence-NVIDIA/logs/veyra-qml.log`, SHA256 `becd72cc864cd69ef367399eaadf8b6972c9fd1160cda840a11fa2d18977529c`. Video Report SHA256 `a92286994742100694c422da89a43af80cdbe341d8c94684e3fc56b3f84ebf93`. See input receipt and filter log `E:/项目/Veyra/archives/latency-chain-audit-20261013/`. 
- Log check last night: MCS T911, 3840×2160 NV12 60FPS, NR internal 1920×1080, NVOF, XeSS 2X; display statistics are 60.001Hz. User supplementary combinations are XeSS 2X, 1080p NR, 60→30, and no VSync manually turned on. The differences between content mode and logs are described below.
- Source code review is based on main `757191948bba0d847825d84ae9a1602bcaf8713a`, diagnostic branch `codex/latency-chain-audit-20261013`. The independent branch checked by the update, the old working tree, and the real user configuration remain unchanged.

The originally reported statistic was the **visible latency difference** between the USB preview and the HDMI reference in the same display environment, not the capture card circuit latency. The image size and scanning position of the two channels are different, and the exposure and refresh phase of the mobile phone also have an impact; the enhanced video only has 35/50 valid events, and the result after the threshold is changed is about 100ms. 112.5ms cannot be regarded as an error-free instrument measurement.

| Video/local time | Original report visible latency median | Original report P95 | UTC log window for this round of matches |
|---|---:|---:|---|
| 4K no effect / 22:14:29 | 33.3ms | 37.5ms | 14:14:29–14:15:06 |
| 4K NR+XeSS / 22:16:00 | 112.5ms | 129.2ms | 14:16:00–14:16:23 |
| 2K no effect / 22:17:25 | 16.7ms | 20.8ms | 14:17:25–14:17:55 |

## Deterministic software behavior

### 1. "Auto" is the same as VSync. VSync will also be synchronized without manual selection.

`include/veyra/engine/PresentationSettings.h:32` Currently:

```cpp
return s.display != DisplaySync::Tearing;
```

Returns false only if "Allow tearing" is explicitly selected.`DisplaySync` The 0/1/2 are tearing allowed, vertical sync, and automatic respectively. This strategy consists of `ef2069f61c1a2e1ac4de39e2af76bf34a979adae` Introduced on 2026-10-07 00:46:44 +08, the submission instructions are `fix: preserve cross-vendor export and synchronize automatic presentation`;Previously only explicit Vsync returned true. It corresponds to the previous tear-stop repair and cannot be withdrawn without a return.

Log corresponding to enhanced recording:

```text
2026-10-12T14:15:30.500Z [settings] Applied revision=16 ... fgBackend=XeSS flowBackend=NVIDIA_NVOF multiplier=2
2026-10-12T14:15:30.500Z [pacing] provider=XeSS applicationWait=0 vsync=true tearing=false
2026-10-12T14:15:30.500Z [pacing] revision=1 requested=false/0/2 effective=false/0/2
2026-10-12T14:16:02.397Z [present-contract] backend=XeSS sync=1 flags=0x0 hr=0x0
```

`requested=false` Refers to the low-latency queue switch, the last `2` Refers to display synchronization "automatic". Turning off the low-latency queue is not the same as turning off VSync. The native DXGI Present of the baseline recording is also `sync=1`, so what is determined here is that the software actually enables synchronization, which is not an independent causal proof of the difference in delay between the two periods.

### 2. The XeSS path skips the queue upper limit control of the native path

`src/engine/VideoPresenter.cpp:469` The XeSS branch closes the application waiter and returns early. native branch from `:480` Initially, even if the user turns off low-latency queues, the queue cap of 1 will still be enforced as long as VSync is in effect.

`src/gfx/PresentSink.cpp:536` The XeSS branch only sets `vsync/tearing` and returns without calling the following `SetMaximumFrameLatency`. Not installing additional waiters is consistent with the design of XeSS self-scheduling, but this does not mean that the queuing upper limit of the proxy exchange chain has been checked.

This round of independent hidden window probes directly loads the included Intel components. The first two probes use 3 buffers/FlipDiscard/WaitableObject; review the product found `PresentSink.cpp:234` It is clear that WaitableObject is not set for XeSS, so the third supplementary test is based on the product's real flags (AllowTearing, no WaitableObject). The following XeSS results are from the third probe, and the native 1 comparison is from the native waitable swap chain; no changes to Veyra, DLLs, drivers, or user settings.

| Probe status | GetMaximumFrameLatency | return value |
|---|---:|---|
| Native DXGI waitable New | 1 | S_OK |
| XeSS agent initialized by product flags | 3 | S_OK |
| XeSS enables frame generation | 3 | S_OK |
| XeSS sets upper limit to 1 and then reads back | 1 | Set/Get both S_OK |
| XeSS closes and opens frame generation | 1 | Both switches were successful |

Evidence:`E:/项目/Veyra/logs/latency-chain-audit-20261013/config-product-flags-probe.{log,json}`;Source code `E:/项目/Veyra/tests/latency-chain-audit-20261013/LatencyConfigProductFlagsProbe.cpp`, build EXE SHA256 `8b55a207aa55fc629a26de544c4b059b5ff8a94febbf3d5bd9686fd5e5576b55`. The first two probes and receipts are also retained. Native DXGI returns without waitable for Get/Set `0x887a0001`, while the XeSS agent accepts and reads back, this is the behavior of the agent interface and cannot be equated to validating the underlying DXGI queue changes.

This proves that the configuration difference and setter are acceptable, does not prove that 3 frames are always scheduled in real-time playback, and does not prove the picture stability or latency benefit of setting it to 1. The probe did not execute Present. The next step would be to verify this setup under actual SDK workloads, rather than directly claiming to reduce latency by two frames.

### 3. The corresponding video log actually automatically identifies the content and does not start the fixed 60→30

Same revision=16 explicitly documented `requested60To30=false active=false`, `capture60To30=false`, `contentPolicy=1`. `ContentRate` defined in `include/veyra/engine/EnhancementSettings.h:115`, 1 is Auto, 5 is Capture60To30.

In the recording window `content-dedup` Observed/kept per second is about 30, repeats/held/blind are all 0; capture callback is about 60, real processing is about 30, mailbox coverage is about 30, and provider report submission is about 60. **This is because the source frame reading slows down and the old input is discarded. It cannot be called fixed every frame or automatic deduplication to normally delete half of the duplicate frames. ** The user remembers to use 60→30, but the actual log matching this video is not in this state; this difference must be retained, and the configuration cannot be rewritten according to memory.

## Software timing and link checking

Each number in the table below is the "median reported P95 per log within the selected window." They are not the combined P95 of all frames, cannot be added to give the optical delay, and cannot be subtracted to give the exact wait component.

| log window | Number of reports | Callback→Present Return | CPU observes GPU completion | NR GPU | Optical flow GPU | Application Scheduling Wait |
|---|---:|---:|---:|---:|---:|---:|
| 4K no effect | 37 | 5.458ms | 2.256ms | 0 | 0 | 0 |
| 4K NR+XeSS | 23 | 52.482ms | 33.660ms | 5.460ms | 1.101ms | 0 |
| 2K no effect | 30 | 2.687ms | 1.474ms | 0 | 0 | 0 |

When enhanced, the Present CPU call is about 1.18ms, so it cannot be judged that the SDK is not waiting: XeSS has internal queues and background rendering threads on non-Intel graphics cards. GPUReady is the age at which the CPU observes fence completion, including GPU queuing, polling timing, etc., and cannot be regarded as NR execution time.`gpuFgBatchP95Ms=0` It does not mean that XeSS inference takes zero time, and this timing point does not cover the provider's internal generation.

Summary script:`scripts/acceptance/latency-chain-evidence.py`. output `E:/项目/Veyra/reports/latency-chain-audit-20261013/historical-windows.json` Also log input SHA, count difference and statistical caliber. The difference is about 59.54FPS for 4K baseline processing; about 29.99FPS for enhancement and about 29.99FPS for losing old input; and about 59.59FPS for 2K baseline.

Additional checks:

- `EngineController.cpp:1591` Call XeLL before reading the latest frame from the source `beginSourceInput`, the sequence itself complies with the low-latency input principle.
- `EngineController.cpp:1898` For Present providers like XeSS `legacyPairDelay=0`, the log scheduling wait for this round is also 0. It is not found that the fixed A/B delay of the application layer is stacked again, and XeSS cannot be repaired by deleting the pair phase of DLSS/VFG.
- `VideoPresenter.cpp:39` Create independent rendering queues only for non-XeSS; XeSS uses the graph's direct queue. Queue coupling may occur here, but the actual queue execution tracking has not been completed in this round, so it is not directly determined as a defect.
- The baseline driving timestamp age is about 77ms, which is already incompatible with the baseline optics of 33ms. This field clock/frame start is not calibrated and cannot be added to the result as additional capture card delay. driverBuffers=10 cannot directly convert 10 frames of delay.

## This round of normal load actual card verification

Unmodified released r2 EXE: SHA256 `6fd35109d3c668f51fd7ce1609c8176e164227e2510473ef5a6276a34b1d713d`. independent copy `E:/项目/Veyra/tests/latency-chain-audit-20261013/app/`, only the test QML Loader is added, and the private configuration/log/temporary directories are all in the E drive directory of this round. Check other Veyra processes before starting, the GPU priority is normal, the original NR single-layer 1080p, 4K60 NV12, no audio and other effects; the effective stage of each field is 24 seconds, and the steady-state summary takes the logs after 8 seconds after starting.

**Today the monitor was 2560×1440 320.002Hz, last night it was PBP 60Hz. There were no unauthorized changes to the monitor settings, so this is not an optical recreation of the original scene. **

| scene | Actual synchronization | True frame processing/second | Overwrite old input/sec | Callback → Present log returned P95 median |
|---|---|---:|---:|---:|
| NR individual, source timestamp | sync=1 | 60.00 | 0 | 9.545ms |
| NR+XeSS 2X, source timestamp | sync=1 | 60.00 | 0 | 10.808ms |
| NR+XeSS 2X, fixed 60→30 | sync=1 | 30.00 | 0 | 10.288ms |
| NR+XeSS 2X, fixed 60→30, tearing allowed | sync=0 / flags=0x200 | 30.00 | 0 | 10.897ms |

The XeSS provider reports approximately 120/60FPS respectively, not the actual frame rate of the physical screen. Four fixtures passed without equipment loss/engine failure; receipts and original logs are available `E:/项目/Veyra/logs/latency-chain-audit-20261013/<scene time>/`, summary `reports/latency-chain-audit-20261013/normal-load.json`. 

The results support "the same algorithm does not necessarily dwell at 52ms under different display conditions" but not "how much end-to-end latency is reduced by turning off VSync". The approximation of two fixed half-frame scenes at 320Hz also shows that this set of tests cannot be used to pretend to be 60Hz synchronization causal verification.

## Unfinished measurements and failure records

- The first fixture uses the wrong device name `MCS4K-T911`, cannot match the actual device; change it to a unique substring `T911` After passing, it will automatically fall back without changing the format.
- Try enabling existing XeSS/subframe trace and starting from `QmlPlayerBridge::diagnosticsReport()` Export, but this interface only has UI briefing and does not include Logger memory tracking. The generated trace.txt is about 592 bytes, and the timeline analyzer reports no XeSS trace events. Failure to obtain frame-by-frame XeLL Sleep duration, SDK GPU execution, or full producer/consumer timeline does not claim passing.
- The first build startup of the configuration probe failed due to WinError2 in the cl.exe environment search. It succeeded after changing to a clear MSVC compiler path; in the end, all three independent probes were compiled/executed successfully. The first two times, I misused more WaitableObject flags than the product. After review, the third time passed according to the actual flags of the product and kept for comparison. The first two times cannot be regarded as identical configurations; the complete source and log are retained.
- No actual 60Hz co-field setter=1 / default value A/B, queue occupancy tracking of ETW/PresentMon, repaired optical retest, other GPU, HDR or long-term stability testing.

## Follow-up repair and acceptance direction

1. Allow users to clearly control the actual synchronization status to avoid "vertical synchronization not selected" being interpreted as "automatic synchronization will not occur". Any modification to the automatic strategy must fall back to windowed/full-screen tear-prevention and cannot unconditionally fall back to early Present(0,0).
2. First isolate and verify XeSS `SetMaximumFrameLatency(1)`, record setter/Get results and actual queue timing; retain XeLL and SDK's own generated frame schedule, without stacking a second external frame limiter/waiter. The setter can read back only the startup condition, with final acceptance in terms of frame rate, generated frame uniformity, and physical latency.
3. Supplement the actual export of existing bounded traces, or use ETW to connect frame ID, XeLL Sleep, source, graph submission/completion, provider Present and display events. Only after seeing the causal chain of the same frame can we decide whether to further split the shared queue and adjust the work of the producer in transit.
4. Comparison at the same PBP 60Hz, same video/web source and framing: baseline, NR alone, XeSS alone, combined; fixed half-frame per item vs automatic content, explicit tearing allowed vs sync, default queue vs capped at 1. The test needs to retain real refresh, NR/optical flow time, SDK output and optical statistics at the same time. FPS submission cannot be used as picture delay acceptance.

66ms is not a foregone conclusion. The real frame interval of 30FPS is 33.3ms, and interpolation has to wait for the next real frame; in addition, there is processing, provider queuing/scheduling, and display waiting, and some links can overlap. Directly adding 33ms to the 33ms baseline can only be used as a rough budget, not as an upper limit for the total delay. However, there is no evidence in this round that 100+ milliseconds are an unavoidable cost of the algorithm, and the discovered rendering configuration and queue differences should be verified first.

## Official semantic check

- [Intel XeSS-FG Development Guide](https://github.com/intel/xess/blob/main/doc/xess_fg_developer_guide_english.md): The proxy swap chain is self-generated and scheduled; non-Intel GPU uses background threads and internal high-priority queues; XeLL must be integrated, and superposition of other delay frameworks is not supported.
- [Intel XeLL Development Guide](https://github.com/intel/xess/blob/main/doc/xell_developer_guide_english.md):Sleep before input; VSync alignment optimization explicitly qualified for Intel. The true frame rate of 30FPS in the NVIDIA log cannot be directly interpreted as proving that XeLL is performing Intel-specific optimizations.
- [Microsoft SetMaximumFrameLatency](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_3/nf-dxgi1_3-idxgiswapchain2-setmaximumframelatency): This value is the upper limit of queuing allowed in the swap chain. The native interface is only applicable to waitable-object swap chains. The difference found in this round of probes is that the XeSS non-waitable agent also accepts this call; the agent reading back does not prove that the bottom layer has taken effect, and the upper limit is not equal to real-time occupancy.

This round only delivers troubleshooting evidence, scripts and reports. There are no modifications to product implementation, UI statistics/drawing frequency, runtime libraries/models, global drivers or real user configurations; no main merging, pushing, releasing new packages or shutting down. The old work tree and input protection, source code bundle and final status are shown in the external final receipt of this round.
