# XeSS repaired image quality retest and pictures (2026-10-12)

The user requested to use Claude's existing test program to measure the XeSS improvement and directly display the picture. Use the veyra_fg_xess_boundary_tests jointly built by local e7af5d8 without changing the product, running components, model, default settings, UI refresh or real configuration; the new product is unified E:/项目/Veyra/{purpose}/xess-visual-ab-20261012. Old tests and receipts are retained.

This round of comparison will be re-executed according to the user's additional requirements. Using the same EXE, the same deterministic scene, VEYRA_TEST_FLOW_REFINE=0/1 switches old optical flow/refined optical flow. Fixed XeSS2X, 2560×1440, NVOF1280×720, NR/SR off; test run27/run80/orbit80/bars27 four scenes, 11 target intermediate frames after each path is fully scored after warm-up, D3D12/capture error must be 0. 27/80 is the displacement of each 30fps source frame, not the output fps. Diagnostics are intentionally slowed down to facilitate screen capture, not as a performance test.

In order to directly display the theoretical true value, the zero use case is additionally executed in run27/run80, and the same diagnostic program exports the theoretical intermediate frame. Show the fixed end frame pair 14→15 at the midpoint 14.5, the same leg 448×448 cropping, without picking the maximum profit frame. The theoretical truth map takes the gt map output by the zero use case, and does not pass the zero interpolation result as the true value. The error map follows the same absolute RGB error × 4 grayscale mapping as the test program (the darker the closer to the true value). The pictures are only typeset and labeled, and the test pixels are not modified.

The execution command, full results, original and synthetic graph hashes, and original build/old evidence protection checks are subsequently logged. The improvement percentage refers to the decrease in MAE of the contour band of this combined scene, which cannot be interpreted as the same percentage reduction in the real game jelly.

## Retest results

Python3.11 -X utf8 -B -I E:/项目/Veyra/tmp/xess-visual-ab-20261012/run.py: 10 use cases all exit0, each score 11/11 target intermediate frame after warm-up, D3D12/capture error 0, matchedReal0, single 3.69–4.22 seconds. Results logs/xess-visual-ab-20261012/results.json, summary reports/xess-visual-ab-20261012/measurement.json. Diagnostic EXE SHA256 050740291e5cbb07a39da07da801dae03c192737a2f95b2a3bc07708f9ea49b7, same as delivered with e7af5d8, not recoded or replaced.

| scene | Old Contour Band MAE8 | New Contour Band MAE8 | Error reduction | Old/New Far Background MAE8 |
| --- | ---: | ---: | ---: | ---: |
| Medium speed side running 27px/source frame | 6.8755 | 6.3781 | 7.23% | 1.3340 / 1.2589 |
| High-speed side running 80px/source frame | 8.2148 | 7.4180 | 9.70% | 0.4784 / 0.3884 |
| Background traverse 80px/source frame | 3.7651 | 3.0332 | 19.44% | 0.5131 / 0.3873 |
| Dense vertical bars horizontal shift 27px/source frame | 10.1397 | 9.7037 | 4.30% | 12.4370 / 10.2953 |

The aggregated value of this independent re-run is consistent with the previously verified results; the old JSON is not used as the new test again. The improvement in side running is limited, and there is still a gap between the theoretical middle frame. The far background improves in all four groups, but not all areas are better: MAE8 is 0.2814 → 0.2849 inside high-speed figures and 0.0004 → 0.0483 inside horizontal figures, the latter still small but a definite increase. It cannot be called side effects everywhere or a jelly cure, and there is no measured frame rate increase.

The additional two zero use cases are only used to allow the diagnostic program to directly derive the theoretical truth value of the same frame pair and serve as a zero motion reference: medium speed/high speed contour zone MAE8 is 7.6751/9.6532. These truth values come from the scene formula, not the "picture of ideal vectors fed into XeSS".

## Display images and sources

Python3.11 -X utf8 -B -I E:/项目/Veyra/tmp/xess-visual-ab-20261012/images.py generates:

- reports/xess-visual-ab-20261012/images/xess-side-run-comparison.png: Upper medium speed, lower high speed; each row left synthesized true value, middle old optical flow, right refined optical flow. Fixed 14→15 intermediate moment 14.5, center (1280,1250), 448×448 original leg crop. The percentage of text in the picture comes from the average of 11 frames of outlines, not the percentage of a single screenshot or the entire crop.
- reports/xess-visual-ab-20261012/images/xess-fast-error-comparison.png: Original diagnostic error PNG of the same high-speed frame/crop, old/new are min(255,(|R error|+|G error|+|B error|)×4/3) grayscale, the darker the closer to the true value. Only magnification shows errors, no enhancement or retouching. The entire leg cropping MAE8 of this single frame is 6.6951→6.2269; the medium speed corresponds to cropping 7.0968→6.9294, which is different from the 11-frame outline index definition.

Image layout directly pastes the decoded RGB pixels of PNG without scaling, sharpening or generating padding; images.json records the SHA, coordinates, fixed frame pairs and indicators of each original image/puzzle. Figure has been manually reviewed and labeled/cropped correctly. High-speed artifacts can be seen to be improved, but there are still obvious contour deviations; the edges of the medium-speed part are still uneven. From this, it can only be concluded that the measured optical flow boundary has been slightly improved, and the real game look and feel is still waiting for the user.

## Protection and finishing

archives/xess-visual-ab-20261012/start.json saves all protected file hashes in the start HEAD e7af5d8, main, and test directories and existing immutable receipts/old image quality JSON/bundle hashes. audit.py checks the current diagnostics/GUI/shader/QML/running components, all data and image actual copy areas, old evidence and 61 old working trees/509 dirty files; report reports/xess-visual-ab-20261012/final.json. Only this file and WORKLOG are changes to the source tree; the image/frame capture/run components are not included in Git, the original test directory is not overwritten, and the user configuration remains. No sub-Agent, main merge, push, release or shutdown.
