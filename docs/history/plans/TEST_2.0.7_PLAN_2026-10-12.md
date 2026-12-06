# 2.0.7 Local integration test package

The user is authorized to merge Claude's latest XeSS verified repairs and completed repairs of each branch into the local main to build the 2.0.7 test package. Starting point main a167831; independent branch codex/test-2.0.7-20261012. 66 old working tree, 509 dirty files, source tip are protected by archives/test-2.0.7-20261012/start.json and verified incremental bundle, and the original tree remains unchanged.

## scope

- Claude e46bbdf: Includes XeSS optical flow wiring and FSR-only optical flow initialization fixes for Codex f0fafdf; adds NVIDIA forward and backward consistency, AMD FidelityFX claim check and edge shield switch turned on by default. Automatic zero motion and NR/SR guidance maintain original path.
- Codex d883216: Contains 34f479e abnormally short capture timestamp incorrect reset fix, professional mode native video and QML real area unification and testing.
- Already maintained in main's UI, subtitles, playlists, capture saves, VFG mixes, DLSS 4.5 SR, freeze/overlay compatibility and audio fixes. Do not merge old RTSS studies, closed diagnostics, or withdrawn SR/Performance experiments.
- Document conflicts are recorded by both parties; the translation key (zh, ctx) retains all the values of main and adds Claude's four new keys. Only make necessary integration matches based on evidence.

## Build and Acceptance

1. Completely configure and build the current application and related test targets; version resource 2.0.7.0, display 2.0.7-test. Dependencies continue to use the reviewed SDK, DeckLink is clear, and FFmpeg retains PS5 slices256 and zlib subtitle support; the runtime library/driver/model is not changed.
2. Directional regression XeSS motion, FSR-only, capture cadence, graph/settings/presets, rendering lifecycle, HDR, subtitles and UI contracts; No more than 300 seconds for each sub-process tested and no more than 900 seconds for a single build.
3. GTA VI native 4K input, internal 1080p NR: XeSS switch, backend/magnification/motion source switch, restart save; professional window actual HWND and playback bar boundary return, GPU/software UI. Keep 33ms statistics and 250ms status publishing without adding production timers or increasing GPU priority.
4. Checks necessary performance and switch increments when there is no GPU competition; only reports software/GPU metrics for the native RTX 5070, without pretending to be an AMD real card, physical screen refresh/end-to-end latency, or long-term memory acceptance.
5. After sealing the measured product source code, merge it locally with main --no-ff and check the complete Git tree and old trees/dirty files. Create two complete portable test packages for NVIDIA and AMD, audit the PE, all files, running component manifest, license, source code/dependency source code and ZIP hash, and use the final package private data-dir to cold start.

Product unified E:/项目/Veyra/{archives,build,tests,logs,tmp,reports,test-packages}/test-2.0.7-20261012. The original test package/official package is not covered. Current authorization does not include GitHub push, Release, upload, or shutdown. Unvalidated items and failure evidence are written to reports and WORKLOG.

## Capture format constraints appended before building

The user is required to select the resolution first and then the format. MJPEG is marked in red with "not recommended" in parentheses, and the combination that does not actually exist causes an error without changing the format. The resolution will not be selected by default for a new device for the first time; valid historical settings will continue to be restored. Resolution/Framerate changes clear the specific format and the list only shows the full media identity provided by the device in the selected two axes. Invalid keys, driver rejections and connection failures are all clearly reported as errors. Compression connection/decoding failures are no longer automatically converted to RGB; explicit diagnostic RGB entries are retained. Draft two axes write existing JSON by device, and the capture-preferences.v1 format is not upgraded. Added strict combination/MJPEG single test, red menu Qt test, new device/draft restart/invalid selection/full format reachable and original save/continue/auto-restore real GUI return.
