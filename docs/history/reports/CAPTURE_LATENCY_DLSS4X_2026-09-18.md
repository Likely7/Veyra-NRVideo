# VC-007PRO / NR / DLSS 4X real card latency comparison

## survey contract

The user changed the original request from XeSS 4X to DLSS 4X. This cycle is in `codex/frame-pacing-20260918`, benchmark submission `a471474a972ef4618002925255cf999123bc0e6f` Add diagnostic and real card test entrances without modifying the synchronization algorithm.

- Real card: VC-007PRO, DirectShow format index 12, 3840x2160, request 30fps, NV12. The actual callback is closer to 29.97fps.
- Effect: NR real-time file, NR/optical flow internal 1920x1080; source image, DLSS FG, image output are all 3840x2160; SR is turned off. Not native 4K NR.
- Native machine: RTX 5070, driver 616.56; 2560x1440 / 100Hz SDR monitor; test window frame 1280x760, and finally blit zoom to the window.
- The four rounds are low queuing, uniform rendering (users call it front-end synchronization), Reflex request, and complete shutdown. Display synchronization uniformity allows tearing; uniform rendering is Veyra's own implementation, not integrated RTSS.
- After each round of start-up, it is warmed up for 10 seconds and then officially sampled for 120 seconds. The real HDMI WASAPI audio inlet is turned on and the output is muted; the audio link is not stopped to reduce video latency.
- Currently, Reflex and FG enable explicit fallback and low queuing. So this time we can test the actual behavior of the Reflex option and cannot claim to have measured the latency of native Reflex + DLSS 4X.

## timing boundaries

The starting point is the capture driver call `SampleCB` the software time; the endpoint is the software time after the render function returns. HDMI scan/capture card internal processing/USB/driver delay before callback, DWM/display scan/pixel response delay after Present are not measured with external reference. The total elapsed time here cannot be called the physical end-to-end delay from HDMI to the screen.

NV12 is an uncompressed image. There is no H.264/HEVC/MJPEG decoder in this path, so you cannot fabricate a "capture card decoding time". Inbound includes capture checksums, locks and CPU copies, followed by mailbox reading, GPU upload/color transformation, optical flow, NR, residual composition, three DLSS interpolated frames, render wait, blit and Present.

The CPU and GPU are parallel, so the GPU stage cannot be added to the total CPU time; the P95 of each stage cannot be added directly. GPU FG batch already contains FG1/2/3. The entire GPU image interval is enveloped based on the first and last timestamps of the same frame, including dependent gaps and excluding blits in other columns. CPU ready is the time when the fence is completed when polling is observed, not the precise GPU completion time.

Link inbound to read frames by source/arrival, and processing to GPU stages by source/epoch/revision. The CPU uses the same steady_clock; the GPU only takes the difference in the GPU time domain and does not subtract directly across clocks. The presentation delay is calculated based on the events returned by Present within the official time window; the GPU/processing time consumption is calculated based on the source frames arriving within the official time window. The snapshot count may be a frame or two less than the full event window due to the 50ms sampling boundary.

All frame-by-frame logs are turned on, console logs are turned off, and files use 64KiB/250ms buffering. The log itself has measurement overhead, and the configurations of the four modes are consistent; no GPU pixel readback or additional pass-by-pass fence wait is added. With only one round/mode, small differences cannot claim universal benefits.

The driver rejected the request for 3 buffers and instead allocated 10 buffers, each of 12441600 bytes. The allocated capacity is not equal to the backlog of ten frames, and the 333ms delay cannot be deduced from this; the actual backlog of the mailbox should be used for another measurement.

## Execution and Evidence

All products are located in `E:/项目/Veyra/`: 

- Build:`build/frame-pacing-20260918`. 
- Build log:`logs/capture-latency-20260918/build.log`. 
- Raw logs, results, snapshots, associated CSV, summaries:`tests/capture-latency-20260918`. 
- Child process temporary directory:`tmp/frame-pacing-20260918`. 

working directory `E:/项目/Veyra/worktrees/frame-pacing-20260918`, build command:

```powershell
./scripts/build-isolated.ps1 -Root. -BuildDirectory E:/项目/Veyra/build/frame-pacing-20260918 -DependencyCache E:/项目/Veyra/build/frame-pacing-20260918/CMakeCache.txt -TempDirectory E:/项目/Veyra/tmp/frame-pacing-20260918 -DisplayVersion 1.4.2beta -Targets veyra_presentation_pacing_tests,veyra_capture_tests
```

Build exit0, updating only the diagnostic test program and its product libraries; the GUI executable is not relinked this round. Real card enumeration use `veyra_capture_tests.exe --list`, the results are shown in `devices.txt`. Formal testing uses:

```powershell
./scripts/test-frame-pacing.ps1 -Output E:/项目/Veyra/tests/capture-latency-20260918 -Name low -Mode 0 -Sync 0 -Multiplier 4 -Seconds 120 -Scenario capture-nr
./scripts/test-frame-pacing.ps1 -Output E:/项目/Veyra/tests/capture-latency-20260918 -Name even -Mode 1 -Sync 0 -Multiplier 4 -Seconds 120 -Scenario capture-nr
./scripts/test-frame-pacing.ps1 -Output E:/项目/Veyra/tests/capture-latency-20260918 -Name reflex -Mode 2 -Sync 0 -Multiplier 4 -Seconds 120 -Scenario capture-nr
./scripts/test-frame-pacing.ps1 -Output E:/项目/Veyra/tests/capture-latency-20260918 -Name off -Mode -1 -Sync 0 -Multiplier 4 -Seconds 120 -Scenario capture-nr
python scripts/acceptance/analyze-capture-latency.py E:/项目/Veyra/tests/capture-latency-20260918
```

## Actual measurement results

The exit codes of the four rounds are all 0, and the actual measurements are 120.010, 120.042, 120.020, and 120.047 seconds respectively. P95 means that 95% of the samples do not exceed this value, which is not the worst case scenario. The units are all in milliseconds.

| model | Call back the original frame to Present and return P50 | P95 | Max | Submit FPS | actual mode |
| --- | ---: | ---: | ---: | ---: | --- |
| low queuing | 42.211 | 42.553 | 43.223 | 119.873 | low queuing |
| Uniform rendering (front-end synchronization) | 42.290 | 44.784 | 48.074 | 119.883 | Even presentation |
| Reflex request | 42.188 | 42.518 | 43.408 | 119.880 | Fallback low queue |
| Completely closed | 42.184 | 42.507 | 43.105 | 119.886 | closure |

This machine, this set of configurations did not measure significant latency gains from low queuing or the Reflex option being turned off. The tail wait for uniform rendering is higher, and the commit interval P95 also increases from 8.750ms off to 9.670ms, which cannot be claimed to be smoother in this scenario. The monitor is only 100Hz, and the approximately 119.88 in the table is the Present submission rate, not the full screen display rate.

### CPU/Scheduling Segmentation

P50/P95 per square. After the original frame is ready, the generated frames of the same pair of A/B are still presented sequentially, so the original frame is ready earlier than the entire batch of FGs.

| Stage | low queuing | Even presentation | Reflex request | closure |
| --- | ---: | ---: | ---: | ---: |
| Callback verification, locking and CPU copying | 1.013 / 1.165 | 0.998 / 1.163 | 1.008 / 1.173 | 0.993 / 1.149 |
| Copy completed to mailbox for reading | 0.007 / 0.012 | 0.007 / 0.017 | 0.007 / 0.011 | 0.007 / 0.012 |
| Start reading the processing map | 0.014 / 0.018 | 0.014 / 0.018 | 0.013 / 0.018 | 0.013 / 0.018 |
| CPU processing graph submission (overlap with GPU) | 2.035 / 2.412 | 2.076 / 2.484 | 2.010 / 2.379 | 2.062 / 2.464 |
| where command slot waits | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |
| Submission ends to the original frame ready observation | 7.027 / 7.509 | 7.077 / 7.764 | 7.058 / 7.535 | 7.014 / 7.493 |
| Original frame ready to Present start | 31.825 / 32.319 | 31.924 / 34.261 | 31.816 / 32.282 | 31.798 / 32.269 |
| Original frame rendering function call and adjacent bookkeeping | 0.213 / 0.344 | 0.213 / 0.340 | 0.211 / 0.342 | 0.214 / 0.344 |
| Call back to the original frame ready (accumulated) | 10.145 / 10.614 | 10.235 / 10.936 | 10.151 / 10.610 | 10.143 / 10.608 |

NV12 compression decoding: Not applicable. GPU upload/color conversion see next table. The CPU submission also includes write upload buffering, driver calls, etc. This time it is not further hard-coded into unmeasured values.

### GPU stage

| Stage | low queuing | Even presentation | Reflex request | closure |
| --- | ---: | ---: | ---: | ---: |
| NV12 GPU upload/color conversion | 0.190 / 0.198 | 0.192 / 0.200 | 0.191 / 0.198 | 0.188 / 0.197 |
| Optical flow and its preparation | 1.029 / 1.170 | 1.028 / 1.160 | 1.031 / 1.162 | 1.030 / 1.164 |
| NR | 6.130 / 6.501 | 6.126 / 6.524 | 6.126 / 6.494 | 6.126 / 6.462 |
| Residual synthesis | 0.232 / 0.418 | 0.233 / 0.414 | 0.232 / 0.419 | 0.233 / 0.419 |
| DLSS interpolation picture 1 | 2.609 / 2.835 | 2.638 / 2.868 | 2.635 / 2.863 | 2.607 / 2.827 |
| DLSS interpolation picture 2 | 1.485 / 1.708 | 1.505 / 1.739 | 1.508 / 1.734 | 1.483 / 1.705 |
| DLSS interpolation picture 3 | 1.482 / 1.700 | 1.503 / 1.722 | 1.507 / 1.723 | 1.482 / 1.698 |
| DLSS three total batches (including the above three lines) | 5.647 / 6.009 | 5.830 / 6.156 | 5.724 / 6.089 | 5.638 / 5.999 |
| Figure GPU head and tail interval (excluding blit) | 13.717 / 14.169 | 13.822 / 14.308 | 13.792 / 14.252 | 13.708 / 14.124 |
| Finally blit to window (per rendering) | 0.027 / 0.029 | 0.028 / 0.029 | 0.027 / 0.029 | 0.027 / 0.029 |

SR with Video HDR turned off, no corresponding GPU samples. The above is the complete section covered by the timestamp of the existing stage. The NR/optical flow stage includes related preparation steps, which does not mean that it only covers a single core of the supplier.

### Generate frames, stability and counts

| index | low queuing | Even presentation | Reflex request | closure |
| --- | ---: | ---: | ---: | ---: |
| B callback to generate frame Present P50 / P95 | 25.538 / 34.227 | 25.607 / 36.672 | 25.518 / 34.181 | 25.502 / 34.181 |
| A callback to generate frame Present P50 / P95 | 58.904 / 67.598 | 58.981 / 70.040 | 58.883 / 67.554 | 58.869 / 67.558 |
| All submission intervals P50 / P95 | 8.364 / 8.774 | 8.310 / 9.670 | 8.367 / 8.762 | 8.372 / 8.750 |
| The original frame is delayed for the first 30s/last 30s of P50 | 42.250 / 42.216 | 42.327 / 42.223 | 42.208 / 42.177 | 42.196 / 42.166 |
| Original frame rendering event sample number | 3597 | 3598 | 3597 | 3598 |
| Number of generated frame rendering event samples | 10789 | 10793 | 10791 | 10794 |

The generated frame contains information about A and B. The B age of about 25ms cannot be regarded as the input response delay of the entire picture. The median A/B measured arrival interval is about 33.37ms; 4X does not change the input sampling from 30Hz to true 120Hz.

Four rounds of formal sampling segments: NR/FG is always activated, capture dropped increment 0, frame generation skips increment 0 before execution, and expires increment 0 after execution; command slot wait is 0; no queuing accumulated over running time. There are 3 skip opportunities and provider warmup each during the warm-up period. In the first 0.85 seconds of the official window, the most recently skipped restricted state is still adopted. Limited samples account for about 0.72%. The entire run cannot be described as the restricted mark never appears. There is no new skip in the formal paragraph.

Few generated frames are missing CPU ready Observations: Low Queuing 18, Even 7, Reflex 7, Off 12. Relevant ready segments skip these samples; total elapsed time with complete callback/Present remains. Missing values are not filled with 0, and all original frame ready samples are complete.

## Root cause scope and recommendations

The main visible delay is the approximately 32ms rendering wait after the original frame is ready, not the 42ms spent on GPU operations.`EngineController.cpp` use `liveInterval + processingAllowance` For real card DLSS pairwise scheduling: the native source interval is about 33.33ms, and the original frame enhancement budget is about 8.3ms. Therefore, the original frame target is about 41.6ms after the B callback, and then the actual scheduling and Present are superimposed.`FgRecoveryBudget.h` The budget comes from recent GPU base processing costs,`PresentationScheduler.h` Then arrange three interpolations and B according to the subframe PTS.

Four selectable modes share this basic timing. Turn off and undo the new synchronization behavior, but retain the basic ordering of frame generation; low queuing cannot omit this section just by name. The 30fps interpolation must wait for the subsequent frame to arrive, which is a causal constraint; however, the current specific whole frame delay amount is an implementation strategy, and it cannot be directly claimed that all approximately 32ms are physically irreducible. To reduce it, you need to verify the entire set of A/B/original frame timing, rather than deleting a sleep and causing frames to be serialized, reversed, or dropped.

In this scenario, priority is given to keeping closed or low queuing; there is no evidence to support recommending uniform presentation to reduce latency. The next only task is to use the same dynamic input with external high frame rate shooting, measure the difference between the HDMI source picture and the capture preview, and then evaluate the reducible part of the basic frame generation timing. This round is only measured, and the schedule is not changed to create benefits.

## Authenticity and delivery checks

The real running log has NR in all four rounds. `CreateFeature id=18 result=0x1 seh=0`, DLSSG `Create ... result=0x1 seh=0`, DLSSG `Evaluate ... generatedCount=3 ... result=0x1 seh=0`, NVOF Create/execute is successful; the fourth round is not `[ERROR]`, release normally and clean stop. Not performed on RTX 30/40, does not scale to RTX 5070 results to these cards.

Add 20 seconds `signal-check`(Same configuration, shutdown mode) exit0, screenshot is independent of four rounds of data:`scripts/acceptance/capture-test-window.py` The first time the screenshot was refused due to window occlusion, then the test window was only brought to the front and the retry was successful.`signal-check.png` It has been visually verified that it is the main interface of PS5 PlayStation Plus, not a black frame, not a device test picture; the RGB average is about 39.45/38.35/35.15, and the range is 0..255. There is no automatic operation of the user's host to enter the game. The scene is mainly based on the static main interface. The worst time-consuming and interpolated image quality of the dynamic game has not been accepted. The screenshots are only saved locally and are not uploaded.

Modify file:`CaptureCardSource.cpp`, `EngineController.cpp`(Only add detailed log),`PresentationPacingTests.cpp`(Real card entrance and sampling),`scripts/acceptance/analyze-capture-latency.py`, `scripts/acceptance/capture-test-window.py`, this report and WORKLOG. Analysis and generation `comparison.json`, `comparison.csv`, `stages.md` with each group `joined-presents.csv`, including the number of samples at each stage, mean value, P50/P95/P99/maximum value. Approximately 110MB of original formal test logs are retained as evidence, without intermediate packages or decompressed copies.
