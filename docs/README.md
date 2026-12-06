# Veyra development documentation

Your daily routine only starts from these entrances:

The current independent branch has completed the continuation and has not yet been submitted: [vertical synchronization wait upper limit 3 ms](VSYNC_JITTER_WAIT_2026-11-02.md). 

Latest merged into local main (not released): [11-01 merge record](MAIN_INTEGRATION_2026-11-01.md),[ frame generation rework and VFG automatic control](FG_NO_LATENCY_GROWTH_2026-11-01.md). 

Recently merged into local main (unreleased): [ frame generation Intermittent frame drops close to refresh rate](FG_60HZ_PACING_2026-10-31.md), [NVIDIA low-latency third gear](NVIDIA_LOW_LATENCY_2026-10-28.md), [RX 7000 NR](AMD_RDNA3_NR_PLAN_2026-10-29.md),[screen capture and capture audio](CAPTURE_FPS_AUDIO_REPORT_2026-10-27.md). 

1. [Current project status](CURRENT_STATUS.md): Official version, active work, paused items, field issues and acceptance boundaries.
2. [Development and Validation](DEVELOPMENT.md): Unique construction trees, builds, regressions, run donors and path rules.
3. [Current work log](WORKLOG.md): Actual results and continuation information in progress.
4. [Project finishing execution record](PROJECT_MAINTENANCE_EXECUTION_2026-10-27.md): This round of cleaning and restructuring.
5. [Branches and work-tree archives](BRANCH_ARCHIVE.md): Reserved items, retired branch tips and recovery methods.
6. [2.1.1 User update instructions](RELEASE_NOTES_2.1.1.md) Corresponds to [source code/build](BUILD_2.1.1.md). 
7. [Interface code and responsibility boundaries](ARCHITECTURE.md): Where to find bridge modules and QML components.
8. [Current double super resolution construction](DUAL_SR_PLAN_2026-10-28.md):Basic SR→Reduce AI results→Second SR; Covers the early single-layer solution and 4K limit on the same day. Then add [Supersampling option](SR_SUPERSAMPLE_2026-10-28.md): Single-shot RTX video super resolution to a higher size and then accurately retracted.

Historical planning, troubleshooting, and release processes are concentrated in [History Index](history/INDEX.md). Old path comparison [PATH_MAP.json](history/PATH_MAP.json); "Current/Unmerged/Unreleased" in these historical files are interpreted based on the original date.
