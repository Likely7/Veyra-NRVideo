# Blackmagic native capture switch and native verification

Users requested to fix the persistent black screen and add "make it the same switch as Mageway." Already in `codex/decklink-native-20261009` Implemented and built; native interface, GPU unpacking, interface and plain USB regression passed. **This machine does not have a BMD card, so we cannot yet claim that the black screen of the reporter has been restored or the measured delay has been reduced. ** Not tested, merged into main, pushed or released.

## Usage behavior

- In the capture settings, "Blackmagic native capture" is located next to "Magewell Low Latency Mode". It is turned off by default. Save the selection. Enabled when BMD is selected; ordinary USB cards will not be treated as BMD.
- Turn off using the original DirectShow; turn it on and reselect the native device, format and connect. The setting does not immediately interrupt the playing source. The two interfaces remember the identity of the used device respectively, and there is no guessing about the mapping of multiple native cards.
- Supported cards can be automatically detected; cards that do not support automatic detection remain in manual mode. HDMI/SDI follows Desktop Video Setup, this function does not change the driver permanent configuration, port or EDID.
- The native path first confirms the real valid frame. No input flags, mode/color changes and driver errors are clearly logged; valid black screens are still delivered normally. The history is reset along with the existing recovery/processing graph reconstruction process when input changes.

## Judgment of the original fault

Last round of verification `veyra-qml(45).log`: All 9 configurations of 10-09 have last-time compatible receivers enabled, and the 41 recorded raw CPU sample samples are all black point values, before uploading/GPU processing. This evidence excludes the explanation that "it's just NR or subsequent rendering that turns the normal input black", and also shows that the previous allocator modification did not solve the problem in the field.

Successful configuration and continuous callback cannot prove that the HDMI/SDI signal is valid. The new native path is added to make up for the previously missing actual mode, RGB/YUV/bit depth callback and no-input/lock diagnostics to avoid continuing to guess the input based on the enumeration mode. In this case, whether the input port, format/color mismatch, or DirectShow driver compatibility still needs to be confirmed by the actual card log; users have reported that the OBS universal source can also draw pictures, and it cannot be claimed that DirectShow is naturally unavailable. For detailed research evidence, see `BLACKMAGIC_SIGNAL_RESEARCH_REPORT_2026-10-09.md`. 

## Implementation and Delay Boundaries

Use the COM service where Desktop Video is installed; the stable persistent/topological ID contains the child device identity, duplicate identities are rejected. Configuration/reconfiguration is in the owner thread, the callback only commits status or delivers samples; stop detaches first and waits for the callback to exit before releasing the capture/audio storage.

Automatically detects reconfiguration along the Pause → Enable → Flush → Start sequence of OBS; the default waiting time for a valid frame is 2.5 seconds, with an upper limit of 5 seconds. It is a waiting period during the connection phase, not frame-by-frame caching, and does not include the driver's own COM call time. Return to another override driver to report the new format in EnableVideoInput.

Reuse the existing three frame storage and capacity 1 mailbox; the native callback is a complete CPU ingest copy, which can be directly written to the existing D3D12 upload buffer. There is no new resident FIFO, frame-by-frame CPU fence wait or GPU pixel readback. 10-bit v210/RGBXLE uses shared GPU unpacking, correctly handles line spacing, range, PQ/HLG and BT.2020; old 8-bit packed HDR error-proofing is maintained. Only SDR can fallback 8 bits, unsupported HDR metadata/EOTF fails explicitly. GPU→CPU readback is only used for color testing.

Native built-in audio currently negotiates 48kHz/16-bit/stereo, reusing CaptureAudioSession; user-specified independent WASAPI/DirectShow audio follows the original path. No claims are made for native multichannel, dedicated deinterlacing, BMD full models, or true input-to-screen latency accepted.

## Construct and verify evidence

working tree `E:/项目/Veyra/worktrees/decklink-native-20261009`, baseline `1d7cd55`. All new products in `E:/项目/Veyra/{build,tests,logs,tmp,reports,archives}/decklink-native-20261009`;SDK is located at `E:/项目/Veyra/deps/decklink-sdk-obs31-20261009`. 

| examine | Results and evidence (logs/decklink-native-20261009 below) |
|---|---|
| Complete product and directed test build | `build-20261009-203938/receipt.json`;Keep all previously verified HDR/subtitles/PR31/playlist objects, recompile/verify according to the current header file dependency closure, the old cache is read-only |
| Final UI/translation incremental build | `build-20261009-205406/receipt.json`;18.953 seconds, non-UI test EXE hash remains unchanged |
| CMake integration | `build-20261009-204033/receipt.json`; The two full-project configurations of native SDK and non-SDK were successfully configured. The adapter object was actually compiled by CMake, and the SDK header file was generated by MIDL. |
| Native product state machine | `tests-20261009-204033/receipt.json`; 25 passes for both SDK/no-SDK variants, including real callback thread, early detection, no signal, effective black, precise time, format/HDR change, error/timeout/stop release and no driver explicit failure |
| Old capture color/format | Same as above; 261 color contracts passed, format identity/ordering test exit 0 |
| Actual GPU color | Same as above; 148 pass records, including 24 sets of new 10-bit tests: v210/RGBXLE × full/limited × SDR/PQ/HLG × CPU/upload frames, compared to independent double precision reference; no pass=0 / D3D12 ERROR / CORRUPTION in the log |
| Normal USB source frame rate/reconnect | `tests-20261009-204508/receipt.json`; KUHAIMI 27P 1080p60, callback before and after reconnection 59.926940 / 59.997117 FPS, 361 / 362 reads, PTS increased |
| Existing audio recovery | Same as above; true silent WASAPI A→B→A→default/duplicate selection, endpoint loss, slow start, transient, Xbox float/RTP five passes; Windows default endpoint unchanged |
| Actual interface switch | `gui-switch-20261009-205501/receipt.json`; The new configuration is turned off by default, saved and turned on and then restarted and restored, turned off by production switch, list filtering, no driver prompt, ordinary card isolation and English three-stage passed, no QML error |
| Final GUI normal USB actual acquisition | `gui-usb-20261009-205516/receipt.json`;11.953 seconds, connection/play/screenshot/disconnect passed, callback 59.938308 FPS |
| translate | `reports/decklink-native-20261009/translations.json`; The 41 new keys are all in Traditional Chinese/English/Japanese, 2106 original entries have not changed, and there are 0 placeholder errors; there are still 29 missing translations, so we do not pretend that the entire project has been translated. |

The commands are executed in this working tree:

```text
python -B scripts/acceptance/decklink-native-build.py
python -B scripts/acceptance/decklink-native-build.py cmake-check
python -B scripts/acceptance/decklink-native-build.py ui-only
python -B scripts/acceptance/decklink-native-test.py native no-sdk legacy-color selection gpu usb-rate endpoint-switch endpoint-loss slow-start transient xbox-float-rtp
python -B scripts/acceptance/decklink-native-test.py usb-rate endpoint-switch endpoint-loss slow-start transient xbox-float-rtp
python -B scripts/acceptance/decklink-native-gui-test.py switch
python -B scripts/acceptance/decklink-native-gui-test.py usb
python -B scripts/i18n/extract.py --check
python -B scripts/acceptance/decklink-native-control.py final
```

Final GUI SHA256:`30B0898A97E101E7C9E5A46AACCD9BD16E56AE6F539D35B4917E41227D710D7D`. The two final GUI receipts use the same EXE, and each check that the original portable package 1614 file hash remains unchanged; all users are configured in the E drive private profile. Screenshots and evidence are in the corresponding logs directory.

## Build access and sources

Subsequent normal builds must be explicitly configured `-DVEYRA_DECKLINK_SDK_DIR=<External Win IDL directory>`. If not specified, the unavailable native stub will be compiled and DirectShow will still be available; if an invalid directory is specified, CMake will fail explicitly. You can't just bring the UI and claim that the native backend is built into the package. MIDL generates header files only in the binary dir and does not enter the source code Git.

Lifecycle transformation source is [OBS e7f0b0d's DeckLink plug-in](https://github.com/obsproject/obs-studio/tree/e7f0b0d43c538f5d108aa4cbea473d57b3012a1a/plugins/decklink), GPL-2.0-or-later; SDK 12.0 Win IDL original from [OBS 31.0.3 fixed commit fcd1910b](https://github.com/obsproject/obs-studio/tree/fcd1910bf5116b69404a6ecdda6efedd1d00ebdf/plugins/decklink/win/decklink-sdk), permission/source see THIRD_PARTY_NOTICES. The VideoProcessor code with non-commercial restrictions has not been moved, and there is no driver or SDK distribution or runtime modification.

## Failure record and closure

The first round of partial builds exposed the omission of old static library dependency closures, inconsistent SDK enumeration names, relative library paths to the link working directory, and the mistaken introduction of irrelevant coding objects in audio tests. All were corrected and recompiled/linked, and failed build logs were retained. Don’t count a first-round loss as a pass. The first error of the CMake check points to the patched FFmpeg runtime prefix with only DLL/DEF, and the verified MSVC import-library prefix is used instead. The latter two configurations pass, and the same version of FFmpeg with the zlib/PS5 slice patch is still used when running.

The first process of frame rate test exit 0, two sections of PASS, but the audit script `PASS RATE pass=0` The stage number when GPU Boolean fails; now only the GPU record is interpreted as pass=0, the original log is retained, and audio regression continues after the real USB retest passes. The old GUI script was reused for the first time to write a single test screenshot to Pictures, which was moved to the current round of E drive evidence according to the precise path/hash; after that, the private profile explicitly set screenshotDir, and all new screenshots were in the E drive, and no user files were moved.

42 existing working trees, 495 dirty files and main protected by range guards `0e7018ad` Leave it as is. For final receipt/source code submission/bundle information, see `E:/项目/Veyra/reports/decklink-native-20261009/final.json`. The actual card still needs to verify the actual input lock, automatic/manual drawing, plug/format switching and input to screen delay.
