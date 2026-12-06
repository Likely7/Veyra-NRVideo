# BMD black screen: original signal and madVR supporting capture path verification

User provided `veyra-qml(45).log`, asking to specifically check the official software of madVR and Blackmagic, and explain why the screen is still black after the previous compatibility fix. Users are currently unclear whether the actual software that can produce pictures is VideoProcessor+madVR or Media Express. This round checks both paths simultaneously, without writing the guess as a field fact.

## Scope and Preservation

- Based on proven PR31/playlist branch `973fc9b816602ed6f11a40e88a54fc8913a2a87c`, only in `codex/blackmagic-signal-research-20261009` Record this round of troubleshooting. Keep subtitles, capture audio, and playlist modifications that have been completed but have not yet been merged into main.
- start `E:/项目/Veyra/archives/blackmagic-signal-research-20261009/start.json` and `source-before.bundle`,protecting 41 existing working trees and 495 dirty files. main maintain `0e7018adab9b211d76dd05da40cfbaeb9d77cf2c`. 
- The current task is cause verification: reading user logs, existing product source code, fixedly submitted upstream capture source code, and official documents; this round no longer creates a repair candidate that has not been verified by the actual card based on interface differences.
- New products are only available in `E:/项目/Veyra/{tmp,reports,downloads,archives,worktrees}/blackmagic-signal-research-20261009`. No test packages are produced, no driver/user configuration/runtime library is changed, no Agent is dispatched, no merging, pushing, publishing or shutting down.

## Verification steps

1. Group by application session, user connection request and actual reconfiguration; check whether the compatible receiver is actually enabled to avoid mistaking appended old logs as the current round of testing.
2. Compare the position of the original pixel sample with the HDYC byte layout; distinguish between callback count, configured frame rate, present count and real effective input, and do not use FPS to prove the drawing.
3. Fixed the source code identity of VideoProcessor, OBS DeckLink plug-in and libdshowcapture, and checked the input port, automatic format detection, RGB/YUV/bit depth switching, no signal flag, actual mode status and life cycle. Check licenses and do not move directly into code with additional non-commercial restrictions.
4. Check the official Blackmagic Media Express/DeckLink documentation to identify the madVR renderer and the actual capture program. The specific internal calls of official closed source programs are not presumptively proved.
5. Reverse review: According to user feedback, the OBS universal DirectShow source can also produce pictures. Therefore, "Veyra does not have a native SDK" is a definite capability gap, but not evidence that alone can prove the root cause of this black screen.
6. Output confirmed/high probability/still unknown hierarchical conclusions and follow-up solutions that can distinguish the causes; finally verify the original hash, Git range and all old working trees.

## Acceptance contract for subsequent repairs

The BMD native input adaptation and signal status should be supplemented in the future, instead of continuing to guess the format based on black field pixels:

- First, confirm the model, sub-device and current input port through the stable identity of the native device; read the interface success or failure, signal lock status, detection format, scanning method, RGB/YUV/bit depth, and current enabled mode. Unsupported fields are explicitly unknown.
- Automatic mode is only enabled if the driver declares support `bmdVideoInputEnableFormatDetection`;Keep manual mode with DirectShow fallback. The physical input is explicitly selected by the user or follows the driver configuration. There is no blind HDMI/SDI cutting, no EDID writing or permanent configuration.
- Handle the real mode and pixel type in the format change callback, follow the official pause/enable/flush/start process and atomically rebuild the size/color contract and reset to share the enhancement history. Failure is clearly reported; normal black content cannot be judged as no signal.
- read `bmdFrameHasNoInputSource`, separate from "valid signal happens to be black screen". All HRESULT/flag values are entered into diagnosis, and successful initialization is not regarded as real card screen recovery.
- Inherit sharing `FrameSource -> EnhanceGraph -> FrameSink` and capacity 1 mailbox; callbacks only copy to bounded own frames, creating no additional queuing, fixed lookahead, or GPU pixel readback. The actual delay must be measured on the actual card and cannot be extrapolated from the number of allocators.
- The OBS DeckLink path using license adaptation agrees with the official SDK. The SDK/driver files are left in the E drive dependency area and the source code Git is not added. VideoProcessor is for control studies only.
- The affected BMD card uses the same input and mutually exclusive shutdown of other occupying programs. Compare the software that can draw pictures with Veyra: real drawing, correct format, signal unplug/restore, cut source, audio, restart and stop; the normal USB return of this machine cannot replace this item.

See the completion status and factual boundaries of this round. `BLACKMAGIC_SIGNAL_RESEARCH_REPORT_2026-10-09.md`. 
