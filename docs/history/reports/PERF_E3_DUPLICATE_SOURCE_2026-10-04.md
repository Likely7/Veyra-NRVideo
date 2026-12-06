# E3: Real WGC duplication ratio vs exact GPU cost comparison

Native RTX5070/616.56, Windows monitor in HDR; only captures the GDI child process window for isolation testing, no reading of the user desktop or other applications. The native program uses the product ScreenCaptureSource, the real producer fence and the bounded AVFrame lease, and then calls the accurate GPU comparator; the FP16 source compares RGBA. No NR/SR frame skip candidates are run.

## real screen source

`E3-own-window-v3-capture-r1` Three consecutive stages, 60 seconds each, native exit0, D3D12 debug error0, device normal, producer dropped frames 0.

| actual source stage | Number of frames received | Repeat frames exactly | Repeat ratio (including the first frame as the denominator) |
|---|---:|---:|---:|
| Stationary stripes, requesting redraw every 16ms | 1476 | 1475 | 99.932% |
| The white frame in the stripe keeps moving | 1481 | 8 | 0.540% |
| Drag the position of this test window and the internal stripes will not move. | 1589 | 1588 | 99.937% |

The requested 60fps is not equal to the actual 60fps: 24.60, 24.68, and 26.48fps were actually delivered this time. Waiting for polling is not a duplicate frame and is not included in the denominator. Moving the window position will not necessarily change the pixels "captured inside the window"; this stage is not a statistics of the entire desktop window dragging, let alone a console game statistics. The compositorToReadMs of the WGC log contains clock/CPU observation errors, with a small number of negative values, and is not used for physical delay conclusions.

The original log, frame-by-frame sequence/PTS/accurate results/GPU timestamp/waiting time are located in `E:/项目/Veyra/logs/perf-nr-20261004/E3-own-window-v3-capture-r1/`;For running and file identities, see result.json and `E3-own-window-v3-summary.json`. 

## GPU comparison correctness and cost

From the GPL-3.0 source SAOG0721/Magpie fixed commit 27c5df91177a29b33be612e98274169f3d2fca49, port the 8×8 group merge and each group of single-shot atoms; four bounded loads replace Gather to adapt to the existing sampler-less root signature. See THIRD_PARTY_NOTICES and shader headers for source, modification, and original SHA; used for testing only. 19×17 odd size last pixel single LSB, SDR ignores alpha/FP16 comparison alpha, history update, epoch failure all passed; 300 repetitions + 300 change frames per size, three rounds of 3600 check calls in total, 12 of which established history. The first frame is not considered a repeat.

The following table excludes the first 11 frames of each segment, takes the median of each round, and then takes the median of the three rounds. Both readback waiting and history copy are read after they are actually completed; the unready results are not treated as the same.

| Dimensions/Contents | GPU dispatch ms | CPU fence waits for us | Total comparison path us (including saving history when changing) |
|---|---:|---:|---:|
| 1080p repeat | 0.0091 | 52.3 | 113.6 |
| 1080p changes | 0.0091 | 49.0 | 195.9 |
| 4K repeat | 0.0279 | 75.0 | 166.6 |
| 4K changes | 0.0304 | 78.0 | 306.7 |

The total cost of the change group is 195.5-246.8us for three rounds of 1080p and 297.9-348.1us for 4K, exceeding the 0.1ms threshold when there is no duplication in the plan. Each time this test waits in the idle queue, it cannot be pretended to be integrated into the CPU critical path income after actual playback; the full card frequency snapshot is attached with result.json. There is also a counterexample that the complete EnhanceGraph output is not equivalent, see PERF_1A_DUPLICATE_REUSE, so the comparator is not added to the default product.

Failure evidence is retained: v1 running package D3DCompile does not support cs_5_1, and was revised to cs_5_0 that does not require 5.1 features; v2 same-process test window was normally rejected by the product ScreenCaptureSource (to prevent self-capture), and was changed to an owned sub-process without relaxing product restrictions. Three rounds of v2 pure comparison are effective, but v2 capture fails; only v3 is used for complete results.

The E3 screen is partially completed; although the KUHAIMI27P real card can be enumerated, the host signal and 30/40/60 frame mode have not yet been confirmed by the user, and the card has not been collected and does not need to be replaced by synthetic materials. 1a refuses not to rely on this external notch; the rest of the optimization continues.
