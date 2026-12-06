# Capture card internal FG timeline repair (2026-09-14)

## Baseline and Range

- Repair branch:`codex/capture-fg-clock-repair-20260914`
- Roll back checkpoint before repair:`d9a94eb` (`chore: checkpoint before capture FG clock repair`)
- This round only repairs the FG time anchoring, diagnosis and status copy of real-time capture/test playback; it does not modify the NVIDIA runtime, SDK, FFmpeg or the user's existing capture audio device selection.

## root cause

Physical capture When internal FG is turned on, the old path maps the source PTS to the host time once at the start of the session. The capture card's actual callback is about 59.94fps, while the negotiated/nominal cadence is about 60fps, a difference of about 0.1% that adds up to hundreds of milliseconds of cutoff error over a few minutes. The program then rejects all FG candidates that are too late, and the UI will continue to output false alarms as "overload" below the target.

appear simultaneously in the feedback log `callbackFps=59.94`, `gpuReadyP95Ms` About 2.9ms,`gpuFgBatchP95Ms` About 5.7ms, but `remainingDeadlineMs` Already at ~-289ms; this is not NR/SR or GPU OOM.

## Fix content

1. `PresentationScheduler` Increase `resetPair()`, clearly distinguish between the continuous file timeline and the live input pair timeline.
2. Physical capture, PS5 and file-backed live replay are re-anchored to input arrival time with each new A/B pair in the FG path. The source PTS is still used for history, motion, and FG interpolation; the current A/B pair still internally maintains a rhythm of generated and real frames at PTS intervals.
3. DLSS FG in `Evaluate` Before re-anchoring, the admission budget will not be faked relaxed due to old timeline drift; XeSS/live FG also uses the same pair of frame anchors before rendering.
4. The real-time status is changed from "overload" to "frame generation limited" to avoid posing insufficient software deadlines as physical GPU overload.
5. New 59.94/60Hz five-minute drift simulation added to contract testing: a single anchor will lag behind by approximately 300ms, and the FG cutoff for pair-by-anchor remains within the current input pair.

## Actual verification

Build command:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Root 'C:\Users\123\Desktop\Veyra DLSS Video Player' -Preset x64-release -BuildDirectory 'C:\Users\123\Desktop\Veyra DLSS Video Player\out\build\capture-fg-clock-repair' -FfmpegRoot 'C:\veyra-deps\ffmpeg-ps5-dav1d-installed'
```

- First full build: 216/216, exit 0.
- Final incremental rebuild: 20/20, exit 0.
- `veyra_repair_contract_tests.exe`: 109 checks, 0 failures. 
- `veyra_live_timing_tests.exe`: All PASS.
- `veyra_presentation_worker_tests.exe`: All PASS.
- `veyra_fg_admission_tests.exe dlss 2/3/4 ...`: All three magnifications are exit 0; DLSS Create/Evaluate, 40 original frames, NR 40 times, D3D12 debug errors=0.
- `veyra_live_presentation_tests.exe ... --overload`: Resource boundaries, access statistics, shutdown and release are all PASS; log records `timeline=capture-pair`. 
- `veyra_live_presentation_tests.exe ... --source-gap`: Source wait, resume, EOF drain, cross-epoch all PASS,`EOS frames=3600 ready=3600 presented=3600 cancelled=0`. 
- `git diff --check`:pass.

## Unfinished real card border

This round does not occupy the user's capture card, nor does it perform A/B on the user's RTX 4070 Ti and RTX 5070 with the same material; there is no measurement of monitor scanout, temperature, power consumption or actual physical screen latency. Therefore, the automated playback pass cannot be written as the user's actual card has been accepted. The next step should be to use the repaired program to re-capture 30–60 seconds of logs under the same conditions of original capture format, NR/SR off, and internal DLSS FG on, and confirm. `timeline=capture-pair` And the deadline no longer monotonically falls into negative values of hundreds of milliseconds.
