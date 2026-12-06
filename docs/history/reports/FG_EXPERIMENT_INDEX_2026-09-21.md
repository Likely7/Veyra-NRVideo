# frame generation experimental indexing and retry constraints

Checked on 2026-09-21, working branch codex/fg-stability-20260921.
This document is the entry point before continuing the performance experiment; failure only refers to the tested implementation and working conditions, and does not prove that the entire technical direction will never be valid.

| experiment | Current code status | Conclusion and evidence |
| --- | --- | --- |
| Same set of GPU costs instead of standalone P95 summation | Temporary entrance has been deleted | No reproducible gains, see non-NR experiment records below. Don't think of this estimator again as an untried new solution |
| Remove the display and clear the screen | Temporary entrance has been deleted | Reverted, please see non-NR experiment records for details |
| Optical flow history copy | Temporary entrance has been deleted | Reverted, please see non-NR experiment records for details |
| Native optical flow size is provided directly to DLSSG | Temporary entrance has been deleted | Reverted, please see non-NR experiment records for details |
| Increase graphics queue priority | Temporary entrance has been deleted | No repeatable improvement has been achieved and has been rolled back |
| XeSS keeps only one set of source frames pending | Two lines of experimental code have been removed and a recovery version has been built | The first version of blocking is activated; after immunity is activated, the throughput drops from about 52.25 to 49.48 source frames/second. Although the frame age/burst improvement is still not acceptable |
| NVOF overlaps with Video SR | The executable entry has been deleted | Unaccepted historical candidates; only retain failed conclusions to avoid repeated attempts |
| XeSS True Source Time Tips | The code is still there, VEYRA_TEST_XESS_SOURCE_TIMING is turned off by default | There is repeated evidence of throughput improvement, and the acceptance of complete rhythm and image correspondence has not been completed, so the repair cannot be said to be completed. |
| XeSS fence/deadline read-only diagnostics | Reserved, trace enabled by pressing the diagnostic switch | Used to distinguish dependent waiting from deadline waiting, not scheduling optimization |
| XeSS file playback XeLL `bLowLatencyMode=0` (2026-09-22 X2) | Withdrawn, only `VEYRA_TEST_XESS_LOW_LATENCY=0` diagnostic switch | Provider `SetEnabled` Returns -15, frame generation rejected; Intel guidelines require XeLL to be enabled. Don't try again |
| XeSS/FSR provider Present is moved to the auxiliary thread (2026-09-22 X3, solo flight, fence contract unchanged) | code removed | True super resolution +NR+4X source 51.0→23.8/s, GPU 95→44%, provider cycle estimate 15.9→26.3 ms, in-group 4.3→9.9 ms. Owner blocking happens to lock the source submission and provider rhythm; decoupling threads without rewriting the provider cycle estimate is a negative optimization |
| XeSS real source PTS interval for frameRenderTime (X1, corrected) | Enabled by default,`VEYRA_DISABLE_XESS_SOURCE_TIMING=1` control | Interval within group 4.96→4.27 ms, Present blocking p50 17.2→15.0 ms, source rate unchanged |
| Bounded preview skip frame preservation history (F2) | Enabled by default,`VEYRA_TEST_PREVIEW_SKIP_RESET=1` control | Reset 177→1, original frame interval p95 26.8→22.2 ms, source rate 53.5→50.8/s; pending naked eye acceptance |
| DLSS over-budget revision 2X group (F3) | Enabled by default,`VEYRA_TEST_FG_NO_REDUCED=1` control | See Execution Record §4.2 |
| Globally cancel DLSS admission/unrestricted admission late arrival generation | Executable A/B entry has been removed | The existing capture test dropped from about 204.10 to 184.76 submissions/second, expiration and input loss increased; the file test also severely regressed, and the official path was fixed using admission |

Checking src/include/tests did not find the first six temporary environment variable entries.
Off by default does not mean deleted; unaccepted candidates must not be silently enabled by default or included in release fixes.

## 2026-09-22 Supplement: The content location error is not a new scheduling route

Rectangular translation diagnostics with bounded acceptance again show 6X position error, analytical motion vector control is not eliminated;
This is consistent with [09-17 original record](../plans/POST_1_4_0_FIELD_FAILURE_REPAIR_PLAN_2026-09-17.md)
Medium square/sine fails, aperiodic details pass content dependent match.
Do not retry old controls such as reverse/zero/exact motion, camera matrix, FrameID type, serial wait, etc.
Nor should a diagnostic failure be considered as proof that the runtime library or scheduler is the sole cause.
The product parameters have not been changed this time. Added explicit diagnosis to retain the original threshold and failure exit code.
For evidence, see [Bounded Execution Records](BOUNDED_REPAIR_EXECUTION_2026-09-22.md). 

## Must be checked before continuing work

1. Check the index and original experiment records, including fixed waiting, blind queue deletion and other earlier failed directions.
2. If the retry has failed, first write down the new evidence, the substantial difference from the old implementation, and the success threshold; changing parameters does not count as new evidence.
3. A single hypothesis should be tested at a minimum first and revised with evidence at most once it fails. If it continues to fail, this modification will be withdrawn.
4. Also compare source frame coverage, gap tails, frame age, image quality, and features; don't settle for average FPS alone.
5. Record the source code archive, output directory, comparison results and deletion status. Do not treat retained diagnostic statistics as optimization benefits.

## original evidence

- [Independent repair execution record 2026-09-22](FG_INDEPENDENT_REPAIR_EXECUTION_2026-09-22.md)
- [Independent review and plan 2026-09-22](FG_INDEPENDENT_REVIEW_2026-09-22.md)

- [Non-NR Experiments and Fallbacks](FG_NON_NR_EXPERIMENTS_2026-09-20.md)
- [This round of XeSS experiments, candidates and step-by-step evidence](FG_STABILITY_PROGRESS_2026-09-21.md)
- [Execution plan and limited experimental requirements](../plans/FG_STABILITY_COMPLETION_PLAN_2026-09-21.md)
- [Current link review](FG_PIPELINE_REASSESSMENT_2026-09-21.md)
- [New bounded reconstruction scheme](../plans/FG_RUNTIME_REPAIR_PLAN_2026-09-21.md)
- [Cancel the capture counter-evidence of admission](DLSS_RECOVERY_REPAIR_2026-09-20.md)
- [Documentary counter-evidence of admission cancellation and serial budget](FG_CADENCE_REPAIR_ACCEPTANCE_2026-09-20.md)
- [Work record](../../WORKLOG.md)

Start archive d2ae8ee; the latest set of queued rollback records 53490a6.
This index update does not change product code, build, or run new performance tests.
