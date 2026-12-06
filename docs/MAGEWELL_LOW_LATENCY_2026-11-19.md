# Magewell low-latency capture frame drop repair (2026-11-19)

User provided `logs(3).rar` Contains field records for November 17th and 18th. Reproduction device is Pro Capture HDMI 4K Plus, Veyra 2.1.9, 3840×2160, P010, negotiated 59.94 FPS, standalone WASAPI audio.

| November 18 UTC | Video source | Median steady-state callback (FPS) | SDK frame count conversion per 600 (FPS) | Submission Median (FPS) |
|---|---|---:|---:|---:|
| 13:00:18 | DirectShow | 59.94 | — | 60 |
| 13:02:17 | SDK low latency | 56.37 | 56.33 | 56 |
| 13:03:40 | DirectShow | 59.94 | — | 60 |
| 13:06:02 | SDK low latency | 56.44 | 56.40 | 57 |

The first two seconds after DirectShow is started or deactivated are removed from the calculation of the median callback. There were four DirectShow segments on November 17 with a median callback of 59.94 FPS, and seven SDK segments with low latency of 56.59–57.78 FPS. The newer two segments both record DirectShow stopping successfully. The cumulative coverage of the app mailbox for the second low-latency session was only 8 frames, and the SDK's own 600 frame count showed a frame rate drop before processing. field uses 60→30 and VFG 2X at the same time. The number submitted by the backend is affected by the source frame beat and cannot be regarded as the actual on-screen frame rate of HDMI.

The existing code serially performs DMA completion, copying and content comparison of the 24,883,200 byte frame in the same capture thread, and then processes the next notification. The field SDK reports approximately 24–25 ms from frame incoming card to complete transfer, exceeding the 16.68 ms frame period at 59.94 Hz. The next frame is usually already buffered on the board, and the serial delivery delays the next DMA commit. The field log lacks the submission time of each request and the lost onboard frame sequence number, so it is impossible to quantify the time consuming of DMA, drivers and applications from known data.

The 4K P010 paid around 1.49 GB/s at 59.94 FPS, which is close to the card's official PCIe DMA spec of around 1.6 GB/s. Implementation according to [Magewell SDK Low Latency Instructions](https://www.magewell.com/developer/14/detail) Continue transmission starting from the frame being buffered and checking for complete frame completion. [Pro Capture HDMI 4K Plus official specifications](https://www.magewell.com/static/tech-specs/USBCaptureHDMI4KPro/ProCaptureHDMI_4K_Plus.pdf)

Using two page lock buffers, DMA only allows one transaction at the same time. After the confirmation of the previous frame is completed, if the notification of the next frame is already waiting, the next DMA is initiated in another buffer, and the previous frame is immediately delivered to the existing single-frame mailbox. Deliver immediately when there is no next frame notification, maintaining the waiting boundary of the normal path. 4K large payloads change to notifications every 256 lines, smaller frames like NV12 and 1080p still use 64 lines. A completion check with a request flag ensures that the CPU only reads correct complete frames. After the transmission times out, the SDK is stopped and the channel is released, before normal capture is resumed.

When using standalone WASAPI audio or no shared image audio, the SDK exclusively captures the video from the first frame. This channel of audio is retained when audio from the same DirectShow image is needed. The protection condition is to check the timestamp interval in the card and the ring frame number together. When two consecutive windows of about two seconds confirm at least 3% dropped frames, it will automatically switch back to DirectShow according to the current negotiated format. Non-uniform input, format changes and sporadic missing frames will not individually trigger protection. Fallback logging reasons, number of confirmed missing frames, actual SDK callback rate, and DirectShow startup results.

Native testing starts from the accepted `codex/claude-handoff-20261119` Snapshot an independent branch. Actual card feedback data and return receipt storage `E:/项目/Veyra/reports/codex-magewell-low-latency-20261119`, users can access from `E:/项目/Veyra/tests/codex-magewell-low-latency-20261119/Start Magewell Low Latency Beta.cmd` Start a standalone configuration. The modified frame rate, audio/video synchronization and end-to-end latency on real Magewell cards require field comparison.

## local verification

- The full build enables the original Magewell SDK 3.3.1.1596. The DLLs in the test directory are SHA-256 consistent with the dependent originals.
- The 59.94 Hz scheduling model simulates serial DMA and CPU copy contention. The serial comparison dropped 85 frames, and the adjusted sequence delivered 600 frames consecutively with no missed frames. It also covers no next frame, termination or DMA incomplete, continuous missing frames, tempo change and signal switching. The DMA and copy time in the model are constructed values.
- Capture format, color, timestamp and YUY2 GPU verified. DLSS/VFG 2X each verifies the synthetic P010 sequence at 48 Hz and 59.94 Hz, retaining the original PTS, with a D3D12 debug error of 0.
- The original SDK DLL is loaded successfully and the machine enumerates 0 Pro Capture cards. The program opens the capture dialog's startup check and passes 91 shader verifications. The local capture card video is not turned on.
