# Software link optimization (Task 2, 2026-10-10) execution record

## Authorization and Scope

- Users have successively requested: "Let's start optimizing and get it all done." "Create an archive before starting, and then open a branch. If the result is that the performance deteriorates, just return it."
- The scope is capture input → connection between effects → present / on-screen, and owner thread scheduling. VFG is another task, in `claude/vfg-20261010` The branches are implemented independently and the two sides are not dependent on each other.
- The DLSS/XeSS/FSR, NR, and SR models will not be changed, nor will the runtime library, driver, and user configuration be changed. No merge/push/Release.

## Archives and branches

- checkpoint label `checkpoint/pre-claude-perf-20261010` Point to main `5ba186a`. 
- bundle and start.json are in `E:/项目/Veyra/archives/claude-perf-20261010`, verified.
- branch `claude/pipeline-20261010`, working tree `E:/项目/Veyra/worktrees/pipeline-20261010`. 
- Build:`py -3.11 -I E:/项目/Veyra/tmp/claude-perf-20261010/build.py pipeline`. 

## Test method

- Native RTX 5070, 2560×1440 320 Hz screen, VSync automatic.
- capture card KUHAIMI 27P, 2K60 NV12, signal source PS5.
- Each set of steady-state windows is 20 seconds; the old and new behaviors are switched using the test environment variables of the same EXE.
- script `tests/claude-perf-20261010/harness/ab.py`,log `logs/claude-perf-20261010/pipeline/`. 
- Screen side time aligned frame by QPC with software log using PresentMon 2.6.0 (administrator run): Script `pm_join.py`,data `logs/claude-perf-20261010/presentmon-prio.csv` and `.join.json`. 
- Two sets of standards when changing cards midway (MCS 4K-T911, NV12 only has "@120", the frame rates of the two sets of sources are 60/120 respectively) `invalid-*` Invalid, not used in conclusion.

## result

| item | submit | in conclusion | evidence |
| --- | --- | --- | --- |
| C1: Logging Present→ on-screen time (DXGI frame statistics, VSync present) | d49b145, f95f1b3 | **reserve** | Compared with PresentMon in the same field, 4X overload P50/P95 3.58/6.35 ms (PresentMon) vs. 3.59/6.36 ms (log); 2X 2.04/3.70 vs. 2.06/3.68; no effect 1.86/3.28 vs. 1.82/3.19. The first version only takes the latest displayed frame for each query, which is too low when overloaded. It has been changed to include the frames displayed between two queries at the same time (according to the VSync upper bound). The synthesis mode query (IDXGISwapChainMedia) returns unavailable (-1) on this machine, and the synthesis method is still based on PresentMon (Hardware Composed: Independent Flip) |
| C2: Display the synchronization description and add "Allow tearing / G-SYNC·FreeSync to wait for up to one refresh" | 6d64882 | **Reserved**, only change the prompt, the default is still automatic (VSync) | zh-TW/en/ja updated |
| C3: A frame generation group whose content is repeated or judged to be invalid but has been fully calculated. It is also used as a calibration sample for pairing rhythm. | 733bc2a, ade8af0 | **reserve** | Still black point 60→30 + NR + VFG 2X: original frame callback → present 41.12/41.44 → **29.07/29.37 ms**, frame rates are both 30.01; moving pictures remain unchanged (29.27/29.63 vs. 29.28/29.65 ms) |
| C7: Before real-time source present, confirm that the exchange link can be connected. If the frame interpolation expires, it will give way directly. | 406eb99 | **Negative optimization, returned 548a0f8** | 2X is completely unchanged from no effect; 4X overload frame rate 191.0 → 170.9 fps, expired frame interpolation 46 → 521, on-screen time unchanged. When the PresentMon display is overloaded, the main reason why on-screen is slow is not the swap chain queuing. |
| The present queue is raised to high priority (the test switch VEYRA_TEST_PRESENT_QUEUE_PRIORITY=high is already available) | No code changes | Not adopted | PresentMon alternates 4 times: normal/high priority Present→ on-screen 3.58–3.67 / 3.61–3.63 ms, original frame capture → on-screen 28.8–28.9 / 28.7–28.9 ms, all within the error (consistent with the conclusion of 10-04) |
| C4: Merge and connect small passes | — | Don't do it | 1440p capture downgrading 0.09, residual synthesis 0.15–0.17, on-screen copy 0.02 ms, the total is less than 0.3 ms, merging can save up to 0.1–0.2 ms, and there is a risk of bit-by-bit consistency |
| C5: owner thread blocking point | — | Don't do it | All groups (including 4X overload) present command slot wait is 0 |
| C6: Insert other passes during optical flow | — | Don't do it | Optical flow is about 1.2 ms. The downstream NR depends on the optical flow result. There is no pass in the link that can parallel it. |

## Corrections to previous plans

- The plan states "Present → on-screen P50 8.9 / P95 21.8 ms when using VFG 4X, original frame capture → on-screen P95 50 ms", but it did not happen four times in a row today.
- PresentMon results with the same configuration today: Present→ on-screen 3.6 / 6.4 ms; Present → graphics card work completed 1.3 / 2.2 ms; original frame capture → on-screen P50 28.8 / P95 35.5 ms.
- During that overload, the "graphics card work was completed" was 5.0 / 18.8 ms late. This was mainly due to the copy before present waiting for the graphics card, not the swap chain queuing. Therefore, the premise of C7 is invalid and has been returned.

## C3 still picture

- The first version (733bc2a) did not work with a stationary black field (41.13 vs. 41.10 ms).
- reason:`resolveGeneration` It will be cleared after a group of frame interpolations are all invalidated. `hasGenerated`, and the first version still requires it to be true.
- ade8af0 instead identifies fully-computed groups by the actual generated frames within the group. Comparison with EXE after correction: 41.12/41.44 → 29.07/29.37 ms (`s2-c3a-old` / `s2-c3b-new`). 
- The original frame in a still picture is inherently the same as the previous frame. The real benefit of this is that the moment the picture moves again, the pairing rhythm is still in a calibrated state, and it no longer starts with a complete pairing delay and takes about 1 second to slowly converge.

## return

- `py -3.11 -I tests/claude-perf-20261010/harness/regress.py pipeline ...`: chain, contracts, hdr, presenter, lifecycle, sr, video, rollback, inactive, inactive-node, slider, menu, components, all 13 groups passed.
- Final code (ade8af0) receipt `logs/claude-perf-20261010/pipeline/tests-20261010-223935/receipt.json`;C3 corrects the previous round `tests-20261010-223027` All passed as well.
- donor 1614 file is consistent item by item; final build `logs/claude-perf-20261010/pipeline/build-20261010-223917`. 
