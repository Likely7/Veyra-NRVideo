# VFG special optimization actual measurement (2026-10-07)

Status: This machine has passed the VFG special short test and has reached some of the main gear targets; there are still clear restrictions on higher magnifications.

Only the VFG is modified in this round. DLSS/XeSS/FSR implementation, default selection, admission policy, NR algorithm, shader, runtime library and user configuration maintenance. The core source code ddf71b1, the isolated branch codex/vfg-optimization-20261007; main, released 2.0.5 and other working trees remain unchanged. The final candidate shows version 2.0.5-vfg-test, which is not the new official version.

## Implementation and reasons

Source 30fps gives each input pair about 33.33ms calculation budget, but 4X present takes about 8.33ms once. Although the original version has an independent GPU rendering queue, the same CPU thread still calls the VFG in a group before advancing the rendering. The segmented measured NvVFX_Run averages about 6.2ms/time, Medium4 takes three times, and parameter setting only takes microseconds. The original total enhancement time of about 19ms is lower than the source frame budget, and it cannot prevent the ready frame interpolation from being blocked by the CPU submission of about 22ms.

First, follow the fixed official sample to reduce repeated input of binding and magnification settings. Medium4 still reaches 83fps, which does not prove to be faster. Then only the real-time VFG enables bounded worker threads, and CUDA inference is still serialized in a stream; the graph owner only queues the producer/consumer fence and outputs GPU copy, and the independent rendering queue and original PTS, expiration threshold, audio double speed, batch lease and command-slot upper limit are all retained. Up to 14 accepted but unfinished SDK subtasks, covering two sets of 8X outputs, will be explicitly rejected before joining the GPU to wait when the queue is full.

Each output slot independently records Pending/Succeeded/Failed. After the GPU copy is completed, the SDK success must be checked; the failed slot is not allowed to become Valid. The accepted task must be released when it is rejected, exited or rebuilt. The exception path must be drained of CUDA writes first; the SDK image, import mapping, semaphore, stream and DLL can only be destroyed after stopping the worker and joining. Normal frames do not add CPU fence wait or pixel readback. Export retains the synchronization SDK determination path.

Official API/Source: [VFG 1.3.0](https://docs.nvidia.com/maxine/vfx/1.3.0/Filters/VideoFrameGeneration.html), [Fixed MIT sample 52011f89](https://github.com/NVIDIA-Maxine/VFX-SDK-Samples/blob/52011f89c1741d06b40ea312af1f20be8be9ec62/apps/VideoFrameGenerationEffectApp/VideoFrameGenerationEffectApp.cpp). The existing THIRD_PARTY_NOTICES has been registered from the same source; no SDK/model/DLL has been added to Git.

## Condition and caliber

Native RTX5070 12GB, driver 616.56. Original GTA6 video 3840×2160/30fps, single-layer original NR internal 1080p, intensity 1, style 0, zero motion, control/anti-flicker/SR/HDR/color adjustment off, GPU normal actual class2, rendering queue priority 0, window 1280×800, Auto synchronization, output frame limit off. **VFG still handles 4K, 1080p is NR internal size only. ** Independent process per mass/magnification, normal playback, about 5 seconds warm-up + 20 seconds observation, serial and single time less than 300 seconds; no competition for GPU pressure or modification of system driver/display/user configuration is started.

Original video 14115273308 bytes and mtimeNs1789034773254693400 are used to check the existing identity and the complete SHA256 before reuse 93db61292353f19aaf6bfa2fbd3a094d1140300785ab2d93b0c06aa7881f8b3f, this round does not claim to recalculate the 14GB hash. Original NR SHA256 E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E; the five included VFG files are completely consistent with the official 2.0.5 manifest, SDK1.3.0/nvidia-vfx0.2.0.0.

FPS is the median of the application's actual rendering submission readings in a 1Hz observation window, not physical screen FPS or screen end-to-end latency. CPU P95 is the median rolling P95 of each log, and cannot be called the combined P95 of the entire segment; the GPU stage includes cross-queue handover and actual corresponding work, and is not a pure model kernel time. The script passed means sampling, backend, and exit contracts, which does not mean that each magnification is fully run. The system's daily desktop applications are not closed without authorization, and the GPU occupancy/clock will change in a single round. Therefore, adjacent originals/candidates and synchronous submissions are compared, without the need for non-adjacent GPU time-consuming calculation algorithms to speed up.

## Full range and adjacent comparison

| magnification | source 30 target fps | Low front → back | Medium front → back | High front → back |
| --- | ---: | ---: | ---: | ---: |
| 2X | 60 | 60→60 | 60→60 | 37→60 |
| 3X | 90 | 90→90 | 82→90 | 30→60 (downshift) |
| 4X | 120 | 112→120 | 84→120 | 30→58 (downshift) |
| 5X | 150 | 123→150 | 74→150 | 33→52.5 (downshift) |
| 6X | 180 | 130.5→180 | 57→174 (downshift) | 33→38 (downshift) |
| 7X | 210 | 131.5→210 | 34.5→178 (downshift) | 32.5→36 (downshift) |
| 8X | 240 | 128.5→240 | 30→156 (downshift) | 32→40 (downshift) |

"Before" is the official 2.0.5 diagnosis reference of the previous round, and "after" is the 21 final candidate groups of this round. The non-adjacent matrix is not used for precise attribution percentages; the adjacent controls below are used to calculate returns.

| control | Original fps | Candidate fps | promote | Original CPU rolling P95 median ms | Candidate CPU rolling P95 median ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| medium4 | 80 | 120 | 50.0% | 23.450 | 1.198 |
| high2 | 35.5 | 60 | 69.0% | 30.940 | 1.079 |

The same candidate's control group Medium4, which only forces synchronous submission, is 76.5fps; the corresponding normal asynchronous group is 120fps, supporting the causal explanation of "the present thread is occupied by SDK calls".

The first round of Medium4 was 120fps (previous 83–84), High2 was 60fps (previous 37); the first round of Medium8 was 191fps, but the final matrix may fluctuate and continue to downshift, so it cannot be claimed that 240fps meets the standard. Medium 6 and above and High 3 and above must be judged one by one according to the target and downshift status, and cannot be inferred from the color of the performance ball. The optimization does not reduce the inference complexity of the VFG model; more timely present will increase the actual rendering work, and GPU utilization/stage time is not guaranteed to decrease.

## acceptance

- Final candidate build candidate-build-v3 exit0, EXE SHA256 `751e1032cd3b2c00d1e95bf9c80bd4e5dba746b9b63fe4f16fba03a955b78653`, core source code ddf71b1.
- 21 sets of original films are played normally, and 5 sets of adjacent/synchronous control are all sampled and exited; whether the run is full is determined according to the table above.
- 8/10-bit, three-quality, 2X–8X, mirror cut/same CUDA address refresh/reverse motion/parity and 2X→4X→8X recovery: 720p sync, 720p asynchronous, 4K asynchronous each failed 913 items, and finally the EXE passed the 720p check; 168 synchronous/asynchronous frame interpolation GPU pixel hashes were consistent.
- GUI hot switching quality/magnification, VFG↔DLSS6X, pause/seek/zoom, full screen entry/return, list/node preset and restart passed; the missing VFG runtime library uses the original startup to migrate to FSR2X and continues to play without modifying the sharing policy. After the asynchronous Run is rejected, the actual FG is closed and the original frame is continued without waiting for suspension. The GUI independently exports workers to maintain synchronized SDK decisions, and 8 source frames output 64 frames/240fps.
- VFG settings/presets/session and magnification/PTS unit test 331 item 0 failed.
- 21 groups of 720p triple quality × 2X–8X actual NVENC export and 4K GTA short film native NR+VFG4 export passed; each group of source 8 frames, output 8× magnification, HEVC/CFR and strict incremental PTS check, passive frames are discarded. The boundary hold is still counted according to the original export contract, and all outputs cannot be called neurally generated frames. Canceling and missing runtime library export failed to clear and pass.
- Failure record retention: The first two asynchronous rejection assertions mistakenly regarded the fgEnabled request saved in QML as the actual backend; the first missing runtime assertion mistakenly believed that the old policy must turn off FG, and the FSR was actually migrated; the first eight-frame MP4 export assertion did not consider microsecond time_base rounding (16 frames, nominal 60fps, average 59.999925fps). The test was passed after correcting it according to the actual interface and time scale, and the product was not modified to accommodate the test. Settings-tests missed the necessary absolute output directory for the first time and exit2. After completing the parameters, 331 items passed.

4K short test and pixel inspection do not represent long-term stable acceptance of all 40/50 series, all drivers, real capture/streaming or the entire film. The 10-bit test verifies the SDK coding layout, movement and lens cutting, not the HDR look and feel acceptance. NVIDIA graphics memory growth has not been repaired; the postponed leak investigation will not be resumed in this round. The recovery strategy after aging of high-magnification complete cost samples still uses the old version, and has not been extended to other frame generations by modifying the shared admission strategy.

## Evidence and use

The commands are all run in E:/项目/Veyra/worktrees/vfg-optimization-20261007: python -B scripts/acceptance/vfg-opt-build.py candidate-build-v3; vfg-opt-run.py matrix and matching case; vfg-opt-native.py; vfg-opt-lifecycle.py; vfg-opt-export.py; vfg-opt-report.py; vfg-opt-control.py and vfg-opt-run.py audit.

Log/raw JSON in E:/项目/Veyra/logs/vfg-optimization-20261007; Build build/vfg-optimization-20261007; Standalone test app/prof ile, output video, and GPU pixel results are in tests/vfg-optimization-20261007; cache/TEMP/TMP is in tmp/vfg-optimization-20261007; immutable baseline/Git The bundle is in archives/vfg-optimization-20261007; the final receipt is verify/vfg-optimization-20261007. There is no modification of the old guard/start to release new files, no merge/push/Release or shutdown.

The local candidate is copied independently from the official NVIDIA package, replaces the current EXE and rebuilds the package manifest. The original bytes of QML/runtime/model are retained. Test loaders, logs, private profiles and media do not enter the candidate package. The corresponding source code is provided with the local candidate. It is recommended to first use the original film, ordinary GPU priority, and single-layer 1080NR to verify Medium4/5 or High2; higher levels are judged according to the actual output status.
