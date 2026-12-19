# 当前项目状态

更新于 2026-12-18。

**[Veyra 2.2.6](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.6)** 提供 NVIDIA 和 AMD 标准安装器、标准便携包和四库字幕便携分卷。重点改进采集补帧节奏、VFG 高档内存占用、GTA6 HUD 与游戏字幕保护、小地图补帧及配置恢复。新增全屏录制浮窗、采集配置和 IPTV，移除开场音乐。[完整更新](RELEASE_NOTES_2.2.6.md) · [对应源码](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.6-sources) · [工作日志](WORKLOG.md)

## 历史版本

- **[Veyra 2.2.5](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.5) 正式发布**：仅提供绿色便携压缩包（不含 EXE 安装器），分为标准版（`NVIDIA` / `AMD`，不含任何 `GameSub/` 文件、保留界面入口且为内置更新器默认通道，提供 Ed25519 签名在线更新清单 `Veyra-portable-update-v1.json`）与电台字幕完整四库版（`NVIDIA-RadioSub` / `AMD-RadioSub` 双分卷 `.zip.001`/`.zip.002`，根目录 `GameSub/` 预装 `localizationplus-db-2026.12.7` 电台/播客+音乐歌词+NPC+警频四库，首启自动展开且后续在线更新标准版不被覆盖）。核心包含：补帧丝滑（`fgSmooth`）与 60→30 智能兼容联动及固定 60/120 Hz & G-SYNC 节奏修复、后台无感切效、VFG 性能优化版边缘白边与拖影修复、`HudLock` 补帧前擦除与 `SubtitleHold` 弹出/世界 UI 防撕裂重构、D3D12 交换链内字幕与全 HUD 管线（录制/即时回放/虚拟摄像机默认双层后置合成）、上游 [`liusihang/Veyra-LocalizationPlus`](https://github.com/liusihang/Veyra-LocalizationPlus) `dev-26.12.7` 同步与致谢、覆盖安装白名单残留清理与跨版本私有脏缓存清理、内置字幕时间轴对齐、Issue #570 与全量 PR/P0 修复。[完整更新说明](RELEASE_NOTES_2.2.5.md) · [对应源码](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.5-sources) · [工作日志](WORKLOG.md)。

[Veyra 2.2.4](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4) 正式发布，提供 NVIDIA 和 AMD 安装器、便携版及 Ed25519 签名在线更新索引。[完整更新说明](RELEASE_NOTES_2.2.4.md) · [对应源码](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4-sources)。

[2.2.3 历史发行](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3) · [完整更新](RELEASE_NOTES_2.2.3.md) · [对应源码](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3-sources)。

[2.2.2 历史发行](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.2) · [完整更新](RELEASE_NOTES_2.2.2.md) · [构建记录](BUILD_2.2.2.md)。

[2.2.1 历史发行](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.1) · [构建记录](BUILD_2.2.1.md)。

[2.2.0 历史发行](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.0) · [2.2.0 对应源码与构建](BUILD_2.2.0.md)。

## 2.2.3（开发中，本地 main，未发版）

- 2026-12-02（隔离分支 `antigravity/amd-vfg-20261202`，未合 `main`、未发版）：新增 **AMD 专属 VFG（DirectML + HLSL）补帧后端**（`FrameGenerationBackend::AmdVfg` / `"amdvfg"` / `pipeline::VfgAmdDmlBackend`），独立开源上游已推送至 `https://github.com/Likely7/NV-VFG-Turbo`（`792213e`）。**严格隔离规则（严禁混用）**：`AmdVfg` 仅限 AMD 显卡（`0x1002`）使用，NVIDIA 显卡（`0x10DE`）继续独占原生 CUDA VFG（`FrameGenerationBackend::Vfg`），五层硬门控禁止跨厂商路由或回退。已在 RTX 5070 + AMD Radeon 2-CU 核显实机验证双卡隔离与端到端播放（AMD RX 7000/9000 独显实时帧率待测）。详见 [AMD VFG 集成记录](AMD_VFG_DML_2026-12-02.md)。
- 2026-12-01：beta1–beta4、深度性能、GPU/超分优化、界面刷新与 Codex 12-01 修复已经发布前准备审查合入 main，NR 精调工作台拖动问题已修。[发布前准备记录](RELEASE_PREP_2.2.3_2026-12-01.md)（含待拍板事项与未测范围）。
- 合入 Antigravity 的 2.2.3 改造、Claude 的稳定化修复（按 Codex 交接实施）、采集卡一键适配与专业模式自动配置、2.2.3 性能方案（两轮 Fable 5.2 复审），以及 Codex 的原生 NR 调节与模型实验室（A/B 权重轴、逐层画质微调、NR 前后调色、NR 残差层、NVIDIA 光流网格、配方与导出）。整合时的取舍、验证和 GPU 占用核对见 [整合记录](MAIN_INTEGRATION_2.2.3_2026-11-29.md)。
- 分项记录：[稳定化](STABILIZATION_2.2.3_2026-11-29.md) · [一键适配 / 自动配置](AUTO_CONFIG_2026-11-29.md) · [性能方案](PERF_PLAN_2.2.3_2026-11-29.md) · [性能方案实施](PERF_IMPL_2.2.3_2026-11-29.md)。
- 仍待处理：热切换最长停住约 10 s、采集卡开播初始化停顿、U2（1:1 RTX 视频超分修复）待定，以及整合记录里 Codex NR 代码的审查跟进项。

## 2.2.2

合入 PS5 双键位与「默认」档案、准星和字幕防拖影、全效果 HUD 保护、实时译文位置与色板、采集驱动阻塞隔离、软件内更新进度与稍后重启。Antigravity 的启动诊断和便携打包修复已在本地 main，整合时保留便携更新与回退。Claude 已收录的光流、回放、录音、低延迟和显示修复沿用现有主线历史。

2.2.2 整合了 Lanczos-2 AA 缩小、#258 智能超分、Claude 性能诊断、近期采集和串流修复、SDK 更新及 Antigravity 启动和打包修复。 [2.2.1 以来的整合记录与 1440p60 NV12 实卡对照](INTEGRATION_2.2.2.md) · [工作日志](WORKLOG.md)

## 2.2.0

- 11 月 20 日社区修复覆盖导出续跑与文件恢复、硬解回退、字幕字体、Xbox 音频时钟、PS5 手柄、Moonlight 配对和虚拟摄像机。#203 实时翻译在「设置 → 播放 → 实时翻译设置」和专业模式的字幕菜单提供。本机模型与 CPU 运行库按需下载。构建和验收范围见 [工作日志](WORKLOG.md)。

- 采集卡顿、自动去重及 60→30、采集爆音与空压缩帧、VFG/FSR/XeSS 稳定性。屏幕捕获拖拽裁切、录制分段、全屏 Home 耗时、RTP/UDP 组播及网络直播时移。见[采集与直播记录](CAPTURE_AND_LIVE_PLAN_2026-11-19.md)。
- Claude 的全来源高质量缩放、界面排版和五种新语言，补帧节奏修复、自适应倍率、HUD 锁定、NVENC 两遍编码与 AQ、补帧输出上限和 CUDA 缓存修复。见[缩放记录](PRESENT_SCALING_2026-11-18.md)和[补帧与录制记录](PUSHFPS_PORTS_2026-11-19.md)。
- 打开「采集卡 → 如何选择采集格式？」阅读内置指南。先选像素格式和输入色彩，再按原帖设置 60 帧采集、去重、VFG 和超分。
- [美乐威低延迟采集](MAGEWELL_LOW_LATENCY_2026-11-19.md)和[带签名清单的便携 ZIP 更新](PORTABLE_UPDATE_PLAN_2026-11-19.md)均已合入源码。发行包内置正式更新公钥，验证 GitHub Release 中的签名清单。
- 发行提供 NVIDIA 和 AMD 安装器、便携版。Windows 安装器尚未配置 Authenticode 发布者签名。以下各项构建、回归及硬件数据来自各自注明的版本。

## PS5 SDR亮度修复

源端 BT.1886 解码/sRGB编码不匹配已修正：SDR保留RGB码值，8位回退与PQ/HDR分开处理。完整构建、实际软硬解与GPU颜色/文件/采集/HDR回归通过；旧策略四组GPU误差13/255，新策略不超过1/255，图到呈现误差0。当前私有程序 `E:/项目/Veyra/tests/codex-ps5-sdr-code-values-20261119/app/veyra_qml_ui.exe`。[验证与边界](PS5_SDR_CODE_VALUES_2026-11-19.md)；真实PS5同场景尚未复测。本轮本地main领先远端，不把源码修复冒充既有下载包已更新。

## 主线

唯一源码：`E:/项目/Veyra/worktrees/main-claude-anr-20261113`，分支`main`。

虚拟摄像机Codex处理后全分辨率输出与Claude协议2/有序送帧/消费者帧率/OBS节拍修复已合main，产品提交`740534e`。此前NR/SR/补帧、AMD AMF FRC、RX9000 FSR4回退、即时回放/F9/麦克风、采集监听与录音解耦、浏览器全屏XeSS卡死、全效果剔除编辑、日落主题和启动音乐修复均已在main；未把旧分支重复合并。

本轮构建和回归结果见[主线整合记录](MAIN_INTEGRATION_2026-11-18.md)，计划见[本轮方案](MAIN_INTEGRATION_PLAN_2026-11-18.md)，产物位于`E:/项目/Veyra/{build,tests,logs,reports,tmp}/codex-main-integration-20261118`。旧状态全文在[历史归档](history/reports/CURRENT_STATUS_before_main_2026-11-18.md)，其中“最新/未合main/未发布”只描述当时。

## 八项社区 PR

11 月 18 日的整合记录保留作历史。11 月 19 日的[社区 PR 整合](COMMUNITY_PRS_2026-11-19.md)移除了 B 站专属播放、账号与扩展逻辑，保留通用直链和 Dolby Vision。

#140/#133/#127/#115/#99/#96/#75 保留原 head 合并，#136 纯源码采用（原 DLL/LIB 历史不进入主线）。通用浏览器播放桥、Dolby Vision、韩语、300%音量、Xbox/PS5/Elgato/截图与 Linux OBS 滤镜的适配及证据见[本轮记录](PR_INTEGRATION_2026-11-18.md)。当前构建 `E:/项目/Veyra/build/codex-pr-integration-20261118/app`，私有测试程序位于同任务 tests/app；GitHub 整合结果记在 WORKLOG/FINAL.json。旧主线整合回执仍保留作前序证据。

## 虚拟摄像机

- 录制旁启用，在直播软件中选择Veyra Virtual Camera；输出处理后的完整画面，尺寸独立于软件窗口。
- 默认帧率自动跟随消费者，30/60/120可作上限；30FPS源建议2X或4X配60FPS直播，3X的90→60固有快慢交替无法消除。
- 系统组件过期时设置页提示“更新组件”；安装需要本人确认Windows管理员界面。旧协议模块不会读取新协议，管理员OBS需更新已装系统组件并重启消费者。
- SDR NV12/709局部输出；HDR在该边界转SDR。摄像机只含视频，音频单独采集；XeSS显示端生成帧不包含在图内摄像机输出。
- [实现合同](VIRTUAL_CAMERA_PLAN_2026-11-17.md) · [Claude节奏修复与历史测量](VIRTUAL_CAMERA_CADENCE_2026-11-17.md)。历史RTX5070短测不等于其他GPU、真实直播或光学延迟验收。

## 发布与保留项

既有公开2.1.9发行记录见[发行执行](RELEASE_2.1.9_EXECUTION_2026-11-15.md)；11月17日两份虚拟摄像机附加包/对应源码的发布记录在[WORKLOG](WORKLOG.md)。GitHub main 和 v2.2.0 标签包含 11 月 19 日至 20 日的社区整合、安装器与本版更新说明。

Lecram两线继续暂停；AverMedia未完成诊断、Veyra原生音频驱动原型仍隔离保留。已完成分支的恢复方式见[分支归档](BRANCH_ARCHIVE.md)。脏工作树、依赖、用户配置、正式ZIP及许可对应源码保护。

后续任务从[开发与验证](DEVELOPMENT.md)进入。硬件/实卡/其他消费者未验边界以具体本轮记录为准，不把早期“通过”当本次结果。
