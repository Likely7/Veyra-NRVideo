# HDR frame generation flash black compatibility repair and field evidence

The user provides the diagnostic ZIP and log 44, confirms that the diagnostic version does not flash and the original version flashes, authorizes troubleshooting, repairs and shuts down at the end. This round starts from main `dbfceabee804cd81bac4a4781f0b7b4cf272902e` Open an isolated branch `codex/fg-flash-fix-20261009`; Does not contain new main merges or public releases. Historical UI freezes do not override this explicitly authorized presenter fix. Single process test ≤300 seconds, build ≤900 seconds, no sub-agents, competing loads or driver/user configuration modifications.

## Known facts and what cannot be inferred

- ZIP EXE SHA256 is consistent with the delivered diagnostic version. It recorded 3278 presentations during the actual capture period of approximately 28.6 seconds. Neither the source texture nor the swap chain were completely black at 9 o'clock, and all Presents were successful; this is not a 90-second continuous video test, nor does it represent actual scan verification of the panel.
- Aligned with the last settings of the original version: RTX5090/617.42, 4K PQ HDR59.94, DLSS2X, AMD optical flow, NR4K+1440p, original timestamp, VSync queue 1; the last segment of the original version is about 65 seconds, and the diagnostic version is about 29 seconds. It cannot be used as equal-length A/B.
- The diagnostic version renders an additional 18 single-pixel GPU copies per pixel with additional resource barriers, using a private configuration and turning off QML disk caching. Samples are only read on exit, no frame-by-frame CPU fence wait. It will change the GPU time and access path, and "no flashing" cannot be used to prove that it has been fixed.
- Lease/producer→consumer→producer GPU fence and same-thread bounded scheduling have not yet been found to be out of bounds. Speculation cannot be written as a definite driver, NGX, or capture card failure.

## Candidates and minimum implementation scope

NVIDIA HDR10 + application-side frame generation uses independently synthesized textures, which are then completely copied to the swap chain through the GPU. Purpose: Preserve the direction of changing the final GPU access path in diagnostic experiments, replacing reading pixels, idling or extra sleep with actual final image copies. The original frame and the generated frame use the same link; the media time, frame generation multiplier, expiration judgment, algorithm or display synchronization are not changed.

Only change `VideoPresenter.h/.cpp` and necessary regression scripts/tests/documents. A single DEFAULT texture with the same size/format as the actual swap chain, bounded multiplexing; normal frame-by-frame only GPU barrier/CopyResource, no CPU pixel readback/new fence waiting. Rebuilding must occur after the render queue is drained, allocation failures are logged explicitly and fallback to the existing direct path. SDR/non-NVIDIA/turn off frame generation/XeSS keep existing path. Test environment variables allow switching back to the direct path, making it easier to configure A/B with the EXE.

## Acceptance and delivery

1. Compile all three product source files affected by the presenter layout change, link the GUI and directed native regression; cache the build and maintain SHA before and after running the component.
2. Lossless HDR10 pixel consistency, original frame/generated frame, window/full screen, resize/rebuild/close, open/close frame generation, SDR and non-enhanced regression. D3D12 debug error is 0. Normal GUI does not add pixel probes.
3. GTA6 4K video/1080 NR normal load comparison, recording final synthesis GPU time, FPS, fixed texture memory; short measurements or timestamps are not allowed to replace physical scanning.
4. Local rollback candidates + accurate source code/hash/description; 37 original working trees and 495 dirty files independent baseline maintenance. The main report faithfully differentiates between "Compatible Candidates" and "5090 Field Confirmed". After saving all the evidence, shut down the machine as required by the user without forcing the end of other applications.

All products:`E:/项目/Veyra/{reports,tests,logs,tmp,test-packages}/fg-flash-fix-20261009`. Start baseline: reports directory `pre-document-state.json`(cannot be rewritten).
