# frame generation + source timestamp flash black: current evidence and field diagnosis

**The entire black flash has been confirmed by video; the root cause has not been locked and product repair has not been submitted. ** PTS errors should not be validly inferred from 60→30, nor pixel normal should be successfully inferred from FPS or NGX/Present.

## original evidence

`veyra-qml(41).log` 42,664,677 bytes, 141,315 lines, SHA256 `4714f8ee048f12965bd8ccd8c546191c5659cc7d40f40702d816faf670bd7d96`. Mobile phone video `ebdc538711ace23c8edc69cc11a57bfc.mp4` 612,092 bytes, 720×1280/30fps/146 frames, SHA256 `9481aaddfe254ad46e8c8a53caf650b9702c4841f7af4846bff5771c09ad5ee6`. 

The screen is almost completely black at frame 104 (about 3.467 seconds) and frame 129 (4.300 seconds) of the video, and the adjacent frames are restored; the average ROI code value of the black frame picture is about 1.97/255 and 2.09/255 respectively, and the surrounding normal picture is about 89-92/255. It's not a local motion afterimage. Each time it only occupies one mobile phone video frame, it is not claimed that the screen was black for 33ms. Video creation time 06:24:11Z Nearby app uses DLSS 2X/transport and has full screen switching, but the phone and computer clocks are not calibrated and cannot hard align the two events.

field log: RTX5090/32GB, driver 617.42, Magewell Pro Capture HDMI4K+, 3840×2160/P010/PQ/about 59.94fps, LG TV SSCR2 about 143.988Hz. There are DLSS, VFG, and XeSS switching, and all time periods cannot be assigned to VFG. Optical flow is usually AMD FidelityFX, and NR is usually two-layer 1080p, NVIDIA original version.

## Log and code verification

- The 18 ERRORs are 17 QML geometry operation failures and 1 configuration save failure; there are no NGX/FG/Present/device-lost errors. The connection between the bug and Black Flash has not been confirmed.
- The final DLSS/transport stable segment is about 927 seconds, 924 FPS samples, median source 60/submission 120. 55399 valid FG, invalid=0/providerDisabled=0; there are 72 new skips before generation, 11 expiration, etc., which is not "no dropped frames at all". There is only one reconstruction of the scene boundary and the opening section settings, and there is no evidence of repeated resets. These counts do not include frame-by-frame pixels.
- 60→30 preserves the true PTS and halve the source workload and expands the processing window of each pair of frames. Its mitigation failure cannot alone prove that the source PTS is at fault.
- Checked bounded operations, texture parity multiplexing, generated frame warmup/validity, producer/consumer fence, present slot and HDR life cycle; no resource contention or "skip generated frame and clear" path that could be determined based on existing logs was found.
- Official 2.0.6 → The current main product differences focus on VFG budget; DLSS/XeSS graph, VideoPresenter or PresentSink have not been changed. There is currently no version-specific evidence of which change introduced Black Flash.

## Actual native verification

Native RTX 5070/616.56; GUI logs show native monitor around 320Hz, different from field 5090/617.42/LG144Hz. Native diagnosis does not have real card input, nor does it have HDR panel scanning and acceptance. Reuse has been built`71723e0`In the product library, only the external VideoPresenter copy is added to the sample; under the determined non-black input, all nine points of the distribution are non-black. Sample statistics are not used as performance acceptance. Diagnostic windows, additional GPU copies, debug layers and expiration policies will affect the load.

| Native use cases | Original frame sample | Generate frame samples | All black at nine o'clock |
| --- | ---: | ---: | ---: |
| HDR4K, FG off | 480 | 0 | 0 |
| HDR4K, DLSS2X, NVOF, Source 60 | 794 | 673 | 0 |
| HDR4K, DLSS2X, NVOF, every frame 30 | 294 | 293 | 0 |
| HDR4K, DLSS2X, AMD optical flow, still 60 | 647 | 441 | 0 |
| Same as above + two layers of Lecram NR1080 | 477 | 219 | 0 |
| Same as above + two layers of NVIDIA original NR1080 | 628 | 242 | 0 |

All six groups have exit 0, GPU error 0, and SHA maintained before and after running the component. The early two-layer use case used enumeration 0 (Lecram) and did not pretend to be the original NVIDIA version; corrected to`NvidiaOriginal=3`Then do the last set. If the initialization failure of the shaders next to the EXE is missing for the first time, it will be retained and will not be counted as passed.

Real GUI Final Diagnosis EXE SHA256 `4c38d320585ff545dac231910fe7f64b71a2930af5e164f6c40fb32fce9804a1`: 

- GTA6 original film + NR1080 + VFG4, the final EXE/PowerShell entry obtained 203 original frames and 608 generated frames. Both samples were not black and exited normally.
- DLSS2X/source 60, the known black input is a total of 480 original frames/479 generated frames, and 13 black original frames/12 black generated frames are accurately detected. The presented input is consistent with the buffer, exit0, and no ERROR.
- The final Windows PowerShell5.1 entrance/known black field + VFG4: 449 original frames/1345 generated frames, 13/36 black frames were detected, exit0, forcedStop=false; the original configuration source file SHA is maintained, the automatic evidence ZIP CRC passes and does not contain profile.
- The first time the PowerShell 5.1 entrance obtains pixels but the ExitCode is null, it is not recorded as exit code acceptance. Keep the original receipt; keep Process.Handle alive and then pass the above independent use case. The QML test injection failed for the first time due to CRLF matching, and the file/process has not been written yet. The failure record is retained and corrected later.

It is known that the black field is intentionally generated test material and is not a recurrence of the field fault. Finally, the sampler can detect black images, but it still does not mean that the field bug has been fixed. Native VFG/HDR full matrix, XeSS internally generated frames, field real card/full screen/VRR/long-term stability yet to be verified.

## field diagnostic program

deliver `E:/项目/Veyra/test-packages/fg-source-flash-20261008/Veyra-2.0.6-black-flash-diagnostic.zip`, only appending diagnostic EXEs and entries with different names; including complete corresponding basic source code and diagnostic supplementary source code/license. There are no new or replaced DLLs/models, and it is not an official repair version.

1. Close the existing player and place the ZIP top-level file in the original 2.0.6 **NVIDIA** portable version root directory (with`veyra_qml_ui.exe`same level). Does not overwrite the original EXE.
2. double click`Start-Flash-Diagnostic.cmd`. The launcher copies the current chain/interface configuration to a separate profile and only modifies the copy.
3. Use original capture source, same frame generation backend/scale and "take source timestamp". Replay the static scene that is prone to black flash for 15-20 seconds, and close the diagnostic player after seeing the black flash.
4. The program will automatically exit in up to 90 seconds; the sampling can be submitted up to 10,000 times, about 83 seconds at 120fps, and the high magnification reaches the upper limit earlier. Normal shutdown is required before the sampling will be saved; the`logs/flash-diagnostic-time.zip`Return for analysis.

Each time, 9 positions are sampled in the same GPU rendering command, respectively from the final enhanced original frame/generated frame texture and the buffer after Draw. The CPU only reads once after the closing fence is completed; about 88MiB bounded readback, not a continuously growing image storage. CSV retains the code value, frame ID, PTS, wall time, epoch/revision, buffer index, fence and Present results, and does not include the entire captured frame. Normal movie black points will also be detected and need to be distinguished from adjacent original frames and field time points. Frames generated by XeSS inside the proxy swapchain are not covered by this probe.

If the pixels are normal but the screen flashes black, the direction can only be moved to subsequent rendering/window/compositing/driver/display. It cannot directly declare that there is a problem with the TV or driver. Sampling will bring additional commands and barriers, and field negation cannot completely eliminate timing competition. The only key piece of evidence for the next step is the dual-stage pixel and event CSV of the actual blackout.

## Recurrence orders and preservation

external script directory `E:/项目/Veyra/reports/fg-source-flash-20261008`: `analyze-log.py`, `segment-log.py`, `analyze-video.py`, output log/segmented/video analysis JSON, brightness CSV and view images;`build-probe.py`, `run-probe.py`Build/run native diagnostics;`build-field.py`Relink the actual GUI;`run-field.py`Isolate GUI use cases. See the actual compile/link argv with the product library SHA`logs/.../build-receipt.json`and`field-build/receipt.json`, for each set of actual parameters/EXE SHA/exit code, see the corresponding`receipt.json`, summary`reports/.../test-summary.json`. 

The actual command of the native final group:`python reports/.../run-probe.py hdr-dlss-amd-static-original-nr2 dlss transport hdr 2 20 3840 2160 amd static`. For GUI final assembly`powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/diagnostics/start-fg-flash-diagnostic.ps1`And clearly specify the E disk shared app, private configuration source, independent output, 15 seconds and known black field source; complete parameters are in receipt/WORKLOG.

Phone video decoding uses native FFmpeg8.1.1 for offline viewing, and does not replace the product's FFmpeg9.0.1 with PS5 patch. All GPU use cases are serial, no race/stress procedures; no driver, user configuration or other work-tree changes. Main is still dbfceab, the product source code has not been changed, and there is no merge/push/release/shutdown. Preservation and new occupation are based on this round`preservation-check.json`, `delivery.json`and`storage.json`The final receipt shall prevail.
