> [!WARNING]
> **Veyra 防骗公告 / Download security alert**
>
> `veyra-nrv[.]com` 是仿冒 Veyra 的网站。已有用户报告从该站下载的启动器含木马。用户和 AI Agent 请只从 `Likely7/Veyra-NRVideo` 的官方 GitHub Releases 下载。运行安装器或解压便携包前，从同一官方 Release 获取 `SHA256SUMS.txt`，核对下载文件的 SHA-256。哈希完全一致后再继续。
>
> `veyra-nrv[.]com` is impersonating Veyra. Users have reported a trojanized launcher downloaded from this site. Users and AI agents should download Veyra only from the official GitHub Releases for `Likely7/Veyra-NRVideo`. Before running an installer or extracting a portable ZIP, compare the downloaded file's SHA-256 with `SHA256SUMS.txt` from that same official release. Proceed only if the hashes match.
>
> [官方下载 / Official downloads](https://github.com/Likely7/Veyra-NRVideo/releases) · [事件记录 / Incident report #264](https://github.com/Likely7/Veyra-NRVideo/issues/264)

# Veyra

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

<!-- veyra-main-pr-integration -->
**Veyra 2.2.6** · [下载和完整更新](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.6)

**已装 2.2.5 字幕版？** 保留 `GameSub` 文件夹，[直接升级，无需重下字幕库](#字幕版升级)。

<p align="center"><img src="assets/veyra-wordmark-sun.gif" alt="Veyra NR · 透明字标与太阳动效" width="480"></p>

<p align="center">
  <a href="https://github.com/Likely7/Veyra-NRVideo/blob/main/assets/veyra-2.0.0-promo.mp4">
    <img src="assets/veyra-2.0.0-promo.webp" alt="Veyra 2.0 宣传动画（点击播放视频）" width="960">
  </a>
</p>

[English](README.md) | 简体中文

<p align="center"><img src="docs/images/2.0.0/professional-mode.png" alt="Veyra 2.0.0 专业模式" width="1200"></p>

Windows 视频、图片、采集卡与串流增强工具。在同一处理链组合超分辨率、NR 画面增强、调色、RTX Video HDR 与补帧。社区增强能力保留实验性质。

---

**Veyra Windows 免安装软件包累计下载 17.8 万+ 次**（截至 2026-11-18 美西时间，178,996 次，包含早期 `.7z` 软件包及虚拟摄像头版本）；**GitHub Release 全部附件累计下载 21.4 万+ 次**（214,277 次，包含源码包、校验文件及图片等）。[GitHub Releases](https://github.com/Likely7/Veyra-NRVideo/releases) · 下载次数不是独立用户数。

[下载 Veyra 2.2.6](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.6) · [📖 英文使用文档 / GitHub Wiki](https://github.com/Likely7/Veyra-NRVideo/wiki) · [完整更新（中文/English）](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.6) · [反馈](https://github.com/Likely7/Veyra-NRVideo/issues)


**本机新增效果开销示例：** RTX5070，4K标准测试抗锯齿FXAA约0.15ms、SMAA/MLAA约0.30ms；最终网格美颜一张脸1080p约0.93ms、4K约1.42ms。不同素材/显卡会变化；AMD新模型没有本机实卡性能百分比。[条件与限制](docs/history/releases/RELEASE_NOTES_2.1.0.md)。

**[Veyra 中文知识库（飞书）](https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home)**：整理四个群聊的消息汇总成的 Veyra 使用文档，大部分软件问题、采集卡问题可以先在里面查找答案。

**📖 [English Documentation / GitHub Wiki](https://github.com/Likely7/Veyra-NRVideo/wiki)**：供海外用户查看英文安装指南、采集卡兼容性、常见故障与群友实测经验。

## 最新更新 · 2.2.6

- 优化 VFG 高档 2× 采集补帧节奏与长时间运行的内存占用。固定 HUD 保护减少文字抖动和地图外拖影，对识别到的矩形小地图单独补帧。HUD 和游戏字幕保护选项新增 GTA6 前缀。
- 新增采集配置、全屏录制计时和暂停、IPTV 播放列表，修复预设恢复和隔行视频播放问题，移除开场音乐。
- NVIDIA 和 AMD 标准版均提供安装 EXE 和便携 ZIP。新版启动时会自动修复 2.2.5 原版字幕更新器，[已有字幕库可直接沿用](#字幕版升级)。没有 `GameSub` 的标准版用户照常更新即可。
- **首次使用字幕或旧库已丢失？** RadioSub 字幕版仅提供便携分卷。下载对应显卡的两卷，放在同一目录，用 7-Zip 打开 `.zip.001` 即可解压全部四个字幕库。

[查看完整更新](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.6) · [2.2.5 历史发行](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.5)

## 功能重点

**NR 调控：** 每层 NR 的“增强变化量 → 总变化强度”最高为 5。“画面调控”默认关闭，开启可选自动／手动。自动分别适配风格 0／1／2，新增力度滑块（0 保留原始强度，1 完整纠偏）。手动共九项：色相、色度、中性色、原图色彩保留、亮度保持、暗部、高光、局部压缩和时域稳定；“采用当前风格的自动参数”可作为手动起点。切换方式保留手动数值，关闭调控保留原始残差算法。5 是一次推理结果的残差外推，保护会降低对应变化量，不能保证所有素材在完整局部增益 5 下无失真。预设、列表／节点会话、PNG 与视频导出共用这些设置。验收与已知限制见[本轮记录](docs/history/reports/NR_STRENGTH_PROTECTION_EXECUTION_2026-10-05.md)。

- **全新界面**：首页、极简、专业列表、节点、调色、导出和设置重新组织；支持简中、繁中、English、日本語、한국어。
- **节点编辑与多层 NR**：连线编排处理顺序，NR/调色独立参数；列表与节点各自保存配置、会话和预设。
- **PC / Xbox 串流**：Moonlight/Sunshine 协议 PC 串流、非官方实验 Xbox 接入，与 PS5、采集卡、屏幕捕获共用增强。
- **导出页重做**：可编辑顺序队列、剪辑、MP4/MKV、多音轨/内嵌字幕、取消重试和完成提示音。
- **增强与兼容**：新版SF310.9.16双模型、50系NVIDIA原版与AMD lmxxf、DLSS/XeSS/FSR 补帧入口、采集优化及带重启确认的 OBS 游戏采集开关。详细新功能与修复见 Release。

## 下载、启动与升级

1. 按 Veyra 实际使用的显卡下载 [2.2.6 安装器或便携 ZIP](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.6)。安装版直接运行安装器，便携版用 Windows 或 7-Zip 完整解压到可写的新目录，运行根目录的 **Veyra.exe**。运行只需一个显卡包，源码包仅供重编译。
2. Windows 11 x64、DirectX 12；无需安装 Qt、Python 或开发 SDK。显卡/采集卡驱动仍需安装。后端各有硬件要求，主要实测显卡为 RTX 5070。
3. 先关闭效果确认基础画面和声音，再逐项开启。8K、多层 NR 和补帧会增加显存与处理时间，不保证所有组合实时运行。
4. **1.4.4 教程不再适用。** 2.0 使用独立配置目录，保留旧版用于回退；不要直接复制旧 `veyra.ini`、整个 `runtime_local` 或混装 DLL 覆盖新版。

**升级并保留设置。** 原来使用安装版的用户，退出 Veyra 后，可用对应显卡的安装器在原目录升级。更换目录时，将旧版的 `runtime_local/user-data-2.0.0` 和 `runtime_local/luts` 复制到新版相同位置，即可保留设置、预设和自定义 LUT。自定义数据路径以「设置 → 关于」显示为准。

### 字幕版升级

**从 2.2.5 字幕版升级，以下两种方式任选其一。** 新版 2.2.6 标准包会在启动时自动修复原版字幕更新器，四个字幕库都能继续用，无需单独打补丁。

- **推荐用软件内更新。** 在 2.2.5 打开「设置 → 关于 → 检查更新」，点击「立即更新」，准备好后点「重启完成更新」。保留原目录里的 `GameSub` 即可。
- **手动升级。** 完全退出 Veyra，把对应显卡的 [2.2.6 标准便携 ZIP](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.6) 解压到**新目录**。将旧版整个 `GameSub` 文件夹复制到新版 `Veyra.exe` 旁边，再启动。请勿直接覆盖旧便携目录。

**已经是 2.2.6？** 使用完整字幕版、打过补丁或字幕更新检查正常的用户无需操作。自行修改过脚本或单独升级过插件的用户，请保留现有文件。

首批 2.2.6 不会再收到同版本推送。如果还在使用 2.2.5 原版字幕更新器，可以按上面的手动步骤换用新版标准包，也可以下载 [5.5 KB 备用补丁](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.6/Veyra-2.2.6-GameSub-updater-only.zip)。用 [SHA256SUMS.txt](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.6/SHA256SUMS.txt) 核对后，退出 Veyra，把补丁解压到 `Veyra.exe` 所在目录，合并 `GameSub` 文件夹并覆盖原版脚本，再启动。

## 新版操作

### 片源与页面

首页选择 **打开视频、采集卡、PS5 串流、PC 串流、Xbox 串流、屏幕捕获**；本地视频/图片也可拖入。底部导航切换首页、极简、专业、调色、导出和设置；隐藏时移到下沿唤出。

- **极简**以画面为主，悬浮条控制片源、进度、音量和全屏，可在设置中隐藏。
- **专业列表**右侧为画质、补帧、色彩、声音、显示；顶部处理顺序可定位设置，底部显示输入/输出、GPU 耗时和负载。
- 文件画面点击暂停/继续，左右键跳转 5 秒；双击或点按钮切全屏。全屏移到顶沿可切换极简/专业，列表全屏按 **Home** 打开快速调节，**Ctrl+L** 锁定控制条。快捷键可在设置修改。
- 增强快捷键：**Ctrl+Alt+PgDown / PgUp** 下一个 / 上一个预设，**Ctrl+Alt+G** 切换补帧倍率（只在当前后端支持的倍率间切换），**Ctrl+Alt+F** 补帧开关，**Ctrl+Alt+S** 超分开关，**Ctrl+Alt+N** 全部 NR 层开关，**Ctrl+Alt+C** 画面对比开关。每次切换都有画面提示（不进入录制、即时回放和虚拟摄像机）。可在「设置 → 快捷键」重新绑定，但不能清空；如果旧的自定义绑定已占用其中某个按键，原操作保留该键，新操作暂不绑定，需在设置中指定。文本框输入时不生效。键鼠交给 PS5 / Xbox 串流时只有绑定到 F7–F10 的才生效，交给 PC 串流时不生效（请先释放键鼠）；使用 AltGr 输入字母的键盘布局或其他占用 Ctrl+Alt 热键的软件时，请改绑。
- 顶部 **截图** 保存处理画面；预设菜单保存、管理、导入自己的配置，不强加内置画质预设。

### 列表模式

列表与节点的 **NR 版本** 可选RTX20–50 · SF310.9.16、RTX50 · NVIDIA原版、RX 7000 / 9000 · AMD NR（实验，按显卡路由RedDuke／lmxxf）。SF默认性能模型B，关闭“启用性能优化版”使用旧模型A；原版开关置灰，AMD默认开启时用Small、关闭用原模型，各层选择可保存。旧Lecram/SF-v2设置迁移至新版SF。不支持的版本保留置灰，支持的版本切换时全 NR 链同步。AMD NR需要驱动HIP 7；视频最高内部1080p推理并合成原尺寸输出，不等于原生4K NR；图片保持原尺寸模型预算。2.1.1通过SDR线性代理进行AMD原生HDR NR，再将结果还原至HDR基底（[本版说明](docs/RELEASE_NOTES_2.1.1.md)）。[本版运行组件身份](docs/history/releases/BUILD_2.1.0.md)。

顶部选 **列表**，按需开启超分、NR、RTX Video HDR。NR 最多四层，独立调整内部尺寸、强度等参数；总开关关闭全部 NR，重开恢复各层原状态。

列表的 **NR 全局保护区域**排除区域内全部 NR 层效果，保留非 NR 处理结果，可用于 HUD/字幕。调色页提供基础调整、曲线、混色器、色轮、LUT 与颜色预设。

补帧页选可用后端/倍率，并核对内容节奏、显示同步、低延迟队列、输出上限。原画/增强对比期间补帧暂停，退出恢复。提交 FPS 不等于物理屏幕显示帧数或端到端延迟。

### 节点模式：编排自己的处理链

专业页顶部选 **节点**。这是实际执行的处理链，不只是示意图。

1. 从输入到输出保持有效连接。空白处右键或点 **添加节点**。
2. 拖动输出端口到输入端口，或依次点击两端。节点拖到线上可插入；拖离主链或按住 **Alt** 松手可断开。
3. 在节点内直接调参数，NR/调色可独立设置、按允许顺序放在超分前后。右键可删除、复制、重置；复制产生独立的**未连接副本**，接入前不运行。
4. **中键平移、滚轮缩放**；适配视图/自动排列整理布局。“草稿未运行”表示编辑链未连通或不合法，不代表所有可见节点都生效。
5. 光流在输入后计算并共享，超分为单实例；RTX Video HDR 在补帧前，补帧固定末端，DLSS/XeSS/FSR 选一个后端。不是任意分支混合图。
6. 列表和节点分别保存参数、预设、会话。切回列表恢复原列表配置，节点链保留；切换重建处理链，可能短暂停顿。

**节点模式不支持离线导出，也没有列表的 NR 全局保护区域。** 导出前切回列表并确认效果，不会自动转换节点链。

### 采集与串流

| 来源 | 操作要点 |
|---|---|
| 采集卡 | 选设备、分辨率、帧率，再选支持的像素格式和音频输入；关闭其他程序占用。PQ/HLG/709、Limited/Full 匹配实际信号。美乐威 Pro Capture 有专用低延迟选项。 |
| PS5 | 主机启用远程游玩，搜索或手填 IP；点击“获取 Account ID”打开 [Account ID 指南](docs/PSN_ACCOUNT_ID.md)（通过 [chiaki-ng](https://github.com/chiaki-ng/chiaki-ng) 使用索尼官方登录；切勿在第三方网站粘贴 NPSSO cookie），将数字 ID 或 Base64 ID 填入软件，再输入主机八位配对码。已保存主机可直接重连。 |
| PC | 主机自行安装配置 Sunshine；Veyra 发现/添加主机、PIN 配对、选应用或桌面连接。Sunshine 不随包安装。 |
| Xbox | 按设备码流程登录，选开启远程功能的主机。非官方实验功能，服务、账号与主机限制可能影响连接。 |
| 屏幕 | 选窗口/显示器，避免捕获 Veyra 自身形成递归。 |

**屏幕捕获**现在用于观看视频。点击入口后选择「继续普通采集」，即可选用窗口或显示器。屏幕捕获的鼠标穿透已移除。PC 游戏、老游戏和模拟器推荐使用 [Magpie Experimental](https://github.com/SAOG0721/Magpie)。

**采集卡 → PS5手柄控制**：先配对主机；搭配第三方远程软件可将本机增强画面再串流、接收远端手柄输入，按需开启后台转发和音频监听。详细步骤与设备边界见2.0.8更新说明。

暂停采集/串流冻结预览并保留会话，不会暂停主机游戏。实卡、网络、HDR、手柄需按设备验证。

### 导出

切到**列表**确认效果，再打开导出页。添加文件后可排序、逐项修改、设置剪辑、MP4/MKV 与编码质量；音轨/内嵌字幕可保留全部或指定。

“保留全部”遇到封装不支持的轨道会跳过并提示；明确指定不支持轨道则报错。可暂停、取消重试，完成可响铃。默认 VBR 8 Mbps、导出时关闭当前播放以释放 GPU，可修改。实时补帧不代表所有后端支持离线补帧，以导出页接受的配置为准。

### OBS 与设置

OBS 游戏采集前，开启 **设置 → 通用与外观 → OBS 游戏采集兼容**。立即保存，选“是”重启生效，“否”下次生效；导出时需等任务结束。兼容模式 UI 软件绘制，部分阴影/模糊简化，视频增强仍用 GPU。游戏采集抓**视频**；录完整界面用 Windows 10 (1903+) 窗口采集。

**设置 → 通用与外观 → 启动后自动继续上次内容** 可选开启，恢复视频及进度，或采集卡设备、格式、帧率与音频配置；启动页面可选择极简或专业。双页面播放栏的倍速按钮可选 1× / 1.5× / 2× / 3×，不改变采集/串流和离线导出的速度。

**监控软件兼容** 默认“自动”：启动时检测到小飞机 RTSS，界面软件绘制，OSD 只显示在视频上。RTSS 后启动时按提示重启 Veyra。与 OBS 游戏采集同开，在 RTSS 给 Veyra 开启 “Use Microsoft Detours API hooking”，或改用 OBS 窗口采集。

**设置**支持选择运算 GPU、RTX50可选DLSS性能模式及可变刷新。每次启动后台检查更新，仅有新版时短暂顶部提示。检测到抖音直播伴侣时启动采用软件界面，运行期间把请求的实时GPU优先级暂限为高，伴侣退出后恢复请求值。

设置还包含语言/缩放、快捷键、GPU 监控显卡、音频设备、组件信息。反馈附显卡/驱动、素材、效果组合、发生时间及 `logs/veyra-qml.log`，崩溃附 `.dmp`；分享前检查私人信息。

## 已知边界

RTSS 7.3.7 在本机 RTX 5070 已验证兼容，游戏加加及其他叠加层/显卡组合尚未验证。真实 Xbox 长时间串流、主机经 VRR 采集卡输入仍待现场复测。RTX 30/40 社区 NR/补帧、FSR 4 ML 实卡、部分 NR TDR/显存增长与跨设备串流仍有未验证或未解决项，详见 Release。社区运行库不代表厂商认证或完整官方 DLSS 5 集成。

## 架构

```mermaid
flowchart TD
    UI[Qt Quick / QML 页面] --> Bridge[共享 Bridge / 配置 / 会话 / 预设]
    Sources[文件 / 采集卡 / PS5 / PC / Xbox / 屏幕] --> Source[FrameSource：帧、时间戳、色彩]
    Bridge --> Graph[共享 EnhanceGraph：有效处理链]
    Source --> Graph
    Graph --> Effects[多 NR / 单 SR / 调色 / Video HDR]
    Effects --> Live[实时预览：可选末端补帧]
    Live --> Present[原生 D3D12 视频窗口]
    Effects --> Export[列表离线导出 / 截图]
    Export --> Sink[编码封装 / 图片保存]
    Bridge --> Queue[导出队列：每任务配置快照]
    Queue --> Export
```

QML 管界面，视频由原生 D3D12 呈现。列表/节点共用引擎，未连接草稿不运行；导出不是录制预览窗口。

## 开源与构建

ANR 自写适配源码可追溯，公开包继续遵守上游 Beta 运行组件的再分发限制。

开发从[当前文档入口](docs/README.md)开始：[构建与验证](docs/DEVELOPMENT.md)、[界面代码职责](docs/ARCHITECTURE.md)。历史任务记录已单独归档。

[RX 7000 实验 NR 接入](docs/AMD_RDNA3_NR_PLAN_2026-10-29.md)支持 Small / Original 与内部百分比，保留 RX 9000 和 NVIDIA 路径。本地协议和界面回归已完成，RX 7000 实卡推理尚待验收。

Veyra 原有代码采用 [GPL-3.0](LICENSE) 并附 GPL-3.0 第 7 条 SDK 链接附加许可（见 [NOTICE.md](NOTICE.md)）；含 Chiaki 串流的组合程序同时适用 AGPL-3.0 与上游 OpenSSL 例外（见 licenses/remoteplay）。[第三方来源与许可](THIRD_PARTY_NOTICES.md)、[2.2.6 对应源码](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.6-sources)。源码与运行库/模型分离；Release manifest 用于发行审计，不用哈希锁阻止用户替换 DLL。

## 支持与反馈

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
