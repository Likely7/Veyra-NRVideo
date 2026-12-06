# Community PR integration and Bilibili feature removal

Users selected 9 out of 20 reviewed PRs for implementation. Isolate branch `codex/community-prs-20261119` from remote main `0dac67a0` create. The 11 unselected PRs are closed. This round of updates to the main source code line, the version number continues to be 2.1.9.

## Processing results

| PR | Changes entering the mainline |
| --- | --- |
| [#168](https://github.com/Likely7/Veyra-NRVideo/pull/168) | Fixed PS5 issue where newly enqueued complete frames were incorrectly determined to be expired. |
| [#156](https://github.com/Likely7/Veyra-NRVideo/pull/156) | 60→30 Skips acknowledgable duplicate frames on input below 30 FPS, preserving source timestamps, long freezes, and rollbacks without frame IDs. |
| [#59](https://github.com/Likely7/Veyra-NRVideo/pull/59) | Pass the peak trusted flag via DisplayStateService. Trusted reporting participates in curve scaling, hand-filled peaks are given priority, and 10,000 nit/near-zero black level reporting returns to the reference curve. |
| [#166](https://github.com/Likely7/Veyra-NRVideo/pull/166) | Bad PQ tags for Dolby Vision P8.4 are resolved by HLG base layer, confirming criteria include HEVC, Configuration Record, Base Layer, Profile 8 and Compatibility ID 4. AV1 hardware decoding uses FFmpeg native decoding, retaining libdav1d software decoding. 8/10-bit hardware decoding appears to be identified by actual NV12/P010. |
| [#167](https://github.com/Likely7/Veyra-NRVideo/pull/167) | Decode the MSVC probe output using the current console encoding, and then write the Ninja header file dependency prefix. Preserve existence protection for old GUI targets. |
| [#161](https://github.com/Likely7/Veyra-NRVideo/pull/161) | Merge the continuous analog values in the same key state, remove them one by one when they expire, and only consume the first key or touch state that is still valid. |

[#158](https://github.com/Likely7/Veyra-NRVideo/pull/158) 80 offline tests passed. Queue control proves that the proposal still allows fetching old AUs after a pause of 249 ms. The product maintains 4 frames/100 ms on the existing cycle log plus the number of recoveries, peak depth, dropped frames and waiting keyframe status.

[#165](https://github.com/Likely7/Veyra-NRVideo/pull/165) 85 offline tests passed. The closed path will still wait for HID writes that may be blocked in the interface thread. This machine does not have DualSense Bluetooth device verification exception writing and unplugging, which is not adopted.

[#62](https://github.com/Likely7/Veyra-NRVideo/pull/62) The removal option will remove existing HDR10 settings. This round restores the current renderer's send and clear paths and reapplies them when the window is rebuilt. Only sent when outputting HDR10, the DXGI acceptance prompt and the actual use of the physical screen are different results.

Other candidates that have been closed are #7, #8, #11, #13, #15, #31, #55, #56, #58, #60, #71.

## Bilibili and Universal Play

Remove site browsing, login, favorites, playback analysis, site subtitles and barrages, exclusive sponsorship entrance, site extension scripts and account credential transfer. The loopback interface still accepts direct links, accepts requests without credentials from the old extension, and rejects non-empty cookies. The extension can send HTML5 video to a direct HTTP(S) address or to a direct media tag. In-player HTTP, HTTPS, RTSP, normal subtitles, Dolby Vision, and documentation tutorial external links continue to apply. The old configuration file can be read, and the original Bilibili fields have no operational purpose.

## Verify records

- Windows native full app built successfully with 12 related test targets. When linking for the first time with a non-ASCII Qt entity path, MSVC reads the response file and reports LNK1181, passing it by using an existing ASCII entry that points to the same Qt entity and has a consistent library hash.
- The minimum project of the MSVC Chinese environment verifies CP936 and UTF-8 respectively, and generates rules.ninja. Ninja records the header file and reorganizes it after modifying the header file. After closing Qt and FFmpeg in the actual warehouse, the header files were successfully configured, compiled and recorded under CP936. The original report-only PR sample header has a dependency count of 0.
- 60→30 with 346 scheduled passes. A 20-second simulated sample of 24/26/29 FPS eliminates 120/80/40 duplicate frames respectively. MCS 4K-T911 measured 1080p60 NV12 when idle. It received 60.164 and 60.100 FPS respectively before and after reconnection. 362 frames were read and the timestamp was strictly incremented. The presentation rhythm after dynamic game access 60→30 is verified in the fixture.
- PS5 queue returns 79/79. The actual constructed session boundaries, virtual controllers, controller switching and 200 control session exit verifications passed. In the slow consumption sample, the sustained key press release error is 0, the input lag is 0, and the queue peak is 1. The test did not initiate a PS5 console connection.
- HDR parameters passed with old preset 217. GPU/DXGI 45 passes, HDR10 settings, window post-scale reset and clear all return HRESULT 0. Dolby base layer color regression with libdovi 256 tests passed.
- Both 8-bit and 10-bit AV1 use D3D12VA, libdav1d and the automatic fallback of non-hardware decoding devices to decode 60 frames each, which is consistent with the PTS.
- Universal Playback Bridge 22 passes, extension passed Node test. Native QML main program reads private preferences with old Bilibili fields, plays native fixtures over HTTP and exits gracefully. Normal SRT, ASS, VTT, and two types of embedded subtitles each retain 6 expected subtitles. Five language and placeholder checks passed.
- Qt Quick ended up with 220 passes, 0 failures, and 0 skips. Update the resource count according to the removed sponsorship entrance, and wait for the layout to stabilize before clicking in the existing NR control test.

for building `scripts/acceptance/build-recording-handoff.py`, task name `codex-community-prs-20261119`, concurrent 2. Log in `E:/项目/Veyra/logs/codex-community-prs-20261119`, the private sample is in `E:/项目/Veyra/tests/codex-community-prs-20261119`. Existing FFmpeg and libdovi dependencies are built with native audited prefixes.
