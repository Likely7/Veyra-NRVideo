# Magewell Pro Capture low latency mode (2026-10-01, beta 5)

Source: Feedback from group friends "Mageway capture card has a low-latency mode (progressive) and needs to be adapted to the SDK." User requirement: Make a button dedicated to Magewell.

## Principle (Magewell official description)

- Normal mode: A complete frame is first transferred to the capture card memory, and then the entire frame is DMAed to the computer memory.
- Low latency mode: card starts DMA as soon as it receives 64/128/256 lines, "partial notification" tells the software in blocks. The entire frame is in memory soon after the last line arrives.
- Official data: 1080p60 capture delay is about 21.7 → 17 ms, 4K60 is about 37.6 → 22.6 ms.
- Only supported on **Pro Capture (PCIe)** series; not supported on USB Capture and first generation devices. Low latency occupies one of the two transmission lanes of a channel.
- DirectShow cannot do this, so you can only use Magewell MWCapture SDK.

refer to:<https://www.magewell.cn/developer/28/detail>, <https://www.magewell.cn/developer/15/detail>,SDK example `Examples/Applications/LowLatency`. 

## accomplish

- `src/source/MagewellCapture.cpp`: Loaded at runtime `LibMWCapture.dll`(Find the software directory first `runtime\magewell\`, then find the system),
  In order of official examples:`MWRegisterNotify(FRAME_BUFFERING)` → `MWCaptureVideoFrameToVirtualAddressEx(iNewestBuffering, cyPartialNotify=64)`
  → wait until `bFrameCompleted`. Buffer page alignment and `MWPinVideoBuffer`. Find the corresponding SDK channel according to the DirectShow device path (PCI instance). If it cannot be found and there is only one card, use that one. The log records the paths on both sides.
- Access existing capture card sources (`CaptureCardSource`): DirectShow negotiates the format and audio as usual; low latency is turned on and the device is a Magewell PCIe card (`ven_1cd7`), when the format is NV12/P010/YUY2/RGB32,
  Video is instead written to the same mailbox frame by the SDK thread, and DirectShow video frames are ignored. If the SDK thread fails to start or exits midway, the DirectShow video will be automatically picked up without going black.
  The timeline continues after the last frame of DirectShow without jumping to the card's clock.
- Interface: A new "Mageway Low Latency Mode" switch is added to the "Device" group of the capture card dialog box. When it is not a Magewell PCIe device, the switch is grayed out and explained; when turned on, a line of status is prompted.
  ("In low-latency capture, one frame takes x ms from the beginning of the frame to the time it is completely entered into the memory", or the reason is not enabled). Preference `magewellLowLatency` Saved in user preferences, it will take effect next time you connect.
- Build: SDK header files are placed in `E:/项目/Veyra/deps/magewell/3.3.1.1596`(without entering the source code library), CMake `VEYRA_MAGEWELL_SDK_DIR`;This function reports "unavailable" in a build without a header file.
- License: The license for the SDK header files and libraries permits use, modification, and redistribution, provided that the copyright notice and disclaimer are retained → Test package as is `runtime\magewell\LibMWCapture.dll` (3.3.1.1596, SHA-256 `360259C4…92F9`)
  and `licenses\magewell\MWCapture-SDK-NOTICE.txt`. SDK installer (unsigned) is not running, only unpacking with innoextract 1.9.

## verify

- This unit does not have a Melaleuca card. Verified: the runtime library can be loaded,`MWCaptureInitInstance` Success, correctly rejects with reason when enumerating to 0 channels (`veyra_magewell_probe`). 
- Another USB capture card (not Magewell) on this machine runs DirectShow as usual when the switch is turned on: 118 fps, 0 dropped frames.
- Capture dialog box screenshot:`tests/stream-fix-20261001/capshot/`. 
- **Not verified (requires friends with Pro Capture card)**: channel matching, low-latency picture, color, actual delay value, long-term stability, plug-in and signal replacement, audio/video synchronization.

## to testers

1. In the capture card dialog box, select Magewell Pro Capture device, select NV12 (or YUY2/P010) as the format, turn on "Mageway Low Latency Mode", and click "Connect and Start".
2. The status line in the dialog box should show "Low latency capture · ... ms".
3. Turn off the switch and connect it again to compare the delay feel; log `logs\veyra-qml.log` search `magewell`(Including channel matching, delay statistics every 600 frames).
