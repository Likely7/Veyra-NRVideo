# Performance diagnostics

Select 3, 5 or 10 minutes in "Settings → About → Performance Diagnosis" and then play or capture normally. Press Ctrl+Alt+M when encountering stutter. You can end it early and the analyzer will process the recorded part. After completion, you will see the report folder and ZIP in "Diagnosis" under the recording directory.

Reports include input and present frame times, settings changes, system load, manual flags, and logs related to the current session. Actual screen refresh and end-to-end latency need to be measured separately. The diagnostic package is saved to the local machine by Veyra and the analyzer is run locally.

- `report.html` Used to view stutter occurrence time, frame interval and reasons that can be confirmed by the software.
- `SUMMARY.md` and `report.json` Provides readable summaries and structured metrics.
- `frames.csv` and `raw/` Preserve frame-by-frame data and original diagnostic information.

Comes with the program `veyra_frame_analyzer.exe` A diagnostics folder, ZIP, legacy frame-by-frame CSV or playback log can be reanalyzed. The command line examples use files in the current directory.

```powershell
.\veyra_frame_analyzer.exe analyze.\Veyra diagnostic.zip --out.\analysis
.\veyra_frame_analyzer.exe compare .\baseline.zip .\candidate.zip --out .\comparison
```

When doing version comparison, use the same screen, capture format, frame generation gear and display synchronization settings. Separately view the preparation stage when starting playback and the frame time of stable operation.

## Files in the data package

| document | content |
|---|---|
| `raw/trace.csv` | Frame-by-frame recording, the format is the same as [Private Frame-by-Frame Recording](PRIVATE_FRAME_TRACE.md) same(`veyra-frame-trace/1`), the streaming writer writes to the disk while recording, and also contains user marks `Mark`. extra head `writer=veyra-diagnostic-stream/2`, `started_utc_ms`(aligned with log time),`finalized`.  |
| `raw/telemetry.csv` | One line per second: system and Veyra's CPU, Veyra memory, each GPU engine usage (Windows "GPU Engine" counter, divide Veyra and other processes, and note the names of other processes with the highest occupancy), GPU dedicated video memory, NVIDIA frequency/power consumption/temperature/frequency reduction reasons (driver comes with `nvml.dll`, leave it blank if not), the longest interface thread interval, and engine statistics per second (submit frame rate, 1% low, capture frame rate, P95, etc.). |
| `raw/snapshot.json` | Environment at the beginning: system version, CPU, memory, each graphics card and driver, HAGS (actual status reported by the kernel driver), display (resolution, refresh rate, interface, HDR), game mode and "windowed game optimization", power plan and power mode, whether to use battery, known modules injected into Veyra, known overlay and screen recording software running, number of other Veyra instances; Veyra version, settings on the interface, some playback preferences. |
| `raw/events.json` | Marks, changes in interface settings during recording (name, before and after values, time), ending method, number of records and number of discards. |
| `raw/veyra-log.txt`, `raw/veyra-log-head.txt` | Logs written during recording, as well as the beginning of this startup. |

## Analytical methods

- **Timeline**: All events use the same monotonic clock (100 ns), logs are `started_utc_ms` Converted to the same timeline.
- **Stable Segment**: The 2 seconds after the start of each playback and each rebuild are not counted in statistics, but still appear on the frame-by-frame tables and graphs.
- **Expected interval**: Take the median of the present interval according to the setting version; when the multiple or gear is changed midway through the record, each segment will use its own expected value, and a separate "by setting version" table will be listed in the report.
- ** stutter **: A present interval exceeds 1.5 times the expected interval and is more than 4 ms longer. Adjacent stutters within 1 second are merged into one event, and the stutter continues to be cut into a section every 2 seconds.
- **Attribution**: Compare the time spent by this frame in each segment of "Arrival→Start Processing→GPU Ready→Present Call" than usual. The period with the largest increase and accounting for more than 30% of the extra time is the reason; there is reconstruction nearby and is recorded as "reconstruction". The batch of frame generation that was skipped before evaluation (budget rejection or multiple reduction) is recorded as "generated frames were skipped or discarded". The GPU reason is to find the GPU stage with the largest deviation in time consumption at the same time. Waiting in the engine loop (`controlAndSchedule`, `ReadyWait`, `DeadlineWait`) does not count CPU overhead.
- **1% low**: Gives both the "99th percentile scaled frame interval" (how the interface and RTSS read it) and the "average of the slowest 1% of frames", calculated second by second over a 10 second window.
- **Display side**: Only DXGI frame statistics (in the log `display-latency`, `display-stats`), are approximate; actual screen refresh requires external tools.
- **GPU Timeline**: The logger writes one file per second to the processing queue and the present queue. `GpuClock` (`GetClockCalibration` The obtained GPU timestamp and the recording clock at the same moment), the analyzer switches the GPU timestamp to the recording timeline accordingly, and gives "present call→can be on-screen" (the present scaling of this frame is completed on the GPU, separated by real frame/generated frame), "start processing→GPU starts", and the idle time of the GPU between the processing of two adjacent frames (no calibration required). No old records `GpuClock` Only one free item is given.
- **Screen Window and Priority**: From the log statistics, the number of seconds the screen window has no area/rectangle/burrowed, as well as the number of GPU priority switching and overload guard triggers.

Automated recording (`--diagnostic-trace`) is a quiet mode: the timing capsule and prompts are not displayed to prevent it from covering the screen and changing the present path; when recording manually, the small capsule will not cover the screen when the screen is full screen and the control bar is hidden.

## rule

| serial number | Discover | Main basis |
|---|---|---|
| R1 | NVIDIA Smooth Motion for Veyra | loaded in process `NvPresent64.dll`(The evidence includes the number of Presents per second and the DXGI count. When turned on, the latter is approximately twice the former) |
| R2 | RTSS, GamePP injection | `RTSSHooks64.dll`, `GPP64.dll` Wait has been loaded; stutter extra time will become severe when present is called. |
| R3 | The driver may force vertical synchronization to be turned off | The median time from present to on-screen under fixed refresh is less than 1 ms |
| R4 | Monitor variable refresh follows Veyra | More than half a second variable refresh is in effect while Veyra's variable refresh switch is off |
| R5 | Stutter appears at a fixed period (beat frequency) | stutter start intervals are stable (dispersion less than 25%), and stutter is mostly beat, present, or unattributed |
| R6 | The capture card sends frames unevenly | Inter-arrival standard deviation is greater than 1 ms and P99 is greater than 1.3 times the median |
| R7 | capture card clock drift | The "arrival minus timestamp" change in the first and last tenth period exceeds 300 ppm (calculated only when the timestamps are consecutive) |
| R8 | Deduplication judgment is unstable | The input lost by deduplication is between 5%–42% |
| R9 | frame generation exceeds GPU budget | Generation frames dropped or evaluated before skipped by more than 5%, or frame generation pair rejected by more than 5%, or frame generation GPU P95 close to source interval; periodic retries will write evidence |
| R10 | Other programs heavily use the GPU | Other processes GPU occupy more than 30% of P90 |
| R11 | GPU is frequency limited | On battery or power save mode, or NVIDIA reports high percentage of seconds where power consumption/temperature is downclocked |
| R12 | Insufficient CPU or engine thread is stuck | The system CPU P90 exceeds 90%, the engine has many stutter records, or the stutter is mainly queued in the engine. |
| R13 | Change settings or jump multiple times | Rebuild more than once per minute, and at least 3 times |
| R14 | The picture is synthesized by the system (window mode) | More than 80% of the seconds are composed using composed |
| R15 | It takes a long time to start or turn on effect compilation for the first time | The creation or compilation at the beginning of the log takes more than 5 seconds |
| R16 | Video memory is tight | Veyra VRAM exceeds 90% of budget |
| R17 | "1% low" reading step jumps | The 10-second window P99 readings fluctuate widely, while the slowest 1% average change is less than half |
| R18 | Stutter mainly occurs in GPU processing | The frame generation budget is not exceeded, but more than half of the extra stutter time is in the GPU segment. |
| R19 | The long interval comes from the timestamp of the video source itself (variable frame rate video source) | The timestamp of the file source jumps at long intervals ≥ 1.5 times the median; this type of stutter is classified as "discontinuous source timestamps" and does not participate in the R5 cycle judgment |
| R20 | The screen is always covered with interface elements, and the screen is synthesized by the system. | In the log, more than half of the time the screen window is dug by the interface (regionType=3) |
| G0/G1/G2 | Overall smoothness / Incomplete recording / Main stages explained when rules are missed | — |

The interface only displays the first three items, and the titles and suggestions are displayed according to the interface language;`report.json` inside `id`, `evidence`, `params` For development troubleshooting.

## privacy

- Replace the username in the path with `%USERNAME%`;Does not include images, screenshots and videos.
- The interface settings only take switches, values, and short texts. Items whose names include account numbers, host addresses, PINs, tokens, passwords, etc. are not recorded; playback preferences only retain a few items related to playback and rendering, excluding playback history, download addresses, and paths.
- Other processes only record the process name of the one with the highest GPU usage, and whether known overlay and screen recording software is running.

## automation

`--diagnostic-trace <directory> --diagnostic-seconds <30–1800>` A recording is started at startup and analyzed and packaged after completion for automated testing and version comparison. Older versions that do not recognize this parameter will open the following directories as film sources, and do not pass them to older versions.
