# HDR frame generation compatible switch integrated with local main

After the user authorized "merge the current fix into main first", he asked to first explain the reasons for the HDR frame generation blackout, fixes and costs, and then made it clear "make this a switch, put it in the settings page, and turn it off by default." The root cause has not yet been confirmed; this round, the compatibility candidate of ce50d18 is changed to explicitly selected and enabled, and then the existing local merge authorization is executed, without publishing, pushing, or shutting down.

## Implementation scope

- Inherit `codex/fg-flash-fix-20261009` / E disk working tree; only change PresentationSettings, VideoPresenter, QmlPlayerBridge, SettingsPage, translation and direct test/acceptance documents. Other algorithms, source timestamps, audio, frame generation scaling, runtime and driver retention.
- Settings → Compatibility Added "HDR frame generation flash black compatibility", global preferences are saved, the first and missing fields of the old configuration are both false. Does not enter image quality presets, node configurations or export settings.
- The default is to use raw direct rendering and no synthetic textures are allocated; compatible copying is only used if the user turns it on and applies frame generation for NVIDIA HDR10. SDR, non-NVIDIA, turn off frame generation and XeSS retain the original path.
- Use the existing presentation revision to send the selection to the rendering thread. Create/release single composite textures after draining the render queue only on switch; no new CPU waits or pixel readbacks on a frame-by-frame basis. The switching may pause briefly; allocation/draining failures are logged and valid paths are retained, and no false alarms take effect.
- Reserve the environment override entry for diagnostic use only; normal programs do not rely on environment variables for persistence. The Compatible/Direct field startup script should modify the same switch in the private configuration and does not force modification of the user's original configuration.

## Preservation, construction and inspection

Immutable start baseline `E:/项目/Veyra/archives/hdr-fg-toggle-20261009/start.json` Protect 39 working tree, 495 dirty files; delta `source-before.bundle` 110765 bytes, verify passed. This round of FG work tree modification is allowed and main is promoted according to authorization; the rest of the work tree, original workspace, branches and original packages are maintained. The old start/guard will not be changed, no agents will be sent, no pressure will be applied or competition for GPU load will occur.

The build products, logs, independent run configurations and scripts are in E:/项目/Veyra/{build,logs,tests,tmp,reports}/hdr-fg-toggle-20261009. Recompile affected production objects according to header file dependencies, reuse and verify unchanged dependencies in the 71723e0 cache one by one, link the same GUI with native regression. Single test ≤300 seconds, single build ≤900 seconds.

Acceptance: New configuration/old configuration are turned off by default, real settings switch save/restart recovery, HDR DLSS/VFG switch hot switching and texture release, lossless HDR output, SDR/no FG enabled without error, window/full screen/resize/close and D3D12 bugs. The normal GUI does not contain pixel probes. The root causes of BMD real card black screen/lag, 5090 field flash black and video memory growth are still unexamined and cannot be claimed to have been solved by this round of switch testing.

After passing, the original submission and source will be retained, and BMD 886b461, HDR candidate, current switch, and two branches containing only diagnostic scripts/records will be merged. Merge conflicts only allow the merging of new document paragraphs, and do not cover the original work content; check production differences, compilation input and targeted regression after merging. Checkpoint is performed before and after the merge, the local main is clean as a completion condition, and the release and version number are maintained.
