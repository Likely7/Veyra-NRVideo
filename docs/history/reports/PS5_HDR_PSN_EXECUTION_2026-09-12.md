# PS5 HDR / PSN / Console Keeps Construction Record

Date: 2026-09-12. Corresponding plan: PS5_HDR_PSN_HOST_PLAN_2026-09-12.md.
Started source code baseline 5190487, plan submission 37cfdf4, label checkpoint/ps5-hdr-psn-preimplementation-2026-09-12.

## Realized

### host storage

- Independent fixed directory `%LOCALAPPDATA%/Veyra/remoteplay`; SDK and runtime still use the original path.
- Migrate old single files and 32-digit hexadecimal named files from the current installation root runtime_local, DPAPI decryption verification → atomic save → read back; keep the original files, and use migration markers to avoid resurrection after deletion. If it cannot be decrypted, it will be retained and prompted. Deletion of files based on network failure is prohibited.
- Archive v2 is compatible with reading v1, adding host ID and viewOnly. The MAC of the pairing result is used as a stable identity; the IP is updated according to the ID when found, and the old file only supplements the identity when the original IP matches; the unknown multi-machine does not replace the saved host with the first one.
- Different Account IDs with the same IP will not cover the same file. The last selected file is recorded; decoding preferences are moved to the fixed directory settings.ini. The host ID that is not saved in the old file cannot be restored out of thin air. When the old IP has changed, a manual verification is still required.
- Distinguish between Missing/Read/Decrypt/Format loading errors; the log only outputs the error category. The connect button does not require an eight-digit pairing code.
- The current panel retains the original pairing form and clear "direct connection" prompt, and the host card layout has not been redone. Remembering the login PIN has not yet been implemented; not to be confused with the 8-digit associated device code.

### PSN

Added PsnAuth.h/.cpp, WinHTTP and existing json-c dependencies, panel login/submit callback/exit buttons.

- The system browser enters the Sony page; the user copies the final callback URL and clicks "Submit login result from clipboard". Limit the https callback host/path, single code, length/character, and ten-minute operation window, and do not accept any URL requests; do not capture passwords, and do not automatically read user browsers.
- Authorization code exchange for token, Account ID query, DPAPI encrypted storage, expiration refresh; check when the panel is opened and every five minutes, offline/revocation failure will not affect LAN pairing.
- Token file atomic replacement, named mutex prevents concurrent authorized writing; refresh reuses bound Account ID to avoid additional query failure and loss of rotated refresh token. The log only displays the status code and does not record the URL, header, code/token.
- Exiting PSN does not delete console pairings. Upstream attribution has been added to THIRD_PARTY_NOTICES.md.
- **Not yet authentically logged into Sony for verification. The first console pairing still uses an eight-digit code; PSN automatic PIN-free registration has not yet been ported. ** Fixed upstream automatic registration relying on DUID/PSN session and holepunch, this project currently turns off RUDP. You cannot automatically fill in the account ID and promote it as PIN-free registration or public network connection.

### HDR

- H265Hdr runs through settings, persistence, AnnexB, Chiaki codec and RemotePlaySource; real frame metadata overrides assumed values, and 8-bit downgrades do not apply to PQ.
- Main10 software decoding (P010/YUV420P10LE) and D3D12VA P010 GPU texture; 16-bit plane/correct pitch. Shared color metadata adds PQ/HLG recognition and primaries parsing; HLG and unsupported PQ chromaticity are explicitly rejected.
- The YuvToLinearRgb shader correctly handles the high 10 bits of P010 and 64..940/512/896 code values, BT2020 NCL matrix, ST2084 absolute brightness and BT2020→BT709 conversion.
- Native HDR: FP16 scRGB (1=80nits) output when NR/SR/FG is turned off and target display Windows HDR is enabled. Completed GraphicsPass configurable RTV format, PresentSink color space, floating point videoFrame and ScaleBlit to remove unorm truncation. The reference picture is not sRGB encoded twice. Check the output HDR status every 2 seconds and rebuild/reset through the original settings transaction.
- Enhanced or SDR screen: Do HDR→SDR mapping first, use fixed 1000nit reference peak/203nit normalized stable brightness shoulder and color gamut clamping; then use existing NR/SR/FG. This mapping has not been calibrated with user games, does not claim the best algorithm, nor does it claim native HDR enhancement. Status is clearly distinguished from tooltip.
- Native HDR screenshots clearly indicate that it is not yet supported, and pseudo 8-bit HDR images will not be generated. Public file/capture/export still retains HDR boundaries; no export commitments under this expanded product.

### link discovery

The original software sws_scale target planes/strides only allocates 2 items. The new 10-bit Full range test triggers access exceptions; after being expanded to a complete range of 4 items, all tests in the same group passed. This is a defect that has been fixed in this round, and it is not the proven root cause of users being "confused".

The old shader comment states that P010 normalization is the same as 8-bit, but the implementation only uses /255; it has been changed to specify the bit depth code value. I didn’t use saturation/darkening to cover up the color errors this round. The existing SessionInbox has already counted the actual video load Mbps, and the panel has been displayed; continue to reuse it, and do not add a second set of counts.

## Actual verification

Each command is within 300 seconds. Synthetic credential testing does not use real PSN accounts.

| Order/Evidence | results and boundaries |
| --- | --- |
| cmd /c out/remoteplay/build-extra-delay.cmd | Multiple corresponding builds; finally see logs/ps5-hdr-final5-build.log; build target veyra/contract/live/preset/quality/source |
| cmd /c out/remoteplay/build-host-tests.cmd; veyra_remoteplay_profile_tests.exe | DPAPI access, host ID/viewing mode, migration/idempotent/keep original/delete without resurrection, damage rejection, callback whitelist/duplicate code/illegal character rejection. logs/ps5-host-final.log; does not equal OAuth success |
| veyra_hdr_color_tests.exe | 8 groups: P010/planar×Limited/Full×SDR/native. Black, 100nit, 1000nit ST2084 reference; SDR normalized error 0.000357312, native worst 0.046875 scRGB unit (including 10-bit quantization). Real GPU processing, FP16/SDR swap chain creation and Present pass; physical screen brightness not measured |
| veyra_hdr_color_tests.exe logs/ps5-main10-fixture.mp4 | Real HEVC Main10 test piece (generated by lavfi, not PS5 recording), software/hardware decoding 12 frames each, hardware decoding actual AV_PIX_FMT_D3D12 confirmation, each NR Evaluate 12 times, non-black output, logs/ps5-hdr-final-tests.log. The verification is HDR to SDR+NR |
| veyra_yuy2_color_tests.exe --remote-yuv | Four groups of SDR full/limited, 601/709 regression, sourceError<=1 code value, displayError=0; logs/ps5-sdr-color-regression.log |
| veyra_repair_contract_tests.exe | 90 checks 0 failures; logs/ps5-hdr-contract.log |
| scripts/remoteplay/test-ui.ps1 -PlayerExe out/remoteplay/product-repair/veyra.exe -OutputDirectory logs/ps5-hdr-final-ui | PS5 panel switch, illegal pairing, three codec and three decoder options, PSN button, professional/daily and full screen switching passed; logs/ps5-hdr-final-ui.log. Do not click on real authorization, do not connect to PS5 |
| scripts/gates/delivery.ps1 -Root . -BuildDirectory out/remoteplay/product-repair -PlayerExe out/remoteplay/product-repair/veyra.exe | 42.The software gate passes in 73 seconds, logs/delivery/2e696125b6d741af9bdbfaa71b8afe78/result.json; this gate ends earlier than the final RTV format and error message. Follow-up related HDR/Main10/Present and UI targeted tests are recorded separately. You cannot pretend that the gate hash is the final EXE. |

Failure record: PSN's first CMake imported target scope is not visible, changed to parent scope independent pkg_check_modules, logs/ps5-psn-build.log→build2/build3. The HDR test lacked the ColorMetadata include for the first time, causing the compilation to fail. After adding it, the compilation passed. The first HDR run encountered an access exception in the second set of Full range (logs/ps5-hdr-color.log, exit -1073741819). After expanding the target plane array, logs/ps5-hdr-color2.log passed; subsequent additions of real Present and Main10 decoding tests continued to pass. Failure logs are not deleted to fake first time success.

## Not yet verified/not implemented yet, cannot be omitted

1. The user's actual Sony login, token refresh/revocation and real Account ID; currently only the code construction and callback input boundaries are verified.
2. User PS5 H265 HDR negotiation, game scene black level/highlight/color and software hardware decoding comparison; it has not been proven that the "50Mbps gray" has disappeared.
3. HDR physical display, Windows HDR switching/cross-screen, HDR captured via WGC/OBS; currently only swap chain and GPU values are verified.
4. The real game image quality matrix after HDR conversion to SDR is still to be accepted. Synthetic Main10 has verified RTX Video SR + NR + DLSS 2X standard/low latency sequence; DLSS SR, XeSS and other magnifications have not been specially designed for this round of HDR. Experimental NR's native HDR processing is not connected and explicitly uses the SDR mapping compatible path.
5. PSN PIN-free automatic registration, public network connection, remembering host login PIN, and host card UI have not yet been implemented. The problem of saving the eight-digit pairing code is solved through the local host file, which still needs to be done once for the first time.
6. Paired files outside the old directory are not fully searched, and files that cannot be decrypted across Windows users/computers are not claimed to be migrated.

## User acceptance steps

1. Use the desktop "Veyra PS5 Beta". Open the PS5 panel and directly "connect and watch" without re-clicking pairing; exit and reopen again to check whether an 8-digit code is required.
2. If you can log in to your account: click Login to PSN, complete it yourself on the Sony page, copy the final callback address, and click Submit login result; you will see the Account ID and success prompt. Do not send full callbacks or tokens to chat/log.
3. After enabling HDR on PS5, select "H.265 · HDR (Experimental)" and reconnect. Turn off enhancement first: HDR screens and Windows HDR turned on should display the native HDR path; ordinary screens should have clear SDR mapping. Turn on NR again and confirm that the status is switched to SDR mapping and then enhanced.
4. Comparing the same still/motion scene with the original H265 SDR, the feedback is gray, details and highlights. Keep the requested/actual bitrate, codec and output status; don't judge the real bandwidth just by setting 50Mbps.

Next step: Complete the above real experiment collection and HDR combination matrix; independently implement automatic registration relying on actual PSN session information. No releases, no pushes, no runtimes or credentials submitted.


### Additional evidence at the end

`logs/ps5-hdr-combo.log`: The same Main10 test piece, 6 groups in total (software/hardware decoding × NR alone/RTX Video SR→NR→DLSS2X/NR→RTX Video SR→DLSS2X). 12 times of NR Evaluate each; combine 12 times of SR Evaluate each, 11 valid generated frames; all return 0. 4K output, NR source size of order 2 is 1080p. This is a real GPU execution and generation status, not a real PS5 image quality evaluation. The final test file is tests/integration/HdrColorTests.cpp and build logs/ps5-hdr-combo-build.log.

Final product build logs/ps5-hdr-final5-build.log. In the future, only the tests/documents will be modified, and temporary fixtures or runtime will not be included in Git. The desktop shortcut continues to point to out/remoteplay/product-repair/veyra.exe, and there is no need to reinstall.
