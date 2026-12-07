# Veyra CLI & Local IPC Protocol

Veyra QML (`veyra_qml_ui` / `Veyra.exe`) provides a lightweight command-line interface, single-instance media handoff, and a local NDJSON IPC server for external launchers and cast bridges.

## 1. Command-Line Arguments

```text
veyra_qml_ui.exe [options] [<media-path-or-url>]
```

| Argument | Description |
| --- | --- |
| `<media-path-or-url>` | Positional local file path, SMB/UNC path (`\\server\share\file.mkv`), network URL (`http://`, `https://`, `rtsp://`, `rtp://`, `udp://`), or `veyra://play?url=...`. |
| `--start-position <sec>` | Optional initial seek position in seconds (floating-point, `>= 0`). |
| `--subtitle <path>` | Optional external subtitle file path to load after opening. |
| `--ipc-name <name>` / `--ipc-name=<name>` | Override the local IPC pipe/socket name (default: `veyra-qml-ipc`). Also configurable via environment variable `VEYRA_IPC_NAME`. |

Existing internal/launcher flags (`--export-worker <handle>`, `--portable-update-probe`, `--data-dir <path>`, etc.) remain unchanged.

### Single-Instance Forwarding

When a media target is passed on the command line and another Veyra instance is already listening on the resolved IPC pipe:
1. The new process connects to the pipe and sends an `open` command (`activate: true`, plus `startPositionSec` / `subtitlePath` if provided).
2. Upon receiving `{"ok":true,...}`, the new process exits immediately with code `0`, while the existing instance switches playback and brings its window to the foreground.

---

## 2. Local IPC Transport (`LocalIpcServer`)

- **Transport**: Qt `QLocalServer` / `QLocalSocket` with `QLocalServer::UserAccessOption` (same-user local access only).
  - Windows named pipe: `\\.\pipe\<pipe-name>` (default: `\\.\pipe\veyra-qml-ipc`)
  - macOS / Linux Unix domain socket: `<pipe-name>`
- **Framing**: Newline-delimited UTF-8 JSON (**NDJSON**). Each request and response is a single JSON object terminated by `\n` (max line size: `64 KiB`, max concurrent clients: `16`).
- **Command key**: `"cmd"` (alias `"command"` is also accepted).

---

## 3. IPC Commands

### `ping`
Health check.
- **Request**: `{"cmd":"ping"}`
- **Response**: `{"ok":true,"cmd":"ping","app":"veyra"}`

### `open`
Open a local file, SMB path, or network URL and bring the window to the foreground (unless `activate` is `false`).
- **Request**:
  ```json
  {
    "cmd": "open",
    "path": "Z:\\Movies\\Example.mkv",
    "startPositionSec": 120.5,
    "subtitlePath": "Z:\\Movies\\Example.srt",
    "activate": true
  }
  ```
  - `path` (string, required)
  - `startPositionSec` (number, optional): `>= 0.5` seeks to that position after open; `0 <= x < 0.5` starts from the beginning without auto-resume; omitted preserves Veyra's remembered-position behavior.
  - `subtitlePath` (string, optional)
  - `activate` (boolean, optional, default `true`)
- **Response**: `{"ok":true,"cmd":"open","path":"Z:\\Movies\\Example.mkv"}`

### `pause` / `resume` / `toggle_pause` / `stop`
Playback transport control.
- **Request**: `{"cmd":"pause"}` | `{"cmd":"resume"}` | `{"cmd":"toggle_pause"}` | `{"cmd":"stop"}`
- **Response**: `{"ok":true,"cmd":"<cmd>"}`

### `seek`
Seek to an absolute position in seconds.
- **Request**: `{"cmd":"seek","positionSec":120.0}`
- **Response**: `{"ok":true,"cmd":"seek","positionSec":120.0}`

### `status`
Query current playback state and timeline position.
- **Request**: `{"cmd":"status"}`
- **Response**:
  ```json
  {
    "ok": true,
    "cmd": "status",
    "state": "playing",
    "path": "Z:\\Movies\\Example.mkv",
    "positionSec": 120.91,
    "durationSec": 3182.26,
    "paused": false,
    "ended": false,
    "playlistIndex": 0,
    "playlistCount": 3,
    "autoAdvance": true
  }
  ```
  - `state`: `"idle"` | `"opening"` | `"playing"` | `"paused"` | `"stopped"`
  - `ended` (boolean): `true` when playback reached natural end-of-stream without an error.
  - `playlistIndex` (integer): active index in `PlaylistModel` (`-1` if empty/unselected).
  - `playlistCount` (integer): total entries in `PlaylistModel`.
  - `autoAdvance` (boolean): whether Veyra automatically advances on end-of-stream.

### `playlist_set` / `playlist_append`
Populate or append entries to `PlaylistModel` (and optionally configure `autoAdvance`).
- **Request**:
  ```json
  {
    "cmd": "playlist_set",
    "paths": ["Z:\\Shows\\S01E01.mkv", "Z:\\Shows\\S01E02.mkv"],
    "autoAdvance": false,
    "clear": true
  }
  ```
  - `paths` (string array, optional): local media file paths to add (`PlaylistModel::addPaths` filters out network URLs and queues local files asynchronously).
  - `autoAdvance` (boolean, optional): sets `PlaylistModel::autoAdvance` (e.g., `false` when an external cast bridge owns queue progression).
  - `clear` (boolean, optional, `playlist_set` only, default `true`): clears existing playlist items before adding `paths`.
- **Response**: `{"ok":true,"cmd":"playlist_set","queuedPaths":2,"autoAdvance":false}`

### `playlist_clear`
Clear all entries in `PlaylistModel`.
- **Request**: `{"cmd":"playlist_clear"}`
- **Response**: `{"ok":true,"cmd":"playlist_clear"}`

### `playlist_next` / `playlist_prev`
Move to the next or previous item in `PlaylistModel`.
- **Request**: `{"cmd":"playlist_next"}` | `{"cmd":"playlist_prev"}`
- **Response**: `{"ok":true,"cmd":"playlist_next","playlistIndex":1,"playlistCount":2}` (`ok` is `false` if at boundary or empty)

### Errors
Invalid JSON, missing required fields, or unknown commands return:
```json
{"ok":false,"error":"<reason>"}
```

---

## 4. Minimal Python Client Example (Windows)

```python
import json

PIPE = r"\\.\pipe\veyra-qml-ipc"

def send_cmd(payload: dict) -> dict:
    with open(PIPE, "r+b", buffering=0) as pipe:
        pipe.write((json.dumps(payload) + "\n").encode("utf-8"))
        buf = bytearray()
        while (ch := pipe.read(1)) and ch != b"\n":
            buf.extend(ch)
        return json.loads(buf.decode("utf-8"))

print(send_cmd({"cmd": "status"}))
```
