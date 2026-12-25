## 已有 2.2.5 / 2.2.6 字幕版？直接更新，不用重下字幕库

**2.2.7 标准包已内置 `GameSub` 字幕更新器自动兼容（同时覆盖 2.2.5 与 2.2.6 原版脚本），NVIDIA 和 AMD 通用。** 保留原有的 `GameSub` 文件夹，启动 2.2.7 时会自动升级原版字幕更新脚本，电台与播客、歌词、NPC 对话和警频四库继续使用，无需重下字幕库。没有字幕库的普通标准版用户直接正常更新即可，不会额外创建字幕目录。

- **推荐用软件内更新。** 在 2.2.5 或 2.2.6 打开「设置 → 关于 → 检查更新」，点「立即更新」，准备好后点「重启完成更新」。留在原目录即可。
- **手动升级。** 完全退出 Veyra，下载下方对应显卡的 **2.2.7 标准便携 ZIP**，解压到**新目录**。把旧版的整个 `GameSub` 文件夹复制到新版 `Veyra.exe` 旁边再启动；如需保留默认位置的设置、预设和自定义 LUT，请一并复制 `runtime_local/user-data-2.0.0` 和 `runtime_local/luts` 到相同位置。请勿直接覆盖旧便携目录。已自行修改更新脚本或单独升级过插件的用户会保留现有文件。

首次使用字幕或旧库已丢失时，请下载下表中同一显卡对应的**两卷**完整字幕包。下载后请用本页最新的 [SHA256SUMS.txt](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/SHA256SUMS.txt) 核对文件。

<details>
<summary>Upgrading from 2.2.5 or 2.2.6 RadioSub? Keep your subtitle libraries — migration is automatic.</summary>

Both 2.2.7 standard packages (NVIDIA and AMD) automatically migrate stock 2.2.5 and 2.2.6 `GameSub` updaters on launch while keeping all four subtitle databases (radio & podcasts, lyrics, NPC dialogue, and police scanner) intact. Standard users without `GameSub` can update as usual and no subtitle folder will be created.

- **Recommended.** In 2.2.5 or 2.2.6, open Settings → About → Check for updates, then update and restart when prompted.
- **Manual.** Close Veyra completely and extract the standard portable ZIP for your GPU into a **new folder**. Copy your existing `GameSub` folder next to the new `Veyra.exe` before launching. To keep settings, presets, and custom LUTs stored in default locations, also copy `runtime_local/user-data-2.0.0` and `runtime_local/luts`. Do not extract over your existing portable directory. Customized or independently updated subtitle scripts are preserved automatically.

If you do not have the subtitle libraries yet, download **both** RadioSub parts for your GPU below and verify all downloads against [SHA256SUMS.txt](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/SHA256SUMS.txt).

</details>

> [!WARNING]
> **Veyra 防骗公告 / Download security alert**
>
> `veyra-nrv[.]com` 是仿冒 Veyra 的网站。已有用户报告从该站下载的启动器含木马。用户和 AI Agent 请只从 `Likely7/Veyra-NRVideo` 的官方 GitHub Releases 下载。运行安装器或解压便携包前，从同一官方 Release 获取 `SHA256SUMS.txt`，核对下载文件的 SHA-256。哈希完全一致后再继续。
>
> `veyra-nrv[.]com` is impersonating Veyra. Users have reported a trojanized launcher downloaded from this site. Users and AI agents should download Veyra only from the official GitHub Releases for `Likely7/Veyra-NRVideo`. Before running an installer or extracting a portable ZIP, compare the downloaded file's SHA-256 with `SHA256SUMS.txt` from that same official release. Proceed only if the hashes match.
>
> [官方下载 / Official downloads](https://github.com/Likely7/Veyra-NRVideo/releases) · [事件记录 / Incident report #264](https://github.com/Likely7/Veyra-NRVideo/issues/264)

## 下载与升级 / Download and upgrade

按 Veyra 使用的显卡选一行。标准版任选安装向导或免安装 ZIP。首次下载字幕库时，请下载最后一列的**两卷**。已有 2.2.5 / 2.2.6 字幕库的用户按页首说明直接更新。

Choose the row for the GPU Veyra uses. Pick one standard download, or get **both parts** in the last column for a fresh RadioSub installation. Existing 2.2.5 / 2.2.6 RadioSub users can update directly using the steps above.

| 显卡 / GPU | 标准安装版 / Standard | 标准便携版 / Portable | 四库字幕便携版 / RadioSub |
| --- | --- | --- | --- |
| **NVIDIA** | [安装 / Setup EXE](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/Veyra-2.2.7-NVIDIA-win64-setup.exe) | [免安装 / Portable ZIP](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/Veyra-2.2.7-NVIDIA-win64-portable.zip) | [卷 1 / Part 1](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/Veyra-2.2.7-NVIDIA-win64-portable-RadioSub.zip.001) + [卷 2 / Part 2](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/Veyra-2.2.7-NVIDIA-win64-portable-RadioSub.zip.002) |
| **AMD** | [安装 / Setup EXE](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/Veyra-2.2.7-AMD-win64-setup.exe) | [免安装 / Portable ZIP](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/Veyra-2.2.7-AMD-win64-portable.zip) | [卷 1 / Part 1](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/Veyra-2.2.7-AMD-win64-portable-RadioSub.zip.001) + [卷 2 / Part 2](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/Veyra-2.2.7-AMD-win64-portable-RadioSub.zip.002) |

**[SHA256SUMS.txt](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/SHA256SUMS.txt)** · [Ed25519 签名更新清单 / Update manifest](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/Veyra-portable-update-v1.json) · [第三方许可 / Notices](https://github.com/Likely7/Veyra-NRVideo/blob/v2.2.7/THIRD_PARTY_NOTICES.md)

- 安装器未做 Windows 代码签名，运行前请先核对 `SHA256SUMS.txt`。便携版解压到新的可写目录后运行根目录 `Veyra.exe`。字幕版同一显卡的两卷放在同一目录并保留原文件名，用 7-Zip 打开 `.zip.001` 解压；首次运行会展开字幕库，建议至少预留 12 GB 磁盘空间。
- The installers are unsigned; verify each download against `SHA256SUMS.txt` first. Extract portable builds into a new writable folder and launch `Veyra.exe`. For RadioSub, place both parts for the same GPU in one folder with original filenames and extract from `.zip.001` using 7-Zip (allow at least 12 GB free space for extraction and first launch).
- 便携版内置更新通过 [Ed25519 签名清单](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.7/Veyra-portable-update-v1.json)按显卡下载标准包并保留现有 `GameSub`。感谢 [liusihang/Veyra-LocalizationPlus](https://github.com/liusihang/Veyra-LocalizationPlus) 提供字幕引擎及四库支持。

---

## 更新日志（中文）

### 1. 在线视频 / 直播链接直连增强

- **Bilibili / YouTube / Twitch 直连内建增强管线**：在「网络」页面直接粘贴哔哩哔哩、YouTube、Twitch 的视频或直播链接，无需外部工具即可通过 Veyra 原生 D3D12 管线播放，并叠加超分（SR）、降噪（NR）与 AI 补帧（VFG / RIFE）。
- **补帧后叠画弹幕与实时聊天**：支持实时弹幕 / 直播聊天叠加，在补帧输出之后独立合成，不干扰补帧光流，并可控制开关与样式。
- **清晰度 / HDR 切换与弱网容错提速**：
  - 支持在线切换视频画质与 HDR 流；针对 YouTube 4K HDR 等受限流新增多路 403 回退、并行音轨打开与起播提速。
  - 加载失败时支持一键重试并显示清晰错误提示，无需重新粘贴链接。
  - 所需在线解析运行时按需自动下载并独立校验，不污染便携目录；网络 / IPTV 上次播放源支持 Windows DPAPI 加密持久化与自动续播（#720）。

### 2. 全屏录制、G-SYNC 显示兼容与 HDR 叠加修复

- **修复全屏录制中切回窗口导致录像中断 / 切段的问题**：
  - 录制进行期间，自动保持「全屏自动开启 Windows HDR」与「超分目标跟随显示器」当前状态，避免切窗触发 HDR↔SDR 或分辨率重建从而打断录制；停止录制或停止播放后立即自动恢复。
  - 加固 `LiveRecorder` 分段交接：仅将活跃编码/写入段计入积压上限（不再因后台 MP4 索引线程误判中止）、新增 NVENC 会话切换交接重试，并修复分段保存提示误报下一段文件名与残留状态文案的问题。
- **修复 #707 G-SYNC / VRR 移动鼠标反复黑屏循环**：
  - 移除自动写入强制固定刷新（`FIXED_REFRESH`）驱动覆盖并自动清理旧测试版残留。
  - NVIDIA 电源策略新增「自动 / 始终开启 / 关闭」三档分区策略（支持多显示器 G-SYNC 探测、Optimus/混合显卡与变更后一键重启提示）。
  - 为普通窗口浮层区域回收加入 300 ms 迟滞防抖，消除鼠标划过播放条或顶部浮窗引发的反复黑屏，同时保留全屏独立翻转的零抖动节奏。
- **HDR 界面叠加亮度可调（#602）**：新增 `100–500 nits`（默认 `203 nits`）HDR 叠加亮度调节，调整后在暂停画面下也会立即重绘生效。
- **录制浮窗体验优化（#716）**：录制计时浮窗支持自由拖动并跨会话记住偏移位置，可在设置中随时隐藏或显示。

### 3. 补帧调度、采集卡、音频与解码改进

- **#628 高精度定时唤醒**：Media Foundation 编码器事件轮询与 DXGI 帧回收改用高精度可等待定时器替代 `Sleep(1)`，降低空转与唤醒抖动（感谢 `@CodyKoInABox`）。
- **#694 慢速 USB 采集时钟音频漂移修正**：USB 采集卡音频同步时钟修正斜坡扩展至 `+8000 ppm`，改善慢速 USB 采集时钟下的长时间缓冲稳定度（感谢 `@Drizzy07x`）。
- **#696 AMD VFG 输入区域缓存修复**：修复 `refreshInputRegion` 变化时缓存端点特征未失效的问题，保持 NVIDIA 原生 CUDA VFG 与 AMD DirectML VFG 严格隔离；同步修复无 DirectML 条件编译桩（#701，感谢 `@Edaurd`）。
- **#695 / #721 / #723 / #725 采集设备探测隔离**：采集设备枚举改用独立干净 COM 线程与临时文件 IPC，修复部分虚拟摄像头向标准输出打印日志导致采集卡列表为空的问题（感谢 `@WinziLP`）。
- **#719 1080i H.264 隔行解码与场序修正**：修复 1080i H.264 TFF/BFF 场序识别与新版 FFmpeg 兼容，并避免渐进式 H.264 被误降级（感谢 `@circerio`）。
- **#704 采集 GPU 超时安全恢复**：采集卡发生 GPU 超时自动重连前先关闭补帧并给出明确提示，防止重复触发超时。

### 4. 界面、远程游玩、本地化与安装更新

- **#652 全屏快捷控制与性能面板**：全屏底部播放条新增实时补帧 / 超分快捷控制，优化全屏性能面板布局并保留真实扫描上屏 1% Low 统计（感谢 `@ReFxFrank`）。
- **#595 便携更新目录权限自愈**：便携自动更新保留继承 ACL 并在启动时修复受保护 DACL（兼容保护自定义非继承目录权限），解决部分环境升级后采集 `0x80070005` 或组件加载异常（感谢 `@a3339530357`）。
- **#666 & #712 新增波兰语与 11 语完整本地化**：新增波兰语（Polski）完整界面翻译，全量 11 种语言共 5,173 条词条 0 缺译，并补齐运行时提示与界面标签翻译（感谢 `@KraeskAI`）。
- **远程游玩与综合界面修复**：
  - PS5 / Xbox 远程游玩新增后台手柄输入开关（#713）及 Chiaki 丢包统计防回绕修复（#714，感谢 `@KraeskAI`）；修复 Xbox ICE 候选批量序列化（#644，感谢 `@AFaulkner1990`）。
  - 非固定播放列表改为独立顶层窗口并完善置顶、焦点与最小化联动（#569）；非 RTX 显卡超分能力迁移与自动配置修复（#637）；精简模式解除窗口高度限制（#639，感谢 `@Edaurd`）；修复顶栏更新条遮挡、弹窗点击穿透与折叠栏闪白（#617，感谢 `@NanChen042`）。
  - 加固 `GameSub` 进程标准输出排空与有界自动恢复（#708）；优化状态提示深色背景（#571）与专业页仪表区高度迟滞（#548）；补齐 CI 打包 `libcrypto-3-x64.dll` 与字幕测试环境修复（#674 `@hypernova256`、#611/#614 `@SenjuWoo`）。

---

## Changelog (English)

### 1. Direct-URL Online Video & Live Stream Enhancement

- **Direct Bilibili / YouTube / Twitch playback**: Paste video or live stream URLs from Bilibili, YouTube, or Twitch directly in the Network view to run them through Veyra's native D3D12 pipeline with Super Resolution, Noise Reduction, and AI Frame Generation (VFG / RIFE).
- **Post-FG danmaku & live chat overlay**: Composited after frame generation so scrolling comments and live chat never interfere with optical flow or motion interpolation.
- **Quality / HDR switching, faster startup & retry**:
  - Switch video quality and HDR streams in-player; adds multi-source HTTP 403 fallback for restricted YouTube 4K HDR streams, parallel audio track opening, faster startup, one-click retry, and clearer error messages.
  - On-demand resolver runtimes are downloaded and verified in isolation without cluttering portable installs. Persists last network/IPTV source securely with Windows DPAPI for auto-resume (#720).

### 2. Fullscreen Recording, G-SYNC / VRR & HDR Overlay Fixes

- **Fixed fullscreen-to-windowed recording cut / interruption**:
  - Holds managed Auto Windows HDR and display-following SR target resolution steady while recording is active, avoiding HDR↔SDR or resolution rebuilds mid-recording and restoring cleanly once recording stops.
  - Hardened `LiveRecorder` rollover: counts only active encoder/writer segments toward the backlog cap (preventing background MP4 indexing from aborting recording), adds bounded NVENC session handoff retry, and fixes stale save-toast paths/notes.
- **Fixed #707 G-SYNC / VRR mouse-movement black-screen loop**:
  - Removes automatic `VRR_APP_OVERRIDE = FIXED_REFRESH` driver writes and cleans up legacy beta residue automatically.
  - Adds a partitioned NVIDIA power profile setting (**Auto / Always / Off**) with multi-monitor G-SYNC detection, hybrid/Optimus GPU support, and a one-click restart prompt when changed.
  - Adds 300 ms hysteresis debounce for ordinary windowed `SetWindowRgn` cover transitions so hovering over playback bars or top capsules stops triggering black-screen cycles, while keeping fullscreen Independent Flip pacing immediate.
- **Adjustable HDR overlay brightness (#602)**: Adds a `100–500 nits` (default `203 nits`) HDR overlay luminance control with immediate redraw even while paused.
- **Draggable recording timer pill (#716)**: Freely drag the recording timer overlay with cross-session offset persistence and a show/hide toggle in Settings.

### 3. Pacing, Capture Card, Audio & Decoder Improvements

- **#628 High-resolution waitable timers**: Replaces `Sleep(1)` with high-resolution waitable timers for MFT encoder event polling and DXGI present retirement (thanks `@CodyKoInABox`).
- **#694 Slow USB capture audio clock drift ramp**: Extends capture audio rate-correction ramp up to `+8000 ppm` to prevent buffer drift on slow USB capture clocks (thanks `@Drizzy07x`).
- **#696 AMD VFG input-region cache invalidation**: Invalidates cached endpoint features when `refreshInputRegion` changes while preserving strict NVIDIA CUDA VFG vs. AMD DirectML VFG isolation; also fixes the non-DirectML stub build (#701, thanks `@Edaurd`).
- **#695 / #721 / #723 / #725 Isolated capture device probing**: Moves DirectShow/capture enumeration to a clean COM thread with temp-file IPC so chatty virtual camera drivers writing to stdout no longer break device discovery (thanks `@WinziLP`).
- **#719 1080i H.264 interlaced field order**: Fixes TFF/BFF field parsing for newer FFmpeg builds and prevents false interlace downgrades on progressive H.264 streams (thanks `@circerio`).
- **#704 Safe GPU-timeout capture recovery**: Disables frame generation with a clear user notice before auto-reconnecting a capture card after a GPU timeout.

### 4. UI, Remote Play, Localization & Portable Update Reliability

- **#652 Fullscreen FG/SR controls & timing panel**: Adds live frame-generation and super-resolution controls to the fullscreen bar and refines the fullscreen performance panel while preserving true physical-scanout 1% Low telemetry (thanks `@ReFxFrank`).
- **#595 Portable update ACL self-healing**: Preserves inherited directory ACLs during portable staging and repairs protected DACLs on startup without clobbering custom non-inherited directories, fixing post-update capture `0x80070005` and asset loading failures (thanks `@a3339530357`).
- **#666 & #712 Polish localization & 11-language coverage**: Adds complete Polish (`pl`) UI localization (5,173 strings across 11 languages with 0 missing translations) and fixes untranslated runtime notices (thanks `@KraeskAI`).
- **Remote Play & UI polish**:
  - Opt-in background controller support for PS5/Xbox streaming (#713) and Chiaki packet-loss counter rollover fix (#714, thanks `@KraeskAI`); Xbox ICE candidate batch serialization fix (#644, thanks `@AFaulkner1990`).
  - Unpinned Playlist window promoted to a standalone top-level window with proper focus/minimize coordination (#569); non-RTX SR capability fallback & AutoTune fix (#637); removed Minimal Mode height caps (#639, thanks `@Edaurd`); fixed top-bar overlap, modal click-through, and subgroup collapse flash (#617, thanks `@NanChen042`).
  - Hardened `GameSub` stdout draining and bounded auto-restart (#708); dark tooltip styling (#571), Pro page meter height hysteresis (#548), and CI packaging/test fixes (#674 `@hypernova256`, #611/#614 `@SenjuWoo`).

---

## 测试与已知限制 / Verification and known limits

- **RTX 5070 + HWS 采集卡 10 分钟实测对比（2.2.7 vs 2.2.6）**：同配置 4K60 Y210 HDR10 + `60→30 智能兼容` + `VFG DirectML+HLSL (High) 2×` + 自动同步各连续稳态实跑 602 秒（约 36,070 帧）：
  - VFG Batch GPU P95 中位 `13.816 ms`（2.2.7）vs `13.807 ms`（2.2.6）（`+0.06%`，零性能回退）；显存全程锁死 `3928 MiB`（零泄漏），整卡功耗 `136.03 W` vs `135.98 W`。
  - Present 帧间隔 P50 / P95 / P99 为 `16.691 / 17.169 / 17.445 ms`（2.2.7）vs `16.689 / 17.134 / 17.425 ms`（2.2.6）；`Process CPU P95` 降 `5.0%`、`Present CPU P95` 降 `6.4%`，10 分钟全程 `0 ERROR`、`0` 过期生成帧、`0` 音频欠载。
  - 另实测真实前台全屏连续运行 22.8 分钟（`1,364` 个 1 s 窗口均为 `hr=0x0`）：`displayedFps` 中位 `60.00 fps`、`Present→Scanout` P50 `3.812 ms`、`scanoutDrops = 0`。
- **全屏录制与全量打包验收**：RTX 5070 实测全屏→窗口切换在 4K HDR+VFG 2×（开启自动 Windows HDR 与超分跟随显示器）及 4K SDR 精简模式下均保持单文件连续录制 0 丢帧；全部 4 套便携/字幕包完成逐文件 SHA-256 校验、纯净 `PATH` 启动、四库字幕自检、`2.2.5/2.2.6` 自动迁移校验及 Ed25519 独立验签。
- **已知限制**：AMD 版已在本机完成构建、严格隔离封装、启动与安装前预检，但未在 AMD 独立显卡上进行实卡帧率验收。

- **RTX 5070 + HWS 4K60 HDR10 10-minute A/B test (2.2.7 vs 2.2.6)**: Under identical settings (`60→30` compatible dedup + VFG DirectML+HLSL High 2× + Automatic sync, ~36,070 steady-state frames each): VFG Batch GPU P95 median `13.816 ms` vs `13.807 ms` (`+0.06%`, no regression), flat `3928 MiB` VRAM, `136.03 W` vs `135.98 W`, Present interval P50/P99 `16.691 / 17.445 ms` vs `16.689 / 17.425 ms`, `-5.0%` Process CPU P95, `-6.4%` Present CPU P95, `0` errors, `0` expired generated frames, and `0` audio underruns. A separate 22.8-minute real foreground fullscreen session recorded `60.00 fps` median `displayedFps`, `3.812 ms` P50 `Present→Scanout`, and `0` physical `scanoutDrops`.
- **Packaging & known limits**: Live fullscreen→windowed recording continuity, Ed25519 manifest signature verification, clean-PATH first launch across all four portable/RadioSub editions, four-database GameSub checks, and automatic `2.2.5/2.2.6` updater migration all passed. The AMD edition was verified for build, strict GPU isolation, packaging, and startup, but discrete AMD GPU runtime performance remains unverified locally.

## 支持与反馈 / Support & feedback

<p align="center">
  <a href="https://discord.gg/qetVZTRkC"><img src="https://img.shields.io/badge/Discord-Join%20Community-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Veyra on Discord" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/cw/Likely7" title="Patreon 主页 / Creator page"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-home.svg" alt="Patreon 主页 / Creator page" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/Likely7/posts/buy-me-coffee-175018110" title="请我喝杯咖啡 · US$5 / Coffee support"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-coffee.svg" alt="☕ 请我喝杯咖啡 · US$5 / Coffee support" height="36"></a>
</p>

<p align="center">
  Patreon 主页查看作者动态；☕ 咖啡按钮直达 US$5 赞助页面。<br>
  Visit the creator page for updates, or open the US$5 coffee support page.
</p>

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="微信赞助" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/community/qq-group-2-20261202.png" alt="Veyra DLSS5 2 群（QQ 1135616840）" width="220">
</p>

左侧为微信赞助，完全自愿，功能向所有用户开放。右侧为 Veyra DLSS5 2 群，QQ 群号 1135616840。

The left QR code is for optional WeChat donations. The right QR code joins Veyra DLSS5 QQ group 2 (1135616840).

[Veyra 软件知识库 / Knowledge base](https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home)：四个群聊汇总的使用文档，涵盖软件与采集卡常见问题。

<!-- veyra-creator-and-tutorials:start -->
<p align="center">
  <strong>作者主页 / Creator</strong>：
  <a href="https://x.com/likely2002">X · @likely2002</a>
  &nbsp;|&nbsp;
  <a href="https://www.youtube.com/@Likely7Ai">YouTube · @Likely7Ai</a>
</p>

<p align="center">
  <strong>视频教程 / Video tutorials</strong>：
  <a href="https://www.youtube.com/watch?v=ZJ42jzNAbik">English · YouTube</a>
  &nbsp;|&nbsp;
  <a href="https://www.bilibili.com/video/BV1KvsE6bEPw/">中文 · 哔哩哔哩</a>
</p>
<!-- veyra-creator-and-tutorials:end -->
