# AMD FSR frame generation access record (isolation branch, 2026-09-16)

branch `codex/framegen-fsr-dolby-20260916`. **2026-09-16 Merged into main(merge `24e7de7`); not pushed or published. **Construction basis
`docs/FRAMEGEN_FSR_DOLBY_PLAN_2026-09-16.md`. 

## 1. Conclusion (let’s talk about what can and cannot be done first)

| item | state | evidence |
| --- | --- | --- |
| AMD FSR frame generation 3.1.x access player | **Available, 2X** | Native RTX 5070 player measured 559 real frames / 555 generated frames, exit 0 |
| 3X / 4X (requests 2–3 generated frames) | **3.1.x not supported by provider** | Probe actual measurement: 2 or 3 frames are requested, but the callback still only receives 1 generated frame for every real frame |
| FSR 4.0.1 ML provider | **Not enumerated on native NVIDIA** | The probe version enumeration is only 3.1.7 / 3.1.6; AMD card needs to be retested, and it is not declared available. |
| Coexistence with DLSS/XeSS | The three are mutually exclusive, UI single selection | `--fg-dlss` / `--fg-xess` / `--fg-fsr`, settings default schema v13 |

**Unverified stuff**: Actual performance on AMD graphics cards (native only with NVIDIA adapter), FSR frame generation with HDR10 output,
Capture card generates real-time input FSR frames and the uniformity of the actual scan output of the screen. None of the above shall be deemed completed externally.

## 2. Implementation structure

- `include/veyra/gfx/FsrFgPresenter.h` / `src/gfx/FsrFgPresenter.cpp`
  - load `runtime_local/amd/framegeneration/amd_fidelityfx_loader_dx12.dll`, explicit parsing
    `ffxCreateContext/ffxDestroyContext/ffxConfigure/ffxQuery/ffxDispatch`; 
  - `ffxCreateContextDescFrameGenerationSwapChainForHwndDX12` + Version description
     (`FFX_FRAMEGENERATION_SWAPCHAIN_DX12_VERSION` = 3.1.7) Create **proxy exchange chain**;
  - `ffxCreateContextDescFrameGeneration` (+ `ffxCreateBackendDX12Desc` device, + version description)
    Create a frame generation context;`maxRenderSize = max(swap chain size, working resolution)`; 
  - per frame `ffxDispatchDescFrameGenerationPrepareV2`(Movement/Depth) →
    `ffxConfigureDescFrameGeneration` → `ffxQuery...InterpolationCommandList/Texture` →
    `ffxDispatchDescFrameGeneration`; then as usual `Present`, frame interpolation is completed by the provider in the present path;
  - Comes with present callback: counts real/generated frames, and executes the provider's default when there are no UI resources
    "Alternative buffer → real swap chain buffer" copy (equivalent to FSDK default callback).
- `PresentSink`: `desc.fsr` when replacing a self-built swap chain with a proxy swap chain; proxies are retained across sessions (see Section 4).
- `VideoPresenter`: RBI FSR at the existing XeSS RBI location, using the same copy
  `presentMotion`(Working resolution pixels, current→previous convention) and guidance depth.
- `EnhanceGraph`: `presentSinkFg() = XeSS || FSR` Unified driver NVOF execution and guidance texture allocation;
  Neither moves DLSSG within the map.
- Engine/UI:`FrameGenerationBackend::Fsr`, Capability upper limit 2X, setting item "AMD FSR frame generation · 2X",
  `--fg-fsr`, export is explicitly denied (same as XeSS: swap chain frame interpolation has no encoder texture output contract).

## 3. Three API facts you must remember (I’ve tried them all)

1. **Version Description Required**: The swap chain context must be mounted `ffxCreateContextDescFrameGenerationSwapChainVersionDX12`; 
   The version description of the frame generation context can be omitted (both cases succeed in the probe).
2. **Must Configure first and then Query**: The exchange chain is only on itself `frameGenerationEnabled` Returns the frame interpolation command list only if it is true.
   If the order is reversed, you will get an empty command list.`ffxDispatch` return `ERROR_RUNTIME_ERROR`(Reproduced locally and fixed).
3. **`intra-frame` Size relationship**:`prepare.renderSize` Must ≤ on creation `maxRenderSize`; 
   The player's window buffer is often smaller than the working resolution (contain scaling), so `maxRenderSize` Take the larger of the two.

## 4. Known constraint: Proxy exchange chain must be preserved across sessions

`ffxDestroyContext` Afterwards, the provider did not release the real DXGI swap chain (actual probe measurement: the same HWND after destruction)
Create the swap chain again and return `ERROR_RUNTIME_ERROR`, and the reference count of the proxy object before it is released is 3).
DXGI stipulates that a HWND can only have one swap chain at the same time, therefore:

- `PresentSink::shutdown()` **Does not destroy** the FSR context, only releases its own swap chain reference;
- next time `initialize()` Reuse the same agent (`using the retained AMD proxy swapchain`), 
  Passed without using frame generation `Configure(frameGenerationEnabled=false)` Treat it like a normal swap chain;
- In this way, setting switching (such as turning on super resolution, changing frame generation mode) will not fail because the window is occupied; the measured setting transaction reconstruction passed.
- Cost: After an FSR session, the FSR context of the window persists until the process exits (about tens of MB,
  Depends on window/rendering resolution). This is a provider reference counting trade-off, not an actively chosen behavior on our part.

## 5. Reproduction evidence (all on native RTX 5070 / 616.56)

| Order | result | log |
| --- | --- | --- |
| `veyra_fsr_probe <loader> 1 upscale` | 90 frames, 89 generated frames, 0 failed | `logs/fsr/probe-recreate.log` |
| `veyra_fsr_probe ... 1 upscale pipelined` | Same as above (no GPU wait per frame) | `logs/fsr/probe-pipelined.log` |
| `veyra_fsr_probe ... 3` / `... 2` | Requesting 3/2 pictures, the callback still only receives 1 picture/real frame | `logs/fsr/probe-4x-20260916.log`, `probe-3x-20260916.log` |
| `veyra.exe --fg-fsr --smoke-seconds 8 <1080p>` | 226 real / 222 generated, exit 0 | `logs/fsr/smoke-fsr-final.log` |
| `veyra.exe --fg-fsr --smoke-settings --smoke-seconds 12 <1080p>` | Set transaction to continue after rebuilding 2X, exit 0 | `logs/fsr/smoke-fsr-rebuild2.log` |
| `veyra.exe --fg-fsr --smoke-seconds 10 <4K>` | render 3840×2160 → display 1280×712, 559 real / 555 generated, exit 0 | `logs/fsr/smoke-fsr-4k.log` |
| return:`--fg-multiplier 6` | 177 real / 875 generated (5 pictures/frame), exit 0 | `logs/fsr/regress-dlss6x.log` |
| return:`--fg-xess --fg-multiplier 4` | 217 real / 639 generated, 5/5 patch rollback, exit 0 | `logs/fsr/regress-xess4x.log` |
| `scripts/gates/delivery.ps1` | PASS 23/23 | `logs/delivery/4f387d93def9440f8fa9f7efe92d6bd3/result.json` |

Unit/Contract:`veyra_repair_contract_tests` 157 items 0 failed;`veyra_repair_preset_tests` 60 groups of migrations +
Full field round trip + FSR/XeSS cap verification all passed (old assertions that were previously invalidated due to XeSS 4X relaxations have been corrected according to the current contract).

## 6. Differences in motion vector convention from DLSSG (first principles)

- Veyra guidance motion vector: **current→previous, working resolution pixels**.
- DLSSG expects (current−previous) normalization, so `DlssFgBackend` pass `mvecScale = -1/w`. 
- FSR interpolated reprojection is `previous_uv = current_uv + mv` (`ffx_frameinterpolation_reconstruct_previous_depth.h`
  and `ffx_frameinterpolation.h` 中 `fReprojectedUv = fUv + fMotionVector`), agreed with Veyra in the same direction,
  Therefore the FSR side `motionVectorScale = (1,1)`(The stored value is already in pixels), no negative sign is allowed.
- Depth uses the guidance depth (R32F) in the figure. It's not native to the engine and has limited occlusion handling capabilities, no sugarcoating that.

## 6.1 Does the generated frame really have motion (E-1 threshold of "real motion")

`veyra_fsr_probe ... motion` Mode: black background + white square, 40 pixels right shift per frame, frame interpolation after target readback
Use the center of the box (not the edge, the edge will become soft after frame interpolation) to compare with the theoretical midpoint. Actual measurement on this machine
 (`logs/fsr/probe-motion.log`): 

```
realCenter=1060.0  previousCenter=1020.0  expectedMidpoint=1040.0
interpolatedCenter=1041.5 (left=1006 width=72)  midpoint=1 notDuplicate=1 notOlderFrame=1
```

That is, the square in the generated frame is located exactly in the middle of the two real frames (with an error of 1.5 pixels), and is neither a repeated frame nor an extrapolated frame.
This also reverses the sign convention of motion vectors: a square with the wrong sign will appear on the wrong side or double the offset.

Rhythm (present callback timestamp of the same probe, **provider submission cadence, not screen scan actual measurement**):
47 intervals, mean 9.52ms, maximum 15.57ms, only 3 intervals <5ms → no bursts.

## 7. Belonging

- AMD FidelityFX SDK 2.3.0 (MIT): header files and signed runtime are only for local use.
  `third_party_local/amd/FidelityFX-SDK-2.3.0` (gitignore), `runtime_local/amd/framegeneration/`. 
  The access code is written independently based on the SDK documents and examples, and the SDK source code is not copied to the product source code tree.
- Reference implementation:`Kits/FidelityFX/docs/techniques/frame-interpolation-swap-chain.md`, 
  `Samples/Upscalers/FidelityFX_FSR/dx12/fsrapirendermodule.cpp`. 
