# Veyra Human Inbox

## RESOLVED · 2026-09-08 The user explicitly confirmed that the two hashes are synchronized

preflight exit1, only failed README hash. The current README matches user-authorized archive commit f79ef95; additional controls are passed with binary identity. It is planned to synchronize only the README items of CONTROL_HASHES.json from 781FAFD857A82A19FCC09FDEDB2E00EE2465099E32B5A0857127D648316336E0 to F226D0A74E56E79D16F4FBE34130B0B27DAFACE0631388D0BE09C8ED46753A33 and fix scripts/loop-gate.ps1 manifest hash by 26559334D3A520682A42B20FD8127F3F297E70686CF139DC9325087047FDC8FC sync to 4D5A30F73E06B59B3D6AD5D4A0AE106A0C3AD808D758418B21CC339D2E28779B.

Do not change README content, other control hashes, logic, thresholds or runtime. After the user replies "Confirm, I will give you all permissions", the above two synchronizations have been executed; preflight 71/71 passed. Previous proposal and failure logs are retained in logs/optimization-goal-20260908/, and no authorization is currently required.

## The only user acceptance item after current delivery (2026-09-07)

The native software has been delivered. For independent review PASS, see docs/REVIEW_F6.md. Please access the capture card and press docs/USER_GUIDE.md to test video device/format/HDMI audio, NR/FG, stop and restart, disconnection and somatosensory delay. No actual card testing has been done, and it is not declared that the hardware has passed. NVOF/NVENC native dependencies can now be built and run, and will no longer be shut down due to historical SDK obstructions. Public distribution is still unauthorized and the runtime cannot be uploaded/packaged. The following old blockages are historical and should not be automatically restarted for long-term testing or the driver should be changed.

> 2026-09-06 Revision of user authorization takeover: current advancement, five-minute short test and user actual card acceptance `../docs/ACTIVE_DELIVERY_PLAN.md` shall prevail, replacing the old strict serial construction/30-minute test/missed equipment blocking all delivery rules below. Historical records are not proof of current adoption.

Only licensing, credential, external hardware, or publishing decisions that the Agent does not have the authority to make on its own are documented here. Ordinary bugs don't go here. A missing item does not prevent its independent work in the current Phase, but the related gate must not be faked.

## RESOLVED · NVIDIA Optical Flow SDK 5.0.7 already exists

- Actual directory:`third_party_local/nvidia/Optical_Flow_SDK_5.0.7/`, including `NvOFInterface`, `Common/NvOFBase`, D3D12 sample, EULA and release notes.
- The current code has been built from this package and is running on the system `C:\Windows\System32\nvofapi64.dll` Get real NVOF capability/init/register/execute/cost and synthetic displacement evidence.
- The directory must still be gitignore and must not be committed or packaged. The new Agent must not continue to write the NVOF SDK as missing, nor must it be changed back to the old one. `Optical_Flow_SDK_5.0/` path.

## ACTIVE · Real capture card and test signals

- Why it's needed: Phase 7's "capture card mode" cannot be impersonated by window capture, virtual cameras, or mocks.
- Hardware conditions: Windows can pass DirectShow/UVC enumeration and truly provide a 3840×2160 60 fps SDR capture device; another host or HDMI test source can stably output 4K60 SDR and HDMI audio; it is best to have HDMI passthrough to facilitate testing of player passthrough and Veyra buffer preview.
- User Action: Connect and keep the device available before P7.2. Cards whose manufacturers only provide private SDK and do not expose DirectShow are not included in the first release compatibility range.

## ACTIVE · NVIDIA Video Codec SDK 13.1 package missing (user has agreed to the license direction)

- Reason for need: The first 4K H.264/HEVC export must use D3D12 NVENC, and raw-frame readback/pipe cannot be used anymore.
- Current Fact: System drivers usually provide `nvEncodeAPI64.dll`, but the project does not yet have a legally compiled Video Codec SDK 13.1 header/sample.
- User Decision (2026-09-03): The user expressly accepts the NVIDIA EULA and authorizes Veyra to use the official SDK in native development. Don't ask the user again if they want to accept it.
- Not yet completed: The user still needs to complete the acceptance/downloading in the NVIDIA Developer Portal, or decompress the compressed package obtained from the official to the following directory; P7.5 cannot be marked as completed until the directory appears and is verified.
- User Action: Accept the terms from the official NVIDIA Video Codec SDK page and extract to:

  `third_party_local/nvidia/Video_Codec_SDK_13.1.0/`

- Agent must check `Interface/nvEncodeAPI.h`, D3D12 sample, version, hash and EULA; headers may not be copied from competing product warehouses.

## PENDING · Deep Models and Microsoft ML Package License Records

- Agent can get fixed versions from official sources to gitignored `third_party_local`, but the SHA256 and license must be saved first.
- Only commercially clear Depth Anything V2 Small / Video Depth Anything Small is allowed; no Base/Large weighting of CC-BY-NC may be mixed in for higher image quality.
- If the official weight terms or source cannot be confirmed, Depth UI remains unavailable, and P5 quality gate still requires clear Auto fallback; models from unknown origins are not allowed to be downloaded.

## PENDING · Public distribution decision

- Currently, only local development and local checkpoint are authorized.
- Make installation package, upload release, and distribute `nvngx_dlssnr.dll`, `nvngx_dlssg.dll`, NVOF SDK, model or FFmpeg binary, a separate license review must be completed and confirmed by the user.
- 2026-09-06 The user decided to continue construction with the current experimental Feature 18; this is not a distribution authorization. Even if NVIDIA has officially released DLSS 5, as long as Veyra is not licensed for public SDK/runtime distribution, the feature completion status must still be `distribution_blocked`. 
- If "user-provided runtime" is adopted in the future, the application must be checked according to precise hash/signature and clearly show the experimental nature; this design only avoids carrying files with the installation package and does not automatically solve the use authorization or platform risks.

## RESOLVED HISTORY

- 2026-09-06 NVOF SDK: The actual existing directory is `third_party_local/nvidia/Optical_Flow_SDK_5.0.7/`;Old ACTIVE missing records are invalidated.
- 2026-09-03 DLSS SR: `SuperSampling.Available=0` The root cause is the NGX DLL search path; after changing to the normalized absolute path `Available=1`, 1080p→4K Create + 30 Evaluate + resize passed. It is not solved by updating the driver.
- 2026-09-02 D3D12 debug layer: User has installed Graphics Tools.
