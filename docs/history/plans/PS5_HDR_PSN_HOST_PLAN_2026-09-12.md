# PS5 HDR, image quality audit, PSN login and console retention implementation plan

Date: 2026-09-12
Status: The plan is pending implementation; this round only has static audit, upstream verification and documentation, which does not mean that the function has been connected.
Baseline: local HEAD 5190487, branch codex/ps5-scheduler-telemetry-decode. Re-confirm git status before implementation, save the local starting node, and do not overwrite subsequent changes.

## 1. User goals and completion boundaries

- PS5 adds H.265 HDR reception; HDR screens correctly render HDR, and SDR screens do tone mapping correctly. You cannot pretend to be native HDR by only receiving 10-bit and finally cutting it into 8-bit SDR.
- Locate whether the current "fuzzy or gray" stream is caused by source compression or native decoding, color, scaling, enhancement, and presentation, and fix it based on segmented evidence.
- Keep the host after pairing once; restarting, software upgrade/directory change, IP change should not require re-pairing for no reason.
- Access PSN browser authorization, automatically obtain Account ID, save and refresh authorization; retain manual LAN pairing without logging into PSN.
- There will be no releases in this round, no new unauthorized runtimes, and no commitment to native 1440p/4K streaming. 2K/4K is still a native enhanced output. HDR is not lossless, nor is it guaranteed to be sharper than SDR.
- The user requested to expand the old SDR boundary this time; during implementation, AGENTS.md will be synchronized with entries that conflict with the product specifications. Only explicitly verified paths will be expanded, and HDR error-proofing checks will not be deleted globally.

## 2. Verified facts and unconfirmed issues

| Location | current behavior | in conclusion |
| --- | --- | --- |
| apps/veyra/ui/RemotePlayPanel.cpp | H264/H265 SDR, 720/1080, 30/60, 5–100Mbps options; default H264/15Mbps | The code rate is the requested value, not the actual measured value. |
| src/remoteplay/Validation.cpp, ChiakiBackend.cpp | Only two codecs; mapping CHIAKI_CODEC_H264/H265; auto_regist=false | HDR and PSN automatic registration have not yet been accessed |
| src/source/RemotePlaySource.cpp | Check isHdrPath after resolveFrameColor each frame and reject; actual size is still limited to 1080p | You can’t just let go of the UI |
| src/pipeline/EnhanceGraph.cpp | HDR input explicitly rejected | HDR color contract and module capability judgment must be established |
| src/remoteplay/ProfileStore.cpp | DPAPI, atomic write, save Account ID and registration key; version 1 only accepts two codecs | It has been persisted and cannot claim that it has not been saved before. |
| src/base/RuntimePaths.cpp | localDataDirectory takes applicationRoot/runtime_local, root searches for the EXE superior | The data is affected by the directory where the software is located, not the stable user directory. |
| RemotePlayPanel.cpp | The host list is selected by host/IP; search only fills in the first IP; load fails and only returns empty | It is easy to confuse the host and the read failure cannot be diagnosed. It has not been proven that it is the root cause of the user's reconfiguration. |

A 344-byte encrypted host archive exists on this machine and its clear text credentials have not been read/output. It is necessary to distinguish the 8-digit associated device code mentioned by the user and the login PIN after connection, and the two cannot be confused.

Color fixes have been made: PS5 SDR display intent has been processed related to BT.1886, and the frame metadata is parsed by resolveFrameColor; you cannot just see the initialization Limited/BT709 and assert that hard coding causes graying. Passing the old test does not mean that the user screen is normal this time. Inherit docs/REMOTEPLAY_COLOR_UI_CONTROLLER_REPAIR_PLAN_2026-09-12.md and construction records, and compare the real links again.

## 3. P0: image quality baseline and segmented audit

### 3.1 Observation and comparison

1. Fixed the same game, still shadows/grayscale/text and a moving scene. Records PS5 HDR status, requested codec/fps/bitrate, actual decoding size/format/bit depth/range/matrix/transfer/primaries, Windows HDR status, display and scaling size.
2. First turn off all enhancements and compare Veyra and chiaki-ng at 1:1 and the same window size; test the two programs sequentially without competing for streaming at the same time. The capture card is used as an auxiliary comparison to record its HDMI and USB formats. It cannot be assumed that the two outlets are processed identically.
3. Increase the actual received video bit rate: count the video load bytes according to the monotonic clock window, clearly excluding/whether FEC, retransmission and protocol overhead are included; the requested bit rate and the measured value are displayed separately, and the set value is not used to top up the number. Record receive frame rate, packet loss/FEC, decode output rate and queue.
4. Diagnostic mode can save short-term compressed code streams and a small number of intermediate textures to the ignored directory for deterministic playback of the same code stream. Normal playback prohibits frame-by-frame GPU readback. All diagnostics are turned off by default, there is a size/duration limit, and no account or token is written.

### 3.2 Check sequence

Compressed input → AVFrame → YUV upload/hardware decoding Texture → range/matrix/transfer transformation → Scaling → NR/SR/FG → Output encoding/swap chain → Windows compositing.

Check item by item: Limited/Full is converted only once; UV order, chroma position, pitch/plane size; software hardware decoding consistency; whether the BT709 display curve and sRGB output are repeated; whether NR parity/residual is repeated gamma or cropping; multiple scaling, half-pixel offset; video alpha must be opaque and must not penetrate into the frosted glass background; normal/live mode and window/full screen colors are consistent.

Fix the error of not defaulting to adding saturation, blackening or sharpening based on "which step first deviates from the reference". Test single enhancement and standard SR→NR→FG, low-latency NR→SR→FG in sequence. Save the same frame evidence before and after repair to distinguish static verification from real PS5 results.

## 4. P1: Host persistence and connection process

### 4.1 Data and migration

- Added independent RemotePlay user data directory: %LOCALAPPDATA%/Veyra/remoteplay. The SDK/runtime path remains the same and does not globally replace localDataDirectory and implicate other modules.
- Use versioned files to distinguish accounts by stable host identity + Account ID, and IP is only the last address. Check host ID and discovery ID mappings provided by upstream and do not merge credentials by IP or name.
- Automatic discovery only updates matching host addresses; when the identity is unclear, the user is allowed to select a host, and it is prohibited to write the IP of the first host into another host's file.
- Migrate remoteplay-profile.dat and remoteplay/*.dat from the current old directory; DPAPI decrypts, verifies, writes a new path, and marks migration after successful readback. Keep the original and do not delete it if it fails; do not traverse the entire disk to search for credentials.
- DPAPI is still bound to the current Windows user/device and does not promise to decrypt it when copied to another computer. The cross-machine import separate function does not output the plaintext key.
- Clearly distinguish between no archive, decryption failure, format not supported, permission/disk writing failure, host rejecting credentials, and network unreachable; network errors do not trigger deletion/re-pairing.
- Save and finally select the host, codec/code rate/fps/decoding method/viewing mode; it will not be used across accounts. The update uses atomic writing, and the new fields are compatible with old files.

### 4.2 UI

Default "My console": name, online/standby/unknown, connected, wake up, settings; the first pairing process will be displayed only after adding a console. The paired cards and hand-filled address entries are retained even if they are not found offline.

The eight-digit pairing code is only used when pairing for the first time or explicitly re-pairing, and the temporary code is not saved. The host login PIN is an independent option: "Remember login PIN" is provided. It is not selected by default and saved by DPAPI. It is only submitted once when a real PIN request is received. After rejection, it stops automatic retry and allows the user to input it to prevent infinite retries. Deleting pairings is separate from exiting PSN and does not delete locally valid connection credentials.

## 5. P2: PSN login

- Reuse the fixed chiaki-ng authorization process and necessary protocol logic, and maintain AGPL and OpenSSL exception attribution. Win32/WinHTTP adaptation does not introduce a second Qt player for login.
- Access the Sony authorization page through the system browser. The password and two-step verification are completed by the user on the Sony page. Veyra does not collect passwords.
- The first version supports pasting the callback URL after authorization; verifying scheme/host/path, parameters, length, one-time authorization session, and rejecting any URL request. When studying automatic capture callbacks, you cannot arbitrarily replace the redirect_uri required by Sony; automatic returns can only be made after the protocol is supported and actually verified. You can't claim that just adding a button will make login seamless and automatic.
- Authorization code is exchanged for token, automatic query of Account ID, encrypted storage of access/refresh token and expiration time; refresh adopts single task and bounded backoff to handle expiration, revocation, cancellation, network error and refresh token rotation. Logs filter the code/token and all authorization headers in the URL.
- Failure to log in to PSN does not block existing LAN pairing connections; it does not require rental account users to log in again to use existing credentials.
- Conditional PIN-free registration: Check the fixed upstream PSN session/device query/auto-registration implementation and dependencies, connect the host identity and account, and fall into the same file after success. When the ability is unavailable, it will be clearly transferred to a manual pairing, and automatic registration will be successful without false reports.
- This round delivers PSN login, Account ID and available automatic registration; full streaming through the public network is not a commitment in this round. If automatic registration requires some of its protocols, it can be minimally introduced, but it will not be announced that the public network has been accepted.

## 6. P3: HDR reception, color processing and display

### 6.1 Input

- Added H265_HDR enumeration, connected to Types/Validation/ProfileStore/Panel/Backend, patched video callback and VideoIngress. Version migration retains the old H264/H265 values.
- The actual frame metadata determines the processing method, and all frames are not marked as PQ just because the user selects HDR. If HDR is requested but SDR is received, the actual status must be reported; mismatch must be diagnosed, and color conversion cannot be forced.
- HEVC Main10: hardware decoding handles the actual P010 and plan view/resource status; software decoding supports the actual 10-bit planar format and stride. The 10-bit data cannot be read as 8-bit NV12, nor can the P010 high-order alignment be confused with the planar low-order effective value.
- Save the known/unknown status of BT2020/PQ, range, bit depth, mastering/CLL metadata; when missing, only use well-founded and labeled fallback, and do not fabricate peak values.

### 6.2 Shared Color Contract

Establish an explicit HDR working space (linear floating point, clear color gamut and brightness units), process range→YUV matrix→PQ EOTF→working color gamut, and do not unconditionally saturate to 0..1 midway. Audit Nv12Upload.hlsl and shared upload code; add P010/10-bit path and independent color math test.

SDR screen: HDR → Tone mapping and color gamut mapping → Existing SDR enhancement workspace → Output. The UI clearly states "HDR input/SDR mapping output". Uses fixed and stable base mapping to avoid auto-exposure breathing; white point/peaking settings have default values and instructions.

HDR screen: The goal is to achieve native HDR bypass display. Prioritize the evaluation of RGBA16F scRGB exchange chain and DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709; if using HDR10 exchange chain, correctly configure PQ/BT2020, 10-bit encoding and required metadata. Based on the actual measurement selection of the existing Presenter, two sets of unverified paths are not maintained at the same time. Detect Windows Advanced Color and display switching, HDR switch, full screen/resize, rebuild and reset if necessary; SDR UI is synthesized according to the reference white, and the video alpha is opaque.

### 6.3 Enhance compatibility and avoid fake HDR

Audit the requirements for floating point format, HDR flag, brightness scale and input range of NR Feature18/parity, DLSS SR, RTX Video SR, DLSS FG, and XeSS item by item. Each item must have API evidence and real Create/Evaluate/image quality results.

- A combination that can preserve HDR: Connect to the same EnhanceGraph and life cycle, verify that the highlights are not clipped and the brightness of the original frame/generated frame is consistent.
- Only supports SDR combination: Provide a clear "HDR to SDR post-enhancement" path; if it is output to an HDR screen, it must also be marked with SDR mapping and cannot be called native HDR enhancement.
- You cannot directly plug the NR input into the PQ without verification, or turn on the NR SDR output to pretend to restore HDR. HDR native display and full enhanced compatibility are recorded separately, and one cannot be used to pretend that they are all completed.
- If the native HDR + current experimental NR cannot establish a reliable contract, record the specific blocking and deliverable compatible paths, and let the user choose the follow-up; the HDR native display target must not be silently deleted.

Display and recording are separated: WGC/live broadcast compatibility also needs to verify whether HDR capture is correct; SDR recording and broadcasting need to be clearly mapped, and there is no guarantee that all capture software will automatically handle it correctly. Picture/video HDR export is not included in this requirement. The original SDR export contract and clear rejection/conversion prompts will be maintained, and unverified export paths will not be released.

## 7. Phased acceptance and Git nodes

| node | acceptance | Archive |
| --- | --- | --- |
| P0 image quality positioning | Same code stream software hardware decoding, black and white gray scale/color block/motion; first positioning error; request and actual code rate are separated | Evidence and minimal repair |
| P1 host reserved | First pairing → Exit and restart → Change EXE directory → IP change → Wake up connection; multiple accounts, multiple hosts, damaged/old files, write failure; no repeated request for 8-digit code | Host storage and UI |
| P2 PSN | Actual Sony authorization/Account ID, restart, refresh/revoke/offline, cancel; automatic registration capability is separated from manual backup; log without key | PSN function |
| P3 HDR Basics | H264 SDR/H265 SDR/H265 HDR, 30/60, software hardware decoding; PQ grayscale, black level/highlight, BT2020 color block; HDR screen and SDR mapping | HDR basics |
| P4 HDR enhancement/restoration | Each NR/SR/FG combination and two sequential capability matrices; resize/full screen/HDR switch/reconnect; audio/handle uninterrupted, queue bounded | Integrated delivery |

Update the WORKLOG and the actual measurement table of this plan at each stage to record commands, logs, failed repairs, and untested items. Each test is <=300 seconds, not the entire task is limited to 5 minutes. Perform necessary delivery after compilation and targeted testing; do not run GPU tests for pure document changes. PS5 interactive login, game image quality and real HDR display are subject to user cooperation and acceptance, and cannot be replaced by composite images or return code 0. Modification of the public color layer requires returning to file/capture/picture and SDR export, and cannot only be verified on PS5.

All local checkpoints only submit source code and documentation; SDK/DLL/models, paired files, tokens, logs and private media remain ignored. Without authorization for this release, no push or upload is required.

## 8. Implementation Entrances and Risks

Major modifications: RemotePlayPanel.cpp, ProfileStore.cpp, Discovery.cpp, Types.h, Validation.cpp, ChiakiBackend.cpp, RemotePlaySource.cpp, VideoIngress.cpp, shared color parsing/upload shader, EnhanceGraph.cpp, VideoPresenter.cpp and XeSS rendering path; added independent PSN service and HDR color/storage migration test.

The biggest uncertainty is the compatibility of experimental NR with true HDR brightness/color gamut, followed by Sony licensing services and automatic registration conditions. Increasing the bit rate or changing to HDR cannot restore the details that have been lost by encoding; first verify that the non-enhanced picture is correct before evaluating the enhancement benefits.

The only entrance to the next step: local Git archive before implementation, and then perform P0 image quality evidence and P1 host storage repair; this file does not represent product modifications that have been started.

## 9. First-hand reference

- https://streetpea.github.io/chiaki-ng/setup/configuration/: PSN authorization/refresh, conditional PIN-free registration, independent Console PIN, H265 HDR and equipment requirements.
- https://learn.microsoft.com/en-us/windows/win32/direct3darticles/high-dynamic-range: Windows Advanced Color, floating point scRGB, color space and output management.
- Local chiaki fixed commit 0e16950165f06e5c3291537c2eeba6e852be7120: lib/include/chiaki/common.h, session.h, gui/src/psnaccountid.cpp, psntoken.cpp and automatic registration call. The online documentation may be newer than the fixed source code. Verify version capabilities item by item before transplanting, and dependencies will not be upgraded implicitly.

This round of verification: git status clean baseline; source code rg/Get-Content inspection and reading of the above web pages. No PS5 connection, HDR, OAuth or build tests were run; no product code was modified.

## 2026-09-12 Implementation status

The plan has been entered into the product code. For details, please see [Construction Record](../reports/PS5_HDR_PSN_EXECUTION_2026-09-12.md). The original text "not implemented" only represents the planning time point; completion, unverification and unimplementation are based on the sub-items of the construction records, and all planned items cannot be considered completed.
