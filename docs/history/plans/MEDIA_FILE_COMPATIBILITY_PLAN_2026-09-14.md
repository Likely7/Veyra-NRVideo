# Media File Compatibility Plan (2026-09-14)

## in conclusion

"MOV not supported" and "AV1 not supported" are not the same thing. MOV is the container, AV1 is the video encoding within the container; the same `.mov` It could also be ProRes, H.264, HEVC, AV1 or other encodings. Playability cannot be guaranteed by extension.

The patched FFmpeg n9.0.1 configuration released with this machine 1.2.0 is already included `avformat` and native software decoders. to the actual package `avcodec-63.dll` call `avcodec_descriptor_get_by_name` / `avcodec_find_decoder` The results are: H.264, HEVC, AV1, VP9, ProRes, DNxHD, MPEG-2, MPEG-4, VC-1 can all find decoders; the configuration also retains MOV/MP4, Matroska/WebM, AVI, MPEG-TS decapsulators. The file selection box already lists MP4/MKV/MOV/AVI/TS and retains "All Files".

This does not mean that the product has reliably supported these materials. 1.2.0 Baseline normal file playback was forced `preferHardwareDecode=false`, all are decoded by software; this branch has been changed to try to share D3D12VA first, and return to the software when the first frame import contract is not satisfied. The graph is created only from `AVCodecParameters` Inferring color and bit depth is still not enough. The real pixel format, HDR signaling, and chroma position of many MOV/AV1 files are not determined until the first frame; the failure UI only displays "Unable to open video". So when users see "Not Supported", it's probably due to insufficient software AV1 performance, incomplete HDR/10-bit/4:2:2/4:4:4 input contracts, failed audio track initialization, or corrupted files themselves, rather than FFmpeg's complete lack of AV1/MOV.

1.The patched FFmpeg build configuration shipped with 2.0 package is disabled `libdav1d`. When doing software probe on actual AV1 MP4, the native AV1 decoder enumeration is successful, but the first packet is returned `-40 / Function not implemented`, so "can enumerate" cannot be regarded as "can play". This round has used the same set of PS5 slice patches to rebuild FFmpeg in the dependency directory outside the project and enable it. `libdav1d 1.5.4`;The newly constructed AV1 30-frame and ProRes-MOV 30-frame software probes all passed, as did the H.264 D3D12VA + NR probe. This new dependency has not yet replaced the 1.2.0 release assets, and auditing of the complete portable package and corresponding source code package is still the next step. RTX 30 and earlier graphics cards generally cannot offload AV1 decoding to hardware and cannot pretend that they will get the AV1 hardware decoding performance of the RTX 40/50.

## Scope and non-commitment

This node only extends the local file input container, video decoding, color contract and diagnostics. "Openable" will not be promoted as being stable for every encoding parameter, every graphics card, and every damaged file; Dolby Vision, HDR10+ dynamic metadata, ProRes RAW, alpha, interlaced video, DRM, encrypted Blu-ray, lossless multi-track editing projects, or any external subtitles will not be included in this round of commitments.

Exports remain independent: currently still NVENC H.264/HEVC MP4, HDR is HEVC Main10/PQ. Just because the input can be played does not mean that the original audio can be loaded into MP4 losslessly; the existing export will reject MP4-incompatible audio, and audio tracks cannot be lost silently.

## Implementation sequence

### A. Do a media pre-check and real error report first

existing `veyra_media_probe` and file source logs read before creating the enhancemap: container name, video codec/profile, pixel format/bitdepth, dimensions, framerate and VFR, color range/matrix/transfer/primaries, chroma position, audio codec/channel layout, and whether FFmpeg can find the software decoder and D3D12VA hardware configuration.

Preflight results produce unambiguously supported conclusions, rather than relying on extensions:

- `Playable (hardware decoding)`: The first frame is verified as importable D3D12 NV12/P010, and the shared device, fence, and plane SRV are all valid;
- `Playable (software solution)`: Both decoder and CPU→image conversion contracts are valid;
- `Playable but with boundaries`: For example, SDR 10-bit will clearly write out the current conversion strategy;
- `reject`: Give specific codec/pixel format/color metadata/corrupt data/audio layout reasons and FFmpeg error codes.

The UI displays the above reasons when opening fails; the log fully records the FFmpeg codec id/name, profile, actual first frame format and hardware decoding fallback reasons. In this way, users can send back a piece of diagnosis and no longer rely on guessing "this format is not supported".

### B. Change the file decoding to safe Auto hardware decoding → software rollback

Ordinary files are changed to try D3D12VA by default, and hardware decoding is not required. Only when AVCodecHWConfig indicates that the codec can D3D12VA, and the shared texture of the first frame is NV12/P010, which is already supported by this image, hardware decoding is retained; otherwise, it is atomically restarted from the beginning to software decoding, and audio, PTS, enhancement history and UI state are reset.

You can't fail when you encounter an unknown hardware texture for the first time in the picture like now. If D3D12VA fails, the device does not support AV1, the 10-bit texture format does not match, or the driver returns an exception, observable software rollback must be performed and "Software decoding (reason)" will be displayed. No CPU per-frame readback is used, and failed hardware decoding frames are not mixed with processed frames in the same session.

### C. Clarify the launch compatibility matrix

First verify with synthetic samples and real user samples, and then write the README:

| Input | plan goals | Key conditions |
| --- | --- | --- |
| MP4/MOV/MKV: H.264, HEVC | Play in full | 8/10-bit 4:2:0; HDR requires full BT.2020 + PQ/HLG signaling |
| MP4/MOV/MKV/WebM: AV1, VP9 | Play in full | Auto hardware decoding, software fallback when not supported; performance is differentiated by device |
| MOV: ProRes, DNxHD/HR | SDR full playback priority | Verify 4:2:2/4:4:4 first `sws_scale` Input conversion; does not commit to alpha/RAW |
| AVI/TS/M2TS/MPEG/WMV | Play after item-by-item pre-check | Allow selection, no false positive support by extension; display by codec/interleave/VFR conclusion |
| Dolby Vision / HDR10+ / ProRes RAW | Explicit deny or SDR base layer | No fake dynamic metadata, no fake native HDR retention |

Open the box and change it to group by "Common Videos" "Professional/Camera Container" "All Files" and join `.webm .m4v .m2ts .mts .mpg .mpeg .wmv .flv .ogv .mxf`, but the copy reads "Listing does not mean guaranteed to be decodable". MOV is no longer a special format.

### D. Fix the creation timing of color and bit depth

The file source is changed to first decode/probe to the first valid video frame and parse the actual `AVFrame` pixel format and color metadata, and then create an EnhanceGraph. Figure description adding file `inputBitDepth`, no longer only fill in the bit depth for the capture card.

- SDR 10-bit/12-bit: Retain clear input range and matrix; this round first allows conversion to the working format of the graph, and the status bar shows whether precision conversion occurs.
- HDR PQ/HLG: Only the real first frame with BT.2020 NCL + BT.2020 primaries + PQ/HLG will enter the existing HDR map; missing/contradictory metadata requires the user to select "By SDR / By PQ / By HLG", which is not guessed by default.
- 4:2:2 / 4:4:4: The software records chroma sampling and downsampling when converting; the first version does not describe it as lossless input retention. ProRes 4444 alpha must be explained in the UI before directly ignoring alpha, giving priority to rejecting it in this round instead of silently losing transparency.

### E. AV1 performance path, first quantify and then change dependencies

The benchmark runs hardware decoding and software decoding at 1080p60, 1440p60, and 4K30/60 AV1, recording decode P50/P95, dropped frames, CPU, GPU, first frame, seek, and audio/video synchronization. The current upper limit of software threads is 4; a codec/resolution-aware upper-limit threading strategy will only be implemented when the benchmark proves that AV1 is limited by CPU decoding.

Dependency evaluation has been completed this round: the native AV1 path fails on real samples, so `libdav1d 1.5.4` Access FFmpeg. The reconstruction retains the PS5 H.264 32→256 slice patch, and the configuration is still LGPL; independent prefix `veyra-local-build.json` Document five FFmpeg DLLs and `dav1d.dll` of SHA-256, version, license and source. It has not been directly replaced into the 1.2.0 release package: dav1d corresponding source code/port, copyright and SPDX, runtime list, complete portable package and AV1/MOV regression must be audited before release.

### F. Don’t take the opportunity to return to audio and export

Use FFmpeg to decode the audio before entering the existing PCM pipeline; the pre-check must list the status of "video can be played, audio is not supported", and the video cannot be mistakenly reported as not supported because a certain audio track fails. The export still defaults to MP4. When encountering audio that cannot be encapsulated such as PCM/Opus/FLAC, two explicit options are given: convert to AAC (requiring re-encoding and testing synchronization) or selecting an MKV container (requiring a new export contract). This does not mix in the first "AV1/MOV playable" patch.

## Acceptance and return

1. Each matrix sample without enhancement is played, paused, seeked, restarted, and audio synchronized continuously; the same material is forced to the Software and Auto paths separately.
2. AV1 SDR, AV1 HDR, MOV H.264/HEVC, MOV ProRes, MKV/WebM VP9/AV1, TS require actual `ffprobe` + Veyra log double evidence. The test media only stores the local/test path and does not submit the source code repository or Release.
3. 8/10-bit, 4:2:0/4:2:2/4:4:4, VFR, negative PTS/edit list, no audio track/multi-channel audio track separate coverage; verify error text and no resource leaks for unsupported items.
4. Then open NR, SR, DLSS/XeSS FG and do at least one SDR and one HDR regression; export, screenshot, PS5, and capture card must run the existing delivery to ensure that this node does not change their input path.
5. Each decoding path switch, seek, and first frame color change atomically resets the graph history. hardware decoding The first time the frame does not comply with NV12/P010, the software falls back and does not allow the half-session to continue.

The current code has completed first frame color/bit depth detection, ordinary file Auto hardware decoding to software fallback, hardware texture import contract and specific decoding log; actual new FFmpeg's AV1/ProRes probe evidence can be found here `docs/WORKLOG.md`. If the user sample is Dolby Vision, ProRes RAW or protected by DRM, it will still be clearly rejected and the reasons will be explained, and unreliable compatibility layers will not be made. The new FFmpeg is not yet an official release asset and local verification cannot be written as 1.2.0 has support.

## User MOV black screen supplementary verification (2026-09-14)

user sample `C:/Users/123/Videos/2026-08-11 21-29-44.mov` Has actually run through. The file is a QuickTime MOV in H.264 + AAC; both the video-only copy and the software/D3D12VA probe pass, and the black screen only recurs on the player launch path with AAC. The cause is not the container or the video codec, but the legitimate negative first frame PTS caused by AAC encoder priming (approx. `-1.3ms`) was misjudged as an empty queue by the audio startup logic, resulting in the renderer not being anchored, the audio main clock not being released, and the file scheduling stopping before the first frame.

`WasapiAudioSink.cpp` Changed to distinguish empty queues from negative PTS with actual audio prefill duration, and anchor as usual when PTS is limited. Original file without enhancement 10 second player return:`smoke frames=542`, `realPresented=540`, `failed=false`, about 60fps; software decoding 30 frames, D3D12VA12 frames and audio timeline complete tests all passed. Complete evidence and limitations written `docs/WORKLOG.md`;Has not been replaced by official Release assets.
