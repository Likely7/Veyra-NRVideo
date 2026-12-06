# XeSS multi-frame rhythm migration plan (A-2, not yet started)

Upstream:`Coldwood1026/OptiScaler`(GPL-3.0, fixed commit `70676c5f`, 
`OptiScaler/proxies/XeFGPacing.h`, line 853). local clone in
`third_party_local/community/OptiScaler`(gitignore, not included in Git).
Provided by:`runtime_local/intel/experimental/libxess_fg.dll` 1.3.1.78 (same audit identity as unlocked by A-1).

## question

When only 2X is used, the generated frames are exactly one per frame, and the spacing is no problem. >2X when the provider puts the generated frames in a burst **back to back**
It is handed over to the swap chain, and finally the last frame is suppressed by the current limiting block → the look and feel is "a string squeezed together and then an empty section",
The frame counter doubles but the motion is uneven. The "last frame" also carries two identical timestamps (4X actual measurement `0, i, 2i, 2i`). 

## Upstream practices (verified item by item)

| item | RVA | Notes |
| --- | --- | --- |
| Present thunk | `0x25C0` | `jmp 0x21F730` + 11-byte int3 padding → 16-byte slot, whole slot redirection possible, no code holes required |
| Present call point return address within the loop | `0x2202ED` | The only loop call that needs to be rhythmic |
| Last frame present return address | `0x220467` | The provider schedules it himself and cannot repeatedly timestamp it. |
| Scheduling thunk / function | `0x3100` → `0x21EE30` | Provider's own frame scheduler; signature `bool(ctx, burst, gate, timing, index)` |
| ring snapshot thunk / function | `0x4DA0` → `0x224CF0` | Fill in 16 bytes `{number of samples, median duration}`; `timing` The parameter is it |
| burst relative to present arg5 | `-0x38` | `count = *(u64*)(burst+8)` = Number of frames generated in this burst |
| gate bytes | `burst+0xC0` | scheduler arg3 = `gate & 1` |
| scheduler switch | `ctx+0x340`(current limit) / `ctx+0x341`(enable) | Both are mutually exclusive with current limiting: the scheduler is idling when current limiting takes over, and these two bytes must be asked first. |

upstream `Detour` It only intervenes when the return address is equal to the two RVAs in the above table, and other present are forwarded as they are.
If the scheduler is unavailable (current limiting takeover), wall clock throttling is returned; the upstream later added a timestamp hook for more detailed alignment.

## Our transplant scope (decided in this round)

**Only transplant the core scheduling call** (corresponding to the "ScheduleFrame is the call" layer in the upstream document):
1. `ThunkHook`(Already exists, A-2 forward submission `50e4c9c`, including 8 single tests) take over `0x25C0`, overall redirection after verifying the 16-byte shape;
2. Replacement functions are filtered by return address, only for `0x2202ED` loop present tune `ScheduleFrame(ctx, burst, index)`; 
3. `ScheduleFrame` Replicate upstream parameter reconstruction:`gate = burst[0xC0]&1`, `timing = ringSnapshot(ctx+0x168, &block)`, 
   Check first `ctx[0x340]==0 && ctx[0x341]!=0`, it will not be called if it is not satisfied (to avoid "silent idling being regarded as having taken effect");
4. Do not migrate the timestamp/deadline hook (upstream 0x3430/0x7A30 layer) and wall clock fallback--
   First check whether the core scheduling has solved the burst squeeze, and then decide whether to add it;
5. Install only in XeSS sessions and request ratio > 2X, rollback on exit; rollback on failure and keep 2X.

## Acceptance method (can be done on this machine)

- After installation, run `veyra.exe --fg-xess --fg-multiplier 4 --smoke-seconds 15 <video>`; 
- capture present interval (the XeSS presentation callback has count and presentId) to see whether the generated frame interval is from "string + gap"
  become close `Real frame period / multiple`; 
- Counterexample check: the return address must be completely forwarded when it is not two call points (the behavior is unchanged compared to 2X);
- Crash/hang will be regarded as a migration failure and rolled back, and "can run" is not allowed to pass.

## risk

This is the deepest internal rewrite of the entire project: after the present thunk is redirected, any parameter reconstruction errors will be directly
Hit the swap chain commit path. Risk control can only be: strict return address filtering, scheduler switch pre-check, rollback,
and enabled only within high-magnification XeSS sessions. **Until it is completed, generated frame spacing >2X will continue to be marked "Unverified". **
