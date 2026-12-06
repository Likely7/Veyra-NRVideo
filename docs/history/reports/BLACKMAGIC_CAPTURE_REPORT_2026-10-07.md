# Blackmagic / DeckLink capture compatibility testing instructions

Status: Native interface, pixel and normal USB card regression passed; Blackmagic real card to be tested. This package is a local candidate `2.0.5-capture-test`, retaining the previously accepted VFG optimizations.

## Two device names

in the screenshot `Blackmagic WDM Capture` and `Decklink Video Capture` There are two drive entrances. They may be from the same physical card, existing logs and screenshots are insufficient to confirm the number, and the program continues to list them separately without merging device identities.

The user's original log is 2.0.4/RTX5070Ti/driver 576.88, and all five connections received consecutive frames and presented them. The received frame does not mean that the picture is not black, and the old log has no source pixel statistics. The log also contains community NR initialization exception `BAD00002 / SEH C0000005`, this is another fault, all enhancements should be turned off first for real card acceptance.

## This change

- Based on the mature implementation of OBS libdshowcapture, the discovery and connection of WDM upstream input selectors are completed. Use device medium's GUID and instance ID to match exactly, retain existing connections; do not automatically modify HDMI/SDI routing. Display an error and log an HRESULT when found but failed to connect.
- HDYC falls directly into the existing UYVY GPU unpacking path, providing BT.709 defaults in their format, explicit color metadata and manual overrides still take precedence. v210 still uses the existing system conversion, and no native 10bit v210 unpacking is added this time.
- The capture panel adds "Device Properties"; Blackmagic adds "Input Selection". The interface refuses to compete for the device when connecting, capturing or disconnecting is not completed; it can be configured after disconnection. Drivers without property pages give clear prompts and can be configured using Desktop Video Setup.
- Blackmagic prioritizes the driver's current configuration to make it clear that this is not a live signal detection; saved user selections still take precedence. The format indicates progressive/interlaced, and the save key contains scan and field sequence flags to avoid p30/i60 collisions. Old keys are migrated only when there is a unique match; ambiguities require reselection.
- Blackmagic raw CPU samples examine up to 32×18 points per second with no added GPU readback. After three consecutive black samples, you will be prompted to check the input format, and the prompt will be cleared after the pixels are restored. Black frame content also triggers this observation, which cannot be used to conclude that there is no physical signal, and the frame will not be dropped or altered.

## Actual verification

final build `capture-build-v4` Success, EXE SHA256:
`0e95e46d0419fd2dbb04e33a55e6c47ecdc6ff93dad14c51a286552f30848214`. 

| examine | results and boundaries |
| --- | --- |
| capture color, native sink, WDM medium/direction/repeated connection/failed return, black sampling | 213 items passed, 0 failed; the upstream interface is a synthetic COM test, not a real card |
| Format identity and legacy key migration | 0 fails, overriding p/i ambiguity rejection and unique match migration |
| Real GPU pixels | 124 outputs passed the inspection; the HDYC full/limited range grayscale error is 0; the forward/reverse output of the color image with padding is consistent with UYVY+ clear BT.709 pixel by pixel, colorSpread=1 |
| Normal USB capture | Native KUHAIMI 27P, 1080p60 YUY2, callback for connection and reconnection is 60.084 / 59.961fps, PTS increment; no upstream crossbar, no route modification |
| Product GUI | Connection, frame collection, driver settings were rejected during connection/capture, button recovery after disconnection, and old VideoInfo2 key restart recovery all passed |
| Driver attributes missing | Ordinary USB actually creates a COM diagram, GetFormat succeeds, returns E_NOINTERFACE when there is no input property page, and the buttons and selected format remain available. |
| visible pixels | The product screenshot completely shows the built-in "no signal" prompt image of the capture card; it proves that the non-black pixels of the card can reach the output, but it does not mean that the external HDMI video has been accepted. |

There is no live Blackmagic card, no verification of its HDMI/SDI input switching, model-specific property pages, interlaced image quality, or community NR exception recovery. No de-interlacing algorithms have been added this time, and no extrapolation of USB/synthetic tests to Blackmagic has been addressed. Other frame generation implementations, NR models, SDKs, runtimes, and shaders maintain raw bytes.

first round build `capture-build-v1` Failure: Windows SDK places IKsPin declaration in `__STREAMS__` condition, and the first version referenced a non-existent HRESULT name. v2 passed after changing to partially expose SDK declarations and real error constants; v3 corrected the field rate label of single field/double field samples; and finally v4 completed driver contention protection during connection/disconnection. The original failure log is retained, and no false positives pass.

The acceptance log is located in `E:/项目/Veyra/logs/blackmagic-capture-20261007/`: `capture-build-v4.log/json`, `contracts-v4/`, `usb-rate-v4/`, `gui-v4/`, `driver-page-v4/`. The real picture is located at `E:/项目/Veyra/tests/blackmagic-capture-20261007/gui-v4/screenshots/`. For the file-by-file correspondence between source code and EXE, complete package list and CRC check results, see the same task `verify/` And in the bag `package-manifest.json`. 

## Ask the other party to test like this

1. Unzip to a new directory and first close madVR, OBS and other software that is occupying this card. Turn off NR, super resolution, frame generation and other enhancements after startup.
2. Use Blackmagic Desktop Video Setup or the driver settings in the capture panel to confirm whether it is actually HDMI or SDI. If a certain portal does not have a setting page, it does not mean that the device does not support it. It can be set from the official configuration tool.
3. Choose a resolution consistent with the real signal, 59.94/60, progressive/interlaced. The device FPS remains at 0 first; "Driver Default" is only a configuration value. HDYC/UYVY listed in the driver can be tried directly to avoid changing multiple variables at the same time.
4. The two entrances are connected and tested separately, and the basic screen is confirmed first. If there is no picture, disconnect it and then change the entrance or system. Do not open two interfaces at the same time to compete for potentially identical hardware.
5. After the basic screen is normal, open enhancements one by one. If the screen is still black, send this log and the selected format; new `capture-upstream` and `capture-source-pixels` It distinguishes between upstream connection failures, driver raw black sampling and subsequent processing issues. If the community NR continues to fail to initialize, troubleshoot the NR separately.

## source

- OBS libdshowcapture fixed commit [c13d4b7b0c66979396ba0a9060c9aafc15bb7b22](https://github.com/obsproject/libdshowcapture/tree/c13d4b7b0c66979396ba0a9060c9aafc15bb7b22/source), LGPL-2.1-or-later; see THIRD_PARTY_NOTICES.md and the new header file for files, functions, modification instructions and license.
- [Blackmagic DeckLink SDK Overview](https://sdk-doc.blackmagicdesign.com/decklink-sdk/section1.html), [Desktop Video User Manual](https://documents.blackmagicdesign.com/UserManuals/DesktopVideoManual.pdf). This time DirectShow is used and does not claim to be connected to the DeckLink native SDK.

Build, log, temporary, test, archive and candidate packages are all in the corresponding task directory of E:/项目/Veyra. Isolate branch `codex/blackmagic-capture-20261007`, other working trees and official packages are reserved.
