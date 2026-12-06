# BMD Black Screen Follow-up: Local Candidates

User provided `veyra-qml(43).log`, confirming that both OBS universal video capture and Blackmagic sources can be displayed. This round has completed the driver frame-crossing compatibility candidates for BMD native video; without a BMD real card, it cannot be claimed that the field root cause has been confirmed or the black screen has been repaired.

## fact

The log continues to receive frames/present after seven connections, and the enhancement is still black when turned off; HDYC has native direct connection, indicating that the last format repair does exist, but both entrances are still black. `inputMediums=0 crossbar=false`, the crossbar path didn't help the card. Of the 44 CPU raw sample statistics, 38 times were black and 6 times ARGB were all white, with no evidence of real content recovery. GetFormat is a configuration readback and cannot be used as signal detection. The card model, actual signal format, HDMI/SDI are still unknown.

The last round of reports only tested the synthetic interface, native USB and GPU color, and the real BMD card always failed. Black field content, driver placeholder frames, format/input errors, and buffer compatibility cannot be distinguished based on this log alone.

## Changes and sources

Compare OBS libdshowcapture `c13d4b7b0c66979396ba0a9060c9aafc15bb7b22`(LGPL-2.1-or-later, Copyright (C) 2023 Lain Bailey), reuses CapturePin allocator method, terminal renderer tag and HDevice::ConnectPins output selection type logic; source code and THIRD_PARTY_NOTICES have been marked.

- The BMD native receiver no longer actively provides generic MemoryAllocator, buffering requirements or N4 suggestions, letting the output pin select the actual allocator; retaining the actual object/read-only status and alignment/prefix/number diagnostics after NotifyAllocator.
- This compatible receiver exposes the renderer tag, retains canonical IUnknown, true ReceiveCanBlock=S_OK and the original Stop/flush/short frame checks.
- BMD retains the driving DIB direction; the ConnectDirect type is provided by the output pin after SetFormat/GetFormat. Subtype, size, stride, color, frame duration and VideoInfo2 interlaced flag are strictly checked. Dynamic scanning changes require reopening.
- Ordinary USB/audio uses the original factory and buffering strategy; v210 still uses the original system RGB conversion, and there is no native 10-bit v210 in this round. There are no blackout triggered shifts, reconnects, dropped frames or physical input routing modifications.
- `VEYRA_BMD_DSHOW_LEGACY=1` For comparison with the old EXE negotiation, the default BMD adopts the new compatibility mode.

Providing an allocator itself is legal DirectShow behavior. The failure of the old version test shows that it does not meet the OBS compatibility strategy of this round. It does not reproduce the BMD black screen, nor does it represent the nine field root causes.

## verify

baseline main `dbfceabee804cd81bac4a4781f0b7b4cf272902e`, isolate branch `codex/blackmagic-followup-20261009`. cache product `71723e0` There are only reconciled cleanup/admin documentation differences from main. Recompile the two capture sources and fixtures, and GUI/test the same new product objects; the SHA remains unchanged before and after caching the input. The final build receipt is made by `E:/项目/Veyra/reports/blackmagic-followup-20261009/build-current.json` Points to, including commands, source code, objects, cache and EXE SHA.

| project | result |
|---|---|
| Old implementation + new compatibility convention | 9 expected failures, exit1; remaining checks passed |
| Current capture /audio/formats/com sample | 261 passed, 0 failed; real COM allocator, HDYC byte delivery/read-only sample/Stop/flush/short frame/interlace change/reconnect |
| GPU pixels | 124 items passed, HDYC is equivalent to UYVY BT709 pixel by pixel in both directions |
| KUHAIMI 27P YUY2 1080p60 | Initial 60.101426 FPS, reconnection 59.950521 FPS, PTS monotonic; software callback rate |
| Actual GUI | 11.954 seconds exit0, connection/closure enhancement/screenshot/disconnect/property entry status passed, Main.qml loader fully restored |
| Package script | PowerShell parsing passed; 15 seconds for private configuration startup/normal exit/generate ZIP, source configuration SHA unchanged |

The final original log is in `E:/项目/Veyra/logs/blackmagic-followup-20261009/delivery-tests`, `gui` and `launcher-smoke`. GUI screenshot viewed, is a "no signal" pattern produced by the USB card: proof that non-black pixels are coming in/displaying/screenshoting, not proof of actual HDMI content or BMD coming through. BMD dual entry, joint use of AMD/BMD, long-term stability or screen end-to-end delay have not been tested. There is no competition for GPU/sub-Agent, and each test takes less than 300 seconds.

## Failure record

1. The build script first aborts due to lack of cached capture test object, and is compiled from source code instead. Then the 43 dependent commands of Ninja -t commands were incorrectly combined because the command line was too long and were not executed; instead, only the target cl.exe line was selected/verified. The final cache input itemized SHA is unchanged.
2. For the first time, the GPU lacks the EXE relative path to shaders and exit3; the hard link has been verified and the original shader has been rerun and passed 124 items. Failures are retained in contracts/gpu-pixels.log.
3. The pass=0 of the USB fixture is the round, which was mistakenly regarded as a Boolean failure by the packaging script; the original product exit0/two rounds of PASS is retained, correct the parsing and re-obtain the two rounds of evidence.
4. The interlaced old version comparison once failed due to the cascade of callback counting; it was changed to counting before and after each. In the end, 9 old versions were expected to fail and 261 currently passed. Do not treat cascading assertions as independent failures.
5. The first overlay contains the original Qt plugin DLL under qml, which is rejected by the post whitelist. The failed SHA/size/reason is in package-failed-attempt.json; only delete the failed ZIP of this task, limit qml/Veyra and repackage it to pass. Final no DLL/Model/PDB/LIB/SDK.

## deliver

`E:/项目/Veyra/test-packages/blackmagic-followup-20261009/Veyra-2.0.6-BMD-compat-test.zip`:9,069,313 bytes, SHA256 `5da4a452e2612a81fd5b0d63605809723547d63be631b241415cab7aff470a40`, 108 entries, CRC and each payload SHA passed. EXE SHA256 `f1597d657037fe5174fd8d25dbd72902dc3f5b142b8b2d260121844bf9d462ee`;The manifest lists the baseline, source code SHA, actual display build string 2.0.6-vfg-next, and BMD unverified. Corresponds to complete source code `Veyra-2.0.6-BMD-compat-source.zip` The final commit/CRC/SHA is the same as task closure.json.

Keep the original package, cover the patch to the complete 2.0.6 portable copy, and AMD/NVIDIA will continue to use their respective runtime libraries. First use the same device/same precise format/same pixel format to test the basic picture when OBS is successful, and then enable enhancement and disconnect and reconnect. The script defaults to new negotiation, -Variant Legacy uses the same old negotiation as EXE; outputs ZIP and private configuration in 3 minutes. When it is still black, you must complete the OBS effective mode/card/physical port, or use the native SDK to query the actual signal in the next round. You cannot continue to regard successful frame collection as successful picture.

1614 donor files are verified before and after; retaining the current build, a shared dependency private app and necessary evidence. 38 The original working tree, 495 uncommitted files and user logs are protected by independent start, and the old guard/start will not be changed. Do not change the runtime library/model/driver/user configuration, do not merge main, do not push/officially release or shut down; do not pretend to be an independent Reviewer during self-examination.
