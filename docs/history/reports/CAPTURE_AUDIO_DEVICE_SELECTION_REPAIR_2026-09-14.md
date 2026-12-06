# Capture card audio device selection fix (2026-09-14)

## in conclusion

Veyra originally only enumerated `CLSID_AudioInputDeviceCategory` The independent audio filter under the connection is also forced to be bound to the independent audio filter when connecting; there is no attempt to find the built-in audio pin from the video filter selected by the user. Some capture cards expose HDMI audio as the output pin of the video filter. OBS can be turned on through "Use Video Device Audio", so Veyra will not have a corresponding entry in the audio list.

## This repair

- Added video/audio device detailed enumeration, retained FriendlyName, and read DirectShow DevicePath.
- Detect its audio output pin when the video device is enumerated; the UI provides "Try video device built-in audio" for each selected video device. When the pre-scan is successful, it is marked as "Detected" to avoid being mistakenly rejected by the pre-scan result when the driver delays the exposure of the pin.
- The built-in audio directly reuses the video filter that has been added to the graph; the same filter is not added repeatedly or RemoveFilter is mistaken when it fails.
- Independent audio devices continue to be supported, but the new UI is bound through DevicePath and no longer relies on the refreshed global integer serial number.
- New UI usage `capture2:` Connection string to save video/audio DevicePath; old `capture:` Connection strings continue to be compatible.
- Audio pin lookup first `PIN_CATEGORY_CAPTURE`, and then fall back to a driver pin that does not provide a pin category but is indeed an audio output.
- Log audio binding mode, pin/media type, PCM resolvability, and ConnectDirect HRESULT to make it easier to differentiate between "not enumerated" and "connection failed".
- `veyra_capture_tests --list` Video built-in audio tags, video DevicePath and standalone audio devices are now output simultaneously.

## Actual verification

Build command:

```powershell
.\scripts\build.ps1 -Root (Get-Location).Path -Preset x64-release -BuildDirectory (Join-Path (Get-Location).Path 'out\build\audio-device-fix') -FfmpegRoot 'C:\veyra-deps\ffmpeg-ps5-dav1d-installed'
```

Result: exit 0,`veyra.exe`, `veyra_capture_tests.exe` and related libraries are linked.

Targeted testing:

- `veyra_capture_tests.exe --list`: exit 0; local output `USB3 Video embeddedAudio=0`, and output independently `USB3 Digital Audio`. 
- `veyra_capture_audio_tests.exe --jitter`:PASS, 500 10ms PCM input blocks, appended reset/underrun are all 0.
- `veyra_capture_audio_tests.exe --jitter --5.1`:PASS, the 6-channel input path passes.
- `veyra_ui_contract_tests.exe`: PASS. 
- `veyra_capture_color_tests.exe`: PASS, failures=0. 

## Unvalidated and borderline

- The specific capture card, driver, and OBS selection paths of the respondent have not been reproduced on this machine; it cannot be claimed that the actual card has been accepted.
- The native device is a "standalone USB3 Digital Audio" path, with no built-in audio card for the Agent to actually boot for end-to-end verification; the built-in path is compiled and accessed by the same pin lookup/connection logic.
- Veyra currently only accepts parsable PCM; Dolby/DTS/other compressed audio will not be automatically supported with this fix, and failure will preserve the video and write detailed logs.
- No modifications to drivers, SDKs, runtime DLLs, models, or published assets; no push, no publishing.
