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
    "paused": false
  }
  ```
  - `state`: `"idle"` | `"opening"` | `"playing"` | `"paused"` | `"stopped"`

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
