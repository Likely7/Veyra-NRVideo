# 1a Exactly repeated input and whole chain reuse: the premise that the picture remains unchanged is not established

## Actual product chain counterexample

The first natural picture truly decoded using M1, with fixed pixels and color semantics, input continuously 300 times, and the PTS/serial number is truly incremented each time; the SDK/optical flow/time domain history continues to be retained after one round of processing. Graph does not inject 2a cache, and there is no production duplication skipping changes. Full RGBA, byte-by-byte comparison, and SHA256 are read back in testing only; processing timings do not include readback. It is not a CPU model stand-in, nor is it a 30-in-60 material of the actual card of the host computer.

RTX5070/616.56/Lecram F95FEB original byte, native EXE `082bb45fc1f3567e6312d0b947c77d098d023f5b260f016b09948478ed8ffb33`, build 3e28be0. Each of the five groups has three independent rounds, with a total of 4500 source frame processing: 15/15 native measurements are valid, debug0, the device is normal, and the actual NR/SR Evaluate number meets the requirements.

| Configuration | Three rounds of A-A different frames | Multiplex first frame on different frames of A (300 per round) | The next 100 frames are different from the previous frame | MAE on first frame median (0–255) |
|---|---|---|---:|---:|
| NR1 layer, external anti-flicker switch | 0/0/0 | 299/299/299 | 100 | 0.560520 |
| NR1 layer, external anti-flicker on | 0/0/0 | 299/299/299 | 100 | 0.555252 |
| NR1 layer + DLSS SR4K | 0/0/0 | 299/299/299 | 100 | 0.609764 |
| DLSS SR4K only | 0/0/0 | 299/299/299 | 100 | 0.166118 |
| All effects off | 0/0/0 | 0/0/0 | 0 | 0 |

raw data `E:/项目/Veyra/logs/perf-nr-20261004/static-M1-v1-{nr,nr-temporal,srnr,sr,off}-r{1,2,3}/`: 300 lines of frames.csv, complete 11 key frames, console/engine log, result.json. The three rounds of output sequences have the same SHA frame by frame, and the noise floor is 0;`static-M1-v1-summary.json` / `static-M1-v1-comparison.json`. `nr-static.py B2a static-M1-v1`and report are all exit0. Successful measurement does not mean that the optimization has passed.

## Decide

Requirement 1a of 9.4 of the plan "should not change the screen", and 9.5 requires that if the screen is inconsistent, fall back or turn off the default. The exact same source pixel in the current chain does not guarantee that the next complete processing output will be the same. The first subsequent frame has 736,284 RGBA bytes changed; there are still changes after continuous warm-up. It cannot be attributed to random noise, because independent A-A repeats the same; nor can it be inferred that the entire SDK chain is stateless just from the "external anti-flicker switch".

Therefore, we reject "repeat input exactly → do not advance NR/SR/optical flow → reuse old complete output" as the default optimization that does not change the picture. No production candidates have been added, no production code needs to be revert, and the original behavior is retained. You can't replace the graphics contract with a huge computational savings, and you can't claim that all NR runtimes or other GPUs have the same difference.

GPU precise comparison, odd boundary/Alpha and real WGC ratio will continue as E3 independent measurements, which does not mean that the product will enable the entire chain skip. 1b cannot double the 60fps work budget based on 30fps content while the enhancement is still processing each transport frame; it needs to wait until the actual deduplication processing contract is established. The coincidence of explicit reset after pause and residual-only belongs to 5c, which must be measured separately and cannot be directly denied or passed by this counterexample.
