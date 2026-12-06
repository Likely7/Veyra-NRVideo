# 2.0.4 Local integration acceptance

Construction started on 2026-10-05, and production procedures were completed and returned in the early morning of 2026-10-06. This round integrates Claude's latest UI, NR three-style control and Xbox recovery, and the existing main performance/field repairs are retained. The public version is still 2.0.3, no new push/Release has been performed. For the starting point and all branch judgments, see RELEASE_2.0.4_PLAN_2026-10-05.md and BRANCH_MAP_2026-10-05.md.

All new products are written according to their purpose `E:/项目/Veyra/{build,tests,logs,tmp,test-packages,verify,archives}/release-2.0.4-20261005/`. The following command is executed from the task worktree, and the log is corresponding label.log/.json in the same task logs. Each test process has ≤300 seconds timeout, build ≤900 seconds; GPU works serially, no stress load.

## constructed and actual identities

- `py -3.11 -B scripts/acceptance/release-2.0.4-control.py`: The remaining 19 existing working trees, HEAD/status/patch/uncommitted file bytes, remain unchanged, and the original desktop and Claude modifications are retained; main only accepts the status recorded in the merge receipt of this round. Full reference before bundle verified, SHA256 `41787718148cee716ab790a4d12386a61409547eb260b60dc0d893f33491bf85`; start.json SHA256 `d7e95a9341a90b1550f5764246fe18376d01785727b383bc53a5038135f007f8`. 
- `py -3.11 -B scripts/acceptance/release-2.0.4-build.py build1`: Step 518/exit0, the production and test targets are built successfully. Build2 corrects the default return value of frame generation, step 10/exit0; build3 corrects the export layout and completes the translation, step 7/exit0. Use the verified patched FFmpeg+dav1d, Qt6.8.3, static libass and existing SDK without downloading new runtime libraries.
- Final main program SHA256 **`dadb7cd28022a4ebff9291b4fc6b282e6253bad397fff7ae6f81ff2bf069322d`**, FileVersion/ProductVersion are both **2.0.4**. The following production app use cases all run the EXE; only the acceptance documents/scripts will be changed later, and the product input will not be changed. Source code frozen hash see external `logs/.../tested-inputs.json`. 
- `py -3.11 -B scripts/i18n/extract.py --check`: 2010 entries, zh-TW/en/ja are all missing 0, placeholder problems=0; the compiled i18n2 exits 0 at the same time.

## This round actually passed

Test command format:`py -3.11 -B scripts/acceptance/release-2.0.4-tests.py LABEL CASE [FIXTURE_OR_APP]`. APP is `E:/项目/Veyra/test-packages/release-2.0.4-20261005/Veyra-2.0.4-NVIDIA-win64-portable`; AMD uses the corresponding AMD directory.

| Label / CASE | actual results |
|---|---|
| xbox1 / xbox | 97 check, 0 failed; local protocol/recovery test, no connection to remote account/host |
| scene1 / scene | 18 checks, 0 failed |
| timing1 / timing | 78 PASS, capture the return of real PTS/rhythm/breakpoints and deadlines, etc. |
| repair1 / repair | 246 checks, 0 failures |
| chain1 / chain; preset1 / preset | Exit 0, processing graph and full preset round trip |
| legacy2 / legacy | Exit 0, round trip to schema1–21/current NR parameters/capacity/damage protection etc. |
| i18n2 / i18n | Exit 0, final compilation directory translation |
| hardware1 / hardware | 56 checks, 0 failures |
| vfgsettings1 / vfg-settings | 331 check, 0 failed |
| audio1 / audio | Xbox float, independent RTP origin, 250 audio block pass; not a real Xbox connection |
| codec1/codec2 / codec | Real H.264 software/hardware decoding (no B/B2), bad packet flush/waiting for future IDR, packet loss pixel/PTS, restart and software replacement, old D3D12 frame lease all passed |
| temporal1 / temporal | Actual GPU time domain regression passes |
| correction1 / correction; correctionfp161 / correction-fp16 | FP32/FP16 45 checks each: original 0/1/2/5 consistent, three styles, independent control/HDR boundary, debug error/warning 0 |
| qml2 / qml | 50 passed, 0 failed, 0 skipped; real Qt mouse/keyboard, including new number input/boundary/decimal/percentage/Enter/Esc/defocus, and exported four-window layout, etc. |
| ui2 / ui | 6.141 seconds PASS; full frame generation preset save/apply/duplicate rejection/delete, mode and list width/playback progress; GPU request 5, actual 5/real time |
| uirestore2 / ui-restore | 3.641 seconds PASS; the second process resumes and checks field by field. After deliberately adding flowQuality=99, it rejects the complete success and prompts that some parts have not taken effect. Finally, the test preset is cleared. |
| hot2 / hot | FSR3.1→XeSS→DLSS→FSR3.1→Close, each frame will continue to be sent out after being actually active; Two-layer original NR intensity 5, style 1 automatic/2 manual, continue playback and PNG passed |
| nrexport2 / nr-export | 35.766 seconds PASS; original 5/auto/manual/off, four PNGs, list/node, preset/copy/reset, HEVC NVENC D3D12 4K export; ffprobe confirmed 60 frames, 3840×2160, HEVC |
| nrrestore2 / nr-restore | Second process recovery list/node nine controls and intensity, PASS |
| smokeAMD1, smokeNVIDIA1 / smoke | Each Windows-only relies on PATH, isolation profile startup/play/exit pass; 5 events and 1 font attachment are embedded in libass |
| smokeNative1 / smoke-native | Default D3D12 UI (the log clearly indicates renderer=d3d12), playback/subtitles/exit pass; no mandatory software rendering parameters |

codec1/2 use `E:/项目/Veyra/tests/capture-xbox-field-20261005/media` There are no B and B2 fixtures below; the complete actual argv and fixture SHA can be found in each JSON. The application test only temporarily injects the controlled fixture into the task candidate Main.qml, and finally restores the original bytes; the user configuration, original package and other working trees remain unchanged.

## Failure and integration repair

- legacy1 first use without parent directory `legacy-presets.v1`;The existing save interface failed to create an empty parent path, causing subsequent round-trip failures. Test changed to isolate ASCII relative path within directory `presets/legacy-presets.v1`, legacy2 passed; no product modifications were made to accommodate the fixture.
- The old MPEG4 artificial AVI of nrexport1 first triggers the existing hardware decoding -22 fallback; at the same time, Claude's new scroll bar layout dependency was found during the actual export process `visible`, width/wrap height/scroll bar status form a rearrangement cycle. Keep the failure log and change the fixed scroll bar to blank; after using the new 2 seconds/60 frames H.264 B-less fixture, nrexport2 exports normally without errors/rearrangement loops. Don't hide -22 as a pass.
- Claude's original frame generation default is only based on the backend name to determine success. Rejection of other fields or magnification truncation will still return true. This round checks the actual settings field by field; uirestore2, which injects illegal values across processes, has been confirmed to return false and an error message.
- qml2 has an inheritance test stub that lacks exportStopsPlayback/playbackRate attribute alarms and focus alarms; all 50 items passed. The above use cases of the production app do not correspond to TypeError/ReferenceError/errors, and test alarms are not reported as no alarms in the product.
- export-worker writes logs to the candidate run directory. Only the export-worker log in the new candidate of this task will be completely moved to `logs/.../candidate-worker-logs/`, record the original location, target and SHA; do not enter the delivery package, and do not leave old packages or user files.

## Mainline, component and storage verification

NVIDIA/AMD use the same final EXE; stage/refresh's file-by-file SHA, PE direct/delay imports, dependency closures, and vendor boundaries all pass. NVIDIA 215 items and AMD 694 items retain the original bytes of existing component files (the count includes license/manifest/model, not the number of DLLs). AMD includes the 8 previously completed libass licenses; no new/modified running binaries are included, and no SDK/drivers, configurations, test media, logs/PDB/LIB are mixed in.

After the production return is passed, it will be completed locally on 2026-10-06 00:13 Asia/Taipei `main --no-ff` Merge: main from `de18fc4` Merge actual measurement integration submission `270aaaa`, merge is **`2a39a8bc9a626b084edc96c5edd398d4c596237f`**. There is no conflict, the merged Git tree is exactly the same as the measured source tree, the main is clean, and the checkpoint label has been established; then only this merge record is added, and the product input and final EXE remain unchanged.

The final sourceCommit, mainAfter/mainMerge, Git tree consistency and before/after information are `archives/.../main-merge.json` The source code ZIP only contains version-controlled application source code, and the final bundle is verified separately. When archiving, it is required that the source tree/main is clean, all necessary results are passed, and the app use case EXE SHA is consistent with the final EXE.

For actual results on ZIP size/full SHA/CRC vs. per payload hash see `test-packages/.../DELIVERY.json`(zipCrcAndAllPayloadHashesPassed); see independent clean decompression startup `logs/.../cold-verify-results.json`(Both passed). The latter only uses the Windows system PATH and checks one by one that the actually loaded Qt/FFmpeg module comes from the newly decompressed directory and does not rely on the R&D environment PATH. Only the corresponding actual receipt constitutes seal acceptance, and this document cannot be used to replace the final steps that have not been performed.

## Unvalidated boundaries

Real RX9070XT+Xbox error triggering/recovery, RX9000 NR inference and image quality, RTX20/30/40, affected capture card and background stability, user 616.92 driver, physical display events/end-to-end delay, no new actual machine acceptance. The capture log input is 60.009/s and the processing is 54.453/s. It cannot be said that the original enhanced combination has reached 60 processing FPS; the Xbox underlying -22 trigger is not replicated natively. Software decoding fallback may increase CPU/latency.

The system rejection/high-end fallback of the GPU real-time file has not been tested in the rejection environment; the entire set of native HDR failures has not been marked as passed in this round, and HDR/Dolby PR13/14 is still on hold. There are still gaps in the live-action scene after pausing and connecting to OBS. Do not change user drivers/configurations, do not send agents or create competitive loads, and do not perform public push/release/asset upload/shutdown.
