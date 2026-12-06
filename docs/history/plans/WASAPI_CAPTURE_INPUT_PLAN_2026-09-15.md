# WASAPI recording endpoint access (2026-09-15)

Status: ** Local candidate has been implemented and not released; the native USB3 capture card endpoint has passed the mute return, and the feedback device and listening sense have not been accepted. **

The user authorizes "add this to". Added WASAPI shared mode recording input next to DirectShow video capture, retaining the original independent DirectShow and built-in audio paths. Only local development, no publishing, no modification of running components, no automatic microphone selection, and no system recording.

## implement contract

- Enumerate active eCapture endpoints, display source tags, and bind them accurately with endpoint IDs; do not listen by default, and do not use GetDefaultAudioEndpoint. Saved DirectShow connection strings continue to be compatible.
- The independent product input class owns the MTA capture thread, events and COM resources; the PCM is handed over to the shared CaptureAudioSession to reuse resampling, volume, channels and output. Uses device mix format, does not claim raw bit-perfect or bypass Windows APO.
- GetBuffer device time/QPC is the starting point of the sample, and the callback arrival time is not pretended to be the sampling time; SILENT complements the real silent packet, TIMESTAMP_ERROR is estimated and clearly counted according to the position of consecutive frames, and the breakpoint resets the history. GetBuffer/ReleaseBuffer are paired with threads; queues, single packets, and reconnects are bounded.
- The WASAPI source PTS is mapped to the steady-clock axis of this process. The video establishes a PTS→host mapping at the capture callback for presentation notification conversion. It only estimates the software chain delay and does not claim to eliminate the inherent delay of HDMI audio and video; the original DirectShow image synchronization remains unchanged.
- Input fault and save video, display HRESULT/error; only reconnect one ID, up to 3 times, stop to interrupt and wait. When the input is reopened, the format is renegotiated and audio epochs are created without leaving dangling callbacks. Switching devices still occurs by closing the old session and opening it again.
- Current media/audio fixes continue to be retained, and fire/whistle rustling cures cannot be claimed with the new input path.

## Verification and delivery thresholds

Offline coverage of connection strings, timestamp/frame continuity, silence and exception packets; enumeration does not start recording; only USB capture card endpoints are explicitly specified for short-term silent input testing, and PCM is not saved. Build RemotePlay ON and keep patched FFmpeg/dav1d; rerun existing audio projects. It must be marked when real card removal, user equipment and homologous listening are not implemented. Documents and WORKLOG record results, and submit local main to keep the workspace clean.

API basis: [GetBuffer](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudiocaptureclient-getbuffer), [Device Formats](https://learn.microsoft.com/en-us/windows/win32/coreaudio/device-formats). Implemented independently without copying third-party source code.

## Actual implementation and evidence of this round

- New `WasapiAudioInput`: enumeration activities `eCapture` Endpoint, bound to user-selected endpoint ID, using shared mode event capture; no loopback flag, default endpoint selection, or device replacement fallback.
- The capture card connection string is still `capture2:`, WASAPI audio mode uses `-3` and encoded endpoint ID; DirectShow built-in/standalone audio and legacy `capture:` All are reserved. UI labels are clear `[WASAPI]` / `[DirectShow]` source.
- `IAudioCaptureClient::GetBuffer` The QPC time is converted to the process steady-clock axis; device position jumps, data breakpoints and bad timestamps are handled separately. Silent packets are zero-padded according to the frame number, and empty packets, out-of-bounds packets and non-silent null pointers are rejected;`GetBuffer` and `ReleaseBuffer` Pair with the same thread.
- Device failure will only retry the selected endpoint up to three times; it will not switch to the default microphone. A stop event can interrupt the retry wait and re-establish the PCM epoch and sharing after recovery. `CaptureAudioSession`. 
- Code build:`cmd.exe /c out\build\veyra-build-x64-release.cmd` exit 0, final `[30/30] Linking CXX executable veyra.exe`; first built `cguid.h` Header file order error fixed, failure log retained in `logs/wasapi-input-20260915/build-first.log`. 
- `veyra_wasapi_input_tests.exe --offline`: Timeline, connection string, silent package and abnormal package **18 items passed**;`--invalid`: No rollback for invalid ID, three retries, stop can be interrupted **exit 0**.
- local machine `USB3 Digital Audio` WASAPI endpoint (`{0.0.1.00000000}.{73a0923c-3eaf-4f12-945e-c8a0271e60b7}`) 3 seconds silent input received more than 20 PCM blocks, 48kHz/32-bit float, stopped and restarted passed; DirectShow video + WASAPI audio combination test exit 0; DirectShow original path returned to exit 0.
- The old audio continuity specialization remains; there is no rerun of full GPU delivery, RTX Create/Evaluate or user feedback devices in this round. All native endpoint tests are muted, and passing results cannot be written as rustling sound has been cured.
