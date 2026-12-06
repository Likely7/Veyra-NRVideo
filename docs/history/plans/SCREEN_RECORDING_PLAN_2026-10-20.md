# Real-time recording (processed picture) construction plan - 2026-10-20

> Subsequent fixes have been expanded to include sound, background encoding/ending, and automatic segmentation when output changes, replacing the behavior of "no audio" and "setting changes to end recording" in the first version below. The current implementation and acceptance can be found in [Claude took over the report](../reports/CLAUDE_HANDOFF_REPORT_2026-10-22.md). The following remains the design history of the first edition.

## 1. Demand

Users requested to add recording function to the software:

1. Record to the **processed picture** (that is, the picture after NR / super resolution / frame generation, not the source picture);
2. The settings page can set the recording position, bit rate, etc.;
3. Professional mode adds a recording button next to the screenshot button with **appropriate animation** and **3-second countdown**;
4. After completion, a new **test version** will be built and delivered to users for actual testing.

## 2. Design trade-offs

### 2.1 What is recorded: the frame presented

Recording hung on live rendering point: every time `presenter.present()` Once the picture is actually submitted, the same frame is handed over to the encoder.
Therefore, what is recorded is the frame that the user saw at that time, including the results of NR, super resolution and frame generation.

- Real frames come from the output texture of the augmentation map (`graph->videoFrameResource(slot)`); 
- frame generation generates frames from the generation pool (`graph->generatedFrameResource(slot)`); 
- **When XeSS holds the swap chain by itself**, the generated frames are not in the enhanced graph, and only the real frames are taken for recording. This is consistent with the restrictions on export paths
  (The export side also rejects XeSS frame generation textures), do not pretend to be able to record pixels that are not there.

### 2.2 Which encoder to use: reuse product export encoder

`LiveRecorder` Use directly `sink::openVideoEncoder()`, that is, the NVENC of N card (D3D12 zero copy) and
The Media Foundation hardware MFT of A card has the same path and the same set of capability boundaries as video export:

- HDR output is fixed to HEVC Main10 (H.264 does not accept 10bit), which is consistent with export;
- HDR from non-N cards will be explicitly rejected (the system encoder is only 8bit) and will not be secretly downgraded to SDR.

**There is no need to write another set of coding logic**, and no new runtime library is introduced.

### 2.3 No stuck playback: writing files is not in the playback thread

The encoder works on the real-time thread (it requires textures for the augmented graph), but the container writes are placed on a separate thread:

- The encoder callback puts the stream packets into the bounded queue (240 packets, high buffer level 160);
- The file writing thread is responsible for `avio_open` / `avformat_write_header` / `av_interleaved_write_frame` /
  `av_write_trailer`; 
- When the queue reaches a high buffer level, frames are dropped and counted, rather than blocking playback. A slow disk only affects recording, not playback.

In addition, a configurable **drain timeout** is added to the encoder (`EncoderConfig::drainTimeoutMs`): Export can wait
10 seconds, only wait 2 seconds for recording to avoid slow GPUs from getting playback stuck behind the encoder.

### 2.4 Files and packaging

- Container MP4, time base 1/1000000, PTS is taken from the real clock, so the recorded duration and rhythm are correct;
- file name `Veyra-YYYYMMDD-HHMMSS.mp4`, the directory is selected in the settings, the default is "Video/Veyra";
- Color metadata is written as BT.2020/PQ or BT.709 according to HDR/SDR respectively.

### 2.5 Life cycle

| event | Behavior |
| --- | --- |
| User click recording | The interface counts down for 3 seconds (animation) and sends a request to the engine after the end. |
| Engine receives request | Open the encoder and file in the engine thread and start recording |
| Playing | Encode this frame after each render commit |
| User stopped / session ended / **Settings changed (rebuild enhanced graph)** | Close the file (write tail index) and report the path |
| Encoder or write file failed | Turn off recording and the interface will give a clear reason |

**Setting changes will end recording**: Enhanced image reconstruction will replace all textures, and the NVENC resources registered by the recorder will become invalid.
Therefore, it must be finished first and then rebuilt, and the user must be clearly informed, rather than producing a file with mismatched head and tail.

### 2.6 Boundaries of this version (clearly not done)

- **Audio track not included**: Only screen recording, this version does not do audio mixing.
- Only MP4 is released, not MKV.
- New frames are not continued to be written when paused (so there are gaps in the file timeline), and this version does not fill the paused segment with repeated frames.
- Recording does not change the playback rhythm statistical caliber (UI 33ms / 250ms rhythm remains unchanged).

## 3. Change list

| document | change |
| --- | --- |
| `include/veyra/engine/LiveRecorder.h`, `src/engine/LiveRecorder.cpp` | New: recorder (encoder + encapsulation + file writing thread + bounded queue) |
| `include/veyra/sink/VideoEncoder.h` | `EncoderConfig` Increase `drainTimeoutMs` |
| `src/sink/NvencD3D12Encoder.cpp`, `src/sink/MfVideoEncoder.cpp` | Use configurable drain timeout |
| `include/veyra/engine/EngineController.h`, `src/engine/EngineController.cpp` | Recording request/snapshot API, render point encoding hook, rebuild and end-of-session wrap-up |
| `include/veyra/ui/QmlPlayerBridge.h`, `src/ui/QmlPlayerBridge.cpp` | Recording properties and methods, preferences (location/code rate/frame rate/encoding), polling release status |
| `qml/Veyra/ProPage.qml` | Record button next to the screenshot button: red dot breathing animation, 3-second countdown and digital bounce |
| `qml/Veyra/SettingsPage.qml` | Recording settings partition |
| `i18n/catalog.json` | 30 new pieces of copy, available in four languages |
| `CMakeLists.txt` | mount `src/engine/LiveRecorder.cpp` |

## 4. Acceptance

1. Build:`veyra_qml_ui` + QML smoke + UI contract + translation check target passed;
2. `i18n/extract.py --check` No missing translations and no placeholder issues;
3. The QML smoke test will actually instantiate the modified ProPage, and syntax or attribute errors will fail directly;
4. Packaged into a local test package with the same set of running components as 2.1.0 (only EXE and QML are replaced, the running component bytes are unchanged),
   After the cold start verification is passed, it will be delivered to users for actual testing;
5. **Real card recording effect, duration, image quality and dropped frames are confirmed by user actual measurement**, and no passing is declared in this round.
