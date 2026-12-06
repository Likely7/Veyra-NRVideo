# AVerMedia Multichannel Audio plug-in → Veyra 5.1 capture feasibility study

Date: 2026-09-17
Research objects:`C:/Users/123/Downloads/AVerMediaMultichannelAudio-1.0.2-windows-x64-Installer.exe`
Target hardware: AVerMedia GC553G2 (USB VID `07CA` / PID `2553`, see Section 2 Evidence)
Nature of this project: **Research only, no code changes**. The product has not been built, has not been run, the capture card has not been connected, and no actual machine acceptance has been done.

---

## 0. Conclusion

**Technically possible, but not "bringing an OBS plugin into Veyra". There is really only one link missing: switch the capture card to "non-PCM direct transmission" mode. **

There are three steps to take it apart:

| step | who is doing | Veyra current situation |
|---|---|---|
| 1. Command capture card to send HDMI audio out from the UAC endpoint in non-PCM (Compressed Bit Stream) mode | AVerMedia precompiled `avt_device_opener.dll` → Realtek `RTICE_SDK_x64.dll` / `RTK_IO_x64.dll`(**No source code**) | **Not at all** |
| 2. Grab raw bytes from audio endpoint | `avt_dshow_core.dll`(DirectShow: Device → Callback Filter → Null Renderer) | **There is already an equivalent implementation** (`CaptureCardSource` DirectShow Audio Map + `BitstreamAudioSink`) |
| 3. Decode the bitstream into 6-channel PCM | FFmpeg within the plugin `spdif` demuxer → AC-3/E-AC-3 decoding → `obs_source_output_audio` | **There is already an equivalent implementation** (`BitstreamDecoder`, has been locally verified channel by channel using real encoding fixtures) |

So the amount of work this time is not "rewriting the 5.1 link", but 90% stuck on "the source code is missing in step 1".

Realistic advice: **Do the Phase 0 experiment in Section 8 first (without changing the code)**, which can answer two decisive questions at once: what will the endpoint look like after switching, and whether the switching state will be maintained. These two answers directly determine whether you can just write a few dozen lines of sniffing code and call it a day.

---

## 1. Evidence and identity (can be reviewed)

### 1.1 Installation package

| item | value |
|---|---|
| size | 4,040,208 bytes |
| SHA-256 | `7D28EA1749D576F9F1DAD154CDF8D6B57E3E5CF61B088090A93A3BF87B97D252` |
| packager | Inno Setup (`Setup data version 6.1.0 (unicode)`) |
| Version | 1.0.2.0, AVerMedia TECHNOLOGIES, Inc. |

### 1.2 Files in the package (hashed one by one after unpacking)

| document | size | Version/Source | SHA-256 |
|---|---|---|---|
| `obs-plugins/64bit/AVerMediaMultichannelAudio.dll` | 44,544 | 1.0.2, plug-in body | `4B939A78F0106E0864D94FC603A59382EEF95EBF9AFB6F71592913F8AA0B02F5` |
| `obs-plugins/64bit/AVerMediaMultichannelAudio.pdb` | 1,191,936 | Jenkins build symbols | `AD8943A7C17057A9DE40940470674B70A2D4E0FB6451BC64DB29AEB452F4CE1E` |
| `obs-plugins/64bit/avt_device_opener.dll` | 64,512 | 1.0.2, device switching + manufacturer SDK packaging | `100A3D2E465292BA68A999B464D6F5C0F7237C1B6A503BBBB2A92B6FFC3882F1` |
| `obs-plugins/64bit/avt_dshow_core.dll` | 33,280 | 1.0.1, DirectShow capture | `02F08B3307BE0029A8B60EACEC2A56D787E3C082A75570C51D1648FDC5E4AA54` |
| `data/obs-plugins/AVerMediaMultichannelAudio/avmcallback.ax` | 53,760 | 1.0.0.16 (2015), DirectShow callback filters | `E59265C73391BDBA2ADD6496EBFE3BACCD819DEDE096FA6F4ADFF0D0AE07B1B8` |
| `.../RTICE_SDK_x64.dll` | 184,832 | Realtek, unversioned resources | `22A4275407E10087C061CD7FA0D88C81BDAB1F89468BDF18C8DE5700C4A8B19E` |
| `.../RTK_IO_x64.dll` | 5,621,248 | Realtek, unversioned resources | `8EBB912BD710E8697BD72D2C6C0BC740A39B0F87FB1CB5EF3B3E867994633D17` |
| `.../msvcr110.dll` | 849,360 | VC++ 2012 CRT | `AE996EDB9B050677C4F82D56092EFDC75F0ADDC97A14E2C46753E2DB3F6BD732` |
| `tmp/LICENSE`(Inno temporary) | 18,383 | **GPLv2 full text** | `892D0A23E7C96C84FC1445ED792CBA6687413861B6D16D6A9A2E0480EBB52092` |

Unpack directory (temporary, not repository):`%TEMP%\averma-mca-extract-01\`. 
The package does not contain any `.inf` / `.sys` / Service registration - **No kernel driver**, pure user mode component.
Installation script (in the repository `.iss.in` template), load the file into the OBS directory and write `HKLM\SOFTWARE\AVerMedia\OBS_Plugins\AVerMediaMultichannelAudio` (`Path`/`FilePath`/`Version`/`Language`); **not** in the template `regsvr32` entry, so `avmcallback.ax` What registration is relied on (or whether registration is not required at all) this round is **unconfirmed** - does not affect Veyra, because Veyra uses its own sink and does not need this filter.

### 1.3 Upstream open source warehouse

| item | value |
|---|---|
| storehouse | `github.com/AVerMedia-Technologies-Inc/obs-MultichannelAudio`(Within about 100MB, default branch `main`) |
| GitHub identify license | `GPL-2.0` |
| Inside the warehouse `buildspec.json` Version | 1.0.5 (the installer is 1.0.2) |
| last push | 2025-02-03 |
| Inside the warehouse `avt_device_opener/bin/avt_device_opener.dll` | 65,024 bytes,`7ECCF391AC25E932BD36961FB278EA69F8501B2E557C3381CD290AF374F37E6E`(**not the same build as the installer**) |
| Inside the warehouse `avt_dshow_core/bin/avt_dshow_core.dll` | 33,792 bytes,`D8E8616185AAB69E1AA71F5D1D1E3EF45E5B2FAC897AD08F7295955995196539`(same as above) |
| Source code scope | OBS source for Windows/Mac, FFmpeg decoding thread,`avt_*` **header file**;`avt_*` The implementation only has precompiled DLL/.lib, **no.cpp** |
| Exclusive to the installer, not available in the warehouse | `RTICE_SDK_x64.dll`, `RTK_IO_x64.dll`, `avmcallback.ax`, `msvcr110.dll` |

---

## 2. What the plug-in actually does (step-by-step verifiable)

### 2.1 It is an OBS audio source

`AVerMediaMultichannelAudio.dll` import `obs.dll` of `obs_register_source_s` / `obs_source_output_audio` / `obs_properties_*` / `blogva` Wait for 38 symbols, export `obs_module_load` Wait 8. The source id registered in the source code is `avt_audio_dshow_source`, the display name is taken from `AVerMedia.DolbyAudio.DisplayName` (`data/.../locale/en-US.ini` Here is `AVerMedia Multichannel Audio`). 

→ This DLL can only run in the OBS process and cannot be directly inserted into Veyra.

### 2.2 Two truly valuable modules

`avt_device_opener.dll`(C++ class export, MSVC name modification) The manufacturer SDK function name it parses can be directly read in the string:

```
RTK_IO_x64 | RTICE_SDK_x64
initialize | uninitialize | setDevice | setPort | closePort
AT_Audio_Get_HdmiRX_AudioFormat
AT_Audio_CSR_Get_Send_Non_Pcm_Data_On_off
AT_Audio_Send_Non_Pcm_Data
AT_USB_Get_SerialNum
DeviceOpener::EnableNonPcmDataByVendorSdk, force setNonPcmOnOff(1)
```

it passes `Qt6Core.dll` of `QLibrary` dynamic loading `RTICE_SDK_x64.dll` / `RTK_IO_x64.dll`, use SetupAPI to press `vid_`/`&pid_`/`-Audio` Find the device, and then use these functions `resolve` + call.

`avt_dshow_core.dll` with string `vid_07ca` and `gpid_2553`(VID/PID of GC553G2), and:

```
AudioWdmCaptureDevice::Initialize / BuildCaptureFilter / BuildCallbackFilter / BuildNullRendererFilter / ConnectGraph
AVerMedia Callback Filter | Null Renderer | Capture Filter
```

`AvtDShowAudioSampleStruct.h` There are only three items in the callback structure:`dwChannels / dwBitsPerSample / dwSamplingRate`. 

### 2.3 Data link

`AVerMediaMultichannelAudio.dll` import `avcodec-61 / avformat-61 / avutil-59`(FFmpeg 7.x) with `av_find_input_format`, and the string contains `spdif`, `av_probe_input_buffer2`, `av_read_frame`, `avcodec_receive_frame`, `obs_source_output_audio %lu %d %d`. 

Its activation sequence (source code `src/Win/AVerMediaAudioDShowInput.cpp`): 

```
Deactivate() → deviceOpener.StopChecking()
Activate() → deviceOpener.SwitchDeviceThenDetectAudioFormat(device name/path)
             → AudioDevice::ResetGraph / UpdateDevice / ConnectFilters / SetCallback / Start
             → deviceOpener.StartChecking() // Monitor the thread and restart when the source audio format changes.
OnAudioData(buf) → if (deviceOpener.IsAudioFormatNonPcm())
                       FfmpegAudioDecode::OnEncodedAudioData(buf) // spdif unpacking → AC-3/E-AC-3 decoding
                   else
                       (#if 0 dead code, output nothing)
```

Conclusion (high confidence, source code is directly readable):

1. After the card is switched to "non-PCM direct transmission", the USB audio endpoint sends out the **IEC 61937 encapsulated compressed bit stream**, not 6-channel PCM.
2. The plug-in relies on **software decoding** to restore AC-3/E-AC-3 to 5.1 PCM, and then sends it to OBS.
3. `StartChecking()` Description of existence: When the HDMI source is switched between PCM ↔ Dolby, **periodic re-switching** is required, not a one-time setting.

### 2.4 An uncertain point that must be measured (medium confidence)

The plug-in must be called in **every callback** `IsAudioFormatNonPcm()`(Read the HDMI RX audio format of the chip) Only then will I know whether the pile of bytes on hand is a compressed stream. If the DirectShow media type itself could differentiate, this call would be redundant.

**Corollary: The media type of the UAC endpoint after switching is most likely still 2ch/48k/16bit PCM, but the payload becomes bitstream. **

If this is true, it directly determines the implementation of Veyra (see 4.2). This is the most critical hypothesis to be tested in this investigation, and Section 8, Phase 0, is designed to eliminate it.

---

## 3. Hard border (from AVerMedia official FAQ, captured on 2026-09)

1. Supported models are only **GC553G2 / GC553PRO / GC575** (clearly stated in the warehouse README).
2. GC553G2 requires **Firmware V1.0.7.7 or higher**; GC575 requires `GC575FwUpdateTool_1.1.6.12`. 
3. **Source must output Dolby bitstream**. Official text: LPCM only supports 2.0, "support multichannel 5.1 (e.g., PS5, Xbox series X) while NOT support 5.1 LPCM". → **PS5 must be set to Dolby Digital / Dolby Atmos. If set to Linear PCM, you will still get 2.0. **
4. The official recommendation is to first see "Multichannel detected" in the Streaming Center, and then set the Audio to 5.1.
5. Multichannel 5.1 audio is typically not output when staying in the console menu.
6. What you get is **decoded 5.1 PCM**, and the Atmos object (JOC) is lost at this layer. If you want to retain the object, you can only go through the receiving end, which is another link (Veyra's `BitstreamAudioSink` Already available, but mutually exclusive with internal enhanced links).
7. Full Link Windows only.

---

## 4. Veyra current situation comparison

### 4.1 Already existing (can be reused directly without rewriting)

| ability | Location | state |
|---|---|---|
| DirectShow audio capture + three-state selection (auto/force PCM/bitstream priority) | `src/source/CaptureCardSource.cpp` | It has been implemented and has been tested in three modes of this machine (no bit stream type card) |
| Bitstream classification (AC-3/E-AC-3/TrueHD/DTS/DTS-HD) | `include/veyra/sink/BitstreamAudio.h` | Realized |
| IEC 61937 unpacking + FFmpeg decoding to float PCM + real channel count/sampling rate | `src/sink/BitstreamAudio.cpp` | Implemented; verified with real encoding fixtures for 6 channels and channel-by-channel amplitude |
| 6-channel capture negotiation, side/back mask, 10ms negotiation | `NativeCaptureSink` / `CaptureAudioSession` | Implemented (channel routing 1–8ch check) |
| Matrix downmixing, device hot plugging, endpoint loss recovery, and PCM stuck reconnection are not supported on the output end. | `CaptureAudioSession` / `AudioInputRecovery` | Implemented and returned |
| Shared processing map (not opening a separate audio link for capture) | `FrameSource → EnhanceGraph → FrameSink` | Realized |

### 4.2 Missing three (real engineering gaps)

**Missing 1: There is not a single line of code for cutting the card. **
The existing UI help text clearly says "The audio format of the device itself is not affected" - Veyra today never changes the audio mode of the capture card.

**Missing 2: Bitstream identification on 2ch PCM tag stream. **
The current bitstream branch is only taken when "the device ** enumerates the compressed media type **" (`classifyBitstreamSubtype(subtype.Data1)`: `0x92` / `0x2000` / `0x0A` / `0x10A` / `0x0C` / `0x08` / `0x0B` ...). If the corollary of 2.4 holds, the endpoints will only give `subtype=0x00000001`(PCM), then:

- `automatic`The mode will connect to PCM and play the AC-3 bit stream as PCM → **It is popping/noisy, not silent**;
- `Bit stream first`Mode also fails (it only picks compression subtypes and does not sniff PCM payloads).

→ An entry for "Sniffing IEC 61937 in PCM streams" is required. This sniffing cost is low because IEC 61937 is self-synchronizing: sync `F8 72 4E 1F` + 2 bytes data-type, FFmpeg `spdif.h` The definition of can be copied directly:

| data-type | meaning | Veyra corresponding decoder |
|---|---|---|
| `0x01` | AC-3 | `BitstreamKind::Ac3` |
| `0x15` | E-AC-3 (with DD+ Atmos carrier) | `BitstreamKind::Eac3` |
| `0x0B/0x0C/0x0D` | DTS type I/II/III | `BitstreamKind::Dts` |
| `0x11` | DTS-HD | `BitstreamKind::DtsHd` |
| `0x16` | TrueHD | `BitstreamKind::TrueHd` |

(current `unwrapIec61937()` Only for sync at the beginning of the buffer, the first sync will not be searched; when accessing, you need to add the step of "find the first sync and then align". This is an implementation detail, not a roadblock. )

**Missing 3: Reconfigure according to HDMI source audio format change. **
For AVerMedia `StartChecking()` Do this. Veyra has `AudioInputRecovery`, but that is "reconnect when the data does not come", not "change the decoding path when the source is switched from PCM to Dolby". On the real PS5, it is normal for the audio format to be switched between the menu/game. This is not a supplement. The experience is that "the sound is only heard when entering the game, and the sound is loud when returning to the menu".

**Existing but never verified on a real card**:`BitstreamDecoder` True capture card negotiation and long-term stability.`docs/WORKLOG.md` Written very clearly: "The native reference capture card has no bitstream type (device bitstream types=0), so this branch will not be triggered", "Bitstream negotiation and long-term stability of the real capture card: unverified". **This round cannot regard the passage of the local fixture as the passage of the real machine. **

---

## 5. Four routes

### Route A: In-process loading of AVerMedia precompiled components

Press absolute path in Veyra process `LoadLibraryExW` Load user's `avt_device_opener.dll`, called by its C++ exported class `VendorSdk` + `DeviceOpener`. 

- need:`avt_device_opener.dll`(Export `AVerMedia::VendorSdk` / `AVerMedia::DeviceOpener`), `Qt6Core.dll`(It has a hard dependency for `QLibrary/QDir/QString`), and the same directory `RTICE_SDK_x64.dll` / `RTK_IO_x64.dll`. 
- ABI risk: exported C++ classes, including `std::string` / `std::wstring` / `std::function` parameter. Must have the same ABI as it (MSVC, same `_ITERATOR_DEBUG_LEVEL`, same as STL version). Veyra is C++20/MSVC, **theoretically feasible but requires actual testing**; this is a typical brittle interface that "can run as long as it can run".
- Additional dependencies:`Qt6Core.dll` It is an LGPLv3 component, dynamic loading is compliant, but requires a license description; and it was found in the OBS directory today.
- Workload: small (one `VendorAudioSwitch` module + loading/downgrading logic).

### Route B: Just use Realtek SDK and write your own thin wrapper

jump over `avt_device_opener.dll`,direct `LoadLibraryExW` `RTICE_SDK_x64.dll`(It only depends on `RTK_IO_x64.dll` + KERNEL32, **No Qt dependency**), call:

```
AT_Audio_Get_HdmiRX_AudioFormat | AT_Audio_CSR_Get_Send_Non_Pcm_Data_On_off | AT_Audio_Send_Non_Pcm_Data | AT_USB_Get_SerialNum
+ Device positioning: setDevice/setPort/initialize/closePort/uninitialize
```

- Advantages: Get rid of Qt dependencies, and the dependency surface is minimal.
- Price: These are undocumented C exports with unknown signatures (`avt_device_opener.dll` The call site can be disassembled to push parameters, but there is no documentation). Requires reverse engineering + black box verification.
- Workload: Medium. Risk: Realtek SDK internally enumerates Media Foundation devices and uses the USB control channel; version differences may cause failure or require additional initialization sequences.

### Route C: Fully self-implemented device switching (reverse USB protocol)

Without introducing any third-party binary, reproduce the USB command of "let the card send non-PCM data" by yourself.

- Advantages: Zero third-party dependencies, the cleanest; in line with AGENTS.md's spirit of "move if open source is available, implement it yourself if not".
- cost:`RTK_IO_x64.dll` It is 5.6MB, and the protocol has no public documentation. It requires USB packet capture + a lot of differential experiments, and it must rely on a real machine (this time, the card is not even inserted). This is an independent project level work.
- Conclusion: **Not a first version route** unless A/B are disproven.

### Route D: Zero code changes (prerequisite lab)

Use the AVerMedia official software (Streaming Center's Audio 5.1 settings, or the OBS plug-in) to cut the card, and then let Veyra capture it directly to see what the endpoint becomes.

- This step does not require Veyra to write any code, but it does require adding a log/temporary sniff to Veyra (belonging to "Phase 1").
- For what it's worth: a one-time answer to the assumptions of 2.4 + whether the toggle state is maintained (only when the plugin exits `closePort/uninitialize`, **without** explicitly turning off non-PCM;`Streaming Center` Whether it is permanent or not has not been verified).

---

## 6. License and distribution (this is more difficult than technology)

| components | Authorization status | Meaning of Veyra |
|---|---|---|
| Plug-in source code (OBS source / FFmpeg decoding thread) | Repository LICENSE = GPLv2 full text;`src/plugin-main.c` The header is a template with "version 2 **or (at your option) any later version**"; spot-checked `AVerMediaAudioDShowInput.cpp`, `avt-win-audio-dshow-input.cpp`, `FfmpegAudioDecode.cpp` **without any license header** | GPL-2.0-**only** is not compatible with GPLv3, GPL-2.0-**or-later** is. The boundary is not clean → it must be clarified before moving (send an issue or contact `RD5@avermedia.com`). This is not formalism, it is the dividing line between whether the code can be pasted into the GPLv3 project. |
| `avt_device_opener.dll` / `avt_dshow_core.dll` | The warehouse only provides the header + precompiled DLL/.lib, **no source code**; the installer license page only provides the full text of GPLv2 | Belongs to "one more binary". Even if it is understood within the boundaries of the GPL, it should not be redistributed by Veyra; it can only be loaded according to the absolute path if it is already installed on the user's machine (same as `runtime_local` model) |
| `RTICE_SDK_x64.dll` / `RTK_IO_x64.dll` | Only in the installer, produced by Realtek, **there is no corresponding license file in the package** | Redistribution risk is highest. According to project rules: it can only be "used locally by the user + used within the process". To enter Release, you must go through Runtime Pack + manifest + explicit authorization by the user. |
| `avmcallback.ax` / `msvcr110.dll` | Same as above | Veyra doesn't need them:`avmcallback.ax` It is AVerMedia’s own DirectShow callback filter, and Veyra already has its own sink |

One additional compliance observation (not our business, but affects judgment): **AVerMedia distributes precompiled DLLs without source code in a GPLv2 repository, which itself is a compliance gap for them. ** We should not build our implementation on someone else's gap - this is the same thing as "proprietary runtimes must not be submitted to version control" in AGENTS.md.

---

## 7. My judgment (including where I may be wrong)

**Recommendation: Experiment with Route D first and use its results to choose between A and B; C will only be considered if A/B both fail. **

Reason (first principle): What Veyra lacks is not the "5.1 ability", but the authority to "let the card hand over the bit stream". The only implementation of this permission available today is someone else's binary. So what really needs to be evaluated is - **Are we willing to rely on a DLL with no source code, no documentation, and unclear license boundaries for a long time**?

Adversarial review, where I’m most likely wrong:

1. The corollary of **2.4 may be wrong**. If you switch to a non-PCM backend point, the media type will really change (such as `0x92`/`0x2000`), then the missing 2 will disappear directly. Veyra's existing "bitstream priority" mode may be usable directly, and the cost will drop from "medium" to "extremely low". → Therefore, stage 0 must be really done, and this document cannot be used as a conclusion.
2. **RTICE SDK may not be available independently**. If it requires signing/authorization/additional initialization of AVerMedia (`rtk_initialize` (something other than), route B will die directly, leaving only A.
3. **Switching to non-PCM may destroy normal stereo**. If the card no longer outputs 2.0 PCM in this mode, then "turn on 5.1" and "normally listen to the sound" will be mutually exclusive, and dynamic switching must be done according to the source format (corresponding to missing 3). This will affect Veyra's currently stable capture audio path, and the risk is not zero.
4. **Firmware Threshold**. If the user's card is < 1.0.7.7, there is no need to discuss anything later, and the firmware upgrade can only be done by the user himself.
5. **Don't use "I hear surround sound" as acceptance**. When AC-3 is wrong, it is often "sound but the positioning is messed up". Acceptance requires channel-by-channel independent pulse/silence testing (Veyra already has a 6-channel separation test fixture idea:`veyra_multichannel_tests` "Six independent channel tones, other channel leakage 0").

---

## 8. Phased verification plan (not implemented this time)

### Stage 0: No changes to Veyra, only external switching (the decision point is the most important)

Preparation: GC553G2 firmware ≥ 1.0.7.7; PS5 set to **Dolby Digital** (not Linear PCM); enter the game.

1. Install the official Streaming Center, follow the FAQ and set the Audio to 5.1; or install the OBS plug-in and activate the source.
2. Keep/exit the software and record separately: when Veyra connects to the capture card after switching `logs/veyra-app.log` inside `[capture-audio] mediaType=N ...` the enumeration result.
3. determination:
   - If it appears `0x92` / `0x2000` / `0x0A` / `0x10A` Equal compression subtype → **Route A/B only needs to be switched**, zero downstream changes (most optimistic).
   - If there are still only `0x00000001`(PCM), and 2ch/48k → going to phase 1, IEC 61937 must be sniffed in the payload.
   - If you cannot see both, or the card makes no sound → it means that the switch is not effective or the on-site software needs to be resident, re-evaluate.
4. Also record: whether it is necessary to switch again after unplugging and plugging the USB, whether it is maintained after restarting, and whether it automatically restores 2ch when switching back to Linear PCM.

### Stage 1: Only do "reading", no "writing" (no risk)

Add **read-only** diagnostics to the Veyra capture audio entry: do an IEC 61937 sync search for the first N buffers (`F8 72 4E 1F`), log according to data-type if hit, without changing any route selection. This step can prove whether the data is bit stream or PCM without affecting the existing PCM path.

### Stage 2: Decoding (official tools can still be used to cut cards)

Add fourth mode/automatic sniffing to capture audio: Hit IEC 61937 → Hand over `BitstreamDecoder` → Enter existing 5.1 pipeline. This step does not rely on the AVerMedia binary at all, just use their tool to cut the card for acceptance.

### Phase 3: Moving switching into Veyra (Route A or B, requires explicit user authorization)

according to `runtime_local` Mode: Absolute path to load what has been installed on the user's machine `avt_device_opener.dll`(A) or `RTICE_SDK_x64.dll`(B), called within the process, does not modify the disk file, does not re-sign, and does not enter the source code Git; when it fails, it only closes the 5.1 function, and the basic capture/playback/export is not affected. Added "recut according to source audio format changes" monitoring (corresponding to missing 3).

### Stage 4: Acceptance

Real card + real PS5/Dolby source, channel-by-channel positioning, pause/seek, long-term continuity, PCM↔bit stream switching, unplug and restore; items that have not been done are written as "not executed".

---

## 9. Unverified items (no claims allowed)

- The capture card is not connected, official software is not installed, firmware is not modified, and no real machine is run. **All hardware-related conclusions in this article come from binary/source code/official FAQ, not actual measurements on this machine. **
- Whether the UAC endpoint media type changes after switching: **Unverified (the most critical unknown of this article)**.
- Can Veyra run through the bitstream branch on real cards: **Unverified** (history clear). 
- Whether non-PCM mode affects normal 2.0 capture, whether it persists across reboots, whether it requires resident software: **Not verified**.
- `avt_device_opener.dll` Whether C++ exports can be properly loaded and called within the Veyra process: **Not verified**.
- RTICE SDK `AT_*` Function signature: **Not verified** (only name is known).
- Series 40/Other Models, Xbox, Switch, DTS Source: **Not Verified**.

---

## Appendix A: Orders and evidence of this actual execution

```text
# Identity and Hashing
Get-Item / Get-FileHash  AVerMediaMultichannelAudio-1.0.2-windows-x64-Installer.exe
innoextract --list / -d <tmp>        (Inno Setup 6.1.0, 9 files + tmp\LICENSE)
# PE analysis
python + pefile: import/export tables for all 6 binaries
ASCII/UTF-16 string extraction: avt_device_opener.dll / avt_dshow_core.dll / avmcallback.ax
# upstream
api.github.com/repos/AVerMedia-Technologies-Inc/obs-MultichannelAudio (+/git/trees?recursive=1)
raw.githubusercontent.com: README.md / LICENSE / buildspec.json / CMakeLists.txt / plugin-main.c /
  src/Win/avt-win-audio-dshow-input.cpp / src/Win/AVerMediaAudioDShowInput.cpp(+.h) /
  src/FfmpegAudioDecode.cpp(.hpp) / avt_*/include/*.h / cmake packaging script
# local machine
Get-PnpDevice (no AVerMedia device currently online, no match for VID_07CA)
rg logs\veyra-app.log: [capture-audio] Enumeration result is 0x00000001 PCM 2ch 44.1/32/22.05/11.025/8k + 48k/96k
# Downstream capability verification
src/sink/BitstreamAudio.*, src/source/CaptureCardSource.cpp, apps/veyra/ui/CapturePanel.cpp
C:\veyra-deps\ffmpeg-ps5-slices-source\libavformat\spdif.h (IEC 61937 data-type table)
```

This document only adds this file, and does not modify any source code, CMake, configuration or runtime files; it is not committed or pushed.

---

## Appendix B: GC553G2 user measured log analysis (2026-09-16)

**document**:`C:/Users/123/Desktop/5.1 channel.log` | 1,308,352 bytes | 4,254 lines
**SHA-256**: `226EBBBFE918187D57B8C5A16D1B971555D4230DBB279F6D9C2E15EE58383E74`
**Nature**: This is **Veyra's own log** (not an OBS log). The user states that this is "an attempt by GC553G2 users under the current software state". I only read and analyzed it, without changing the code, wiring, or reproducing it.

### B1 What actually happened this time

The video side is normal throughout: 3840×2160@30, P010, BT.2020+PQ (HDR in, HDR out),`received=1548 dropped=0`. The audio side tried 10 connections in chronological order:

| Time | Audio received | result |
|---|---|---|
| 13:03:13 | DirectShow standalone audio index 0 | 2ch/48k/16bit, `device bitstream types=0`; There is sound (peak value climbs to 0.336) |
| 13:04:50 | Video device built-in audio (−2) | **fail**:`audio output pin not found hr=0x80040216`, and then reconnect 7 times (epoch 2→8, about 24 seconds) |
| 13:05:15 | WASAPI (−3) | 2ch/48k/float32 with sound (peak 0.162) |
| 13:12:13 / 13:12:35 / 13:14:11 | WASAPI ×3 | **Mute all the time** (13:12:35→13:14:09, the peak value is always 0.00000 for 95 seconds) |
| 13:16:54 | WASAPI | Sound does not appear until 13:17:31 (peak value 0.165) |
| 13:18:31 | DirectShow independent audio index 0, **effective mode=bitstream first** | `device bitstream types=0` → Fallback to PCM as designed; with sound (0.168) |
| 13:18:56 | Same as above, **effective mode=forced PCM** | `device bitstream types=0`;With sound(0.108) |
| 13:19:23 | DirectShow independent audio index 2, **effective mode=bit stream first** | `device bitstream types=0` → Fallback to PCM; with sound (0.177) |

`0x80040216` Already in Windows SDK `vfwmsgs.h`(10.0.26100.0) Check:`VFW_E_NOT_FOUND`;this is Veyra herself `findAudioOutputPin()` Code returned when "no audio output pin" occurs.

### B2 What does this log prove?

1. **At this time, the GC553G2 was just a regular 2.0 channel USB audio device to Veyra. ** 4 DirectShow connections (index 0 ×3, index 2 ×1) all enumerate the same set of 15 PCM media types; ** No compression occurs (`0x92`/`0x2000`/`0x0A`/... ) type, nor any >2-channel type**.
2. **The "bitstream first" mode has actually been implemented** (it is the effective mode for the two connections at 13:18:31 and 13:19:23), and the result is that the device does not provide a bitstream type. So what's missing is not that "I haven't tried bitstream mode", but that the device doesn't give it anything to choose from.
3. **The sound is real**: DirectShow peaks 0.108–0.336 in each segment, not silence, nor constant clipping pops; the audio link itself (10ms negotiation, resampling, 20ms reserve, underrun=0) works fine on this machine.
4. **"Video device built-in audio" simply doesn't work for the GC553G2**: its DirectShow video filter has no audio output pin.
5. Consistent with the judgment in 4.2 of the text: **"Missing 1: Cheka" is the real blocking point**, not "Veyra lacks 5.1 ability".

### B3 This log does not prove anything (key)

1. **Unable to confirm `audioIndex=0` / `2` Which physical device is it. ** Veyra's `binding=separate` Only write the index and tag, **do not write the device name**; the capability tables of index 0 and index 2 are exactly the same (they may be two endpoints of the same card, or they may be other devices). → In this experiment, there is no evidence to close the loop on "whether the audio collected is from this card".
2. **Unable to confirm whether AVerMedia side switching took effect at that time. ** There is no trace of the Streaming Center / OBS plug-in in the logs. If the switch was not done, this time I tested it in the default 2.0 mode.
3. **Cannot distinguish between "not cut" and "cut but the media type remains the same". ** According to the inference in 2.4 of the main text, switching may not change the DirectShow media type, but only change the load. There is only one way to tell the difference: do IEC 61937 sniffing of the first few buffers in Veyra (Section 8, Phase 1). We don't have this capability today, so **this type of log cannot answer the 5.1 question**.
4. There is no way to tell whether the PS5 was outputting Dolby or Linear PCM (AVerMedia officially requires Dolby).

### B4 incidentally exposed two real flaws (not related to 5.1, but should be fixed)

1. **The log does not contain the audio device name**. It is impossible to locate which endpoint is used when the problem occurs. It is recommended to print FriendlyName or endpoint ID (truncated) at DirectShow / WASAPI bindings.
2. **"Video device built-in audio" fails and enters a meaningless reconnect loop**: the pin does not exist is a **static** fact, but `capture-audio-reconnect` Treat it as a "PCM stall" and retry 7 times (epoch 2→8) at 13:04:50→13:05:14, each time `Stop`+Rebinding+ also failed, and 21 lines of logs were flushed. It is recommended to `VFW_E_NOT_FOUND` Classify as "Not supported by this device", stop retrying and give a clear prompt on the UI.

### B5 Next step (specific actions for this user)

Do it in order, leaving a log for each step:

1. Confirm the audio device name corresponding to the card in the capture panel (copy down `[DirectShow] <name>`), and confirm that GC553G2 firmware ≥ V1.0.7.7.
2. Change the PS5 audio output to **Dolby Digital** (not Linear PCM) and enter the game (the menu usually doesn't come out of 5.1).
3. Open Streaming Center, confirm "Multichannel detected", set Audio to 5.1; **leave it running**, and then use Veyra to connect the capture card's independent audio device (**do not** select "video device built-in audio").
4. For the capture audio mode, select "Bitstream Priority" and connect once.
5. Capture a log in each of the two states: (a) Streaming Center is on and 5.1 has been switched; (b) After Streaming Center is turned off (verify whether the status is maintained).
6. After getting the log, I only looked at one thing:`device bitstream types=` Whether it is non-zero. If it is still 0 → it means switching does not change the media type → go directly to stage 1 (add sniffing) of section 8 of the main text, otherwise continue decoding according to stage 2.

### B6 Impact on the conclusion of the text

- The conclusion of Section 0 of the text remains unchanged and is strengthened by this actual measurement: **Under the current software state, Veyra only gets 2.0 PCM from GC553G2. **
- Text 4.2 "Missing 1" = **Confirmed as a choke point**; "Missing 2" and "Missing 3" have not yet been verified.
- New prerequisites: **Two diagnoses of "device name log + payload sniffing" must be completed first**, otherwise subsequent actual measurements will still not be able to determine.
- The unverified items are still the same: **Real machine 5.1 has not been successfully tested yet**.
