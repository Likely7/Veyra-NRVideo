# AVerMedia 5.1 capture switch: implementation and verification

## 2026-09-18 Final decision

The user decided that the AVerMedia project was over and would no longer be developed as a to-do project. Verified product fixes have been merged into main with 1.4.1. Quarantine remaining diagnostic tools are `8819ca8` Separate archives, tags `checkpoint/avermedia-closed-20260918`; It has not been incorporated into the product, and no new construction or real card verification conclusions have been added. The following retains historical evidence. The end of the mission does not mean that all 5.1 models of AVerMedia have been accepted.

Date: 2026-09-17
Branch:`codex/avermedia-51-switch-20260917`(Independent worktree `out/worktrees/avermedia-51`,based on `6119a7d`)
Upstream research: [`AVERMEDIA_5P1_CAPTURE_FEASIBILITY_2026-09-17.md`](AVERMEDIA_5P1_CAPTURE_FEASIBILITY_2026-09-17.md)

Goal: Let Veyra also get 5.1 from GC553G2 / GC553PRO / GC575 - that is, add AVerMedia's OBS plug-in
Do the actual step yourself instead of writing another feasibility analysis.

---

## 1. What did you do?

### 1.1 New modules:`include/veyra/source/AverMediaAudioSwitch.h` + `src/source/AverMediaAudioSwitch.cpp`

Load the manufacturer component that has been installed by the user according to the absolute path, and call the exact same entry point as the OBS plug-in:

```
Qt6Core.dll (OBS bin\64bit) -> Preloading to avoid relying on PATH guessing
avt_device_opener.dll -> LoadLibraryExW + 13 modified name exports
  AVerMedia::VendorSdk(dataDir) -> initialize()
  AVerMedia::DeviceOpener       -> SetVendorSdk() -> SwitchDeviceThenDetectAudioFormat({name,path})
                                -> IsAudioFormatNonPcm() -> StartChecking()
  VendorSdk::getAudioFormat() -> The only credible success criterion (see 1.3 for the reason)
```

- **Do not distribute any third-party binaries**: Components are only loaded from the user's own installation directory; if not found, they are silently downgraded, and basic playback/capture/export is not affected.
- Discovery order: environment variables `VEYRA_AVERMEDIA_COMPONENT`(Diagnostic Coverage) → `HKLM\SOFTWARE\AVerMedia\OBS_Plugins\AVerMediaMultichannelAudio\Path` → `%ProgramFiles%\obs-studio`. 
  All three sources require the same directory layout (`obs-plugins\64bit\avt_device_opener.dll` + `data\obs-plugins\AVerMediaMultichannelAudio\RTICE_SDK_x64.dll` + `RTK_IO_x64.dll`). 
- Foreign code may throw a C++ exception or trigger SEH: the call is split into "POD-only" `__try/__except` caller + outer layer `catch(...)`", any failure will become a log, and the capture process is not allowed to be taken away.
- `stop()` Idempotent; DLL intentionally **not** `FreeLibrary`(Its monitoring thread is not safe for the Qt runtime to unload at the end of the process).

### 1.2 Access the capture source:`src/source/CaptureCardSource.cpp`

- Arm the switch before creating the audio graph (the media type enumeration must see the switched state):`configure()` → `applyVendorAudioSwitch(name,path)` → again `connectDirectShowAudio()`. 
  Only for DirectShow independent audio devices, and the device path contains `vid_07ca` Just tried; the WASAPI endpoint with "Video Device Built-in Audio" doesn't work.
- `binding=separate ...` Log added `device="<friendly name>"`: This is the most missing information in the last review (it was impossible to confirm which endpoint index 0/2 was at that time).
- Embedded audio pins are not present (`VFW_E_NOT_FOUND`) is judged as **statically unavailable**: no longer retry every 5 seconds (the last field log idling was 7 times, 20 seconds, and 21 lines of noise).
- `close()` Turn off the switch.

### 1.3 Why use `getAudioFormat` When success criterion

`SwitchDeviceThenDetectAudioFormat` return `void` And it swallows errors internally, and only it itself will print failure information.
and `vendor initialize/setDevice/setPort/AT_Audio_Send_Non_Pcm_Data` The return values of are discarded internally,
The only interface that can confirm "really talking to the card" is `AT_Audio_Get_HdmiRX_AudioFormat`: 

```cpp
if (!formatOk) { state=Failed; detail="card not reached: getAudioFormat ret=..."; return false; }
```

The chip returns **20 (0x14)** to indicate that the HDMI source is sending non-PCM (Dolby); other values indicate PCM.
Note that this is the current format of the source, not "armed or not" - it's still PCM when the user is in the menu.

### 1.4 Read-only carrier probe:`sink::Iec61937Probe`

**Why you need it**:`chipFormat=20` It only shows that "the source is developing Dolby", it cannot distinguish between the following two completely different status quos--

- Switching **does not take effect**: the card still decodes Dolby into 2.0 PCM and sends it out (the normal sound heard by users today);
- The switch takes effect: the card stuffs the bitstream into a media type that still calls itself PCM (the manufacturer plug-in relies on "asking once per callback"
  `IsAudioFormatNonPcm()`" to judge, indicating that the media type itself does not carry this information).

In these two cases `device bitstream types` Both may be 0, and you can’t tell them apart with your ears (the latter is noise, the former is normal game sound).
The only reliable difference is in the bytes themselves: the IEC 61937 burst header is self-synchronized.

So a new small probe is added, hung on the existing PCM callback, **read-only, no redirection**:

- sweep `F8 72 4E 1F` → Read data-type and payload length → Require **at least two bursts of the same type** to determine;
- The upper limit is 1 MiB, and the decision will stop; only an 8-byte tail is retained across callbacks (to handle the case where the header is cut off);
- Write one line of log once the decision is made, and no longer participate in any logic.

By the way, make the data-type mapping into a testable pure function `classifyIec61937DataType()` (0x01 AC-3 / 0x15 E-AC-3 /
0x0B–0x0D DTS / 0x11 DTS-HD / 0x16 TrueHD), which will be reused directly in the next step of actual wiring.

**What this step intentionally doesn't do**: don't reroute the bitstream for decoding. That audio path just went through 20 ms reserve, 10 ms negotiation,
Underload/drift repair, blind modification without a real card is equivalent to replacing the field problem with a new one. Get the facts first.

---

## 2. Actual measurement evidence (all from this machine, can be reviewed)

### 2.1 Build

```
out\worktrees\avermedia-51\out\build-avermedia-51.cmd        exit 0
(CMake presets x64-release + Ninja, DLSS SDK/FFmpeg/clip-tools point to C:\veyra-deps with third_party_local of main checkout;
  RemotePlay=OFF to improve isolation build times - this difference from release builds must be reviewed separately)
Log: out\worktrees\avermedia-51\out\build-7.log (213 targets)
```

### 2.2 Comparison between exported name list and real binary

```
python + pefile comparison avt_device_opener.dll (1.0.2, SHA256 100A3D2E...82F1) export table:
required exports present: 13 / 13
```

That is to say, none of the modified names in 1.1 is guessable.

### 2.3 Unit testing (no hardware, no OBS)

`tests/unit/AverMediaAudioSwitchTests.cpp` → `veyra_avermedia_switch_tests.exe`

Bare metal (this machine does not have OBS plug-in installed):
```
ok   vid_07ca path is recognised
ok   uppercase VID_07CA is recognised (case-insensitive)
ok   a non-AVerMedia device is rejected
ok   an empty path is rejected
ok   a WASAPI endpoint id is rejected
note component not installed on this machine (expected on a bare test host)
ok   locateComponentRoot returns empty when absent
ok   apply() reports failure when the component is absent
ok status marks the component as absent / DLLs not loaded / There are reasons to remember
ok   status state is Unavailable
ok   stop() leaves the helper inactive
ok   destructor after stop() is safe
PASS (0 failures)
```

### 2.4 Use **real components** to run through the loading chain (the most valuable one this time)

Spread the real files extracted from the installation package into the same directory structure (`%TEMP%\averma-fake-component`), and put a ready-made
`Qt6Core.dll`(6.8.3.0, from other software on this machine, only for local verification, no deliverables are included), then
`set VEYRA_AVERMEDIA_COMPONENT=...` Run the same test again:

```
DeviceOpener::SwitchDeviceThenDetectAudioFormat, closePort ret: 0
SetupDiGetDeviceInterfaceDetail: 1 / Not found the device × N (this machine has no plug-in card)
serialNumber:
uvcName: USB3 Digital Audio (the structured parameters we passed in were read correctly)
Fail to open COM1 (manufacturer’s own secret path)
ok   located component provides avt_device_opener.dll
note apply() with component present returned 0: card not reached: getAudioFormat ret=5
PASS (0 failures)
```

This proves four things at the same time:

1. Qt preload + `LoadLibraryExW` The path strategy works (the same DLL would fail with 126 before just adding Qt, see below);
2. All 13 exports were parsed successfully at **runtime**;
3. handwritten `DeviceOpenerParam{std::wstring name; std::wstring path;}` The ABI image is read correctly by the real component (it prints out the `uvcName`); 
4. When there is no card, it is a **clean failure**: the process does not crash or hang.`getAudioFormat ret=5` It is the signature of "component is present, card is not present", and our return value truthfully reports 0 (false).

Control experiment (without Qt):
```
LoadLibraryExW(avt_device_opener.dll) -> failed, err=126 (ERROR_MOD_NOT_FOUND)
LoadLibraryExW(RTICE_SDK_x64.dll) -> Success (RTK_IO_x64.dll is in the same directory, resolved by DLL_LOAD_DIR)
```

### 2.5 Short test of project delivery

```
powershell -File scripts/gates/delivery.ps1 -Root <worktree> -BuildDirectory <worktree>\out\build
DELIVERY SHORT GATE PASS   (exit 0)
logs\delivery\084be258e4834f7d958efa997a0b40c1\result.json
```

### 2.6 Carrier probe single test

`tests/unit/Iec61937ProbeTests.cpp` → `veyra_iec61937_probe_tests.exe`(all 21 items passed):

```
ok data type 0x01/0x15/0x0B/0x0C/0x0D/0x11/0x16 is mapped correctly
ok   an unknown data type is rejected / data type 0 is rejected
[capture-audio-carrier] IEC 61937 detected on the PCM-labelled carrier: dataType=0x15 (E-AC-3/DD+) bursts=2
ok   two E-AC-3 bursts conclude the probe / are reported as IEC 61937
ok   a partial header alone does not conclude the probe
ok bursts split across two feeds are still detected ← head cut off
ok   unknown data types are never accepted as a bitstream
ok   the probe reaches a verdict within its scan budget
ok a single burst followed by PCM is rejected ← Counterexample: hitting sync by chance does not count as evidence
ok   64 KB of PCM does not conclude the probe
PASS (0 failures)
```

After the probe is changed, the rerun short test will still be PASS:`logs\delivery\427e950eeb6f4db5b0b2273d9be87139\result.json`. 

---

## 3. How to accept the user side (this is the only step that has not been completed yet)

1. Install the AVerMedia Multichannel Audio component on the machine (it has been used in OBS, indicating that the component and firmware are satisfactory).
2. Set the PS5 output to **Dolby Digital** and enter the game (the menu generally does not appear in 5.1).
3. Use Veyra to connect the **independent audio device** of the capture card (do not select "Built-in Audio of Video Device", that card does not have built-in audio pins),
   For the capture audio mode, select "Auto" or "Bitstream Priority".
4. Look at this line in the log `[capture-audio-vendor]`: 
   - `non-PCM switch armed ... chipFormat=20 nonPcmNow=1` → The switch takes effect and the source is sending Dolby;
   - `chipFormat=<Other>` → The component is running but the source is not Dolby;
   - `card not reached: getAudioFormat ret=5` → No card inserted/occupied by other software;
   - `not installed` → The component was not found (environment variables can be used to point the way).
5. look `[capture-audio-bitstream] device bitstream types=?`: 
   - **Not 0** → After switching the card, the media type is really changed. The existing "bitstream priority" link is directly used. 5.1 is available immediately, and we call it a day;
   - **Still 0** → See next line.
6. look `[capture-audio-carrier]`: 
   - `IEC 61937 detected ... dataType=0x15 (E-AC-3/DD+)` → The switch takes effect, the payload is indeed a bit stream,
     The media type has not changed. At this time, the sound will be the noise of "bit stream when PCM is played"; the next step is to convert this verified byte stream
     receive existing `BitstreamDecoder`(The code location and judgment conditions have been clarified, and the changes are small and testable).
   - `no IEC 61937 burst in the first N bytes ... treating it as linear PCM` → Switching does not change the load,
     What you hear is still normal 2.0, which means the card has not been switched under this firmware/setting.

These three lines of logs are the answer to the only question that cannot be answered locally this time - there is no card on this machine and no 5.1 source.
No matter which branch you fall on, you no longer need to rely on "whether it sounds right" to judge.

---

## 4. Unverified/known limitations (no ambiguity)

- **Real card not accepted**: This machine does not have GC553G2,`SwitchDeviceThenDetectAudioFormat` It ends when it reaches "Device not found";
  It has not been observed whether the card is actually switched to non-PCM and whether the media type of the endpoint changes after the switch.
- **The carrier probe only gives conclusions and does not change the path**: it does not send the bit stream for decoding. In the section "Switching takes effect but the media type remains unchanged",
  The user will hear noise - it is a known and deliberately maintained state in order to nail down the facts with a single log line first.
- **Only verify component loading and calling**:`initialize` The final real device interaction,`StartChecking` The behavior of threads under long-running conditions has not been verified.
- **Exit non-restore mode**:`stop()` Only `StopChecking` + `closePort/uninitialize`, not tuned `setNonPcmOnOff(0)`
  - This is consistent with vendor plug-in behavior (it also does not restore). The side effect is: if you later use software that does not have plug-ins installed to capture the same endpoint,
  You may hear PCM noise in the bit stream. Whether or not to restore when shutting down will be decided after waiting for the results of the real machine.
- **No UI switch**: Currently "Auto-arm on detection of presence of AVerMedia device + component". If you need to turn it off on demand in the future, just add a setting item.
- **Manufacturer's own logs go to stdout**:`avt_device_opener.dll` Print directly when log handler is not installed
   (`Not found the device`, `Fail to open COM1` wait). Didn't answer `SetLogHandler`, because its parameters are
  `std::function`, the risks of constructing ABIs across DLL boundaries outweigh the benefits. These lines will appear in the console and not in the Veyra log file.
- **Isolated build RemotePlay=OFF**: The verification build of this branch turns off RemotePlay; a full build consistent with the release is required before submission.
- **Not applicable to all AVerMedia cards**: This module is `vid_07ca` Whether or not 5.1 is actually supported is determined by the card and firmware;
  Officially, only GC553G2 / GC553PRO / GC575 are listed (GC553G2 requires firmware ≥ V1.0.7.7), and the source must be Dolby bit stream, which does not support 5.1 LPCM.

---

## 5. Modify files

| document | Notes |
|---|---|
| `include/veyra/source/AverMediaAudioSwitch.h` | New module interface |
| `src/source/AverMediaAudioSwitch.cpp` | Discover/Load/Invoke/Downgrade/Stop |
| `src/source/CaptureCardSource.cpp` | Arm the switch before mapping; record the name of the audio device; no longer retry if the embedded pin fails statically |
| `include/veyra/source/CaptureCardSource.h` | New `applyVendorAudioSwitch` statement |
| `tests/unit/AverMediaAudioSwitchTests.cpp` | Hardware-less unit tests (14 items) |
| `CMakeLists.txt` | New source files + test targets |

No SDK/DLL/model/user configuration submitted;`third_party_local`, `runtime_local`, `loop\local` In an isolated worktree
It is a **directory join** (read-only reuse of local dependencies checked out by the main one) and does not participate in version control.

---

## Appendix C: User actual measurement log review (2026-09-17) and repair

log:`veyra-app(8).log`(1,472,697 bytes, 4104 lines, SHA256 to be added), the first real machine run of the isolation test package.

### C1 Conclusion: This time **no function was detected**, it was my recognition logic that blocked it out.

The 6 DirectShow connections in the log are all in the same line:

```
[capture-audio-vendor] skipped: not an AVerMedia capture device (device="")
```

`device=""` is empty - and that row `binding=separate ... device="0040..."` What is typed is a string of hexadecimal numbers.
After decoding it is:

```
@device:cm:{33D9A762-90C8-11D0-BD43-00A0C911CE86}\wave:{C25BCE96-8C5E-4894-8ED1-092A0D29FDA5}
```

Right now `pathTag(selection.audioPath)`:** DirectShow moniker for this card's audio device is not available at all `DevicePath` property**,
What Veyra saves is the class manager display name, which does not contain `vid_07ca`. The access condition for the switch is exactly "the path contains vid_07ca".
So all 6 times were skipped directly - **the switch was not issued even once**,`device bitstream types=0` and
`no IEC 61937 burst` They are all just the natural result of "not cutting".

By the way, there are two self-exposed shortcomings:
1. That's OK `binding=separate` The format string has only 3 placeholders but 4 parameters are passed.`device=` Type the path instead of the friendly name
   (The "Enter device name into the log" that I wanted to add in the last round did not actually take effect);`audioPathTag=0` It is also a misaligned parameter left over from history.
2. Because the access failed, there was no record in the log whether "the component was installed or not."

### C2 This actual measurement still provides three valuable facts

1. **The audio device is indeed that card**: 15 PCM media types enumerated (including 8-bit/11.025k/8k) + 48k/96k,
   It is exactly the same as the fingerprint of the local GC553G2 (one index 0 and one index 2, the fingerprint is the same).
2. **The sound is real**: Multiple session peaks 0.17–0.33 (to 0.81 at 11:07), indicating that the game audio is delivered normally,
   It's not silence, nor is it bit stream noise like PCM.
3. **The user tried all three connection methods**: DirectShow independent device, WASAPI (-3), and video device built-in audio;
   Both DirectShow and WASAPI can produce sounds and behave as expected.

### C3 repair

1. **No longer relies on DirectShow path to identify devices**: New `AverMediaAudioSwitch::findUsbFunctions()`, 
   Use SetupAPI to press `KSCATEGORY_AUDIO` / `KSCATEGORY_CAPTURE` Enumerate device interfaces, single out `VID_07CA` of
   USB function, put the **real interface path** (`\\?\usb#vid_07ca&pid_2553&mi_02#...#{guid}`) Feed the manufacturer components--
   It originally only extracted from the path `vid_`/`&pid_` Two tokens. If you can’t get these two tokens, you can’t do anything.
   When the interface class enumeration fails, it degenerates into the instance ID (lowercase, backslash conversion `#`), can still hold these two tokens.
   All candidates (instance ID / friendly name / interface path) are logged.
2. **Fixed device name log**: format strings are aligned with parameters,`binding=separate` Now prints the real DirectShow friendly name
   (Both forms of stable path and serial number are parsed).
3. **Component status is always visible**: Even if device recognition fails, the log will write what was found in the device tree.

### C4 native verification

```
veyra_avermedia_switch_tests: PASS (0 failed)
  note vid_07ca functions on this machine: 0 ← There is no card in this machine, as expected
  note vid_ devices on this machine: 2
  note of those: interfacePath=2 friendlyName=2 ← Interface class enumeration does get the real path
  ok   every path handed to the vendor carries the vendor token
  ok   the composite audio function is preferred over the camera functions
delivery short test: PASS (logs\delivery\ac2283ab2a9d4f9e90738120ad79aada\result.json)
```

### C5 environmental pit (record once to avoid repeated stepping)

Isolate worktree initially put `runtime_local` A **directory connection** is made pointing to the main checkout.`applicationRoot()` will start from exe
Go up and find the first one containing `runtime_local` directory, so the two sessions share the same UI settings/defaults: access control
`--smoke-color` Therefore, a false failure occurred (shared state drift). Change it to "hard link runtime only, no shared state file" and then run again.
PASS. Isolated workspaces can share binary dependencies, but not state.

---

## Appendix D: Second real machine log (5.1.log) and repair

### D1 made great progress this time: the card was recognized

```
[capture-audio-vendor] device tree: instance="USB\VID_07CA&PID_2553&MI_02\9&249B832B&0&0002" friendly="Live Gamer Ultra 2.1-Audio"
[capture-audio-vendor] device tree: instance="USB\VID_07CA&PID_2553&MI_00\9&249B832B&0&0000" friendly="Live Gamer Ultra 2.1-Video"
[capture-audio-vendor] using device-tree audio function instance="USB\VID_07CA&PID_2553&MI_02\..." for selected device="HDMI/Line In (Live Gamer Ultra 2.1-Audio)"
[capture-audio-vendor] non-PCM switch unavailable ... componentFound=1 dllsLoaded=1 detail="card not reached: getAudioFormat ret=5"
```

The device tree took effect (the r2 fix went in the right direction) and the components loaded, but the SDK failed to talk to the card.

### Two clues given by D2 disassembly

1. **name**:`DeviceOpenerParam::getDeviceSwitchParam` There is `-Audio` / `-Video` Two constants - it takes
   in the name `-Audio` Replace with `-Video` Go find UVC equipment. What we passed at that time was the DirectShow endpoint name.
   `HDMI/Line In (Live Gamer Ultra 2.1-Audio)`, after replacement, it becomes
   `HDMI/Line In (Live Gamer Ultra 2.1-Video)`, and the real video function is called `Live Gamer Ultra 2.1-Video`
   -- **Not right**. Now use the device tree instead `Live Gamer Ultra 2.1-Audio`. 
2. **Path**: Similar functions are looking for `\\?\` Prefix with `#{` Delimiter; the real interface path we pass
   `\\?\usb#vid_07ca&pid_2553&mi_02#...#{...}\global` With both at the same time, the **direction is right**.

### D3 repair in this round

1. **Connected to the manufacturer’s own log** (`DeviceOpener::SetLogHandler`, with SEH/Exception cover): It will appear in the next failure log
   `vendor: DeviceOpener::OpenDevice, SDK setDevice ret: N` This type of line directly indicates which step was rejected.
   Verified natively with real components: these lines do go into Veyra logs (`vendor: DeviceOpener::OpenDevice, devicePath: ...`
   `vendor: DeviceOpener::OpenDevice, SDK setDevice ret: 4`). 
2. **Supplementary `initialize()` 1 second wait afterwards**: Vendor plugin fixed after initialization `Sleep(1000)` Just take action,
   Also when dismantling `closePort → Sleep(1000) → uninitialize`. We originally cut the card immediately after initialization - this is the most suspicious
   The failure reasons have been aligned according to the manufacturer's rhythm.
3. **Try one more function within the same connection**: When the audio function is rejected, it will automatically use another USB function of the card to try again (no need to make an extra trip).
4. The name is uniformly taken from the device tree. `...-Audio`, and also retain the DirectShow name in the log for comparison.

### D4 native verification

```
veyra_avermedia_switch_tests: PASS (the vendor: line can be read when the real component is present, and getAudioFormat ret=5 when there is no card)
veyra_iec61937_probe_tests: PASS
delivery short test: PASS (logs\delivery\7028a66ae7b24f6581993ac60de9dafc\result.json)
```

Still not verified: actual switching results on real cards. The r3 package has self-certified everything that can be self-certified, and the remaining step can only be answered by a machine with a card.
