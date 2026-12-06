# Elgato HDR Red Spill vs. RGB Black Screen: Alignment Nitlink/OBS (2026-10-11)

## Authorization and Scope

- User: Elgato HDR red overflow was connected to Nitlink in 1.x (it was fixed at the time), and now the same problem occurs. It is suspected that 2.0 has destroyed it; in addition, Elgato uses RGB format and the screen is black; these problems do not exist in Nitlink and OBS.
- Inheritance rules: archive first, open a branch, return to negative optimization; no merge/push/Release. Only the Elgato manufacturer control, P010 chroma decoding switch and corresponding tests are changed; other capture card, default settings, frame generation/NR, runtime library, driver, and user configuration remain unchanged.

## Archives and branches

- Share the archive with the logs16 task on the same day:`checkpoint/pre-claude-logs16-20261011` (main 5ba186a), `archives/claude-logs16-20261011/`. 
- branch `claude/elgato-hdr-20261011`, working tree `worktrees/elgato-hdr-20261011`;Build `py -3.11 -I tmp/claude-logs16-20261011/build.py elgato`. 

## Verification conclusion: 2.0 does not delete the access of 1.x, but it only covers one case

- 1.x commit be3e2e6 (`ElgatoHdrControl`) is completely retained in 2.0/current main, and there is only one Elgato submission in the entire warehouse.
- It only takes effect if "Device name is exactly equal to 4K60 Pro MK.2" and "Format is P010": Read HDR InfoFrame, turn off/on in-card tone mapping as needed (Vendor Property 722).
- Comparison with the reference implementation (local fixed source code: Nitlink 4f8a723, OBS libdshowcapture c13d4b7, Elgato official capture-device-support fe96309):
  1. **Other models**: Nitlink attempts to turn off in-card tone mapping for all Elgato cards; OBS is set on every connection for any device that supports this property. Veyra only cares about MK.2.
  2. **8-bit format (NV12/YUY2/RGB)**: OBS **turns on** the in-card tone mapping in non-P010 formats, allowing the HDR signal to be converted from the card to normal SDR. Veyra never handles 8-bit formats, and the state on the card depends on the settings left by the previous software (e.g. Nitlink turns it off on startup and doesn't restore it).
  3. **Chroma Range**: Nitlink actual measurement (4K Pro vs. PS5 native picture on TV): The HDR P010 output by Elgato cards other than MK.2 is "limited range of brightness, full range of chroma", and the chroma solution in the limited range will be oversaturated (orange skin). The exception is MK.2, which is a standard limited range colorimetric. Veyra has always solved all cards at the standard limited range.

## Revise

- `isElgatoDevice()`: The name contains "Elgato" or belongs to the "Game Capture..." series (Nitlink's rules plus the manufacturer's own filter name); common names do not enter the manufacturer's path.
- In-card tone mapping (property 722), executed before Run, every time a native format is connected:
  - P010: Keep the original HDR pairing logic; only MK.2 will refuse the connection when it fails (original contract), other models do not support this attribute (such as 4K X/4K S returns E_PROP_SET_UNSUPPORTED) and keep the card status to continue connecting.
  - 8-bit format: Requests to open on-card tone mapping (OBS behavior); does not write if it is already open; restores readable original values when closing the session.
- Chroma: New `ColorDescription::fullRangeChroma`. Elgato cards other than MK.2 are set when P010 is set and the range is "auto";`YuvToLinearRgb.hlsl` Range parameter 2 = limited luminance, full range of chroma. The range manually selected by the user takes precedence.

## test

- `veyra_capture_color_tests`: 270/270 passed, including 13 additions/updates to the Elgato contract (identification; 8-bit open/recovery/opened without writing; cards without manufacturer attributes can still be connected; non-MK.2 P010 chromaticity; manual limited range; driver declaration full range; other equipment zero-manufacturer calls). The original MK.2 contracts (InfoFrame verification, strict failure, readback contradiction rejection, manual Rec.709, write-only attribute) are all retained and passed.
- `veyra_hdr_color_tests` New GPU equivalent test: same P010 pixel (about 800 cd/m² of red), chroma full range decoding = code value decoded according to 896/1023 converted standard (error 1.7%), while the old limited range decoding red is 27% higher (scRGB R 13.13 vs. 10.34). All passed.
- Return: hdr, capture-color, chain, contracts, timing, lifecycle, video via (`logs/claude-logs16-20261011/elgato/`). `veyra_capture_tests` Real card parameters are required and are not running.

## Unverified and required information

- This machine does not have an Elgato card. The above are all software/simulation/GPU calculation verifications. The real colors and RGB black screens need to be confirmed by the feedback provider.
- The reason for the RGB black screen is currently only inferred: the most likely reason is that when the HDR signal + tone mapping in the card is turned off (for example, Nitlink is not restored after being turned off), the 8-bit/RGB format cannot get a normal picture; this time, according to the OBS behavior, it is turned on in the 8-bit format. If this is not the reason, the feedback giver’s log is required (`capture-elgato`, `capture-color`, `capture-callback`, `capture-source-pixels` OK).
- Feedback is required: the specific model of the card, the time of recurrence `veyra-qml.log`, the selected format (P010 or RGB/YUY2/NV12), whether the signal source is HDR.
- The USB model (HD60 4K X / 4K S does not write tone mapping in Nitlink, only source recognition.
