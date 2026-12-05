# Veyra 2.2.4

> [!WARNING]
> **Veyra 防骗公告 / Download security alert**
>
> `veyra-nrv[.]com` 是仿冒 Veyra 的网站。已有用户报告从该站下载的启动器含木马。用户和 AI Agent 请只从 `Likely7/Veyra-NRVideo` 的官方 GitHub Releases 下载。运行安装器或解压便携包前，从同一官方 Release 获取 `SHA256SUMS.txt`，核对下载文件的 SHA-256。哈希完全一致后再继续。
>
> `veyra-nrv[.]com` is impersonating Veyra. Users have reported a trojanized launcher downloaded from this site. Users and AI agents should download Veyra only from the official GitHub Releases for `Likely7/Veyra-NRVideo`. Before running an installer or extracting a portable ZIP, compare the downloaded file's SHA-256 with `SHA256SUMS.txt` from that same official release. Proceed only if the hashes match.
>
> [官方下载 / Official downloads](https://github.com/Likely7/Veyra-NRVideo/releases) · [事件记录 / Incident report #264](https://github.com/Likely7/Veyra-NRVideo/issues/264)

**Veyra 2.2.4** 重点重构固定刷新补帧送显节奏与真实上屏监控、统一 NVIDIA / AMD 性能优先 VFG（DirectML + HLSL）、修复性能充足时的假性调度降档，并集成 PS5 / Xbox 串流与手柄增强、GameSub 音频指纹字幕、Dolby Vision / HDR、Intel Arc FSR4、AMD NR 改进与 10 语完整本地化。

**Veyra 2.2.4** rebuilds fixed-refresh frame-generation pacing and true DXGI scanout telemetry, unifies NVIDIA and AMD under the default-on DirectML + HLSL Performance Optimized VFG backend, eliminates false frame-generation downgrade traps, and brings PS5/Xbox streaming and controller upgrades, GameSub audio-fingerprint subtitles, Dolby Vision/HDR improvements, Intel Arc FSR4, AMD NR upgrades, and 10-language localization.

## 下载与升级 / Download & upgrade

- **NVIDIA 显卡 / NVIDIA GPUs**：`Veyra-2.2.4-NVIDIA-win64-setup.exe`（安装版）或 `Veyra-2.2.4-NVIDIA-win64-portable.zip`（便携版）
- **AMD 显卡 / AMD GPUs**：`Veyra-2.2.4-AMD-win64-setup.exe`（安装版）或 `Veyra-2.2.4-AMD-win64-portable.zip`（便携版）
- **在线更新 / In-app portable update**：2.2.2 / 2.2.3 正式便携版可在「设置 → 关于 → 检查更新」校验 `Veyra-portable-update-v1.json` 的 Ed25519 签名并直接升级；安装版退出旧版后覆盖安装即可保留配置。
- **校验 / Checksums**：请核对同页 `SHA256SUMS.txt`；[对应源码 / Corresponding source](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4-sources)。

## 本版重点更新（中文）

### 1. 固定刷新补帧节奏、真实上屏 1% Low 与假性调度降档修复

- **固定刷新锁定送显（`DisplayLockedPacing`）**：彻底解决 60 / 120 / 144 / 180 Hz 固定刷新屏“自动同步”实时补帧下因翻转卡线导致的“重复一帧 + 顶掉一帧”振荡，同时在 VFG 4× 混合档中间帧增加 GPU 让出。真实 60 Hz 屏 A/B 实测：开启后 0 丢帧、真实上屏 1% Low 60.0 fps、端到端延迟 P50 23.5 ms（关闭基线 104 丢帧 / 30.0 fps / 33.1 ms）。
- **全刷新率拍频与整数倍兼容**：修复真实 60 Hz 屏 `59.94@60` 拍频穿越时的连续丢帧级联，并修复 `60@120`、`60@180`、`48@144`、`72@144`、`30@60` 等 `N >= 2` 整数倍屏幕的 `3-1-3-1` 乒乓振荡。
- **真实 DXGI 上屏监控与跨屏 200 ms 1% Low**：界面与全屏 OSD 同屏展示 **提交帧 + 上屏帧 + 1% Low 帧**，严格取自亚刷新 DXGI `ScanoutMonitor` 真实上屏数据，采用跨刷新率自适应的 `200 ms` 连续上屏微窗口 1% Low（消除 120/144/180/320 Hz 屏 2×/3×/4× 分拍与拍频造成的 40 / 60 / 68 fps 假低，同时真实掉帧、卡顿与 200 ms 冻帧照常反映）；性能诊断报告同步新增单帧级真实上屏掉帧检测与原始单帧 1% Low。
- **修复假性/粘性「补帧调度降档」**：消除性能余量充足时误触发调度降档、甚至卡死需要开关效果器才能恢复的问题。

### 2. 统一 NVIDIA / AMD 性能优先 VFG（DirectML + HLSL）

- 统一 NVIDIA 与 AMD 的 VFG 补帧路径，默认启用 **DirectML + HLSL 性能优先模式**，并将 `FGX_Medium` 精确 Cubic-clamped Softmax 与 SASS GELU 融合进 Flash-LDS HLSL 着色器（实机画质与原生实现达 53.99 dB 等价，耗时约为原 CUDA 的 0.61–0.89×）。
- 修复 VFG 边缘暗影与撕裂、#391 AMD 前景稳流一致性、#481 FSR FG 1× 死锁、#145/#454 Ada VFG Medium 兼容性，并恢复满档试探退避机制。

### 3. 采集卡、音频、HDR / Dolby Vision 与编解码

- 修复 2.2.3 采集卡自旋与 VFG 重叠回归、DirectShow 音频恢复死循环，默认优先 WASAPI 自动匹配。
- 新增 GC573 HDMI LPCM 5.1 / 7.1 采集与声道控制（#322）。
- 恢复 1:1 AI 去模糊的 RTX VSR 模型强度滑块。
- 新增 Dolby Vision CB1 逐像素自适应高光扩展、EDID 面板真实峰值亮度读取、全屏 HDR 自动开关 Windows HDR（可选）、IPTV 未声明 HLG 自动识别（#350）、BT.2390 自动 SDR 及双 SDR+HDR 截图。
- 修复 #482 QSV MFT 编码、#500 `<1080i` 绿条与反交错标志、#66 WGC STA、#403 播放列表快捷键与逻辑、#430 便携包 `app/` 目录布局。

### 4. 主机串流与手柄控制（PS5 / Xbox）

- **PS5**：新增 PSN 远程串流与待机唤醒/PIN（#262）、PC 麦克风转发与 `Ctrl+Alt+Shift+M` 静音切换（#277）、触控板实时开关（#279）；新增**自适应扳机自动上下车模式切换**（保留 F6 手动覆盖优先）。
- **Xbox**：新增可选 WebView2 V2 传输、高画质档、丢包恢复与状态 HUD（#289）；全面修复采集卡纯控制模式（`controlOnly`）及完整串流的连接、握手、错误诊断与手柄输入。

### 5. 超分、AMD NR、虚拟摄像头、广播字幕、界面与生态

- **AMD NR 与超分**：合入 #417–#420（Fast History 运动 ABI、NR→SR 顺序、会话驻留、故障恢复）、#491（RDNA3 ComputeCache 预置与 RX 9000/OF 保护）、#343（FSR SR 版本回读）、#360（Intel Arc FSR4 SR）、#210（Win10 FSR4 运行时 Agility SDK，可选）。
- **OBS 虚拟摄像头**：修复输出链路与兼容性问题。
- **GameSub 音频指纹广播/播客字幕（#502）**：随包内置运行时与 GTA 电台字幕数据库。
- **界面、CLI 与 10 语本地化**：专业模式新增可折叠遥测条与 PerfOrbs，修复 UI 重叠/跳动、GPU 优先级迟滞、边框/HUD/字幕画质；合入 #460/#461/#462（真实状态提示、键盘无障碍、危险操作确认）；新增 CLI 媒体参数、单实例转发与本地 NDJSON IPC；新增土耳其语界面与实时翻译（#446），10 语词表完整零缺译。

---

## What's New in 2.2.4 (English)

### 1. Fixed-Refresh Pacing, True Scanout 1% Low & False FG Downgrade Fix

- **Fixed-refresh locked pacing (`DisplayLockedPacing`)**: Eliminates "repeat 1 frame + drop 1 frame" oscillation on 60 / 120 / 144 / 180 Hz fixed-refresh monitors in Auto Sync real-time frame generation and adds GPU yield for VFG 4× mixed mid-frames. Real 60 Hz panel A/B testing measured **0 true drops, 60.0 fps true scanout 1% low, and 23.5 ms P50 end-to-end latency** (vs 104 drops / 30.0 fps / 33.1 ms with lock disabled).
- **Universal multi-refresh compatibility**: Fixes real 60 Hz `59.94@60` beat-crossing drop cascades and eliminates `3-1-3-1` ping-pong across all `N >= 2` integer-multiple displays (`60@120`, `60@180`, `48@144`, `72@144`, `30@60`).
- **True DXGI scanout telemetry & monitor-agnostic 200 ms 1% low**: Live UI and fullscreen OSD display **Submitted FPS, True Scanout FPS, and True Scanout 1% Low** driven strictly by sub-refresh DXGI `ScanoutMonitor`, using a contiguous 200 ms scanout window so pulldown/beat phase crossings on 120/144/180/320 Hz panels no longer show false 40/60/68 fps lows while real stutters and 200 ms freezes drop immediately. Performance Diagnostics retains raw single-frame scanout drop detection and single-frame 1% low.
- **False/sticky FG scheduling downgrade fixed**: Eliminates spurious "FG downgraded" lockouts when GPU headroom is sufficient (no longer requires toggling effects off and on to recover).

### 2. Unified NVIDIA & AMD Performance Optimized VFG (DirectML + HLSL)

- Unifies NVIDIA and AMD VFG under the default-on **DirectML + HLSL Performance Optimized mode**, fusing exact `FGX_Medium` cubic-clamped Softmax and SASS GELU into Flash-LDS HLSL shaders (53.99 dB real-gameplay parity at 0.61–0.89× native CUDA cost).
- Fixes VFG border dark shadows/tearing, #391 AMD object-flow parity, #481 FSR FG 1× deadlock, #145/#454 Ada VFG Medium compatibility, and restores full-tier probe backoff.

### 3. Capture, Audio, HDR / Dolby Vision & Encoding

- Fixes 2.2.3 capture spin / VFG overlap regressions and DirectShow audio recovery loops; prefers WASAPI auto-match by default.
- Adds GC573 HDMI LPCM 5.1 / 7.1 capture and audio channel controls (#322).
- Restores the RTX VSR ModelStrength slider for 1:1 AI Deblur.
- Adds Dolby Vision CB1 per-pixel adaptive highlight expansion, panel EDID peak luminance readback, opt-in auto Windows HDR toggle in fullscreen, opt-in IPTV HLG auto-detection (#350), and BT.2390 auto-SDR + dual SDR+HDR screenshots.
- Fixes #482 QSV MFT encoding, #500 `<1080i` green bar and deinterlace flag, #66 WGC STA, #403 playlist shortcuts, and #430 `app/` portable layout.

### 4. Console Streaming & Controllers (PS5 / Xbox)

- **PS5**: Adds PSN remote streaming with wake from rest mode / PIN (#262), PC microphone forwarding with `Ctrl+Alt+Shift+M` mute toggle (#277), touchpad live toggle (#279), and **automatic vehicle-mode switching for adaptive triggers** (keeping F6 manual override priority).
- **Xbox**: Adds selectable WebView2 V2 transport, HQ profile, video loss recovery, and status HUD (#289), plus comprehensive fixes for capture-card `controlOnly` mode, full-stream handshakes, error diagnostics, and gamepad routing.

### 5. SR, AMD NR, Virtual Camera, Radio Subtitles, UI & CLI

- **AMD NR & SR**: Integrates #417–#420 (Fast History motion ABI, NR→SR order, session parking, fault recovery), #491 (RDNA3 ComputeCache seeding & RX 9000/OF guards), #343 (FSR SR version readback), #360 (Intel Arc FSR4 SR), and #210 (opt-in Win10 FSR4 runtime Agility SDK).
- **OBS Virtual Camera**: Complete output pipeline and compatibility fix.
- **GameSub audio-fingerprint radio/podcast subtitles (#502)**: Bundled runtime and GTA radio subtitle databases included out of the box.
- **UI, CLI & 10-language i18n**: Collapsible Pro Mode telemetry bar with PerfOrbs, UI overlap/bounce & GPU priority hysteresis fixes, #460/#461/#462 (truthful status, keyboard a11y, destructive confirmations), CLI media arguments + single-instance forwarding + local NDJSON IPC, and Turkish UI/live translation (#446) across a complete 10-language catalog.

## 验证与已知边界 / Verification & Known Limits

- **中文**：通过 `veyra_live_timing_tests`（含 40 s 真实面板仿真、同频相位扫频、`N >= 2` 整数倍全刷与 200 ms 多刷测试）、`veyra_presentation_worker_tests`、`veyra_ui_contract_tests` 与 `frame-pacing-60hz-gate.py`（真实/虚拟 60 Hz 门禁均 0 丢帧 / 0 多重重复 / 1% Low 60.0 fps），并在 RTX 5070 真实 120 Hz 屏完成 2×/3× 实播验证。NVIDIA（3,218 项）与 AMD（3,854 项）便携 ZIP 均通过清单与生产公钥校验，`Veyra-portable-update-v1.json` 已完成 Ed25519 独立验签。**已知边界**：窗口模式下 DWM 系统合成在高负载推理时仍可能偶发顶帧（全屏无此问题）；1080i、Lecram、AverMedia 及原生音频原型继续留驻各自隔离分支。
- **English**: Passed `veyra_live_timing_tests` (40 s real-panel simulation, same-frequency phase sweep, `N >= 2` integer-multiple panels, and 200 ms multi-refresh tests), `veyra_presentation_worker_tests`, `veyra_ui_contract_tests`, and `frame-pacing-60hz-gate.py` (0 drops / 0 multi-repeats / 60.0 fps 1% low on both real and virtual 60 Hz gates), plus RTX 5070 real 120 Hz 2×/3× live checks. Both NVIDIA (3,218 files) and AMD (3,854 files) portable ZIPs passed per-file manifest and production public-key verification, and `Veyra-portable-update-v1.json` passed independent Ed25519 signature verification. **Known limits**: Windowed mode under heavy inference can still experience occasional DWM composition frame drops (fullscreen exclusive/independent flip is unaffected); legacy 1080i, Lecram, AverMedia, and native-audio prototypes remain on isolated branches.
- 产品提交 / Product commit `d4f731fe9e5cd136c024aa57fcd74299b9b9804e` · [对应源码与校验 / Corresponding sources and checksums](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4-sources)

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
  <img src="https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.4/Veyra-QQ-group-2.png" alt="Veyra DLSS5 2 群（QQ 1135616840）" width="220">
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
