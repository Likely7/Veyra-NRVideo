# Dolby Vision L1 Dynamic Metadata: Handover Documentation

2026-11-11. Written before taking action, for recovery or to continue after changing sessions.

## Project status

| item | value |
|---|---|
| branch | `test/merge-215`(based on 2.1.5) |
| HEAD | `d31ce5f3`(Enhancement layer switch prompt) |
| recovery point | tag **`pre-dovi-l1-20261111`**(exist `d31ce5f3`) |
| Deployment directory | `D:\Program\Veyra-2.1.5-NVIDIA-win64-portable` (exe `471893b3…`) |
| Build | `cmd /c D:\DSH\.dsh-tmp\build214.cmd`(Ninja, approximately 2 second increments) |
| verify | `powershell -ExecutionPolicy Bypass -File D:\Program\Veyra\src\scripts\verify-build.ps1 [-SkipBuild]` |

## Task

Use Dolby Vision's **L1 dynamic metadata** (min/avg/max PQ per frame) for tone mapping of HDR output.

## Important: L1 has been implemented halfway, read it before doing it

| link | state | Location |
|---|---|---|
| L1 parsing of RPU | ✅ Already done | `include/veyra/source/DolbyVisionRpu.h` `extractDoviFrameInfo()` → `pipeline::DoviFrameInfo{minPq,avgPq,maxPq}` |
| passed to rendering layer | ✅ Already done | `MediaFileSource` → `FramePacket::dovi` → `VideoPresenter::setFrameDovi()` (`latestDovi_`) |
| L1 applied to curve | ✅ Already done, **but only one field has been adjusted** | `include/veyra/engine/DoviCurveAdapter.h` `doviCurveFromLevel1()`,quilt `VideoPresenter.cpp:281` call |
| switch | ✅ Already done, **off by default** | `EnhancementSettings::doviFollow=false`; UI in ProPage "Dolby Vision Follow" |
| smooth | ✅ Already done | `VideoPresenter.cpp` of `avgEma_`/`peakEma_`(0.5 s window, scene switch reset) + `smoothedStartNits_` |

**Now `doviCurveFromLevel1` Only change `highlightStartNits`(knee = peak*0.85, optional avg participation)**, the remaining fields maintain user static values:
`peakCapNits`, `strengthPercent`, `midGrayNits`, `rollOffPercent`, `shadowLiftEv100`. 

So the precise meaning of "doing L1" is completion, not implementation from scratch:

1. `peakCapNits` Follow L1's `maxPq`(Now it is always a user static value, and scene peak changes are not reflected);
2. `strengthPercent`(Compression strength) is adjusted according to the dynamic range of the scene (high dynamic scenes are stronger, low dynamic scenes are weaker);
3. Optional:`midGrayNits` refer to `avgPq`(libplacebo's `st2094_pick_knee` The idea is knee and avg, the middle gray does not necessarily have to move);
4. Consider taking `doviFollow` The default value is changed to on (requires user confirmation, affecting the look and feel of all HDR sources);
5. log `[source-dovi] decoded RPU observed; compatibility playback does not apply dynamic metadata` It is misleading (it is applied when the switch is turned on) and should be changed to state "Dolby Vision Follow needs to be turned on".

## Reference implementation

- **quietvoid's libplacebo patch**(`utils/libav: derive scene brightness info from DOVI RPU`, gist `a3ef15d8556c3f346aca5c4e304f0b04`): 
  from `AV_FRAME_DATA_DOVI_RPU_BUFFER` Use libdovi to parse and write the min/avg/max PQ of L1 into `pl_hdr_metadata.max_pq_y` / `avg_pq_y`, for use by tone mapping.
  **Veyra does not require libdovi**: L1 has been removed from `AV_FRAME_DATA_DOVI_METADATA` Analyze into `DoviFrameInfo`, all that is missing is "feed more curve fields".
- **mpv official issue #9761**: Clarify "mpv does not use any metadata from DV so far" - we are actually ahead in this area.
- CB1 engine from the **LibreELEC x86 DV project** (CroqueMr/libreelec-x86-DV): another complete reference.

## Key code location

| document | effect |
|---|---|
| `include/veyra/source/DolbyVisionRpu.h:223` | `extractDoviFrameInfo()`:from `AVDOVIMetadata` Take L1 |
| `include/veyra/pipeline/FramePacket.h:258` | `DoviFrameInfo` (`minPq/maxPq/avgPq`) |
| `src/source/MediaFileSource.cpp:1231` | `out.dovi = doviFrameInfo` |
| `src/engine/VideoPresenter.cpp:245-290` | L1 Follow: EMA Smooth + `doviCurveFromLevel1` + `smoothedStartNits_` |
| `include/veyra/engine/DoviCurveAdapter.h:31` | **Core to be changed**: Only adjust `highlightStartNits` |
| `include/veyra/engine/EnhancementSettings.h:390` | `doviFollow=false`, `doviFollowAverage=false` |

## Implementation steps (recommendations)

1. exist `doviCurveFromLevel1` Libu `peakCapNits`: 
   - `out.peakCapNits = clamp(peakNits, ...)`, and the user value is min (retain the user's when the user is more conservative);
2. repair `strengthPercent`: 
   - Scene dynamic range = peakNits / avgNits; when the range is large, the compression strength is increased, and when the range is small, it falls back;
   - It needs to be min/max with the user value to avoid "following" from covering the user's intention (the existing knee logic is `min(user)`); 
3. Each change is added with a CPU unit test (`RepairContractTests` Already `doviCurveFromLevel1` use cases);
4. Smoothly use the existing EMA and do not open a new time window;
5. Change the wording of the log (`does not apply dynamic metadata` → Prompt that switch is required);
6. run `verify-build.ps1`(567/462/342/172 + deploy consistent + runtime 0 errors);
7. Deploy exe (shader does not need to be deployed if it has not been changed);
8. use `FEL RPU_EL test.mkv`(standard P7, L1 complete) and HDR10+ test piece (`hdr10+test_lake_2021_02_01.mp4`) to do actual perception verification.

## Verification and rollback

- verify:`verify-build.ps1` Passed all + The look and feel of the HDR film source changed after turning on "Dolby Vision Follow" + No ERROR in the log.
- Fallback:`git checkout pre-dovi-l1-20261111`(or just revert this commit), rerun the build and deployment.

## Known risks

- `doviFollow` The default is off. Changing the default value will affect the look and feel of all HDR video sources and **requires user confirmation**;
- `peakCapNits` Following the peak may make very bright scenes more suppressed (the user may feel "dark"), and the user static value must be retained as the upper limit;
- L1 comes from frame side data, HDR10+ source comes from the same `DoviFrameInfo` (`profile == kHdr10PlusProfile`), the change will also affect the following logic of HDR10+, be careful not to mix the two paths together.

## Conclusion (updated on 2026-11-11, the end of this task)

The parsing and application of L1 has been completed as designed and does not need to be implemented:

- `doviCurveFromLevel1()` **Follow only `highlightStartNits`**; 
- `peakCapNits` / `midGrayNits` **Deliberately not followed** (They are the anchor points of the medium gray gamma. After following, the actual loss of a certain preset 1 nit is 78%.`RepairContractTests` of
  "leaves the user peak ceiling exactly as set" / "keeps the ceiling and mid-gray of a real preset" locks this behavior);
- `doviFollow` It is off by default and can be turned on manually by the user in ProPage.

This round only did the **B** selected by the user: Change the easily misunderstood log to
`decoded RPU observed; dynamic metadata (L1) drives the HDR curve only when the Dolby Vision follow switch is on (ProPage), otherwise the static curve is used`
(submit `af1e99d1`, deploy exe `94317343…`). 

**A (enabled by default) Not done**: It will change the default look and feel of all HDR sources and requires the user to decide separately.
