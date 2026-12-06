# RGB24 capture inverted image repair: direct top-down negotiation + manual flip up and down (2026-09-16)

> 2026-09-16 Merger instructions: This page records the main side transplantation (default schema v13). Same day `codex/framegen-fsr-dolby-20260916`
> Merge into main(merge `24e7de7`), the product code is implemented using the branch original version (`015f8a4`, schema v16, including PS5 streaming fixes);
> This page is retained as a record of the migration process and main side verification at that time.

User report: When some capture cards use RGB24, the picture is upside down, but other formats and other software are normal. The user selected the A+B solution and made it clear not to do C (forcing the system to RGB32 conversion, which would only increase the system conversion and delay).

## 1. Root cause determination

There is only one point in the entire link that determines the up and down directions:`include/veyra/source/CaptureMediaType.h` Press DIB header `biHeight` Symbols for RGB `bottomUp`, `copyCaptureSample()` According to this, the entire row is read in reverse order; GPU uploads and `RgbToLinear.hlsl` Top-down throughout, no second flip. YUV format (YUY2/NV12/I420/P010...) follows DirectShow convention to ignore symbols and always read top-down, so only the RGB family will be affected by the direction declaration.

The reported orientation of the device reported in the RGB24 media type is inconsistent with the actual sample (an order other than declared bottom-up, actual bottom-up). RGB24 has been changed to native direct connection since 1.1.0 (1.0.x follows the system RGB32 conversion path), exposing this contradiction; other software usually goes through the system Color Space Converter/renderer, or explicitly requires top-down during negotiation, so it is not exposed. FFmpeg's dshow input also uses `biHeight>0` Marked "BottomUp" to prove that the judgment rule itself is not an error unique to this project.

The old test cannot detect this problem: the unit use case uses the same formula to calculate the expectation (self-evident), and the GPU capture use case has the same pattern for each row (turning up and down still passes). This round adds the true direction assertion.

## 2. Repair

**A. For direct connection to RGB DIB, negotiate top-down first** (`src/source/CaptureCardSource.cpp`)

- caps type is Bgr32/Bgra32/Bgr24/RGB555/565 and `biHeight>0` when, first `biHeight` Take the negative and then `SetFormat`; 
- Driver Accept → Re `GetFormat` And parsed by actual connection type (negative height = no flipping), lying cards are automatically corrected;
- Driver rejection → restore original symbol, continue to flip by declared symbol, honest bottom-up device behavior unchanged;
- Add new log `[capture] DIB top-down request hr=0x… subtype=0x… accepted=0/1 bottomUp=…`, the user can determine by grabbing one line.

**B. Capture panel "flip screen up and down" switch** (effective immediately)

- `EnhancementSettings::captureFlipVertical`(Off by default; add real-time field collection, switch not to reconstruct the enhanced map);
- `CaptureCardSource::setVerticalFlip`: Atomic flag, DirectShow callback thread takes effect according to samples;`copyCaptureSample()` Added optional flip parameters, both RGB and YUV are supported, YUV is flipped together with the chroma row;
- The engine is synchronized with the real-time setting block before configure, start, reconnect, and every frame; it will also be issued immediately when the main enhancement switch is "fully off" (default state for the first time);
- The capture panel adds checkbox 13 (including help text);`--capture-flip` For diagnostic/smoke testing only;
- The default schema v12→v13 (bool is appended at the end of the line; old v1–v12 files are still readable, and old versions will reject and retain the original files when they read v13).

## 3. Verification (main branch)

- Build:`cmd.exe /c out\build\veyra-build-x64-release.cmd` exit 0 (166/166). 
- `veyra_capture_color_tests.exe`:failures=0; Added direction assertion all PASS (bottom-up RGB24 reads last line, top-down pass-through, manual flip inverts both inputs, NV12 chroma line follows flip).
- `veyra_repair_contract_tests.exe`:145 checks 0 failures (including `capture vertical flip defaults off`). 
- `veyra_repair_preset_tests.exe <tmp>`:48 group v4–v11 migration + full field round trip (with v13 flip fields) passed, exit 0.
- Real smoke test:`veyra.exe "capture:0:0:-1:0" --smoke-seconds 8 --no-nr --no-sr --no-fg --capture-flip` exit 0, `frames=458`, `failed=false`, `captureDropped=0`,log `[capture-flip] manual vertical flip=1`(YUY2 path remains stable after flipping).
- delivery short test 23/23 PASS, 48.69 seconds,`logs/delivery/94abadd1321948ad84fb46a1c1920e0a/result.json`, EXE SHA256 `A7AF379D7DD7F6183965CED7E01CA7ED423EE747CBAB28AE514C65E3127B8CFD`(gate itself is still marked `capture=awaiting_user_capture_test`). 

## 4. Boundaries and non-execution

- This machine does not have an RGB24 device: "Whether A's top-down negotiation is accepted by the driver on the problem card" must be confirmed by the affected user on the actual machine; if it is rejected, use B's switch to find out. Both results can be obtained from `DIB top-down request` Log distinction.
- Not packaged, not published, not pushed.
- Related but independent: PS5 "can't open video" regression (dangling else in isolation branch 1.3.1beta) **not in main**; main originally did not have this defect, and this round only changed the same place `else` Added braces to prevent fools. Two fixes on the branch are archived at `checkpoint/ps5-rgb24-fixes-20260916`(submit `015f8a4`). 
