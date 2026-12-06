# Veyra 1.2.0

## Chinese

- New HDR files and P010/P016 capture input: Recognize clearly marked HDR10/PQ, HLG and BT.2020 NCL; manually specify PQ or HLG when capture device misses. P010 itself does not equal HDR.
- NR, DLSS SR / RTX Video SR, and DLSS / XeSS preview frame generation are available under HDR. NR and RTX Video SR are synthesized using an SDR proxy and a preserved HDR base and should not be understood as native HDR model inference.
- Added HEVC Main10 / BT.2020 / PQ HDR export and FP16 scRGB JPEG XR screenshots. Normal PNG/JPEG maintains SDR; XeSS remains for preview only.
- PCM audio for files and captures now preserves true channel positions up to 5.1; the Windows stereo endpoint is downmixed explicitly. PS5 streaming maintains the stereo provided by the upstream, without pretending it is 5.1.
- The capture card panel adds "Convert to SDR display", which is turned off by default. After opening, map HDR to SDR preview without changing PS5 or Windows HDR or turning off enhancement; switching during playback does not require reconnection. Screenshots follow the preview, and video export is not affected by this switch.

**Validated Scope**: HDR GPU processing on RTX 5070, HDR file export, NR/SR/DLSS/XeSS combination, and software-level six-channel data and clock testing. The real HDR screen look and feel, 5.1 speaker positioning, and the HDR/multi-channel capabilities of specific capture cards still require actual machine acceptance. Compressed Dolby/DTS stream passthrough and Atmos object audio are not implemented.

Download **Veyra-1.2.0-win64-portable.zip**, fully decompress and run `Veyra.exe`. It is recommended to upgrade to a new directory; retaining the old settings will restore the previously saved effect switches. Smooth Motion continues to be managed by the NVIDIA App and Veyra does not modify driver settings.

## English

- Added HDR file and P010/P016 capture input for explicitly described HDR10 / PQ, HLG, and BT.2020 NCL sources. PQ or HLG can be selected manually when a capture device omits metadata. P010 alone does not imply HDR.
- NR, DLSS SR / RTX Video SR, and DLSS / XeSS preview generation can run with HDR. NR and RTX Video SR combine an SDR proxy with a retained HDR base; this is not native HDR model inference.
- Added HEVC Main10 / BT.2020 / PQ HDR export and FP16 scRGB JPEG XR screenshots. Ordinary PNG/JPEG remain SDR; XeSS remains preview-only.
- File and capture PCM retain real speaker positions up to 5.1. Stereo Windows endpoints receive an explicit downmix. PS5 Remote Play remains stereo when the upstream stream is stereo.
- The capture panel now has **Convert to SDR display**, off by default. It maps HDR to SDR for live preview without changing PS5 or Windows HDR and without disabling enhancement. It can switch during playback without reconnecting. Screenshots follow the preview; video export does not.

**Verified scope**: HDR GPU processing, HDR file export, NR / SR / DLSS / XeSS combinations, and software six-channel data and clock tests on RTX 5070. HDR display appearance, 5.1 speaker placement, and individual capture-card HDR/multichannel behavior still need hardware acceptance. Compressed Dolby/DTS passthrough and Atmos object audio are not implemented.

Download **Veyra-1.2.0-win64-portable.zip**, extract fully, and run `Veyra.exe`. NVIDIA App continues to manage Smooth Motion; Veyra does not change driver settings.

---

The RemotePlay-source and FFmpeg-source ZIPs provide corresponding dependency source and are not needed to run the application. Proprietary SDKs, credentials, development files, logs, and test media are excluded.
