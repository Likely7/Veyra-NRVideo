# Veyra 2.2.7

**已有 2.2.5 / 2.2.6 字幕版的用户无需重新下载字幕库。** 推荐在原版「设置 → 关于」检查更新，按提示更新并重启。新版标准包会在启动时自动兼容原版 `GameSub` 更新脚本并保留四路字幕库；没有字幕库的标准版用户无需操作。

手动升级时，请将同显卡的标准便携 ZIP 解压到新目录，退出旧版后将整个 `GameSub` 文件夹复制到新 `Veyra.exe` 旁边再启动，不要直接覆盖旧目录。已安装完整 2.2.7 字幕版或自定义更新脚本的用户，现有脚本会保留。

## 在线视频 / 直播链接直连增强

- 支持直接粘贴 **哔哩哔哩（Bilibili）**、**YouTube**、**Twitch** 视频与直播链接，通过内建 D3D12 管线直接播放、超分、降噪与 AI 补帧。
- 支持一键切换清晰度 / HDR 画质、补帧后叠画弹幕 / 实时聊天（不干扰补帧光流），并针对 YouTube 4K HDR 等受限流加入多路 403 回退、并行音轨打开与加载提速、一键重试与清晰错误反馈。
- 扩展在线解析器与工具链管理，按需自动下载并隔离校验所需运行时，不污染便携目录。

## 全屏录制、显示兼容与 G-SYNC 修复

- **修复全屏录制中切换到窗口时录像中断 / 切段的问题**：
  - 录制期间保持「全屏自动开启 Windows HDR」与「超分目标跟随显示器」当前状态，避免切窗触发 HDR↔SDR 或分辨率切换导致录制被切断，录制结束后自动恢复。
  - 修复录制分片切换时将后台 MP4 索引线程误计为编码器积压、NVENC 会话交接竞争导致录制中止，以及保存提示误报下一段文件名的问题。
- **修复 #707 G-SYNC / VRR 鼠标移动反复黑屏循环**：
  - 移除自动写入强制固定刷新（`FIXED_REFRESH`）驱动覆盖并清理旧测试版残留；NVIDIA 电源策略新增「自动 / 始终开启 / 关闭」三档分区策略（支持重启一键生效提示）。
  - 为普通窗口浮层区域切换加入 300 ms 迟滞防抖，消除鼠标滑过播放条或顶部胶囊触发的反复黑屏，同时保留全屏独立翻转零抖动节奏。
- 录制浮窗支持自由拖动并跨会话记住位置，可在设置中随时隐藏或显示。

## 补帧调度、采集卡与稳定性修复

- **#628**：Media Foundation 编码器事件轮询与 DXGI 帧回收改用高精度可等待定时器，降低空转功耗与唤醒抖动。
- **#694**：USB 采集卡音频同步时钟修正斜坡扩展至 +8000 ppm，改善慢速 USB 采集时钟下的长时间音画漂移。
- **#696 / AMD VFG**：修复 `refreshInputRegion` 变化时缓存端点特征未失效导致的异常，保持 NVIDIA 原生 CUDA VFG 与 AMD DirectML VFG 严格隔离。
- **#595**：便携自动更新目录权限自愈，修复受保护 DACL 导致的安装或字体/组件加载异常，且在非继承自定义目录中安全保护原权限。
- 整合社区多项稳定性与界面修复（含 PS5 串流统计补丁、全屏性能面板、波兰语 11 语完整本地化等）。

## 字幕与安装包说明

- 字幕完整包（RadioSub）内置电台与播客、歌词、NPC 对话、警频四库，字幕更新器同步支持 `2.2.7` 宿主。
- 按显卡选择 **NVIDIA** 或 **AMD** 版本：标准版提供 Windows 安装向导（`setup.exe`）与免安装便携 ZIP；字幕版提供 1800 MiB 分卷压缩包（`.zip.001` + `.zip.002`），请放在同一目录并用 7-Zip 从 `.zip.001` 解压到新目录后运行根目录 `Veyra.exe`。

## English summary

Upgrading from 2.2.5 or 2.2.6 RadioSub? Use Settings → About to update and restart; the 2.2.7 standard build automatically migrates stock `GameSub` updaters on launch while keeping all four subtitle databases intact.

- **Direct-URL enhancement**: Paste **Bilibili**, **YouTube**, or **Twitch** video/live URLs directly into Veyra for in-pipeline SR, NR, and AI frame generation, with post-FG danmaku/live chat, quality/HDR switching, faster startup, YouTube 403 multi-source fallback, and one-click retry.
- **Fullscreen-to-windowed recording continuity**: Holds managed Auto Windows HDR and display-following SR target steady while recording is active (restoring cleanly after stop), and hardens `LiveRecorder` rollover against indexer backlog false-stops, NVENC session handoff contention, and stale save-toast paths/notes.
- **G-SYNC / VRR black-screen fix (#707)**: Removes forced fixed-refresh driver overrides, adds Auto / Always / Off NVIDIA power profile policy, and debounces windowed `SetWindowRgn` cover transitions (300 ms) while preserving fullscreen Independent Flip pacing.
- **Pacing, capture & reliability**: High-resolution waitable timers for MFT/DXGI retirement (#628), extended +8000 ppm USB capture audio clock drift ramp (#694), AMD VFG input-region cache invalidation (#696), portable update ACL self-healing (#595), and full 11-language localization (including Polish).

Choose the NVIDIA or AMD edition matching your GPU. Standard builds offer a Setup EXE and a portable ZIP; RadioSub portable builds are split into `.zip.001`/`.zip.002` parts (extract from `.zip.001` with 7-Zip into a fresh folder and run `Veyra.exe`).
