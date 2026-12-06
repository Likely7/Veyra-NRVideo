# RTSS not started error message and compatible restart loop repair

## field evidence and construction filing

Feedback from users on the released NVIDIA 2.0.3 local package: The miniplane was not turned on, and a dialog box asking for a compatible restart popped up; it still popped up repeatedly after restarting. All three user logs show that on startup `running=false injected=false compat=auto`, after about two seconds RTSSHooks64.dll is injected and a restart is recommended. The user finally manually changes overlayCompat to off, and cannot modify or reset this configuration to pass.

local discovery `E:/项目/Veyra/deps/rtss-overlay-20261002/RTSSHooksLoader64.exe /i`, PID 13316, parent PID 11020, startup time 2026-10-04 11:31:40 +08:00. Parent PID and previous round `logs/release-2.0.3-20261004/rtss-test-pid.txt` Exactly the same, the main RTSS has exited and the subloader is still injecting. This is an omission at the end of the last round of testing of Agent, not the user flying a small plane.

Standalone profile runs the original published EXE `baseline-orphan` Actually reproduce the same log, exit 0. Start mainline/source code baseline 354b1c6e39ba0f62b2e6aac4c161f682dea9c2ff, branch `codex/rtss-restart-loop-20261004`,Label `checkpoint/pre-rtss-restart-loop-20261004`. Full reference bundle verified, SHA256 `08679242174753dbf6f367f3dfe2cd85b0a8981180d6597767e0b2ea9a491dd2`. The original field log and status are in `E:/项目/Veyra/archives/rtss-restart-loop-20261004/`. 

## Minimum repair scope

1. Record and stop the Agent's own residual loader identified in this round, and only process it according to the verified PID/absolute path/parent PID/creation time, without stopping the user's monitoring program. After verifying that without RTSS the original release EXE runs normally and no longer triggers this prompt.
2. Differentiate between RTSS active servers and load-only hooks. Startup and late arrival detection are unified based on the active server as the basis for automatic compatibility/pop-up windows; as long as the module exists, it will not be inferred that "the small plane has started". Actual module paths and status logs are retained, and the GPU UI maintains the existing in-process OSD shutdown policy.
   - The original user installation test installed-matrix-v1 exposed a real counterexample that the shared memory is still a valid signature after force terminate, but there is no RTSS/loader process. The shared memory signature alone is not enough to prove running; supplement RTSS.exe survival check and backtest under this residual mapping. The original configuration has been restored byte by byte after failure.
3. Restart-compatible software UI parameters carry one-time, dedicated paths to avoid repeated restarts caused by server detection timing or startup and exit. Restarting with normal settings does not force RTSS mode, the user selection of off/explicit RHI/OBS still applies, and user settings are not permanently changed.
4. Correct the wording of the prompt to not assert that the main program of the small aircraft has just been started; independent profile verification is not started, isolated hooks, real RTSS start/late arrival, off, set restart, accept compatible restart and second process rendering mode. Targeted regression of real video/software background. Test cleanup includes subloaders owned by RTSS, verifying no legacy.

Necessary change limit `apps/veyra-qml/main.cpp`, RTSS detection/restart bridging with QML dialogs, translations and directed acceptance scripts/documents. Enhance/Audio/Streaming/Color/Runtime are all maintained. The latest field issue authorization overwrite corresponding historical UI is frozen, new merge/push/Release/shutdown is not authorized; HDR PR is still on hold. The old desktop working tree, user configuration, published compressed packages and their manifests remain unchanged.

All new build/test/log/temporary/local fix deliverables in `E:/项目/Veyra/{build,tests,logs,tmp,test-packages,archives}/rtss-restart-loop-20261004`, single test process up to 300 seconds, build up to 900 seconds, TEMP/TMP subprocess only. Only local verifiable fixes are provided, remote release is subject to current user instructions.

## Acceptance requirements

- The original released package field reappears and keeps a certificate; the original package no longer prompts incorrectly after stopping the remaining residue; the orphan hook does not require restarting in the repaired version.
- The real RTSS automatic compatibility is still in effect, and the transparent background will not return; if it is late, it is only recommended once. After acceptance, the actual second process is the software UI and no pop-ups will occur.
- No RTSS / off / explicit renderer / OBS / normal restart maintains respective behavior; cannot restart during export.
- The build is successful; the actual command, exit code, native log, user directory/source code/Runtime isolation and zero legacy of this round of self-starting process are recorded.
- The testing process does not tamper with the proprietary DLL or permanently close the system RTSS, nor pretend that "no pop-up windows" are compatible with all monitoring software.

## User adds real installation test

User provided `E:/App/RivaTuner Statistics Server/` And asked to "real start and set a few more parameters." Directly run the RTSS.exe/loader in this directory, and set the Veyra-specific test profile according to the Profile API of the official accompanying SDK, including detection level, OSD switch/zoom/position/color/shadow and frame rate limits; the global detection and startup settings will not be changed. Archive existing Profiles files before writing, restore byte-by-byte at the end and clear the Veyra profiles created in this round, and only stop the verified processes and their loaders started in this round.

At the same time, actually play the test video in the local repair candidate/independent user directory, switch NR parameters, RTX 4K super resolution, DLSS/XeSS/FSR/VFG magnification and quality, pause/seek, window/full screen/page, use the independent OSD slot of the official shared memory to place real screen text, and retain frame progress, actual backend, native screenshots and fault logs. ≤300 seconds per GUI test.

Version record correction: The FileVersion/ProductVersion of RTSS.exe in the current round of user installation and previous test directory are both read. `7.3.5.28314`, SHA256 `84E6E439D313DCEE0BA9549D8248D3923D9DE6805D0380BE5EAB337446856736`. The previous document stated that RTSS 7.3.7 does not have corresponding binary evidence and should be changed to 7.3.5.28314; another version cannot be declared to be passed just because of the directory/download description. RTSSHooks64.dll is `68C496DEA7DED5B8766092F0159F4E9BA3947DF0829F594EB6981D2B06352AD5`. 

## Final real experiment accepted (2026-10-04)

The final build-v3.log was successful, EXE SHA256 d4ab803562641ef16d7b917b4b27db51b7b379ebb7ea975d47d6b472598bf994, 17,342,976 bytes. Actual user installed version 7.3.5.28314; installed-matrix-v3 11 startup/restart items passed, installed-stress-v4 three sets of RTSS Profile API configurations × 11 effects/operations = 33 items passed, installed-transport-v1 first verified asynchronous seek/full-screen recovery.

| RTSS configuration | actual parameters | result |
|---|---|---|
| low-osd | Detection 1, OSD on, 2 times, (16,16), orange, background on, statistics on, no frame limit | 11/11; Real video screenshots + RTSS count/color/coordinates/zoom consistent |
| high-large-osd | Detection 3, OSD on, 3 times, (24,24), green, background off, statistics on, no frame limit | 11/11; The actual large OSD screenshot is consistent with the native statistics |
| medium-osd-off-cap60 | Detection 2, OSD off, 1 times, (48,32), background on, statistics off, limited to 60 | 11/11; There is no test OSD in the video screenshot, and the restricted attribute is read back to 60 |

Each set contains basic, NR four parameters, NR+up to RTX4K, NR+RTX+DLSS2, DLSS6, XeSS4, FSR3.1 2, VFG2Low/4Medium/8High, NR resize/pause/seek2s/full screen/exit window. 33 video and 33UI screenshots, software background alpha255, progress and actual active backend verification; the final 3 GUIs take about 80 seconds, no ERROR/FATAL in the log, no second restart prompt or device removal.

Failure record retention: matrix-v1 Win740 normal user startup correction; installed-matrix-v1 shared memory residual counterexample; stress-v1 seek call name/hand-calculated field offset, v2 PNG write read competition, v3 NR fixed time assertion during cold initialization, respectively correct the test script instead of relaxing the actual state assertion. v4 uses the real SDK to compile offsetof, and the asynchronous operation waits for the target frame to be rendered for 2 seconds/true full screen/window recovery. QML PASS in the failed round cannot be counted as passed.

Native RTX5070/616.56: VFG8High 2K30 has real-time scheduling downshifting, delivering about 30–31fps instantaneously; VFG4 also downshifts when limited to 60. The short test of software stability does not mean stable 240fps, real screen refresh rate/latency, all drivers or image quality. There is no new OBS capture, AMD or Xbox actual machine testing.

RTSS Config/Global byte-by-byte recovery, SHA256 46e3258195f5784f99f152dfe7e1405f614d7b42f6609d95993cc19396b1ac83/ 1e44c57669402f4c49e519c8322613170b72f3ddd519f8f1a495d9cc828ee7ca, test profile deleted, main RTSS and loader zero legacy. Initially field was configured as off, but the original package was run twice more at 12:44–12:45 and switched to auto; the current value is retained and the original off cannot be written back. The main log has increased by 4359 bytes. The initial 2341 bytes are prefixed and three original logs have been fully archived. The remaining two logs are byte-identical. The final complete local NVIDIA package/source code/manifest has been generated by rtss-restart-deliver.py and independently audited and passed: 1537 payloads, 95PE, 48 running components, product commit c9d946e; indexed in test-packages/task/DELIVERY.json. Local only, not publicly released.
