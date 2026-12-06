# BMD continuous black screen: log and capture implementation comparison

This round determines that the failure has occurred in the capture sample phase received; the previous allocator compatible modification was indeed enabled in the field, but the picture has not been restored. The targeting level can be determined, but the existing logs cannot determine whether it is a physical input port, a format/pixel contract mismatch, or DirectShow driver compatibility.

## 1. The new log contains two application sessions

File SHA256, grouping, line number/parameter/pixel for each attempt recorded in `E:/项目/Veyra/reports/blackmagic-signal-research-20261009/log45-analysis.json`. Do not commit user raw logs or device paths to Git.

| Log UTC time | Actual configuration times | Recorded pixel samples | result |
|---|---:|---:|---|
| From 10-08 15:20 | 7 | 44 | 38 times black point value, 6 times ARGB full white value; this is the original test section |
| From 10-09 10:56 | 9 | 41 | All black field values; 6 user connection requests, of which 3 automatic reconnections occurred on the r210 path |

All 9 configurations recorded today `capture-bmd-compat enabled=true legacyOverride=false`. 5 HDYC native connection records `connectedContractMatches=true`;The upstream allocator has been changed to 4 buffers of WDM and 30 buffers of Decklink respectively. The previous candidate did not expire because the user forgot to enable it, and we can no longer conclude that "replacing the allocator will solve the problem".

Today's test includes two DirectShow entries, 1920×1080 at 25/30fps, 3840×2160 at 25/30fps, native HDYC and system conversion r210. These are configuration values; the log corresponding to the VideoInfo type does not demonstrate the actual signal line by line, and the resolution label cannot be used to infer the actual scanning method. The 33 recorded samples of native HDYC are all `Y=16, U/V deviation=0`;The 8 samples of r210 converted by system RGB are RGB=0.

Each pixel sampling is a maximum of 32×18 points of the existing CPU sample, which is not a full-frame capture; the log only retains sparse records such as the first 6 times and every 30 times. **41 is the number of recorded samples, not the total number of frames received or complete signal detection**. HDYC sampling occurs at `CaptureCardSource::Impl::SampleCB` After obtaining the driver pointer,`writeCaptureFrame` and GPU before uploading. It proves that the sampling content handed over by the capture upstream is already a black point value, and the subsequent NR/color/present is not enough to explain this upstream phenomenon.

The last statistics of the last configuration have recorded 819 frames received, 819 frames processed, 818 present times, the callback is about 24.98fps, and the enhancement is turned off. This indicates that the processing path is running; it does not mean that the HDMI signal is valid or that the physical screen displays properly. The r210 path also has callback interruption/automatic reconnection, which cannot be generalized to ensure that all formats can always receive frames stably.

## 2. What are madVR and official software?

The madVR desktop software is a video renderer; if the user is using VideoProcessor+madVR, it is the VideoProcessor that is responsible for Blackmagic capture. You cannot use madVR's scaling/HDR rendering parameters to correct issues where valid content has not yet been received. Blackmagic comes with capture software called [Media Express](https://www.blackmagicdesign.com/products/decklink/mediaexpress). The user is not sure of the specific software at the moment, and this round has not determined that he must use VideoProcessor.

[VideoProcessor self description](https://github.com/defl/videoprocessor/blob/7e6fc67da07ecd3dbcf351c073809869c812a06f/README.md)Separate capture and rendering. Its [original official website manual](https://github.com/defl/videoprocessor_website/blob/988aff5bace5f0f95be9835a885beec3674e6802/site/templates/manual.html)Special distinction is made between capture status and valid input, and input lock, actual mode, encoding/bit depth are displayed respectively; after this round of failure to read the official website, the HTML fixedly submitted by the author from the same source was read, and it cannot be claimed that the current online manual was successfully accessed.

Blackmagic [Desktop Video Manual](https://documents.blackmagicdesign.com/UserManuals/DesktopVideoManual.pdf)Note that the physical input connection needs to be verified, as Media Express can detect input format changes. Media Express does not disclose the complete auditable source code, and does not claim to have inspected its internal capture implementation this time.

## 3. Key implementation differences that can be directly checked

| project | VideoProcessor | OBS Blackmagic exclusive source | Veyra Current BMD Path |
|---|---|---|---|
| capture entrance | DeckLink native API | DeckLink native API | DirectShow WDM/Decklink filter |
| HDMI/SDI | Read the current configuration and press select to set the input | Inputs can be set as per user choice | Driver property page/existing configuration; this card has no crossbar |
| Format discovery | Enable automatic detection and respond to format callbacks | Supported devices offer Auto, also retain manual mode | Enumeration mode, SetFormat/GetFormat and connection contract readback |
| RGB/YUV/bit depth changes | Re-enable input by actual detection flag | Automatic mode reconfiguration according to detection mark | Use selected DirectShow type, no native detection flags |
| No signal discrimination | Read frame no-input flag and native lock status | The frame callbacks reviewed this round do not have the same no-input judgment, and we do not pretend to say that they do. | Only pixel black point prompt, clearly not signal detection |

Fixed source:

- VideoProcessor `7e6fc67da07ecd3dbcf351c073809869c812a06f`, [BlackMagicDeckLinkCaptureDevice.cpp](https://github.com/defl/videoprocessor/blob/7e6fc67da07ecd3dbcf351c073809869c812a06f/src/VideoProcessor-Lib/blackmagic_decklink/BlackMagicDeckLinkCaptureDevice.cpp): input/start ~165–218 lines, format change ~398–530 lines, no signal flag ~622 lines, lock/detect mode/bit depth ~1019–1028 lines.
- OBS `e7f0b0d43c538f5d108aa4cbea473d57b3012a1a`, [decklink-device-instance.cpp](https://github.com/obsproject/obs-studio/blob/e7f0b0d43c538f5d108aa4cbea473d57b3012a1a/plugins/decklink/decklink-device-instance.cpp): Input port/Auto/start is about 428–514 lines, actual RGB/YUV/bit depth change reconfiguration is about 745–784 lines. Whether the device supports automatic detection is in [decklink-device.cpp](https://github.com/obsproject/obs-studio/blob/e7f0b0d43c538f5d108aa4cbea473d57b3012a1a/plugins/decklink/decklink-device.cpp)examine.
- OBS libdshowcapture `c13d4b7b0c66979396ba0a9060c9aafc15bb7b22`, [device.cpp](https://github.com/obsproject/libdshowcapture/blob/c13d4b7b0c66979396ba0a9060c9aafc15bb7b22/source/device.cpp)Still another generic DirectShow path, not to be confused with the OBS Blackmagic specific source.

The upstream source files are only stored in E disk downloads, and the actual SHA256/size/URL is in `sources.json` and `website-sources.json`. No third-party SDK/source code is copied into the product.

## 4. The official contract explains why "it’s still black despite having FPS"

[DeckLink SDK Official Manual](https://documents.blackmagicdesign.com/UserManuals/DeckLinkSDKManual.pdf)Three different concepts are provided: configured input mode, detected real mode, and whether the received frame is valid. Automatic detection is limited to devices declared supported; to be explicitly enabled, and in response to format change callbacks.`bmdFrameHasNoInputSource` Indicates that no input is detected and the frame is invalid.

Therefore driving continuous callbacks, PTS increments as configured and `SetFormat=S_OK` can occur simultaneously without the valid picture being restored. Veyra's `requestedFps=connectedFps` It can only verify the media type configuration and cannot replace the hardware signal lock. VideoInfo may also contain no verifiable progressive/interlaced information. They constitute the identified capability gaps for the current capture entry.

But this is still not enough to prove that "it must just be that the mode is not selected correctly" in this case. There may be input port/sub-device inconsistencies, actual format or RGB/YUV/bit depth mismatch, driver occupation or universal capture path compatibility issues. True black content can also produce these pixel values. Users have previously said that both OBS universal and dedicated sources can be displayed; if the universal source can also draw pictures at the same input and at the same time, DirectShow itself is not naturally unavailable, and its specific media type and picture status need to be compared.

Not citing HDCP, cable or hardware damage as an identified cause; other software inputs are normal feedback, making these directions priority lower than software input configuration/path differences.

## 5. What should be repaired and how to confirm it?

It is recommended to supplement BMD native input adaptation, give priority to the license adaptation implementation of OBS, and retain DirectShow manual fallback. First obtain the real input lock/detection format/bit depth/current port, and then reconfigure the input according to the official callback. This can eliminate the compatibility gap of the blind guessing format, and can also clearly record whether there is no signal, contract mismatch, or effective black screen when the picture is not drawn.

This is a repair direction supported by source code and official contracts. **It has not yet been implemented. There is no proof of BMD real card recovery. There is no guarantee that all black screens can be solved by relying solely on the native API**. For details on the follow-up contract, please see the same round PLAN: share the existing processing diagram, capacity 1 mailbox, no new fixed frame buffer; explicit reset for format changes, no blind cutting of physical input, no EDID written. Whether native access can reduce/increase latency must be measured using the actual card.

The VideoProcessor root directory license lists non-commercial restrictions in addition to GPL-3.0; you cannot move the entire capture code directly into Veyra just because the file header is written as GPL. This round is only for comparative reading. In the future, the OBS/official API agreement will be adopted and the version license used will be checked.

Native PnP queries have no Blackmagic/DeckLink device records;`Program Files (x86)/Blackmagic Design` Only the Blackmagic RAW directory, not the Desktop Video real card environment. This round cannot run hardware tests that can distinguish the above field reasons, and does not use native USB or interface tests instead.

## 6. This round of delivery

- Completed log grouping and original pixel position review, two upstream capture paths and official document comparison, and a falsifiable follow-up repair contract.
- The product code, running configuration, driver and runtime library are not modified; test packages are not produced, and candidates that were unsuccessful last time are not re-marked as repaired. There are no product changes in this round, so GPU/build testing is not repeated.
- Final old working tree/dirty file/range check receipt in `E:/项目/Veyra/reports/blackmagic-signal-research-20261009/final-audit.json`. 
