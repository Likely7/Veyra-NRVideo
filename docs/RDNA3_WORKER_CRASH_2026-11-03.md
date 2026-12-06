# RX7900 XTX NR: Worker exits after architecture passes

The user confirmed that the first NVAPI update is still unavailable and provided veyra-qml(4).log and cache(1).zip. Continue to troubleshoot codex/rdna3-nvapi-luid-20261103 (baseline b27c0df has been submitted), which is not consistent with main and does not push/Release. This time, the crash evidence is supplemented first, and the diagnostic update cannot be said to have fixed the second crash.

## new evidence

- The new main log UTC12:35:36.490, 12:35:51.074, and 12:36:33.615 are all`RDNA3 worker status pipe failed`, no longer the previous CreateFeature explicitly returns 0xBAD00001. The disconnection of the pipe only indicates that the child process communication is terminated, and no exception code or exit point is given.
- New NGX log clear at 20:36:30 local time`m_gpuArch=0x1b0`, target LUID0x100e2; NR enter CreateFeature, list two models, and select Small:`hnet-crazy-cuckoo-small-fp8`,1920×1080. The last recorded weight heap request was 113907200 bytes (108.6MiB). The architecture awareness patch does take effect.
- Corresponding to worker-14168/13764/13260, only three lines of basic information are recorded, and at the end there is still 24351MiB of free video memory. The log does not prove which allocation, CUDA call or translation failed; OOM cannot be determined based on the last heap log alone. The gate log only sees native kernel registrations and no exception codes.

Current conclusion: The initial device identity gap has been resolved, and new blocking occurs during the Small network creation phase, near the weight heap request. Based on these two new logs alone, it's not possible to determine the exact command or cause of the crash.

## Limited diagnostic changes

Only update the independent worker: record the initialization phase and request model/device parameters; redirect the CRT and Windows standard error/output handles to the independent stderr log (the original CREATE_NO_WINDOW process will lose the Rust/CUDA exception output); unhandled SEH exceptions record the exception code, address, access address and final stage, and still hand it over to the original Windows exception mechanism for processing, without pretending to recover from the damaged context. Some fail-fasts bypass ordinary exception filters and therefore provide read-only collection of events matching workers in Windows Application 1000/1001.

No changes to model selection, CUDA parameters, shared textures/fences, scheduling, colors or original failure fallback. The main EXE will not be changed, and the verified identity mapping DLL will be retained; only in the worker initialization printing phase, frame-by-frame logging will not be added. No automatic uploads, no registry/driver modifications, no model downloads, no attempts to cover up unknown crashes by switching models/resolutions.

Added scripts/diagnostics/collect-rdna3-nr.ps1: only copies app logs/worker logs and component identity lists, reads up to 20 crash events matching workers in the past 3 hours; does not copy the ComputeCache database, model or configuration. The default output software logs is ZIP. -AppRoot/-OutputRoot allows verification in the E disk fixture, -SkipWindowsEvents is used for explicit offline fixtures, and skipping is not verified as a real event.

## Real-world verification and local delivery

Build entry build-recording-handoff.py, task codex-rdna3-crash-diagnostics-20261103, existing build-dir, reconfigure, label2.1.2-test, jobs2, target worker/test-worker/diagn ostics-tests/rdna3-contract-tests; exited 0 in 23.1 seconds, receipt logs/codex-rdna3-crash-diagnostics-20261103/build-20261103-044618.

CPU diagnostic fixture passed 14 items: no console subprocess normal exit and intentional SEH exit stage, CRT/native stderr, exception record and original exit code are maintained; exceptions are not swallowed. 54 items of the existing cross-process D3D12 contract have been approved, including color, dual-layer coexistence, and dead workers waiting to be released; it is a protocol fixture, not AMD NR inference. Receipt reports/rdna3-crash-diagnostics-20261103/tests.json.

The final incremental build passed in 4.2 seconds (build-20261103-045220), plus Rust panic backtrace defaults and a more detailed shared fence/warm-up phase. In the end, the CPU 14 items and the cross-process GPU 54 items passed again, see reports/rdna3-crash-diagnostics-20261103/final/tests.json. The GPU contract was repeatedly run in the middle and was rejected by the program with exit2 due to the reuse of the existing evidence directory. It was not a product crash; it passed after changing the independent directory for each round, and tests-repeat-refused.json was retained.

The collection script is verified in the PowerShell5.1 private fixture: CRT/native stderr are all entered into the ZIP, the real new worker hash is consistent with Python standalone SHA256, the package does not contain database/executable components, and the Windows event query is actually executed (not the Skip branch). At first, Get-FileHash could not be parsed in the child process script environment. It was changed to.NET streaming SHA256 to eliminate the dependency of this command and passed; the failure log collector-final.log and the success collector-test.json were retained. If there is no matching worker event in the output, it only means that the event was not found on this machine this time, and the crash of the machine that does not pretend to be the user has been located.

The final ZIP, file identity and source code evidence are written in FINAL.json. Local diagnostic updates only bring new workers, retained identity repair DLLs, collection tools and corresponding source code/licenses, put test-packages/codex-rdna3-crash-diagnostics-20261103; it is not a NR run-through delivery. First collect the Windows events left by the user's three previous failures; if the evidence is still insufficient, use a new worker to enable NR again without repeatedly changing the settings. The original official package, working app and original running components will not be covered.
