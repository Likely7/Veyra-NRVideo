# 本机控制（录制、截图、预设、补帧、超分、NR、对比）

在 **设置 → 录制与摄像机 → 允许本机工具控制 Veyra** 中开启，再点 **复制连接信息**。将地址和 `Authorization: Bearer …` 请求头填入本机工具。默认每次启动时功能关闭；每次开启都会生成新的凭据。关闭功能会立即作废凭据，并保留正在进行的录制供软件手动停止。

**启动时开启本机控制**（同一设置页，默认关闭）：开启后，每次启动 Veyra 都会自动开启本机控制，凭据仍然每次启动重新生成，从不保存到偏好设置中。

地址默认为 `http://127.0.0.1:18765/control/`。使用本机原生 HTTP 客户端，并在每个请求中带上复制的 `Authorization` 请求头。浏览器发出的请求（带 `Origin` 或 `Sec-Fetch-*` 请求头）一律拒绝。

## 连接文件 control.json

本机控制开启期间，Veyra 会在数据目录（Veyra 文件夹下的 `runtime_local\user-data-2.0.0\`；安装版默认位于 `%LOCALAPPDATA%\Programs\Veyra (NVIDIA)\` 或 `Veyra (AMD)\`）写入 `control.json`：

```json
{"endpoint":"http://127.0.0.1:18765/control/","token":"…","pid":1234,"started":"…","version":1}
```

- 文件所有者为当前 Windows 账户，访问权限只有当前账户和 SYSTEM（不继承上级文件夹的权限）。先以随机文件名完整写入并校验权限，再原子替换，读取方不会读到一半的内容。
- 关闭本机控制、凭据更换或 Veyra 退出时删除（只删除本次运行写入的那一份）；崩溃留下的旧文件会在下次启动时清理。`pid` 和 `started`（进程启动时间）用来识别旧文件。
- 无法写入时会提示，**复制连接信息** 仍然可用。
- 配套工具 `veyra-ctl.exe`（原生程序，源码为 `tools/veyra-control/veyra-ctl.cpp`；需自行构建 CMake 目标 `veyra_ctl` 和无窗口版 `veyra_ctlw`，发布包中不含）读取此文件，只信任当前账户拥有的文件。Stream Deck 用法见 `tools/veyra-control/STREAM-DECK.md`。

### 安全说明

- 只监听 `127.0.0.1`，所有 `/control/` 请求都需要凭据，浏览器来源的请求一律拒绝，这些都与以前相同。
- 与以前不同的是：开启期间凭据会写入磁盘上的 `control.json`（仅当前账户可读）；开启“启动时开启本机控制”后，Veyra 每次启动都会自动开启控制，而不再是“每次启动都关闭”。同一账户下运行的任何程序都可以读取该文件并控制 Veyra。
- 便携版或开发目录若放在其他账户也能写入的文件夹（例如 `C:\` 下新建的文件夹），其他账户可以修改偏好设置或替换程序。请把 Veyra 和 `veyra-ctl.exe` 放在只有自己能写入的位置。
- 复制的连接信息会进入剪贴板历史；Stream Deck HTTP 插件会把凭据存进配置文件和导出包。不要分享这类配置。关闭再开启本机控制即可作废旧凭据。
- 本机控制不受界面状态限制：打开的对话框、裁剪编辑或 Ctrl+L 锁定都不会阻止它（录制和截图接口一直如此）。

## 接口

写操作：没有参数的路由使用空请求体，或以 `Content-Type: application/json` 发送 `{}`；有参数的路由发送 JSON 对象。每个 `POST` 都需要 `Content-Length` 请求头（空请求体为 `Content-Length: 0`），否则返回 `411`。参数严格校验：多余字段、类型错误、小数一律 `400`。请求体上限：录制和截图路由 128 字节，其他路由 512 字节（按 UTF-8 字节计算；中文预设名约 160 字以内）。

| 方法 | 路径 | 请求体 | 动作 |
|---|---|---|---|
| `GET` | `/control/state` | 无 | 查看状态（见下文） |
| `GET` | `/control/presets` | 无 | 当前模式（列表/节点）的预设 |
| `POST` | `/control/screenshot` | 空 | 按现有截图设置保存当前画面 |
| `POST` | `/control/record/start` | 空 | 按现有录制设置开始录制 |
| `POST` | `/control/record/stop` | 空 | 停止录制并交给录制器收尾 |
| `POST` | `/control/replay/save` | 空 | 写入现有即时回放缓冲，需先在软件开启即时回放 |
| `POST` | `/control/preset` | `{"index":n}` 或 `{"name":"…"}` | 应用预设；选中当前预设会重新应用（与在列表中点击相同） |
| `POST` | `/control/preset/next`、`/control/preset/prev` | 空 | 切换到当前模式的下一个/上一个预设（同快捷键） |
| `POST` | `/control/fg` | `{"enabled":true\|false}` | 补帧开/关 |
| `POST` | `/control/fg/multiplier` | `{"value":n}` | 设置补帧倍率，必须是当前后端提供的倍率（见 `fgMultiplierChoices`）；补帧关闭时拒绝，不会自动开启补帧 |
| `POST` | `/control/fg/multiplier/next` | 空 | 下一个补帧倍率（同快捷键） |
| `POST` | `/control/sr` | `{"enabled":true\|false}` | 超分开/关 |
| `POST` | `/control/nr` | `{"enabled":true\|false}` | NR 总开关（同快捷键）：`false` 关闭所有 NR 层；`true` 恢复本次运行中总开关上次关闭的层，没有记录或层数已变化时开启所有 NR 层；任一层已开启时返回 `unchanged` |
| `POST` | `/control/compare` | `{"mode":0\|1\|2}` | 对比：0 关闭，1 只看原画，2 分屏 |
| `POST` | `/control/compare/toggle` | 空 | 对比开（上次的模式）/关 |

预设：`name` 为保存时的名称，是稳定的选择方式；也可以用界面显示的名称（`label`，例如英文界面的 “Balanced”），前提是当前模式中只有一个预设显示为该名称。名称区分大小写、不去除首尾空格。`index` 是本次运行中预设在库中的位置，增删预设后会变化，只用于临时操作。`GET /control/presets` 返回 `{ok, current, mode, items:[{index, name, label}]}`，`current` 为当前画面匹配的预设名，没有匹配时为 `null`。

每个动作都经过与界面和快捷键相同的检查：界面拒绝的操作接口同样拒绝。

### 状态

预设、补帧、超分和 NR 字段是当前设置，可能仍在应用中。

`GET /control/state` 保留原有的布尔字段 `recording`、`recordingFailed`、`replayEnabled`、`replaySaving`、`screenshotBusy`、`screenshotSaved`，并新增：

| 字段 | 类型 | 含义 |
|---|---|---|
| `preset` | 字符串或 `null` | 当前画面匹配的预设名 |
| `fgEnabled`、`srEnabled`、`nrEnabled` | 布尔 | 补帧、超分、任一 NR 层是否开启 |
| `fgMultiplier` | 整数 | 当前补帧倍率（补帧关闭时为 1） |
| `fgMultiplierChoices` | 整数数组 | 当前后端提供的倍率，从 2 开始 |
| `compareMode` | 0/1/2 | 对比模式 |
| `captureFps` | 数字或 `null` | 采集卡实际回调帧率；非采集来源或刚开始时为 `null` |
| `submitFps` | 数字或 `null` | 提交呈现的帧率；未测得时为 `null`。**不是显示器刷新率，也不是延迟** |
| `submitFpsSource` | `"engine"`、`"xess-sdk"` 或 `null` | `xess-sdk` 表示 XeSS SDK 自行呈现时 SDK 报告的提交数（含生成帧） |

### 返回值

`202 accepted` 表示软件已接受动作：录制和截图文件随后写入，预设、补帧、超分和 NR 设置随后应用。如果引擎之后无法应用某项设置，Veyra 会恢复之前的设置或关闭该效果。`GET /control/state` 反映的是界面中的设置，而不是引擎的实际运行状态：它通常会随之更新，但并非总是如此（例如叠加多层 NR 时，`nrEnabled` 可能仍为 `true`）。`200 unchanged` 表示已经是该状态。新路由的成功返回可能带 `message`：界面提示的文字，使用界面语言，只供人阅读，不要用程序解析。

录制和截图路由的错误返回与以前完全相同（`capture busy`、`capture unavailable` 等）；`GET /control/presets` 与 `GET /control/state` 相同（带请求体为 `400 unexpected body`，过快为 `429 state rate limit`）。请求本身有效并通过凭据检查后，新增写路由的 `error` 只会是以下代码之一：

| 状态码 | `error` | 含义 |
|---|---|---|
| 400 | `bad_json` | 请求体不是 JSON 对象 |
| 400 | `missing_parameters` | 需要参数的路由收到空请求体 |
| 400 | `invalid_parameters` | 参数不符合格式（`message` 说明原因，英文） |
| 400 | `invalid` | 参数格式正确但当前不可用：没有这个预设、后端不提供该倍率 |
| 409 | `refused` | 软件当场拒绝（例如补帧未开启、引擎不接受该设置），`message` 为原因 |
| 409 | `busy`、`unavailable` | 当前忙或不可用 |
| 413 | `too_large` | 请求体超过 512 字节 |
| 415 | `unsupported_media_type` | 有请求体但不是 `application/json` |
| 429 | `rate_limited` | 请求过快 |

所有路由共用：未开启为 `404`，凭据错误或已作废为 `403`，未知路由为 `404`。HTTP 请求本身有问题时（格式错误、缺少 `Content-Length`、超过 64 KiB、超时、连接过多），在进入路由之前就返回 `400`、`411`、`413`、`408` 或 `503`，`error` 为各自的英文说明。读请求（`state` 和 `presets` 共用）至少间隔 250 毫秒，写请求至少间隔 300 毫秒，且同一时间只处理一个写请求。

录制和截图接口沿用了 Arucious 提议的本机录制控制入口。 [PR #356](https://github.com/Likely7/Veyra-NRVideo/pull/356)

---

# Local control (English)

Turn on **Settings → Recording & Camera → Allow local tools to control Veyra**, then click **Copy connection details** and give the address and the `Authorization: Bearer …` header to a trusted tool on this computer. By default control is off at every start, and every time it is turned on a new credential is created. Turning it off revokes the credential at once; a recording in progress keeps running until stopped in the app.

**Turn on local control at startup** (same page, off by default): when on, Veyra turns local control on at every start. The credential is still new for every run and is never stored in the preferences.

Default address: `http://127.0.0.1:18765/control/`. Use a native HTTP client; requests from a browser (with an `Origin` or `Sec-Fetch-*` header) are always refused.

## The connection file: control.json

While local control is on, Veyra writes `control.json` to its data directory (`runtime_local\user-data-2.0.0\` in the Veyra folder; the installed app is by default in `%LOCALAPPDATA%\Programs\Veyra (NVIDIA)\` or `Veyra (AMD)\`):

```json
{"endpoint":"http://127.0.0.1:18765/control/","token":"…","pid":1234,"started":"…","version":1}
```

- The file is owned by your Windows account, and only your account and SYSTEM can open it; nothing is inherited from the parent folder. It is written in full under a random temporary name, its permissions are checked, and only then does it atomically replace `control.json`. A reader never sees half a file.
- It is deleted when control is turned off, when the credential changes, and when Veyra exits. Only the copy this run wrote is deleted. A file left behind by a crash is cleaned up at the next start: `pid` and `started` (the process start time) tell a live writer from a dead one.
- If the file cannot be written, Veyra says so; **Copy connection details** still works.
- The companion helper `veyra-ctl.exe` (native, source `tools/veyra-control/veyra-ctl.cpp`; build the CMake targets `veyra_ctl` and the windowless `veyra_ctlw`, they are not in the release package) reads this file and trusts only a file owned by your account. For Stream Deck, see `tools/veyra-control/STREAM-DECK.md`.

### Security notes

- Unchanged: Veyra listens on `127.0.0.1` only, every `/control/` request needs the credential, and browser-origin requests are refused.
- Changed: while control is on, the credential is on disk in `control.json`, readable only by your account. With "Turn on local control at startup", control comes on at every start instead of being off at every start. Any program running as your account can read the file and control Veyra.
- A portable or development folder that other accounts can write to (for example a new folder directly under `C:\`) lets those accounts change your preferences or replace the programs. Keep Veyra and `veyra-ctl.exe` in folders only you can write to.
- Copied connection details go into clipboard history. A Stream Deck HTTP plugin stores the credential in its profile and in profile exports, so don't share those. Turning local control off and on again revokes the old credential.
- Local control ignores interface state: an open dialog, crop editing or the Ctrl+L lock does not block it. The capture routes have always behaved this way.

## Routes

Writes: routes without parameters take an empty body or `{}` with `Content-Type: application/json`. Every `POST` needs a `Content-Length` header (`Content-Length: 0` for an empty body), otherwise the reply is `411`. Routes with parameters take a JSON object, validated strictly: an unknown field, a wrong type or a fraction gets `400`. Body limits are 128 bytes for the capture routes and 512 bytes for the others, counted in UTF-8 bytes (a CJK preset name fits up to about 160 characters).

| Method | Path | Body | Action |
|---|---|---|---|
| `GET` | `/control/state` | none | State (below) |
| `GET` | `/control/presets` | none | Presets of the current mode (list or node) |
| `POST` | `/control/screenshot` | empty | Save a screenshot with the current screenshot settings |
| `POST` | `/control/record/start` | empty | Start recording with the current recording settings |
| `POST` | `/control/record/stop` | empty | Stop recording; the recorder finishes the file |
| `POST` | `/control/replay/save` | empty | Save the instant replay buffer (instant replay must be on) |
| `POST` | `/control/preset` | `{"index":n}` or `{"name":"…"}` | Apply a preset. Selecting the live preset applies it again, as a click in the list does |
| `POST` | `/control/preset/next`, `/control/preset/prev` | empty | Next or previous preset of the current mode (as the hotkey) |
| `POST` | `/control/fg` | `{"enabled":true\|false}` | Frame generation on or off |
| `POST` | `/control/fg/multiplier` | `{"value":n}` | Set the FG multiplier. It must be one the current backend offers (`fgMultiplierChoices`). Refused while FG is off; it never turns FG on |
| `POST` | `/control/fg/multiplier/next` | empty | Next FG multiplier (as the hotkey) |
| `POST` | `/control/sr` | `{"enabled":true\|false}` | Super resolution on or off |
| `POST` | `/control/nr` | `{"enabled":true\|false}` | NR master switch, as the hotkey: `false` turns every NR layer off; `true` brings back the layers the switch last turned off in this run, or turns every NR layer on if none are remembered or the number of layers has changed; `unchanged` when any layer is already on |
| `POST` | `/control/compare` | `{"mode":0\|1\|2}` | Compare: 0 off, 1 original only, 2 split |
| `POST` | `/control/compare/toggle` | empty | Compare on (last mode) or off |

**Presets.**
- `name` is the name as saved, and it is the stable selector.
- The name the interface shows (`label`, e.g. "Balanced" for 均衡 in English) also works, if exactly one preset of the current mode shows it.
- Names are case-sensitive and are not trimmed.
- `index` is the preset's position in the library for this run. It shifts when presets are added or removed, so use it only for one-off calls.
- `GET /control/presets` returns `{ok, current, mode, items:[{index, name, label}]}`. `current` is the preset the live chain matches, or `null` if it matches none.

Every action goes through the same checks as the interface and the hotkeys: whatever the interface would refuse, the API refuses too.

### State

The preset, FG, SR and NR fields are the current settings, which may still be being applied.

`GET /control/state` keeps the original boolean fields `recording`, `recordingFailed`, `replayEnabled`, `replaySaving`, `screenshotBusy` and `screenshotSaved`, and adds:

| Field | Type | Meaning |
|---|---|---|
| `preset` | string or `null` | Preset the live chain matches |
| `fgEnabled`, `srEnabled`, `nrEnabled` | bool | Frame generation, super resolution, any NR layer on |
| `fgMultiplier` | integer | Current FG multiplier (1 while FG is off) |
| `fgMultiplierChoices` | integer array | Multipliers the current backend offers, from 2 |
| `compareMode` | 0/1/2 | Compare mode |
| `captureFps` | number or `null` | Measured capture-card callback rate; `null` for other sources and right after start |
| `submitFps` | number or `null` | Rate frames are submitted for presentation; `null` while not measured. **Not the display refresh rate and not latency** |
| `submitFpsSource` | `"engine"`, `"xess-sdk"` or `null` | `xess-sdk`: the XeSS SDK presents frames itself and this is its reported submit rate, generated frames included |

### Replies

`202 accepted`: the app took the action. Capture files are written, and preset, FG, SR and NR settings are applied, afterwards. If the engine then cannot apply a setting, Veyra restores the previous one or turns the effect off. `GET /control/state` reports the settings shown in the interface, not what the engine is running: it usually follows, but not always (with several NR layers, for example, `nrEnabled` can stay `true`). `200 unchanged`: it was already so. Replies of the new routes may carry `message`, the text of the in-app notice in the interface language. It is meant for people; don't parse it.

The capture routes keep their original error replies (`capture busy`, `capture unavailable`, …), and `GET /control/presets` answers like `GET /control/state` (`400 unexpected body` for a body, `429 state rate limit` when too fast). Once a request is valid HTTP and has passed the credential check, `error` on the new write routes is one of:

| Status | `error` | Meaning |
|---|---|---|
| 400 | `bad_json` | The body is not a JSON object |
| 400 | `missing_parameters` | A route that needs parameters got an empty body |
| 400 | `invalid_parameters` | The parameters don't fit the route (`message` says why, in English) |
| 400 | `invalid` | Well-formed but not possible now: no such preset, multiplier not offered |
| 409 | `refused` | The app refused at once (FG is off, the engine does not accept the setting…); `message` says why |
| 409 | `busy`, `unavailable` | Busy or not available now |
| 413 | `too_large` | Body over 512 bytes |
| 415 | `unsupported_media_type` | A body that is not `application/json` |
| 429 | `rate_limited` | Too fast |

On every route, control off gives `404`, a wrong or revoked credential gives `403`, and an unknown route gives `404`. A request that is broken at the HTTP level (malformed, no `Content-Length`, over 64 KiB, timed out, too many connections) gets `400`, `411`, `413`, `408` or `503` before any route is looked at, with its own English text in `error`.

Rate limits:
- reads (`state` and `presets` share one limiter): at least 250 ms apart;
- writes: at least 300 ms apart, and only one write is handled at a time.

The capture routes follow the local recording control entry point proposed by Arucious. [PR #356](https://github.com/Likely7/Veyra-NRVideo/pull/356)
