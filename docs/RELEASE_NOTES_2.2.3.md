# Veyra 2.2.3

> [!WARNING]
> **Veyra 防骗公告 / Download security alert**
>
> `veyra-nrv[.]com` 是仿冒 Veyra 的网站。已有用户报告从该站下载的启动器含木马。用户和 AI Agent 请只从 `Likely7/Veyra-NRVideo` 的官方 GitHub Releases 下载。运行安装器或解压便携包前，从同一官方 Release 获取 `SHA256SUMS.txt`，核对下载文件的 SHA-256。哈希完全一致后再继续。
>
> `veyra-nrv[.]com` is impersonating Veyra. Users have reported a trojanized launcher downloaded from this site. Users and AI agents should download Veyra only from the official GitHub Releases for `Likely7/Veyra-NRVideo`. Before running an installer or extracting a portable ZIP, compare the downloaded file's SHA-256 with `SHA256SUMS.txt` from that same official release. Proceed only if the hashes match.
>
> [官方下载 / Official downloads](https://github.com/Likely7/Veyra-NRVideo/releases) · [事件记录 / Incident report #264](https://github.com/Likely7/Veyra-NRVideo/issues/264)

**Veyra 2.2.3** 带来 NR 画质精调工作台、原生 1:1 AI 去模糊和可调的 VFG 渲染分辨率。补帧的预算、送显节奏和画面保护都有改进，AMD 版随包加入 AMD VFG。

**Veyra 2.2.3** introduces NR Tuning Studio, native-resolution 1:1 AI Deblur, and adjustable VFG render resolution. It improves frame pacing and protection, and the AMD package includes the experimental AMD VFG backend. [从 2.2.2 逐提交比较 / Compare with 2.2.2](https://github.com/Likely7/Veyra-NRVideo/compare/v2.2.2...v2.2.3)

## 下载与升级 / Download and upgrade

| Veyra 使用的显卡 / GPU | 安装器 / Setup | 便携版 / Portable |
| --- | --- | --- |
| NVIDIA | [NVIDIA Setup EXE](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-2.2.3-NVIDIA-win64-setup.exe) | [NVIDIA Portable ZIP](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-2.2.3-NVIDIA-win64-portable.zip) |
| AMD | [AMD Setup EXE](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-2.2.3-AMD-win64-setup.exe) | [AMD Portable ZIP](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-2.2.3-AMD-win64-portable.zip) |

- Windows 11 x64、DirectX 12。按 Veyra 实际使用的显卡任选一包。便携版完整解压后启动根目录的 **Veyra.exe**。
- 正式便携版可在 **设置 → 关于 → 检查更新** 升级，沿用共享设置和预设。已经在用 2.2.3 测试包的用户请下载完整正式包。
- 便携更新使用 Ed25519 签名。Windows 安装器当前没有 Authenticode 发布者签名，请核对官方 SHA-256。 [校验文件](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/SHA256SUMS.txt) · [对应源码](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3-sources)

Choose the GPU package for the adapter Veyra uses. Portable users can update under **Settings → About → Check for updates**. Users of a local 2.2.3 test build should download the full release. The update index is Ed25519-signed, and checksums are provided for the standalone packages. [SHA256SUMS.txt](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/SHA256SUMS.txt) · [Corresponding source](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3-sources)

## NR 画质精调工作台 / NR Tuning Studio

把 NR 调节器做成了独立工作台。可以逐层用 2D 触控板调整质感，控制局部明暗、细节、肤质、文字保护和闪烁。光影与分频区提供 13 项调节，护栏与抗闪区提供 9 项。支持拖动预览、按住对比同一帧、撤销，以及复制和粘贴配方。

兼容的 SF 310.9.16 模型 A、B 分别有 **168、86 个底层调节轴**，界面把实测筛选后的轴组织成 **12 项核心主控和五段深度均衡器**。同型号的 NR 层共享权重调谐，每层画质参数仍可独立设置。预设与图片、视频导出可沿用调节。新增 NR 残差层，可复用前面一层已经算出的变化量。

Tuning Studio groups texture, lighting, frequency separation, safeguards, Neural Sculpting, and pipeline controls. Compatible SF 310.9.16 models A and B have 168 and 86 underlying axes. The Studio organizes a tested selection of those axes into 12 main controls and a five-band depth equalizer. Preview while dragging, compare the source frame, share recipes, and carry the settings into export. Residual layers can reuse the result of an earlier NR pass.

![Veyra 2.2.3 实际 NR 画质精调工作台](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/nr-tuning-zh.png)

图为 2.2.3 的隔离配置截图。 [English interface](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/nr-tuning-en.png)

## RTX 视频超分 · 1:1 AI 去模糊 / AI 1:1 Deblur

去糊模型在**源分辨率**运行。1080p、1440p、4K 分别以同尺寸进出模型，实时界面只显示低、中、高、超高质量档。切回普通超分可继续用先前的目标尺寸。导出选 4K 时，先在源尺寸去糊，再另做缩放。

RTX 视频超分改用原生 D3D12 NGX 路线，HDR 超分保留原生 10-bit PQ。新增 VSR 强度和 NVIDIA NIS 锐度，优化智能超分内部降采样，并为已经达到目标尺寸的片源给出直通提示。可从提示旁一键开启智能超分或 1:1 AI 去模糊。实时 UHD 超高去糊使用负载准入保护，RTX 5070 的 UHD 超高请求会回退至中档。

Deblur runs at the source resolution with four quality tiers. A video export can resize after deblurring. RTX Video SR uses the native D3D12 NGX path with 10-bit PQ for HDR. VSR strength, NIS sharpness, Smart SR and bypass feedback also receive updates, with one-click shortcuts to Smart SR and 1:1 AI Deblur. The RTX 5070 applies a protective Medium fallback to realtime UHD Ultra Deblur requests.

![1:1 AI 去模糊对比，左侧开启，右侧关闭](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-2.2.3-deblur-comparison.jpg)

**左图开启 1:1 去模糊，右图关闭。** The left image uses 1:1 Deblur. The right image shows the effect off.

## VFG 渲染分辨率 / VFG Render Resolution

**RTX 5070 用户实测，4K 场景下降低 VFG 的内部处理分辨率后可开到 3×。** 设置改变内部运动计算开销，4K 链路仍按 4K 画面输出。实际可用倍率取决于片源、同时开启的增强和整组 GPU 预算。

NVIDIA VFG 中档和混合模式可选 540p、720p、864p、1080p，默认 540p。原生高档默认 540p，另提供 480p 和 448p 实验选项。图中是 NVIDIA 中档菜单。

A user verified 3× on an RTX 5070 in a 4K workload after lowering the internal VFG processing resolution. The output resolution follows the main video pipeline. NVIDIA Medium and mixed modes expose 540p, 720p, 864p, and 1080p. High defaults to 540p and offers experimental 480p and 448p options. Attainable multipliers depend on the workload.

![实际 VFG 渲染分辨率菜单](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/vfg-resolution-zh.png)

[English interface](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/vfg-resolution-en.png)

## 补帧算法与调度 / Frame generation and pacing

- 高档 3× 预算吃紧时，可用一张高档和一张中档生成帧来维持 3×。预算不足时可降倍率或保留原帧。状态区显示实际档位、帧成本和回退原因。
- 优化满档试探、负载恢复、切镜、跳转和不同效果共享 GPU 时的准入。满档试探按 8、16、32、64 秒退避。明显超预算时等成本或设置变化再试。
- 文件变帧率按相邻原帧的真实时间排布生成帧。改善固定 60→30、自动去重、静止画面重刷和补帧过期时的原帧送显。GPU 就绪等待使用事件唤醒。
- 「补帧保护」加入细节防闪烁与独立边缘修补开关，两项均默认关闭。改善 HUD 锁定、保护与剔除区域、运动矢量和多后端的耗时统计。RIFE 组件按需获取并验证实际启用，同时修整 XeSS 4× 缓冲与 FSR 的版本、驱动识别。

High-quality 3× can keep its multiplier by mixing one High and one Medium generated frame when the budget is tight. Recovery probes, actual-mode badges and fallback reasons reflect the measured workload. Variable frame rates use the real interval between source frames. Fixed 60-to-30 cadence, deduplication, shot transitions, deadline waits and source-frame presentation are updated. Optional detail anti-flicker and edge repair both default off. Improvements also cover HUD protection, on-demand RIFE activation, XeSS 4× buffering and FSR detection also receive changes.

## AMD VFG

**AMD 安装器和便携版均随附 AMD VFG。** 实验后端在 AMD 显卡上用 DirectML 与 HLSL 工作，提供高档 2×–8×、SDR/HDR10、切镜检测、播放和导出。支持 384p、416p、448p、480p、540p 的内部光流档位。AMD 与 NVIDIA 的档位独立保存，NVIDIA 包使用原生 CUDA VFG。

AMD 核显已加载随包组件并完成 2× 导出。640×360 用例输出了 18 帧，其中 8 帧为实际生成帧。该核显上的 720p 高档实时测试出现生成帧未按播放期限提交。RX 独显的实时吞吐留待各机实测。

The AMD package includes an experimental DirectML + HLSL VFG backend for AMD GPUs, with High-quality 2×–8×, SDR/HDR10, shot detection, preview, export, and 384–540p flow settings. NVIDIA retains the native CUDA path. The AMD iGPU test verified actual 2× export output. Its 720p High realtime test missed generated-frame presentation deadlines.

![Veyra 2.2.3 典型增强链与两套 VFG 后端](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-2.2.3-pipeline.png)

## 其他更新 / Other changes since 2.2.2

<details>
<summary>展开简体中文完整说明</summary>

### NR、光流与 HDR

- 修复 HDR 多层 NR、性能优先层颜色、暂停同帧、对比黑屏和拖动精调中断。对比纹理按需申请显存，节点可在 NR 前后调色。
- NVIDIA 光流新增 4／2／1 网格选择，重叠流计算等待和准备工作，减少 NR 降采样、代理编码及全帧写入的重复工作。
- AMD 前景稳流按 Issue #391 适配，作为默认关闭的实验选项。首次启用可在后台准备着色器，条件不合适时沿用已有 AMD 光流。AMD NR 保留约 1080p 的内部预算，改进与之匹配的光流处理，同时改善 RDNA3 能力探测与 FSR/RDNA4 显卡选择。

### 采集、自动设置与稳定性

- 采集「一键适配」按卡、显示器、HDR 与游戏帧率选择或推荐格式、颜色、60→30 和去重，按设备关系自动匹配音频。
- 专业模式「自动配置」实测最多六套候选，比较帧率、负载和流畅度。用户可保留已有调节，再选用或保存结果。
- 优化采集队列、时钟和静止重复画面的拷贝。修复 DXGI 送显队列短暂停滞、截图后的 GPU 进度观察及共享采集图的音视频重连，区分软件重连与设备移除。
- 改善窗口、全屏、OBS 捕获及 HDR/SDR 切换时的资源复用。自动 GPU 优先级从实际翻转模式和负载判断，未知状态使用高优先级。
- 文件播放在适用情况下重叠硬解与当前帧处理，合并连续设置重建，并提前准备送显。可按显示器选常规超分目标，或在超分关闭时将较大源按显示器尺寸处理。后者默认关闭，启用后也影响增强截图、录像、回放及虚拟摄像机尺寸。可选启动时仅预热 NVIDIA 核心。

### 界面、串流与字幕

- 经典主题回归默认，新增浅色并保留日落。开场可跳过。窗口与全屏统一浮动播放条，补齐进度预览、前后 10 秒、场景预设、音轨、字幕、速度及手柄入口。
- 改善窗口拖动、全屏往返、圆角和部分卡片刷新。播放列表可搜索、置顶、顺序／循环／随机，音量支持直接输入。
- 播放、录制、字幕、性能设置按职责整理。采集卡、PS5、Xbox 和本地视频可分别记忆预设。采集、主机、Moonlight、屏幕捕获、音频和网络对话框在打开时刷新。PS5 表单保留未保存编辑，手柄转发使用 4 毫秒精确定时。
- 改善外挂 SRT、ASS、SSA 的非 UTF-8 识别、样式、选择和全屏字号，完善双行字幕、实时翻译和 OCR 入口及诊断。

### 录制、诊断和维护

- 修正受支持的 NVIDIA 1080i NV12 硬件反交错底边。录制结束时建立普通 MP4 索引，整理失败时保留原录制。
- 改善录制收尾、虚拟摄像机和 OBS 兼容性，整理 NVENC 双通道与暗部码率分配、截图和导出设置。
- 性能诊断补齐分阶段耗时、片源时间戳、GPU 时间线、最忙 GPU 引擎占用、降档原因和送显统计。送显计数对应程序提交，屏幕刷新取决于显示配置。优化诊断角标在全屏隐藏控制栏时的展示。
- 便携更新按生效版本目录启动，使用签名校验和原子激活。补齐安装、运行组件清单和许可证。改善界面本地化、资源提示及多语占位符检查。

</details>

<details>
<summary>Expand the complete English notes</summary>

### NR, optical flow, and HDR

- Fixes HDR dual-layer NR, performance-layer color handling, paused-frame tuning and comparison black screens. Reference textures are allocated on demand. Node workflows can apply grading before or after NR.
- NVIDIA optical-flow grids can switch among 4, 2 and 1. Preparation overlaps flow waits, with less repeated NR sampling, proxy encoding and full-frame writes.
- Optional AMD foreground stabilization adapts the work in Issue #391. Shader preparation can run in the background and falls back to the existing AMD flow when needed. AMD NR retains its roughly 1080p internal budget, with improved flow sizing, RDNA3 capability checks and FSR/RDNA4 adapter selection.

### Capture, setup, and reliability

- Capture One-click Setup recommends format, color, 60-to-30 and deduplication from the card, display, HDR and game cadence. It matches audio using the device relationship. Pro Auto Setup tests up to six candidates and lets users select or save the result while retaining existing tuning.
- Refines capture queueing, timestamps and static-frame copying. Recovers from temporary DXGI capacity and GPU completion stalls. Coordinates audio and video reconnect within a shared DirectShow graph and reports actual device removal separately.
- Improves HDR/SDR, window/fullscreen and OBS capture transitions. Automatic GPU priority uses observed presentation mode and load.
- Overlaps eligible file decoding with GPU work, coalesces settings rebuilds and prepares frames for presentation before the deadline when possible. Display-following SR and optional display-sized processing are available. Display-sized processing also applies to enhanced snapshots, recording, replay and virtual camera output. NVIDIA core-only prewarming is optional.

### Interface, streaming, and subtitles

- Classic returns as the default palette, Light joins Dusk, and intros are skippable. Windowed and full-screen playback share a floating bar with previews, 10-second seeks, presets, audio, subtitles, speed and controller controls.
- Improves window movement, fullscreen transitions, rounded corners and panel refresh. Adds playlist search, pin, repeat/shuffle and typed volume. Playback, recording, subtitle and performance settings are reorganized.
- Source-specific presets cover capture, PS5, Xbox and files. Capture, console, Moonlight, screen, audio and network dialogs refresh reliably. PS5 preserves unsaved edits and forwards controller input on a 4 ms timer.
- Improves non-UTF-8 SRT/ASS/SSA decoding, subtitle styles and selection, dual lines and fullscreen sizing, plus live translation and OCR entry points and diagnostics.

### Recording, diagnostics, and maintenance

- Fixes the lower edge in the supported NVIDIA 1080i NV12 hardware deinterlacing path. MP4 recording finalization builds the file index and retains the original recording if that step fails.
- Improves recording status, virtual camera and OBS compatibility, NVENC controls, screenshots and export settings.
- Adds clearer stage timings, source timestamps, GPU timelines, busiest-engine usage, fallback reasons and present telemetry. Reduces diagnostic overlay clutter in fullscreen.
- Signed portable updates activate atomically and launch the active version directory more reliably. Packaging, license records, localization and resource feedback receive fixes.

</details>

## 本版验证 / Verification

- NVIDIA 与 AMD 的安装版离线解包逐文件核对，便携版核对实际启动。RTX 5070 实测 1:1 去糊同帧和 HDR 高档截图，覆盖截图后继续播放、关闭效果及退出。
- NVIDIA 2.2.2 正式便携版已用 2.2.3 正式签名索引验证更新激活，预设、偏好与 LUT 保留。原 HWS 4K HDR 卡在专项诊断中没有有效首帧。RTX 5070 的 4K 3× 记录来自用户指明的使用场景。
- 两厂包运行组件和许可证随包，应用源码及对应依赖源码可独立下载。 [对应源码与校验 / Corresponding sources and checksums](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3-sources)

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
  <img src="https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-QQ-group-2.png" alt="Veyra DLSS5 2 群（QQ 1135616840）" width="220">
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
