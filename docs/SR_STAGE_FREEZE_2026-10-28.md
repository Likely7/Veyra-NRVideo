# Three-stage super resolution The whole machine is stuck: Evidence and protection (2026-10-28)

> **Has been superseded by user correction on the same day**: The following 4K mandatory restrictions have been withdrawn, and the current branch is`codex/dual-sr-20261028`, normal 8K and true dual SR see [current solution](DUAL_SR_PLAN_2026-10-28.md). This report retains the original jamming evidence and the protection test facts at that time, and does not serve as proof of current product rules or that the original fault has been repaired.

The user is taking over the version`cf84762`After selecting "Downgrade to 1080p → super resolution 8K first", the whole machine got stuck and restarted. Previous short SR testing could not prove that the complete combination was stable; this takeover version is no longer a recommended test build. Current fix branch`codex/sr-stage-freeze-20261028`, do not merge main, do not push, do not release.

## Confirmed facts

- The original test directory has`veyra-hang-20261028-063350-33396.dmp`, about 1.6MB; the application log is 0 bytes. The original dump has been preserved to`E:/项目/Veyra/reports/sr-stage-freeze-20261028/user-hang.dmp`. 
- The system records Kernel-Power 41 at 06:34, which proves that it restarted abnormally. Event 41 alone cannot be used to determine insufficient video memory, GPU failure, or power failure. After the restart, WER also processed a batch of 141 reports with old dates. They cannot be used as evidence of this GPU reset.
- Use the existing PresetLibrary decoder to read-only parse the original session: SR is on, RTX video super resolution quality 2, target 8K, first downgrade to 1080p, then downscale off; NR is on, Ampere is running; VFG 2X is on. Source video information is not inferred from the configuration.
- Key differences:`Close again`Let the working texture of NR/frame generation also become 8K. Previously, it mainly tested 8K internal super resolution and then retracted to 4K. The short test run by SR alone is not equal to the complete NR/VFG chain acceptance of 8K.

## Dump description and root cause boundaries

The original EXE has no PDB. Use the same batch of OBJ/LIB to relink offline to generate MAP, and relink the EXE with the original built`.text`Consistent byte by byte, then parse the dump. The module list, current IP of each thread, original stack pointer scan and local symbol mapping are saved.

At that time, the current IP of the interface thread was`win32u!NtGdiBitBlt`; Present the current IP of the relevant thread in`win32u!NtGdiDdDDIQueryAdapterInfo`, candidate return addresses in the stack include DXGI, D3D12 and`PresentSink::resize`, `VideoPresenter::present`. This points to system drawing/driver path blocking, not an ordinary QML error. **These candidate addresses come from the original stack scan, not the fully expanded call stack; this cannot be used to identify internal defects in the specific driver. **

The resource/scheduling pressure of the 8K complete chain is reasonably doubtful, but without pre-failure memory sampling, corresponding core dumps or reproducible underlying errors, it cannot be declared that "video memory exhaustion has been proven", nor can it be declared that the driver hangup has been cured. The original dangerous combination will not be repeated this round.

## Protection this round

1. For the new three-stage SR, if NR or frame generation is turned on, the final processing output is limited to the 4K pixel budget; SR can still be executed at 8K, and then scaled back to 4K before being handed over to NR and frame generation. Pure SR maintains explicit size rules with old single-step paths.
2. When modifying parameters, complete the 4K output in the same transaction without submitting the temporary 8K NR/FG image first. Lists and nodes share logic; default/old session recovery is also protected, and adjustments are clearly prompted. NR, VFG magnification and internal SR targets are retained.
3. `EnhanceGraphDesc::validateFixedExecutionPlan`Refuse to bypass the high-load three-stage combination submitted by the interface before GPU resource allocation and SDK initialization; the button cannot be disabled by the interface alone.
4. The super resolution editor shows the reason for the limitation and disables the unsafe "re-reduction" option. New descriptions have been added in Traditional Chinese, English, and Japanese.

This is a restriction and safe recovery for known trigger paths. It is not a repair acceptance of the original 8K NR/VFG combination, nor does it guarantee that system hangs caused by other reasons will not occur.

## Verification and delivery

- During the first build, it was found that the recovery node document was an immutable shared object, so it was copied and then updated to prevent the original archive/snapshot from being modified in place; subsequent products and related target builds passed.
- EffectChain adds 7 new items: danger description early rejection, atomic output correction, 8K internal/4K final permission, idempotence, pure SR retention, old single step unchanged, unknown source recovery; complete EffectChain, PresetLibrary, UI i18n exit 0.
- QtQuick: 117 passed, 0 failed, 1 skipped; 0 missing translations and placeholder issues.
- The actual file test uses a **private copy** of the original session file, turns off automatic recovery/warming, and only opens the local 4K test video, without using the capture card. 7 assertions passed: restored to 4K before startup, retained NR/FG, canceled and re-shrunk dangerous edits were atomically corrected, actual SR/NR/FG fully opened, size chain is`3840×2160→1920×1080→7680×4320→3840×2160`;The entire log does not`base=7680x4320`. It exits normally after stabilizing the frame for about 12 seconds, and does not pretend to be a long-term stress test.
- The original session file is maintained SHA by SHA; the injected test Main.qml has been restored, and the running component maintains its official donor identity. No modifications were made to real configurations, drivers, models or official packages.

The running directory is still`E:/项目/Veyra/tests/claude-sr-stage-20261028/app`, where the EXE has been updated. Final digest and hash see`E:/项目/Veyra/reports/sr-stage-freeze-20261028/FINAL.json`, the original evidence/test logs are in the reports and logs directories with the same names respectively.
