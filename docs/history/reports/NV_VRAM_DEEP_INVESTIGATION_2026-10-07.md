# NVIDIA graphics memory continues to grow: original log recalculation and life cycle in-depth investigation

Date: 2026-10-07. The latest correction from users: **The actual feedback mainly occurs in NVIDIA, and this type of field problem has not occurred in AMD. ** Currently, NV is prioritized for troubleshooting; AMD static pool risks are reserved as independent, unconfirmed code risks.

Conclusion Status: ** Steady-state growth of NV confirmed, NR lifecycle call gap found; field allocation owner not confirmed, cannot claim to have been fixed. ** No changes were made to product code, DLLs, models, drivers or user configurations in this round. Normal playback tests use isolated copies of existing release packages/local fix2 packages; there are no stressors, competing loads, artificial memory filling, sub-agents, merges, pushes, releases or shutdowns.

working tree `E:/项目/Veyra/worktrees/nv-vram-deep-20261007`;branch `codex/nv-vram-deep-20261007`;starting point `aeb544cb63718787b9488be283ae54fc6ec3cc13`. Independent and immutable `archives/nv-vram-deep-20261007/start.json` SHA256 `6c4d9e48a0149b74ca5919533a723908af37f4d719bfb7da6a0d0a9ab1df5a27`, including 1707 existing version control files and two log identities. Do not modify old task guard or baseline.

## 1. Retrieve the earliest NV original log

The two logs are still in the local WeChat file directory. They were not found in the previous round and cannot be written anymore as the files do not exist. Original location:

`E:/wechat/xwechat_files/wxid_kcmlgkgv70mv22_d585/msg/file/2026-10/`

| document | Number of bytes | SHA256, consistent with 10-02 archiving |
|---|---:|---|
| `veyra-qml(8).log` | 18796703 | `03ba7ef42c6e55f7bf20909566fa635ed3eabd3e728c8ea257812d7e38bfb070` |
| `veyra-qml(12).log` | 9360645 | `d7f9793f1f38520a9a05988fbb5036a0244ca425fc332772e877b1298c6593c3` |

A byte-consistent working copy is located at `E:/项目/Veyra/logs/nv-vram-deep-20261007/inputs/`. Standalone analysis script `reports/nv-vram-deep-20261007/analyze_field.py` generate `field/*-analysis.json` and full sample CSV: 5039 usage samples for log8, 2353 for log12; segmented by process session, settings revision, full screen state, actual graph generation, and no reset window per reset-lifecycle. Two seconds are excluded before and after reset to avoid counting delayed observations into the stable segment. The original rows are also used to independently check the key intervals.

Common field conditions: RTX5060Ti 16GB, driver `32.0.16.1692`(616.92), capture 3840×2160/60 NV12, NR internal 1920×1080, optical flow on, SR/FG off; display 4K/165Hz, 225% scaling. The runtime log is marked as `community-Lecram-RTX50`, **The original field does not record the DLL SHA. It cannot be claimed to be completely consistent with the current DLL bytes of the machine, nor can it be extrapolated that the original NVIDIA NR is also affected. ** The file paths point to the 2.0.0beta6 / 2.0.0 packages respectively. The current round of fix2 source code cannot be used as field execution code.

## 2. Continuous growth without reconstruction or reset

Times below are log UTC; usage is DXGI process LOCAL statistics, MiB is 2²⁰ bytes. A count that exceeds the Budget or the physical capacity of the video card cannot be interpreted to mean that the onboard video memory actually holds those bytes, nor can this value differentiate between resident, paged, and private caches.

| original interval | LOCAL MiB | net increase | Average MiB/min | Number of log events: graph initialization/reset/scene switching/SetWindowPos/SetWindowRgn |
|---|---:|---:|---:|---|
| log8 session7, 10-01 13:09:43.188–13:16:04.144 | 1849→18501 | +16652 | 2622.67 | All 0 |
| log8 session15, 10-01 13:56:55.541–14:03:12.762 | 1819→17325 | +15506 | 2466.35 | All 0 |
| log12 session3, 10-02 13:10:25.501–13:15:00.690 | 4660→7696 | +3036 | 661.95 | The first four items are 0; SetWindowRgn 49 times |
| log12 session3, 10-02 13:27:04.767–13:33:37.474 | 15799→20687 | +4888 | 746.82 | All 0; only the swap chain is rebuilt during |

The "graph initialization 0" here is for the inside of the interval, and there is a graph before the start; the last line of the watchdog exchange chain reconstruction has a log, and **does not process the graph reconstruction**, so it cannot be said that the whole chain is completely unchanged. There are no watchdog events in the first three lines. The window API column counts recorded events, and no full API tracking of the old binary is performed. Zero logs does not mean that it has been proven that there are no unrecorded repeated calls. The command slot of log8 session7/15 has a high buffer level 4 and a high buffer level 1; the actual FG count is 0. It is not a problem that can be explained by ordinary application rendering queues getting longer, frame generation magnification being too large, or retaining one more image every time settings are changed; these high buffer levels cannot replace the tracking of the driver's internal queue.

log12 also has the same revision and processing window window interval 13:17:11.959–13:18:15.743, LOCAL is fixed at 9522MiB; continued processing is about 60fps. **incremental framerate does not prove that the pixel content is still moving**, the capture game may freeze due to focus changes; window/full screen pixel sizes are also different. Therefore, full screen is an existing trigger cue, but it is not yet a proven independent causal variable.

Short counterexample: log8 12:31:38.880–12:32:07.130, full screen, NR/optical flow are turned off, 1199→1199MiB, processing 1688 frames. Only 28.25 seconds, support continues to split the NR/optical flow combination, cannot be used as long-term leak-free acceptance.

## 3. The processing graph does not match the call to Shutdown1 of NR DLL

Current product call chain:

1. `src/pipeline/EnhanceGraph.cpp:1201` Create NR adapter;`:1205` Call this module directly `snippetInitExt`. 
2. Release Feature and destroy NR/core parameter blocks when closing.
3. `:3294` Restore IAT on adapter and `unload()`;** No explicit call `snippetShutdown1`**. 
4. NGX Core persists with the cache lifecycle, or goes away when the device session is closed `NgxCoreHost::shutdown()`, this is the Core link entry and cannot be directly equivalent to the independent entry that has called the NR DLL.

The original log8 has 42 NR Init_Ext, 42 Core Shutdown, and **0 explicit NR Shutdown**; log12 has 34, 34, and 0 respectively. There is no leaked parameter block warning. This gap predates the Core cache optimization of 2.0.4, and the optimized version cannot be regarded as the earliest starting point of failure.

Cross check: this item `tools/nr_harness/frame_loop.cpp:854`, `tools/media_probe/main.cpp:915` All are called after Feature/parameters are released `snippetShutdown1`;[Magpie fixed commit NR implementation of 27c5df9](https://github.com/SAOG0721/Magpie/blob/27c5df91177a29b33be612e98274169f3d2fca49/src/Magpie.Core/DLSSNRFilter.cpp) Also assign Init/Shutdown/IAT to the shared runtime session and execute it when the last owner exits. Fixed downloading copy of SHA256 `46c75e125e172c1c0bffc811a7bb9e9cbb8ebeb6627dd80cafaa7ca374937712`; Both local copies of this reading are consistent with this fixed identity.

**Qualitative: This is a lifecycle gap that requires priority verification, not a confirmed root cause of the 16GiB leak. ** from original log `core-host Shutdown1=0x1` There's no way to prove on its own that the NR private session was closed; but the lack of wrapper logs also doesn't prove that Core didn't clean up indirectly.`FreeLibrary` After printing "snippet module freed", it does not check whether the module is actually uninstalled, nor can it be equivalent to recycling all resources. Requires explicit ownership/module residency/assignment retirement evidence.

Even if it turns out that missed closure preserves the NR cache, it first explains "stop/rebuild recycling incomplete", which alone cannot explain the continued growth per frame after a single Init, no rebuild, no reset. Two types of problems cannot be lumped together into one root cause.

## 4. Normal load comparison of this machine

RTX5070 12GB / 616.56, 2560×1440/320Hz / 100% scaling; private profile, GPU Normal/class2. Use the existing M2 4K60 video to only splice it into 240 seconds without re-encoding, media SHA256 `380acd1aee98bea66e3d270130d4d47d9053c8ae3e7840db54ee609018ac6070`. Single layer Lecram NR / Internal 1080 / NVOF / FG off / Automatic picture control off; 40 seconds window, 150 seconds full screen, 30 seconds exit window. Only test normal playback and do not artificially create leaks.

| control | Steady full screen LOCAL | Main Qt Commit | Present contract | result |
|---|---:|---|---|---|
| Release 2.0.4, professional page | 2059→2059MiB, 142.796 seconds after deconversion warm-up | 8652 frames | Present(0,0) | Not reproduced, harness passed |
| Released 2.0.4, minimalist page, reduced animation, hidden full-screen controls | 1831→1831MiB, 141.663 seconds | 0 frames; video continues at 60fps | Present(0,0) | Not reproduced, harness passed |
| Local fix2, the same as the minimalist configuration, with 15 seconds of observation after stopping. | 1800→1800MiB, 142.614 seconds | 0 frames; video continues at 60fps | Present(1,0) | Playback samples are not growing; tail assertion failed, see below |

Old EXE `d01329aa6d9fbd6ac2d1eee294782f4cb9d233490595ed2e3e1a9ea12c16b2d6`; fix2 EXE `65fc23e33598d7efd77ea50ba8062a89beaacb29eb14369ffc78d03563312626`;Both packages of Lecram DLL are `f95feb54137ea11979f9b4ec4f00afd84b5c98a5624d3388fbf6a87714a39fcc`. In each round, the SHA of all files in the parent package is reviewed unchanged. Test QML only changes its own copy, and the original/user profile is retained.

Standalone PresentMon 2.3.1 only attempts to fetch against its own PID and unique session name, returning exit6 / ETW access denied. No elevation of privileges, reorganization of privileges, or stopping of other ETW sessions; no subsequent retries. **There is no actual PresentMode/Independent Flip/MPO allocation evidence this round to declare these paths proven. **

Available read-only diagnostics verified:`Win32_PerfFormattedData_GPUPerformanceCounters_GPUProcessMemory` WDDM DedicatedUsage / SharedUsage / TotalCommitted can be recorded according to its own PID, combined with process PrivateBytes / working set / handle and actual module resident; retain the original value of each LUID / phys instance, do not forcibly subtract these values from DXGI usage or logical resource size and name it as "driver leak". Scripts, command parameters, raw logs, failures and full receipts are in `E:/项目/Veyra/reports/nv-vram-deep-20261007/` with the same task `logs/`. 

Independent sampling after stopping provides counter-evidence: in the full sample of fix2, NR DLL and nvofapi64 no longer reside after stopping playback; WDDM DedicatedUsage is reduced by **1316.18MiB**, SharedUsage is reduced by 54.86MiB, and PrivateBytes is reduced by 1481.53MiB compared with the last sample before stopping. The engine log has been closed by graph/Core/source/device. **This machine can recycle a large amount of resources, and the failure to explicitly call snippet Shutdown cannot be directly identified as the root cause of this field. ** Core DLL still mapped nor does Core session still initialized.

This harness incorrectly requires `nrActive=false`, return to exit3, and the original failure receipt is retained.`nrActive` Actual reading of the old snapshot; after stopping `running=false`, FPS=0, but the old NR flag can still be retained and cannot be used as a resource survival interface. After correcting the test assertion, the independent normal play/stop contract use case **51.313 seconds exit0**: Confirm again that the module is uninstalled, DedicatedUsage is reduced by 1203.90MiB, and this short use case is not used to replace the long-term stability. Another candidate use case of 47.047 seconds was actively terminated without first confirming that the previous process exited, regardless of the conclusion; afterwards, it was checked according to UTC that the actual life cycle of the two players was 283ms apart, and there was no overlap. Subsequent runner adds a check to reject other players that are still alive before starting.

There is no reconstruction cycle or 30-minute acceptance of the same PID in this round, and the 4K display/225%/616.92/real capture combination is not reproduced. The default rendering contracts for old releases and fix2 are different, as is clarified in the table; neither has grown, and default VSync changes cannot be promoted as video memory fixes.

## 4.1 Deliverable read-only field capture tool

New `scripts/diagnostics/collect-nv-vram.ps1`, using the external read-only sampling method that has been verified in the real RTX process this round. Each target capture lasts up to 280 seconds; no starting/stopping the player, no injection, no driver or any application configuration changes, no administrator requirements, and no ETW creation. Verify PID, EXE path and process startup time to avoid PID reuse confusion; the output must be explicitly specified, the parent directory must exist, and overwriting of existing files must be refused. The disk file version, byte count and SHA256 are recorded when the module first appears. Missing/inaccessible fields are clearly marked as unavailable; process records without GPU count are recorded. `gpuAvailable=false`, do not fill in false zeros. File SHA is not equal to memory image verification; replacing files during operation will confuse the identity, and independent comparison needs to be recorded and restarted.

For example, the PID and absolute path must be replaced with the actual target; local R&D output is still only allowed on E drive:

```powershell
powershell -NoProfile -File scripts/diagnostics/collect-nv-vram.ps1 `
  -ProbeProcessId 12345 -OwnedExe 'E:\Veyra\veyra_qml_ui.exe' `
  -OutputPath 'E:\项目\Veyra\logs\nv-vram-deep-20261007\field-01.jsonl' -DurationSeconds 280
```

Continue to record the same PID and run the next segment, using a new output file name, without restarting the player; recording the moment of user switching and combining it with the application log, the script does not guess full screen, processing effects, DPI or pixel content. PowerShell parsing and the missing field check for no GPU process passed; the actual GPU sampling has been completed by the same API helper mentioned above, and this tool cannot be used as an allocation attribution tracker or video memory repair.

## 5. Next step and release conditions for NV priority

1. **Check the actual ownership and recycling of the NR runtime first. ** Design the ownership of direct Init/Shutdown/IAT in the device/runtime session layer. All Features/parameters are released first, and finally the owner closes the runtime; the recent graph cache and multiple NR layers must be counted together. You cannot call Shutdown during the destruction of each layer to kill other surviving Features together. Compare the memory, real module residency, and known own resources/heap retirement before and after the last session exit; record the results and SEH of Core and snippet respectively.
2. **Steady-state growth independent positioning. ** Affected NVs have the same machine, the same input content, and the same display pixel size. Test NR off, NR on zero motion, and NR on NVOF respectively. Then compare Present(0,0), VSync and normal window/borderless full screen separately; record the driver version, NR actual SHA, main Qt frame number, source content difference, submission/completion difference of three sets of fences, and graph/Feature generation. Without independent NVOF comparison, "NR+NVOF" cannot be attributed to one of them.
3. **Owner will be judged only after obtaining GPU allocation/destruction timeline. ** field User-initiated standalone ETW/GPUView/PresentMon or equivalent diagnostics only cover the target process; combined with own resource classification counts, distinguishes own resources, NR/optical flow private objects, Qt, rendering/driver additional processing. The appearance of the module cannot prove that the function is enabled, nor can it prove who has allocated the continuously growing resources. Existing NVIDIA App function entrance/manual selection is maintained, and previously revoked plug-ins are not reactivated for forced interception.
4. **Only do repair A/B under matching conditions. ** The first clear counterexample is native: Qt stops submitting frames while NR continues to work normally, without automatically causing a huge increase. Unreproduced 1440p/616.56/ file playback cannot cover 4K/225%/616.92/real capture. Changing drivers, DSR, registry, NVIDIA App, HDR or other user application settings are not automatically performed by Agent.
5. ≤300 seconds per native test process, ≤900 seconds per build, no GPU tests run in parallel. There is no need to create pressure to fill up the video memory verification; once the actual growth exceeds the diagnostic threshold or approaches the budget, the round is ended and the field is retained. The final field acceptance must still observe the original affected equipment, the same process/conditions, and report the actual sample duration and growth rate; several independent short tests cannot be added together to pretend to be the same PID.

The optional full-screen memory protection is a measure to mitigate triggering and stop new additions after exiting full-screen. The default behavior will not change this round. It has no proof of releasing existing reservations and cannot be written as a "radical cure". Multiple failures to rebuild the old watchdog's swap chain/handling map are no longer taken as evidence that any module has been excluded.

AMD's static bare resource pool and module uninstallation hazards continue to be archived; currently there is no corresponding AMD field, and the priority is reduced to an independent follow-up item. It is not a substitute for the above NV evidence and repair acceptance.
