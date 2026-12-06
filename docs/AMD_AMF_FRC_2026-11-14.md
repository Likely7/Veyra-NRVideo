# AMD AMF FRC frame generation access (2026-11-14)

The user first confirms that the "A card video frame generation" he is looking for is AMD AMF FRC, and then says "Start accessing".

- **Branch**:`claude/amf-frc-20261114`, stacked on `claude/fsr4-ml-rx9000-20261114` (`f1cd59c`), both of which have not yet been merged into main.
- **Directory**: The working tree, build, tests, logs, reports, and tmp all use task directories with the same name.
- **Scope**: Only on this machine, no main, no push, no release.

## What is AMF FRC?

AMF FRC is a video frame rate conversion component in the AMF runtime library that comes with the AMD driver:

- **File**: The calling entry is `System32\amfrt64.dll`, implemented in the driver. The runtime version of the native graphics driver 32.0.21042.62 is 1.4.37.
- **Components**:`AMFFRC`, the header file is `components/FRC.h`. 
- **SDK**: AMF SDK v1.5.3, submitted `57ee0cfb`, MIT License.
- **Hardware Requirements**: The official document does not mention which graphics cards are supported, so actual testing is required.

This time only the SDK header files were downloaded:

- **Source**: GitHub `GPUOpen-LibrariesAndSDKs/AMF` of `amf/public/include` Table of contents.
- **Size**: 57 files, approximately 0.6 MB.
- **Storage**:`deps/amf-sdk-1.5.3-20261114`, with license and file-by-file SHA256 (`SOURCE.json`). 
- **Package included**: The runtime library is not packaged with Veyra, but uses the AMD driver installed by the user.

## Feasibility test (native AMD graphics: Ryzen 7000 integrated Radeon, RDNA2, 2 CU, no display output)

The test procedure is `reports/claude-amf-frc-20261114/amf_frc_probe.cpp`. The method is to build your own D3D12 device, follow AMF's D3D12 fence convention, and send AMF FRC a white square that moves right every frame.

- **Initialization**: AMF runtime 1.4.37 (header file 1.5.3), initialization successful by runtime version, FRC component `Init` About 0.27–0.32 s.
- **Basic behavior** (1080p RGBA8, no reference to the next frame): Every time a frame is sent, an output is immediately retrieved. Starting from frame 3, the position of the square in the output is exactly the midpoint of the two frames before and after. For example, the center of the square in frame 3 is at 157, and in frame 2 at 127, the output is 142.
  - The output of frame 0 is the original image (without the previous frame).
  - The output of frame 1 during the first run repeats frame 0, which is a warm-up.
- **CPU time**:`SubmitInput` About 0.01 ms;`QueryOutput` About 0.5–2.6 ms, before the GPU is finished. Only the first 3 frames of the first run were blocked for 65–233 ms (warm-up), and the first frame of subsequent runs was about 9–11 ms.
- **GPU time consuming**: About 16 ms from sending to when we copy it back (original resolution motion search). Switching to performance mode is about 11 ms, 720p is about 8.5 ms. This is a figure for 2 CU core graphics and does not represent AMD independent graphics.
- **Format**: RGBA16F (HDR scRGB) and RGB10A2 both run, and the midpoint is equally correct.
- **Refer to the next frame**: After opening, the output is one pair late (the output of the 4th frame is the midpoint of the 2nd and 3rd frames), which is consistent with the "one more frame delay" mentioned in the document, so it is not used.
- **Fence Convention**: The convention in the AMD example works. A fence is hung on each map, and the final value to be waited for is recorded on the fence. Whoever runs out adds one and sends a signal. The measured fence value of the output map increases by 3 every frame.

## Access design

### rear end

`gfx::AmfFrcBackend` Each real frame is divided into four steps:

1. In the command list of the real frame, copy the enhanced picture into one of the 4 input maps dedicated to AMF.
2. After this list is submitted, the fence value of this map is increased by one according to the AMF convention and a signal is sent. `SubmitInput`,and `QueryOutput` Retrieve intermediate frames.
3. Let our queue wait for the AMF to output the map's fence before the new list, and then copy the intermediate frames to the map's frame generation buffer.
4. After submission, add one to the fence value of the output map and send a signal, and then return this frame to AMF.

There is no CPU or GPU in the whole process, only queue waiting. The queue will wait for AMF to finish reading before using the same input texture next time.

### Modes and Parameters

- **model**:`FRC_ONLY_INTERPOLATED`, without referring to the next frame. Referring to the next frame will be delayed by one more frame, and the output will be one pair later, which does not comply with the convention of frame generation "midpoint of the previous pair".
- **Others**: Mix two frames at uncertain points and do not display corner markers.
- **Search gear**: Use SUPER for 1440p and above, and HIGH for the rest. APUs with less than 2 GB of dedicated video memory use reduced resolution motion search, which is AMD's recommendation.

### Access rendering

The connection method is the same as VFG:

- Copy in the real frame list;
- GPU timing starts from copying and ends when copying back, so the time on AMF’s own queue is included;
- History reset (jump, start broadcast, skipped pairs) first `Flush` Clear the AMF history and this pair will not show generated frames;
- Only supports 2X and does not require Veyra's optical flow, so no optical flow session is opened.

### Settings and interface

- Add backend `FrameGenerationBackend::AmdFrc = 6`. 
- The menu name is "AMD FRC · Video frame generation · 2X". It is only optional on AMD graphics cards and there is an AMF runtime library in System32; other graphics cards display "requires AMD graphics card (the driver comes with the AMF runtime library)".
- In node mode it is `amdfrc-fg`. 
- The status bar displays "AMD FRC".
- The Components page lists the locations of the AMF runtime libraries.
- Preset and session files accept new values.
- Export is available.
- If the activation fails, the frame generation will be closed and the reason will be prompted; if the switching fails during playback, the previous set of parameters will be restored.
- It will not be automatically selected as the default, and the default frame generation of the new and old configurations will remain unchanged.

### Vocabulary and construction

- **Thesaurus**: 5 new items, 2879 items in total, 0 missing translations, 0 placeholder questions.
- **Build**: Added CMake variables `VEYRA_AMF_SDK_ROOT`, this backend is compiled to be unavailable when the header file is not found.

## Problems encountered in implementation

1. **In the program directory `D3Dcompiler_47.dll`**
   - **Phenomena**: After entering the Veyra process, the FRC `Init` Return AMF_DIRECTX_FAILED.
   - **Cause**: Turn on AMF's own trace log (environment variable `VEYRA_AMF_TRACE`), we see that AMF uses `d3dcompiler_47.dll` of `D3DReflect` Read the built-in D3D12 shader and load this file by name. There is a version of Qt 6.3.9600 (Windows 8.1 era) in the Veyra program directory. It cannot read these shaders and returns E_NOINTERFACE. The copy in the system directory is 10.0.26100 and can be read.
   - **Fix**: Before AMF initialization, if this file has not been loaded in the process, load the system copy first according to the system directory. Log a warning if a copy elsewhere has been loaded.
   - **Untouched**: The Qt files included in the package have not been changed.
2. **Input map status**: After AMF finishes reading our input map, it will leave it in the "shader read" state and record this status on the map. Before copying, you must convert according to the recorded state, and then write back the new state after copying, otherwise the D3D12 debugging layer will report an error. Debug layer 0 error after fix.
3. **Performance mode at small resolution**: Reduced resolution motion search returns the previous frame as it is at 640×360, and normal above 960×540. So only use performance mode if you have a low-power graphics card and the resolution is no less than 720p, and search at the original resolution for the rest.
4. **First frame after initialization**: The first frame interpolation after each initialization will repeat the previous frame (warm-up). This one is not displayed; after the jump `Flush` The first pair is normal.
5. **AMF FRC can run on N card**: This machine is equipped with AMD core display driver, so it has AMF runtime library. On this kind of machine, AMF FRC can also run on the RTX 5070. The image-level test also falls at the midpoint of 45/45 frames, and the engine-level test also produces normal frames.
   - This is not a usage officially supported by AMD, and this version of the interface is still only open to AMD graphics cards.
   - Whether it is open to other graphics cards (as an experimental option) is up to the user.
   - Machines without AMD drivers do not have this runtime library and cannot be used.

## verify

- **Build**: First full 8 goals 324.6 s passed, Tags `2.1.6-amf-frc-test`;Then incremental builds were made for the following fixes. Final EXE `5db1433656c9…`, consistent with the private copy in the test copy.
- **Test Copy**: 1577 hard links, 124 private copies, 88 shader consistent; fixed to replace private files in the copy with newly compiled EXE and test program.
- **Fix Contract** (includes 12 new AMD FRC items): Passed (328 checks 0 failures)
- **ANR Settings**: passed (ANR_SETTINGS checks=47 failures=0)
- **Interface Contract**: Passed
- **QML**: Passed (Totals: 208 passed, 0 failed, 0 skipped, 0 blacklisted, 46101ms)
- **Picture level test, nuclear display** (`veyra_amf_frc_tests amd`): pass (AMF_FRC generated frames move the bar (sharp edges), not blend the two frames pass=1; AMF_FRC generated=45 checked=45 midpoint=45 sharp=45 maxSoftPixels=1 maxErrorPx=0.5 debugErrors=0 pass=1)
- **Graph level test, N card** (`veyra_amf_frc_tests other`; If it can run, check the same, if it cannot run, it must report failure cleanly): Pass (AMF_FRC_OTHER runs on this adapter; AMF_FRC generated frames move the bar (sharp edges), not blend the two frames pass=1; AMF_FRC generated=45 checked=45 midpoint=45 sharp=45 maxSoftPixels=1 maxErrorPx=0.5 debugErrors=0 pass=1)
- **FSR / XeSS / DLSS switch regression** (N card): pass (FSR4_UNSUPPORTED_ROLLBACK pass=1; FSR_SWITCH pass=1 cycles=18 generated=774 debugErrors=0)
- **FSR 4 ML fallback FSR 3.1 fallback** (N card): Pass(FSR4_FALLBACK fromWorking=0 provider=3.1.6 warning=52; FSR4_FALLBACK fromWorking=1 provider=3.1.6 warning=52; This test checks settings, output counts and lifecycle; not target-card support or interpolation quality.)
- **Engine level test, nuclear display** (`fg_settings amdfrc`): Passed (AMD_FRC applied=6 multiplier=2 frames=42 generated=27 warning=0; This test checks settings, output counts and lifecycle; not target-card support or interpolation quality.)
- **Engine level test, N card** (`fg_settings amdfrc-other`): Passed (AMD_FRC applied=6 multiplier=2 frames=42 generated=28 warning=0; This test checks settings, output counts and lifecycle; not target-card support or interpolation quality.)
- **Real program, core display**: The menu on the core display lists and selects "AMD FRC" (FSR 4 ML is not available because it is not an RX 9000 display). After switching to AMD FRC 2X, frame generation takes effect and the prompt text is correct. There are a total of 736 pairs of 720p test videos, 632 of which show intermediate frames; during the AMF warm-up at the beginning, frame generation admitted and rejected 93 pairs. The frame generation stage of GPU P95 is about 5.8 ms, and the median submitted frame rate is 49 (source 30 frames; the core display only has 2 computing units, and the picture has to be sent across cards to the display connected to the N card). AMF inputs 643 frames and outputs 643 frames without any freezes.
- **Real program, N card**: "AMD FRC" in the menu on the N card is displayed as unavailable. When selecting, it prompts "AMD graphics card required (the driver comes with the AMF runtime library)", and the frame generation mode maintains DLSS. Later, when DLSS frame generation was turned on, a "picture engine unresponsive" occurred for 8.2 seconds, and the stack was compiled on NVIDIA's CUDA PTX on-the-fly. The test used an empty private CUDA cache, which was a cold-start compilation pause recorded by the project and had nothing to do with this change; after that, frame generation was normal.

## Not verified

- **Independent graphics card**: RX 5000/6000/7000/9000 and other AMD independent graphics cards have not been tested. This machine only has 2 CU core graphics. Which AMD graphics cards and drivers support FRC has not been officially written.
- ** image quality **: There is no image quality comparison with FSR 3.1 and FSR 4 ML on real videos.
- **HDR**: The RGBA16F and RGB10A2 formats are only run through in the test program and have not been tested in HDR playback.
- ** capture and export **: Capture card real-time frame generation and export have not been measured on AMD cards.
- **Long-term operation**: Long-term stability has not been tested.

## product

- Header file:`deps/amf-sdk-1.5.3-20261114`
- Test programs and scripts:`reports/claude-amf-frc-20261114/` (`amf_frc_probe.cpp`, `gui_frc.py`, `run_tests.py`, `stage.py`)
- Test copy:`tests/claude-amf-frc-20261114/app`
