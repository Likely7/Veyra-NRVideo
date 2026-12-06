# Minimalist right pixel notch: local acceptance

baseline `a927f92`, isolate branch `codex/minimal-edge-hdr-review-20261004`; Please refer to this round’s plan for the start of archives and bundles. Immediately repair black borders and HDR. Only review, no merge/push/Release.

## Reproduction and implementation

The real playback has its own 1280×720 cyan H.264, GetClientRect/ClientToScreen tests the main window and native child, and then intercepts the unobstructed client of this test process and checks the edge pixels. Use Qt grabToImage to demonstrate native video content. The test sub-window is temporarily topmost and does not activate other applications; check the PID of the sampling position before capturing to avoid being blocked by other programs. The fixtures and independent profile/log/TEMP are both on drive E.

Old package EXE `be4da2ff173aa74de8e2e1d5ecc73d40a23584ba8898ffd534e636a8793b3d6b`, `before-v3` 6 real GUI process retests:

| Qt scale / logical width | Main window / video sub-window (physical pixels) | result |
| --- | --- | --- |
| 125% /642 | 803×451 /802×451 | One column is missing on the right, the rightmost pixel is black and the inner side is cyan |
| 150% /643 | 965×543 /964×543 | Same as above |
| 175% /641 | 1122×632 /1121×631 | Right and bottom are missing 1 pixel each |
| 100% /642, 200% /643 | client consistent | No native gap |

After repairing the sub-window/region first, 125% still contains sub-pixel black lines, so "client consistency" cannot be used to pretend that the visual problem has been fixed. final:

- The full window host uses the parent HWND actual client, the region uses the child actual client, and the partial/animated viewport retains the original stable floor.
- A minimalist window that only automatically rounds to the proportion of the video, the default centered fit enables bounded pixel mapping, and the complete input is mapped to an integer client. The threshold comes from the rounding error of logical height and physical window; full screen, maximized, other pages, original pixels, zoom/pan, self-selected ratio and true black border retain the original transformation.
- Color, XeSS motion and previous-view use the same local transformation; no changes to shader, enhancement map, HDR, export, source/audio or formatting.

## current evidence

- `python -B scripts/acceptance/minimal-edge-build.py build-v1.log veyra_qml_ui`: Complete 472 steps to build exit0;`build-v2.log`: Final geometry increment 5 steps exit0. C4244 such as PreviewView is still there, and no warning is claimed.
- `minimal-edge-tests.py after-v2 after full`: 30 independent real GUI use cases, 100/125/150/175/200% × 641/642/643 width × GPU/software. The difference between the right and bottom of root/child is 0, and the difference between all rightmost columns and the inner/center is `[0,231,255]`, all exit0.
- `minimal-edge-tests.py behaviors-v1 after behaviors`: 12 use cases, resize, pro↔min, source-menu, original pixels, full screen 4:3, professional page; edge coverage and intentional proportional black edges are maintained, source-menu logs true. The original pixels and full-screen 4:3 black borders on both sides are retained, and the pro upper and lower letterboxes are retained.
- `minimal-edge-tests.py page-cycle-v3 after page-cycle`: Two examples of GPU/software are added. After crossing the page, the deterministic 642×361 logical window and 803×451 physical window are consistent. The sub-windows are consistent, and the right column is cyan.
- `hdr-pr-review.py`: Fixed head, missing dependencies, RPU offset, array view static check and independent PQ counterexample completed, the result is`hdr-pr-static-findings.json`;HDR contributor code is not built or run. plan `HDR_DOVI_PR_REVIEW_2026-10-04.md` Waiting for user approval.

Each GUI example process has an independent short time limit, and the total time of all use cases is not regarded as a single long-term stability test. The machine's actual RTX5070/616.56; Qt scale factor simulates fractional DPR, without changing Windows global scaling, and without doing new image quality acceptance across different physical monitors DPI/long-stable/FG or HDR. There is no extension for AMD/Xbox real machine passing.

## Retained Failures and Corrections

`before-v1`The C++ --size overwrites the cinema height after QML is started, which is not a valid video fit fixture; it is changed to a real QML fit. In the early days of before-v2, the intermediate sampling was covered by the control. After-v1 only checked the native size for insufficient, and it was not passed as the final visual. After that, the non-occlusion check and the real right column pixels of the test process will be included in the acceptance.

`page-cycle-v2`The expected height is 451, but the same JS callback uses the old pictureHeight after changing the width across pages. The actual height is 506, and the assertion fails. The fixture is changed to the next QML tick to set the width and explicitly derive the height. The two v3 cases passed. The failure is not masked by extending the wait or relaxing the assertion. The production code has not been laid out for testing expectations.

The isolation audit failed for the first time because it missed the branch line of the archive status. The working/index patch, 11 source code hashes and the original package hash were consistent at that time. Make up the work that is consistent with the start of work`--branch`After re-running, you cannot delete the difference lines to whiten the actual source code changes.

## Delivery and quarantine

Final EXE `8a2197ccd9b1716df1dad21169b49611c60ae65461c16171d580995da34922b0`, 17,299,968 bytes, in `E:/项目/Veyra/build/minimal-edge-hdr-review-20261004/`. 
Only apply local EXE patch, dependencies already exist`2.0.2-vfg-20261003`Complete portable package; not a standalone program, not a public 2.0.2 patch. Patch CRC/SHA, source commit and base package requirements are written`test-packages/minimal-edge-hdr-review-20261004/DELIVERY.json`. 
The original complete package, desktop working/index patch, untracked source code and main are`minimal-edge-delivery.py audit`Review; specific results are in`logs/minimal-edge-hdr-review-20261004/source-isolation.json`. Runtime library/SDK/model and test media are not included in Git.

The necessary test copies/screenshots/failure evidence of this round are left in the corresponding directory on drive E; the model/DLL uses a read-only hard link to reuse the original package, and does not copy a complete set of model compressed packages. Previously rejected cleanup operations were not retried.
