# Full effect culling and independent NR nodes

Users requested that building and packaging be put on hold to complete the code first. Baseline 37f13a0 contains completed Patreon entry modifications. Patreon Qt Quick 175/0/0, interface contract and multilingual checks passed, actual window check not yet performed.

## Scope of this round

- Added full effect culling, rectangle, circle/ellipse, and feathering. Explicit user selection of frame generation is also excluded, and the original source frame rhythm is retained internally within the mask.
- Restore NR protection area for node mode, stop adding menu, validation and storage migration from actively removing it.
- The output stabilizer continues to call the existing NR Hold implementation as a node that can be added, started, stopped, and saved independently.
- Existing NR list settings and old configurations remain readable, new fields are saved according to versions, and time domain status is cleared when disconnection, seek, resize, and pause are resumed.
- Share matte data and GPU compositing in real time, files, screenshots and exports. The generated frame in the picture fills in the mask with the original A frame of this time period, and fills in the original B with the real B frame. XeSS is generated in the renderer and needs to use its UI texture pass to ensure that the mask layer does not participate in frame interpolation.
- Currently, source code and static inspection are carried out according to user requirements, and actual results for compilation, GPU and actual window acceptance are recorded separately.

## accomplish

- branch `codex/effect-exclusion-nodes-20261111`, Patreon modifications from the baseline are retained; main is not merged, pushed, or replaced in the official program.
- "Full Effect Culling" is added to the list; the node provides independent "Full Effect Culling", "NR Protection Area" and "NR Output Stabilizer". Both masks share the MaskEditor, with up to four rectangular/circular/elliptical areas and 0–64 output pixel feathering, using the original rotation, scaling, and translation coordinate mapping.
- In the figure, the DLSS/FSR/VFG generated frame fills back the original A, and the real B fills back the original B. The unmasked enhancement history is kept separately; only the current raw frame that was initialized is referenced on reset. XeSS uses the UI synthesis interface of the existing SDK to provide UI and HUD-less textures; the SDK correction and time phase of HDR10 two-digit alpha must be actually accepted.
- The original picture still undergoes input color decoding, normal size adaptation and display conversion; window geometry and display calibration are performed as usual, not a byte copy of the original file. The frame interpolation of external drivers such as NVIDIA App is not within the scope of software control.
- Off by default, no mask texture is assigned. Enable the addition of bounded GPU texturing and compositing work and incorporate it into the video memory budget; do not increase future frame windows, pixel readbacks, or frame-by-frame CPU waits, and do not apply unaccepted warm-up/asynchronous calculation combinations.
- NR protection is no longer actively deleted by node verification, adding menus, mode switching, and preset loading. The stabilizer calls the existing NR Hold, and the parameters, start and stop, and connections are saved independently. The original list mode admission restrictions for NR inference reuse are maintained.
- When NR is turned off, the stabilizer does not create/read residual history without valid content; structural changes such as switching modes, switching presets, and deleting nodes cancel uncommitted drawing to avoid drawing into another document or re-creating deleted nodes.
- Library version 21, session 16 used `.output-controls` Next file, keep the old file; edits after deleting the new node will still save the side file to avoid restarting and reading back the old state. Plane preset 37 saves the new mask and the ellipse of the two types of masks, and the export worker protocol is upgraded to 15.
- Parameter updates use their own signals, and the slider does not trigger a refresh of the entire node graph, retaining model binding. Supplemented C++ use cases such as recovery nodes, illegal parameters, save/delete/restart, unconnected parameters, etc., which have not been implemented yet.

## This round of verification

- `python -B E:/项目/Veyra/reports/codex-effect-exclusion-nodes-20261111/check_syntax.py`: Use existing Ninja compilation parameters, MSVC `/Zs` Checked 18 changed C++ translation units, all passed; no OBJs or linkers were generated.
- Qt 6.8.3 `qmltestrunner -input tests/qml/quick/tst_mask_editor.qml -import qml`, off-screen software backend: 6 passed, 0 failed, 0 skipped. Verify drawing button routing, sparse storage area deletion, feathering external update/switching without losing binding, and 320px panel button reachability. Simulated bridging does not represent real engine operation.
- Three modified QML files were `qmllint` No syntax errors were found; there are still warnings such as dynamic context and access outside the component, and the warnings cannot be cleared.
- DXC `-T cs_6_0 -E main -Fo NUL shaders/EffectExclusion.hlsl`, `-T ps_6_0 -E psMain -Fo NUL shaders/PresentBlit.hlsl` pass. Output is discarded and build directory shaders are not updated.
- `python -B scripts/i18n/extract.py --check`: 2812 entries, 0 missing and 0 placeholder errors in all three languages.`git diff --check` pass.
- First round of revisions to QML `state` Attribute conflicts, WRL overloaded addressing, HLSL `linear` Reserved words, resetting reference history, overlaying side file paths, binding slider models, and refreshing the entire image. Initially DXC is not supported `-fsyntax-only`, use checks that output discarding instead; failure logs are retained.

The application itself has not been rebuilt, packaged or launched. C++ use case execution, actual capture/playback, back-end mask frame rhythm of each frame generation, HDR feathering, seek/cut source/rotation/zoom, image/video export and video memory pressure must be accepted by the next build, and cannot be claimed to be bug-free.

The evidence is in `E:/项目/Veyra/reports/codex-effect-exclusion-nodes-20261111`, `E:/项目/Veyra/logs/codex-effect-exclusion-nodes-20261111`, the response file is in the same task `tmp`. The real configuration, driver, model and runtime library are not modified.
