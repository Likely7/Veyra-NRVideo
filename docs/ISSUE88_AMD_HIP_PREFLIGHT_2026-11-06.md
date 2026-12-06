# Issue #88: RX 9060 XT crashes on first frame with AMD NR - HIP subprocess self-test (2026-11-06, Claude)

- **Branch**:`claude/issue88-hip-preflight-20261106`, working tree `E:/项目/Veyra/worktrees/claude-issue88-20261106`. 
- **Baseline**: main `edd901e`. with 2.1.3 products `7a2d15d` In comparison, there is no difference in the code, only more documentation.
- **Status**: Not submitted, not merged, not pushed/Release, and not replied to the issue.
- **User request**: "Take a look at issues88 and fix it for him", and attached the reporter's `veyra-nr-crash-evidence.zip`. 

## evidence

**Reporter environment**:

- RX 9060 XT (gfx1200, Navi 44, 8 GB, 1002:7590); 
- Driver 32.0.32015.12012 (Adrenalin 26.10.2), in System32 `amdhip64_7.dll` is 10.0.3683.0,`amd_comgr_3.dll` is 3.0.0.0 (the two timestamps differ by about 6 minutes, and they are the same driver package);
- Windows 11 26200. 

**Crash situation**:

- 2.1.2 and 2.1.3 crashed a total of 14 times, all `amdhip64_7.dll+0x4A40A0` Access violation (read address 0x390).
- Both Small and Original models will collapse, each time about 200 ms after the first frame NR.

**minidump parsing** (use self-written minidump reading script, see `E:/项目/Veyra/reports/claude-issue88-20261106/`): 

- **The crashing thread** is a HIP internal thread: there is only `amdhip64_7.dll`, no frames for Veyra or lmxxf.
  - crash command `mov rcx,[rcx+390h]` is the first instruction of a function, when `rcx=0`, that is, an empty object is passed in.
- **The playback thread at the same time** is calling HIP in lmxxf and waiting:
  - After checking with call-return, the top lmxxf frame is `LmxxfNrRuntime.dll+0xA4A2E`; 
  - The place is `call [rsi+1C8h]`, the operation names referenced before and after are: `"hipInit"`, `"device"`, `"stream"`, loaded immediately after `c32_prefix_reference.hsaco`; 
  - That is, it is stuck on network initialization `hipStreamCreate(&stream)` , no gfx1200 cores have been loaded yet.
- **Module Source**: HIP and COMGR both come from the driver (System32), not copies packaged into Veyra.

## control

- **Upstream lmxxf issue 18**: Another RX 9060 XT (gfx1200), driver 26.10.1, running the same kernel set of 0.45 in Magpie, can display the picture correctly, but it is slow. So it is not that gfx1200 cannot create HIP streams at all.
- **Special features of the Veyra process**: By default, the GPU scheduling level of the entire process is set to Realtime (log `gpu-priority requested=5 actual=5`, the reporter does this every time). lmxxf on RX 9000 runs HIP in the main process; RX 7000 runs an independent worker process.
- **Native Probe**(`E:/项目/Veyra/tmp/claude-issue88-20261106/probe`): Use AMD core graphics and HIP 6.4 to create streams in four states: normal, first building a D3D12 device, then setting it to Realtime, and then setting it to High. All are normal. This machine does not have RDNA4 and HIP 7, and this result is not representative of the reporter's environment.
- **Conclusion**: The root cause is within the AMD HIP runtime library and cannot be reproduced on this machine. "Realtime Scheduling Level Trigger" is the most suspected Veyra side discrepancy, but is not confirmed.

## change

**`include/veyra/pipeline/AmdHipPreflight.h` and `src/pipeline/AmdHipPreflight.cpp`(New)**:

- **Subprocess Mode**:`<exe> --amd-hip-preflight <HIP DLL> <Adapter LUID> <Scheduling Level>`. Execute the following steps in sequence, writing the step name to the pipeline before each step:
  1. Create a D3D12 device on the same card using LUID;
  2. Set to the current scheduling level of the parent process;
  3. Load from System32 `amdhip64_7.dll`(same as lmxxf);
  4. `hipInit`; 
  5. use `hipGetDevicePropertiesR0600` Find the device by LUID (same as lmxxf, use it when there is only one and no LUID);
  6. `hipSetDevice`; 
  7. `hipStreamCreate`; 
  8. Allocate 1 MB of video memory and release it after clearing and synchronizing on the stream;
  9. Destroy the stream.
- **Crash Record**: Unhandled exception filter records exception code,`module+offset` and the steps at that time.
- **Exit method**: End the child process directly after success to avoid errors during HIP uninstallation and "pass" being mistakenly reported as a crash.
- **Degradation order of parent process**: Use the current level first. When it fails, Realtime will try High and Normal in sequence; High will try Normal.
  - Failures such as loading and building equipment have nothing to do with the scheduling level and will not be tried again.
  - Each block is tested only once in each process, and the results are cached.
  - Try to write one line of log each time `[amd-hip-preflight]`. 

**`LmxxfNrBackend::open`**: After the module, ABI, resource and environment checks have passed,`Create` The self-test was previously performed and was only performed when the host registered the self-test program.

- **Current level passed**: Behavior is the same as before.
- **Current level failed, lower level passed**: use `setGpuPriorityComputeCap` Limit the GPU scheduling level of this process to the passed level and log a warning.
  - The default value remains unchanged and will be lowered only when self-test proves that HIP cannot be raised at the current level.
- **ALL FAILED**: AMD NR opening failed, taking existing NR backend failure path, playback continues. The error message contains the results of each file, and prompts to update the driver and send logs.

**`GpuSchedulingPriority`**: Added independent "calculate runtime library upper limit"`setGpuPriorityComputeCap`. Whichever is lower between it and the original upper limit of Douyin Live Companion does not change the original upper limit semantics.

**`apps/veyra-qml/main.cpp`**: 

- `main()` Front processing `--amd-hip-preflight`, before Qt, windows, player state, crash dumps.
- Then register your own exe path as a self-test program.
- No new executable files are added, and the release package list does not need to be modified.

**`tests/unit/AmdHipPreflightTests.cpp` and CMake targets `veyra_amd_hip_preflight_tests`**: 

- **Pure logic**: downgrade order, output parsing, summary text.
- **Real GPU scheduling level**: Realtime → calculation upper limit High → superposed with Normal upper limit → lifted.
- **Real Subprocess**: Requires AMD adapter, and sets `VEYRA_TEST_AMD_HIP_DLL`. 
- **Hooks for testing only**:`VEYRA_TEST_AMD_HIP_PREFLIGHT_CRASH=<step>:<level|all>`, it reads address 0x390 in another thread, simulating the collapse of field.

## verify

**Build**: with `scripts/acceptance/build-recording-handoff.py`, task name `claude-issue88-20261106`,Label `2.1.3-issue88-test`, concurrent 2.

- Build target:`veyra_qml_ui`, `veyra_amd_hip_preflight_tests`, `veyra_lmxxf_nr_tests`, `veyra_amd_nr_graph_tests`. 
- The first new directory passed in 295.5 seconds; the incremental build after adding the subprocess information line passed in 9.6 seconds.
- New files compile without warnings. in the log `getenv` C4996 warning from `LmxxfNrBackend.cpp` Original lines 59–63.

**`veyra_amd_hip_preflight_tests`**: Native AMD core display (gfx1036, HIP 6.4.50101), settings `VEYRA_TEST_AMD_HIP_DLL=amdhip64_6.dll`, all passed, taking about 4 seconds:

- **Pure logic**: downgrade order, output parsing (including info lines), summary text.
- **Real scheduling level**: Realtime is 5 → after adding the calculated upper limit, it is 4 → then adding Normal upper limit is 2 → returning to 5 after being lifted.
- **Real child process, normal HIP**: At level 5, all steps go to release and pass.
- **Crash only on stream step at level 5**: child process exits with 0xC0000005 and reports offset and step, parent process is unaffected, level 4 passes and is selected.
- **Crash on every gear**: Tried 3 times, HIP rejected.
- **Cache**: The same card is only tested once in the same process.
- **HIP library does not exist**: Failed at load step (code 126), only try once.

**Original AMD NR Returns** (Prepare in the same way `menu-amd-hdr-fix.py` gpu mode, using fake lmxxf runtime):

- Passed both rounds: AMD composite graph 128 use cases failed 0 (HDR 108 items all passed, D3D12 debug layer 0 errors); lmxxf ABI 66 items 0 failed.
- These two sets of tests did not register the self-test program and followed the original path.

**reality `veyra_qml_ui.exe`**: 

- **Sub-process mode**: Put it into the 2.1.3 file directory, use a temporary copy, and delete it after completion.
  - Without hooks: Complete all steps at level 5, output `done status=ok`, exit code 0.
  - Add crash hook: exit code is 0xC0000005, output `crash ... step=stream`. 
  - No logs are written, and no dumps are written.
  - The patched program was retested under the same two conditions, and the results were the same.
- **Smoke at normal startup**: Private configuration, Pro page, automatically exit after 8 seconds. Exit code 0, no ERROR or WARN in the log.

**Test patch**:`E:/项目/Veyra/test-packages/claude-issue88-20261106/Veyra-2.1.3-issue88-test.zip`(8,650,216 bytes, SHA256 `9155e585…`). 

- Contains main program `063635483e3e…`, bilingual README and SHA256SUMS.
- The usage is to replace the one in the 2.1.3 AMD package `veyra_qml_ui.exe`;The main programs of the two graphics card packages are originally the same file.

## No verification part

- **RDNA4 real card**: This machine does not have RDNA4 and `amdhip64_7.dll`. The real results of gfx1200 and HIP 7 under Realtime, High, and Normal will have to be viewed in the log after the reporter runs the test version.
- **Results on the reporter's machine**: "NR can be used after dropping to High" is just a possibility. It is also possible that all three levels fail; in that case, AMD NR will be turned off but will no longer crash. The root cause still needs to wait for the AMD driver to be repaired, or for further positioning.
- **Self-check only covers creating streams and clearing video memory**: If the steps after the actual runtime (loading the kernel, importing D3D12 shared resources) crash in the main process, the self-check cannot stop it.
- **This machine cannot go to the path of lmxxf**: The core display name does not contain RX 90, so the real program has not completely gone through "self-test → downgrade → lmxxf to build network"; this section is covered by unit testing and code review.
- **Startup time**: When opening AMD NR for the first time, it takes more time for the child process to initialize HIP. The local verification time is about 0.1–0.5 seconds each time, and the field is not tested.
