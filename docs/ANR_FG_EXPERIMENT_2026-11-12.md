# ANR FG local complete access (2026-11-12)

This time, complete local access to the existing ANR FG upstream is achieved: 2X, 3X, 4X, 5X, 6X, SDR/HDR, list/node editing, preset and session recovery, NR/SR coexistence, hot switch, pause recovery, size/history reset, error fallback, and product export actuator. Not just adding menus or SDR 2X demos. ANR SR/RR There are no components available yet, and no placeholder options are included. Node mode inherits Veyra's existing preview capabilities; node graph exports from all backends are currently explicitly rejected, with no pretense of support for it this round.

Source branch `codex/anr-fg-experiment-20261112`,starting point `6e3747a66534f46231755367b1bf5c3653702f81`,Label `checkpoint/pre-anr-fg-20261112`. working tree `E:/项目/Veyra/worktrees/anr-fg-experiment-20261112`;Build/Log/Test/Report/Temporary files are respectively in `E:/项目/Veyra/{build,logs,tests,reports,tmp}/codex-anr-fg-20261112`. Claude's other dirty tree and the shared build remain separate; they are not mained, pushed, released, or shut down.

## Upstream and interface facts

Fixed research submission `20a5e7731d899eca3a289904929879588448664d`, official [FG-V.B15](https://github.com/apex-compute/ANR/releases/tag/FG-V.B15). Local use of verified official addons, 19 original files recorded in the report `ANR-RUNTIME.json`;DLL SHA-256 is `ae7424b87d13a0e3a9a99dd02d1ea35b9de96c2caa9cd4300d73bac5bb0cf4e8`, 3706880 bytes, NotSigned. It is the runtime library of ANR and cannot be pretended to be the original version of NVIDIA.

The core implementation is not public and an explicit core integration/distribution license was not found; the OptiScaler GPL license in the full download package does not replace the ANR core license. This round only performs local experiments according to user requirements and will not be distributed publicly. The 5090 score provided by upstream does not serve as proof of Veyra's native performance. See `THIRD_PARTY_NOTICES.md` and independent research reports `E:/项目/Veyra/reports/codex-anr-research-20261112/FINDINGS.md`. 

Self-written `AnrProvider` Adapter, absolute path loads standalone DLL, checks necessary exports, initialization results and actual scaling capabilities, reuses existing SDK parameter writer to share enhancement graph with Veyra; does not copy unlicensed ANR/OptiScaler algorithms or installers, does not introduce Streamline. ANR's own Windows binary has Vulkan bridge and queue hooks inside, and it cannot be claimed to be a native D3D12 algorithm without hooks at all.

Each picture has independent parameters and features; they are shared with the initialization module of the device/path, and the last user shuts down. Finally, the release and creation are serialized in the same lock to avoid the destruction of the old picture and the closing of the new picture when changing settings. NVIDIA NR/SR/FG retains its own modules and lifecycle.

Two empirical findings must be translated at the consumer boundary:

- Native DLSSG uses normalized inverse motion; ANR B15 uses current→previous pixel motion. When applying DLSS parameters directly, the API succeeds but does not have the correct intermediate position. After comparing the five parameters with accurate translation true values, ANR scale=(1,1) is fixed, and the shared optical flow is not changed.
- ANR B15 Vulkan bridge entry/exit status for depth/motion is COPY_DEST; shared graph is NON_PIXEL_SHADER_RESOURCE. The first debugging layer reported 27 errors. The adapter now surrounds the call conversion and restores it. The resource contract of the native DLSS remains unchanged.

B15 actual model covers working sizes from 640×360 to 7680×4320. Superrange fails explicitly before creation; super resolution can be enabled first if needed to reach working size. When the model/runtime library is incompatible, the preview closes ANR and continues basic playback. The interface synchronizes back to 1X and prompts the reason; the export clearly fails and does not secretly reduce the user-selected magnification.

## Completed reality check

Native NVIDIA RTX5070 / driver 32.0.16.2101. The following is native software/GPU evidence and does not equate to other graphics cards, PS5 dynamic gaming, physical refresh, or screen optical latency acceptance. There is no independent Reviewer; this round of review is conducted by a single Agent.

| examine | Evidence and results |
| --- | --- |
| SDR full magnification real pixels | `PIXEL-MATRIX.json`: Estimated optical flow 2X and accurate optical flow 2-6X, all 176 generated frames passed; different from front and rear endpoints, different from each other, not simple mixing, motion position and subframe PTS are correct |
| Portrait/HDR motion | `SECONDARY-DIAGNOSIS.json`: Real P010/PQ input, 11 horizontal/vertical middle positions are correct; SDR vertically the other 11 |
| D3D12 strict state | `FINAL-PIXELS-DEBUG.json`And the final coexistence retest: 2X/6X, estimated optical flow, and HDR all had 0 debugging errors. The frame-pool denial override in the log is a negative example of intentional lease retention, and the assertion passes |
| coexist/destroy | `FINAL-COEXIST.json`: DLSS frontend + ANR, ANR frontend + DLSS, double ANR, destroy one of the pictures and the other one will continue; the actual pixels and the debugging layer are passed |
| HDR full magnification + NR + SR | `HDR-FIRST.json`/`HDR-MATRIX.json`: P010 native HDR, 20 times NR and 20 times SR/example, a total of 270 generated subframes, about 998.9nit highlight retention, JXR and GPU readback comparison passed; finally 6X passed again at 90 frames |
| Set the placement | `CPU-FINAL.json`: ANR setting 48, contract 301, preset 251, VFG setting 683, timing 230 passed. Save/restore including 5X, lists and nodes without changing existing backend IDs or first time defaults |
| UI real hot switching | `UI-LATEST.json`: ANR5X → Pause and change to 6X → Resume → DLSS2X → ANR2X → Node 5X, save the default and exit and restart; the software submits about 300/360FPS not the panel refresh rate |
| UI real failure recovery | `UI-ROUTES.json`: 320×180 source trigger size rejection, playback continues for about 60 submitted FPS, ANR activity false, magnification 1, clear ANR prompt |
| life cycle | `LIFECYCLE.json`And the final retest: the same process 6→2→5→3→4→6, size 360/368 switching, reset and reconstruction passed |
| real time playback | `LIVE-LATEST.json`: Automatic recognition of variable frame rate, loss of input injection every 17 times, 60 → 30, NR + SR + ANR, no observed new pictures are lost or repeated decisions, the content PTS is monotonous and does not borrow future time; artificial / real unequal frame intervals cannot be called stutter |
| 60→30 rhythm | The actual measured FPS is about 59.95, Present return interval P99=17.35ms, half-speed sampling interval P99=34ms; NR+SR automatic 30→60, about 59.83 FPS is submitted, P99=17.41ms, there is still an interval of 33.45ms, and zero pause is not claimed. |
| Complete 60-second dynamic test film | `final-full60-anr.json`: 3600 input sampling decisions are fully covered, 0 observed new frames are lost/duplicated, PTS is legal, and 2084 generation candidates are included; including variable frame rate and still/recovery segments |
| Product export/cancel | `EXPORT-MATRIX.json`And final retest: 60 source frames output 120/300/360 frames respectively, retaining the boundary hold count; NR+4K SR export and cancellation without final residual file passing; no raw pipe is used |
| GUI export subprocess | `UI-ROUTES.json`: ANR5X is truly set to freeze/cross-process transfer, output 300 frames, 236 generated, 0 task failures |
| HDR export | Final 270 HDR source frames output 1350 frames (ANR5X), automatic HEVC Main10/PQ. Independent decoding count/timestamp/pixel verification see end `EXPORT-INDEPENDENT.json` |

Build command:

```powershell
py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-anr-fg-20261112 --root E:/项目/Veyra/worktrees/anr-fg-experiment-20261112 --label 2.1.5-anr-test --jobs 2 veyra_qml_ui veyra_repair_fg_tests veyra_live_presentation_tests veyra_hdr_enhancement_tests veyra_vfg_export_probe veyra_fg_lifecycle_tests
py -3.11 -X utf8 -B -I scripts/i18n/extract.py --check
```

The initial complete product build took 235.3 seconds; the final product incremental build took 6.7 seconds, and 6 goals were passed. 2796 items translated, no missing or placeholder errors in zh-TW/en/ja. old `delivery.ps1` It is legacy-only and does not use old Win32 scripts as pre-QML acceptance; this round uses real QML interface probes and the above-mentioned related product checks. The reproducible driver script is saved in the task report directory and does not contain the core implementation.

## Failure retention and boundaries

Old incorrect motion parameters, 27 errors in the debug layer, illegal SDR→HDR test settings and creation failure logs below the minimum size are retained; retest after correcting the contract, and do not delete the failures to create a pass. There are also test scripts that missed the VFG single test directory and the HDR fixture that lacked the out directory and failed to call. After correction, the call passed. These are not product crashes.

File, DirectShow capture, PS5/other streaming consume the same enhanced image and ANR adapter; do not write a separate frame generation each. Actual network hosts/AMD/Intel/other NVIDIA models are not verified in this round. The reasons for the long interruption of external input and the old pause stack in the original user log have not been proven. It cannot be said that changing ANR will completely cure the upstream interruption. Whether ANR quality is better than DLSS requires real material comparison; accurate motion/color correctness of this round does not mean that all game occlusion, HUD and fast motion quality are better.

Independent startup entrance `E:/项目/Veyra/tests/codex-anr-fg-20261112/Start ANR frame generation test.cmd` Use this task to configure independently, without automatically connecting to the host or grabbing the capture device; the current program version is 2.1.5-anr-test. Except for the final integrity of running components and QML, the actual startup and exit of the launcher, the boundary of real card short test and local source code submission `FINAL.json` The record at the end of this page shall prevail.

## Closing Verification

Three additional groups of T911 real cards passed: 4K60 NV12+1080p NR+ANR2X, normal input is about 120 to submit FPS, pause/resume/stop and then restart normally; automatic recognition and 60→30 are another group each. Automatically group 751 input decisions to display the same picture, maxDiff=0, proving that the current capture picture is static; this does not count as dynamic game image quality passing. There is no ERROR or log loss in the three groups, see `PHYSICAL.json` Receipt with corresponding real card.

The six outputs of independent FFmpeg/ffprobe decoding (including GUI sub-process, 4K NR+SR and HDR5X) all passed: all frame numbers are correct, PTS is strictly incremented, the maximum difference from the source PTS segment interpolation is ≤0.667 microseconds, the sampled picture is not black, and the HDR is HEVC Main10/BT.2020/PQ. The first verification error requires that "the interval must be absolutely constant", but the MKV source PTS originally alternated 33/34ms in milliseconds; it has been switched to an independent source PTS true value comparison, the product timeline has not been modified, and the failure receipt is retained.

In the end, the SHA of the 97 existing running binaries is consistent with the donor, and the SHA of the ANR19 original remains unchanged; the Vulkan loader/log generated by ANR itself when running is separately listed, and does not pretend to be the original downloaded file. 104 QML files are consistent with this working tree, and the probe is restored; the branch/head/diff SHA/status of Claude's dirty tree is completely consistent with the start-up record. Independent configuration and actual startup confirms ANR2X and restarts recovery. The launcher actually starts the child process and exits normally. Program SHA-256 `ffee8327c84e86b70b37ac42fbe7f0c95a2911360458e1ce40e60a256223a752`, 19587584 bytes.
