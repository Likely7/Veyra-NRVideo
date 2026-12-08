# Xbox/NVIDIA fork changelog

## 2.2.10

- UniFace (`uniface_256.onnx`) as an alternative GAN backend: conditioned on the enrolled FFHQ-aligned source frame (pack v6) instead of an embedding, with a 256px pipeline. Model preference: UniFace, then inswapper fp32, then inswapper fp16.
- Fixed the sRGB decode in the swap shader (`s + 0.055`; was `s - 0.055`), which had crushed every swapped pixel's tone (worst at glancing angles). Warp gain matching had been masking it.
- Wider swap ellipse and gentler contour erosion (-0.03 in GAN mode) so generated brows/eye corners fully replace the target's instead of showing through at the ends.
- UniFace colour matching in the swapper worker: per-channel global mean/std match to the live target crop plus a local shading transfer (blurred target/generated ratio), so generated tone follows the scene light.

## 2.2.9

- Targeted face swap (opt-in, off by default): a beauty node can replace one enrolled target face with an enrolled source face, and nothing else. The chain selects the pack (`BeautyDetection.swapPack`, a folder under the app-data `face-swap/` directory); packs are built with `scripts/face-swap/enroll.py` from target and source photos (several angles help). An ArcFace identity gate locks only the enrolled target face — other people are never swapped — and the swap fades out past the pose limit.
- Two swap paths share the gate and the blend mask: a landmark warp of the enrolled source crop (always available), and the InsightFace inswapper GAN when `inswapper_128.onnx` (fp32 preferred) is present in `runtime/models` or `runtime_local/models`. The swapper's embeddings are enrolled per pack entry alongside the gate embeddings. Without the model the warp path runs unchanged.
- Settings: per-node `swap`, `swapStrength`, `swapMatch`, `swapMaxPose` and `onlyTarget` (preset library v35 / chain session v30), with editor rows under the beauty node and a pack picker in the shared face-detection group.

## 2.2.8

- Merged upstream Veyra 2.2.5 (155 commits past the 2.2.7 merge base: Xbox V1/V2 transport engines behind one source interface, `fgSmooth` pacing with fixed-refresh and G-SYNC cadence fixes, D3D12 in-swapchain subtitles and GameSub HUD overlays, VFG border/drag fixes, portrait and audio fixes). The fork keeps its `[xbox-stats]` health line, computed gamepad physicality with the `VEYRA_XBOX_LEGACY_PHYSICALITY` fallback, fail-soft keepalive, asynchronous Xbox start, curated presets and portable installer. Upstream's native Xbox resolution selection, streaming-token renewal and 401/403 token refresh replace the fork's own versions of those.
- The patch now sits on official Veyra 2.2.5, whose package uses the stable `app/` layout. The installer copies the fork player and the QML files that differ into that `app/` folder and rewrites `app/package-manifest.json` (version, patched entries' sizes and hashes) so the launcher's own checks still pass. The fork number stays above upstream (2.2.5) so the launcher and the in-app update check keep the fork player. Official 2.2.5 still ships DLSS Super Resolution 310.9.16.

## 2.2.7

- Merged upstream Veyra 2.2.3 (the `v2.2.3` release source, 106 commits: NR Tuning Studio, native-size 1:1 AI Deblur, adjustable VFG render resolution, frame-generation budget and pacing work, border guard, source-specific presets) and upstream `main`. The fork keeps its Xbox resolution request, asynchronous start and reconnect budget, streaming-token renewal, `[xbox-stats]` health line, gamepad physicality switch and installer. Upstream's Xbox frame-ready event is adopted.
- Fixed the installer shipped with 2.2.5 and 2.2.6: it still expected a 2.2.4 payload on an official 2.2.1 base, so `Install.cmd` stopped with "This installer expects payload 2.2.4" before installing. Setup now reads the patch version from `payload.json` and the official base package from `base.json`, so it needs no edit per release.
- The patch now sits on official Veyra 2.2.3. The package script compares the player's QML module with that official package and ships every file that differs, so the player never loads QML from another version. The separate DLSS Super Resolution download is gone: official 2.2.3 already ships 310.9.16.
- CI checks `base.json`, rejects a hardcoded installer version, and requires the fork number to stay above the official base.
- Known issue (upstream 2.2.3 engine): the new frame-generation admission steps 8× down to 2× when a group's predicted cost nears the 33 ms budget. On the 1440p30 fixture (RTX 4080 SUPER) `GTA 6 - Smooth 240` held 240 fps in 5/5 runs on fork 2.2.6, 1/5 on official 2.2.3 and about 1 in 6 on 2.2.7. Balanced 120, Clean 60 and High Quality 90 hold their rates. Keep 2.2.6 installed beside 2.2.7 if 240 fps matters more than the 2.2.3 features.
- The fork number stays above upstream (2.2.3) so the launcher and the in-app update check keep the fork player.

## 2.2.6

- Ship the curated example presets in the patch package. The package now carries the six-preset set from the repository `presets/` folder (Clean 60, High Quality 90, Balanced 120, Smooth 240, Smooth 240 HDR, Smooth 240 Ultra) instead of a stale duplicate under `scripts/xbox-portable/presets/`, which is removed so `presets/` is the single source of truth.
- The installer copies the presets into the installation's `presets/` folder; the README preset description matches the six-preset set.

## 2.2.5

- Merged upstream Veyra 2.2.2 (171 commits) into the Xbox/NVIDIA fork. The fork keeps its Xbox resolution request, asynchronous session start, reconnect and VRAM handling, streaming-token renewal, the once-a-minute `[xbox-stats]` health line (`maxGapMs`/`lateUnits`), the gamepad physicality switch and the portable installer. Upstream's native-size Xbox software decode, controller-only sessions, the D3D11 decode option, queue-depth statistics and video RTP window tracking are adopted.
- The fork number stays above upstream (2.2.2) so the installed launcher and the in-app update check keep the fork player.

## 2.2.4

- Presets: six measured GTA VI presets replace V9 and Smooth 120. `GTA 6 - Smooth 240` (VFG Medium 8×, the new default), `GTA 6 - Balanced 120` (Medium 4×), `GTA 6 - Clean 60` (High 2×), `GTA 6 - High Quality 90` (High 3× with NR off), `GTA 6 - Smooth 240 HDR Input` (RTX HDR off for HDR capture cards) and `GTA 6 - Native Response`. DLAA is off in all of them (no visible gain on a compressed 1440p stream, and it costs frame-generation time). Super resolution stays off because the stream is already native 1440p. Capture-to-present latency measured the same at 2×, 4× and 8×.
- The guide explains why VFG High stops above 2× at 1440p: generation would take longer than the 33 ms frame budget, so Veyra shows the real 30 fps instead.

- Builds without the CUDA driver headers compile again (upstream regression in `VfgBackend::capture`; also proposed upstream). The released 2.2.3 player is built with those headers and is unaffected.
- The setup guide explains that an official release numbered above the fork, applied from Check for updates, replaces the fork's player.
- `SHA256SUMS.txt` uses LF line endings, so `sha256sum -c` verifies the ZIP on any system. The 2.2.3 release asset was replaced with the LF copy; the checksum itself is unchanged.
- Repository: Dependabot checks the GitHub Actions versions weekly (`.github/dependabot.yml`). No workflow changes.
- Security: the 22 CodeQL findings are fixed in the source (wide index and energy arithmetic in the player, tests and the vendored SoundTouch, wide-string formats in the virtual camera setup, a bounded content type in the test server, a random prototype id). Casts only; the player's behaviour is unchanged. `main` is branch-protected (no force push or deletion).
- The G-SYNC profile check links again: its test fakes the VSync diagnostic that the controller now calls (an upstream test gap).
- GitHub Actions: the six action versions are bumped to their current releases by Dependabot (commit pins checked against the tags). The upstream star-history workflow, which writes to the repository with a third-party action, is limited to the upstream repository.
- README: merged upstream's warning about the `veyra-nrv[.]com` impersonation site and added the fork's download guidance.
- Xbox stream health: the once-a-minute `[xbox-stats]` line also reports `maxGapMs` (longest gap between video units) and `lateUnits` (gaps over 25 ms), so a hitch can be told from a network or decode problem.
- Xbox keepalive: a failed streaming-token renewal no longer skips that round's keepalive; the renewal retries 120 s later.
- Xbox input, matching XStreaming: the client advertises no touch points and declines touch-control layouts the console offers (every session); when a PC controller is forwarded, input physicality is computed from the inputs in use and virtual physicality is 0. Set `VEYRA_XBOX_LEGACY_PHYSICALITY=1` to restore the previous behaviour for all three. Pad physicality is not yet verified in a game.

## 2.2.3

- Based on official Veyra 2.2.1: the two 60→30 cadence modes, reticle and HUD protection for frame generation, video denoise, NVIDIA Image Scaling, original-picture capture start and the GPU cost reductions. Setup now uses the 2.2.1 NVIDIA package as its base.
- Xbox sessions longer than four hours keep their keepalive. The streaming token is renewed five minutes before it expires and after a rejected request. In a five-hour field session the keepalive was rejected from 4 h 05 min and the console closed the stream 55 minutes later.
- The log records the received and decoded frame rate, bitrate, drops and decode time of the Xbox stream once a minute.
- Software decoding uses upstream's native-size decoder path.
- The patch contains only the player and two QML files. The launcher, update worker, shaders, virtual camera and runtime DLLs are the official 2.2.1 files. The build now includes AMD FRC, the libass subtitle renderer and RIFE.
- Three presets for a 30 fps game in a 60 fps stream are included. `GTA 6 - Native Response` no longer stores an out-of-range frame generation multiplier, which stopped Veyra from saving its session while that preset was active.
- Setup can copy presets, settings and LUTs from an earlier installation with `-CopySettingsFrom`.

## 2.2.2

- Xbox Remote Play retries on the session thread after recoverable disconnects. The playback loop stays responsive through the retry delays and resumes with fresh frame history.
- Fullscreen VRAM protection uses the current Windows GPU budget as well as sustained memory growth. It preserves the stream and processing settings when returning to a window. The watchdog defers rebuilds when there is insufficient headroom.
- Capture audio diagnostics summarize frequent clock-mode transitions without changing audio sync.
- Running `Install.cmd` launches the installed app automatically.

## 2.2.1

- Added Auto, 1080p, and 1440p Xbox Remote Play requests and native-size software decoding.
- Fixed Xbox controller forwarding and session teardown. Updated the bundled DLSS Super Resolution dependency.
