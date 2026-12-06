# 2026-10-09 Local main fix integration and HDR compatible switch

The user first authorizes "merge the current fix into main first", and then requires HDR frame generation flash black compatibility to be turned on and off in the settings page, which is turned off by default. After this selection is completed in this round, the completed branch is integrated; it is not pushed, released, changed version, or shut down. The old UI/engine freeze is covered by this round of specific authorization, and no other historical experiments are continued.

## scope

main before merging `dbfceabee804cd81bac4a4781f0b7b4cf272902e`, working tree `E:/项目/Veyra/worktrees/main-merge-20261002`. four times `--no-ff` Merge retaining original author/commit and branch:

| branch | original branch tip | merge commit |
| --- | --- | --- |
| codex/fg-source-flash-20261008 | 3fd3cde2 | 52d83eaf |
| codex/nv-vram-field-20261008 | a210ec18 | 49c9e95c |
| codex/blackmagic-followup-20261009 | 886b461b | 083d6785 |
| codex/fg-flash-fix-20261009 | f6a8fa27 | 2caa8dca |

The first two only isolate diagnostic scripts/headers and logging, and do not add pixel sampling or memory tracing to the normal GUI. BMD only changed native receive negotiation and its directed testing; automatic enablement of HDR candidate ce50d18 has been changed from f6a8fa27 to user selection. The product merge node is `2caa8dca928d50634dd301622aa2da69ab336048`; After that, only the combined acceptance script and archived documents will be revised.

The conflict only involves append/prepare records for AGENTS.md and WORKLOG. Parsing the three stages of Git, it is required that the complete old text still exists verbatim, and the new paragraphs on both sides are retained; there is no complete copy of ours/theirs. For the first time, the protector only accepts prepending records but rejects appending at the end of the WORKLOG and stops in a conflict state. After checking, it is expanded to support both prepending and appending before continuing. No other working trees are covered.

## final act

Settings → Compatibility → **HDR frame generation flash black compatible**, save as global `hdrFgCompatibility`. Missing fields for first startup and old configuration are both turned off, and selections can be retained across reboots without entering enhanced list presets or export settings. Switching during playback is performed on the GPU's own thread through the original presentation revision; the presentation queue is only drained when switching. Turn off to release additional synthetic textures.

The default continues to render directly, with no additional compatible textures or copies. Enabling is only applicable to NVIDIA HDR10 application-side frame generation; SDR, non-NVIDIA, no frame generation and XeSS retain the original path. When applicable, a single GPU texture is copied to the swap chain after synthesis, and 4K actually allocates 33,423,360 bytes (31.875 MiB); GPU bandwidth/time consuming may be increased, and switching may pause briefly. No added frame-by-frame CPU waits, pixel readbacks, sleeps, or new frame queues. Allocation/draining failures have logs and actual effective values; no OOM stress testing was done.

## Post-merge construction and directed regression

implement `py -3.11 -B scripts/acceptance/hdr-fg-toggle-build.py --combined`. Reprogram 13 producers and consumers (including 8 engines), new translation resources, 2 BMD sources and each test fixture according to the original Ninja head dependencies; GUI/native/GPU tests use the corresponding new engine/source objects. Only the original cache is queried, no Ninja build is configured/run; the original objects/lib/EXE/manifest SHA is maintained. Final build 69.141 seconds, exit0, receipt:

`E:/项目/Veyra/logs/hdr-fg-toggle-20261009/build-20261009-113817/receipt.json`

| product | SHA256 |
| --- | --- |
| veyra_qml_ui.exe | 4e0f8193afbbbe7889ce019b25999d6af60f60e375d24aa774aed5fa85a0c0e9 |
| fg-presentation-tests.exe | 5b3391771177ce80b09de4b711a0dd6a618f07b3b6b940ae219ec19ea941ced9 |
| capture-contract.exe | 358782bab947a02a64d7669cc3b8987630b6d0023e4e6386f2898c360f9be429 |
| capture-gpu.exe | 18439d7ba53b89311113b5b0dc64a9d997b546e4098002587f645859a887b358 |

RTX5070/616.56, same private app, test serial, no contention/stress load. The actual command is `py -3.11 -B scripts/acceptance/hdr-fg-toggle-test.py` Add the following parameters:

| parameter | actual results |
| --- | --- |
| capture merged-contracts-final contracts | 261 items, 0 failures, 0.032 seconds |
| capture merged-pixels-v2 pixels | 124 GPU checks, HDYC both directions same as UYVY BT709, 3.422 seconds |
| native merged-hdr-toggle hdr-4k | 512 original frames/620 generated frames, 94 window lossless comparisons, maximum 10-bit RGB error 0, D3D12 error 0, 18.859 seconds |
| gui merged-settings restore-off | Real QML/bridge recovery is closed, save/other display settings are maintained, no errors, 7.922 seconds; screenshot of stable settings page has been viewed |

HDR includes default off, enable → off → re-enable, window/full screen, resize/reset/destroy; 4K is a swap chain buffer, the source fixture is 640×360 P010, and does not pretend to be 4K NR or real HDR screen acceptance. The same HDR/bridge/QML product source code before the merger has been turned off by default through the new/old configuration, switch save/across restarts, English built-in resources, HDR VFG and SDR regression, see HDR_FG_COMPAT_TOGGLE_REPORT_2026-10-09.md for details. The two field launchers actually run for 15 seconds each. Compatible/Direct writes private preferences true/false respectively, exit0, no forced stop, original configuration SHA maintained, and ZIP CRC passed.

The failure of the first combination check is retained: the contract fixture actively creates 6 rejection errors, and the general log scan misjudges failure; now the exact number of logs and the corresponding PASS rejection assertion are checked at the same time, and only these expected negative cases are exempted. The GPU fixture misses the link to the new version of VideoPresenter for the first time, and the old class implementation is mixed and access violations occur; all affected engine objects are completed, and the "4 engines" count assumption in the build script is also blocked by a protection assertion before linking, and is changed to the actual dependency set. After rebuilding GPU 124 passes, the GUI production logic was not modified for these test failures. The first contract acknowledgment corresponds to the pre-relink EXE, and finally the actual final EXE is re-run without passing the old SHA to pretend to be pre-acceptance.

`scripts/gates/delivery.ps1` It is clear that only legacy UI is accepted, and it is not used to replace QML directional acceptance this time. There are no claims of new full functionality, AMD, capture card field or long-term stable acceptance.

## Preservation and Boundaries

New products unified in `E:/项目/Veyra/{build,tests,logs,tmp,reports,archives}/hdr-fg-toggle-20261009`. Just keep a shared private app (dependency hard link, independent copy of EXE/Main.qml/SettingsPage.qml), current build and necessary success/failure evidence, without making a new complete set of portable packages. The item-by-item SHA of 1614 donor files remains unchanged; the normal GUI does not introduce diagnostic probes. Source code merge has no DLL/SDK/models/media or other binary changes.

Start working on an immutable baseline `archives/hdr-fg-toggle-20261009/start.json` Overwrites 39 working tree/495 dirty files, except authorized FG and main, remaining 37 working tree is protected. The before and after checkpoints are `checkpoint/pre-merge-field-fixes-20261009` and `checkpoint/merged-field-fixes-20261009`, switch verification node `checkpoint/hdr-fg-toggle-validated-20261009`. The final submission/source code matching, build and each test SHA, logical directory occupation and preservation results are recorded in reports in the same task directory. `closure.json`, `preservation-final.json`;Logical bytes contain hard links and do not pretend to be actual new disk occupancy or volume space changes.

The root cause of HDR field has not been confirmed, and RTX5090 has not yet backtested the current compatible switch; BMD real card black screen, AMD/BMD combination and screen end-to-end delay have not yet been tested; NVIDIA's continued growth in video memory has not yet been positioned. The inability to target these natively is cured by a problem called field. The version still uses the 2.0.6/VFG local base and has not pushed, released or updated Release.
