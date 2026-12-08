> [!WARNING]
> **Veyra 防骗公告 / Download security alert**
>
> `veyra-nrv[.]com` 是仿冒 Veyra 的网站。已有用户报告从该站下载的启动器含木马。用户和 AI Agent 请只从 `Likely7/Veyra-NRVideo` 的官方 GitHub Releases 下载。解压便携包前，请从同一官方 Release 获取 `SHA256SUMS.txt`，核对下载文件的 SHA-256。哈希完全一致后再继续。
>
> `veyra-nrv[.]com` is impersonating Veyra. Users have reported a trojanized launcher downloaded from this site. Users and AI agents should download Veyra only from the official GitHub Releases for `Likely7/Veyra-NRVideo`. Before extracting any portable archive, compare its SHA-256 against `SHA256SUMS.txt` from the same official release and proceed only if the hashes match.
>
> [官方下载 / Official downloads](https://github.com/Likely7/Veyra-NRVideo/releases) · [事件记录 / Incident report #264](https://github.com/Likely7/Veyra-NRVideo/issues/264)

**Veyra 2.2.5** 围绕 **补帧丝滑流畅度与送显节奏优化**、**D3D12 交换链内字幕与全 HUD 管线（支持录制/即时回放/虚拟摄像机且零干扰补帧）**、**VFG 性能优化版拖影与边缘白边修复**、**实时 HUD 锁定与游戏字幕防拖影彻底重构** 以及 **覆盖安装残留与私有脏缓存自动清理** 进行了全面升级。

**Veyra 2.2.5** focuses on **frame-generation smoothness and real-scanout pacing**, a unified **in-swapchain D3D12 subtitle & full-HUD compositor (recorded and pushed to Virtual Camera with zero frame-generation interference)**, **VFG Performance Edition border/ghosting optimization**, rewritten **pre-FG HUD Lock & Subtitle Hold**, and **automatic overwrite-residue & private cache cleanup**.

---

## 下载与升级 / Download & upgrade

> **自 2.2.5 起仅提供绿色便携压缩包，不再提供 `.exe` 安装器。** 便携包分为 **标准版（不含电台字幕库，海外及无需中文电台库用户首选，也是软件内置在线更新器默认通道）** 与 **电台字幕完整四库版（按需下载，根目录预装电台/播客、音乐歌词、NPC、警频全四库）**。

| 显卡 / GPU | 版本 / Variant | 下载文件 / Assets |
| --- | --- | --- |
| **NVIDIA** | **标准版 / Standard**（不含电台字幕，保留入口） | `Veyra-2.2.5-NVIDIA-win64-portable.zip`（764 MiB） |
| **AMD** | **标准版 / Standard**（不含电台字幕，保留入口） | `Veyra-2.2.5-AMD-win64-portable.zip`（942 MiB） |
| **NVIDIA** | **电台字幕完整四库版 / Full 4-Ch RadioSub**（按需下载） | `Veyra-2.2.5-NVIDIA-win64-portable-RadioSub.zip.001` + `.zip.002`（共 2.94 GiB） |
| **AMD** | **电台字幕完整四库版 / Full 4-Ch RadioSub**（按需下载） | `Veyra-2.2.5-AMD-win64-portable-RadioSub.zip.001` + `.zip.002`（共 3.12 GiB） |

- **在线更新 / In-app portable update**：2.2.2 / 2.2.3 / 2.2.4 正式便携版可在「设置 → 关于 → 检查更新」直接校验 `Veyra-portable-update-v1.json` 的 Ed25519 签名并升级至 **2.2.5 标准版**（不携带中文电台库，海外用户同样流畅更新）；**已有的根目录 `GameSub/` 字幕库会在升级中完整保留**（从 2.2.4 升级后如原库被归入 `rollback/GameSub/`，首次启动 2.2.5 会自动迁回根目录）。
- **电台字幕完整四库版解压说明**（因完整四库单包约 3.0–3.2 GiB，超过 GitHub Release 单文件 2 GiB 限制，采用无损原始双分卷）：
  1. 同时下载对应显卡的 `.zip.001` 与 `.zip.002` 到同一文件夹；
  2. 使用 **7-Zip / Bandizip / WinRAR / NanaZip** 直接右键解压 `.zip.001` 即可自动合并解压（若仅使用 Windows 自带解压，可在命令行运行 `copy /b Veyra-2.2.5-NVIDIA-win64-portable-RadioSub.zip.001+Veyra-2.2.5-NVIDIA-win64-portable-RadioSub.zip.002 Veyra-2.2.5-NVIDIA-win64-portable-RadioSub.zip` 合并为标准 `.zip` 后解压，AMD 同理）；
  3. 首次运行根目录 `Veyra.exe` 将自动展开四通道字幕与警频索引（约 25–30 秒，建议所在分区预留至少 **12 GB** 可用空间）。
- **校验与源码 / Checksums & Source**：请核对同页 `SHA256SUMS.txt`（含标准包、各分卷与合并后 ZIP 哈希）；[对应开源源码 / Corresponding source](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.5-sources)。

---

## 本版重点更新（中文）

### 1. 补帧流畅度大优化 & 官方推荐配置（标准版 PS5 · GTA 6）

> [!TIP]
> **官方推荐配置（标准版 PS5 游玩 GTA 6 / 30 帧主机游戏）**
> - **去重设置**：标准版 PS5 运行 GTA 6 存在掉帧情况——**采集卡采集 60 帧输出的用户，强烈建议选择「60→30（智能兼容）」去除重复帧**；**直接采集 30 帧的用户，选择「自动去除」**。
> - **「补帧丝滑」功能（自由取舍）**：在开启 2× VFG 补帧时可同步开启 **「补帧丝滑」**（专业模式 / 节点视图均提供开关，并自动与「60→30（智能兼容）」联动）。当检测到 PS5 掉帧或产生 50 ms 拉长帧对时，引擎会**自动多补一帧（动态升档 3× 补位）**来抵消卡顿，获得极其丝滑连贯的观感。
> - **延迟权衡说明**：开启「补帧丝滑」会需要额外增加一点点显示延迟（实测约 +12–17 ms）；如果对操作延迟更敏感、**不开启「补帧丝滑」**，2.2.5 全新打磨的固定刷新与 G-SYNC 送显节奏本身也已足够顺滑出色，玩家可按手感自由取舍。

- **「补帧丝滑（`fgSmooth`）」动态 2×→3× 卡顿补位**：仅在实时采集 2× VFG 时按需介入，预分配 3× 输出槽位，遇到 50 ms 卡顿长对自动平滑补位且不触发调度降档。RTX 5070 4K HDR 实测：50 ms 周期性掉帧片在固定 60 Hz 与 120 Hz 下，真实上屏 1% Low 从 `30.0 / 40.0 fps` 直接拉满至 **`60.0 fps`**（30/30 全补位、0 漏显）。
- **固定刷新与 G-SYNC 深度节奏修复（对比 2.1.9 / 2.2.1 / 2.2.4）**：
  - 修复固定 120 Hz `59.94` 拍频偏置、新增 HAGS CUDA 时间片送显守护（`CudaSliceGuard`），固定 120 Hz 实卡对照 2.2.1：16.67 ms 节拍达标率从 `85.72%` 提升至 **`99.66%`**（3 刷停留 `1,448 → 96`、漏显原帧 `1 → 0`）；固定 60 Hz 实测对比 2.2.1 漏显原帧 **`45 → 0`**；G-SYNC 实卡街区实测对比 2.1.9，最长实显间隔由 `35.75 ms`（23 次 >25 ms）压至 **`24.56 ms`（0 次 >25 ms）**，默认配置相对基线零延迟回退（`+0.02–+0.87 ms`）。
  - **实时切效后台无感切换**：切换超分、NR、VFG、1:1 去模糊时改为后台构建图并原子切换，最长画面停顿由 `547–1,681 ms` 压缩至 **`40–77 ms`**（**9–22× 提速**）。
  - **G-SYNC / VRR 上屏帧率统计修复 & NR 3:2 着色器加速**：VRR 下按实际观察到的显示 ID 统计帧率，彻底消除旧公式将正常 60 fps 误报为 34–57 fps 的假掉帧；4K→1440p NR 准备着色器实测从 `1.066 ms` 提速至 **`0.363 ms`**（逐位一致）。

![2.2.4 & 2.1.9 vs 2.2.5 固定 60/120 Hz 真实上屏间隔对比](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.2.5/docs/images/2.2.5/vfg-cadence-219-224-vs-225.png)

![2.1.9 vs 2.2.5 G-SYNC 实机每秒最长 DXGI 显示间隔对比](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.2.5/docs/images/2.2.5/vfg-gsync-219-vs-225.png)

![2.2.1 vs 2.2.5 真实上屏对比、补帧丝滑 50ms 掉帧实测与实时切效停顿对比](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.2.5/docs/images/2.2.5/vfg-221-fgsmooth-benchmark.png)

---

### 2. 字幕与全 HUD 合入 D3D12 管线 · 录制 / 回放 / 虚拟摄像机全支持 · 致谢上游

- **全新 D3D12 交换链内字幕与 HUD 合成管线**：经典字幕（SRT/ASS/PGS）、实时翻译以及电台字幕、音乐歌词、路人 NPC 对话、警频情报 HUD 全部合入 D3D12 交换链内直接合成（支持 SDR、scRGB 与 HDR10 PQ 203-nit 线性混合），彻底移除传统独立透明置顶窗口，全屏下默认保持独立翻转 / G-SYNC 节拍不受干扰。
- **严格后置叠加，零干扰补帧**：所有字幕与 HUD 均在 NR、超分、光流与补帧 **全部运算完成之后** 叠加上屏与输出，**不会参与任何光流/补帧运算，也不会被补帧拉扯变形**。
- **视频录制、即时回放与虚拟摄像机全支持（默认开启）**：升级 `RecordHudNv12` 与 `VirtualCameraNv12` 为统一双层后置合成——**只要你在屏幕上看到的普通字幕、实时翻译、电台字幕、音乐歌词、NPC 对话与警频 HUD，录制 MP4、保存即时回放以及通过虚拟摄像机推流到 OBS 等软件时都会完整出现**（需要纯净画面时可在「设置」中随时关闭）。
- **同步上游 `dev-26.12.7` 与完整四库（按需下载）**：同步上游最新四通道识别与歌词邻句缩比/长句续行/短音频空档连续性优化，随完整四库包预装原生 C++ 加速库与全套四库，并支持 2.2.5 独立插件更新检查。
- **特别致谢 / Special Thanks**：衷心感谢上游开源项目 [**`liusihang/Veyra-LocalizationPlus`**](https://github.com/liusihang/Veyra-LocalizationPlus)（作者 **Richard Lew / `@liusihang`** 及贡献者 **`@zeke-chin`**）提供并持续维护电台/播客、音乐歌词、路人 NPC、警频情报全四通道字幕数据库（[`localizationplus-db-2026.12.7`](https://github.com/liusihang/Veyra-LocalizationPlus/releases/tag/localizationplus-db-2026.12.7)）、原生识别加速组件与融合 HUD 排版改进！

---

### 3. VFG 性能优化版拖影与画面边缘白边优化

- **高速移动拖影与边缘质量优于原版 VFG**：移除 2.2.4 在 `VfgAmdFinalMerge.hlsl`（高档）与 `VfgAmdMedFinalWarp.hlsl`（中档）引入的整帧外缘降权与包络限幅，改为采样点内缩护边（中档辅以色差过滤）。
- **大幅消除高速前进画面白边闪动与边缘撕裂**：RTX 5070 三段 4K HDR 实录真值验证，高速移动前进镜头下底部白边闪动幅度在高 2× 由 `+21.8` 降至 **`+7.4`**（原版 `+6.8`）、中 2× 由 `+9.3` 降至 **`+3.0`**（降幅 **59–67%**），高运动场景多组边缘与整体误差、运动重影候选率（`0.562%` vs 2.1.9 `2.235%` / 原版 CUDA `0.571%`）达到甚至优于原版 VFG，高速移动下不会产生大量拖影或边缘撕裂。
- **更低耗时、功耗与显存占用**：在画质更稳的前提下，DirectML+HLSL 性能版继续保持 600 s 实测 VFG 批次耗时 **−14.3%**（`14.29 ms` vs CUDA `16.67 ms`）、整卡功耗低约 **8 W**、显存节省约 **225 MiB** 的优势。

![2.1.9 / 2.2.3 / 2.2.4 原生 CUDA vs VFG 性能优化版 600 秒 GPU 耗时对比](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.2.5/docs/images/2.2.5/vfg-gpu-timing-219-223-224-dml.png)

![Claude VFG 性能优化版高 2× 4K HDR 画面底部白边与 ×6 亮度差异热力图对比](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.2.5/docs/images/2.2.5/vfg-border-high-x2-crop.jpg)

![Claude VFG 性能优化版高 2× 底部 128 行亮度逐帧闪动曲线对比](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.2.5/docs/images/2.2.5/vfg-border-high-x2-series.png)

---

### 4. 实时 HUD 锁定 & 游戏字幕防拖影彻底重构

- **游戏字幕防拖影重构（`SubtitleHold`）**：扩展四行堆叠字幕保护区并引入首帧即时检测、回溯补罩与端点干脆切换，彻底解决此前开启字幕防拖影后字幕像 **「从底部钻进来」** 的弹出拖影与叠字乱码（GTA 6 5 组典型多行滚动/弹出/消失切换残影由 `48.1%–98.6%` 骤降至 **`0.0%–0.8%`**）；同步加入相对背景静止门控与局部笔画刚性拒判，解决 3D 世界交互提示或场景贴纸拖入字幕保护区时画面裂开的问题（4K HDR10 误遮罩帧 **`76 → 10`**）。
- **实时 HUD 锁定补帧前擦除重构（`HudLock`）**：将 HUD 检测与 8 方向预填充擦除前移至补帧采样之前，新增实心按键/粗笔画内部闭合与半透明分割线回归合成，并修复动态 HUD 地图拖动撕裂与 `findRail` 误截。RTX 5070 4K HDR10 实测（三开关全开）：右下角 HUD 抖动 `jit(>10)` 由关闭 `3.36%` / 旧版 `1.58%` 降至 **`0.38%`**，半透明分割线异常 `sepJit(>14)` 由 `58.81%` / 旧版 `34.92%` 降至 **`7.55%`**，全屏缩放平移地图 **446 帧 0 撕裂**。

![4K HDR 动态 HUD 地图拖动撕裂修复前后对比（VFG 性能优化版高 2×）](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.2.5/docs/images/2.2.5/vfg-map-dynamic-hud-fix.jpg)

![2.2.5 实时 HUD 锁定与 GTA 6 游戏字幕防拖影重构实测对比](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.2.5/docs/images/2.2.5/hud-and-subtitle-hold-225.png)

---

### 5. 覆盖安装自动清理与私有脏缓存维护

- **覆盖安装残留自动清理**：`Veyra.exe` 启动前依据 `app/package-manifest.json` 严格白名单清理旧版覆盖解压遗留在 `app/` 内的过期 `d3dcompiler_47.dll`、跨厂商运行时、旧着色器/QML 及旧布局 `versions/*` 目录，防止覆盖安装后出现异常占用暴增或加载错库；完整保护 `runtime_local/`、`logs/`、`GameSub/`、`rollback/` 不受影响，并自动将 2.2.4 升级残留于 `rollback/GameSub/` 的字幕库迁回根目录。
- **跨版本私有脏缓存自动清理**：版本或清单变化后的首次启动自动清理私有 `runtime_local/cache/ngx/` 与 `GameSub` Python/Numba 缓存（`__pycache__`），并将 `GameSub/ui/` 纳入 QML 磁盘缓存校验哈希；**绝不触碰系统或显卡驱动全局着色器缓存（`DXCache` / `ComputeCache`）**，避免破坏其他程序缓存或引发冷编译卡顿。

---

### 6. 其他全部更新（HDR / 硬件 / 字幕 / 外设 / 界面）

- **内置字幕时间轴对齐与偏移修复**：修复含非零 `start_time` 封包容器的内封 SRT/ASS/PGS 字幕时间轴错位、修正正负偏移方向并实现音画自动对齐幂等。
- **Issue #570 双修复**：8-bit 运营商 IPTV HLG 自动识别升级为三档（`关闭 / 打开 / 扩展`），支持 8-bit `YUV420P`/`NV12` BT.2020 NCL 未声明码流并修正首帧硬解回写；同时修复顶栏输入格式胶囊在非整数字符宽下将 `2160p25 · SDR` 误截为 `2160p25 · S...` 的问题。
- **Dolby Vision & HDR 增强**：新增 Dolby Vision Profile 7 EL 上采样（ETSI Annex B）、HDR 内容峰值检测与 CB1 全图保护（#549）、NVIDIA NR HDR 高光保护可选开关。
- **硬件与稳定性修复**：支持 RTX 40 2× DLSS-G 性能模式（310.9.16 运行时，可选开关 + 稳健回退）、RTX 3050 Ampere VFG 兼容（#557）、集成 AMD NR 原生 D3D12 Worker (m11, #366)、修复 DLAA `hasBaseFlow_`（#568）、`NrTemporalReduce` 回退（#521）及忙 GPU 队列释放 UAF（#169）。
- **主机串流、音频与交互体验**：
  - PS5 局域网休眠唤醒、触摸板自定义映射（#527）、陀螺仪摇杆瞄准（#516）、`display_sink` 空指针崩溃修复（#558/#576）与 Error 2002 诊断（#269）；
  - Xbox 串流恢复 V1 默认传输并修复 V2 卡顿（#552/#560）；
  - DirectShow 采集自动优选最宽声道音频引脚（#540）、隔离驱动 SEH 崩溃并延迟环绕声探测（#522/#555）、修复 WASAPI `EndpointNotifier` UAF（#321）；
  - 新增可自定义增强快捷键（预设循环、补帧倍率循环、NR/SR/FG/对比开关及系统热键护卫）、节点视图平移模式（#506/#528）、窗口遮挡/焦点恢复（#512/#520）、本地 IPC 播放结束状态与播放列表指令、GPL-3.0 第 7 条 SDK 链接许可声明（#98）及 **10 语全量词表（4,947 条 0 缺译）**。

---

## Highlights (English)

- **Frame-Generation Smoothness & Recommended PS5 GTA 6 Setup**:
  - **Recommended console setup**: On base PS5 (e.g., GTA 6 where frame drops occur), users capturing at **60 fps** should select **`60→30 (Smart Compat)`** deduplication, while users capturing directly at **30 fps** should select **`Auto Dedup`**. Optionally enable **`FG Smooth` (`fgSmooth`)** so Veyra dynamically inserts an extra interpolated frame (2×→3× promotion) whenever a 50 ms PS5 stutter occurs (lifting real-scanout 1% Low from 30 → 60 fps on 50 ms drop clips). Enabling `FG Smooth` adds a slight latency trade-off (~12–17 ms); even with `FG Smooth` off, 2.2.5's fixed-refresh & G-SYNC pacing upgrades already deliver major fluidity gains—choose freely based on latency preference.
  - **Real-scanout & effect-switch benchmarks**: vs 2.2.1 on RTX 5070 4K HDR live PS5 capture, Fixed 120 Hz ±1 ms cadence purity rose from `85.72% → 99.66%` (`0` dropped submits), Fixed 60 Hz missing originals fell `45 → 0`, G-SYNC P99 fell `27.98 → 21.20 ms` (vs 2.1.9: `23 → 0` spikes >25 ms), and live effect-switching stalls dropped 9–22× (`547–1,681 ms → 40–77 ms`).
- **In-Swapchain D3D12 Subtitles & Full HUD for Display, Recording, Replay & Virtual Camera**:
  - Classic subtitles (SRT/ASS/PGS), live translation, and all GameSub HUDs (Radio, Music lyrics, NPC dialogue, Police HUD) now composite strictly **after** NR/SR/Optical Flow/FG inside D3D12 (zero FG interference, fullscreen independent flip / G-SYNC preserved by default).
  - **Manual MP4 recording, Instant Replay, and Virtual Camera** all include both subtitle & HUD layers by default (toggleable in Settings).
  - **Standard portable ZIPs** ship with zero Chinese subtitle databases (used by the built-in updater so international users stay lightweight); **Full 4-Channel RadioSub portable packages** (split `.zip.001`/`.zip.002` to stay under GitHub's 2 GiB asset limit) bundle all four 2026.12.7 databases at portable root `GameSub/`, preserved across future in-app updates.
  - **Special Thanks**: Deep appreciation to [**`liusihang/Veyra-LocalizationPlus`**](https://github.com/liusihang/Veyra-LocalizationPlus) (**Richard Lew / `@liusihang`** and contributor **`@zeke-chin`**) for the 4-channel localization databases ([`localizationplus-db-2026.12.7`](https://github.com/liusihang/Veyra-LocalizationPlus/releases/tag/localizationplus-db-2026.12.7)), native recognition acceleration, and HUD layout updates.
- **VFG Performance Edition Ghosting & Border Halo Fix**:
  - Removed 2.2.4 outer down-weighting & envelope clamping in `VfgAmdFinalMerge.hlsl` / `VfgAmdMedFinalWarp.hlsl`, cutting forward-motion bottom/side white-edge flicker by 59–67% (`+21.8 → +7.4` High 2×, `+9.3 → +3.0` Med 2×), matching or beating stock CUDA VFG on high-speed motion/ghosting (`0.562%` vs 2.1.9 `2.235%`) while keeping DirectML's 14.3% faster batch time and lower power/VRAM.
- **Rewritten Pre-FG `HudLock` & `SubtitleHold`**:
  - `SubtitleHold` eliminates bottom "pop-in / creep-up" subtitle ghosting (`48.1%–98.6% → 0.0%–0.8%` across 5 GTA 6 transitions) and moving world-UI/sticker tearing (`76 → 10` frames on 4K HDR10).
  - `HudLock` moves detection & inpainting before FG with button/divider protection (HUD jitter `3.36%/1.58% → 0.38%`, translucent divider `58.81%/34.92% → 7.55%`, `0` tearing across 446 4K panning-map frames).
- **Automatic Overwrite-Residue & Private Cache Cleanup + Full PR/P0 Rollup**:
  - Manifest-whitelisted launcher cleanup removes stale overwrite DLLs/shaders/legacy `versions/*`, rescues `rollback/GameSub/`, and clears private `cache/ngx` + `GameSub/__pycache__` on version change without touching system/driver global shader caches.
  - Also includes embedded subtitle timeline/offset fixes, #570 (8-bit IPTV HLG Extended mode & format-pill truncation fix), Dolby Vision P7 EL upsampling, HDR content peak (#549), RTX 40 2× DLSS-G perf mode, RTX 3050 VFG (#557), AMD NR native D3D12 worker (#366), customizable enhancement hotkeys, Node pan mode, PS5 wake/touchpad/gyro & Xbox V1 fixes, DirectShow/WASAPI audio hardening, and 10-language i18n (`4,947` strings, 0 missing).

---

## 验证与已知边界 / Verification & Known Limits

- **中文**：全特性 2.2.5 Release 构建 0 错误；实机（RTX 5070 + AMD Radeon 核显）回归全绿：`ctest -R veyra_live_timing` 1/1、`veyra_portable_cleanup_tests` 33/0、`veyra_qml_cache_tests` PASS、`veyra_record_overlay_gpu_tests` 43/0（SDR + HDR10 双层合成 0 D3D12 错误）、`veyra_gpu_overlay_tests` 109/0、`veyra_virtualcam_gpu_tests` 596/0、`veyra_hud_lock_gpu_tests` 0 失败、`veyra_repair_fg_tests` 全过、`veyra_vfg_amd_dml_tests`（高档 105/0、中档 107/0）、`veyra_vfg_settings_tests` 711/0、`veyra_record_multipass_pref_tests` 68/0、`veyra_enhancement_hotkey_tests` 90/0、`veyra_subtitle_text_tests --timeline` 13/0、`veyra_qml_quick_tests` 393/0/1、`veyra_ui_i18n_tests` 4,947 条 0 失败；标准版（覆盖残留清理 + 私有缓存清理 + `rollback/GameSub` 迁移）与完整四库版（首启自动展开四库 + 真实 `--gamesub-self-test` 全四通道拉起）均通过实包解压冒烟验证，`Veyra-portable-update-v1.json` 已通过独立 Ed25519 验签。**已知边界**：AMD 独显（RX 7000/9000）实机长跑及真实游戏内实播录像/OBS 虚拟摄像机肉眼核对由社区实机持续验证；窗口模式下高负载 DWM 系统合成偶发顶帧的既有平台限制不变（全屏独立翻转无此问题）。
- **English**: Full 2.2.5 Release build with 0 errors; RTX 5070 + AMD iGPU regression suites all green (`veyra_live_timing`, `veyra_portable_cleanup_tests` 33/0, `veyra_record_overlay_gpu_tests` 43/0 with 0 D3D12 errors, `veyra_gpu_overlay_tests` 109/0, `veyra_virtualcam_gpu_tests` 596/0, `veyra_hud_lock_gpu_tests`, `veyra_repair_fg_tests`, `veyra_vfg_amd_dml_tests` High 105/0 & Med 107/0, `veyra_qml_quick_tests` 393/0/1, 4,947-string 10-language i18n); extracted end-to-end smoke tests passed on both Standard (overwrite cleanup + private cache purge + rollback rescue) and Full 4-Channel RadioSub (auto-expand + 4-channel worker self-test), and `Veyra-portable-update-v1.json` passed independent Ed25519 signature verification. **Known limits**: Discrete AMD RX 7000/9000 live endurance and in-game live OBS/recording visual checks continue with community feedback; windowed-mode DWM composition frame drops under heavy GPU load remain a Windows platform limit (fullscreen independent flip is unaffected).
- [对应源码与校验 / Corresponding sources and checksums](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.5-sources)

---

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
  <img src="https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.5/Veyra-QQ-group-2.png" alt="Veyra DLSS5 2 群（QQ 1135616840）" width="220">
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
