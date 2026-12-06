# Beauty Node: Implementation Record (2026-10-17/18, Claude,`claude/beauty-20261017`)

Basis: Codex scheme `docs/BEAUTY_NODE_PLAN_2026-10-16.md` (`codex/beauty-node-plan-20261016` `b3d95e3`) and coordination plan
`reports/claude-plan-48-53-beauty-20261017/PLAN_48_53_BEAUTY_2026-10-17.md` 10 Review of Section 5. Branch based on E0 + #53
anti-aliasing (`claude/aa-53-20261017` `6571e5d`, has been merged into this branch). This document records what was done, deviations from the plan, actual measurement results and unverified parts;
There is no merging main, pushing, releasing or packaging.

## 1. Function

A beauty node has two independent sub-functions, each of which can be switched on or off:

- **Face original painting protection**: Save the original painting of this frame within the recognized face (the picture before any effect: color correction, super resolution, each layer of NR, and earlier beauty nodes are not affected)
  Mix back:`P = lerp(C, O, intensity × face mask)`, the mask is 1 and the original pixel is taken directly (the same bit by bit). The range can be the whole face/skin only;
  Area expansion −10%...30%, edge feathering 0...20% (relative to face size).
- **Dermabrasion**: Perform SkinSoft-style skin color selection, detail protection and texture retention on P, and replace the smoothing itself with fast guided filtering (GPUPixel's variance adaptive idea).
  There are also overall intensity, skin smoothing degree, radius (1080p pixels, zoom with the screen, 0...12), detail protection, texture preservation, brightening, the range is only the face/all skin colors,
  Advanced items are skin tone range (hue center/range, upper and lower limits of saturation and brightness, soft edges). The two items share the face confidence threshold and mask display (automatically closed during export).

Face recognition is shared by all beauty nodes on the same chain (per-frame recognition; gear performance 320 px / balanced 512 px / fine 640 px, maximum face 1...8,
Tracking smoothing 0...1), saved with the chain and frozen when exported. Only the node switch and instance number will rebuild the processing graph, and the rest are all real-time uniforms.

List mode: Image quality page "Beauty" card (after NR group and protection, before RTX Video HDR), up to 6 layers, the layer card can be copied, moved up and down, restored to default, and deleted,
The group switch remembers the original state of each layer; new layers are turned off by default (adding layers does not change the picture), four presets (natural skin resurfacing/light skin resurfacing/face original painting protection/protection + natural skin resurfacing)
Open with one click. Node mode: Directory item "Beauty", up to 6, editor and list are shared `qml/Veyra/BeautyEditor.qml`. 

## 2. Structure

| part | document |
|---|---|
| Settings, verification, preset encoding | `include/veyra/engine/BeautySettings.h`; `EnhancementSettings`, `EffectChain` (`toChain`/`fromChain`/node order),`GraphDescription`, `ExportFeaturePolicy` |
| storage | Preset library v15, chain session v10, write independent `.beauty` File, old file unchanged byte by byte; export protocol 11 |
| Face detection | `src/beauty/OnnxLite.cpp`(read-only parsing ONNX weights),`src/beauty/YuNetGpu.cpp` + `shaders/BeautyYuNet*.hlsl`(YuNet full network handwriting D3D12 compute) |
| face mesh | `src/beauty/TfliteLite.cpp`(Read-only parsing TFLite),`src/beauty/FaceMeshGpu.cpp` + `shaders/BeautyMesh*.hlsl`(MediaPipe 468-point network, cropping, contour output), see Section 8 |
| track | `src/beauty/FaceTracker.cpp` + `shaders/BeautyTrack.hlsl`: NMS on the GPU (the same integer frame rules as OpenCV FaceDetectorYN), α-β filtering, stable ID, grace and then fade out after loss; the picture path is not read back, only the 64-byte count header per slot is read back to the interface |
| node | `src/pipeline/BeautyPass.cpp` + `shaders/Beauty{Roi,Stats,Blur,Apply}.hlsl`, `Beauty.hlsli`, `BeautyFaces.hlsli` |
| picture | `EnhanceGraph`:E0 insertion slot (source size SourcePost, PreSr, PreNr, chain tail Tail),`bindSlotPassInput` Also fixed the problem of only rebinding color correction when NR bypasses |
| interface | `QmlPlayerBridge` beauty*, `ProPage`, `NodePage`, `BeautyEditor.qml`, timing line "Face Recognition" "Beauty...Beauty 6" (only displayed if there are samples), 84 four-language translations |

Execution: ROI pass Use one thread to calculate the union of the circumscribed circles of all faces in this frame (the entire frame when all skin colors are involved), write `ExecuteIndirect` Parameters; output first
`CopyResource(input)`, so the outside of the area is equal to the input bit by bit; dermabrasion does mean/variance on a statistical grid of about 540 rows (4 times separable Gaussians), the last full resolution
pass synthesis. Color: Smoothing in the perceptual domain (sRGB curve, logarithmic continuation above white point, negative components retained), all blended back to linear; HDR white at 203 nits.

The source of the original painting is determined when creating the image: no fusion and color correction → use it directly `srcRgba_`(Zero cost); only additional color correction → `preGradeRgba_`;With fusion color grading →
`beautyOriginal_`, only do one more ungraded conversion + copy on frames with protection turned on.

## 3. P0 conclusion and deviation

1. **Inference route**: Run YuNet (about 53,000 weights, 45 layers) with handwritten HLSL, without introducing ONNX Runtime / DirectML / WinML new binary
   (New runtime libraries under AGENTS rules require itemized authorization); the results are consistent with OpenCV 5.0.0 FaceDetectorYN on 8 images × 3 sizes and two model versions
   (Corrected NMS for OpenCV `Rect2i` The difference between 30/31 faces disappears after truncation). Therefore, there is no actual measurement comparison of WinML / ORT.
2. **Skin Soft Algorithm**: SkinSoft's sparse 9-point blur has ghosting under large radius, so it is changed to fast guided filtering (He & Sun 2015); the default value is adjusted according to actual measurement:
   lena skin variance 0.002–0.007, eye 0.016–0.029, resulting in ε = 0.012 − 0.010 × detail protection; night game screen skin brightness 0.03–0.17,
   The lower limit of brightness is 0.04, and the lower limit of saturation is 0.08 (SkinSoft’s original value is 0.12 / 0.18, which will lose faces in darkness).
3. **Review Item 7 (Detection session hangs on engine session)**: Not followed. The tracker is created with the processing graph, and the model is re-analyzed and the weights are uploaded during reconstruction. The actual measurement time is about 40 ms.
   (GUI log `[beauty] instance=` → `face tracker ready`), only occurs when the node switch/number of instances changes, and real-time parameters are not rebuilt.
4. **Review Article 9** (Protection Baseline) Maintain the semantics of the scheme: the original painting is the picture before any effects in this frame, and the face returns to the source picture before enlargement when outputting in 4K.
5. **Not implemented**: "Before and after comparison of this node" for a single node; there is no beautification input cache when parameter adjustment is paused (NR will be re-run); beautification is skipped in large image block processing and a prompt is displayed in the status bar.

## 4. Actual measurement (RTX 5070, native machine, one run)

| item | result |
|---|---|
| Node to close sub-function = No node | Same bit by bit |
| Full strength protection (under toning) | The core of the face = the original painting without color correction, the distance = the color correction result, both are the same bit by bit. |
| 50% protection | Maximum difference 1 level (except clipped pixels) |
| Two nodes (skin first and then protect) | The core of the face returns to the original painting |
| HDR (P010 PQ) | The check block is unchanged bit by bit, negative components are retained, and the peak value is 12.547 |
| Tracking (48 frames, 3 px translation per frame) | 12 times of detection, maximum center error 9.8 px / face width 146 px, detection immediately after reset |
| Microdermabrasion (strong mode, original size picture) | Skin fine texture −24.3% / eyes −5% (lena), −16.1 / −7.6 (astronaut), −10.7 / −8.3 (messi), −21.3 / −13.1 (night game gta-f040) |
| No model | The preview is as usual (prompt "face model file is missing"), and the export refuses to start. |

Time consuming (node median + detection mean, ms):

| | 1080p | 4K |
|---|---|---|
| Protection + microdermabrasion, one face | 0.093 (P95 0.117)+ 0.13 | 0.321 + 0.16 |
| Detection frame total cost | About 0.43 | About 0.52 |
| only protect | 0.037 | 0.172 |
| No face | 0.034 | 0.123 |
| multiple faces | 0.102 | 0.394 |

The Codex budget is 1080p average ≤1 ms / P95 ≤2 ms, 4K average ≤2.5 ms / P95 ≤4 ms, both are met. Real playback (720p clip, GUI acceptance):
Face recognition 0.23 ms, beautification 0.09 ms (average of the last second).

Regression: byte-by-byte regression of the color correction insertion slot 12/12 is the same as the main baseline; anti-aliasing GPU 17/17; effects chain, preset library, pipeline contract, color correction and other packages all passed;
See the WORKLOG entry for the day for the final summary.

## 5. Incidental repair

- **Export protocol**: The beauty submission changes the write end to 11, but the worker still only recognizes 10, causing all exports of this branch to be rejected (`ExportWorkflowTests beauty`
  found); changed to shared at both ends `Shared::kVersion`. 
- **Nodes with unchanged node mode**: Anti-aliasing/beautification nodes with turned off and default values have no instances in the settings (`toChain` Do not write, keep the old default format),
  Therefore, the entire chain is rejected when the node order is restored - both the newly added beauty node (off by default) and the default anti-aliasing node turned off will be triggered;`restoreRuntimeOrder`
  Now restore it to the same unchanged node (`EffectChainTests` 4 new items added). The anti-aliasing branch itself still has this problem.
- Missing Traditional Chinese/Japanese translation for Anti-Aliasing Editor "Strength".

## 6. No verification

- AMD / Intel graphics cards; visual evaluation of real capture cards and real game screens (only public test images and 4-frame GTA screenshots were used); long-term running and graphics memory curves;
  Time consuming under 2 / 6 nodes; CPU rendering thread increment (budget P95 ≤0.3 ms, not measured separately); time consuming for additional conversions during fusion color grading.
- The packaging script has not yet put the model into `runtime/models`(At runtime it also looks for `runtime_local/models` and in the program directory `models`), need to be updated before release.
- Undo/redo override of beauty parameters was not tested separately.

## 7. Tracking changes after actual measurement feedback (2026-10-18)

User trial r1: The character moves out first, and then the area follows, and one bounce after another. The reason is that the recognition is only 15 Hz, and each recognition only goes 60% to the new position (α = 0.6),
Between the two recognitions, the speed is extrapolated. The speed is slowly established from 0 (starting to be delayed), and when stopping, it rushes at the original speed and is pulled back (rebound). Simulate with the same parameters
Movement at 60 fps, fastest 10 facewidths/second: max 0.61 facewidth behind, 0.64 facewidth overshoot when stopped.

Change: Recognize each new frame (recognition and node are in the command list of the same frame, the face belongs to this frame); smoothing is changed to One Euro filter
(cutoff frequency increases with speed, speed is calculated in face width/second, regardless of resolution; tracking smoothing 0...1 corresponds to stationary cutoff 3 → 0.3 Hz, speed coefficient 20 → 6),
No more prediction, stopping will not overshoot; the missed face will continue walking at the measured speed for 120 ms and then fade out, and the newly appeared face will fade in for 80 ms (except for seek and pictures);
The tracked face score can be 0.15 lower than the newly tracked face (not blinking around the threshold). Simulating the same motion: maximum lag about 0.04 face width, overshoot at noise level.

Actual measurement (RTX 5070):`tracking`(3 px per frame) 48/48 frame recognition, max center error 3.4 px / face width 146 px (from 9.8 px);
New `tracking-motion`(16 px per frame, about 6.6 face width/second, stopped) Behind 1.5% face width, overshoot 0.25%, stable when stopped.
The cost of each frame recognition is the cost of the original "recognition frame": 1080p ~0.43 ms, 4K ~0.52 ms (node + recognition, one face, from previous timing;
This round of user's test program is running and there is no retiming).

## 8. Face mesh: real face contour and facial features exclusion (2026-10-19)

Users tried it and pointed out that the mask was just an ellipse. Reason: YuNet only provides a face frame and 5 points. The mask can only push an ellipse from the frame. The original painting protection will combine the hair, hat brim, and background.
For recovery, microdermabrasion can only rely on skin color and detail protection to avoid facial features (the lips are close to skin color and are often rubbed). Switch to MediaPipe 468-point face mesh with user consent:

- Model:`face_landmark.tflite`(File in MediaPipe v0.8.9 repository, Apache-2.0, SHA256 `c603fa61…26d1`), same as YuNet when running from
  The model directory is loaded and the source code library is not entered;`TfliteLite` Read (fp16 weight expansion, DEQUANTIZE folding, those who do not know will be rejected).
- Network: 97 operators are fused into 45 GPU layers (point-by-point convolution with residual/maximum pooling + channel zero padding/PReLU fusion), all faces are processed in one batch; cropping press
  MediaPipe: With the tracking frame as the center, the eyeliner is flat, and the side length is 1.44 times the long side of the frame (MediaPipe uses 1.5 times for its detection frame; YuNet frame on 48 reference faces
  The converted crop is 1/0.96 of the MediaPipe tracking crop, taking the median calibration), 192×192, display encoding 0...1, bilinear copy edge.
- Output: 468 points are mapped back to the screen, One Euro smoothing is performed according to the track id (same parameters as face tracking), and 36 points for the outline, 20 points for the outer lips, and 16 points for both eyes are taken out.
  10 points each for both eyebrows. Use only when grid score logit > −4 (keep > −5.5) and the outline is consistent with the detection frame (center deviation < 0.35 face width, width 0.6...1.8 times).
  Otherwise the face falls back to an ellipse.
- Mask: Original painting protection = Expand the outline by "Region Expansion" and soften it by "Edge Feather"; Microdermabrasion = Expand the outline by 10% × Skin color × (1 − Facial features), Facial features = Both eyes,
  Eyebrows and lips are expanded by 2% face width and 4% soft edges; all skin tone modes also exclude detected facial features. Silhouette distances are calculated only once per pixel per face.
- Cost control: When the tracking status continuously reports no face, the grid is not run (the outline is cleared once), and newly appeared faces are used as ellipses in the first few frames of the fade-in.

Actual measurement (RTX 5070):
- The network and the reference (OpenCV TFLite + numpy implementation according to TensorFlow rules, the difference between the two is 1e-4) are consistent on 62 faces: the maximum difference in coordinates is 0.00014 cropped pixels,
  The maximum score difference is 0.00002; there are no errors in the D3D12 debug layer.
- Actual measurement in the picture (`mesh-landmarks`): lena / astronaut / The silhouette points of the two GTA frames differ from the reference on average by 0.4–0.8% of the face width, with a maximum of 2.3%.
- `mesh-contour`: Full strength protection under color correction, 20071 pixels inside the outline are equal to the original painting bit by bit, and 227172 pixels outside the outline maintain color correction bit by bit; the original ellipse will cover, and the pixels outside the outline will be covered.
  2787 pixels (hair, hat brim) are no longer restored.
- `mesh-features`: Under the strong mode of microdermabrasion, the 608 pixels inside the eyes, eyebrows, and lips remain unchanged bit by bit, and the fine texture of the skin is still reduced by 21.4%.
- All 15 original use cases passed. Time consumption (node median + recognition/tracking/grid mean): 1080p one face 0.148 + 0.783 ≈ 0.93 ms, four faces
  0.139 + 0.913 ms, no face 0.033 + 0.427 ms; 4K one face 0.556 + 0.868 ≈ 1.42 ms. All within the budget (1080p average ≤1 ms is close to the upper limit).

Limitations: Side faces, lowered heads, and small faces in the distance are often rejected by the grid score and fall back to ellipses (48 out of 62 faces in the crowd map are available); the grid itself takes about 0.3 ms and the fixed overhead comes from about 45 times
Small scheduling, subsequent layers below 6×6 can be merged into one scheduling; there are no iris points; the first few frames of newly appeared faces are ellipses.
