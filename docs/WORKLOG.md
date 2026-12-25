# 当前工作日志

## 2026-12-23　Veyra 2.2.7 安全修复、安全 PR 整合与波兰语本地化（分支 1）

- 隔离分支 `v2.2.7/safe-fixes-20261223`（基于 `370bce11`，工作树 `worktrees/v227-safe-fixes-20261223`，构建 `build/v227-safe-fixes-20261223`，Chiaki 暂存 `tmp/v227-safe-fixes-20261223/chiaki-stage`），未合并 `main`、未推送、未发版；严格不触碰补帧调度、`DisplayLockedPacing`、`PresentSink`、`FgRecoveryBudget`、`CaptureAudioDsp` 及 VFG 核心着色器。
- **Batch A（已核验安全 PR）**：合入 `#701`（`VfgAmdDmlBackend::copyOutput` 桩函数第 5 参数）、`#674`（Windows CI 打包 `libcrypto-*-x64.dll`）、`#611`（`numba>=0.60,<1`）与 `#614` 仅最后 2 个 CI 修复提交（`f2a45205` 测试资源关闭 + `987cdd4a` 仅 `extract.py` UTF-8 4 行）、`#617`（`Main.qml` 顶栏偏移 / `DialogHost.anyModalOpen` / `VSubGroup` 淡出）、`#639`（极简模式移除 `- 16`/`- 8` 残余高度上限）、`#644`（Xbox ICE 封装 + 单测）、`#712`（`extract.py` 扫描 UI 头文件 + `Preferences.cpp` `tr()` + `UiLanguage.cpp` 括号后缀切分）、`#713`（PS5/Xbox 后台手柄开关）、`#714`（Chiaki 补丁 `0014` 互斥锁/16 位回绕/超收钳制 + C 单测，已通过 `verify-chiaki-stage.py`）、`#652`（`CineBar` 实时补帧/超分快捷控制 + `FullscreenTimingPanel` 保留真实上屏 `scanoutFps`/`scanoutLowFps` 并修复 180 px 德语窄面板按钮溢出）、`#719`（1080i H.264 场序解析 + `FFmpegVideoDecoder` `>=` + 补齐 `seek`/`reopenDecoder`/`fallbackToSoftware` 字段解析与关键帧状态复位）、`#595`（便携更新改用 Win32 `StagingDir` 保留继承 ACL，并在 `restoreInheritedDacl`/`repairProtectedDaclIfNeeded` 校验父目录存在可继承 SYSTEM 读 ACE，避免误清非继承目录 DACL）。
- **Batch B（源码核实 P0/P1 与体验改进）**：`#695/#721/#725`（`CaptureProbe` 独立线程 COM 接受 `RPC_E_CHANGED_MODE`，改用 `--out <tempFile>` 替代 stdout 管道并记录 `exit`/`probeStage`）、`#707`（`NvidiaPowerProfile` 与 `NvidiaVrrProfile` 协同处理 `VRR_APP_OVERRIDE=FIXED_REFRESH` 避免破坏 165 Hz 窗口 G-SYNC/VRR 并自动修复 2.2.6 残留配置）、`#637`（非 RTX 显卡 `videoSrQuality` 自动迁移至可用 NIS/FSR，修复 `Chain.cpp` `"sr"` 能力判断与 `AutoTuneDialog.qml`）、`#708`（`GameSubController` 先排空 stdout 并扣除 UI 卡顿间隙，超时执行有界自动重启）、`#571`（`ProStatusLight` 深色 `ToolTip.background`）、`#569`（`PlaylistWindow` 非置顶释放 `transientParent` 允许退到主窗口后方，置顶保持 `WS_EX_TOPMOST`）、`#720`（网络/IPTV 地址经 `ProtectedNetworkAddress` DPAPI 加密记入 `lastSource` 并支持启动自动恢复）、`#704`（GPU 超时自动重连采集卡前暂时关闭补帧并提示）、`#716`（全屏录制计时浮窗开关与拖动位置持久化）、`#602`（`hdrOverlayNits` 100–500 默认 203 nits 贯通 `OverlayComposite.hlsl` 与 `RgbToNv12.hlsl`/`RecordHudNv12.dxil`）、`#548`（`ProPage` 指标区高度与显隐加滞回防抖）、`#666`（集成波兰语 `pl` 并补齐全部 11 语 5,009 条词表，`extract.py --check` 0 缺译 0 占位符冲突）。
- **实测验证（RTX 5070，Release 构建 0 错误）**：`veyra_qml_ui`/`veyra_portable_launcher`/`veyra_update_worker` 及 4 个重编着色器与全部 18 个测试目标构建通过；`veyra_ui_i18n_tests`（0 失败含波兰语）、`veyra_nvidia_power_profile_tests`（41/41）、`veyra_vrr_profile_tests`（62/62）、`veyra_portable_cleanup_tests`（63/63）、`veyra_capture_query_bridge_tests`（含 40 KB 噪声 stdout + 800 格式）、`veyra_gamesub_host_tests`、`veyra_effect_availability_tests`（116/116）、`veyra_enhancement_hotkey_tests`（111/111，4 skip）、`veyra_packet_stats_tests`、`veyra_xbox_tests`（220/220）、`veyra_playlist_tests`（1680 断言）、`veyra_m3u_playlist_tests`（35/35）、`veyra_gpu_overlay_tests`（109/109）、`veyra_record_overlay_gpu_tests`（43/43，0 D3D12 错误）、`veyra_network_interlace_tests --field-order`、`veyra_playlist_window_tests`（82/82）、`veyra_qml_quick_tests`（offscreen software + Windows 字体：581 passed, 0 failed, 1 skipped）、`ctest -R veyra_live_timing`（1/1）、`scripts/gamesub/tests`（Python 3.12 + `requirements.txt`：423 OK, 20 skipped）全部退出码 0。未测：真机 165 Hz G-SYNC 屏幕实时观感、非 RTX 物理独显、实机 Xbox/PS5 联机串流。
- **独立代码审查后续修复（4 P1 + 4 P2）**：`#595` 移除 `repairProtectedDaclIfNeeded()` 对 `SE_DACL_PROTECTED` 的提前返回以覆盖 v2.2.6 `stage\app` 移动后继承缺 SYSTEM 读权限场景并补 Case C 回归；`#569` 非置顶 `PlaylistWindow` 切换 `Qt.Window` 支持 Alt-Tab/任务栏、跟踪 `wasFocusedOverOwner` 使埋在主窗后方时首次切换先置前（浮条/快捷键激活时二次关闭仍生效）、随主窗最小化隐藏/恢复并在 `Playback::bringToFront()` 跳过 `playlistWindow`；`#602` `VideoPresenter::RetainedFrame` 补 `hdrOverlayNits` 并在 `present`/`prepareAhead`/`presentImpl` 参与脏检，暂停拖滑块即时重绘；`#707` `setVariableRefresh()` 移除 `primaryGpuVendor()==0x10de` 门槛适配 Optimus/核显混切、与 `NvidiaVrrProfile` 共用 `veyra::base::nvidiaDrsMutex()` 并加 `vrrDrsSyncGen` 单调代数实现快速切换 latest-wins；P2 补齐 `#720` `View.cpp` 按 `"url"` 查 `sourcePresets`（兼退回 `"network"`）、`#637` `Chain::addEffect("sr")` 自动回退可用超分、`#719` 有 SPS 且 `frame_mbs_only_flag==1` 的逐行 H.264 不因 `AV_FIELD_UNKNOWN` 降级 D3D11VA、`#548` `ProPage.qml` 在 `showMeters==false` 时仍向下更新 `stableExpandedMetersHeight`。复测全部 10 项测试套件 + `veyra_ui_i18n_tests` + `extract.py --check` 全部退出码 0（`portable_cleanup` 69/0、`playlist_window` 87/0、`qml_quick` 581/0/1、`gpu_overlay` 109/0、`record_overlay_gpu` 43/0、`nvidia_power_profile` 43/0、`vrr_profile` 62/0、`effect_availability` 116/0、`network_interlace --field-order`、`ctest -R veyra_live_timing` 1/1）。

## 2026-12-23　v2.2.7 分支 2：节奏/编码器定时器（#628）、采集音频漂移恢复（#694）与 #696/#724/#717 排查

- **分支与构建**：`v2.2.7/pacing-capture-sched-20261223`（基于 `370bce11`，未合并 main / 未 push），工作树 `worktrees/v227-sched-20261223`，构建 `build/v227-sched-20261223`（Release 804/804 目标 0 错误，154 个 `.dxil` 着色器）。基线对照为同源 v2.2.6 构建 `build/stability-next-20261213`（提交 `303ac42a`，代码与 `370bce11` 一致）。
- **代码提交（3 笔独立可二分提交）**：
  - `0ea11591`（PR #628）：`MfVideoEncoder::waitEvents`（0.25 ms）与 `PresentSink::configurePacing`（0.5 ms）改用 `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` 替代 1 ms 系统滴答休眠；`~MfVideoEncoder()` 经 `close()` 释放 `eventPollTimer_`，`DisplayLockedPacing`、`ScanoutMonitor` 与 `latchMs_` 未动。
  - `d2871faf`（PR #694）：`CaptureAudioDsp.h` `captureSafeCorrectionPpm` 针对慢时钟 USB 采集卡平滑爬坡至 +8000 ppm（步长 ≤1000 ppm/回调），补充波形与采集音频回归测试。
  - `3c6f96b9`（#696 实证修复）：复现并修复 2.2.5.9/2.2.6 新增的 **AMD Native DML High 专属缓存失效漏项**——`VfgAmdDmlBackend::refreshInputRegion()` 原地刷新字幕防拖影端点 `inputs[parity]` 时未清空 `highImgValid[parity]`、`highStemValid[parity]` 与 `backboneValid`，导致下一对仍用旧特征算光流。真机 AMD Radeon 核显 640×360 High 修复前复现 `refMAD=1.416/1.430`、质心幻影偏移 `+1.6 px`，修复后降至 `refMAD=0.000/0.002`、质心偏差 `0.0 px`（1080p High 亦为 `0.000`）。
- **基线 2.2.6 vs 分支 2 实测对照（RTX 5070 + AMD Radeon 核显）**：
  - 1080p High 540p 3X（`veyra_vfg_amd_dml_tests`，127/127 PASS）：NV-RGBA8 DML `16.71 → 16.69 ms`（PSNR `77.93 dB`、MAD `0.0008` 完全一致）；NV-RGB10A2 DML `16.61 → 16.70 ms`（PSNR `79.94/81.76 dB`、MAD `0.0011` 完全一致）；AMD 核显 RGBA8 `2222.3 → 2215.7 ms`。
  - 1080p Medium 540p 3X（125/125 PASS）：NV-RGBA8 DML `4.58 → 4.58 ms`（PSNR `69.65/69.70 dB` 一致）；NV-RGB10A2 DML `4.52 → 4.55 ms`（PSNR `72.42/72.76 dB` 一致）。
  - 其余回归全过：`ctest -R veyra_live_timing` 1/1（0.50 s）、`veyra_audio_waveform_tests` `--offline` 55/55 + `--endpoint` + `--endpoint-gap`、`veyra_capture_audio_tests` 9/9（含 120 s `--drift-slow`/`--drift-fast` 0 missing）、`veyra_vfg_gpu_tests` 2641/2641、`veyra_hud_lock_gpu_tests` 0 失败、`veyra_record_overlay_gpu_tests` 43/43、`veyra_repair_fg_tests border vfg` 6/6、`veyra_frame_pacing_repair_tests` PASS、`veyra_replay_buffer_tests` 51/51。
- **#696 / #724 / #717（含 #608）排查结论**：
  - `#696`：RTX 5070 `ort-dml-replay` 与 2.2.5 `FORCE_ORT=1` 逐位一致；仅在 AMD Native DML High + `SubtitleHold` 路径确认并修复 `refreshInputRegion` 缓存失效 bug（`3c6f96b9`），若报告者为 NVIDIA 或未开字幕防拖影则需补充硬件/配置日志。
  - `#724`（RTX 3070 1080p VFG 2X Medium 画面边缘扭曲）：非 `VfgAmdMedFinalWarp.hlsl` 新回归，属 VFG 边界遮挡 + `makeWarpUv` `kRimInset=3.0f` 固有限制（2.2.4 边缘包络曾引入白边闪烁并已在 `06942ad3` 移除），未加猜测性着色器补丁。
  - `#717` & `#608`（开录屏+补帧掉帧/不顺滑、4K120 CFR 停止）：源码确认 4 处根因——(1) `LiveRecorder::blocksPrepareAhead()` 录制期间全程禁用 `prepareAhead`，`DisplayLockedPacing` 失去预拷贝隔离；(2) `VideoPresenter::presentImpl` 在 `swapChain_->Present()` 前同步插入全分辨率 `RecordHudNv12`（默认开）与 2× 拷贝；(3) 默认 `fpsLimit=0` 全速录生成帧争抢 3D/VRAM/NVENC；(4) `LiveRecorder::encodeNvenc` 同步单帧串行 + `encodeCfr` `wait_for` 15.6 ms 量化触发 CFR 重复雪崩。因改动直接涉及 `VideoPresenter` 送显热路径，需真机 60/120 Hz 录屏+补帧实测与用户拍板，本分支不擅改。
- **未测边界**：未在真实 60/120 Hz 物理屏接实体采集卡实跑，未在 RTX 3080 Ti 上长跑 VFG+录屏。

## 2026-12-23　B站 / YouTube / Twitch 直连增强播放与后置弹幕

- 隔离分支 `feat/online-stream-direct-20261223`（基线 `370bce11`，工作树 `worktrees/feat-online-stream-20261223`，构建 `build/feat-online-stream-20261223`，脚本 `tmp/feat-online-stream-20261223`，日志 `logs/feat-online-stream-20261223`），未合 `main`、未推送、未触碰 `DisplayLockedPacing` / `PresentSink` 节奏数学及 VFG 核心着色器。仅提供直连实时增强播放，不含视频下载、DRM 绕过、Chrome/Edge ABE `v20` 绕过及社交信息流页面；浏览器扩展不含 `cookies` 权限。
- **Layer 1 播放底层与双 URL DASH 加固**：`FFmpegVideoDecoder.cpp` 将 D3D12VA 表面尺寸判定由 `==` 放宽为 `>=` 以保持 1080p→1088 VP9/AV1 零拷贝解码；`NetworkInput.h` 抽离 `networkHttpReconnectOptions` 复用于 `DemuxSession` 与 `AudioPipeline`；`WasapiAudioSink.cpp` 音频读循环放宽断网退避恢复至 30 s 并记录 HTTP 403/401/4xx 过期状态；`DemuxSession` / `EngineController` 接入 `StreamRefreshCallback`（含 `pb->error` 检查）实现签名 CDN 403 自动续期并无缝切换音视频新地址；`Playback.cpp` 严格清理非 DASH `audioPath`、历史记录与重播保留规范页面地址，解析字幕在 `refreshSubtitles()` 后加载。
- **Layer 2 多平台解析与管理**：新增 `OnlineStream` 与 `BilibiliStream`（B站 BV/av/ep/ss/b23/直播、YouTube watch/youtu.be/shorts/live、Twitch 直播/VOD/Clip 分类，拒绝非 HTTP(S) 与 `userInfo`，全量清洗 CRLF 头）。B站采用原生 C++/Qt 轻量实现（网页官方扫码登录 + 内置二维码编码器 + DPAPI `online-auth.v1.json` 加密持久化 + WBI 签名 + `fnval=4048` DASH 且优先 `upos` 节点 + 直播 playinfo + BCC→SRT 字幕 + Protobuf `seg.so` 弹幕 + 直播 TLS WebSocket zlib 弹幕）；YouTube / Twitch VOD 采用受管 `yt-dlp`（`--onedir`）+ `Deno`（`CREATE_NO_WINDOW` + `LocalWorkerJob` + `-- <url>`）；Twitch 直播采用受管 `Streamlink` 本地 HTTP 转发 + 只读 IRC 聊天。
- **Layer 3 后置 D3D12 弹幕/聊天层**：在 `GpuOverlay` / `GpuOverlayPass` / `VideoPresenter` 新增 `OverlayStack::danmakuChat`（Layer 2，`kLayerCount=3`，`kDescriptorsPerSlot=12`），`DanmakuOverlay` 采用单条弹幕文字纹理缓存与紧凑画布在 VFG 之后合成，支持开关、不透明度、显示区域与速度调节。
- **Layer 4 界面、浏览器扩展与 11 语翻译**：更新 `NetworkSourceDialog.qml`、`ProPage.qml`、`CineBar.qml`、`SettingsPage.qml`、`Main.qml`（自动平台识别、画质/HDR 切换、弹幕开关、B站扫码卡片、解析组件一键安装/更新与自定义路径、YouTube 可选匿名/Firefox/`cookies.txt`）；更新 `tools/chrome-extension/` MV3 扩展；`i18n/catalog.json` 补齐全部 156 条新增词条的 11 语翻译（共 5,144 条）。
- **验证结果（RTX 5070 本机）**：`build.cmd veyra_qml_ui veyra_online_stream_tests veyra_gpu_overlay_tests veyra_ui_i18n_tests veyra_qml_quick_tests veyra_playlist_window_tests` 全部 0 错误；`veyra_online_stream_tests` **15/15** 通过；`veyra_gpu_overlay_tests` **109/109** 通过；`veyra_ui_i18n_tests` **0 失败**（5,144 条 × 11 语）；`python -B scripts/i18n/extract.py --check` 退出码 **0**（0 缺译、0 占位符问题）；`ctest -R veyra_live_timing` **1/1** 通过；`veyra_qml_quick_tests` **412 通过 / 0 失败 / 2 跳过**（含 `tst_online_stream_ui.qml` 4/4）；`veyra_playlist_window_tests` 标准模式 **72 断言 0 警告**；`--online-e2e` 真实本地 HTTP + D3D12 端到端测试 **15/15 通过**（无 Referer 拒 403、分离 DASH 音视频呈帧 ≥10、BCC→SRT 字幕、Layer 2 后置弹幕发布、历史留存规范页地址、seek 触发 `/v1/` 403 续期切 `/v2/` 无缝续播）。未测项：真实公网 B站/YouTube/Twitch 站点、实体手机扫码、GitHub 实网下载解压组件及 AMD/Intel 独显。

## 2026-12-18　同步 2.2.6 中英文 README

- 从 `nrvideo/main` 的 `c1f37dad` 单独提交 `README.md`、`README_CN.md`、`README_EN.md`，补充 2.2.5 字幕库沿用、自动修复、软件内与手动升级、首批 2.2.6 用户的备用补丁和首次下载分卷说明。执行 `git diff --check`、检查 2.2.5 中英文按钮名、公开下载地址、补丁 SHA-256、原安全提示、教程与两张二维码。
- 经用户授权执行 `git -c push.followTags=false push nrvideo HEAD:refs/heads/main`，公开提交为 [d067f23f](https://github.com/Likely7/Veyra-NRVideo/commit/d067f23f807371b27a68a2bff0fe96a706853135)。`git ls-remote`、三份文件的 GitHub blob ID 和渲染后章节链接均核对通过。验收记录位于 `E:/项目/Veyra/reports/readme-gamesub-226-20261218` 下的 `checks.json` 和 `remote-rendered.json`。公开文档同步回本地 main，原有 4 个本地提交及本记录未推送。

## 2026-12-18　2.2.6 标准版自动兼容旧字幕库

- 修改前通过 `gh api` 将 2.2.6 应用和对应源码转回草稿，公开最新版设为 2.2.5。保留两个原标签和原发布目录。原始发布记录在 `E:/项目/Veyra/reports/gamesub-auto-226-20261218`，本轮临时脚本、日志、测试、解压验证分别在同名 `tmp`、`logs`、`tests`、`verify` 子目录。
- 普通启动在 GameSub 检查前，仅对 2.2.5 原版 CRLF 或 LF 脚本做精确匹配和原子替换。跳过更新探测、无字幕环境、独立插件版本、自改脚本和重解析点。发布物输出到 `releases/Veyra-2.2.6-standard-r2` 和 `releases/Veyra-2.2.6-sources-r2`。
- `build.cmd` 增量构建 2.2.6 Release，`checks226.py portable_cleanup gamesub_paths gamesub_host update_checker ui_i18n` 全部通过，覆盖 54 项启动与文件保护、8 项字幕路径、29 项更新检查和字幕策略、语言测试。详见本轮 `build.log`、`regression.out`、`update_checker.out`。
- `stage_r2.py` 从已发布的两个标准 ZIP 核对并复用运行组件，构建提交 `9b43cf1c`。除包清单外，仅改动主程序和内附更新说明。两套各 173 项着色器不变。执行 `pack226.py std`、`installer226.py`、`sign226.py` 和 `smoke226.py std:NVIDIA std:AMD`，两套安装器和便携版构建成功。安装器以临时便携目录为目标，均在预检阶段拒绝覆盖，未改变原机安装记录，未进行完整覆盖安装。见 `stage.out`、`pack.out` 与 `installer.out`。
- `upgrade_real.py`、`activate_real.py` 从两种显卡的 2.2.5 标准和字幕正式包开始，用原更新器准备、签名验证和启动探测，由隔离程序直接调用 2.2.5 启动器的 `activateStableSwap`，再从新版根目录启动。四组均保留回退版本及 LUT。两套字幕目录各 1,879 个文件中仅更新脚本发生变化，排除更新与 Python 缓存。二次启动没有重写，两次真实在线检查均返回 ok。普通版升级未创建字幕目录。见 `switch.out` 和本轮 `reports/upgrade-*.json`。
- `manual.py` 复现旧更新器不识别宿主，验证新目录后复制 GameSub、文件锁定后重试、插件版本记录和自改脚本保留。用 `smoke226.py worker:NVIDIA worker:AMD`、`npc226.py` 及 `fixture226.py` 核实四库加载、每套 128 个 NPC 索引匹配、音频识别、断音恢复及暂停清屏。静音用例按预期没有匹配。见 `manual.out`、`subtests.out`。
- `ordinary_full.py` 在 RTX 5070 上用同一段 10 秒 1080p60 H.264 文件对比两种显卡的首批和新版标准包。四次播放器日志均记录提交与呈现各 600 张原帧，增强前跳过 0，正常退出。未进行 AMD 实卡测试或屏幕延迟测量。详见 `comparison.out`。
- 按要求用 `stage_upload.py` 临时文件名上传，核验后用 `r2_release.py` 替换两套 ZIP、两套 EXE、更新清单及校验表，另发标准版源码归档。两页保留二维码和原发行标签。修改源码草稿正文时 GitHub 将未显式传入的标签名称改成临时名称，发布前已显式恢复并核对两个标签仍指向 `c1f37dad`。原字幕分卷和备用补丁的附件 ID 不变。2.2.6 现已重新公开并设为 Latest。
- `public_r2.py` 在未登录状态访问 18 个附件，核对 GitHub SHA-256、文件大小、大文件的前 128 字节、小文件全文、两份正文及两个 220 宽二维码。2.2.5 公钥验证线上 Ed25519 更新清单成功。见 [本地验收报告](<E:/项目/Veyra/reports/gamesub-auto-226-20261218/index.html>)、[群公告](<E:/项目/Veyra/reports/gamesub-auto-226-20261218/Veyra-2.2.6-群公告.txt>)、`publish.out`、`downloads.out` 和 `public-downloads.json`。

## 2026-12-18　2.2.5 字幕版升级补丁

- 在 `E:/项目/Veyra` 的 `tmp`、`tests`、`verify`、`logs`、`reports`、`test-packages` 下使用 `gamesub-225-to-226-20261218` 子目录。执行 `migrate.py`、`check.py` 和 `patch226.py`，核对两种显卡各 1,865 项字幕文件。只有 `GameSub/app/gamesub/update_manager.py` 有变化。2.2.5 NVIDIA 版四库迁移到新版标准便携目录后可以加载，旧更新器报 `Unsupported Veyra host`。覆盖单文件补丁后重启正常，更新器 `check` 返回 `ok`。见 `migrate.out`、`check.out`、`patch.out`、`real-update-check.log`。临时解压副本清理被环境策略拒绝，保留在该轮 `verify` 目录。
- 经授权执行 `release-patch.py prepare upload` 和 `publish-note.py`，在 [2.2.6 正式版](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.6) 增加 5,622 字节通用补丁，更新 SHA256SUMS 和页首双语升级说明。公开下载核对补丁、校验表及两枚二维码，原有十份其他附件身份不变。共 12 个附件，仍为 Latest。公开核验见 `reports/gamesub-225-to-226-20261218/verified-online.json` 和 `post-patch.json`。本地群公告仅供用户发送，程序和标签不变。

## 2026-12-18　Veyra 2.2.6 发布验收

[正式版](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.6) · [对应源码](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.6-sources) · [本地验收记录](file:///E:/项目/Veyra/reports/release-226-publish-20261218/index.html)

- 发布时 `nrvideo/main`、`v2.2.6` 和 `v2.2.6-sources` 均指向 `c1f37dad1611def4bb9c6b5d4c31aa4727779ef7`。执行 `git merge --ff-only`、`git push nrvideo` 和双标签原子推送。主程序于 2026-12-18 13:55:26 UTC 发布为 Latest，源码页单列。本条为发布后本地记录。目录同下文，脚本在 `tmp/release-226-publish-20261218`，日志和结果分别在 `logs`、`reports` 下的同名目录。
- `stage226.py`、`pack226.py std radio`、`installer226.py`、`smoke226.py`、`setupcheck226.py` 和 `fixture226.py` 核验两套标准安装器、标准 ZIP 与字幕分卷。每套 173 个着色器。四份便携包均首次启动成功。两份字幕包分别核验 1,865 个附加文件、四库准备、音频识别和暂停。安装器预检正确拒绝便携目录，未覆盖用户安装。未做 Authenticode 签名或 AMD 实卡验收。
- `checks226.py` 的 27 组本地核心检查最终通过。旧节奏测试程序加载新着色器失败，重链 `veyra_presentation_pacing_tests` 后恢复 DirectML。另一播放器占用 GPU 时未通过，用户关闭试用版后重测 30 秒 4K30 回放，虚拟 60 Hz 网格 59.961 fps，丢帧 0，单次重复 1，连续重复 0。见 `bounded60-stale.log`、`bounded60-contended.log`、`bounded60.log`。同一旧格式配置执行 `compare226.py`，视频二在两版独立运行时均提交 455 张原帧和 454 张生成帧，过期、无效和评估前跳过均为 0。见 `paired-c226.json`、`paired-d225.json`。
- [GitHub 字幕测试](https://github.com/Likely7/Veyra-NRVideo/actions/runs/50306361020) 有失败。用 `radio-tests.py allpins-complete225 allpins-complete226` 按远端 11 个依赖版本对照，两版各 423 项，失败用例集合相同，均为 36 个，涉及 numba 缺失、Windows 文件占用和旧 NPC 清单。两版更新管理 4 项通过。`npc226.py` 确认两份实际字幕包带 numba、明确指定 compact 索引、加载原生 NPC 库，分别抽查 128 个时间定位全部匹配。详见 `radio-equivalent.out` 和 `npc-check.out`。独立 Windows CI 构建在本次记录时仍在执行。
- `sources226.py` 核对 Git 源码、FFmpeg 构建记录、PS5 补丁和对应头文件。`sign226.py`、`upgrade226.py` 使用发布密钥签名并由 2.2.5 两套更新器完成准备和复核，未切换现有安装。`upload226.py`、`publish226.py`、`verify226.py public` 通过 GitHub CLI 发布并核对两页共 16 个附件的大小、SHA-256、下载入口和两枚二维码。公开的小文件完整比对，大文件抽验开头 128 字节，在线更新清单再用旧版公钥验签。详见 `public-verify.out`、`public-links.json` 和 `public-manifest-check.json`。已清理本轮解压副本和临时依赖共 40.6 GiB，明细见 `intermediates.json`。

## 2026-12-18　Veyra 2.2.6 正式版集成

- 经项目所有者授权，沿用本地主线 a903428b 的稳定性与 Antigravity 修复，纳入 5c81d54f、e5067d77、924f5be4 的固定 HUD、小地图补帧和 GTA6 标签。三段实测及局限见下方记录。同期更新中英文下载入口、对应源码和更新说明。
- `git fetch nrvideo main --no-tags` 确认远端主线为本次版本的祖先。执行 `seed226.py NVIDIA AMD sub` 核对上版受控依赖和四库字幕，执行 `build.cmd` 增量构建播放器、分析器、虚拟摄像机、便携启动与更新工具、AMD 工作进程及 HUD、VFG 和更新测试，通过。使用 `build/stability-next-20261213` 的 2.2.6 Release 配置。
- 本轮在 `E:/项目/Veyra` 下使用 `tmp`、`logs`、`tests`、`verify` 和 `reports` 的 `release-226-publish-20261218` 子目录。两种显卡的标准 EXE、ZIP、字幕分卷和在线更新清单输出至 `releases/Veyra-2.2.6-github-final`，源码在 `releases/Veyra-2.2.6-sources`。安装器预检使用隔离目录，保留用户现有安装和正在运行的试用版。

## 2026-12-18　GTA6 HUD 与游戏字幕保护命名、小地图独立补帧

[视频二逐帧对照与实测记录](file:///E:/项目/Veyra/reports/hud-map60-20261218/index.html) · [本地标准版 ZIP](file:///E:/项目/Veyra/test-packages/hud-map60-20261218/Veyra-2.2.6-NVIDIA-GTA6-HUD.zip)

- 本地分支 `codex/hud-vfg2-20261218`，在前次 HUD 试用版 `bf997a46` 上增加 `e5067d77` 与 `924f5be4`。未合并、推送或发布。以下任务目录名均为 `hud-map60-20261218`，位于 `E:/项目/Veyra` 的 `tmp`、`tests`、`logs`、`reports`、`test-packages` 和 `verify` 下。沿用 `build/stability-next-20261213` 的 Release 构建。
- 上版整块采用后一张原帧，框外的 VFG 背景仍可能采到边框或 N。高档 2× 在确认四边后用同一对原帧估算图内位移，单独平移有可靠轮廓的图标。性能优化版在合成前剔除混入 HUD 的背景取样，原生 CUDA 在输出端处理跨边标记。仅单端存在完整边框时单独处理开关帧，下一对重新判定。没有固定左下区域、额外等待下一张原帧或回读游戏像素。
- 试验中外推背景光流使框外大误差增加，已撤回。最初局部形变拉弯餐具图标，开关测试又发现静止时漏掉出现帧。增加小图标轮廓匹配和开关双端核验，恢复固定边线，限制取样不跨边。GPU 测试中被新标记遮住的背景只能从旧帧获取，拆开验证两个位置各自可用的原帧。链接时运行旧测试占用 EXE 触发 LNK1104，进程退出后重链通过。
- 执行 `build.cmd veyra_hud_lock_gpu_tests veyra_vfg_export_probe veyra_vfg_amd_dml_tests veyra_vfg_settings_tests veyra_qml_ui veyra_frame_analyzer`，CMake 重新生成后复用 `tmp/stability-next-20261213/fixrsp.py`。D3D12 调试层 105 项、设置 711 项、DML `--contract-only` 50 项通过，见 `highShaped.log`、`highFinal.log`、`gpu-final.log`、`settingsA.log` 和 `contractsA.log`。RTX 5070 的 `--perf` 在 4K 人工移动面板上测得 HUD 更新加合成中位用时 0.384 → 0.499 ms，P95 为 0.518 → 0.676 ms，见 `perf-final.log`。不含 VFG 推理、最终光流合成及显示耗时。
- `finaltest.py final2 swfinal2 evenfinal2 native2 swnative2 withfinal2 final3 final1 fixoff2` 调用 `veyra_vfg_export_probe.exe <in> <out> 2 2 --vfg-high-flow 540 --bitrate-mbps 160`。按组启用 `--hud-lock`、`--native-vfg` 或叠加 `--hud-protect --subtitle-hold`。视频二 000139 的 455 张原帧生成 454 帧，尾帧保持 1 次，合计 910 帧，平均 59.85 fps。视频一、三及视频二关闭固定保护的成片分别与上版对应输出逐字节相同。详见 `fullverify.out`、各组同名 JSON 及 `findings.log`。
- `findings.py` 和 `outside.py` 对照上个 HUD 试用版。329 组 N 标记、272 组餐具的中点位置偏差中位数分别从 6.25、4.12 降到 0.25、0.50 像素。右下稳定文字平均亮度误差 1.326 → 1.324。避开 N 的直边 1.444 → 1.425，包含移动标记的直边 1.537 → 1.966。留出 227 张真实中间帧，框外 5–24 像素绝对亮度差超过 100 的比例从 1.219% 降至 0.696%。视频二原片没有地图关闭片段，`switch.py` 与 `clean.py` 用其背景和 HUD 合成两次消失、一次重新出现，未见旧版的整张半透明地图。高速转动仍可能有局部弯曲，圆形、无框和渐隐地图尚未验证。
- 专业页和节点页的 HUD 自动锁定、准心/HUD 保护、动态 HUD 保护、游戏字幕防拖影四项加 GTA6 前缀，状态和预设说明同步，配置键不变。`python scripts/i18n/extract.py --check` 通过，4,990 项无缺漏。执行 `build.cmd veyra_qml_ui veyra_ui_i18n_tests veyra_qml_quick_tests` 后运行语言测试及 Qt Quick 的 `tst_mask_editor.qml` 和 `tst_dynamic_hud.qml`，12 项通过，见 `gtanames.log`、`gtai18n.log` 和 `quick-*.log`。
- `package.py stage pack` 以 2.2.6 NVIDIA 标准版为底包，替换 UI、两个 QML、四个着色器，解压复核 1,934 个清单项。执行 `live.py gtaFirst2 gtaRepeat2` 从解压副本用独立配置播放视频二。首次出现一次调度降档，原帧提交 452、生成帧提交 417、评估前跳过 33、过期 1。再播原帧提交 455、生成帧提交 454，跳过、过期和无效均为 0。详见 `portable-gta6.log`、`gtaFirst2.engine.log` 和 `gtaRepeat2.engine.log`。用 `color.py`、`publishlocal.py`、`verifyhtml.py` 生成并检查对照页及慢放，包内着色器与九组导出记录一致。已清理约 19.37 GiB 临时缓存和试验视频。批量删除解压目录被环境策略拒绝，改名前的包移至 `tmp/hud-map60-20261218/pre-naming-package`，解压测试目录保留。

## 2026-12-18　2.2.6 固定 HUD 保护 · VFG 高档 2× 本机试用

[逐帧对照、慢放与原色成片](file:///E:/项目/Veyra/reports/hud-vfg2-20261218/index.html) · [NVIDIA 标准便携包](file:///E:/项目/Veyra/test-packages/hud-vfg2-20261218/Veyra-2.2.6-NVIDIA-HUD.zip)

- 本地分支 `codex/hud-vfg2-20261218`，基线为 2.2.6 的 `a903428b`，代码提交 `5c81d54f`。没有合并、推送或发布。以下路径均在 `E:/项目/Veyra` 下，构建目录为 `build/stability-next-20261213`，本轮脚本、日志、测量输出、报告和便携包分别在 `tmp`、`logs`、`tests`、`reports`、`test-packages` 的 `hud-vfg2-20261218` 子目录。
- 2.2.6 补帧前按每张原帧的遮罩填掉 HUD，补帧后只按当前遮罩贴回。先单独停用填补，两个右下文字区域的固定边缘亮度误差从 8.24 和 9.01 降到 2.18 和 3.04。改为向 VFG 提供完整帧，在生成帧上根据两帧的稳定笔画和局部历史恢复。独立的「剔除所有效果」和非 VFG 路径保持原样。无新增等待未来帧、CPU 像素回读或额外的全分辨率贴图。
- 初版合成测试发现人物局部动画和面板同时变化会误判镜头运动。改为在四角和角色中心之外跨方向取证。小地图要求两帧均有四条可复核边框，转向短停时只复核原位置，最多延续 11 个原帧间隔。跨边图标一并采用同一时间的原帧。2× 取较新帧，地图更新仍为源帧率。快速遮挡时文字背后的游戏轮廓仍可能有少量残影。
- Release 构建执行 `build.cmd veyra_hud_lock_gpu_tests veyra_vfg_export_probe veyra_vfg_amd_dml_tests veyra_vfg_settings_tests veyra_qml_ui veyra_frame_analyzer`。首次链接遇到 LNK1181，复用 `tmp/stability-next-20261213/fixrsp.py` 把 MSVC 响应文件转为 UTF-16，重新构建通过，见 `full-utf16.log`。D3D12 调试层运行 `veyra_hud_lock_gpu_tests.exe` 通过 81 项，VFG 设置和 `veyra_vfg_amd_dml_tests.exe --contract-only` 通过 711 和 50 项，见 `gpu-fine.log`、`settings.log`、`contracts.log`。RTX 5070 合成画面 `--perf` 4K HUD 更新和合成 GPU 时间中位数从 3.245 降至 0.568 ms，见 `perf-fine.log`，仅计 HUD。
- 以 000050、000139、000202 三段原片运行 `veyra_vfg_export_probe.exe <in> <out> 2 2 --vfg-high-flow 540 --bitrate-mbps 160`，分别关保护、加 `--hud-lock`，再叠加 `--hud-protect --subtitle-hold`。4K PQ、960×540 光流、性能优化版。每组 1061 原帧、1058 生成帧、3 尾帧保持。执行 `scan.py`、`results.py`、`media.py 2 1 3`、`report.py` 和 `verifyhtml.py`。日志前缀 `off/base/fine` 和 `prevplus/withfine`，最终着色器与成片日志一致。
- 视频一、二的右下文字误差分别为 8.24 → 1.03、9.01 → 1.33，视频二地图直边 8.41 → 1.54。北向标记连通形状异常由 109/454 降为 0/454。视频三两种配置分别开关固定保护后 MP4 逐字节相同。中央取样无命中，视频二柜台与地面抽样范围平均命中 0.000203%。方法、峰值及限制见 `checks.json`、`pairs.csv`、`north.csv` 和对照页。
- `package.py stage pack` 使用已核验的 2.2.6 标准包，只替换播放器并增加两个着色器，173 个着色器与构建逐一一致，解压核对清单 1934 项。用独立设置从验证副本的原样 `Veyra.exe` 打开三段视频，核对 High 2×、540p、自动中心准心和游戏字幕防拖影。首次视频二在自动退出前收到 414 帧，评估前跳过 62 帧，生成后过期 2 帧。延长退出时间后三段完整播放提交 384、454、220 张生成帧，跳过、无效和过期均为 0。见 `preview1/2/3.engine.log`、`replay2.engine.log`，为播放器计数。

- 补充对照执行 `starts.py`，以新目录、相同配置和 23.5 秒退出计时播放视频二。原版与修复版都读到 455 帧，均有一次短暂调度降档，评估前跳过 59、60 帧，过期均为 2 帧。各自再次播放均提交 454 张生成帧、无跳过或过期，见 `donor2.engine.log`、`trial2.engine.log`、`donorRepeat2.engine.log` 和 `replay2.engine.log`。单轮结果不能判定调度性能差异。
- 交付目录只保留试用包和直接运行的便携版。临时逐帧数组及废弃实验视频已清理。验证副本的递归删除被执行策略拦截，改为仅清理逐项核对一致的副本，保留验证清单和日志。需要重新统计时先对原片和保留的导出执行 `scan.py` 生成数组。

## 2026-12-17　2.2.6 正式构建与本机交付

[从 2.2.5 到 2.2.6 的修复清单](RELEASE_NOTES_2.2.6.md) · [成品和测试索引](file:///E:/项目/Veyra/reports/release-226-20261217/index.html)

- 以 v2.2.5（4be50a12）为基线。从本地 main（7a2919b6）创建 codex/release-2.2.6，执行 `git merge --no-ff --no-commit codex/stability-next-20261213`。仅工作日志有冲突，按时间保留双方记录。合并提交 ad635fba 保留 Antigravity 的 NVIDIA 程序电源配置、角落 HUD 锁定与字幕防闪、IPTV，以及截至 df74d478 的稳定性修复。2d264285 补齐字幕更新器的 2.2.6 宿主支持、两条提醒的十种译文及 M3U 键盘测试。用 `git merge --ff-only codex/release-2.2.6` 合到本地 main。制包提交固定为 2d264285，后续只追加本记录。未推送、打标签或发布。
- 路径均在 `E:/项目/Veyra/`。Release 构建在 `build/stability-next-20261213`。本轮目录标识为 `release-226-20261217`，分别在 tmp、logs、tests、reports、test-packages 下存放制包脚本、命令日志、隔离进程数据、验收报告和本机试用副本。下述 Python 脚本在本轮 tmp 中，由代码树作为工作目录调用。
- `build.cmd` 调用 CMake 构建播放器、启动器、更新进程、分析器、AMD 工作进程和测试，最多两个并行作业。首轮链接时 MSVC 响应文件中 opus.lib 的中文路径编码错误，沿用 `tmp/stability-next-20261213/fixrsp.py` 修复后通过。见 build-utf8-link.log、build-runtime.log、build.log。字幕更新器先复现拒绝 2.2.6，再执行 `python -m unittest discover -s scripts/gamesub/tests -p test_update_manager.py`，4 项通过。`python scripts/i18n/extract.py --check` 通过。
- `python checks226.py` 和针对性重跑覆盖 29 组。首次 QML 测试中 IPTV 地址栏 Esc 失败，单独运行 3 次都复现。probe226.py 确认窗口 active 时实际按键目标仍可能是其他窗口。等待编辑框获得焦点并核对窗口后，独立 3 轮通过，完整 QML 408 项通过，2 项改在软件绘制专项覆盖（15 项通过）。更新器 29 项通过。其余包括采集节奏、VFG、预设、录制、播放列表、HUD、NVIDIA 策略和便携清理等，见 checks.jsonl、qml_quick-first.out、qml_quick.out、menu.out 和 delivery.json。
- `python seed226.py NVIDIA AMD sub` 从校验过的 2.2.5 成品复用已核准的依赖及四库，替换字幕更新模块。`python stage226.py` 同步合并后的程序、QML、翻译、摄像头、着色器和清单，补齐 DirectML 许可记录及 AMD 工作进程的文件信息。每套核验 171 个着色器，保留 FFmpeg 9.0.2 的 PS5 slice 补丁。用 `scripts/package-windows-installer.py` 与 Inno Setup 7.1.1 生成两份标准版安装程序。`python pack226.py` 调用项目便携打包与校验逻辑，2.2.6 使用 versions/2.2.6 布局兼容旧更新器。每个字幕 ZIP 按 1,800 MiB 分为两卷，不生成字幕安装器。
- `python smoke226.py std:NVIDIA std:AMD radio:NVIDIA radio:AMD` 分批运行。用 7-Zip 从最终 ZIP 或 .001 解出，NVIDIA / AMD 各核验 1,932 / 2,563 项程序文件，字幕版每套另核对 1,865 项。四份均由 Veyra.exe 首次启动，激活 app，打开主窗口并正常退出。两套字幕版四路资源就绪，随包 Python 识别宿主 2.2.6。静音负例均启动工作进程，返回 1 且无匹配。`python fixture226.py` 通过项目的 gamesub/ci_smoke.py 在隔离测试库验证合成音频命中、断音后下一条字幕、暂停清屏和缺库回退。未验证实际游戏语音命中率。
- `python setupcheck226.py` 启动两个安装器，对测试便携目录均明确拒绝覆盖，安装登记不变。未执行实际安装，未做 Authenticode 签名。测试进程跳过 NVIDIA 持久化设置写入，未在 AMD 实卡上跑性能测试。下节 30 分钟实卡对比对应 7e5565b6，本轮合并后的成品未重复该长测。
- `python ready226.py` 另解压并校验 NVIDIA 两份全新试用副本。`python finish226.py` 和 `python report226.py` 核对提交祖先、测试、8 个文件的 SHA-256 和大小，生成说明及本地 HTML。成品在 `E:/项目/Veyra/releases/2.2.6/`。保留本次制包清单、日志、测试结果和首次启动前的两份本机试用目录，清理 verify 中本轮中间 ZIP、暂存目录及独立验收解压副本。

## 2026-12-17　7e5565b6 实卡连续 30 分钟复测

[更新后的 HTML](file:///E:/项目/Veyra/reports/capture-root-20261216/index.html) · [三版对照](file:///E:/项目/Veyra/reports/capture-root-20261216/soak-overview.csv) · [内存](file:///E:/项目/Veyra/reports/capture-root-20261216/soak-memory.csv) · [复测方法](file:///E:/项目/Veyra/reports/capture-root-20261216/REPRODUCE.md)

- 在 `E:/项目/Veyra` 下沿用 `capture-root-20261216`。脚本在 `tmp`，结果在 `reports`，播放器日志、逐帧 DXGI 和三秒一次的进程采样在 `tests/capture-root-20261216/soak-restart-20261217`。更新前的报告保存在 `archives/capture-root-20261216/prior-to-soak-20261217`。首次 `soak-20261217` 于 177.5 秒时退出，按要求重新开始，未拼接前次数据。
- 解压的 NVIDIA 最终包程序与制包记录一致。复用 12 月 15 日 2.2.5 的隔离配置并核对采集、链路、VFG、界面和扫描记录选项。HWS UHD Video 1、UHD Audio 1、1080p YUY2、固定 144 Hz、全屏、静音监听、无额外超分，丝滑和 60 转 30 关闭，VFG 高档 2×、性能优化开启、960×540、ORT DirectML 图重放。运行 `python bench.py soak-restart-20261217 fix 1840` 后正常退出，退出码 0。
- `python compare.py soak 1800 15 soak-restart-20261217` 与 `python soak_analysis.py`。正式窗口为本地时间 07:25:38.590 至 07:55:38.590，首次提交后第 15 秒起算。全屏及补帧在计时前已就绪。独立重算三版逐秒观测，最新 1,800 个点也与运行时增量记录一致。600 次进程采样全在前台，一个会话、一个配置修订和一个时间线编号，计时内无告警或错误。启动 15 秒内的 2 次超 25 ms 与 2 条输入时间线告警单列。末次运行时序日志仍为 dropped=0，退出汇总为 6，已在正式计时后。
- 正式窗口观测 215,778 帧，平均 119.8767 FPS，逐秒标准差 0.3288，119 FPS 共 222 秒，120 FPS 共 1,578 秒。计数日志中有效生成 107,881 帧，过期、计算前跳过、无效和采集覆盖均为 0。超过 25 ms 为 0 次，最长 13.9484 ms。12 月 15 日同配置 2.2.5 存档为 110.6694 FPS、标准差 12.0807、过期 12,722、超 25 ms 一次。跨日实测未锁定游戏画面及后台负载。
- 私有内存首尾 2,615.36 → 2,614.81 MiB，全程变化 −0.55 MiB，后 28 分钟趋势 +0.0173 MiB/min，末 10 分钟净增 1.01 MiB。2.2.5 同口径为 +321.24 MiB、+9.8366 MiB/min、末 10 分钟净增 95.02 MiB。本轮未复现原有持续增长。报告生成与校验使用 `python review.py`、`python checkpage.py`、`python soak_verify.py`、`python look.py large small soakram soakperiods`，检查曲线、数据链接和宽窄屏显示。

## 2026-12-16　7e5565b6 本地包验收

从正式 2.2.5 经 6cb66bdb、11b2ffd4 累积到 7e5565b6，仅本地交付。[交互报告](file:///E:/项目/Veyra/reports/capture-root-20261216/index.html)与[复测命令和索引](file:///E:/项目/Veyra/reports/capture-root-20261216/REPRODUCE.md)。脚本、日志、验收文件和构建目录沿用下文同名任务。源码历史取自本地 `git blame` 与标签可达性，详见 `reports/capture-root-20261216/history.txt`。两秒保护及普通采集的单对间隔预算已在 2.2.3，2.2.5 与 6cb66bdb 都能复现临界波动。

- `build.cmd veyra_qml_ui veyra_live_timing_tests veyra_presentation_worker_tests veyra_presentation_pacing_tests` 和 `python gate.py timing worker bounded60` 全通过。虚拟网格 59.961 FPS，10 秒 1% low 为 60，零丢帧、零多刷重复。实际硬件对照均为 144 Hz 固定刷新。
- 在干净提交运行 `python stage.py`、`python boot.py`、`python pack.py`。NVIDIA、AMD 各核对 171 个着色器，分别核对 52 和 686 个运行文件。都能独立启动，ZIP 的 CRC 和逐文件解压核对通过，共 1,937 和 2,573 个文件。交付在 `E:/项目/Veyra/test-packages/capture-root-20261216`。压测使用实际解压的 NVIDIA 版。未推送发布。
- HWS 1080p60 叠加 4K RTX 超分 1 档和 VFG 高档 2×，`python compare.py crit 59 40 crit-ref crit-fix crit-next crit-fix2`。按 2.2.5、最终包、6cb66bdb、最终包排序，观测 FPS 104.59 / 119.25 / 110.29 / 119.81，过期 902 / 35 / 566 / 4，计算前跳过 0 / 1 / 0 / 0，超 25 ms 为 1 / 1 / 0 / 2。最终包三次长间隔标识连续，发生在提交之后，前后日志无过期、跳过或采集覆盖增量。两轮匹配原帧的采集到达至 DXGI 观测平均值相对上一候选约 +0.74 ms，相对正式版约 +1.20 ms。不是按键或 HDMI 到屏幕的测量。超分 4 档明显过载，上一候选与最终包约 99.81 / 99.64 FPS，提前跳过 1,182 / 1,185，过期 3 / 11，未见提升。
- `python accept.py heavy sat steady`。常规不叠加超分，每次启动 279 秒，主窗口都未获得前台焦点。共同的 250 秒 DXGI 观测均为 119.876 FPS，过期、提前跳过和超 25 ms 为零。CPU 处理逐秒 P95 的中位值 1.147 → 0.761 ms，GPU 补帧批次 13.555 → 13.625 ms。匹配的各 125 个原始帧平均到达至显示观测 27.108 → 27.072 ms。第 120 秒后各 52 个进程样本的私有内存趋势 +9.618 → −0.123 MiB/min，最终包在这一窗口内未再复现线性增长。之前两次各 30 分钟的结果与本次时长分别列出。
- 独立前台短测 `python compare.py front 50 21 focus-next front-fix`。首次尝试 `front-next` 未获得焦点，改用同一隔离配置的单实例激活入口后重测。有效两组逐次采样均在前台，均为 119.88 FPS、过期和提前跳过 0、超 25 ms 为 0。用 `linked.py` 匹配原始帧，`incident.py` 定位长间隔。临界场景匹配原始帧的两轮 P95 均值相对上一候选下降 0.71 ms。
- `review.py`、`checkpage.py` 和 `look.py large small` 渲染交付网页并复核桌面与窄屏显示，修正画质日志链接。按 `logs/capture-root-20261216/cleaned-local-intermediates.txt` 清理本轮中间副本和测试原始媒体，保留交付包、对应源码、原始采集记录、诊断结果和复测脚本。清理后网页本地文件链接复核通过。

## 2026-12-16　修正实卡 2× 补帧负载判断

沿用下节路径。只处理启用 DirectML 的实卡 2×、正常传输节奏、固定刷新、非自定义上限、非丝滑模式。源帧时间戳、逐对准入、过期丢弃、两秒恢复保护、画质和插帧倍率均保留。

- `11b2ffd4` 只处理内存，普通 1080p60 下 CPU 用时下降。压测新增 RTX Video SR 1 档升 4K，`python compare.py sr1 59 40 sr1-zip sr1-next` 暴露退步。旧候选 106.92 FPS、已算过期 763，内存版 100.88 FPS、过期 1,130。只压等待上限仍有 1,006 次，未采用。临时记录保护切换，`python switch.py` 在 `cliff-a` 发现 23 次均因单对 PTS 间隔小于 GPU 预测耗时触发，实际预测均可放进标称周期。诊断记录已移除。
- 用最近最多 8 个接近标称的间隔判断持续负载，预算不超过协商周期。遇到间断、换档、复位、速率突变等清窗。把 2× 的额外相位限制在半个周期扣除基础处理和已有余量之内，防止反复累计排队。首轮未扣余量，本地视频估计增加 1.33 ms。扣除后 `python compare.py pb 59 40 pair-b` 得到 119.68 FPS、过期 12、提前跳过 0、超过 25 ms 为 0，估计 24.59 ms。以上为研发样本，最终包对照另列。

## 2026-12-16　复核 2.2.5 至 6cb66bdb 的长间隔，修复 VFG 持续增长

同一隔离分支，保留全部前序修复。以下相对路径均从 `E:/项目/Veyra` 起算，脚本在 `tmp/capture-root-20261216`，构建目录为 `build/stability-next-20261213`，运行证据分存于同名任务的 `logs`、`tests`、`reports`。脚本在源码目录运行，测试使用独立数据目录。

- `python past.py`、`python startup.py` 重算 `config-live-20261215` 的两轮 30 分钟及四次启动。从首次 Present 算前 1,800 秒，两版均 45 次 DXGI 观测间隔超过 25 ms。跳过 15 秒再取 1,800 秒得到 1 / 42。前 21 秒分别有 44 / 43 次。第 3 至 21 秒的集中异常中，查询持续成功但刷新统计停更。无法将这批样本归因于某项修复，也无法还原物理屏幕停留时间。`python compare.py stages 25 21 st-ref st-first st-second st-floating st-fields st-profile st-next` 对七个累积包用相同 HWS 配置复测，稳定窗口均 119.88 FPS，过期和超过 25 ms 均为零。中间四份是当时的本地构建，不能用于逐提交定责。
- 关闭采集统计导出仍增长。临时堆观测首次 108 秒采样达到记录上限，扩大后重跑。`python refs.py hnofg hstack split0 split2 split3 graphall primeheap` 对比同进程 21、60、108 秒。固定绑定的 ORT 1.24.4 DirectML 融合执行反复持有队列引用。39 秒 2,339 对共新增 149,696 条，分段切换为图重放后每对分别剩 8 或 56 条，全切后长序列为零。只在已有 ORT 路径启用重放。第一轮首次补帧延后约 315 ms，改为初始化阶段用固定张量预热，复测首组就绪偏差约 7 ms。初始化失败且设备正常时允许退回普通 ORT，旧路径仍可能增长。未更改设备路由、原生 AMD、CUDA、画质、过期判定或刷新节奏。
- 移除临时堆观测后 `build.cmd veyra_qml_ui veyra_vfg_dml_bench veyra_vfg_amd_dml_tests veyra_live_timing_tests veyra_presentation_pacing_tests` 通过。`python gate.py timing contract virtual60 nv-high nv-med amd-high` 通过，含实时节奏、虚拟 60 Hz、RTX 5070 与 AMD Radeon 核显，虚拟测试不计为物理 60 Hz。`python parity.py 2.540.2 2.416.3 2.448.4 1.540.2 1.720.3 1.864.4` 对四段本地素材转换的 4K RGB10 输入，核对两种实际路径，192 张生成帧哈希全部相同，最大像素差 0。

## 2026-12-15　2.2.6 本地候选 · 累积包与 HWS 实卡对照

从正式标签 `v2.2.5`（`4be50a12`）到 `6cb66bdb` 的同一条本地候选分支，含两批社区修复、全屏录制、#426 与反交错、VFG 及本轮配置修复。[交互报告与原始记录](file:///E:/项目/Veyra/reports/config-live-20261215/index.html)。使用下节所列同名任务目录，均为洛杉矶当地时间。

- 在 `tmp/config-live-20261215` 执行 `python stage.py`、`python boot.py` 和 `python pack.py`。两份便携包核对 52 / 686 个运行文件、各 171 个着色器并独立启动。ZIP 的 CRC 均通过。NVIDIA 实际解压 1,937 个文件并逐一核对 SHA-256，AMD 包共 2,573 个文件，未做 AMD 独显实测。产物见 `test-packages/config-live-20261215` 下两份 ZIP 和 `SHA256SUMS.txt`，清单和构建信息见报告目录的 `NVIDIA-package.json`、`AMD-package.json`。
- 官方 2.2.5 NVIDIA 便携包和新 ZIP 的解压版各用独立配置，以相同设备和设置自动进入全屏。使用 HWS UHD Video 1 和 UHD Audio 1，YUY2 1080p60，播放器监听静音，RTX 5070，144 Hz 固定刷新，VFG 高档 2×、960×540、性能优化开、丝滑关。命令为 `python bench.py baseline ref 1825` 和 `python bench.py candidate next 1825`。按用户要求每版各连续运行半小时，分别使用 `python measure.py baseline` 和 `python measure.py candidate` 从首条提交后 15 秒起取 1,800 秒。两轮先后播放同一实时游戏，场景未逐帧同步。系统拒绝 PresentMon 跟踪，使用程序的 DXGI 提交与刷新 ID，未测物理屏幕延迟。原始记录位于 `tests/config-live-20261215/{baseline,candidate}` 下的 `scan.csv`、`memory.csv`、`player.log`、`meta.json` 和 `pm.log`。
- 20:23:01–20:53:01 与 21:03:33–21:33:33 均正常退出，无掉线、重连、崩溃或错误日志。两版输入均为 59.938 FPS，各出现两次补帧降级后恢复。提交均值 110.71 → 111.58 FPS，DXGI 显示观测均值 110.67 → 111.44 FPS，逐秒标准差 12.08 → 11.63 FPS，低于 100 FPS 为 274 → 237 秒，最低一秒 63 → 47 FPS。生成后过期 12,722 → 11,161 帧，增强前跳过均为 0，采集缓冲覆盖 0 → 1 帧。提交到刷新 P95 为 6.673 → 6.667 ms，软件本地视频估算中位数 21.57 → 22.42 ms。私有内存增加 321.24 → 283.23 MiB，工作集峰值 1,085.83 → 1,151.30 MiB。两版私有内存均未表现出持续平台期。
- 提交间隔超过 25 ms 均为 0，显示观测间隔超过 25 ms 为 1 → 42 次，最长 27.78 → 83.34 ms。候选统计最初 4 秒内集中 40 次，余下两次在第 501、1,257 秒。候选有两个递增 ID 对应同一刷新时间戳，已单列，不作为计数器倒退。
- 追加四次 `python bench.py launch-<轮次> <next 或 ref> 85`，顺序为候选、基线、基线、候选。运行 `python launch_analyze.py`、`python startup.py` 和 `python windows.py`，对照主测和重启共六次的前 75 秒。六次启动均在首条提交后前 21 秒出现长间隔，第 21–75 秒均未出现。主测基线有 44 次落在预热期，候选只有 3 次落在预热期。两轮改为从首条提交起算同样的 1,800 秒，超过 25 ms 均为 45 次，最长 173.62 → 83.34 ms。事后单列第 21–1,815 秒，超过 25 ms 为 1 → 2 次。这两项补充对照均保留原定主测统计。现有证据无法确定启动波动的原因，不据此认定为候选独有回退。继续跟踪启动与内存。
- 执行 `python evidence.py`、`python make.py`、`python render.py`，检查所有链接。用 `node check.cjs <报告路径>` 验证六个指标、两种时间粒度、键盘与指针，`python look.py` 和 `python dom.py` 检查桌面及窄屏排版。六份测试副本已用 `archive.ps1` 移至 `archives/config-live-20261215`，保留包、配置快照、原始日志及逐秒数据。自分支起点 `a9d5e0ba` 的 `git diff --check` 通过。该起点与 v2.2.5 之间的历史图表含一行尾部空格，本轮未改。未合并、推送或发布。

## 2026-12-15　2.2.6 本地候选 · 配置保存与恢复

在 `codex/stability-next-20261213` 的 `4e1deedf` 上继续，正式基线为 `v2.2.5`。本轮统一使用 `E:/项目/Veyra` 下的 `tmp/config-live-20261215`（脚本和临时目录）、`logs/config-live-20261215`（构建、断言和配置快照）、`tests/config-live-20261215`（隔离启动、导出样片与实卡原始记录）、`reports/config-live-20261215`（清单和对照表）、`test-packages/config-live-20261215`（本地便携包）和 `archives/config-live-20261215`（临时副本存档）。沿用 `build/stability-next-20261213` 的 Release 构建。测试时只给子进程指定临时目录和独立配置。

- 在上述临时目录运行 `python inventory.py`，核对主界面及四个子模块的 164 个可写属性、104 个 QML 直接写入的偏好键。旧候选执行 `python audit.py old1 base`、`python options.py opts opts-old1 base` 和 `python extra.py extras-old1 base`。复现普通重启丢失 5 项导出参数，完整预设缺少超分、补帧、光流等设置，重启后音频同步和偏移被手调值覆盖，以及录制 AQ、NR 调参窗口置顶和宽高的写入遭拒。
- 新预设 v37 和编辑会话 v32 增加独立的 `.cfg` 文件，保留旧文件。列表、节点运行值和草稿分别保存 VSR 强度及 NIS 锐度。老预设缺失的字段沿用当前值。预设只更新勾选组，先恢复手调值再加载启动预设。保留 FG 与去重的联动约束，修正补帧准入、稳定器开关、预选项和当前预设名称判断。导出偏好同步到实际队列，剪辑范围与轨道仍属于单个文件。
- 使用 `build.cmd` 调用 `cmake --build ... --parallel 2` 构建 QML 播放器、便携启动器、更新工具、分析器、AMD worker 与 6 个测试目标。首次重启回归发现恢复全局音频会覆盖未接入的节点参数，NR 调参窗口在同一事件内调大小并隐藏会错过延时保存。改用已接受的运行配置恢复全局项，隐藏时按实际尺寸补存。节点自动排版改变坐标时保留正确的预设名称。最终构建见 `build-prefs3.log`。执行 `python checks.py unit3 preset_library vfg_settings video_ai_settings effect_chain enhancement_hotkey record_multipass_pref`，794、711、439、685、106、72 项通过，失败 0。快捷键另有 4 条条件分支未触发，分别为 XeSS 倍率切换成功和 NR、SR、FG 的拒绝路径。
- 真实播放器进程在单独副本的 QML 定时器中操作正式桥接接口。`python options.py opts opts2 new` 检查 107 项写入及重启读数，`python card.py card2 new` 在 HWS UHD Video 1 上检查 15 项配置加载与重启，均与期望一致。一次编码测试准备阶段与重新链接重叠，旧临时副本未启动，构建完成后使用新目录执行 `python options.py media media2 new`。重启后 NVENC 日志显示 `psychoAq=true applied=true`，导出使用 HEVC、CBR、29 Mbps。FFprobe 确认 960×540、30 FPS 的 8 秒 MKV 和 2.8 秒 MP4 均为 HEVC，FFmpeg 完整解码均成功。播放器实卡长测不使用 QML 定时器。

- 最终构建运行 `python audit.py node3 new yes`、`python audit.py list3 new`、`python extra.py extra3 new` 和 `python profile.py vfg3 new`。列表、节点、普通重启、启动默认预设、只选补帧或效果链或音频或光流、关闭稳定器、同链不同参数名称、跨配置导入、播放列表、全屏背景、实时翻译偏好、VFG 两档分辨率和性能优化均通过。对应快照在 `logs/config-live-20261215`，详见 `node3-diff.json`、`list3-diff.json`、`extra3-extra.json` 和 `test-vfg3.txt`。

## 2026-12-15　2.2.6 本地候选 · VFG 预设和重启恢复

基于 `codex/stability-next-20261213` 的 `40b0d735`。构建目录为 `E:/项目/Veyra/build/stability-next-20261213`。本轮脚本放在 `E:/项目/Veyra/tmp/vfg-profile-20261215`，同名任务的 `tests` 保存隔离配置及播放器日志，`logs` 保存构建记录、断言和每次启动的参数快照，`test-packages` 保存可运行的 NVIDIA、AMD 候选包，`archives` 收存临时启动副本。未改用户配置、补帧算法或调度。

- 在旧包副本执行 `python profile.py before base` 和 `python modes.py oldmodes base`。普通重启可找回上次手调值，但完整预设、仅补帧预设、默认预设及另一编辑模式会丢失 VFG 中高档分辨率和性能优化开关。预设与模式会话没有写出这三项，启动时的全局偏好又覆盖了默认预设。修复前 `python checks.py red preset_library` 新增检查有 5 项失败。
- 预设库 v36 和模式会话 v31 使用独立的 `.vfg2` 文件，保留旧文件。区分旧预设缺字段和新预设明确选择 540p、启用优化。升级时先读取旧偏好，再应用硬件约束和默认预设。列表、节点运行配置和草稿分别保存。只在包含 VFG 补帧的预设中应用这三项。保留 AMD 优化版锁定，匹配预设名称时区分 VFG 参数。
- `build.cmd veyra_preset_library_tests veyra_vfg_settings_tests veyra_video_ai_settings_tests veyra_effect_chain_tests` 和 `build.cmd veyra_qml_ui veyra_enhancement_hotkey_tests` 均通过。用 `checks.py` 跑预设库 777、VFG 711、Video AI 439、效果链 685 项通过。Qt 离屏测试首次因缺少字体目录报错，子进程指定系统 Fonts 后，快捷键与启动恢复 96 项断言通过，XeSS 切换成功及 NR、SR、FG 拒绝分支共 4 项条件跳过。记录见 `unit1-*`、`unit2-preset_library.txt`、`unit4-enhancement_hotkey.txt`。
- `python profile.py after new`、`python modes.py modes new`、`python upgrade.py migration new`、`python finish.py` 均通过。旧版配置直接升级，旧文件内容不变。验证手动和默认载入、仅补帧、未勾选补帧、导入导出、新旧预设混存、模式切换及重启。界面测试仅在私有副本中通过 QML 调用实际桥接接口。两套节点布局、倍率和质量相同的预设，切换及重启均匹配正确。
- `python playback.py active after new`、`python hardware.py nvhigh stage`、`python hardware.py amdhigh amd`、`python live.py live` 使用 `tests/issue426-interlace-20261215/dual.mkv`。RTX 5070 下，CUDA 高档 448p、DirectML 中档 720p 和高档 384p 的 `generatedPresented` 分别为 152、188、225，`fgInvalid` 均为 0。播放中从 DirectML 切到 CUDA 后手动改为 480p，重启保留 480p 与优化关闭。AMD Radeon(TM) Graphics 核显从 NVIDIA 预设恢复分辨率并保持优化开启，原生 DirectML 日志确认 384p。该核显高档 2× 触发过载保护，111 个候选中 103 个在计算前跳过，仅 1 个生成帧提交显示。取消默认预设再重启仍为 384p、2×。以上计数来自应用，限本机短测。
- `python stage.py` 核对 NVIDIA、AMD 包分别 52、686 个运行项，每包 171 个着色器。`python boot.py` 两包无注入启动通过。仅本地交付，未推送或发布。

## 2026-12-15　2.2.6 本地候选 · #426 输入信号与隔行播放

基于 `codex/stability-next-20261213` 的 `e8018588`。沿用 `E:/项目/Veyra/build/stability-next-20261213`。下列脚本位于 `E:/项目/Veyra/tmp/issue426-interlace-20261215`，同名任务的 `downloads`、`tests`、`logs`、`reports`、`test-packages` 分别保存样片、读回与播放器记录、检查结果、可视化对照和双包。入口为 `reports/issue426-interlace-20261215/index.html`。本机 Windows 11、RTX 5070、621.47 驱动，未推送或发布。

- [#426](https://github.com/Likely7/Veyra-NRVideo/issues/426) 的专业页信号卡展示输入编码、尺寸、帧率、原音轨格式与声道、音视频各自及合计码率。显示预览实际可见尺寸，右侧保留光流。文件和网络流按播放时间统计上一完整秒的包字节，仅选中音轨参与求和。切轨、跳转、续播和重连丢弃失效区间。采集卡统计回调字节增量，不能用解码后的 PCM 推算 HDMI 压缩流码率。网络信息预留固定行高，避免换行裁切和反复缩放预览。
- 先在独立探针旁补齐原包的 `avfilter-12.dll`，再用旧包播放器复核。两段 576i MPEG-2 的硬解都在第 8 个输出后用尽固定表面，原包播放器退回软解。仅给开启反交错的隔行 MPEG-2 D3D11VA 解码增加 8 个表面。仅本地隔行 MPEG-2 PS 启用 FFmpeg 时间戳恢复，修复测试图片尾缺失 PTS。演唱会跳转至 9.852 秒会读到截断的 1,347 字节 AC3 首包，原先整条音轨停止。仅在本地 MPEG-PS 跳转时允许跳过这一个解码器拒绝的首包。`python seekprobe.py seek-end` 实测首个 PCM 时间戳 9,852 ms，缓冲至 10,880 ms。见 `red-*-hardware-on.txt`、`fixed-fields.txt`、`seek-red.txt`、`seek-end.txt` 和 `tests/.../ui-baseline/player.log`。
- 解码恢复后发现 NVIDIA NV12 自适应处理器首场重复、画面内容落后一场。保留驱动自适应算法，丢弃预热输出，沿用一份末帧引用排出最后一场。正常播放不读回 GPU 像素。隔离试验的 FFmpeg 滤镜均未打入包，正式测试和双包加载与原包清单一致的 FFmpeg 9.0.2 组件。
- 从 [FFmpeg MPEG-2 样片](https://samples.ffmpeg.org/MPEG2/interlaced/) 和 [Sony AVCHD 样片](https://samples.ffmpeg.org/V-codecs/h264/sony-hdr-cx6-avchd-interlaced-decoding-problem/) 选取 `koncercik.mpg`、`burosch1.mpg`、`sony-hdr-cx-6-avchd-1080i-3-seconds.mts`。使用 ffprobe 和 ffmpeg idet 核对。测试图按码流下场优先标记检查，idet 判为上场优先，未改自动场序策略。
- `build.cmd veyra_network_interlace_tests veyra_capture_tests veyra_audio_timeline_tests veyra_qml_ui veyra_qml_quick_tests veyra_ui_i18n_tests` 和后续增量构建通过。`python longrun.py align` 三片各跑硬解开、硬解关、软解开，并在 EOF 后跳至开头完整重播。单轮 2,002→4,004、750→1,500、91→182，开启时均为 50p，时间戳步进 20 ms。`--field-signatures` 逐行每 11 像素采样亮度，运行 `python scripts/acceptance/check-deinterlace-fields.py <off/fields.csv> <on/fields.csv>`。仅修复解码表面的对照组每次只有首场吻合，校正后 11,372/11,372 匹配。额外的 1080i 上场优先、480i 下场优先和单帧 TS 共 576/576 匹配。单帧关闭反交错时 FFprobe 的平均帧率为 0/0，移除对该样本假定 25 fps 的断言，仍验两场及时间戳。见 `native-fields.txt`、`align-fields.txt`、`edges-verified.txt`。
- `python end.py` 通过音频时间线、起播定位、场时长、国际化、双包启动、7 组实播和实卡输入。私有测试副本使用 QML 定时调用真实播放器接口，候选包无测试注入。`python audit.py` 对照 FFprobe 的包大小和时间戳，49 组完整秒逐项相等，8 组起播或定位时等待完整数据，包含切轨、暂停、窗口缩放、4K HEVC 50p、无音轨和本机 HTTP。`python full.py` 正常速度播放完整 80 秒演唱会，引擎记录接受并呈现 4,004 帧，未退回软解，79 个完整秒码率吻合。另跑 `python engine.py`，NR 与 XeSS 2× 路径短测呈现 100 原帧、99 生成帧。极简栏的 CPU 封面转换仍无法处理 D3D12 表面，未为缩略图增加 GPU 回读。见 `verified-signal.json`、`theatre.log`、`engine-nr-xess.txt`。
- `python quick.py` 403 通过，2 个条件跳过由 `python menutest.py` 的 15 项全通过覆盖。`python -B scripts/i18n/extract.py --check` 4,955 项，10 种译文无缺项。NVIDIA 与 AMD 本地包分别核对 52 和 686 个清单文件并启动。AMD 硬件未验。实卡 UHD Video 1 协商 1080p60 YUY2，旧包和新包末次回调均 1.46 fps，仅验实际低速输入的字节统计及 PCM 2.0 显示，未验持续 60 fps。见 `quick.out`、`quick-software-menu.out`、`end-stage.log`、`end-boot.log` 和 `tests/.../ui-final-capture/player.log`。

## 2026-12-15　2.2.6 本地候选 · 全屏录制浮窗

基于 `codex/stability-next-20261213` 的 `32a01620`。默认 F8 开始和停止，录制时进入全屏也会显示。独立的 Qt 工具窗居中显示实际录制时间，点击暂停或继续，拖动不触发暂停。退出全屏后专业页可继续。全屏锁定、串流占用输入或弹窗期间禁止点击。浮窗不进入 D3D12 录制纹理、字幕或 GameSub HUD，显示前还设置 Windows 窗口采集排除。没有改变原有分段条件。暂停仅冻结手动录制时间，音频、视频、恒定帧率重复帧和文件结束时间使用同一时间轴，播放和即时回放继续。另补上一批 #521 错误提示的十种翻译。

本轮使用 `E:/项目/Veyra/build/stability-next-20261213` 和 `E:/项目/Veyra/{tmp,tests,logs,reports,test-packages}/fullscreen-rec-20261215`。以下脚本在该任务的 tmp 目录，从隔离源码树执行。[查看实测页面、浮窗截图、MP4 和逐帧数据](file:///E:/项目/Veyra/reports/fullscreen-rec-20261215/index.html)。

- `build.cmd veyra_qml_ui veyra_qml_quick_tests veyra_replay_buffer_tests`、`build.cmd veyra_record_multipass_pref_tests veyra_record_overlay_gpu_tests` 使用 Release、并发 2。初次增量链接时 LiveRecorder 对象文件早于新接口实现，重建后通过。录制时间和回放单测 51 项、偏好 68 项、SDR/HDR 字幕与 HUD 合成 43 项通过，D3D12 调试层 0 错误。日志为 `recording-grid.log`、`rec-pref.txt`、`gpu-hud.txt`。
- `python fixture.py` 生成 1280×720、30 fps 编号片源和连续扫频音。用 `python live.py <场景>` 在独立测试包副本加载 QtTest，通过 F8 和鼠标事件驱动全屏窗口，保持录入 HUD 选项开启。用 `python analyze.py <场景>` 解码音画，`CHECK=1` 检查音轨、编号跨越暂停段、帧时间、计时与单文件。初次测试路径缺少录制子目录，已在测试启动前创建。首版 cfr02 恢复处有约 35 ms 静音，原因为 WASAPI 已提前送出恢复后才播放的样本。现按实际播放时间保留尚未播出的有界音频，恢复时剪掉暂停区间。复测恢复处未检出连续 10 ms 静音。
- 通过的八组为 `cfr03`、`vfr03`、`cfr-end`、`vfr-end`、`vfr-leave-final`、`cfr-twice-mic-replay`、`mf-vfr`、`cfr-vfg`。每组一个 MP4。两次暂停时即时回放从 4 到 8 秒、11 到 15 秒，手动录制计时及编码帧数保持，麦克风独立轨使用内置 2 kHz 测试音。VFG 2× 保持启用，按 60 fps 编码 318 帧。日志 `live-*-events.json`、`live-*-decode.json`，原始应用日志和截图在各测试目录。`python page.py` 对 1,345 帧逐帧比较中央 400×160 区域和同帧左侧背景，Y、U、V 最大差值均为 0。`node checkreport.cjs <报告目录>` 检查八组切换和文件引用。
- Qt 窗口测试改用与应用一致的 Window 宿主并等到完成绘制后发事件。`python quick.py` 401 项通过，0 失败，按条件跳过 2 项。`python menutest.py` 在软件渲染与专用截图目录下覆盖两项，15 项通过。为缺少录制状态的专业页测试替身补齐空值保护后，`python pro.py` 复测相关 19 项通过，并重新实测退出全屏继续录制。见 `quick.out`、`quick-software-menu.out`、`pro.out`。`python scripts/i18n/extract.py --check` 检查 4,955 条，新增缺失和占位错误均为 0。
- `python stage.py` 和 `python boot.py` 验证 NVIDIA、AMD 两个本地便携包各 171 个着色器、运行库清单和独立启动。Windows 11、RTX 5070 实测 NVENC 和 Media Foundation 的 NVIDIA H.264 编码器。未测 AMD 独显、实体麦克风或第三方录屏工具。测试驱动仅在副本，交付包不含测试驱动。未合并、推送或发布。

## 2026-12-14　2.2.6 本地候选第二批

在 `codex/stability-next-20261213` 的第一批本地候选 `079b7f62` 上继续，保留 2.2.5 基线。未合并、推送或发布。原帖及三个 PR 仍开放。输出根目录 `E:/项目/Veyra`，复用 `build/stability-next-20261213`。本轮脚本、日志、测试、[网页报告](file:///E:/项目/Veyra/reports/stability-second-20261214/index.html) 和两个本地便携目录分别在 `tmp`、`logs`、`tests`、`reports`、`test-packages` 下的 `stability-second-20261214` 子目录。

- [#521](https://github.com/Likely7/Veyra-NRVideo/issues/521) 和[补充讨论](https://github.com/Likely7/Veyra-NRVideo/issues/521#issuecomment-7516843207)。播放器实际复现界面仍显示第 4 档、引擎拒绝 revision 15 并恢复原参数。活动防闪烁档位参与重建判断，校正接管和未启用的档位不单独触发重建。多层设置按层送入 GPU。预设 v35、会话 v30 保存每层策略和节点编辑稿，按需升级到 `.nr-af`，保留旧文件及长路径 `.compact`。只加载处理链时保留当前 VFG 分辨率，实测消除了 864p 回落到 540p 的连带变化。
- `python live521.py t4`、`python restored4.py` 和 `python ui521.py ship` 在本地包副本用测试计时器驱动 QML 接口。用 1440p30 SDR 文件模拟原帖画面，视频降噪、RTX 50 原版 NR 0.70、2×2 光流、RTX Video SR 去模糊、色彩与 VFG 中档 2× 同时启用。初次运行第 2 档切到 4，重开播放器验证 4 → 2 → 4，三次重建耗时 809.561、815.571、810.203 ms，VFG 始终为 864p。另用四次启动验证列表及节点预设。未复现原帖圆刚采集卡的 60 转 30 环境。
- `python nrroute.py old size pkgNVIDIA pkgAMD` 对比原着色器、只修正尺寸类型和两套包的最终着色器。“保留纹理”半尺寸贴图按无符号整数读取，降采样和全尺寸使用同一种感知亮度。亮度跳变平滑通过数从 0/4、1/4 到两台适配器各 4/4。交替纹理、重置、旧高光排除及 D3D12 调试层均通过。RTX 5070 默认 Flow 的 168 帧全图指纹与改前相同。详见报告目录 `nr.json`。
- [#594](https://github.com/Likely7/Veyra-NRVideo/pull/594) 采用 NanChen042 的 `19d000f48050c3ece1996e26124a9e7187c893e7`。Qt 鼠标点击复现选卡按钮销毁后的 ReferenceError。修复后两张模拟卡反序重开、单实体卡与虚拟设备混排通过。未接入两张实体卡。
- [#629](https://github.com/Likely7/Veyra-NRVideo/pull/629) 采用 CodyKoInABox 的 `687a0806716d9f2c4ff0ded5c76d59acded68d6a`。两模块只散列 QML、JS、MJS、qmldir，验证同大小代码变更失效。运行 `python finalchecks.py ui startup`，NVIDIA 两版各首次独立配置 1 次、交替热启动 5 次。缓存检查中位数 204.2 → 19.8 ms，窗口就绪 1171.4 → 1002.7 ms。AMD 包也完成启动检查。见 `startup.json`。
- [#630](https://github.com/Likely7/Veyra-NRVideo/pull/630) 适配 CodyKoInABox 的 `12bfcd7709b12dd65efa29b7303bf9b8e9e8d17a`，保留无标记及左对齐原有计算。YUY2、UYVY、YVYU 的 6 组居中输入最大误差从 22 降至 1 个 8 位色阶。RTX 5070 和 AMD Radeon 核显各 20 组 GPU 对照通过，NVIDIA 14 组控制样本与旧版逐字节相同。`python ab.py` 交替测 7 轮，每轮预热 30 帧、统计 150 帧，1080p 色度转换中位耗时增量最大 5.92 微秒。见 `gpu.json`。HDR、原帧及 VFG 近黑阶另测通过。
- `python hw.py` 调用 `veyra_capture_tests.exe --rate-test capture:0:0:-1 60`。UHD Video 1 协商 1080p60 YUY2，驱动未标记色度位置。重连前后回调为 1.496 / 1.493 fps，实卡满帧检查失败，见 `hw-1080p60-yuy2.txt`。缺少稳定有效信号及居中标记实卡，无法报告实卡画面或端到端延迟收益。
- 在隔离环境运行 `build.cmd` 调用 Release CMake/Ninja、`python finalchecks.py pkg verify`、`python verify.py candidate presets chain`、`python quick.py` 和 `python menutest.py`。19 组针对性检查通过，预设 758 项通过，Qt Quick 397 项通过、0 失败、2 项按条件跳过，用软件渲染和专用截图目录补跑菜单套件 15 项均通过。重建最终包后再次执行 `python finalchecks.py pkg`，两包各核对 171 个着色器及运行库清单。使用 AMD 核显做 GPU 功能检查，未测 AMD 独显。
- `python display.py`、`python analyze.py` 在 144 Hz 固定刷新下用 4K30 文件模拟采集，关闭丝滑，VFG 高档 2×，NR 关闭。第一轮旧测试副本缺少 VFG 运行目录，检测到回退并剔除。补齐相同的运行库后做正序、反序和最终构建复测，每轮 34 秒，均约 59.95–59.96 fps。模拟原帧到达至 DXGI 显示事件的 P95 变化为 +0.168、+0.141、−0.784 ms，未见一致降低。独立的 DLSS 与 VFG 节奏检查各两组，每组 224 原帧、223 生成帧。诊断数据与逐轮统计见 `pacing.json`，汇总及本地链接检查使用 `python finalreport.py`。

## 2026-12-13　2.2.6 本地候选与 2.2.5 对照

分支 `codex/stability-next-20261213` 从 `nrvideo/main` 的 `a9d5e0ba` 分出。与 v2.2.5 的产品代码相同。未合并、推送或发布。工作树为 `C:/Users/123/.codex/worktrees/veyra-next-20261213/Veyra`。本轮输出在 `E:/项目/Veyra`，分别为 `build/stability-next-20261213`、`tmp/stability-next-20261213`、`tests/stability-next-20261213`、`logs/stability-next-20261213`、`reports/stability-next-20261213/index.html` 和 `test-packages/stability-next-20261213`。

- #671 删除开场音乐、设置及包内资产，三套动画独立计时。#607 停止按新包清单删除未知文件，旧文件仅在归属、大小、SHA-256和路径安全检查匹配时清理。40 项回归及实包中的 ReShade 和同名替换文件保留检查通过。
- #508 用 v2.2.2 更新器与正式 2.2.5 ZIP 复现 `invalid-package-layout`。更新包使用单份 `versions/版本号`，启动器处理全新解压，缩短 Qt 插件路径。运行 `python finalpkg.py f2`，2.2.2 和 2.2.5 两代更新器 × 两种 GPU 的离线升级四组、两个长目录、首次解压、2.2.5 切换与回滚通过。测试以临时公钥重编标签更新器，旧 UI 发出更新退出码由夹具模拟，候选使用正常构建的更新器。详见本轮日志 `package-f2.txt`。
- #670 采集配置按名保存、恢复、覆盖和删除，按设备和格式身份重验。模拟双卡重排和 SDR/HDR 切换通过。#660 将枚举、格式和多声道查询置于短时子进程。模拟查询进程访问冲突后主界面可用。HWS UHD Video 1 实机 1,408 种格式，重复查询 10 次成功。实包副本经测试触发器执行恢复、连接和停止。1080p、1440p、4K 仍是无信号提示，速率检查约 1.5–2 fps、PCM 为零，实卡 60 fps、音画和恢复未通过验收。厂商实际驱动打开路径及双卡环境需复测。
- #634 模拟窗口移动结束标记残留，修复后全屏缓冲由 1280×720 恢复为 2560×1440。#604 选取本地 `b61e188c` 中与自动 HUD 范围有关的改动，RTX 5070 停止运动后误锁 3,780 → 0，四角保护 1,920 / 1,920。中央固定 HUD 的自动保护范围相应缩小。实际游戏录像与测试图分开评估。
- 适配 #664（cachememoney，`4b73cba7`）与 #627（CodyKoInABox，`a9a97840`）。连续调时不清空图像历史，真正断流仍重置。四组 VFG / DLSS 节奏用例各 224 原帧、223 生成帧。空闲与驱动等待可唤醒，模拟驱动无限阻塞时停止耗时 77 ms，之后文件播放正常。
- 适配 #675（BoldWinds，`49799f58`），DirectMLX 头及 MIT 许可见 `third_party/directmlx`。AMD Radeon 核显 4K 3× 高档每对原帧 GPU 中位数 703.16 → 604.57 ms，中档约 350 ms，均达不到实时。2× / 3× 画质对照通过，缺文件及初始化失败回退 ORT 通过。还缺 AMD 独显实测。
- 临时目录的 `configure.cmd`、`fixrsp.py`、`build.cmd` 使用 Release、MSVC、Ninja 并发 2，修正中文路径链接响应文件编码。两种标准便携目录分别核对 52 / 686 项运行文件和 171 个着色器，独立副本实际启动通过。运行 `python qa2.py unit qt` 和 `python realhud.py` 等专项测试。修正遥测数值在阈值附近快速交替时停止刷新，专项 8 轮通过。完整 QML 393 通过、0 失败、2 跳过，菜单截图专项 15 通过。虚拟 60 Hz 36 秒通过，真丢帧和连续多重重复计数均为零。
- 播放器以异步日志运行，原节奏测试程序却在播放线程同步写逐帧日志。最早 15 轮短测中，4K 回放反序候选一轮 P95 为 67.23 ms，另两轮复测为 41.71 / 41.68 ms。补做正反两组各 120 秒，两版都出现长间隔，最差为 750.03 / 805.59 ms。部分停顿落在相邻的两条逐帧日志之间。测试程序改用与播放器一致的异步写入，2.2.5 基线测试也作等同改动。前 19 轮同步写日志结果完整保留。
- 运行 `python asyncpair.py`、`python evidence.py`、`python checkreport.py`。RTX 5070、144 Hz、丝滑及帧修复关闭，按原帧抵达到 DXGI 显示事件计时，窗口采集 60 不补帧 P95 为 6.407 → 6.419 ms，窗口 30 高档 2× 为 41.092 → 41.085 ms，4K30 软件解码模拟采集高档 2× 各 120 秒为 41.721 → 41.448 ms。候选 4K 稳态 6,986 次提交全部对应到显示记录，最长间隔 20.835 ms。六轮均无超 30 ms 间隔及生成后过期。未重现同步日志时的长停顿，尚未锁定全部原因。PresentMon 跟踪权限不足，未测 HDMI 到屏幕的物理延迟，未完成 G-SYNC 和定刷各十分钟。仅供内测。
- 报告校验覆盖 25 组对照、10 条修复和本地链接。可从同目录 `evidence.json` 追溯到 `tests/stability-next-20261213/play-*/aligned.csv`。临时签名密钥、离线签名包、解压副本和中间像素文件清单见本轮日志 `scratch-cleanup.json`。后续若需重跑，先从正式 2.2.5 包恢复测试基线目录并重建节奏对照程序。

## 2026-12-09 新增 IPTV M3U / M3U8 播放列表完整导入与频道播放支持（本地 `main`，未推送 / 未发版）

针对 IPTV 社区用户对 M3U / M3U8 播放列表导入、分组选台与快捷切台的需求，在 `main` 上完成从解析层、模型持久化、桥接层到 QML 界面与 10 语词库的全链路实现与端到端实流验证：
1. **高兼容 M3U / M3U8 解析器与 HLS 自动分流（`include/veyra/media/M3uPlaylist.h`、`src/media/M3uPlaylist.cpp`）**：
   - 自动区分 **HLS 媒体流 / 主播放列表**（`#EXT-X-TARGETDURATION` / `#EXT-X-STREAM-INF` / `#EXT-X-MEDIA-SEQUENCE` 等 → 交由 FFmpeg 直接拉流播放）与 **IPTV 频道表**（`#EXTINF:` / `#EXTGRP:` → 批量导入播放列表），同时识别非 `.m3u` 后缀的常见 IPTV 订阅链接（如 `get.php?type=m3u_plus`）。
   - 支持 UTF-8 / BOM 与 Windows GB18030/GBK 编码回退、`#EXTINF` 带引号逗号属性（`tvg-id` / `tvg-name` / `tvg-logo` / `group-title`）、`#EXTGRP`、`#EXTVLCOPT:http-user-agent`/`http-referrer`、`#KODIPROP:inputstream.adaptive.stream_headers`、Kodi 管道语法（`url|User-Agent=...&Referer=...`）、`http`/`https`/`rtsp`/`rtp`/`udp` 与相对地址解析；远程清单严格禁止引用 `file://` 或本地磁盘路径，并对 HTTP 头做 CRLF 注入清洗。
2. **播放列表模型与隐私加密持久化（`include/veyra/ui/PlaylistModel.h`、`src/ui/PlaylistModel.cpp`、`include/veyra/ui/NetworkHistory.h`、`src/base/NetworkHistory.cpp`）**：
   - 扩展 `PlaylistModel` 支持 `entryGroup` / `entrySubtitle`、`groups` / `activeGroup` 分组筛选、`m3uSources` 订阅源管理（按源一键刷新替换与移除）、以及本地 `.m3u`/`.m3u8` 文件后台线程解析（目录递归扫描保持原媒体过滤不变）。
   - 手动切台（`next()` / `previous()`、`PgUp`/`PgDown` 与播放栏按钮）支持网络频道并在激活分组内循环/顺序切台；`advanceAfterEnd()` 保持原有本地自动续播约束，避免 IPTV 直播流断流误跳台。
   - 抽取共用 Windows DPAPI 加解密工具 `protectSecretText` / `restoreSecretText`，所有落盘的网络频道地址、每频道自定义 `User-Agent`/`Referer`/请求头以及远程 M3U 订阅链接均经 DPAPI 加密写入 `playlist.v1.json`，磁盘零明文泄露。
3. **桥接层异步拉取与每频道请求头透传（`src/ui/bridge/M3uImport.cpp`、`src/ui/bridge/Playback.cpp`、`src/ui/QmlPlayerBridge.cpp`）**：
   - 统一接入打开文件对话框、添加文件对话框、拖放、`openPath` 与 `openNetworkAddress`（含 16 MiB 体积上限、超时中止、非文本/二进制流无缝回退直连播放、以及析构时安全中止在途网络请求）。
   - `openDirectPath` 自动读取当前频道标题（`sourceName` / `sourceTitle` 显示频道名）并将每频道 `userAgent` 与 `requestHeaders` 注入 `OpenOptions::network`，非网络源或无头频道严格清零防止跨频道头泄露。
4. **QML 界面与 10 语本地化（`qml/Veyra/PlaylistWindow.qml`、`NetworkSourceDialog.qml`、`Main.qml`、`ProPage.qml`、`CineBar.qml`、`DialogTextField.qml`、`i18n/catalog.json`）**：
   - `PlaylistWindow` 新增 `M3U` 菜单（导入本地文件、内嵌网址导入条、已导入频道源一键刷新/移除）、自动显示的频道分组筛选器（`全部分组` + 各分组计数）、按频道名/分组搜索及网络频道副标题显示；`NetworkSourceDialog` 增加「导入本地 M3U」入口与自动识别提示；`ProPage` / `CineBar` 在多频道 IPTV 播放时显示「上一频道 / 下一频道」切台按钮；同步 10 语词表（`4,980` 条 0 缺译）。
5. **实测验证（RTX 5070）**：
   - `veyra_m3u_playlist_tests`：35/35 PASS（HLS 分流、GBK、引号逗号属性、`#EXTVLCOPT`、`#KODIPROP`、Kodi 管道头、相对路径、远程 `file://` 拦截、CRLF 清洗）。
   - `veyra_playlist_tests`：1,680 断言 0 失败（含本地 M3U 导入、分组过滤、DPAPI 密文落盘核查、分组切台、源刷新与移除及既有历史兼容断言）。
   - `veyra_playlist_window_tests`：72 断言 0 失败 / 0 QML 警告（含真实窗口拖入 `.m3u8` 显示分组栏与完整 `Main.qml` 壳层验证）。
   - `veyra_qml_quick_tests`：**398 passed, 0 failed, 1 skipped**（含新增 `tst_m3u_playlist_ui.qml`）。
   - `scripts/i18n/extract.py --check` & `veyra_ui_i18n_tests`：10 语 4,980 条 0 失败；`ctest -R veyra_live_timing`：1/1 PASS。
   - **真实 HTTP 端到端实流验收（`veyra_playlist_window_tests --m3u-e2e` + 本地多线程 HTTP 服务 + FFmpeg MPEG-TS + D3D12 上屏）**：16/16 PASS——远程 `/iptv.m3u8` 自动识别导入 2 频道并携带强制校验的 `User-Agent: VeyraIPTV/2.0` + `Referer: https://iptv.local/ref` 成功拉流上屏 ≥10 帧（`ch1_200=1 / ch1_403=0`）、`playAdjacentTrack(1)` 切至频道 2 上屏 ≥10 帧且零头泄露（`header_leaks=0`）、打开 `/hls/index.m3u8` 自动识别为 HLS 直连 FFmpeg 拉取 `seg0.ts` 上屏 ≥10 帧且不污染频道列表。

## 2026-12-08 修复固定 HUD 保护（`HudLock`）站立误锁撕裂/地图干扰并优化字幕防拖影（`SubtitleHold`）闪现（本地 `main`，未推送 / 未发版）

针对用户实测反馈（固定 HUD 保护全屏检测在站立不动时误将树木/建筑/角色锁为 HUD 导致起步撕裂闪烁、需收窄至画面四角并保地图不受影响，以及部分字幕过渡仍有闪现），核对 `C:\Users\123\Videos\Veyra` 全部 23 个文件帧率（剔除 12 个已补至 40–120 fps 的成片，仅取 11 个真实 24–30 fps 原始视频并构造静止→移动树林压测片）在 RTX 5070 上完成根因排查、修复与逐帧实拍验收：
1. **固定 HUD 保护四角隔离 + 站立防误锁重构（`HudLockWeight.hlsli` / `HudLockUpdate.hlsl` / `HudLockMask.hlsl` / `HudLockDynamic.hlsl` / `HudLock.cpp`）**：
   - 将静态 HUD 锁定与全效果排除（`EffectExclusion`）严格限定至画面四角（左上/右上 `32%×30%`、左下/右下 `28%×34%`），动态 HUD 限缩至顶/左/右 `28%` 外周（中心玩法区、全屏平移缩放地图内区与底部居中字幕区 100% 不再被 HUD 锁定干涉）；区域外在 `HudLockUpdate` 直接早退清零，4K 静态 HUD 耗时由 `1.147 ms` 降至 **`0.972 ms`（`update 0.840 / compose 0.132 ms`）**。
   - 重写运动见证凭证 `s.w`：用 **6 点局部 + 6 点朝向屏幕中心的内探扇形**（HDR10 PQ `0.028` / SDR `0.035`，需 `moveHits >= 3 && worldHits >= 1`）替换旧版 8 点单像素 `max` 棘轮，取消 `s.w < 0.85` 停止重测锁存并改为三态衰减（纯静止 2 帧快衰 `0.80×` 解除补帧前预擦除、零散树叶抖动不从 0 累积、慢速 HDR 步行保稳 `0.96×`），同时加快抖动/起步释放（`kStill=0.022 / kJitter=0.038 / kMove=0.055`，`isJitter` 立即衰减 `0.72×/0.70×`），消除站立→移动首帧非对称预擦除撕裂。
2. **字幕防拖影（`SubtitleHold`）残余闪现与白底黑边优化（`SubtitleHoldRule.h` / `PushOverlay.hlsl` / `PushOverlayFill.hlsl` / `PushOverlayCompose.hlsl` / `SubtitleHold.cpp` / `VfgBackend` / `VfgAmdDmlBackend` / `EnhanceGraph.cpp`）**：
   - `subtitleZoneFor` 扩展至 `576/2160` + `1.5%` 底距，移除 Stage 0 底边 `4×` 外延并将 `prevMovingCount` 改为 `before - now >= 0.035` + 下探收窄至 `2*s` 块，避免底部淡入目标提示（如 `将飞机滑行至水面`、`跟随狱警`）误杀上方新出现对白；修复 4K 冷启动行尾扫描窗盲区（`radX = 3*s`）与 scRGB 感知比较；加固 Stage 3 `7×5` 刚性拒判保护已确认静态字幕。
   - 新增白底白字首帧轮廓出现检测（`outlineAppearedInPrev`）及纯黑描边首帧捕获（`crispState = 1.6`，`luma <= 0.14 && flank >= 0.52 && drop >= 0.25`），`PushOverlayFill.hlsl` 外扩 1 px 跳过描边抗锯齿边缘并在亮背景多数下剔除 `< 0.15` 纯黑离群射线，彻底消除白色驾驶舱支柱上的黑边星芒闪现（`字幕.mp4 k=28`）；Stage 5 仅在邻近存在移动世界 UI 时才降级 tentative 掩码（修复 1 帧上移后消失的字幕碎裂 `多字幕.mp4 f886->887`），并在 `VfgBackend` / `VfgAmdDmlBackend` 新增 `refreshInputRegion()` 将 Stage 5 修正后的 `prev` 字幕区同步回 VFG 已锁存输入缓冲。
3. **验证（RTX 5070，全部开启 D3D12 调试层 + 真实 30 fps 4K HDR10 / 1080p SDR / 1440p SDR 视频逐帧目视对比）**：
   - **自动化测试**：`veyra_hud_lock_gpu_tests` 0 失败 / 0 D3D12 错误（四角 HUD `1920/1920`、中心静态干扰 `2240/2240` 零误锁、新增 `testStandingStillNoFalseLock` 孤立树叶抖动与停步后均 `lockedGen=0 / preInpainted=0`，动态 HUD SDR/scRGB/HDR10/锚点全过）；`veyra_repair_fg_tests` 5 组 `exclusion-hud-scope*`（含 DirectML+HLSL 与 Native CUDA 双 VFG 后端）全过 `pass=1, debugErrors=0`；`veyra_live_timing_tests` 全通过。
   - **真实 30 fps 视频三开关全开（`--hud-lock --dynamic-hud --subtitle-hold`，VFG 高 2×）对比**：
     - 站立不动树林人物（`Veyra-2026-11-30-090525.mp4`，4K HDR10）：中心误锁 `>50 px` 帧由 **443/843 (52.6%) → 1/843**，树干/人物肩背 0 误锁；
     - 静止 2s→移动树林建筑压测（`still_then_move_trees.mp4`，4K HDR10）：中心误锁由 **16/118 → 0/118**，起步首帧 0 撕裂；
     - 全屏缩放平移地图（`地图.mp4`，4K HDR10）：中心误锁由 **253/444 (57.0%) → 3/444**，地图路网内区无损且四角 UI 正常保护；
     - 真四角 HUD + 慢步移动（`e61c4a0e...raw.mp4`，4K HDR10）：右下角 HUD 静态边缘抖动 `OFF 7.58%` → 修复后 **`3.12%`**（与原版 `2.96%` 持平，半透明分割线与按键锐利），摩托左下角小地图（`Veyra-2026-12-07-014656.mp4`）保持 `2.22%`；1440p SDR 加油站树林（`Veyra-2026-11-27-111000.mp4`）与关闭组差值落在编码噪声内；
     - `字幕.mp4`（4K HDR10，DirectML 与 Native CUDA 双后端）：`k=28` 白支柱 `1376 → 545–556 px`（`max 93 → 40.7`，1:1 放大纯白无痕），`k=193` **`1834 → 316–353 px`**（`max 22`），`k=331` **`2530 → 610–617 px`**，`k=373` **`1060 → 242–254 px`**，`k=410` **`2398 → 1122–1143 px`**，12 处转场肉眼全部干净；
     - `多字幕.mp4`（1080p SDR，107 处字幕转场）：严格字幕字形重影 `>=15%` 由 `1/107`（`f1800` 17.9%）降至 **`0/107`**（`f1800` → 2.8%，`f282` 白 T 恤/`f886` 1 帧上移消失/`f887` 底部淡入同步弹出均 100% 清晰无闪现）。

## 2026-12-08 修复 2.2.5 升级用户 NVIDIA 显卡自动降频导致 GPU 耗时飙升 1.5–1.8×（本地 `main`，未推送 / 未发版）

排查多名 NVIDIA 老版本用户升级至 2.2.5 后运行 ~5 秒 GPU 处理耗时整体飙升 1.5–1.8×（如 RTX 5060 实机日志 `SR 5.5→9.9 ms`、`VFG Med 2× 5.15→7.8–8.4 ms`、`Blit 0.30→0.54 ms`、`gpuReadyP95 11.6→18.8 ms`，远程桌面连接时恢复正常、断开 1 秒后再次飙升）的根因并完成全自动修复：① **根因确认**：`v2.1.9–v2.2.4` 默认「自动同步」均调用 `Present(0, 0)`，而 `v2.2.5` 为实现 60/120 Hz 零丢帧与 G-SYNC 稳帧（`DisplayLockedPacing` `keepSlot` 与 `vrrSyncWanted`）在开启补帧后改为 `Present(1, 0)`，30→60 补帧约 35% GPU 占空比叠加工位间隔触发 NVIDIA 默认「正常 / 最佳功率」PowerMizer 约 3–5 秒迟滞降频（远控连着时 NVENC 额外负载阻止降频），且 2.2.5 改为纯便携包 `<root>\app\veyra_qml_ui.exe` 新路径导致用户先前在 NVIDIA 控制面板里针对旧路径配置的「最高性能优先」失效；② **无感全自动修复（不回退 `Present(1,0)` / `DisplayLockedPacing`）**：新增无外部依赖的 `include/veyra/base/NvidiaPowerProfile.h`，仅通过 `System32\nvapi64.dll`（`LOAD_LIBRARY_SEARCH_SYSTEM32`）为当前规范化完整路径创建或更新独立单程序 NVAPI DRS 配置 `Veyra - <normalized_exe>`，仅设置 `PREFERRED_PSTATE_ID (0x1057EB71) = PREFERRED_PSTATE_PREFER_MAX (1)`（实测 Win11 非管理员即可保存 `rc=0`）；严格保护全局/预定义/共享/纯文件名配置不写入，已存在用户手动本地覆盖（如用户主动在 NVCP 设为最佳功率）时静默保留（`user-override-preserved`），支持 `VEYRA_NO_NVIDIA_POWER_PROFILE=1` 退回开关，非 NVIDIA 显卡无 `nvapi64.dll` 时 <0.1 ms 静默跳过，与 `NvidiaVrrProfile.cpp` / `NvidiaVrrProfileController` 双向兼容共用同一独立配置；③ **双入口零重启首次启动即生效**：在 `apps/veyra-portable/Launcher.cpp` 拉起 `veyra_qml_ui.exe` 之前调用（跳过 `--portable-update-probe`），并在 `apps/veyra-qml/main.cpp` 日志就绪后、任何 `D3D12CreateDevice` 与 `NvidiaVrrProfileController` 后台线程启动之前调用并记录 `[gpu-power-profile]` 诊断日志；④ **验证（RTX 5070 / 驱动 621.47 / Win11 非管理员）**：`veyra_nvidia_power_profile_tests` 25/25、`veyra_vrr_profile_tests` 62/62、`veyra_portable_cleanup_tests` 33/0、`ctest -R "veyra_live_timing|veyra_nvidia_power_profile"` 2/2 PASS；RTX 5070 真实 `Veyra.exe` 与直启 `veyra_qml_ui.exe` 实机端到端 4 项验证（含中文路径 `实测路径` 首次启动、`veyra_vrr_profile_tests --inspect` 确认 `isolated=1`、NVCP 手动 `optimal-power(5)` 保留、实机 30→60 中档 DirectML VFG `Present(1,0)` 35–38% 负载 A/B 对照）全部通过：关闭时核心频率由 2790 降至 **2460–2542 MHz（中位 2490 MHz）**（独立回放探针下甚至跌入 **P5 / 1957 MHz**），开启后便携 `Veyra.exe` 首次启动即锁 **2767–2805 MHz（中位 2782 MHz / P0）**、直启 `veyra_qml_ui.exe` 首次启动亦锁 **2760–2820 MHz（中位 2775 MHz / P0）**，实测临时 DRS 配置均已清理确认（`rc=-166`）。

## 2026-12-07 2.2.5 发布补强：覆盖残留与私有脏缓存自动清理、录制/回放/虚拟摄像机双层后置合成与完整四库电台字幕打包（本地 `main`，未推送 / 未发版）

按用户复查反馈补齐三项核心能力并重打 4 个 2.2.5 便携压缩包：① **覆盖安装残留自动清理与跨版本私有脏缓存清理**：新增 `include/veyra/base/PortableCleanup.h` 与 `include/veyra/ui/StartupCacheCleanup.h`，`Launcher.cpp` 启动前按 `app/package-manifest.json` 严格白名单（校验版本/风味/条目数≥50/`veyra_qml_ui.exe` 精确体积）删除 `app/` 内旧版覆盖遗留的过期 DLL/着色器/QML 及 Layout v1 `versions/*` 目录与根 `d3dcompiler_47.dll`，自动将 2.2.4 升级后可能遗留在 `rollback/GameSub/` 的字幕库迁回根目录 `GameSub/`，保护 `runtime_local/`、`logs/`、`GameSub/`、`rollback/` 不受影响；`apps/veyra-qml/main.cpp` 在版本/清单变化后首次启动自动清理私有 `cache/ngx/` 与 `GameSub/__pycache__`（`.pyc`/Numba `.nbc`/`.nbi`），`QmlDiskCache` 将 `GameSub/ui/` 纳入缓存哈希，严禁触碰系统/驱动全局 `DXCache`/`ComputeCache`；② **录制 / 即时回放 / 虚拟摄像机后置双层字幕与全 HUD 默认合成（零干扰补帧）**：升级 `shaders/RgbToNv12.hlsl`（`RecordHudNv12.dxil`）支持 Layer 0 经典字幕/实时翻译与 Layer 1 GameSub HUD（电台/音乐歌词/NPC/警频 HUD）双纹理归一化矩形线性混合（SDR & HDR10 PQ 203-nit，普通 `RgbToNv12.dxil` 零改动），`LiveRecorder`（手动录制 + 即时回放）与 `VirtualCamera` 统一共享 `EngineController::captureOverlays()` 且严格在 `PresentCaptureFanout`（所有 NR/SR/光流/补帧之后）执行，`recordGameSubHud` 与 `virtualCameraSubtitles` 默认改为开启并同步 10 语词表（`4,947` 条 0 缺译）；③ **完整四库电台字幕包**：下载并逐一 SHA-256 校验 `liusihang/Veyra-LocalizationPlus` `localizationplus-db-2026.12.7` 全套四库（电台/播客、音乐歌词、NPC v5、警频情报），补齐 `zstandard==0.25.0`、`numba==0.68.1`、`llvmlite==0.50.0`、`llvmlite.libs`、`pyaudiowpatch` 与双原生加速 DLL，统一打包至便携根目录 `<prefix>/GameSub/`（位于 `app/` 之外，首次启动由 `Launcher.cpp::prepareGameSub()` 自动展开，后续通过内置更新器升级标准版时完整保留）。验证：`veyra_portable_cleanup_tests` 33/0、`veyra_qml_cache_tests` PASS、RTX 5070 调试层 `veyra_record_overlay_gpu_tests` 43/0（SDR + HDR10 双层合成，0 D3D12 错误）、`veyra_gpu_overlay_tests` 109/0、`veyra_virtualcam_gpu_tests` 596/0、`veyra_record_multipass_pref_tests` 68/0、`ctest -R veyra_live_timing` 1/1 PASS、`scripts/i18n/extract.py --check` & `veyra_ui_i18n_tests` 0 失败、`veyra_qml_quick_tests` **393/0/1**，`claude/vfg-smooth-20261206` 与 `claude/vfg-border-20261207` 受保护文件保持 0 字节偏差。

## 2026-12-07 2.2.5 全分支整合合入 `main` 与四包便携 ZIP 测试构建（本地 `main`，未推送 / 未发版）

按用户要求完成全分支整合、上游电台字幕更新合并与 2.2.5 便携压缩包构建（不打 EXE 安装器、不推送/不发版）：① **补帧与送显节奏最高优先级零干扰保留**：以 `claude/vfg-smooth-20261206`（`12dbba2e`）为基座，逐文件校验 `DisplayLockedPacing.h`、`CudaSliceGuard.h`、`DeadlineWait.h`、`ScanoutTelemetry.h`、`HudLock*`、`PushOverlay*`、`EffectExclusion.hlsl`、`FileColorOverride.h`、`VTag.qml`、`ProDisplayPanel.qml` 均保持 0 字节偏差；外科式剔除 `1ba7c261` 中的旧 `HudLock`/`SubtitleHold`/`VfgAmd*` 片段及 `0333a683` 中默认强制全屏 HDR10 退出独立翻转的 `#524` 区域（改为 `VEYRA_HDR_FULLSCREEN_COMPOSED=1` 按需开启），并修复 `Preferences.cpp` 在默认 `gpuPriorityMode() == "realtime"` 下误判 `"auto"` 的缺陷；② **合入 VFG 性能优化版边缘白边修复与 PR/P0 整合**：合入 `claude/vfg-border-20261207`（`1a6e49dd`，`VfgAmdFinalMerge.hlsl`/`VfgAmdMedFinalWarp.hlsl` 0 字节偏差）与 `antigravity/github-pr-p0-20261206` 全部干净 PR/P0 修复（DoVi P7 EL 上采样、HDR 内容峰值检测 #549、RTX 40 2× DLSS-G 性能模式、RTX 3050 VFG #557、DLAA `hasBaseFlow_` #568、`NrTemporalReduce` 回退 #521、忙销毁 UAF #169、可自定义增强热键、PS5/Xbox/DirectShow/节点平移等）；③ **D3D12 交换链内字幕管线 + 上游 `Veyra-LocalizationPlus` `dev-26.12.7`（`6abd883d`）更新**：合入 `antigravity/localizationplus-gamesub-20261206`（`5b1b69aa`）并三方合并上游 `dev-26.12.7` 12 文件（歌词邻句单行/60% 缩比、长句续行排版、短空档连续性），全程保持 D3D12 交换链内 GPU 合成（保留 4K 脏行优化与内置字幕 `offsetMs` 修正），并修复上游 `stage_runtime.py` 漏打 `llvmlite.libs` 导致嵌入式 Python 导入 `numba`/`llvmlite` 失败的缺陷；④ **全量构建与实测回归**：2.2.5 全特性 Release 构建 0 错误（全部生产二进制 PE `2.2.5` + 147 个 DXIL + `gamesub_compat.dll`/`gs_stream_native.dll`），回归全绿：`ctest -R veyra_live_timing` 1/1、`veyra_vfg_settings_tests` 711/0、`veyra_hud_lock_gpu_tests` 0 失败、`veyra_repair_fg_tests`（`border` 0 失败、`exclusion`、`exclusion-hud-scope-dynamic` `pass=1`、`exclusion-subtitle-hdr-vfg3x` `pass=1`）、`veyra_vfg_amd_dml_tests`（RTX 5070 + AMD Radeon 高档 105/0、中档 107/0）、`veyra_gpu_overlay_tests` 109/0、`veyra_hdr_color_tests`、`veyra_dovi_el_upsample_tests`、`veyra_content_peak_tests`、`veyra_dlssg_lite_policy_tests`、`veyra_effect_chain_tests`、`veyra_frame_pacing_repair_tests`、`veyra_subtitle_text_tests --timeline` 13/0、`veyra_subtitle_overlay_tests`、`veyra_gamesub_host_tests`、`veyra_gamesub_paths_tests` 8/8、`veyra_video_overlay_layout_tests` 21/21、`veyra_hotkey_cycle_tests` 17/0、`veyra_enhancement_hotkey_tests` 90/0（0 QML 警告）、`veyra_record_multipass_pref_tests` 68/0、`scripts/i18n/extract.py --check`（4,947 条 10 语 0 缺译）与 `veyra_ui_i18n_tests` 0 失败、`veyra_qml_quick_tests` **393/0/1**、GameSub 嵌入式 Python `numba/llvmlite` + 双原生 DLL 加载与 `test_veyra_worker.py` 22/22 全过；⑤ **输出 4 个便携 ZIP（`E:/项目/Veyra/releases/Veyra-2.2.5-release-20261207/`）**：标准版 `Veyra-2.2.5-{NVIDIA,AMD}-win64-portable.zip`（0 个 `GameSub/` 文件）与电台字幕版 `Veyra-2.2.5-{NVIDIA,AMD}-win64-portable-RadioSub.zip`（含完整 `GameSub/` + `msvcp140_1.dll` + 简繁库）。

## 2026-12-07 Issue #570 修复：8-bit 运营商 IPTV HLG 自动识别扩展档 + 顶栏输入格式胶囊截断修复（`claude/vfg-smooth-20261206`，未合 main / 未打包）

一次完成 GitHub Issue [#570](https://github.com/Likely7/Veyra-NRVideo/issues/570) 两项问题修复与验证：① **8-bit 运营商 IPTV HLG 自动识别扩展档（合入并加固 PR #578）**：全链路将 `iptvHlgCompatibility` 升级为三档枚举 `IptvHlgMode`（`0=关闭`、`1=打开` 仅 >8-bit BT.2020 NCL 无声明、`2=扩展` 额外接受 8-bit `YUV420P`/`NV12` BT.2020 NCL 无声明），旧布尔偏好自动映射 `0/1` 且在 `Playback.cpp` 统一复用 `0..2` 限幅；`MediaFileSource::read()` 帧回写前先对 `out.colorInfo` 重跑推断再同步 `info_.color`，修复容器开流缺 BT.2020 或硬解首帧才定型像素格式时首帧漏识别的问题，并在 `mode=1` 打开 8-bit 流时保留提示；`ProDisplayPanel.qml` 改为三段 `VSeg`（`关闭/打开/扩展`，`打开` 使用 `"on"` 上下文避免英文误译为 `Open`）并补全 10 语词表（`4745` 条全语种 0 缺译、修正原 PR 非中文翻译残留汉字）；② **顶栏输入格式胶囊误截断（`2160p25 · S...`）**：真实 Qt 6.8.3 Windows 跨 7 字体 × 5 DPI 复现确认为 `VTag.qml` 小数字宽进入 `ProPage.qml` `RowLayout` 时小数 `<0.5` 被向下取整触发 `Text.ElideRight` 误截断，将 `VTag.qml` `implicitWidth` 与内部 `Text.width` 改为 `Math.ceil` 并暴露 `truncated`，同时将 `ProPage.qml` `minFormatSpace` 改为保留完整 `formatTag.implicitWidth`（`outputTag` 不再挤截 `formatTag`），并新增 `tests/qml/quick/tst_format_tag_and_hlg_mode.qml`。验证：`veyra_hdr_color_tests` 全过（含 8-bit `NV12`/`YUV420P` 正反用例与已声明 8-bit 保护 + D3D12 GPU 路径）、`scripts/i18n/extract.py --check` & `veyra_ui_i18n_tests` 0 失败、`veyra_qml_quick_tests` 全量 **391/0/1**（新增用例另在真实 Windows 100%–200% 五档 DPI 全过）、`ctest -R veyra_live_timing` 1/1 PASS；真实 `veyra_qml_ui.exe` 端到端打开 FFmpeg 生成的 8-bit HEVC `yuv420p` BT.2020 NCL 未声明 MPEG-TS 片源实测 `mode=0/1` 与旧布尔 `true` 均保持 SDR 并提示、`mode=2` 硬件解码直入 HLG HDR 管线（`source=iptv-hlg`, `transfer=HLG`, `hdr=true`）。

## 2026-12-07 实时 HUD 锁定（`HudLock`）补帧前擦除、实心按钮/半透明分割线保护与动态 HUD 回归修复（`claude/vfg-smooth-20261206`，未合 main / 未打包）

针对用户实录 4K HDR10 片段（`e61c4a0ecf9b3743ca405509070e5d6d_raw.mp4`）右下角 HUD（`+ ♥ □`、`交谈 ×`、`拉手 R2`、半透明横线、`● 露西娅 L2`）在开启 HUD 锁定与动态 HUD 后仍明显抖动/双影波浪的问题，结合全屏缩放平移地图（`Veyra-2026-12-05-071532.mp4`）、移动世界 UI（`Veyra-2026-12-07-020256.mp4`）及 GTA 6 字幕四套素材完成全链路重构与交叉防回归验证：① **补帧前擦除管线（`HudLockInpaint.hlsl` + `HudLockMask.hlsl` + `EnhanceGraph.cpp`）**：将 `HudLock::update()` 提前至 FG 采样前并接入与 `HudProtect`/`SubtitleHold` 共享的 `fgInput` 链（`HudProtect → HudLock → SubtitleHold → FG`），生成两级掩码（`1.0` 核心 / `0.5` LDS `24×24` 外圈裙边），对确认 HUD 区域执行 8 方向最近邻预填充，消除 VFG 光流拖出的 10–25 px 幽灵残影与扭曲背景；② **四通道状态与零误锁门控（`HudLockUpdate.hlsl`，`R16G16B16A16_FLOAT`）**：`.x` 为两阶段稳健预热静止度（前 4 帧严格 `0.17`，邻域运动时加速至 `0.30` 约 7 帧锁定），`.y` 改用双帧实时对比度并快速衰减（`0.55`）消除地图平移后的陈旧对比度幽灵，`.z` 新增双侧最小对比度有符号半透明条检测（零侧翼回声 + `±7*scale` 石子遮挡回退与短缺口桥接），`.w` 仅在邻域背景运动时累积运动见证凭证，彻底阻止静止/暂停地图在恢复平移瞬间被误擦除撕裂；③ **按钮/粗笔画内部闭合与半透明回归合成（`HudLockMask.hlsl`、`HudLockCompose.hlsl`、`HudLockWeight.hlsli`）**：四向射线闭合覆盖 `×/R2/L2/●` 实心按钮与 4K 粗汉字笔画，半透明横线锚定至周边已确认静态 HUD，合成阶段保持原地 UAV RMW 无 4K 拷贝并执行 `lerp(A,B,t)+m·(G-lerp(fA,fB,t))` 半透明回归与外圈残差羽化；④ **附带修复既有 `HudLockDynamic.hlsl` 缺陷**：`findRail` 优先返回真实 `thinRail` 而非被内侧 `stepEdge` 截胡，且 `shouldProtectAnchored` 排除已静止边框像元，修复 `exclusion-hud-scope-dynamic` 失败。RTX 5070 原生 VFG 高 2× 四素材联合实测（三开关全开 `--hud-lock --dynamic-hud --subtitle-hold`）：① 右下角 HUD 抖动 `jit(>10)` 由 OFF `3.36%` / 旧版 `1.58%` 降至 **`0.38%–0.41%`**，半透明分割线异常 `sepJit(>14)` 由 `58.81%` / 旧版 `34.92%` 降至 **`7.55%–7.57%`**，1:1 4K 目视双影波浪完全消失；② 4K 缩放平移地图 446 帧生成帧内区差异 `>200 px = 0`（最坏 `138 px`，优于旧版 `160 px`），全图零撕裂；③ 4K 移动世界 UI 146 帧生成帧字幕区 `>200 px = 10` 持平，热力图差异 100% 仅落在真实静止现金与小地图 HUD，`△ 喂德洛丽丝` 与冰箱贴纸 0 撕裂；④ GTA 6 字幕三开关全开与单开防拖影误差差 ≤ `0.3%`；⑤ D3D12 调试层 `veyra_hud_lock_gpu_tests` 0 失败（`spill=0`；4K `update 0.917 ms / compose 0.230 ms`）、`veyra_repair_fg_tests` 7/7 全部 `pass=1, debugErrors=0`、`ctest -R veyra_live_timing` 1/1 PASS。详见 [VFG_SMOOTH_2026-12-06.md](VFG_SMOOTH_2026-12-06.md)。

## 2026-12-07 游戏字幕防拖影拖动 UI / 场景贴纸防撕裂加固（`claude/vfg-smooth-20261206`，未合 main / 未打包）

针对用户 4K HDR10 实录（`Veyra-2026-12-07-020256.mp4`）中 3D 世界交互提示（`△ 喂德洛丽丝`）与冰箱贴纸随镜头拖入字幕保护区时出现撕裂的问题完成消融排查与修复：① 掩码升级四级编码（`1.0/0.75` 已确认/首帧试探核心、`0.5/0.35` 外圈），Stage 0 统计区内外延 `3×scale` 块未确认运动轮廓 `prevMovingLoose` 并仅对已确认核心计 `lostConfirmedSub`，首帧行级检测按分辨率 `scale` 缩放且无字幕冷启动限定下半 `60%` + 低运动轮廓门控；② 消除原准星遗留的 `memory=60`/`fresh=24` 扩散记忆与水平平移自重叠误判——Stage 2 加入相对邻域背景的逐像素静止门控并仅在像素级静止时为已确认/试探核心续命，Stage 3 收紧字幕记忆至 4 帧/`≤1 px` 并新增 `7×5` 局部明暗笔画刚性一致拒判；③ Stage 5 同步支持移动试探掩码回溯撤销，并由 `PushOverlayFill.hlsl` 还原 `input_[prevParity]` 未掩码像素。实测：4K HDR10 实录还原 30 fps 真帧（145 帧生成帧）相对关闭防拖影差异 `>200 px` 帧数由 76 降至 10，进入区/停顿再拖/高速平移/冰箱贴纸/灰衣变暗提示全部清晰无撕裂；GTA 6 5 组字幕切换维持 `0.0%–0.8%` 残影（`f89: 0.0% / 0.8`、`f6: 0.7% / 4.0`、`f62: 0.0% / 1.9`）；D3D12 调试层 `veyra_repair_fg_tests` 4 项（含 HDR10 3× VFG）与 `ctest -R veyra_live_timing` 全过。

## 2026-12-07 游戏字幕防拖影（`SubtitleHold`）弹出/滚动残影优化（`claude/vfg-smooth-20261206`，未合 main / 未打包）

针对用户实机 GTA 6 多行堆叠字幕（1080p30，原生 VFG 高 2×）仍出现底部闪入、50/50 叠字乱码与次帧下拉重影完成排查与优化：① `SubtitleHoldRule.h` 扩展字幕保护区至宽 `70%` × 高 `544/2160`（1080p 下 `1344×272+288+764`），覆盖 4 行堆叠字幕与底部任务提示；② `SubtitleHold.h/.cpp` 与 `PushOverlay.hlsl` 升级每块统计（`moving/crisp/lostPrev/appeared`）与区域切换标记，Stage 3 增加暗描边行级首帧即时接收（不污染持久记忆）、Stage 4 输出两级掩码（`1.0` 核心 / `0.5` 外圈，同步更新 `PushOverlayFill.hlsl`）、新增 Stage 5（`promotePrev`）回溯补罩并刷新前一帧擦除输入，消除 2 帧预热滞后导致的次帧人造弹出重影；③ `PushOverlayCompose.hlsl` 通过 3×3 回归拟合残差区分稳态与过渡态，稳态保留半透明回归并羽化外圈，过渡态改按 `t > 0.5` 端点清晰切换（2× 保持清晰 A 帧、新增行在真帧 B 干脆弹出，3×/4× 单次干脆切换）。RTX 5070 实机 GTA 6 片段逐帧验证：1→2 行、2→3 行上顶、整行消失、空屏首次弹出、3 行密集滚动 5 组过渡残影占比由 `48.1%–98.6%` 降至 `0.0%–0.7%`（MAE `45.9–86.0 → 0.1–2.8`），4 行堆叠与 3× 补帧均清晰无拖影，120 帧管线耗时无回退（`3782 → 3716 ms`）；D3D12 调试层 `veyra_repair_fg_tests` 4 项（含 HDR10/PQ 3× VFG）全过 `debugErrors=0`、`ctest -R veyra_live_timing` 1/1 PASS。详见 [VFG_SMOOTH_2026-12-06.md](VFG_SMOOTH_2026-12-06.md)。

## 2026-12-07 内置字幕时间轴对齐与偏移方向修复（`claude/vfg-smooth-20261206`，未合 main / 未打包）

排查并修复用户反馈的内置字幕时间轴错位问题：① `loadDemuxedSubtitleTracks`（`src/engine/Subtitles.cpp`）对含音/视频主轨的内封容器减去正向 `input->start_time`（覆盖 SRT/ASS/`libass` 事件/PGS 与 `BlockDuration`，独立外挂 `.sup/.idx/.mpl` 及无主媒体轨文件保持不减），补齐 `packet->dts` 回退及零时长/`UINT32_MAX` 防护；② `src/ui/bridge/Subtitles.cpp` 修正 `tickSubtitles` 查询公式为 `s.position - track.offsetMs / 1000.0`（修复“正值=字幕推后”与自动对齐方向反转），`alignSubtitleToAudio` 按首帧音频相对 PTS 对齐包络并基于原始 cue 幂等输出总偏移；③ `WasapiAudioSink.cpp` 与 `NetworkInput.h` 统一 `startTimeUs > 0` 门控消除负 `start_time` 音画字幕相位差。回归全过：`veyra_subtitle_text_tests --timeline` 13/13、`veyra_subtitle_overlay_tests`、`veyra_audio_timeline_tests`（含 `--startup-seek`）、`veyra_record_multipass_pref_tests` 68/0、`ctest -R veyra_live_timing`；`veyra_qml_ui.exe` 实机播放 `+5 s` 容器偏移内封 SRT/ASS MKV 均于 `+0.53 s`/`+4.03 s` 准时显示（修复前滞后 `+5.0 s`）。

## 2026-12-06 补帧丝滑（`fgSmooth`）实施、`CudaSliceGuard` 修复、60→30 智能兼容绑定与 RTX 5070 实测（`claude/vfg-smooth-20261206`，未合 main）

接续 `ee3e183b`（固定 120 Hz 拍频 V6 修正 + `CudaSliceGuard` 初版），完成 opt-in「补帧丝滑（`fgSmooth`，默认关闭）」全链路实现（仅实时采集 2× VFG 生效，预分配 3× 输出槽、50 ms 拉长帧对动态升档 3×、独立 `+16.67 ms` 相位偏置与 `62.5 ms` 防 `#401` 上限、单对回落不污染 `fgBudget`/UI 降档、`DisplayLockedPacing` 零改动兼容 2→3→2、专业/节点模式双页开关与 10 语 4,743 条 0 缺译），并修复 `VfgBackend` 在 `GUARD=0 + PROBE_MS>0` 下未启动 `runWatcher` 的校准缺陷与 16 槽环形数组边界；随后按用户实机反馈将 `fgSmooth` 与 `ContentRate::Capture60To30`（「60→30（智能兼容）」/ 兼容自动去重）双向强绑定（开启自动切到 60→30 智能兼容，切离去重/预设自动关闭 `fgSmooth`，启动自动对齐，引擎与图契约同步门控）。构建与回归全过：`ctest -R veyra_live_timing` 1/1、`veyra_vfg_settings_tests` 711/0、`veyra_effect_chain_tests` 全过、`veyra_ui_i18n_tests` 0 失败、`veyra_record_multipass_pref_tests` 68/0、`veyra_qml_quick_tests` 385/0/2。RTX 5070 虚拟固定刷新网格 GPU 对照（原生 CUDA VFG 高 2× + NR 1440p 及纯 VFG 绑定复测）：无损 4K60 周期性 50 ms 掉帧片上 `fgSmooth=1` 全量升档 `promoted3x=30/fallback2x=0`，虚拟 60 Hz 与 119.995 Hz 真实上屏 1% Low 均由 30.0 拉满至 **60.0 / 59.998 fps**（`dR=4` 12→0、`missed=0`）。随后在主桌面完成全部 15 组实体 PS5 4K60 P010 + 真实物理显示器亮屏对照（`hr=0x0, occ=0`）：真屏 60 Hz 门禁 7/7 **PASS**（0 丢帧、0 多连帧、1% Low `59.998 fps`）；真屏 G-SYNC（`vrrLevel=4, active=true`）新版默认 60 s **3,597/3,597 显示、0 漏显、0 次 >30 ms、max 20.001 ms**，端到端 `Cap→Obs P50/P95 = 45.756/46.628 ms`（较基线 `+0.016/−0.368 ms`），HAGS `PROBE_MS=1.50/1.97/2.30` 扫频 0 次 >30 ms（`1.97/2.30 ms` max 26.2/27.0 ms 相对 `1.50 ms` 19.9 ms 轻度抬升）；真屏固定 120 Hz 新版默认 `dR={'2':3590,'3':6}`（0 `dR=1/4`、`[display-lock] repeat` 12→6 减半、`Cap→Shown P50/P95` 较基线 `+0.157/+0.266 ms`）；真屏固定 60 Hz 新版默认 `dR={'1':2695,'2':2}`、0 丢帧、10 s 1% Low `59.998 fps`、`Cap→Shown P50/P95` 较基线 `+0.867/+0.483 ms`（`phaseP50 +0.018 ms`），全部满足 ≤ 基线 +1.0 ms 门槛且零回退。详见 [VFG_SMOOTH_2026-12-06.md](VFG_SMOOTH_2026-12-06.md) 与 [FINAL.json](../../reports/claude-vfg-smooth-20261206/FINAL.json)。

## 2026-12-06 CUDA 与 D3D12 协同调度实测

RTX 5070、驱动 621.47、HAGS 开启。CUDA 设备确认支持 D3D12 协同调度。独立探针给 CUDA 绑定同适配器的专用 COMPUTE 队列，现有 DIRECT 队列的 D3D12 共享缓冲和两条独立围栏均可往返。普通和协同两组各核对 16,384 个 32 位字，均完全匹配。用实际 VFG 后端和随本机测试应用的 Maxine SDK 在 3840×2160 10 位高 2× 配置各测 180 组。已知运动样本的输出校验及质心相同，GPU 交接和首张输出的中位数由 15.624 增至 16.684 ms。两个测试应用正常结束。 [共享缓冲和围栏](<E:/项目/Veyra/logs/vfg-stability-20261206/cig-interop-candidate.log>) · [原生高档配对实测](<E:/项目/Veyra/logs/vfg-stability-20261206/cig-native-comparison.json>) · [NVIDIA 协同调度接口](https://docs.nvidia.com/deeplearning/tensorrt-rtx/latest/inference-library/compute-graphics.html)

在独立测试目录用同一 EXE 启停协同队列各采集 60 秒。驱动确认 G-SYNC 激活，PCIe 4K60 P010 PQ、兼容 60→30、NR 1440p、原生高 2×、GPU 实时。普通路径观测 3,597 个显示 ID，协同为 3,596 个。各自逐帧配对，漏显身份与重复身份均为 0。显示间隔 P95 为 17.975 和 17.979 ms，最长观察由 26.718 变为 26.902 ms，两组的普通 30 ms 以上间隔均为 0。协同路径的 VFG 批 GPU P95 秒级中位数增加 1.205 ms，原帧采集回调到显示观察 P95 由 47.280 升至 49.171 ms。两组均正常退出，采集邮箱在记录窗口内无新增丢帧。协同构建留作实验，当前分支使用普通 CUDA。 [4K HDR 实卡对照](<E:/项目/Veyra/logs/vfg-stability-20261206/cig-real-capture-vrr-comparison.json>)


## 2026-12-06 固定刷新长间隔判定与显示采集预检

本轮 60 fps 以约 16.67 ms 的实显间隔为目标。普通画面一次可证实的约 33 ms 间隔即属于漏掉一个应有显示时点，59.94 和 60 Hz 差频也照计。只有独立核对的真实切镜位置、同一帧的成功 VFG 切镜保护和足以证明中间省去一张生成帧的显示序列同时成立，才豁免该次间隔。素材带两次已知切镜的回放中，显示 ID 记录分别抓到两次保护省帧，以及三次普通 34.47–35.04 ms 间隔。后三次原帧与前一张补帧的 API 调用间隔为 16.67–16.72 ms。 [受控切镜与普通长间隔逐帧记录](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-poll-1/ordinary-30ms-audit.json>)

用本机 NVIDIA FrameView 公开头文件和链接库构建按目标 PID 筛选的独立读取器。初始化、创建会话和启用 eFrame 均返回成功，启动返回 0x14（FV_SDK_SESSION_IN_PROGRESS）。随后仅销毁本工具创建的会话，既有 PresentMon 服务进程保持原样。独立 PresentMon 实时 ETW 仍需要本机权限。 [公开 SDK 预检](<E:/项目/Veyra/logs/vfg-stability-20261206/frameview-vrr-active-preflight/frameview-reader.txt>) · [已留存的 ETW 权限错误](<E:/项目/Veyra/logs/vfg-vrr-effect-switch-20261205/baseline-vrr-physical/presentmon.txt>)

用最终正常构建私有运行目录实卡预检。RTX 5070、4K P010 PQ、兼容 60→30、NR 1440p、原生 VFG 高 2×、GPU 实时。NVIDIA 激活 G-SYNC 后记录 35 秒。实际显示 ID 共 2,098 个，原帧和生成帧各 1,049，均能配对，零漏显身份和零重复身份。观察间隔 P95 17.945 ms、P99 18.663 ms、最大 22.404 ms，原帧采集回调到显示观察 P95 47.316 ms。正常退出。 [预检逐帧分析](<E:/项目/Veyra/logs/vfg-stability-20261206/frameview-vrr-active-preflight/display-analysis.json>)
固定刷新验收脚本 `ps5-scanout-stress.py analyze` 在物理 60/120 Hz 输出 60 fps 时默认执行上述严格规则。证据不完整或切镜没有独立素材位置时该项为未定。通过该项仍需满足原有的实显节奏、漏显、重复身份与连续性检查。8 个测试通过。回放两组原生高 2× 固定 60 Hz 实卡日志，各有 5 次普通 33.335 ms。旧规则没有报提前失败，新规则逐次判失败。回放固定 120 Hz 对照，2.2.1 已提交的原帧 ID 3528 未显示，形成一次普通 33.335 ms。候选 600 秒长间隔项通过，仍因一簇约 25 ms 显示间隔未通过原有节奏门禁。 [测试](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/fixed60-strict-gate/unit-tests.txt>) · [四组实卡回放及命令](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/fixed60-strict-gate/physical-replay-comparison.json>)

关闭 G-SYNC 后在实际 60 Hz 将已知两次切镜的 720p30 素材用原生 VFG 高 2× 回放 17 秒。显卡驱动和 DXGI 都确认固定刷新。实显共三次约 33.33 ms。提供独立切点 PTS 前，两次列为待核实。提供后两次都配到实际切镜、完成重置和原帧直接接原帧，按规则豁免。剩余一次位于第 13.453 秒，同一帧对的生成帧接原帧，两次 Present 只相隔 16.879 ms，原帧此前已完成。固定 60 Hz 严格项仍失败。恢复实际 144 Hz、G-SYNC 全屏及窗口模式和原指示器状态。 [原生切镜实显验证](<E:/项目/Veyra/logs/vfg-stability-20261206/strict60-verified-physical-known-cuts/gate-with-cut-verification.json>) · [省去切点输入的同一记录](<E:/项目/Veyra/logs/vfg-stability-20261206/strict60-verified-physical-known-cuts/gate-without-cut-verification.json>)
独立测试 Windows Composition Swapchain 的定时送显。RTX 5070 上的 BGRA 和 HDR R10 显示缓冲均能注册。显式设置整幅显示区域并提交首张纹理后，HDR R10 定时与即时两组，以及 BGRA 定时组，分别实际独立翻转 720 张图，窗口均置前。三轮各 24 次 NVIDIA 驱动样本均显示实际 G-SYNC 未激活，实显间隔落在 144 Hz 的两刷约 13.889 ms 和三刷约 20.834 ms。HDR 同条件把 API 调用提前约 3.75 ms 时，调用以名义时间为目标或即时提交均出现这种规律。试验未证明新路径能在现有 G-SYNC 下把图形队列提交拆开同时保留 16.67 ms 的实际节拍，产品继续用已验证的 DXGI 路径。报告按完整显示时序分布判断，本轮不使用未单独校准的绝对名义时点差。 [HDR 定时](<E:/项目/Veyra/logs/vfg-stability-20261206/timed-composition-target-vrr-visible-hdr.log>) · [HDR 即时](<E:/项目/Veyra/logs/vfg-stability-20261206/timed-composition-immediate-vrr-visible-hdr.log>) · [BGRA](<E:/项目/Veyra/logs/vfg-stability-20261206/timed-composition-target-vrr-visible-bgra.log>) · [微软定时呈现接口](https://learn.microsoft.com/en-us/windows/win32/api/presentation/nf-presentation-ipresentationmanager-settargettime)
在候选正常构建上复测 600 秒实卡 G-SYNC，使用 RTX 5070、PCIe 4K60 P010 PQ、兼容 60→30、NR 1440p、原生 VFG 高 2× 和 GPU 实时。全程 NVIDIA 确认激活。DXGI 记录 35,963 个连续显示 ID，17,981 张原帧、17,982 张生成帧，全部配对，无重复显示身份。显示观察间隔 P50/P95/P99 为 16.697/18.082/19.003 ms，原帧采集回调到显示观察 P95 为 46.932 ms。采集累计丢帧在第约 442 秒增加 1，前后显示 ID 仍连续。 [10 分钟实卡结果](<E:/项目/Veyra/logs/vfg-stability-20261206/strict-final-candidate-vrr-600/display-analysis.json>)

第 272.090 秒出现一次普通长间隔。显示 ID 首次观察相差 30.713 ms，结合相邻成功轮询，可约束实际长间隔至 29.759–32.181 ms。两次 Present 间隔 17.120 ms。后一张原帧的 GPU 预合成在调用前 14.624 ms 已完成，紧随的 VFG 批在调用前 2.001 ms 开始、调用后 13.966 ms 结束。两秒内切镜和重置计数均为 0。现象与历史 ETW 捕获到的普通提交后等待一致。新一轮没有新的 DxgKrnl 队列包证据。这次仍按普通长间隔保留在失败项。 [该次时间线](<E:/项目/Veyra/logs/vfg-stability-20261206/strict-final-candidate-vrr-600/ordinary-272s-gpu-timeline.json>)

该 600 秒有 9,097 对相邻已显示 ID 使用同一刷新编号。取 23:30:16.636 至 23:30:24.660 UTC 的八个秒级窗口，旧固定刷新公式复现了 37–48 FPS 和 12–23 个掉帧的误报。逐帧数据有 481 个连续已显示 ID，均有提交与显示记录，最长观察间隔 19.561 ms。最明显一秒实际观测 60 个显示 ID，旧算法报 37。G-SYNC 的上屏帧率改为按观察到的新显示 ID 统计。轮询跳号断开该段间隔，未观察的漏显和重复数显示为未测量。固定刷新继续各按其证据统计，实显验收仍使用逐帧数据。 [原始观察与旧计数](<E:/项目/Veyra/logs/vfg-stability-20261206/vrr-counted-observation-baseline.json>)
上屏统计改动完成后，Release 构建、实时计时测试、诊断解析回归与 8 个固定刷新门禁测试通过。在最终构建上保持同一 RTX 5070、HDR 采集和 G-SYNC 设置，独立录 60 秒。已显示 3,597 个连续 ID，821 对相邻 ID 共用刷新编号。所有 59 条秒级显示日志都报 59 或 60 fps，漏显和重复字段均为未测量。60 行有可变刷新显示数据的遥测 CSV 都保留空的固定刷新计数字段。对应实录诊断报告的丢帧和重复为 null，整体诊断结论未定。该 60 秒真实观察最长 27.148 ms，零重复身份，原帧回调到显示观察 P95 46.951 ms。本次统计修正的短验收与此前 600 秒呈现验收分别记录。 [构建与实时计时测试](<E:/项目/Veyra/logs/vfg-stability-20261206/build-vrr-telemetry-final.log>) · [诊断解析测试](<E:/项目/Veyra/logs/vfg-stability-20261206/vrr-counters-frame-analysis-tests.log>) · [逐帧与计数对照](<E:/项目/Veyra/logs/vfg-stability-20261206/vrr-counted-observation-comparison.json>) · [实际导出诊断](<E:/项目/Veyra/reports/vfg-stability-20261206/vrr-observed-counter-final/report.json>)
## 2026-12-06 同源 4K HDR G-SYNC 对照

旧 4K 回放在上一对 VFG GPU 工作之后同步读取两张 10 位软解帧、判重，并把保留帧在图线程转成 P010 上传。较轻素材的 698 个正常源帧对，媒体 PTS 间隔为 33.333 ms，实际读到的间隔中位 38.681 ms。GPU 图耗时中位约 24.395 ms，图间还有约 14.408 ms。当中两次读取及判重约用 6.77 ms，读完到下一轮 Color 约 7.42 ms。上一轮实卡同效链读完到 Color 约 0.49 ms。以这份软解来比较上屏会把回放入口增加的时序波动混入。 [软解逐帧证据](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-three-halves-fixed-replay-light/generic/steady-player-trace.csv>)

将同一素材无损转换成 4K60 HEVC Main10。规范化到 `yuv420p10le` 后，2,520 帧的软件解码像素校验逐帧相同。用 D3D11VA 解码头 120 帧再核对，含一个 50 ms 脉冲的 120 帧均相同。用码流复制扩展为 126 秒，7,560 张帧的 PTS 逐项为 `n/60`，每个片段的包尺寸序列一致。诊断构建仅在回放模拟采集时接入这些已核实的画面编号，并检查每次读取的帧序号和 PTS。图、半速取帧决策、NR、原生 VFG 与呈现仍由对应版本运行。旧观察树的试验改动和两树的临时编号接线均已撤回，留存试验 EXE 与可逆补丁。 [码流与帧校验](<E:/项目/Veyra/logs/vfg-stability-20261206/same-source-4k-lossless-encode.json>) · [D3D11VA 像素校验](<E:/项目/Veyra/logs/vfg-stability-20261206/same-source-4k-d3d11-pixel-check.json>) · [126 秒编号清单](<E:/项目/Veyra/logs/vfg-stability-20261206/same-source-4k-126s-ledger.json>)

2.2.1 观察版和当前分支各录满 60 秒。两轮测量前后均从 NVIDIA 读回 G-SYNC 已激活，轮次采用同一源文件、D3D11VA 4K P010、NR 1440p、原生 VFG 高 2× 和实时 GPU 优先级。媒体速度为 0.9982× 和 0.9983×。共有的 1,798 张保留原画面逐帧选中同样的源序号。两轮零次重复显示同一个已知原画面，零张已显示的生成帧由两个内容相同的原画面生成。旧版实显观察的 P99 为 27.975 ms、最大 42.570 ms，候选为 21.198 ms、最大 33.974 ms。模拟入口时钟至原帧显示观察 P95 分别为 47.089 和 47.335 ms。 [真实显示 ID 与相同源序号对照](<E:/项目/Veyra/logs/vfg-stability-20261206/same-source-4k-ledger-active-vrr-comparison.json>)

在控制素材的每 30 个可完整对齐的 50 ms 源帧对里，两版各有 29 个包含经轮询下界确认的普通 ≥30 ms 实显间隔。2.2.1 另外在同一个长源帧对内出现一次提交后长停顿。该对的生成帧到原帧调用间隔为 18.602 ms，实际显示相隔 42.570 ms，候选播放同一对时该段为 20.913 ms。候选的全部确认 ≥30 ms 间隔都落在已验证的 50 ms 源帧对内。晚到的原帧可用时，距下一张理想 60 fps 位置只剩 9.200–13.328 ms，生成帧观察到 GPU 就绪已晚 10.520–14.674 ms。此前同机原生高档的最短生成测量仍超过这个可用窗口。按当前严格规则，两版都没有通过这段动态输入的长间隔验收。 [对应源帧和显示边界](<E:/项目/Veyra/logs/vfg-stability-20261206/same-source-4k-ledger-active-vrr-comparison.json>)

## 2026-12-06 固定 120 Hz 实卡 2.2.1 对照

NVIDIA App 关闭 G-SYNC，MSI 显示器切到 2560×1440 固定 120 Hz。RTX 5070 使用同一 PCIe 4K60 P010 PQ 采集配置，NR 1440p、兼容 60→30、原生 VFG 高 2× 和 GPU 实时。2.2.1 从已核实标签的源码构建观察版，录满 360 秒。现有分支的 `nr-prep-final` 录满 600 秒。两轮是同一档位的不同实卡时段，均确认实际固定 120 Hz。 [配置与回执](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-card-fixed120-comparison.json>)

用 DXGI 显示 QPC 复核，2.2.1 的 21,576 个相邻显示间隔中，18,668 个落在两刷、1,448 个在三刷。现有分支的 35,962 个间隔中，35,830 个落在两刷、100 个在三刷。两轮都各有一个约 33.34 ms 的四刷间隔。原帧采集回调到显示 P95 分别为 53.591 和 53.116 ms，两轮都没有重复显示身份。2.2.1 的统计刷新计数在 1,323 个间隔和实际 QPC 四舍五入的刷新档位不一致，现有分支有 8 个。报告用 QPC 的实际间隔判断长短。 [计数与真实显示时钟对照](<E:/项目/Veyra/logs/vfg-stability-20261206/fixed120-counter-clock-crosscheck.jsonl>)

现有分支长间隔发生在录制第 144.685 秒。DXGI ID 9465 是原帧 9595，上一张是该批的生成帧，间隔 33.336 ms。两次 API 调用相隔 16.657 ms。原帧预合成提前 15.892 ms 完成，已在预期刷新前 3.823 ms 调用 Present，实际却晚两刷。下一批 VFG 的 GPU 区间始于本次 Present 前 1.933 ms，结束于调用后 13.971 ms。该区间包括 D3D12 与 CUDA 交接，具体驱动队列需新的 ETW 记录确认。前后两秒均无切镜或图重置，本次计为普通长间隔。按原物理目标，以现有安全窗口预留 3 ms 的试验设置可把这次调用提前约 3.26 ms，仍在同一个刷新槽内。 [原帧和后续 VFG 的实测时间轴](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-card-fixed120-candidate/after-present-33ms.json>)

2.2.1 的 33.335 ms 间隔在第 44.804 秒。其间原帧 ID 3528 已提交，提交前已就绪 33.738 ms。相邻三次 Present 分别间隔 16.953 和 16.251 ms，后续 ID 的成功轮询最大间隔仅 1.350 ms，未观察到 3528 上屏。对只比较上屏两端会得到 33.205 ms 的提交差，需核对中间已提交的 ID 才能定位。 [三轮逐 ID 实显对照](<E:/项目/Veyra/logs/vfg-stability-20261206/fixed120-display-qpc-comparison.json>)

在同一分支仅对实体采集、固定约 120 Hz、NVIDIA 原生 VFG 高 2× 和 HDR NR 的组合复用已有 3 ms 交叠余量。余量仍受上一个物理刷新后的保护窗口约束。试验版 600 秒实卡显示 35,963 个不同帧身份，原帧 17,982，生成帧 17,981，零确认漏显和零普通 30 ms 以上间隔。实际 QPC 仍有 96 个约 25 ms 间隔，最长 25.088 ms。原帧回调至上屏 P95 为 53.109 ms，修改前为 53.116 ms。采集掉帧累计在试验稳态未增加。原帧 Present 晚于下一批原生 VFG 图起点的比例从 13,311/17,967 降到 7,179/17,974，时间差的中位从晚 0.835 ms 变为早 0.983 ms。 [显示和采集数据](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-card-fixed120-comparison.json>) · [Present 与 VFG 的相对时序](<E:/项目/Veyra/logs/vfg-stability-20261206/fixed120-native-phase-comparison.json>)

保留这个固定 120 Hz 范围内的修复。按实测相位新增目标刷新回归，最终构建和 `veyra_live_timing` 通过。试验与对照均为独立实卡时段，固定 60 Hz 的差频空档及实玩动态负载仍未达成完整验收。测试后 NVIDIA App 与 Windows 均确认显示器恢复 144 Hz，G-SYNC 恢复全屏及窗口模式，指示器关闭。 [最终构建](<E:/项目/Veyra/logs/vfg-stability-20261206/build-native-fixed120-reserve-final.log>) · [独立增量存档](<E:/项目/Veyra/archives/vfg-stability-20261206/native-vfg-fixed120-release.patch>)

## 2026-12-06 固定刷新补位预算与采集入口实测

使用产品原生 CUDA VFG、RTX 5070、3840×2160 R10 和相同的四张移动输入图，交替量普通高 2×、孤立 2→3 及 3→2。实测出 GPU 的两张 3× 帧像素不同，预留 2× 与预留 3× 时的普通 2× 输出像素校验相同。普通高 2× 首张生成的 GPU 中位为 15.652 ms。预留 3× 后，在同一组资源中普通 2× 首张为 15.715 ms，孤立 2→3 的第一张为 15.673 ms，第二张另用 15.676 ms。这些时间包括原生补帧 GPU 交接与输出拷贝。 [原生 GPU 实测](<E:/项目/Veyra/logs/vfg-stability-20261206/native-high-fixed-fill-benchmark.json>) · [测试入口](<E:/项目/Veyra/tmp/vfg-stability-20261206/native-high-fixed-fill/native_high_pairs.cpp>)

十个实际固定 60 Hz 空档的第一张新补帧需要提前 0.145 至 0.968 ms 才能在保留 A、B、C 原刷位置的同时补位。代入同资源中位的第一张仅提前 0.042 ms，按包含原生 GPU 拷贝的乐观模型也有 0/10 赶上。用 3× 较快的第 10 百分位与 2× 较慢的第 90 百分位也只有 2/10 赶上。实际整图提交比 A 的显示早 7.06 至 8.61 ms，等读到 A 的显示确认再决定这次额外补帧会错过派发。自动补位试验未接入产品。 [逐帧物理截止预算](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/ntsc-fixed-cadence/sparse-3x-verifier/physical-deadlines.json>)

以进程私有高精度计时器复测，孤立 2→3 的调度晚醒 P90 为 0.466 ms。同一资源下普通 2× 的第一张为 15.64538 ms，孤立 2→3 的第一张为 15.64554 ms，第二张另用 15.64912 ms。对照的像素哈希一致。本轮把较快的 3× 首张和较慢的 2× 首张代回十个物理位置，仍有 0/10 能补全。 [高精度复测](<E:/项目/Veyra/logs/vfg-stability-20261206/native-high-fixed-fill-benchmark-hires.json>)

十个空档中，采集回调到 `read` 为 1.195 至 2.314 ms，`read` 到图入口为 0.012 至 0.019 ms。`FgBatch` 在 GPU 结束到 CPU 观察就绪之间仅 0.028 至 0.074 ms。用产品 `CaptureUploadFrame` 写入同一 RTX 5070 的映射上传缓冲，两种写入方式的 24,883,200 字节经 GPU 读回均匹配。当前拷贝与 AVX2 流式写入单独跑的中位约 1.48 和 1.49 ms。接上稀疏变化判重，整个写入前段约 2.13 和 2.15 ms。保留现有拷贝。采集邮箱折叠副本时已经用第二次回调的序号输出第一张的 PTS，实物固定 60 Hz 对照期间也未发生这种折叠。 [拷贝 A/B](<E:/项目/Veyra/logs/vfg-stability-20261206/capture-upload-copy-ab.log>) · [采集邮箱实现](<E:/项目/Veyra/worktrees/codex-vfg-test-no-radio-20261206/src/source/CaptureCardSource.cpp:1173>)

## 2026-12-06 NR 3:2 准备阶段验收

实卡原生 VFG 高 2× 的 4K HDR 路径中，4K→1440p 的 NR 线性缩小与代理编码约耗时 1.066 ms。测试只缩小精确 3:2 着色器的组共享内存，从 31.5 KiB 降到 7.5 KiB。输入采样、累加顺序、色阶、量化与抖动规则相同。RTX 5070 在开启 D3D12 调试层时通过 SDR、HDR 共 10 例，FP16 线性纹理与 RGBA8 代理纹理逐字节零差。三个 GPU 时间戳批次各取 84 组，4K HDR 的 P50 从约 1.065 ms 降到 0.372 ms，SDR 从约 1.056 ms 降到 0.369 ms。 [逐字节检查](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-three-halves-pixels.log>) · [交替 GPU 时间戳](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-three-halves-timing-3.log>)

候选构建仅在实际 NR 两轴比例精确为 3:2 时选用专用着色器，没有该着色器就走通用核。构建与 `veyra_live_timing` 通过，构建产出的专用 DXIL 与通过微基准的字节一致。既有分离核对融合核测试中的两个 SDR 档位仍有像素差，使用开工前完全相同的三份 DXIL 重跑得到同样结果。独立的通用融合核对专用融合核测试均通过。 [构建日志](<E:/项目/Veyra/logs/vfg-stability-20261206/build-nr-prep-product-trial.log>) · [既有 SDR 测试的基线复现](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-baseline-fused-regression.log>)

两份 4K HDR 软件回放素材在模拟采集、NR 和原生 VFG 同时运行时都无法维持 60 Hz 传输。第一份两组合计显示了 NR 准备 P50 约 1.029→0.343 ms、整组就绪 32.701→32.042 ms，媒体速度实际为 0.843× 和 0.861×。第二份独立解码为标定速度的 6.16 倍，串入实际回放管线仍只有 0.861×，触发源速率校验提前结束。节奏验收改用实卡。 [首轮回放](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-three-halves-fixed-replay/generic/stdout.txt>) · [简化素材独立解码](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-4k-hdr-simple-fixture-decode.log>) · [第二份回放](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-three-halves-fixed-replay-light/generic/stdout.txt>)

PCIe 4K60 P010 HDR 实卡分别在物理固定 60 Hz 下跑满 90 秒，两组为同一 EXE 和运行件，只有专用组携带新 DXIL。原生 VFG 高 2×、NR 1440p、兼容 60→30 与 GPU 实时设置一致。NR 准备 P50 从 1.066 降至 0.363 ms。常规 30–36 ms 源帧对的回调至生成帧就绪 P95 从 27.018 降至 26.429 ms。普通长间隔两组各 5 次，提交后无确认漏显。原帧回调至显示的 P95 从 60.913 变为 61.450 ms。这段稳定源的两组都没有 45–55 ms 原帧对。 [固定 60 Hz 实卡逐阶段对照](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-card-fixed60-comparison.json>)

两轮实物刷新均为 59.99772 Hz。兼容取帧后由真实源 PTS 算得的 2× 产出速率分别为 59.9377、59.9388 fps。每轮首末显示之间有 5,400 个物理刷新，显示了 5,395 个不同的显示 ID。按实际采集回调时钟推算，约每 16.72–16.84 秒会少一个新画面，实测连续空档相隔 16.35–17.25 秒，全部按普通停顿计。十次空档处已有的生成帧距离前一个空刷只有 0.55–1.43 ms 就绪，均未达到本轮按 1.85 ms 估计的提前翻转门槛。 [源帧和屏幕频率核对](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-fixed60-physical-rate-proof.json>) · [空刷时限预算](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-fixed60-native-fill-budget.json>)

两轮各 5,395 个原始采集回调序号连续，PTS 和到达时钟拟合均约 59.938 Hz，兼容取帧每次跨两个采集时隙。按实测显示锁裕量、预合成和完整 VFG GPU 时间估算，十个空档若总共需要两张生成帧填充，保持前后原帧原先的物理刷新位置时，第一张生成帧的关键路径还差 0.145–0.968 ms。当前原生 2× 资源只允许每对请求一张生成帧。实际 3× 两次生成的耗时仍待验证，不能把全局倍率切换直接用于固定刷新补位。 [原始时钟](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/ntsc-fixed-cadence/cadence-source.json>) · [固定刷新的两张补帧预算](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/ntsc-fixed-cadence/actual-slot-variants.json>)

恢复显示器 144 Hz 和原 G-SYNC 全屏及窗口配置，同样两份构建各测 90 秒。两轮均由 NVIDIA 驱动确认实际激活。通用组与专用组各有 5,394 和 5,395 个已对齐显示 ID，原帧分别为 2,697 和 2,698 张，生成帧各 2,697 张，均零重复身份、零确认漏显、零普通 30 ms 以上间隔。NR 准备 P50 为 1.066→0.363 ms，整组就绪 P95 为 25.371→24.740 ms，原帧采集回调至显示观察 P95 为 47.628→47.080 ms。实际帧间隔 P99 为 18.599→18.858 ms。 [通用核](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-card-vrr-generic/display-analysis.json>) · [专用核](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-card-vrr-optimized/display-analysis.json>)

专用组继续真 G-SYNC 实卡连续 600 秒，整轮驱动状态持续激活。DXGI 对齐全部 35,963 个显示 ID，原帧 17,981、生成帧 17,982，零确认漏显、零重复帧身份、零普通 30 ms 以上显示间隔。P50/P95/P99 为 16.697/17.973/18.782 ms，最长观察间隔 27.672 ms。采集状态的 598 次稳态采样中掉帧累计值没有增加。原帧回调至显示观察 P95 为 47.084 ms。进程正常退出，667,705 条私有逐帧记录无丢失。本段源画面处在约 29.97 fps 的稳定采集时段。之前实玩里约 50 ms 才到新原帧的长间隔仍未通过。显示器的 DXGI 2560×1440 SDR/HDR 模式均未列出 59.94 Hz 固定刷新。 [600 秒实卡显示](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-card-vrr-optimized-600/display-analysis.json>) · [采集计数](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-card-vrr-optimized-600/stable-capture-counters.json>) · [固定刷新模式](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-dxgi-refresh-rationals.json>)

保留经验证的精确 3:2 着色器到当前测试分支。收尾将初始化限制到实际具有该尺寸的 NR 层，并把十组逐字节核对纳入现有 GPU 测试的 `--exact-three-to-two`。最终 Release 构建、十组 GPU 像素等价和 `veyra_live_timing` 通过。正常入口的原有两项 SDR 分离核对照仍复现基线差异。保存与实测同一 DXIL 的最终私有构建与独立增量存档。 [最终 GPU 回归](<E:/项目/Veyra/logs/vfg-stability-20261206/nr-prep-exact-three-to-two-final.log>) · [私有运行目录](<E:/项目/Veyra/tests/vfg-stability-20261206/nr-prep-final/app>) · [独立增量存档](<E:/项目/Veyra/archives/vfg-stability-20261206/nr-input-3to2-shader.patch>)

## 2026-12-06 同素材固定刷新对照与切镜豁免

60 fps 以约 16.67 ms 的实际显示间隔为目标。普通播放出现约 33 ms，记为漏掉一个应有的显示时隙。仅在独立确认输入画面切换、对应的 VFG 重置事件和没有跨镜生成帧时豁免。用已知素材的两次切镜检查新规则。直接解码的两处相邻画面平均灰度差均大于 112，普通相邻帧小于 3。两次 34–35 ms 间隔可归入切镜保护，同一记录的另外 3 次普通长间隔仍判失败。去掉源画面证据后，两个仅有软件自报的切镜均转为待核实。RTX 5070 实卡 G-SYNC 候选的 71 次长间隔均无切镜豁免。 [源画面与显示证据](<E:/项目/Veyra/tmp/vfg-stability-20261206/strict-cut-acceptance-proof.json>)

使用同一段无切镜 720p SDR 无损素材模拟 60 Hz 传输，插入已知的 `3+1` 重复节奏。两版观察程序各跑 90 秒，原生 VFG 高 2×、兼容 60→30、GPU 实时且 NR 关闭。显示器关 G-SYNC，临时设为物理固定 60 Hz，两轮均观察到实际固定刷新。先显式强制垂直同步隔离取帧差别。共同的 4,980 个传输时隙中两版选择完全一致，2,490 张不同原画面全部实际上屏，各有 117 张在第二次回调才选中同一画面的副本。两版均无重复显示的原画面内容，也未见从两张内容相同的原画面生成的已显示补帧。普通长间隔旧版 51 次、候选 41 次，最长分别为 33.334 和 33.335 ms。39 个约 50 ms 的同素材帧对中，至少一段显示间隔占两个刷新的帧对分别为 38 和 33 个。两版均未通过普通播放节奏验收。 [输入与实际显示帧逐项对照](<E:/项目/Veyra/logs/vfg-stability-20261206/matched-phase-pulse-physical-fixed60/matched-pictures.json>) · [运行命令](<E:/项目/Veyra/tmp/vfg-stability-20261206/run-cadence-matched-fixed.py>) · [2.2.1 观察程序构建](<E:/项目/Veyra/logs/vfg-stability-20261206/build-221-replay.log>)

用日常的「显示同步：自动」重跑相同素材，每版 90 秒。普通长间隔旧版至少 74 次、候选 41 次，候选最长仍为 33.335 ms。旧版确认提交后漏显至少 26 张原帧、20 张生成帧，候选未确认提交后漏显。候选有 37 张生成帧已观察到 GPU 就绪，但在提交前由固定刷新锁丢弃，其中 20 张来自相隔一个采集周期的帧对，17 张来自相隔两个采集周期的帧对。37 次的两张原帧均占相邻物理刷新，中间均无可用空位。GPU 时钟独立核对 17 个常规源间隔样本，将已显示帧整体前移时第一张受阻的生成帧仍晚于对应物理刷新至少 6.653 ms。两个短源间隔样本在事后可形成前移序列，首次提前送显时未来帧尚未到达。使用相同在线证据的近邻样本会把卡顿移到下一帧。测试结束恢复 144 Hz，NVIDIA App 核实 G-SYNC 全屏及窗口模式恢复。 [自动同步显示帧](<E:/项目/Veyra/logs/vfg-stability-20261206/matched-phase-pulse-physical-auto60/matched-pictures.json>) · [37 个物理刷新位置](<E:/项目/Veyra/logs/vfg-stability-20261206/matched-phase-pulse-physical-auto60/generated-discard-physical-slots.json>) · [常规两槽的 GPU 时序](<E:/项目/Veyra/tmp/vfg-stability-20261206/fixed-spacing-review/matched-auto60-two-slot-generated-drop-evidence.json>) · [短帧对的在线信息验证](<E:/项目/Veyra/tmp/vfg-stability-20261206/fixed-spacing-review/matched-auto60-short-sequence-information-window.json>)

实卡候选的 417 个约 50 ms 保留帧对中，219 个到期样本的有效 P010 数据与上一张保留原画面逐字相同。71 次长间隔中 26 次有这个直接证据。剩余差分的现有摘要无法区分低对比变化和采集噪声。用 7,192 个相同实卡回调重放旧版与当前选择器，均保留 3,555 张、到期判重跳过 82 次，逐条结果相同。本轮保留已有的首副本保护与判重条件。71 次事件中上一批 VFG 在新回调前已完成，图槽等待均为零。新回调到生成帧观察就绪中位 25.539 ms，从就绪到调用 Present 的中位为 0.274 ms。 [P010 与取帧对照](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/foreground-source-proof/field-proof.json>) · [生成帧就绪轨迹](<E:/项目/Veyra/tmp/vfg-stability-20261206/fixed-spacing-review/foreground-vrr-native-vfg-first-output.json>)

## 2026-12-06 十分钟 2.2.1 对照与固定 60 Hz 剩余停顿

校正显示模式标签。三个分别命名为 `observer221-long-vrr-motion`、`observer221-long-vrr-realtime`、`confirmed-scanout-vrr` 的窗口均开启全局 G-SYNC，NVIDIA 报告 `displayInVrrMode=true`、`requested=false`、`active=false`。相邻显示 ID 主要落在 144 Hz 的两刷和三刷。软件的 `vrrActive=true` 汇总监视器模式和驱动激活状态，单独使用会误把这些窗口计作实效 VRR。对照的 `candidate-vrr-id-polls-normal` 在入场取得驱动激活确认，15.5–17.8 ms 的间隔有 25,250/35,379，而上述实时优先级旧版/新候选分别为 0/35,759 和 1/35,896。以下三组十分钟数据按「G-SYNC 全局开，运行时未激活」使用。 [驱动、PresentMon 与显示 ID 对照](<E:/项目/Veyra/tmp/vfg-stability-20261206/fixed-spacing-review/driver-vrr-activation-evidence.json>)

两次实机排查均先看到窗口恢复前台，约 57–73 ms 后相邻显示 ID 切入 16–17 ms 节奏，分别比退出全屏早约 2.8 秒和 19.9 秒。退出再进全屏触发已有的后台驱动重查，随后才写下 `requested=true active=true`。25 秒原版取帧短档在激活后观察到 762 个相邻显示 ID 间隔，625 个落在 15.5–17.8 ms。探针前两次启停高频 DXGI 记录都维持驱动未激活。十分钟脚本改用正常的首帧自动全屏路径，移除会在启动约 1.5 秒时切全屏的测试参数，并核对实际 NVIDIA 激活和整窗显示节奏。当前代码在 VRR 播放窗口恢复前台后约 250 ms 后台补查一次显示状态。驱动只确认屏幕模式时，界面显示等待确认，驱动报告激活后显示生效。 [前台切换核对](<E:/项目/Veyra/tmp/vfg-stability-20261206/fixed-spacing-review/vrr-foreground-transition-per-id.json>) · [短档驱动与显示 ID](<E:/项目/Veyra/logs/vfg-stability-20261206/driver-vrr-active-probe-focus/driver-activation-display-proof.json>)

2.2.1 实际激活 G-SYNC 后以「实时」GPU 优先级独立录满 600 秒。35,864 个显示 ID 全与应用帧匹配，原帧和生成帧均为 17,932 张，零观测跳号和重复帧身份。整段 86.12% 的相邻间隔落在 15.5–17.8 ms，只有 0.884% 靠近固定 144 Hz 的两刷或三刷。普通 ≥30 ms 的观测为 35 次，且 31 次有至少 30 ms 的轮询下界。均对应兼容取帧后较长的原帧对。采集回调到显示观察 P95 为 52.257 ms，NR/VFG GPU P95 为 5.155/16.407 ms。 [实际 G-SYNC 逐帧](<E:/项目/Veyra/logs/vfg-stability-20261206/observer221-active-vrr-realtime/display-analysis.json>) · [全窗节奏](<E:/项目/Veyra/logs/vfg-stability-20261206/observer221-active-vrr-realtime/vrr-window-shape.json>)

带前台复查的候选 Release 构建、`veyra_live_timing` 与 401 项合同检查通过。候选走正常自动全屏入口。焦点切换后记录到 `foreground-vrr-confirm` 的后台查询，驱动状态由等待确认更新为已激活。候选真 G-SYNC、GPU「实时」、同采集及 VFG 设置完成 600 秒。35,546 个显示 ID 全配对，原帧和生成帧各 17,773 张。两版均零观测跳号、重复帧身份和提交前丢弃。候选普通 ≥30 ms 观察到 71 次，54 次有至少 30 ms 的轮询下界，无超过 50 ms。显示间隔 P95/P99 为 18.734/25.668 ms，旧版为 18.024/19.308 ms。回调到显示 P95 为 54.741 ms，旧版为 52.257 ms。候选 NR/VFG GPU P95 为 5.555/16.145 ms，旧版为 5.155/16.407 ms。 [构建和回归](<E:/项目/Veyra/logs/vfg-stability-20261206/build-vrr-driver-status.log>) · [候选实际 G-SYNC](<E:/项目/Veyra/logs/vfg-stability-20261206/foreground-vrr-active-600/display-analysis.json>) · [显示间隔形态](<E:/项目/Veyra/logs/vfg-stability-20261206/foreground-vrr-active-600/vrr-window-shape.json>)

真 G-SYNC 两段原始采集相邻回调均无 45–55 ms 时间差，兼容取帧后约 50 ms 的帧对为旧版 99、候选 417 对。35 和 71 次普通长间隔全部发生在这类帧对的原帧到补帧之间。独立按同类帧对统计，长间隔占比为旧版 35/99、候选 71/417，原帧间距约 33 ms 的组内，两版均无 ≥30 ms。两轮独立输入的长帧对频率相差约 4.2 倍，保留分层统计供同比。 [源回调和取帧统计](<E:/项目/Veyra/logs/vfg-stability-20261206/foreground-vrr-active-600/source-interval-comparison.json>) · [同类帧对分析](<E:/项目/Veyra/logs/vfg-stability-20261206/foreground-vrr-active-600/vrr-source-pair-spacing.json>)

2.2.1 发布源码 `b111dec5` 的独立观察程序增加逐显示 ID 轮询与十分钟私有帧记录。RTX 5070、PCIe 4K60 P010 HDR、NR、原生 VFG 高 2×、兼容取帧、144 Hz G-SYNC 与旧版默认 GPU「高」优先级下，自然场景完成 600 秒。643,774 条私有事件零丢失，两种方法匹配全部 35,772 个显示 ID，原帧和生成帧各 17,886 张，重复帧身份为零。显示间隔 P95 为 21.427 ms，最长 35.520 ms。32 次普通间隔达到 30 ms，全部由轮询下界确认。31 次与兼容取帧拉长有关，另一次生成帧到同源原帧的实际提交间隔为 16.684 ms，旧显示 ID 保持至少 33.760 ms。采集回调到显示观察 P95 为 57.155 ms，NR、VFG GPU P95 分别为 5.752 和 16.977 ms。新旧本地包实际加载的 NR 与原生 VFG 核心 DLL 一致。 [2.2.1 十分钟](<E:/项目/Veyra/logs/vfg-stability-20261206/observer221-long-vrr-motion/display-analysis.json>) · [独立帧身份匹配](<E:/项目/Veyra/logs/vfg-stability-20261206/observer221-long-vrr-motion/independent-trace-crosscheck.json>) · [轮询下界](<E:/项目/Veyra/logs/vfg-stability-20261206/observer221-long-vrr-motion/poll-bounds-analysis.json>)

相同「实时」GPU 优先级下再跑 2.2.1 G-SYNC 600 秒。旧版 35,760 个显示 ID 全配对，原帧和生成帧各 17,880。当前候选为 35,897 个显示 ID，原帧 17,948、生成帧 17,949。普通 ≥30 ms 为 13/10 次，各例均达到轮询下界。原帧采集回调到显示观察 P95 为 57.112/53.740 ms，NR GPU P95 为 5.169/5.303 ms，VFG GPU P95 为 16.471/16.233 ms。各段的原始采集相邻回调无 45–55 ms 间隔，兼容取帧后的约 50 ms 原帧对则为 203/66。独立采集的源画面及两个版本的兼容取帧实现会影响事件率，13/10 次用于描述当次实测。 [旧版同优先级](<E:/项目/Veyra/logs/vfg-stability-20261206/observer221-long-vrr-realtime/display-analysis.json>) · [源帧对复算](<E:/项目/Veyra/logs/vfg-stability-20261206/observer221-long-vrr-realtime/source-interval-comparison.json>)

固定 60 Hz 候选的 694 次普通 33.335 ms 间隔逐帧复核。11 次同批生成帧到原帧的实际 Present 间隔为 18.502–20.395 ms，源帧跨三个 4K60 采集时隙，应用计划间隔为 24.236–25.496 ms。分类按源时序归到长兼容帧对，普通长间隔总数仍是 694。一张原帧在空刷新前 9.717 ms 已调用 Present，GPU blit 在调用前 15.906 ms 完成，下一批 VFG 的计时跨过空刷新。另一次被 DisplayLock 丢掉的生成帧，其 GPU 批次在空刷新后 1.174 ms 才结束，单独提前后面的原帧会让下一刷缺画面。 [固定刷新分类](<E:/项目/Veyra/logs/vfg-stability-20261206/confirmed-scanout-fixed60/ordinary-30ms-audit.json>) · [两次原始时间线](<E:/项目/Veyra/logs/vfg-stability-20261206/confirmed-scanout-fixed60/fixed60-independent-residual-events.json>)

在 5 段可重放的固定 60 Hz 事件中，较慢的三槽输入抬高了学习延迟，紧邻两槽输入的计划增加 4.687–7.479 ms。源 PTS 和采集锚点基本如常，5 张首发补帧在空刷新前已经就绪。按就绪与实际显示 ID 前移，5 段各有 18–46 张随后画面可连续显示，原来因 DisplayLock 省掉的一张生成帧可补入末尾，最终原帧仍在原刷新。另有 8 段首发条件相似，虽然第一张可以提前，后缀的某张补帧在拟提前的目标刷新后 9.034–12.183 ms 才在 GPU 完成。通用前移规则需对照这些后缀。 [源时钟与延迟分解](<E:/项目/Veyra/logs/vfg-stability-20261206/confirmed-scanout-fixed60/fixed60-residual-schedule-split.json>) · [连续显示重放](<E:/项目/Veyra/tmp/vfg-stability-20261206/fixed-spacing-review/confirmed-fixed60-phase-jump-catchup-evidence.json>)

按已确认原帧显示 ID 给下一张已就绪补帧抢回一刷。Release 和 `veyra_live_timing` 通过，随后用实际 C++ 决策逐 ID 回放。12 个去重后的连续窗口复现 341 个旧决策。试验把空刷新从 20 次减至 15 次，另外 8 个起点的空刷新在后续出现。撤回这组试验，保留已完成实卡验证的固定 60 Hz 显示反馈修复。 [已撤回的试验补丁](<E:/项目/Veyra/archives/vfg-stability-20261206/fixed60-steady-slot-trial.patch>) · [连续显示 ID 回放](<E:/项目/Veyra/tmp/vfg-stability-20261206/fixed-spacing-review/fixed60-steady-slot-trial-per-id.json>) · [构建回归](<E:/项目/Veyra/logs/vfg-stability-20261206/build-fixed60-steady-slot-trial.log>)

对实卡 G-SYNC 样本中的 16 次拉长帧对做最有利的重排。前后帧时间固定时，只移动中间原帧，较长的一段仍至少有 23.742–24.891 ms。把后续补帧也理想地提前到观察就绪时刻，下界仍有 20.40–22.40 ms。个别原帧推迟 8 ms 的试算让 19 张原帧错过前一张生成帧之后的 17.67 ms 目标，保留为离线对照。 [600 秒重放](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/phase-slot-study/confirmed-scanout-vrr.json>) · [120 秒原始采集重放](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/phase-slot-study/candidate-vrr-raw-neighbor-proof.json>)

补充区分 GPU 就绪、提交前丢弃和显示漏帧。固定 60 Hz 候选有 17,659 张原帧和 17,659 张生成帧记录就绪，其中 13 张生成帧因 DisplayLock 在提交前被丢弃。35,305 张已提交的显示帧中零确认提交后漏显。验收脚本按角色和原因记录 `FrameReady`、`Discarded`，用四轮实卡原始记录与独立的 CSV 核算对照一致。此前两次 45 秒门禁各有 2 次单刷新停留，原门禁允许这种停留，按本轮普通播放节奏标准计入失败。 [就绪与丢弃明细](<E:/项目/Veyra/logs/vfg-stability-20261206/frame-ready-and-prepresent-discard.json>)

固定 60 Hz 候选首末显示之间共有 35,999 次物理刷新可用，当前兼容取帧与 2× 生成一共提供 35,318 张已就绪的帧身份。即使每张都可以理想地占一个刷新，仍至少有 681 次刷新缺少新画面。实测空刷新为 694 次。这个下界限定为该输入取帧和已生成的帧数量，另行考虑就绪时间会进一步减少可用时隙。 [固定 60 Hz 占位核算](<E:/项目/Veyra/logs/vfg-stability-20261206/fixed60-refresh-fill-upper-bound.json>)

2.2.1 在实物固定 60 Hz、相同采集及 VFG 配置、GPU「实时」下独立录满 600 秒。完整提交记录确认至少 139 张提交后漏显，包括 92 张原帧和 47 张生成帧。旧版自动同步实际调用 `Present(0,0)`，候选走有序显示路径。旧版有 28 个刷新槽的 DXGI 显示 ID 冲突，排除后确认 16,873 张原帧和 17,725 张生成帧。至少 398 次旧显示 ID 持有两个刷新周期，最差无冲突完整 10 秒的 1% Low 即使按有利口径补齐也至多 29.999 fps。候选最差 10 秒同为 29.999 fps。原帧回调到显示 P95 旧版 63.217 ms，候选 66.140 ms。兼容取帧后约 50 ms 的原帧对旧版有 195 对，候选有 644 对。固定刷新对照确认候选提交后漏显减少，整体节奏和同等延迟标准仍未通过。 [2.2.1 固定 60 Hz 证据](<E:/项目/Veyra/logs/vfg-stability-20261206/observer221-long-fixed60-realtime/fixed60-stage-boundary-crosscheck.json>) · [旧版无争议区间复算](<E:/项目/Veyra/logs/vfg-stability-20261206/observer221-long-fixed60-realtime/ordinary-30ms-uncontested-audit.json>) · [源帧对时间线](<E:/项目/Veyra/logs/vfg-stability-20261206/observer221-long-fixed60-realtime/source-interval-comparison.json>)

## 2026-12-06 固定 60 Hz 显示反馈与取帧回放

用 7,193 次实卡 P010 回调重放当前选择器，所有取帧和跳过结果与实测一致。3,555 个被比较器识别的新画面均在首拷贝进入。82 个约 50 ms 的间隔里有 13 个两个中间输入均与上一张有效 P010 画面逐字相同，其余带少量原始码值差异。完整的 6 次 G-SYNC 长间隔中，B 从到达到生成帧观察就绪花 25.23–25.67 ms，现有下一 60 fps 时隙还差 10.66–14.36 ms。改取第一拷贝或只挪送显时机无法补足这些输入间隔。 [选择器回放](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/raw-sampler-study/result.json>) · [原始码值和生成就绪](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/raw-sampler-study/supplement.json>)

无切镜的 720p 无损素材把 2,850 个已知不同的画面按 60 Hz 传输，分段将 `2+2` 个刷新改成 `3+1`，逐帧哈希核对输入。G-SYNC 原生 VFG 高 2× 的三个 85 秒回放中，兼容取帧有 23 次普通 ≥30 ms，采集模拟到显示观察 P95 44.147 ms。自动去重为 1 次、53.602 ms，自动去重开既有帧节奏修复为 23 次、45.113 ms。三个窗口中都没有在可核对区间内漏掉真实原画面、重复显示同一个输入原画面或从相同的端点画面生成补帧。输入夹具和帧哈希是模拟，显示 ID 来自物理屏幕。此对照没有得到同时满足长间隔和延迟门槛的替代取帧策略。 [输入帧校验](<E:/项目/Veyra/tmp/vfg-stability-20261206/cadence-fixture/input-receipt.json>) · [兼容取帧](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-poll-51/known-picture-scanout.json>) · [自动去重](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-poll-52/known-picture-scanout.json>) · [自动去重与帧节奏修复](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-poll-53/known-picture-scanout.json>)

固定 60 Hz 记录中两次已确定的应用侧时隙误判发生在源 6034 与 21190。前一张生成帧的 DXGI ID 5811 和 20711 实际在目标刷新显示，在约 0.734 和 0.709 ms 后分别取得确认。调度器用 Present 回调和估计拷贝时间算晚一格，使下一张已就绪原帧错过可用刷新，并挤掉随后已生成的画面。两个时间线用新的 `confirmPreviousVblank` 独立回放，确认后各恢复一张原帧与一张生成帧相邻显示，后一张原帧的目标原样，真实晚到和数据缺失维持旧判断。228 次长兼容帧对仅提早原帧会把空缺挪到下一张。本次保留物理时隙阈值和容量保护，只在已有合格的实物 60 Hz 一刷一帧路径消费上一张有序提交的精确显示 ID。利用原有后台探针的快照，锁竞争或统计不可用时保持原判断。 Release 构建、`veyra_live_timing` 和 45 秒原生 CUDA VFG 物理固定 60 Hz 门禁通过。 [两个时隙回放](<E:/项目/Veyra/tmp/vfg-stability-20261206/fixed-spacing-review/replay-false-latch.cpp>) · [固定 60 Hz 门禁](<E:/项目/Veyra/logs/vfg-stability-20261206/confirmed-scanout-native-fixed60-gate/gate-result.json>) · [DXGI 帧统计定义](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/ns-dxgi-dxgi_frame_statistics)

新候选固定 60 Hz 实卡 600 秒完成，RTX 5070、4K60 P010 HDR、NR、原生 VFG 高 2×、兼容取帧。28 次反馈更正中 19 次在正确的下一刷新显示指定画面，其中 14 个连续四帧序列进一步核实补帧、原帧、下一补帧、下一原帧都依次上屏。实际显示 35,305 张，原帧 17,659，生成帧 17,646，零确认漏显或重复帧身份。非切镜 33.335 ms 间隔 694 次。按同一源时序口径，长兼容帧对从上一轮的 574 次到本轮 650 次，其余由 50 次到 44 次。两次实卡输入独立，采集回调到显示 P95 为 67.289/66.140 ms。全窗口未达到普通播放无长间隔的目标，反馈更正单独得到实证。 [逐帧校正确认](<E:/项目/Veyra/logs/vfg-stability-20261206/confirmed-scanout-fixed60/confirmed-slot-results.json>) · [实卡时间线](<E:/项目/Veyra/logs/vfg-stability-20261206/confirmed-scanout-fixed60/ordinary-30ms-audit.json>) · [最终自动回归](<E:/项目/Veyra/logs/vfg-stability-20261206/build-confirmed-scanout-final-unit.log>)

上述恢复的 14 次里，下一张原帧在已确认显示后 12.488–12.847 ms 调用 Present，最短距 5 ms 复核点还有 7.488 ms。9 次未马上恢复下一刷的反馈都已逐帧配对，原帧走约 50 ms 兼容帧对的自然计划，单独提前会把空刷新移到后一张补帧，至少 3 张后一补帧在该刷新时限前仍未观察到就绪。保留原目标时隙。 [未恢复校正的提交和就绪证据](<E:/项目/Veyra/tmp/vfg-stability-20261206/fixed-spacing-review/fixed-60-unrecovered-scanout-confirmations.json>)

恢复 NVIDIA 原 G-SYNC 设置后，同一候选在采集卡上完成 600 秒。599 个监测点均为 144 Hz，驱动激活位为 false，显示间隔主要落在固定 144 Hz 的两刷和三刷。原帧 17,948、生成帧 17,949，全部和显示 ID 配对，无未命名提交或重复帧身份。10 次间隔达到 30 ms，全部对应长兼容帧对，轮询下界也证实 10 次至少停留 30 ms。采集回调到显示观察 P95 53.740 ms。此前实际激活 G-SYNC 的候选为 55.011 ms，驱动状态和采集时段不同。该轮零次触发固定 60 Hz 校正。保留可单独核验的源码补丁和原回退点。 [完整逐帧](<E:/项目/Veyra/logs/vfg-stability-20261206/confirmed-scanout-vrr/ordinary-30ms-audit.json>) · [显示 ID 轮询下界](<E:/项目/Veyra/logs/vfg-stability-20261206/confirmed-scanout-vrr/poll-bounds-analysis.json>) · [候选源码补丁](<E:/项目/Veyra/archives/vfg-stability-20261206/confirmed-scanout-candidate.patch>)

## 2026-12-06 原帧呈现的硬件调度与 P010 取证

用本机 RTX 5070、PCIe 采集和 G-SYNC 的已有 PresentMon/DxgKrnl 记录核对三组同帧对生成帧→原帧。实际显示间隔 31.443、30.999、30.138 ms，均为正常播放。原帧 GPU blit 已完成。Present 排入的小图形包一直等到下一批 CUDA 结束，约 70 µs 后完成，再按同一提交序号关联 MPO 平面翻转。健康近邻则在 CUDA 运行约 2.06 ms 后借出约 55 µs 给原帧图形包，再继续 CUDA。Windows 呈现队列等待的是它自己的图形信号，具体硬件调度策略会选择何时切换。 [对应的翻转与硬件上下文](<E:/项目/Veyra/tmp/vfg-stability-20261206/archival-etw-real-flip-bridge.json>)

同三例的下一张生成帧实际截止时间分别在原帧 Submit 后 16.177、16.340、16.250 ms。若每次都等到健康原帧翻转所需的图形工作完成才派发 CUDA，乐观估计只给下一帧留出 +0.034、−1.305、−0.257 ms，下游拷贝和送显尚未计入。归档的逐帧应用 GPU fence 在 Present 之前，Present 之后的退休信号属于 DXGI 内部队列。串行等待方案不足以维持下一帧时隙。

受控 G-SYNC 回放使用同一 720p30 素材、原生 VFG 高 2× 和进程内 `VEYRA_TEST_VFG_DELAY_MS`。三轮各 17 秒的短测为原时序 2 次、延后 2 ms 零次普通 ≥30 ms，随后各 90 秒的同素材回放为 1 次和 3 次，明确 `DisplayCapacity` 丢生成帧也是 1 次和 3 次，输入收到到上屏观测 P95 43.393→45.378 ms。统一延后方案淘汰。 [短对照](<E:/项目/Veyra/logs/vfg-stability-20261206/native-cuda-dispatch-phase-ab/trials.json>) · [原时序长对照](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-poll-21/trial-fg-coverage.json>) · [延后长对照](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-poll-22/trial-fg-coverage.json>)

同 90 秒回放单独用 `VEYRA_TEST_PRESENT_QUEUE_PRIORITY=high`，D3D12 独立呈现队列实际优先级 100。八次 ≥30 ms 均为已知切镜省帧，普通长间隔和呈现容量丢生成帧各零次，延迟 P95 43.361 ms。原时序样本只有一次普通长间隔，须看实卡样本再判断。 [高队列回放](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-poll-31/trial-fg-coverage.json>)

P010 在已有判重诊断中记录比较器已算出的未舍入最大分量差。到期采集样本严格匹配比较参考，且选择器最近保留的实卡样本也严格匹配同一画面 ID 时，日志标记对应保留帧。CPU 用例确认 Y/UV 最末字参与比较，一码差值不会被舍入成精确相等。Release 构建和 `veyra_live_timing` 通过。 [P010 字级用例](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/p010-word-exact/result.txt>) · [构建](<E:/项目/Veyra/logs/vfg-stability-20261206/build-p010-proof.log>)

实卡首次 P010 诊断完成 600 秒。记录 527 次到期判重，其中 20 次可证明原始 P010 与上一张采样保留帧相同。36 个能配对的长源帧间隔中有 1 个取得同样的逐帧证据。另有差值的样本仍须独立图像证据才能判定噪声或新画面。 [原帧证据](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr-p010-raw-equality/p010-repeat-proof.json>)

验证旧按刷新计数取样方法时，普通队列内窗 35,422 次提交均有 `S` 或 `O` 显示 ID。9,210 个已命名的 ID 缺少对应 `O` 时间点，其中 9,209 个与有时间点的 ID 使用同一 SyncRefreshCount。旧 `O` 记录的 8,732 个跨过中间 ID 的长间隔不能判给播放器。停止独立进程的旧方法高队列录制，改用已有 `D` 日志按显示 ID 保留首次成功轮询时刻，固定刷新分析仍采用自己的刷新周期证据。合成回归覆盖同一刷新计数两个真实 ID，原有受控回放仍能识别三次普通长间隔和两次切镜。 [旧记录的覆盖分解](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr-p010-raw-equality/refresh-poll-coverage.json>)

约 33 ms 的豁免要求同一源帧有切镜重置记录，显示序列由原帧直接接原帧，该帧没有生成帧提交，且提交与显示间隔吻合。以 30 ms 为审计起点，出现普通长间隔时该项失败。按 `D` 重跑的普通队列 600 秒记录了 35,380 个显示 ID，原帧和生成帧各 17,690 个，没有缺失的提交 ID 或重复的帧身份。92 次观察间隔达到 30 ms，全部对应兼容模式判重造成的长帧对，且没有切镜豁免。相邻显示 ID 间的轮询记录证实其中 73 次旧帧确实停留至少 30 ms，最长可证停留 33.266 ms。92 对的到期采样中有 4 对与对应的保留原帧逐字相同。固定 144 Hz 的旧候选记录按物理刷新计数重审，44 次达到 30 ms，其中 41 次是长帧对，3 次在提交后发生，全部计为未通过。 [G-SYNC 逐帧](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr-id-polls-normal/ordinary-30ms-audit.json>) · [轮询间隔下界](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr-id-polls-normal/poll-bounds-analysis.json>)

同配置单独使用高优先级呈现队列跑满 600 秒，读回实际优先级 100。记录了 35,464 个显示 ID，原帧和生成帧各 17,732 个。75 个非切镜长间隔中，72 个是兼容模式长帧对，另有 3 个同帧对的原帧及时提交，显示观察间隔为 32.317、31.257、30.830 ms，应用提交间隔为 16.797、16.582、16.741 ms。普通队列同样本口径下该类型零次。普通和高队列的采集回调到显示观察 P95 为 55.011 和 54.614 ms，采集丢帧计数增量为 0 和 1。高队列未通过，保留普通队列默认值。 [呈现优先级实卡对照](<E:/项目/Veyra/logs/vfg-stability-20261206/presentation-priority-physical-ab.json>) · [高队列轮询下界](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr-id-polls-high/poll-bounds-analysis.json>)

对同一批 P010 活动像素构造 56 次对照，2.2.1 的 SSE 和当前 AVX2 在画面 ID、重复判定、超限数、最大差和延迟提交上完全一致，覆盖 Y/UV 阈值、行尾、填充及孤立大差异。独立实卡时段的到期判重次数无法归因到这个 SIMD 改动。 [P010 比较器对照](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/p010-221-parity/parity-result.txt>)

RTX 5070 和同一 PCIe 4K60 P010 HDR、NR、VFG 高 2×、60→30 兼容配置在物理固定 60 Hz 下测满 600 秒，598 个有效监测点均确认 VRR 关闭。正常退出且单交换链，35,374 个提交均有显示 ID，其中原帧 17,696，生成帧 17,678。显示帧率 58.957，P50 16.667 ms，P99 和最大值同为 33.335 ms，采集回调到显示 P95 67.289 ms。624 次两刷新间隔全数计为失败，无切镜豁免。567 次属于拉长的兼容帧对，其中 339 次在原帧→生成帧，228 次在生成帧→原帧。另有 31 次应用提交本身已经拉长，26 次提交间隔不足 21 ms 但错过一个屏幕刷新。339 个拉长的第一时隙中 296 个在下一 60 fps 时隙之后才观察到生成帧就绪。 [实际固定 60 Hz 显示](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-fixed60-id-polls/display-analysis.json>) · [逐帧归因](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-fixed60-id-polls/ordinary-30ms-audit.json>)

固定 60 Hz 另跑 180 秒，只把 60→30 换成原有规则取样。实际显示 59.948 fps，P99 16.667 ms，仍有 9 次非切镜 33.335 ms。原帧 5,526、生成帧 5,264。稳态样本之间 `repeatsHeld` 增加 267，表示软件保留了判定为同画面的原始采样。它改善刷新节奏并保留了对照的取帧行为，仍未达到当前标准。恢复显示器 144 Hz 及 NVIDIA 原 G-SYNC 全屏和窗口设置。 [规则取样逐帧](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-fixed60-original-control/ordinary-30ms-audit.json>) · [显示统计](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-fixed60-original-control/display-analysis.json>)

恢复 G-SYNC 后的 120 秒原始采样诊断记录了每个回调的 P010 比较字段。6 次长间隔全部对应长的兼容帧对。其中 2 次，A 和 B 之间两个实际回调的活动画面分量逐字等于保留的 A。测量窗内共有 13 条这样的到期判重链，4 个其他长间隔的样本仍待区分采集噪声和画面细微变化。 [P010 中间回调逐帧](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr-raw-neighbor-proof/p010-raw-neighbor-proof.json>)

2.2.1 的原生 VFG 使用 CUDA 主上下文，当前高档默认用隔离上下文保护已知的静帧冻结和 Ada 错误。在同一 G-SYNC 90 秒受控素材里用 `VEYRA_TEST_VFG_PRIVATE_CONTEXT=0` 测这一个变量，确认实际选中主上下文。7 次切镜可豁免，另有一次同帧对提交后长间隔和一次容量丢生成帧，原帧到显示观察 P95 43.510 ms。原时序隔离对照也各有一次，P95 43.393 ms。未采纳主上下文。 [主上下文回放](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-poll-41/ordinary-30ms-audit.json>) · [生成帧核对](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-poll-41/trial-fg-coverage.json>)

原样 G-SYNC 实卡配置单独开启 VFG 性能优化版，实际加载 DirectML，在 5070 上记录 180 秒。VFG 整批 GPU 耗时 P95 14.129 ms，采集回调到显示观察 P95 57.010 ms。显示原帧和生成帧各 5,295 个，分别配对到唯一身份。仍有 6 次拉长兼容帧对造成的非切镜长间隔，最长观察值 35.358 ms。这次短对照未达标。修复留在原分支，以已存档基线为退路。 [性能优化版实卡](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr-dml-capture-180/display-analysis.json>) · [逐帧分类](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr-dml-capture-180/ordinary-30ms-audit.json>)

## 2026-12-06 旧版对照与 DXGI 容量恢复

在 `codex/vfg-test-no-radio-20261206` 为未提交的诊断改动和现有产品状态建立 `checkpoint/pre-vfg-stability-20261206`（`10286f1d`）。源差异、原诊断可执行文件、相对提交及运行目录记录归档至 E 盘。 [基线归档](<E:/项目/Veyra/archives/vfg-stability-20261206/baseline.json>)

`logs(3).zip` 与此前「卡顿日志 (2)」的两个 ZIP 成员逐字节一致。日志包含 v2.2.1 时代的采集相位和 XeSS 能力字段。稳定段是 RTX 4080、固定 144 Hz、1440p60 P010 HDR 经 SR 到 4K、兼容 60→30、NR 关闭、原版 VFG 高 2×。两次 VFG GPU 长尾 110.78/102.27 ms，随后约两秒应用提交速率降低至约 30 fps。新给的本机目录身份为 2.1.1，另外下载发行页的 2.2.1 NVIDIA 便携包，通过发行 SHA-256 核验；EXE 对应源码 `b111dec5`。2.2.4 AMD 反馈包含固定 120 Hz 下 4× 降到 2×，两条降档附近日志的 Blit P95 都是 5.934 ms，整组预算跳到 51.536 ms。防闪烁的 0.51 ms 只包含第一个生成子帧。 [附件证据](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/feedback-evidence.json>)

DXGI 等待通知异常时，直播原帧进入容量等待后，每隔 20 ms 有界核对一次已提交与已退役计数，确认交换链有容量才放行。恢复时未读到通知，下一次通知会再核对退役计数，避免迟到通知放行第二次。保留原有 250 ms 过期队列保护。当前 60→30 判重、VFG 预算和固定刷新锁帧策略采用存档基线的行为。

通过 `build-candidate.cmd` 构建 Release，`ctest -R ^veyra_live_timing$` 通过。实卡 VFG 高 2×、同一 G-SYNC 输入注入一次容量通知缺失，第 480→481 个显示 ID 的观测间隔由 283.103 ms 降到 54.146 ms，候选版恢复未清空队列。720p60 运动源集成重放维持补帧并正常退出，最长原帧进展间隔 64.749 ms。 [实卡故障注入比较](<E:/项目/Veyra/logs/vfg-stability-20261206/capacity-fault-ab.json>) · [集成重放](<E:/项目/Veyra/logs/vfg-stability-20261206/capacity-fault-replay-console.txt>)

RTX 5070 实卡 G-SYNC 开启，4K60 P010 HDR、NR、兼容 60→30、VFG 高 2×，各记录 600 秒。基线和候选最长显示 ID 观测间隔 35.641/33.991 ms，超过 30 ms 分别 37/39 次，50 ms 以上均为零。原帧采集回调到显示观测 P95 47.710/52.912 ms。原帧预定送显时间相对回调的 P95 45.462/51.163 ms，实际 Present 相对预定时间 P95 0.346/0.340 ms，呈现容量等待最大 1.714/2.187 ms。两次稳定窗口均未走早恢复。曾同步记录的同机 PresentMon 参考里 37,309 个显示帧都配对到 DXGI，DXGI 首次观察时刻比 ETW 显示事件晚 P50 0.497 ms、P95 1.021 ms。本轮普通账户启动 PresentMon 返回 ETW 权限不足。 [基线](<E:/项目/Veyra/logs/vfg-stability-20261206/baseline-vrr/display-analysis.json>) · [候选](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr/display-analysis.json>) · [延迟分解](<E:/项目/Veyra/logs/vfg-stability-20261206/latency-matched-candidate-vrr.json>) · [同机时间标定](<E:/项目/Veyra/logs/vfg-stability-20261206/dxgi-etw-calibration.json>)

第一次 60 Hz 预检实际仍由 NVIDIA 驱动走 VRR。通过 NVIDIA App 临时关闭全局 G-SYNC 并核实 vrrActive=false 后复跑。物理 60 Hz 门禁 45 秒通过，真实上屏 1% Low 59.998 fps，零丢显、零多刷新停留。窗口使用完整物理显示测试并恢复 144 Hz 刷新率。 [物理 60 Hz 门禁](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-confirmed-60hz-gate/gate-result.json>)

固定 144 Hz 实卡两轮各记录 600 秒。基线到候选的显示帧间隔 P99 从 27.779 降至 20.834 ms，最大均为 34.724 ms，原帧回调到显示 P95 从 57.557 降至 56.114 ms。基线 607 个超出正常三个刷新周期的间隔中有 596 个对应 523 对实际相隔约 50 ms 的原帧。中间的采集回调连续，兼容模式判重后形成长帧对。候选有一张原帧已经提交但没有取得显示时隙，触发附近记录到窗口合成状态变化，呈现容量早恢复未启用。 [固定 144 Hz 基线](<E:/项目/Veyra/logs/vfg-stability-20261206/baseline-fixed144-confirmed/display-analysis.json>) · [固定 144 Hz 候选](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-fixed144/display-analysis.json>) · [原帧跨度归因](<E:/项目/Veyra/tmp/vfg-stability-20261206/fixed144-source-gap-evidence.json>)

发行版 2.2.1 原包在同一台 RTX 5070、固定 144 Hz 下实卡运行 6 分钟，正常退出。另用相同发行源码增加只读显示探针，复跑 6 分钟。探针记录 21,569 个显示 ID，平均 59.913 fps，P99 20.834 ms，超过正常三个刷新周期 11 次，其中 4 次达到 30 ms，零确认漏显。当前候选的 10 分钟分别为 280 次和 44 次。两版使用相同采集和 VFG 设置，GPU 调度实际分别为旧版默认「高」和候选「实时」，PS5 源分别采集。发行包没有当前探针，逐帧数字来自同源码复跑。 [2.2.1 探针对照](<E:/项目/Veyra/logs/vfg-stability-20261206/observer221-fixed144/display-analysis.json>) · [原包应用日志对照](<E:/项目/Veyra/logs/vfg-stability-20261206/fixed144-stock-log-comparison.json>)

按逐帧验收标准，只有同源帧、同场景代际的 CPU 切镜重置记录与该批主动省略生成帧同时出现，才豁免由此产生的约 33 ms。两轮 G-SYNC 中，基线的 37 次由 4 次显示观测缺样、31 次兼容模式原帧间隔拉长与 2 次提交后异常构成，候选的 39 次分别为 3、34、2 次。稳态没有这种切镜重置。4 次提交后异常的应用提交间隔为 16.74–17.10 ms，原帧 GPU 拷贝提前约 13.7–14.8 ms。需要这一轮的 ETW 显示时点核实。 [逐事件分类](<E:/项目/Veyra/tmp/vfg-stability-20261206/vrr-long-gap-attribution.json>)

全部 65 次长原帧对的中间采集回调存在。判重阈值在新旧版本的 2,892 次 P010 SSE/AVX2 对照中一致。基线 13 次与候选 12 次的补帧在上一原帧被观察到至少 30 ms 后才完成，完成到 Present 约 0.27–0.51 ms。约 50 ms 的真实原帧间隔在高 2× 下只有一个中间画面，平均间隔为 25 ms。需要独立源画面证据才能判断其间被跳过的帧是否误判。 [P010 代码对照](<E:/项目/Veyra/tmp/vfg-stability-20261206/feedback-agent/p010-diff/result.txt>)

恢复 NVIDIA 驱动的 G-SYNC 全屏与窗口模式，确认 MAG 276QRM32 回到 2560×1440、144 Hz。用固定 30 帧无切镜的 4K 测试素材走软件解码、性能优化版 VFG 高 2×，物理 G-SYNC 显示观察 45.033 秒。2,698 个显示 ID 连续，最长 22.088 ms，应用提交 P99 17.973 ms，未见 30 ms 间隔。这组用于核对可控输入，实卡使用原生 CUDA VFG 和兼容 60→30。 [恒定输入实测](<E:/项目/Veyra/logs/vfg-stability-20261206/steady-30-to-60-vrr-verified/display-analysis.json>)

候选交换顺序后的 G-SYNC 实卡转镜持续 360 秒，执行全套 48 条控制指令。该段 21,577 个显示 ID 都关联到应用帧，原帧 10,789，生成帧 10,788。显示观测间隔 P99 21.802 ms，最大 28.852 ms，30 ms 以上零次。亮度环连续在线读取覆盖实测第 172.408 秒至结束，可配对 4,541 组有运动的实际显示三帧，未见生成帧复制运动端点。 [候选转镜](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr-reverse/display-analysis.json>) · [运动帧核对](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr-reverse/visible-motion-audit.json>)

向下检查 25 ms 门槛，候选该轮有三次普通播放事件。两张生成帧前的有效原帧跨度为 44.812 和 42.080 ms，采集回调入口已经间隔 44.964 和 41.922 ms，跨过的中间采集样本是正常奇偶取样。两次 VFG GPU 耗时 16.10 和 15.94 ms，计算后很快 Present。另一次帧间隔观测 28.852 ms，生成帧和同批原帧实际相隔 16.827 ms 提交，需 ETW 对齐显示时点。核实既有同机 ETW 的独立真实案例，原帧 GPU 拷贝提前 11.316 ms，CPU 提交相隔 16.678 ms，显示相隔 27.729 ms，延迟出现在提交之后的呈现链。这些事件不属于切镜保护。 [实时输入证据](<E:/项目/Veyra/tmp/vfg-stability-20261206/vrr-reverse-ordinary-25ms-timing.json>) · [实际上屏 ETW](<E:/项目/Veyra/logs/vfg-stability-20261206/verified-prior-after-submit-gap.json>)

原基线用同一套 48 条转镜指令跑 360 秒，同样显示 21,577 帧。显示观测 P99 21.815 ms，最长 34.584 ms，发生在同一批生成帧和原帧之间。两帧应用提交相隔 16.825 ms，原帧可用状态提前 34.573 ms，未见切镜保护。基线和候选同场景 VFG GPU P95 都是 16.268 ms，回调到显示观测 P95 分别为 53.194 和 53.501 ms。基线画面诊断覆盖整轮，有运动的 8,765 组三帧未见端点复制。 [基线转镜](<E:/项目/Veyra/logs/vfg-stability-20261206/baseline-vrr-reverse/display-analysis.json>) · [基线亮度样本](<E:/项目/Veyra/logs/vfg-stability-20261206/baseline-vrr-reverse/visible-motion-audit.json>)

原版 60→30 选项在相同转镜动作下单独跑 180 秒。显示 10,789 帧，最长观测间隔 22.075 ms，无 25 ms 间隔或漏显迹象。全程可核对的 4,356 个运动生成帧均与两个端点不同。兼容模式在这套动态路线也未触发重复跳过，因此此对照不用于判定兼容模式是否误判静态场景。 [原版模式对照](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr-original-control/display-analysis.json>) · [画面对照](<E:/项目/Veyra/logs/vfg-stability-20261206/candidate-vrr-original-control/visible-motion-audit.json>)

2.2.1 固定 144 Hz 对照中，两次 34.723 ms 事件可配对到约 49.649 和 50.071 ms 的保留原帧间隔。中间两张采集样本的回调都存在，生成帧晚于时限 5.612 和 5.011 ms。超过三个刷新周期的总量在 2.2.1 更少，长帧对本身已在旧版记录中出现。原帧归因只覆盖旧版私有帧追踪的前约 103 秒，360 秒显示 ID 由独立探针记录。

2.2.1 探针版在 G-SYNC 同动作对照中跑满 180 秒，显示 10,788 帧。最大 34.222 ms，连接同一批第 1 张生成帧和原帧，两次 Present 相隔 16.762 ms。旧版也存在提交正常后出现观测长间隔的情况。原版 CUDA VFG 高 2× 的固定 30 帧 4K 回放另跑 45.014 秒，观察到 2,698 个显示 ID，最长 22.003 ms。 [2.2.1 转镜](<E:/项目/Veyra/logs/vfg-stability-20261206/observer221-vrr-motion/display-analysis.json>) · [原版 VFG 恒定输入](<E:/项目/Veyra/logs/vfg-stability-20261206/steady-30-to-60-vrr-native/display-analysis.json>)

物理 G-SYNC 下回放带有两次已知切镜的 720p30 素材。初轮 17.042 秒中，切镜两次完成重置，下一批只显示原帧。应用提交间隔为 33.394/33.579 ms，显示观测间隔为 34.156/34.527 ms，这两次按计划省略补帧。另有三个 34.50–34.74 ms 间隔发生在普通播放，同帧对两次 Present 仍约 16.7 ms。 [两类逐帧记录](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr/ordinary-30ms-audit.json>)

仅在 `VEYRA_TEST_SCANOUT_POLL_BOUNDS` 和私有文件追踪同时开启时，增加 DXGI 显示 ID 变化的轮询边界。Release 增量构建和 `veyra_live_timing` 通过。带切镜素材的重复测试再次得到两次切镜省帧和三次普通延迟。对于三次普通延迟，成功调用 DXGI 显示统计的最长间隔为 1.199–1.455 ms。系统继续报告旧显示 ID 至少 33.447–34.035 ms，原帧的应用提交分别只比前一张生成帧晚 16.671–16.717 ms。这组把异常缩小到应用提交之后的显示或统计更新链，两次切镜保留为独立类别。 [轮询边界](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-poll-1/poll-bounds-analysis.json>)

上述轮询版回放的三次普通长间隔中，应用原帧所用的 GPU blit 分别提前 14.955、15.086、14.202 ms 完成。接下来的原生 VFG GPU 批次在原帧 Present 前后 0.023 ms 内进入，约 15.5 ms 后结束，DXGI 在提交后 19.566–20.678 ms 才报告原帧 ID。505 个可配对观察里，107 个在相同的 ±0.05 ms 窗口，三次普通长间隔均在该窗口，也有 104 次未达到 30 ms。批次开始与卡顿发生存在时间关联，当前缺同轮 Windows 翻转和 GPU 队列事件，具体阻塞点未定。 [GPU 完成与上屏顺序](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-poll-1/vfg-stage-vs-display-return.json>) · [全样本对应](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-poll-1/same-phase-vfg-overlap.json>)

用同一 720p30 素材和同一 G-SYNC 呈现路径，把原生 VFG 切换为 DirectML 性能优化版，高 2× 两轮各跑 17 秒。四次 ≥30 ms 都逐帧对到已知切镜，没有普通 ≥30 ms。关闭增强后用 720p60 以 `Present(1, 0)`、交换链容量 1 和物理 G-SYNC 匹配送显条件，50.043 秒观察到 2,997 个显示 ID，最长 21.921 ms。这三组记录用于缩小提交后停顿的范围。 [性能优化版首轮](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-perf-poll-1/poll-bounds-analysis.json>) · [性能优化版第二轮](<E:/项目/Veyra/logs/vfg-stability-20261206/controlled-scene-cut-vrr-perf-poll-2/poll-bounds-analysis.json>) · [匹配呈现条件的无增强对照](<E:/项目/Veyra/logs/vfg-stability-20261206/steady-60-vsync-no-fg-vrr-poll/display-analysis.json>)

## 2026-12-06 用户卡顿诊断与呈现容量长停顿

复核四份 4080 五分钟诊断和两份补充日志。四份诊断的 144 Hz 运行共 1,190 个有效状态样本，均记录 VRR 未激活。RTX 4080 的 P010 60→30 兼容模式有连续采集约 16.66 ms、但保留的原帧间隔 50–66.65 ms 的实例，生成帧因此错过既定时限。启用优化版 VFG 后仍能复现这一取帧间隔。另一份 4080 稳态日志在 NR 关闭时记录两次 VFG GPU 区间 110.78/102.27 ms，CPU 提交和 Present 正常。3070 的 USB YUY2 日志缺少体感异常对应的上屏事件。 [逐帧复核](<E:/项目/Veyra/tmp/vfg-field-diagnostics-20261206/verified-diagnostic-traces.json>) · [保留帧与跳过帧](<E:/项目/Veyra/tmp/vfg-field-diagnostics-20261206/retained-frame-evidence.json>) · [两份补充日志](<E:/项目/Veyra/tmp/vfg-field-diagnostics-20261206/logs-native-logs.json>)

先前本机 5070 G-SYNC 开启的后台跟踪在开 NR 组跟踪约 46 分钟时捕获到 319.41 ms 上屏间隔。当帧 NR/VFG 正常，恢复时 Present 调用 0.69 ms，呈现容量等待达 250.4 ms，随后报告提交/退役计数均为 165,966。GPU 跟踪与 CPU 线程记录支持将此例与之前的 GPU 超时分开处理。等待事件未及时给出容量的具体驱动原因仍待复现。 [应用日志](<E:/项目/Veyra/logs/vfg-nr-queue-ab-20261206/b-nr-vfg/veyra-qml.log:49144>) · [GPU 核对](<E:/项目/Veyra/tmp/vfg-field-diagnostics-20261206/local-319ms-hardware.json>) · [上屏和线程核对](<E:/项目/Veyra/tmp/vfg-field-diagnostics-20261206/local-319ms-present-and-thread.json>)

在原分支保留基线，先分别验证实时呈现容量提前核对与 60→30 原帧时限，再验证 GPU 队列超时期间可用原帧的呈现路径。144 Hz 用实际应有的刷新节奏判断额外漏显，60/120 Hz 继续跑既有硬门槛。多配置动态实测每组稳定 15 分钟，另做至少 60 分钟 G-SYNC 长测。现阶段完成证据整理和方案，产品代码没有变更。

## 2026-12-06 NR 开关下的实卡上屏与 GPU 队列 A/B

沿用 `codex/vfg-test-no-radio-20261206` 的私有诊断构建。两份私有档案逐字段对照，只有 NR 节点启用位不同。RTX 5070、144 Hz G-SYNC Compatible、PCIe 4K60 P010 HDR、60→30、原生 VFG 高 2×、实时 GPU 优先级。开 NR 组使用原 1440p 设置。`study.py` 每组完整采集 600 秒。PresentMon 按 QPC 对上应用帧，DxgKrnl 保留硬件调度上下文、队列和跨 D3D12/CUDA 的共享 fence。VFG SDK 流的 CUDA 计时用于判断模型阶段何时完成。应用调度沿用原分支。

| 稳态 10 分钟 | 实际呈现条数 | 上屏间隔 P99 | 最大上屏间隔 | ≥30 ms | ≥100 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| 关 NR | 36,099 | 18.12 ms | 34.69 ms | 6 | 0 |
| 开 NR 1440p | 35,999 | 18.48 ms | 35.54 ms | 11 | 0 |

两组记录均逐帧绑定到应用，PresentMon 均未标记提交后丢显。关 NR 组 VFG GPU P95 19.40 ms、最大 20.15 ms。开 NR 组 NR GPU P95 5.18 ms、最大 6.30 ms，VFG GPU P95 16.18 ms、最大 16.56 ms。开关比较在各自约 60 FPS 采集下完成，VFG 耗时差额为实测观察，未控制 GPU 时钟，不归因给 NR 开关本身。 [关 NR 逐帧数据](<E:/项目/Veyra/logs/vfg-nr-queue-ab-20261206/a-vfg-only/static-joined-results.json>) · [开 NR 逐帧数据](<E:/项目/Veyra/logs/vfg-nr-queue-ab-20261206/b-nr-vfg/static-joined-results.json>)

开 NR 后持续录制等待用户确认实玩窗口。通知后的快照覆盖 483.95 秒，最大真实上屏间隔 40.27 ms，NR/VFG 最大 6.34/16.87 ms。最慢一例为源 38381。采集端 38380→38381 的原始 PTS 相隔 34.35 ms，回调相隔 34.76 ms。60→30 取出的两张原帧 38379→38381 到达相隔 51.15 ms。38381 进入管线相对回调晚 6.72 ms，进入后 26.87 ms 生成就绪。插帧就绪比既定送显时间晚 12.33 ms，同一批原帧随后的提交与它只隔 13.09 ms。NR 5.11 ms，VFG 16.14 ms，实际提交的 DXGI 调用 0.34 ms。该次主要延迟起在采集回调和现有插帧时限之间。这段没有复现上轮百毫秒级 GPU 停顿。 [连续录制快照](<E:/项目/Veyra/logs/vfg-nr-queue-ab-20261206/b-nr-vfg/after-notice-joined-results.json>) · [采集回调与补帧时间](<E:/项目/Veyra/logs/vfg-nr-queue-ab-20261206/b-nr-vfg/late-source-correlation.json>)

用户确认已进入人流密集区后连续取 122.682 秒，7,394 张实际呈现全部配对，原帧与生成帧各 3,697 张，PresentMon 丢显 0。上屏 P99 18.40 ms，最慢 39.82 ms，30 ms 以上 4 次，100 ms 以上 0 次。NR/VFG GPU 耗时最大 6.26/16.81 ms。最慢一例的源 78327，在采集入口前一张的 PTS 差为 30.46 ms，回调进来已相隔 30.82 ms。60→30 所保留的两张相隔 49.80 ms，这张进入增强图前又经过 11.99 ms，应用日志从回调入口到锁为 11.90 ms。GPU 数值为 NR 5.22 ms、VFG 15.82 ms，生成帧实际比截止晚 9.30 ms。没有观察到切场重置或该次 GPU 异常拉长。 [实玩上屏对照](<E:/项目/Veyra/logs/vfg-nr-queue-ab-20261206/b-nr-vfg/crowded-gameplay-joined-results.json>) · [最长实玩间隔的采集时间线](<E:/项目/Veyra/logs/vfg-nr-queue-ab-20261206/b-nr-vfg/crowded-peak-source-timeline.json>) · [硬件 GPU 队列对照](<E:/项目/Veyra/logs/vfg-nr-queue-ab-20261206/b-nr-vfg/incident-3111662375485-hardware.json>)

自用户确认到密集区起扩展计入 324.894 秒，19,548 张实际呈现均配对，生成帧和原帧各 9,774 张，丢显 0。上屏间隔 P99 18.36 ms、最大 39.82 ms，至少 30 ms 的 6 次，至少 100 ms 的 0 次。NR/VFG GPU 最大 6.26/16.91 ms。应用和 GPU ETW 会话仍继续记录。 [扩展实玩记录](<E:/项目/Veyra/logs/vfg-nr-queue-ab-20261206/b-nr-vfg/crowded-extended-joined-results.json>)

复核上轮最长间隙。CUDA 从拿到输入至通知输出的 209.57 ms 内有 155 次硬件队列进度更新，间隔最长 26.10 ms。同卡的图形处理和 DWM 上下文在这一段没有对应的队列完成事件。该段 CUDA 有间歇进展，增强链仍需等 CUDA 完成信号。上轮没有新的硬件调度上下文记录，无法定位触发一次该尖峰的首个调度或资源事件。本轮已经建立同一时钟上的硬件调度记录，出现同类尖峰会保留前后窗口。 [上轮 GPU 队列进度复核](<E:/项目/Veyra/logs/vfg-nr-queue-ab-20261206/historical-queue-progress.json>)

## 2026-12-06 G-SYNC 长停顿的 GPU 队列归因

在 `codex/vfg-test-no-radio-20261206` 的 `e49349ee` 诊断基线继续。RTX 5070、144 Hz G-SYNC Compatible、PCIe 4K60 P010，输入实际识别为 HDR。源开启 60→30、NR 1440p、原生 VFG 高 2×。`VEYRA_TEST_PRESENT_CALL_TRACE` 按调用记录窗口检查、互斥锁与交给 DXGI 前后的时间，默认关闭。管理员会话同时采 PresentMon、线程等待及就绪事件、调用栈和 DxgKrnl 队列包。Veyra 校准 D3D12 时钟以便和系统记录按 QPC 对齐。使用原实时 GPU 调度、原切场重置，本次停用亮度采样。

稳态采样 617.684 秒，36,972 次呈现均为 MPO 独立翻转。记录到 9 个不少于 30 ms 的上屏间隔，集中在 4 次停顿中，较长的 4 个间隔为 193.31、194.28、215.28 和 173.39 ms。PresentMon 没有标记提交后丢显。每次有一张生成帧在 `Present` 前因错过截止时间被丢弃。这四次恢复出帧时 DXGI `Present` 耗时 0.40–0.62 ms，呈现入口到 DXGI 不超过 0.72 ms。呈现线程在缺口内累计主动等待 154.03–201.76 ms，单次已经就绪却还未调度的最长间隔不超过 0.42 ms。采集回调仍持续；GPU 未及时消化已收到的画面。

最长一例中，源 21697 对应的 D3D12 生产队列正常交付输入，同一块显卡上的 CUDA 队列从输入 ready 到输出 signal 历时 209.57 ms。D3D12 队列包 139359 等待同一对象的 fence 10694，提交到释放共 217.10 ms，CUDA signal 完成 0.0024 ms 后释放。GPU 计时的 VFG 区间为 210.06 ms，平时约 16 ms。另一次源 24215 的 D3D12 输入 fence 本身在队列里经过 172.11 ms 才完成，其中 NR 计时区间 131.37 ms，CUDA 在拿到输入后再耗 49.88 ms。源 16364 的 NR 区间为 128.87 ms，源 19059 的 VFG 区间为 143.07 ms。期间可见 DWM 队列包也排长队。证据定位到增强 GPU 命令未及时完成以及 D3D12/CUDA 交接等待，计时区间包括队列等待。现有数据无法进一步归因到具体驱动调度触发。本轮四次也未复现上一轮那次原帧 ready 后、进入 DXGI 前的 15.56 ms 延迟。

`verify-gpu-diagnosis.py` 复核同一时钟上的实际送显、应用帧、CPU CSwitch/ReadyThread、GPU 阶段与跨队列 fence。Release 构建、`ctest -R ^veyra_live_timing$` 和 `git diff --check` 通过。确认 GPU 路径后正常关闭私有播放器和管理员会话。应用逐帧日志 1,456,825 项，应用、内核和取证窗口的 ETW 均无报告丢失。`run.json` 保留仅按耗时 Present 调用自动触发的原包装器退出码，实际采集和取证由独立回执验证。私有构建与脚本分别在本任务名下的 `tests` 和 `tmp`。 [逐帧复核](<E:/项目/Veyra/logs/vfg-present-rootcause-20261206/gsync-high2/verified-diagnosis.json>) · [GPU 队列事件](<E:/项目/Veyra/logs/vfg-present-rootcause-20261206/gsync-high2/incident-gpu-packets.tsv>) · [CPU 线程状态](<E:/项目/Veyra/logs/vfg-present-rootcause-20261206/gsync-high2/scheduler-incident-check.json>)

## 2026-12-06 G-SYNC 长测与生成帧画面比对

在原 `e49349ee` 诊断基线上，以 `VEYRA_TEST_VFG_LUMA` 启用私有采样。复用 `ConsoleAimLuma` 在送显命令列表内采集送显所用视频纹理的 256×144 亮度样本。GPU 完成后通过有界内存映射发布样本，用实际 `Present` 调用时间配对，保留提前 blit 的路径。采样不等待 GPU，调度仍使用基线。`watch-capture.py --seconds 600` 监测 PresentMon 漏显、至少 30 ms 的已显示帧间隔，以及两张原帧有运动时生成帧样本重复端点。记录器保留触发后的约 3 秒。

RTX 5070、144 Hz G-SYNC Compatible、PCIe 4K60 P010 HDR、软件 60→30、NR 1440p、原生 VFG 高 2×。在稳态窗口第 6.0511 秒触发，实际监测 9.990 秒后按条件关闭私有 Veyra。触发前的 361 条 PresentMon 记录均配对到了亮度样本，其中原帧 181、生成帧 180，显示路径为 MPO 独立翻转。178 组可配对的原帧、生成帧、原帧中，36 组过运动门槛，未检出生成帧重复端点。[触发回执](<E:/项目/Veyra/logs/vfg-long-watch-20261206/gsync-high2/run.json>)

触发帧为源 1573、批 642 的原帧。PresentMon 显示间隔 34.6963 ms，前后两次 `Present` 调用相隔 31.9219 ms，该次 DXGI 调用耗时 0.4159 ms。呈现线程相对计划到期晚 0.0073 ms 进入呈现，原帧的 GPU blit 已提前约 13.9 ms 完成。由呈现入口到调用 DXGI 的间隙为 15.5566 ms。原始 ETW 核对 `Present(1,0)` 成功和硬件翻转。随后的源 1575、批 643 生成帧另在提交前以 `DisplayCapacity` 丢弃。现有记录将长间隔定位在调用 DXGI 之前，需要更细的调用时间或线程切换记录才能判断这一段的具体阻塞点。[接力时序](<E:/项目/Veyra/logs/vfg-long-watch-20261206/gsync-high2/suspect-timing.json>) · [原始显示事件核对](<E:/项目/Veyra/logs/vfg-long-watch-20261206/gsync-high2/incident-driver-crosscheck.json>)

触发前的生成帧与两侧原帧的 256×144 亮度样本均不同。按相同裁剪区，生成帧到两端的平均亮度差为 0.254 和 0.203，原帧间差为 0.451（8 位样值）；该组三帧只有少量像素发生变化。[触发画面对照](<E:/项目/Veyra/logs/vfg-long-watch-20261206/gsync-high2/suspect-contact-sheet.png>)

Release 构建、`ctest -R ^veyra_live_timing$` 和重复、插值、静态及内存环样本夹具通过。实机 361 条均完成绑定，逐帧诊断丢记录为零。Veyra 按触发条件退出后，PresentMon 未随目标退出。已用管理员权限结束本次专属 PresentMon 会话，循环原始 ETW 会话也正常关闭。监测脚本补了显式结束信号和超时回收，当前仅做语法检查。产物在 `E:/项目/Veyra/logs/vfg-long-watch-20261206/gsync-high2`，私有构建在同任务的 `tests/stage/app`。

## 2026-12-06 PresentMon 复核补帧显示去向

在 `codex/vfg-test-no-radio-20261206` 恢复 CPU 切场重置，移除上一轮的 `VEYRA_TEST_BYPASS_CPU_SCENE_CUT` 实验分支和附加日志字段。Release 增量构建及 `ctest -R ^veyra_live_timing$` 通过。实测启动上一轮诊断基线的私有构建，沿用原验证设置。 RTX 5070、144 Hz G-SYNC Compatible、PCIe 4K60 P010 HDR、60→30、NR 1440p、原生 VFG 高 2×。实际应用 DXGI 调用参数由 ETW 核对为 SyncInterval 1、Flags 0。

用户在 Windows UAC 批准管理员后，`run-capture.py` 使用普通权限启动 Veyra，`record-admin.ps1` 使用独立会话运行 PresentMon 2.3.1 `--qpc_time --v1_metrics`，另存显示路径 ETL。PresentMon 完整录到 184 秒，分析取启动后第 2 至 182 秒的整 180 秒。启动包装器未读到退出码，回执曾标为失败。PresentMon 控制台确认正常开始和停止，CSV 覆盖整段，10,811 行全部和 Veyra 的提交记录按 QPC 对齐，最大误差 0.126 ms。应用正常退出，私有逐帧诊断无丢记录。[PresentMon 实机对照](<E:/项目/Veyra/logs/vfg-presentmon-path-20261206/gsync-vfg-high2/presentmon-correlation.json>)

显示模式全程为 `Hardware Composed: Independent Flip`。5,406 张原帧和 5,405 张生成帧都取得独立显示记录，PresentMon 判定丢失 0 张。显示间隔 P50 16.663 ms、P95 17.858 ms、P99 18.383 ms、最大 26.092 ms。当前实测没有复现提交后丢补帧。ETW 数据说明 Veyra 使用 MPO 硬件平面直接翻转，结果覆盖当前运行窗口。

按上一轮 DXGI 跳号规则，本轮会标出 457 张生成帧及 562 张原帧。PresentMon 均记录为已显示。457 张生成帧另逐张对上 `DxgKrnl::IndependentFlip` 的提交号与 `HSyncDPCMultiPlane` 中的显示号，和 PresentMon 显示时刻的最大差值为 4.2 µs。例如 DXGI 第 1719→1721 号观测间隔 37.909 ms，跳过观测的第 1720 号与翻转提交号 2602 相配，提交后 0.912 ms 已到硬件显示事件，真正的相邻翻转间隔为 18.09 和 19.15 ms。原始 ETL 到达 2 GiB 上限，最后约 5.378 秒缺少原始事件，记录器报告 17 个缓冲区丢失。457 个交叉样本均有明确内核事件，完整 180 秒统计来自实时 PresentMon。[硬件翻转逐帧复核](<E:/项目/Veyra/logs/vfg-presentmon-path-20261206/gsync-vfg-high2/direct-flip-crosscheck.json>)

## 2026-12-06 CPU 切场重置开关对照

在 `codex/vfg-test-no-radio-20261206` 的 `e49349ee` 诊断基线上，加进程级 `VEYRA_TEST_BYPASS_CPU_SCENE_CUT=1`。原生 NVIDIA VFG 启用时，CPU 仍记录切场候选与 `sceneReset`，仅跳过切场导致的共享历史重置。PTS 节奏断点仍可触发重置，CUDA VFG 继续用 GPU 对 A/B 判断切场。环境变量由测试脚本传给私有进程，未设置时采用原本的重置行为。

沿用相同的私有启动设置和 `run-physical.py --profile cuda2-nr1440-540 --seconds 180 --warm 10 --vrr --fullscreen`，开关组附加 `--env VEYRA_TEST_BYPASS_CPU_SCENE_CUT=1`。RTX 5070、144 Hz G-SYNC Compatible、PCIe 4K60 P010 HDR、60→30、NR 1440p、原生 VFG 高 2×。两轮的 DXGI 相邻显示 ID 样本为 6,384 / 9,884，超过 30 ms 的观测间隔为 5 / 1，最大值为 37.463 / 30.775 ms，诊断均无丢记录。关闭组第 146.164 s 的 30.775 ms 在同组的生成帧和原帧之间，两次 `Present` 相隔 16.817 ms。关闭组无 CPU 切场候选，无法用这轮判定切场重置关闭后的实机收益。采集端邮箱覆盖计数在采样窗口内的增量分别为 21 / 124。[三分钟数据对照](<E:/项目/Veyra/logs/vfg-cpu-scene-reset-ab-20261206/before-after.json>) · [剩余长间隔对照](<E:/项目/Veyra/logs/vfg-cpu-scene-reset-ab-20261206/cpu-reset-off/correlated-timing.json>)

用户实看仍多次感觉回到 30 帧。关闭组完整的提交记录中，相邻 `Present` 没有超过 24 ms。按 DXGI 两次观测间 ID 加 2、刷新计数加 1 的规则，曾标出 123 张生成帧和 136 张原帧。123 张生成帧在 `Present` 前均已就绪，其中 105 张的 GPU 呈现拷贝提前 1 ms 以上完成。例子中的 ID 940→942 观测间隔 34.703 ms，未观测到的 ID 941 是生成帧，两次提交间隔为 16.200 和 16.401 ms。该轮没有取得 PresentMon 权限。后续 G-SYNC 实卡中，PresentMon 和内核翻转记录已验证上述 DXGI 跳号规则会误计已显示的帧。此前基于该规则作出的漏显数量和环节结论已撤回。[此前的 DXGI 对照](<E:/项目/Veyra/logs/vfg-cpu-scene-reset-ab-20261206/display-cadence-detail.json>) · [生成帧就绪与拷贝记录](<E:/项目/Veyra/logs/vfg-cpu-scene-reset-ab-20261206/generated-skip-timing.json>)

使用 `veyra_vfg_export_probe` 以原生 VFG 高 2× 对同一 720p 合成硬切片运行两次，输入各 72 帧、输出各 144 帧。CPU 两次均在 1200 ms 判定切场，关闭组明确记录 `sceneReset=false`。开关组的生成帧数分别为 70 / 71，边界帧由保留前一原帧变为保留后一原帧。解码后，关闭组边界帧与后一原帧的平均 RGB 差为 0.000，与前一帧的差为 123.408（8 位刻度，缩至 160×90 对照）。这是已知硬切素材的结果。[逐帧像素对照](<E:/项目/Veyra/logs/vfg-cpu-scene-reset-ab-20261206/control-pixels.json>)

Release 构建、`ctest -R ^veyra_live_timing$` 及原生 VFG GPU 2,641 项检查通过。高档位的 8 位、10 位硬切测试均复现边界槽输出后一帧的逐字节结果。构建、实卡运行和对照日志保存在 `E:/项目/Veyra/logs/vfg-cpu-scene-reset-ab-20261206`，私有测试程序和硬切素材保存在同任务的 `tests` 目录。

## 2026-12-06 G-SYNC 采集长间隔逐帧定位

在 `codex/vfg-test-no-radio-20261206` 的 `e49349ee` 上加诊断。该提交与试验前存档 `9271c445` 的文件树一致。启用私有逐帧记录和 `VEYRA_TEST_TRACE_FRAME_TIMING=1` 时，`Wake` 记录定时器设定时刻、到期计划、实际返回及唤醒原因，`GpuSubmit` 记录颜色段和呈现拷贝的 `ExecuteCommandLists` 进入、返回及随后的 fence，`GpuDependency` 记录已有呈现 fence 依赖。GPU 开工用原有硬件时间戳及逐秒 CPU/GPU 时钟校准。等待、帧期限、队列优先级和发帧策略沿用基线。

RTX 5070、144 Hz G-SYNC Compatible、PCIe 采集 4K60 P010 HDR、60→30、NR 1440p、原生 CUDA VFG 高 2×。固定场景设置实录 180 秒，软件自动同步实际走 Sync1。记录 458,397 项，丢记录 0。8,541 个有独立观察的 DXGI 显示 ID 均对到应用帧，形成 6,384 对相邻显示 ID。PresentMon ETW 权限被拒，显示间隔取 DXGI 显示 ID 的实际观察时间。 [实卡运行回执](<E:/项目/Veyra/logs/vfg-wake-submit-trace-20261206/physical-gsync-native-high2/run.json>)

5 次超过 30 ms 的相邻显示间隔全部对到 `SceneCut`。VFG 重置历史后先输出原帧，中间没有有效生成帧送显。最长一次在开始记录后 79.352 s，显示 ID 5700→5701 间隔 37.463 ms，应用提交相隔 34.253 ms。后到的原帧源 ID 5828 在 79,304.089 ms 设有备用定时到期，79,304.464 ms 实际由采集事件唤醒，79,304.869–79,305.001 ms 提交颜色命令，79,305.094 ms GPU 开工。送显前最后一次定时等待计划 79,347.119 ms，79,347.448 ms 返回。图队列依赖的呈现 fence 已完成。这一轮定时返回最大超期 1.520 ms，颜色命令提交至 GPU 开工的最长返回后间隔 0.235 ms。 [四阶段与显示帧对照](<E:/项目/Veyra/logs/vfg-wake-submit-trace-20261206/physical-gsync-native-high2/correlated-timing.json>)

另从用户原诊断包复核源 ID 3177、11672、12213、15947。CPU 从进入处理到整组 `Submitted` 标记用 0.402–0.744 ms，颜色命令在该标记之后才开工，间隔 15.106–23.695 ms，相邻正常对照为 0.017–0.199 ms。四张生成帧都因过期丢弃。这将这四次等待定位在 CPU 提交之后。旧包没有原生提交入口时间、队列依赖状态或本轮 DXGI 显示记录，具体 fence 和驱动调度需要受影响设备的新记录。旧包另一次 53.5 ms 的送显间隔另有送显阶段证据。 [原诊断包提交交叉核对](<E:/项目/Veyra/logs/vfg-wake-submit-trace-20261206/original-field-submit-crosscheck.json>)

使用任务目录内的 `build.cmd`、`run-physical.py` 和 `analyze-timing.py`，Release 构建及 `ctest -R ^veyra_live_timing$` 通过，采集进程正常退出。构建、采集记录和分析保存在 `E:/项目/Veyra/logs/vfg-wake-submit-trace-20261206`，可运行的诊断构建位于同任务 `tests/stage/app`。日志保持本地。


## 2026-12-06 NVIDIA 补帧稳定性测试包

测试分支 `codex/vfg-test-no-radio-20261206`，构建源码 `7c8b2f13`，沿用 `4ffe3442` 的 VFG、逐帧呈现与着色器。独立撤销 #502 电台/播客字幕，保留常规字幕、游戏字幕防拖影及 HUD 保护。打包从已验证的上一个 NVIDIA 便携包复用运行组件，剔除 GameSub 程序、数据库与对应许可目录共 1332 项。从 ZIP 逐文件解压核验 1911 项。

`build-no-radio.cmd` 全新 Release 构建完成 442 步。 `ctest -R ^veyra_live_timing$`、VFG 设置 706 项与常规字幕合成测试通过。VFG 单测需要一个尚未创建的绝对测试数据目录，补传参数后通过。多语言检查仅报原补帧分支已有的「GPU 送显队列等待失败，已停止。详见日志」缺译，两个分支均无占位符错误。

从解压根目录的 `Veyra.exe` 用隔离配置启动 RTX 5070 的 4K30 SDR 文件，原生 CUDA 和 DirectML 性能优化版各运行 42 秒，均初始化高 2×、实际生成帧并正常退出。开播分别有一次约 0.13 秒和 1.24 秒的补帧降档，随后恢复，测试记录有效生成帧 883 和 1033 张。本轮为文件播放验证。 [ZIP 核验](<E:/项目/Veyra/logs/codex-vfg-test-no-radio-20261206/package-verification.json>) · [启动短测](<E:/项目/Veyra/logs/codex-vfg-test-no-radio-20261206/launcher-smoke.json>)

[本地 NVIDIA 便携测试包](<E:/项目/Veyra/test-packages/codex-vfg-test-no-radio-20261206/Veyra-2.2.4-NVIDIA-VFG-Test-NoRadio.zip>)

## 2026-12-05 G-SYNC 游戏动作实卡对照

在 `codex/vfg-pacing-recovery-20261205` 验证 4ffe3442。RTX 5070、320 Hz G-SYNC Compatible、PS5 通过 PCIe 采集 4K60 P010 HDR，开启 60→30、社区版 SF NR 性能档和原版 VFG 高 2×。运行日志的 NR 内部分辨率为 2.1.9 的 1920×1080 和候选的 2560×1440。两个播放器走各自的隔离档案，控制会话只送手柄指令。2.1.9 从发行源代码加 DXGI 观察采样，运行组件逐文件保留 2.1.9。 [三版 NR 1080p 同档性能对照](<E:/项目/Veyra/reports/codex-219-223-224-deep-bench-20261205/Veyra-2.1.9-2.2.3-2.2.4-深度实测.html>)

驱动开启 G-SYNC、软件自动显示同步的 180 秒街区对照中，旧版使用 Sync0，候选自动使用 Sync1。显示间隔超过 25 毫秒的次数为 23 和 0，最大值为 35.750 和 24.561 毫秒。旧版 12 次有两张原帧被 DXGI 标在同一次刷新，二者相隔 0.425–0.755 毫秒提交，第二张提前约 11–14 毫秒就绪。较开阔的路线会漂移，随后在同一建筑边用相同的短跑、双向镜头和空手动作再对照 95 秒。旧版显式开启软件 VRR 后两版都走 Sync1，各观测 5,694 张显示帧，两组均无超过 25 毫秒的间隔。

校准后候选连续记录 904.975 秒，共观测 54,244 张，原帧和生成帧各 27,122 张，无缺独立观察或重复身份。P95 和 P99 为 19.791 和 20.294 毫秒。第 726.937 秒有一次 31.433 毫秒的 DXGI 观察间隔，两帧应用提交相隔 15.930 毫秒，异常落在提交后或观察环节。全程没有相邻不足 2 毫秒的提交，无超过 50 毫秒的显示间隔，也无生成帧丢弃记录。运行以转镜头为主，并穿插短跑和空手近战动作。离散画面核实了近战按键后的肢体动作和场景连续性，完整对手交战以及面板光学时序未测。

`E:/项目/Veyra/tmp/vfg-gsync-gameplay-20261205` 保留实卡运行、控制、配对分析和打包脚本。原始记录及分析位于同任务 `logs`。旧版启动参数和动作末尾裁剪已在测试工具侧纠正，正式长跑从路线校准完成后起算。交付程序仍为本次实测的 4ffe3442，包逐文件验证 3,243 项。从解压目录由 Veyra.exe 启动 4K 片源，提交 231 张，实际 GPU 调度为实时，退出码为 0。 [实机报告](<E:/项目/Veyra/reports/vfg-gsync-gameplay-20261205/G-SYNC实机动态对照.html>) · [包核验](<E:/项目/Veyra/reports/vfg-gsync-gameplay-20261205/package-verification.json>) · [启动实测](<E:/项目/Veyra/reports/vfg-gsync-gameplay-20261205/launcher-smoke.json>)

## 2026-12-05 G-SYNC 送显与实时切效果

继续在 `codex/vfg-pacing-recovery-20261205` 的 `3a37b38d` 之后施工。NVIDIA 驱动确认可变刷新已开启时，显示同步「自动」下的应用内补帧使用单帧深度的有序翻转。实时采集以源时钟为基准，并限制相位调整后过短的送显间隔。VRR 的显示帧率使用 DXGI 实际显示 ID，200 ms 帧率窗口以这些 ID 的系统观察时刻计算。

已旁路的同尺寸普通超分只更新设置。兼容同一呈现格式的采集热切换，复用原画预览和后台准备线程。旧增强图先排空再退役，新图预热后接回，保留采集及音频。仅实际启用的 DLSS-G 兼容会话禁用普通 NGX 核心复用。同运行库的 NR 与 VFG 可以沿用健康核心。首个真实输入执行失败时只尝试一次恢复上一套增强，界面同步恢复效果开关。

RTX 5070、物理 320 Hz G-SYNC Compatible 与 PCIe 4K60 P010 HDR，60→30、1440p NR 和原版 VFG 高档 2×。连续 904.984 秒观测 54,300 个显示 ID，平均 60.000 FPS，原帧 27,152、生成帧 27,148，匹配的重复身份为 0。最长系统观察间隔 34.740 ms，P99 19.937 ms。九次真卡效果切换的同设置对照，最长间隔从 1,680.782 ms 降至 76.764 ms，后台加载期间持续送出原画。最终构建另测全屏性能版高档 3×、384p 处理分辨率，89.993 秒观察到 8,091 个显示 ID，89.896 FPS，有一个提交 ID 缺独立观察。 [稳态记录](<E:/项目/Veyra/logs/vfg-vrr-effect-switch-20261205/candidate-gsync-60-long/display-results.json>) · [切换记录](<E:/项目/Veyra/logs/vfg-vrr-effect-switch-20261205/candidate-effects/display-results.json>) · [高 3× 补测](<E:/项目/Veyra/logs/vfg-vrr-effect-switch-20261205/candidate-gsync-90/display-results.json>)

实卡人工拒绝第一次真实输入后，引擎与界面的 NR、VFG 均恢复原设置。加载中退出返回 0，停止请求至采集源解绑为 252 ms。长测后补齐界面开关回写，送显与增强图对象逐一确认字节一致。最终构建实际复测了回退、退出和全屏高 3×。旧日志的独立长停顿没有在此次实机上复现，新增上传栅栏、队列依赖、命令槽和 D3D12 reset 分段计时。 [恢复实测](<E:/项目/Veyra/logs/vfg-vrr-effect-switch-20261205/effect-fault-final/result.json>) · [构建范围核对](<E:/项目/Veyra/logs/vfg-vrr-effect-switch-20261205/ui-only-rebuild-verified.txt>)

使用同一隔离构建的 MSVC、Ninja 与 Qt 6.8.3，复用 `build.cmd`、`run-vrr.py` 和 `verify-effect-rollback-stop.py`。实时计时、呈现工作器、VFG 设置 706 项、NGX 核心实机合同及虚拟固定 60 Hz 门禁通过。PresentMon 被当前 ETW 权限拒绝，用实际 DXGI 显示 ID 及其系统观察时刻做对照。 [构建日志](<E:/项目/Veyra/logs/vfg-vrr-effect-switch-20261205/build-final.log>) · [固定 60 Hz 门禁](<E:/项目/Veyra/logs/vfg-vrr-effect-switch-20261205/virtual-fixed-60/gate-result.json>) · [实测对照](<E:/项目/Veyra/reports/vfg-vrr-effect-switch-20261205/G-SYNC与效果切换实测.md>)

NVIDIA 便携测试包基于此前已核验的 NVIDIA 本地包，替换实测应用并核对 159 个构建着色器，包含此前漏带的 GPU DIS 着色器和已提供的对应许可。包和解压核验留在 `E:/项目/Veyra/test-packages/vfg-vrr-effect-switch-20261205` 与 `E:/项目/Veyra/verify/vfg-vrr-effect-switch-20261205`。 [包校验](<E:/项目/Veyra/reports/vfg-vrr-effect-switch-20261205/package-verification.json>)

## 2026-12-05 VFG 固定刷新送显与动态 HUD 实机修复

独立工作树分支 `codex/vfg-pacing-recovery-20261205` 基于 `165e2298`。用 `v2.1.9` 的 `d442b4e5` 源码和发布过的媒体输出作对照。固定刷新锁吸收入卡时间戳抖动，为原帧与生成帧保持同一释放相位，并为已分配刷新槽使用 DXGI 同步间隔 1。HDR 高倍率 DirectML 的送显预合成优先于后续图提交，整数同频路径使用槽内裕量。新配置的 GPU 调度默认为实时，应用已验证请求值与实际值均为 5。动态 HUD 要求相邻原帧在同位置都有真实局部锚点。

物理 120 Hz 屏显示约 60 FPS 时，55 秒同设置对照中 2.1.9 有 272 次三刷保持，修复候选有 7 次，最差 10 秒 p99 从 39.998 升至 59.997 FPS。物理 60 Hz 相同原版 CUDA 高 2× 链路从 56.924 升至 59.939 FPS，入卡回调至 DXGI 中位延迟变化 +0.133 ms。原版 CUDA 高 2× 的地图片在全部 HUD 保护关闭时，2.1.9、2.2.0、2.2.3 和 2.2.4 的 444 张生成帧逐张一致。修复后的地图动态保护样区像素异常下降约 97%。

80% 档的早期高 4× 配置复现下一组 GPU 工作推迟前一组 Blit，重配为原生 1:1 去糊、NR 1440p 与性能版高 2×。该多效果组早期曾出现 333 ms 上屏保持，Present 后尾段占 328 ms。原始扫描日志写入改为后台有界队列，移除尾段冗余后备缓冲索引查询。人为暂停后台写入 350.521 ms 时，仍持续显示 21 帧，最长间隔 16.668 ms。

PS5 城市实卡、4K P010 HDR 60→30，最终构建的三档连续测量如下。确认的提交后漏显、重复身份和同频三刷保持均为 0。

- 30% 档中位占用 32%，物理 60 Hz，连续 901.150 秒。实际显示 54,011 帧（原帧 27,006，生成帧 27,005），最差 10 秒 p99 为 59.998 FPS。 [逐帧验收](<E:/项目/Veyra/logs/codex-vfg-pacing-recovery-20261205/physical-g-60hz-30pct-dml2/acceptance.json>)
- 50% 档中位占用 51%，物理 120 Hz，连续 901.023 秒。实际显示 108,007 帧（原帧 27,002，生成帧 81,005），最差 10 秒 p99 为 119.996 FPS。 [逐帧验收](<E:/项目/Veyra/logs/codex-vfg-pacing-recovery-20261205/physical-g-120hz-50pct-dml4/acceptance.json>)
- 80% 档中位占用 81%，物理 60 Hz，连续 901.094 秒。实际显示 54,008 帧（原帧 27,016，生成帧 26,992），最差 10 秒 p99 为 59.998 FPS。 [逐帧验收](<E:/项目/Veyra/logs/codex-vfg-pacing-recovery-20261205/physical-g-60hz-80pct-dml2-deblur12-540/acceptance.json>)

本地构建使用 MSVC、Ninja 和 Qt 6.8.3。真实 60 Hz 重放门禁、实时计时、送显工作器、VFG 设置、GPU 偏好和 HUD 着色器回归通过。实卡数据由 `run-ps5-stress.py` 和 `scripts/acceptance/ps5-scanout-stress.py` 记录，原始运行日志与候选构建留在 E 盘。 [构建命令](<E:/项目/Veyra/tmp/codex-vfg-pacing-recovery-20261205/build-candidate.cmd>) · [物理 60 Hz 重放门禁](<E:/项目/Veyra/logs/codex-vfg-pacing-recovery-20261205/physical-g-native-60hz-gate/gate-result.json>) · [候选构建](<E:/项目/Veyra/tests/codex-vfg-pacing-recovery-20261205/candidate-portable>) · [图文对照及详细报告](<E:/项目/Veyra/reports/codex-vfg-pacing-recovery-20261205/Veyra-60Hz-120Hz-补帧实测报告.html>)

性能版高 3× 补测在物理 120 Hz 上以 90 FPS 为目标。65.096 秒内实际显示 89.908 FPS，确认漏显和重复身份均为 0。 [高 3× 补测](<E:/项目/Veyra/logs/codex-vfg-pacing-recovery-20261205/physical-g-120hz-90out-dml3-deblur12/acceptance.json>)

## 2026-12-07 VFG 性能优化版画面边缘白边修复（Claude，分支 `claude/vfg-border-20261207`，未合 main）

用户 12-07 录像用 VFG 性能优化版高档 2X/3X 时，画面底部和左右两侧有一条随生成帧闪动的白边。原因是 12-04 在 `VfgAmdFinalMerge.hlsl` / `VfgAmdMedFinalWarp.hlsl` 加的两项处理（已随 2.2.4 正式版发布）：整帧压低画面外和最外 3 px 取样的权重，以及外圈 120×108 px 包络限幅。向前行驶时，底部生成帧本来就偏亮，压权重去掉了能把它拉回来的下一帧取样，亮带变宽到约 140 px。修复删掉这两项，恢复模型原本的混合，只把取样点限制为不进最外 3 px、也不比输出像素更靠边。中档另加一条：落在画面外的取样只在颜色与画面内取样明显对不上（0.06–0.15）时才丢弃，否则 12-02 底边进入画面的内容会比 2.2.4 差 0.5–2.4。`EnhanceGraph.cpp` 只改了注释和日志文字。

抽帧真值（4K HDR 三段录像，高档 2X/3X、中档 2X）：高档四条边各距离组都不比 2.2.4 差，并回到原版 CUDA VFG 的水平。中档只有 12-04 顶边离边 4–16 px 高 0.2，逐帧看肉眼无差别，原版这里高 4–6。用户场景（30 帧原片直接补帧）底部 128 行生成帧偏亮：高 2X +21.8→+7.4，高 3X +17.4→+7.2，中 2X +9.3→+3.0（原版 +6.8 / +6.7 / +1.9）。不看边缘（去掉四周 128 px）时，三档对真值的误差与原版相同（如高 2X 12-07：10.76 / 2.2.4 11.00 / 修复后 10.76）；修复后与原版直接相比的差别（2.6–3.4 码值）与同一录像真实帧的编码误差（2.7–3.1）一样大。DirectML 自测高档 109 项、中档 107 项均 0 失败；对 CUDA 的 PSNR 高档 77.93/79.94 dB，与 2.2.4 相同；用时不变。保留包络、高档也加颜色判断、中档放宽阈值这三种变体，各有比 2.2.4 差的地方，都没有采用。全部在 RTX 5070 上离线导出，未在实机游戏里实时看。测试包与只换着色器的补丁在 `E:/项目/Veyra/test-packages/claude-vfg-border-20261207`。 [记录](VFG_DML_BORDER_2026-12-07.md)

## 2026-12-05 Veyra 2.2.4 正式发布

以用户实测验收的 NVIDIA 与 AMD 正式包直接发布（`E:/项目/Veyra/releases/Veyra-2.2.4-release-20261204`），标签 `v2.2.4` 与 `v2.2.4-sources` 对应产品提交 `d4f731fe9e5cd136c024aa57fcd74299b9b9804e`。包含 2.2.3 之后全部修复与新增功能：统一 NVIDIA/AMD 性能优先 VFG（DirectML + HLSL 含 Flash-LDS 融合 `FGX_Medium`）、60/120/144/180 Hz 全刷 `DisplayLockedPacing` 送显节奏修复、跨刷新率自适应 200 ms 真实 DXGI 上屏 1% Low、假性/粘性补帧调度降档修复、采集卡 WASAPI 与 GC573 5.1/7.1、Dolby Vision/HDR/EDID/HLG/BT.2390 截图、PS5 远程串流/PC 麦克风/自适应扳机自动上下车、Xbox WebView2 V2 与采集卡纯控制修复、GameSub 广播字幕、AMD NR（#417–#420/#491）、Intel Arc FSR4、OBS 虚拟摄像头、专业模式折叠遥测条、CLI/IPC 与 10 语词表。

NVIDIA（3,218 项）与 AMD（3,854 项）便携 ZIP 均通过 `package-portable-update.py::inspect_bundle()` 逐文件 SHA-256 与生产公钥校验，`Veyra-portable-update-v1.json` 已完成 Ed25519 签名与独立验签。`veyra_live_timing_tests`、`veyra_presentation_worker_tests`、`veyra_ui_contract_tests` 与 `frame-pacing-60hz-gate.py`（真实/虚拟 60 Hz 均为 0 丢帧 / 60.0 fps）全过。[正式发布](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4) · [对应源码](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4-sources) · [更新说明](RELEASE_NOTES_2.2.4.md)

## 2026-12-02 Veyra 2.2.3 正式发布

以用户验收的 NVIDIA 和 AMD 测试包为基准制作正式便携包和安装器。标签 `v2.2.3` 和 `v2.2.3-sources` 对应产品提交 `a5934c853bcd4235401e70f4af0a9e1bac09de5d`。正式化仅更新包说明、渠道和运行时清单，程序、着色器与模型沿用验收版本。AMD VFG 随 AMD 两种包交付。公开主分支同步说明与 QQ 群码，精确产品源码保存在发行标签。

运行 `package.py packages`、`package.py sources` 与 `sign-and-checksums.py`。Inno 安装器离线验包核对 NVIDIA 1,875 个、AMD 2,514 个文件。Ed25519 更新索引独立验签。用 `test-production-update-223.py` 通过实际 2.2.2 NVIDIA 更新工作器先准备再激活，验过 1,870 个文件，旧版回滚入口、偏好、预设和 LUT 保留。首轮将准备与激活放在一次调用中，按工作器的两步协议复测通过。

发布说明核对 2.2.2 后的 108 个提交，附中英文 NR 与 VFG 实际界面、增强链路图和用户提供的 1:1 去糊对照。Release 和主分支社区入口使用 QQ 群 1135616840，微信赞助图按原样保留。 [本地发行制品](<E:/项目/Veyra/releases/codex-publish-223-20261202>) · [打包验证](<E:/项目/Veyra/logs/codex-publish-223-20261202/package-verification.json>) · [更新测试](<E:/项目/Veyra/logs/codex-publish-223-20261202/update/prepare-and-activate/production-update-smoke.json>) · [图文报告](RELEASE_NOTES_2.2.3.md)

公开前用 `verify-publication.py draft` 核对应用和对应源码共 18 项资产、GitHub 摘要、标签与正文。通过 `gh release edit` 公开两个发行，其中应用设为最新版。 [正式发布](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3) · [对应源码](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3-sources) · [发布前核验](<E:/项目/Veyra/logs/codex-publish-223-20261202/release-draft-verified.json>)

## 2026-12-02 原生 1:1 去糊与采集恢复 2.2.3 本地包

从 `a5934c85` 重打 NVIDIA 和 AMD 本地测试包。主程序与已实测的 RTX 5070 修复版逐字节一致，三个去糊 QML 和词表与当前源码一致。使用 `tmp/codex-release-223-native-deblur-recovery-20261202/package.py` 的 `stage`、`archive`、`installers` 模式。NVIDIA 两种包各验 1875 文件，AMD 两种包各验 2514 文件，安装器均按 PE 2.2.3.0 离线解包逐文件通过。正式更新信任沿用上批，Loopback 测试模式关闭。四份包和四份对应源码重新计算 SHA-256 均与清单一致。

两份 ZIP 各从解包后的 `Veyra.exe` 启动和退出成功，RTX 5070 原生 VFG 2× 实播已提交生成帧。AMD Radeon 核显的 720p 高档实时验收成功加载 DirectML VFG，2× 阶段生成帧没有在播放期限内送显。同一个 AMD ZIP 的 640×360 2× 导出生成 8 帧，连同 9 帧源画面和 1 帧尾部延长共 18 帧，解码核对为 60 FPS。AMD VFG 四件运行组件、五个 DXIL 与许可证随 AMD 包交付，NVIDIA 包含原生 CUDA 路径。两份包的修复程序与同帧去糊和 4K HDR 文件截图验收使用同一个二进制。原 HWS 4K 实卡无帧的限制仍在上一节。产物与 `SHA256SUMS.txt` 位于 `E:/项目/Veyra/test-packages/codex-release-223-native-deblur-recovery-20261202`，同任务的 `logs` 和 `verify` 保留验收记录。

## 2026-12-02 截图后采集恢复与原生 1:1 去糊

隔离分支 `codex/screenshot-recovery-deblur-20261202` 基于 `c115e68f`。现场 `field-veyra-qml.log` 记录 05:49:07 请求 4K HDR 截图，05:49:08 保存 JXR 后继续提交约 32 帧。05:49:12 采集回调和一组预览 fence 均经历约 3 秒停顿，D3D12 仍存活、移除码为 0，Windows 无同时间段显卡重置记录。「GPU 已重置」来自自动重连的通用文案。HWS 重连时效果关闭，DirectShow Run 成功但没有视频回调。后续实际恢复至 60 Hz 的设备为 USB3 Video。用户样片第一帧 RTX 5070 硬解完成后约 2.48 秒才完成 q13 效果创建。首个持续停顿的底层原因尚未定位。

预览采集 fence 超时后，在有界的 1 秒内观察已提交工作，完成即续播，设备移除、持续停滞和用户停止各走原有对应路径。记录真实 video/gen fence 目标与完成值。共享 DirectShow 图没有收到首帧或视频有间断时，交由采集重连，不启动 PCM Stop/Run。自动重连的九语提示移除 GPU 重置断言。使用修复版再次连接 HWS UHD Video 1 的 4K60 Y210 PQ，四次 Run 成功、实际回调 0，未重复触发 PCM 恢复，进程正常退出并释放图和设备。高档截图的同输入实体场景仍待有效信号。

NVIDIA VSR 的 Deblur 12–15 要求等尺寸。本次把共享规划、链、导出和 SDK 防线统一到源尺寸。实时界面只展示有效档位，旧目标留给普通超分。视频导出可另外选择最终尺寸，原生去糊完成后由现有线性缩放生成目标输出。同一帧验收使用用户 `download.mp4` 零基第 59 帧，SDR BT.709，和无损保持版本的解码像素哈希相同。旧版 q13 1920×1080→3840×2160 重现附件相同周期网格。修复版 q13 1920×1080→1920×1080，平坦区域的横纵周期峰相较旧版下降约 94% 和 96%。用户原 MP4 入口、4K 旧目标、去糊控件与切回普通超分均通过。NVENC H.264 导出在原生 q13 后生成为 3840×2160，150 帧完整。

构建使用 `E:/项目/Veyra/tmp/codex-screenshot-recovery-deblur-20261202/build-fix.cmd`，MSVC、Ninja 并发 2。Video AI 设置 384 项、修复合同 395 项、效果链、实时计时、截止时间等待、九语词表均通过。RTX 5070 上 4K HDR10 文件高档去糊运行中连续两次写入有效 JXR，继续出帧、关闭效果、退出通过。实测阶段脚本和日志位于同任务 `tmp`、`logs` 及 `tests`。同帧对比为 `tests/codex-screenshot-recovery-deblur-20261202/source-frame/same-frame-grid.png`，本地可执行构建位于 `tests/codex-screenshot-recovery-deblur-20261202/NVIDIA`。导出验收从独立 worker 日志核对实际 NGX 尺寸。

## 2026-12-02 2.2.3 修复版本地重打包

用户确认先交付测试包。应用源码归档固定于 `858a3f10`，实际应用代码为 `5150c29e`。用 `tmp/codex-release-223-capture-retest-20261202/build-rdna-worker.cmd` 补编 AMD RDNA3 工作进程，主程序保持已验二进制身份。执行同目录 `package.py stage`、`archive` 和 `installers`。NVIDIA 便携版及 Inno 安装版各校验 1875 项，AMD 两种包各 2514 项。安装器 PE 为 2.2.3.0，均离线解包逐文件核对。四份制品、应用与依赖对应源码、`package-verification.json`、`SHA256SUMS.txt` 位于 `E:/项目/Veyra/test-packages/codex-release-223-capture-retest-20261202`，八份制品和源码重新计算的 SHA-256 全部匹配。

从两个 ZIP 解包后的 `Veyra.exe` 启动，版本 2.2.3、播放和正常退出通过。RTX 5070 实际生成 NVIDIA 原生 VFG 2×，约 60 FPS 提交。AMD Radeon 核显使用随包组件生成 DirectML VFG 2×，720p 高档用例中位提交约 8 FPS。AMD 的 5×、7×、8× 设置及相反厂商拒绝通过。AMD 包含四个 VFG 运行文件、五个 DXIL、清单与许可。构建和包验日志位于 `E:/项目/Veyra/logs/codex-release-223-capture-retest-20261202`，便携实播记录位于同任务 `verify`。再次连接原 HWS 采集场景时实际回调仍约 2 FPS，采集验收中的超高回退和关闭效果待有效原 HDMI 信号。

## 2026-12-02 2.2.3 现场 4K HDR 采集复测

在 RTX 5070 上使用 `5150c29e` 构建和原现场采集配置。通过私有 profile 运行 `tmp/codex-release-223-capture-retest-20261202/verify_capture_deblur.py`，第二轮加 `--screenshot`。两轮均成功打开 HWS UHD Video 1，协商 3840×2160 Y210、60.000 Hz、PQ HDR10，使用原帧 60→30。实际卡回调约 2 FPS，画面为采集卡的 No Video 占位图。两轮都在开启去模糊前结束，程序退出码 0，采集卡与 D3D12 释放日志齐全。

记录位于 `E:/项目/Veyra/tests/codex-release-223-capture-retest-20261202/physical-hdr` 与同级 `physical-hdr-retry`。第二轮的 `capture/screenshots/input-preview.png` 记录采集卡画面。原 HDMI 4K HDR 信号恢复后重跑超高回退、关闭效果和退出验收，通过后生成 NVIDIA 与 AMD 本地测试包。

## 2026-12-02 2.2.3 预览 GPU 停滞与超高去模糊防护

隔离分支 `codex/gpu-effect-freeze-20261202`，基线 `638e318b`。现场 RTX 5070（PCI `0x2F04`，驱动 `32.0.16.2101`）用 4K HDR 采集，60→30，日志最后成功的图为原生 NGX 1.8.3、去模糊中档、NR 与 FG 关闭，2:20:44 仍约 30 FPS 提交。2:22 重启后记录 Kernel-Power 41 与事件 6008，本次缺少与停机时间相符的内核 GPU 转储。崩溃前最后一次超高请求没有落盘。历史同卡 4K 单开去模糊中/高/超高的 SR P95 为约 9.94/21.24/39.05 ms，超高时 GPU 99%。现场日志和重启事件保存在 `E:/项目/Veyra/logs/codex-gpu-effect-freeze-20261202`。

实时预览使用实际 NGX 评估尺寸。NVIDIA UHD 或更大超高请求在无法验证当前图预算时，提交前应用中档。RTX 5070 的 UHD 已知风险组合直接回退至中档，其它卡用同一图、同帧率的连续完成帧验证预算后可使用超高。超高预估按中档 SR 的五倍，加上当前图其余 GPU 工作，留 20% 帧周期余量。激活后连续四组超过预算阈值会重新走准入。双级超分共用计时无法分辨两段时，继续使用保守档位。冷启动、热切换、预览输入尺寸变化和采集异步开图统一处理，界面显示实际生效的档位。

完整回归覆盖公用路径。文件在冷启动、恢复或 GPU 代价未测时等待现有工作完成后才提交下一组。已退出呈现队列的帧仍由完成 fence 监督，超时触发已有播放故障处理。自动优先级需要已知独立翻转或硬件叠加，未知状态使用 High。NR 热切换排空成功后才更新描述符，排空失败传播到设置事务。

构建入口为同任务 `tmp/build.cmd` 和 `tmp/build-effect-probes.cmd`，MSVC、Ninja 与 Qt 6.8.3。Video AI 设置 383 项、效果链、调度队列、实时计时、修复合同（391 项）、截止时间等待均通过。9 语词表检查通过。测试版程序从 2.2.3 审核运行时暂存生成。Qt 首次验收将冷 JIT 的 21.7 秒初始化提前当作超时，按原有 35 秒构图宽限调整测试窗口后通过。

实机入口 `tmp/verify_deblur_playback.py`，验收记录 `E:/项目/Veyra/tests/codex-gpu-effect-freeze-20261202/playback-regression-final/verification.json`。RTX 5070 的 4K60 PQ 文件热切请求超高，图和界面均确认中档，HDR10 继续约 60 FPS 提交，关闭、重开和停止通过。1440p SDR 的实际超高评估、关闭和退出均通过。生产引擎的 NR、超分、DLSS FG 多轮热切和跳转事务通过，使用 `VEYRA_TEST_GPU_FAILURE=60:-1` 的超时注入在预期失败后完成停机和设备清理。使用同机 4K30 私有回放执行 `veyra_presentation_pacing_tests` 的 VFG 高 3×，16 秒保持媒体速度 0.996 倍、有实际生成帧并正常停止。AMD Radeon 核显的 DirectML VFG SDR/HDR10 与厂商拒绝 75/75 通过。其它独显的保护由策略测试覆盖，现场采集卡信号和实际驱动挂起没有再次触发。GPU 超时与单帧实时预算的定义见 [Microsoft WDDM TDR](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/timeout-detection-and-recovery)。

## 2026-12-02 2.2.3 本地 AMD VFG 测试包

在 `codex/release-223-amdvfg-20261202` 上整合本地 `main` `764bcc6e`、满档试探退避 `92180955` 和 Antigravity AMD VFG `302cc083`。AMD VFG 使用 AMD 适配器上的 DirectML/HLSL，NVIDIA VFG 保持原生 CUDA 路径。

修复 AMD VFG 导出时漏传显卡能力和 5×、7×、8× 选择被拒的问题。AMD 与 NVIDIA 高档分别读写光流分辨率，旧 AMD 预设缺少分辨率字段时读取 540p 默认值。补齐只读权重的文件边界与张量形状校验、GPU fence 等待错误处理和提交资源保留。设备创建与进程级 DRED 配置在同一临界区执行。

AMD 包在 `runtime/amd-vfg` 随附 DirectML 1.15.4、ONNX Runtime DirectML 1.24.4 及其 providers shared DLL，以及只读权重使用的 NVIDIA 签名原版 `nvVFXVideoFrameGeneration.dll`。便携包和安装包检查 AMD 的四个组件、五个 DXIL 与组件清单，并检查厂商运行组件路径。NVIDIA 包携带其 CUDA VFG 运行组件。对应来源与许可随包提供。

使用 MSVC 2022、Ninja `--parallel 2`、Qt 6.8.3、补丁版 FFmpeg 与锁定的可选 VB-Cable Pack46 构建 `2.2.3`。构建命令与本地校验入口位于 `E:/项目/Veyra/tmp/codex-release-223-amdvfg-20261202`。构建通过，日志 `build-final.log` 和 `build-final-contract.log`。实机 AMD Radeon 核显在 640×360/384p 和 1280×720/480p 各通过 75 项，包括 SDR、HDR10、3×、切镜与厂商拒绝。VFG 设置 705 项、AMD 合同 36 项均通过。完整回执写入同任务的 `logs` 与 `verify`。

最终回执（应用源码 `51f114b59dc6a28efcccba0395bc087336976980`）。`run_checks.py cpu` 的 17 组回归全部通过，包括 Qt Quick 与 9 语词表。RTX 5070 的原生 CUDA VFG GPU 测试 2521 项通过。AMD Radeon 核显在产品导出链路通过 2× 和 8×，分别解码验证 18 和 40 帧，时间戳严格递增。两份便携 ZIP 解包后经 `Veyra.exe` 启动，报告版本 2.2.3、2× 实际补帧与反向厂商拒绝均通过。AMD 界面 5×、7×、8× 均可设置。RX 独显的实时速度和长期稳定性有待实机测试。

使用 `package.py stage`、`package.py archive` 和 `package.py installers` 生成 AMD 与 NVIDIA 各一份便携 ZIP 和安装版，位于 `E:/项目/Veyra/test-packages/codex-release-223-amdvfg-20261202`。便携 ZIP 逐文件通过 CRC 和 SHA-256。安装器核对 PE 2.2.3.0 并离线解包逐文件通过。清单见同目录 `package-verification.json` 和 `SHA256SUMS.txt`。Qt Quick 首次启动缺少暂存测试 QML，补齐 `qml-tests` 和相对启动参数后通过。便携版首轮测试脚本使用了 Windows 环境键的错误大小写，修正脚本后两份包均通过，制品字节一致。

### RTX 5090 用户日志

`logs(2).rar` 来自 2.2.3-beta.4，4K 59.94 Hz 采集开启原帧减半，补帧内容周期 33.367 ms。旧日志 revision 19 的 4× 高档 VFG 批次 P95 中位数 22.72 ms，提交约 120 FPS。新日志 revision 7→8 同为 4K、3× 和两层 NR，超高去糊增加约 12.21 ms，GPU 就绪 P95 中位数从 19.10 ms 增至 32.22 ms。全高试探实测 35.159–35.418 ms，触发高＋中混合调度，仍提交约 90 FPS。revision 50/51 同为 2×，去糊开关前后 VFG 批次约 7.06/7.04 ms。revision 30 的 2× 由设置请求应用。

统计脚本与输出位于 `E:/项目/Veyra/logs/codex-release-223-amdvfg-20261202/rtx5090-field`。现有日志支持 GPU 整组超预算，倍率与画质调整维持现有策略。

## 2026-12-02 AMD 专属 VFG（DirectML + HLSL）集成与 NV-VFG-Turbo 上游推送（Antigravity）

将完成优化的 AMD VFG DirectML + HLSL 引擎（Tile-7 Flash-LDS 窗口交叉注意力 + 融合 `FlowMidWarp` + 零 CPU 等待 96 槽命令环 + 3X–8X 缓存主干 + SDR/HDR10 + GPU 场景切换检测）推送至上游仓库 `https://github.com/Likely7/NV-VFG-Turbo`（`main` `792213e`），并从本地 `main`（`764bcc6e`）新开隔离分支 `antigravity/amd-vfg-20261202`（未合 `main`、未 push Veyra）完整接入 Veyra。

严格执行**AMD / NVIDIA VFG 永不混用规则**（同步写入 `AGENTS.md` 与 `docs/AMD_VFG_DML_2026-12-02.md`）：新增独立后端 `FrameGenerationBackend::AmdVfg = 8`（`"amdvfg"` / `HardwareEffect::AmdVfg` / `pipeline::VfgAmdDmlBackend`）与 5 个 DXC `cs_6_0` 着色器，仅限 AMD 显卡（`0x1002`）启用；NVIDIA 显卡（`0x10DE`）继续完全走原版原生 CUDA `VfgBackend`（`"vfg"`），五层硬门控拒绝任何跨厂商路由或回退。同步接入预设/会话/设置持久化（v32 / v27 / v44，仅使用 `AmdVfg` 时升版）、QML 列表/节点/自动配置界面、渲染分辨率档位（原生零补丁 `540p/480p/448p/416p/384p`）与 9 语词表（4466 条 0 缺译）。

实机排查发现 `D3D12DeviceContext` 对 AMD 适配器强制启用 DRED `PageFault` 会触发 `amdxc64.dll` 栈溢出（`0xC00000FD`）；已在 `src/gfx/D3D12DeviceContext.cpp` 中精准修正为仅在 AMD (`0x1002`) 关闭 `PageFault`（保留 `AutoBreadcrumbs`），NVIDIA 与 Intel 的 DRED 保持完全不变。验证结果：`veyra_vfg_amd_dml_tests`（`640x360 flow=384p` 与 `1280x720 flow=480p`，D3D12 调试层开启）均 67/67 通过（含实机 RTX 5070 拒绝、实机 AMD 拒绝 CUDA VFG、AMD SDR/HDR10 3X 质心单调递增与 `cutMAD=0.000`）；RTX 5070 原生 `veyra_vfg_gpu_tests` 通过；`veyra_vfg_settings_tests` 683/683、`veyra_qml_quick_tests` 338/0/1、`veyra_qml_rife_availability_tests` 11/11、其余单元与 i18n 全过；私有暂存真实 `veyra_qml_ui.exe` 在 RTX 5070（原生 CUDA `vfg` 60 fps、`amdvfg` 拦截）与 AMD Radeon 核显（`amdvfg` 2X 384p 10 fps 0 错误、`vfg` 拦截）双卡 11/11 全通过。未测：AMD RX 7000/9000 独显实时帧率与长跑、实体采集卡与 RIFE 共存下载。 [集成记录](AMD_VFG_DML_2026-12-02.md)

## 2026-12-01 2.2.3 发布前准备（Claude）

在 beta4（`d05df4d5`）上建 `claude/release-prep-20261201`。审查 11-29 以后的全部分支：都已在 beta4 顶端；旧分支中未在 main 的只剩此前决定留分支的 1080i 候选、Lecram、AverMedia 诊断和原生音频原型。修复 NR 精调工作台：均衡器推子被页面滚动接管（加 `preventStealing`），神经主控与主面板实验室列表每次实时预览都整列重建、拖动被打断（列表只随模型变化），`VSlider` 松手值被当作预览发出。另修测试：残差分量上限 3.5、美颜删除按钮落在测试窗口外、15 个引擎测试缺 8 MiB 栈、暂停预览新路径、测试钩子需在开播前启用。

全量构建 0 错误。单元 23 组、Qt Quick、GPU 着色器、NR 模型实验室真实回归 89 项、引擎级 5 组和真实程序效果器矩阵（51 步 0 错误）通过，用户亲手拖动确认。未测 RIFE（需下载）、实体采集卡、AMD/Intel 独显。VFG 高 480p/448p 内存补丁、满档试探退避、热重载拖动时视频约 7 帧/秒等待用户拍板。 [记录](RELEASE_PREP_2.2.3_2026-12-01.md)

## 2026-12-01 AMD 前景稳流（Issue #391）

从本地 2.2.3 主线 `6d0b9bda` 建立 `codex/issue391-amd-object-20261201`。将 elefterian 的 GPL-3.0 `veyra-amd-222-object-8`（`32bd05cbbfbe2454e6bc5a488d5e147394e0d90e`）接入独立的「AMD 前景稳流」开关。列表和节点模式共享同一偏好，初始关闭，关闭后恢复原补帧运动选项。正常模式沿用原 AMD 着色器。前景模式使用作者的轨迹记忆、置信度、对象遮罩和背景平滑，XeSS 使用四分之一尺寸的运动场，变换视图和历史重置时使用平面深度。普通调色值按同一有效运动来源就地更新。前景图初始化失败或尺寸不支持时使用已有 AMD 光流。来源和修改见 [第三方说明](../THIRD_PARTY_NOTICES.md)。

在 E 盘独立工作树以 MSVC、Qt 6.8.3 和 Ninja 二并发构建 `veyra_qml_ui`、`veyra_xess_motion_quality_tests`、`veyra_amf_frc_tests`、`veyra_effect_chain_tests`、`veyra_qml_quick_tests` 和 `veyra_ui_i18n_tests`。首次构建发现无 NVIDIA Optical Flow SDK 时占位实现缺少 `prepare`，补齐后单独无 SDK 编译、链接和运行检查通过。MSVC 长命令的中文路径通过本任务的 UTF-16 响应文件包装处理。 [构建、SDK 和翻译日志](<E:/项目/Veyra/logs/codex-issue391-amd-object-20261201>)

AMD Radeon 核显上的 `veyra_xess_motion_quality_tests <outdir> object-flow amd` 通过。覆盖默认路线、1080p 实际对象遮罩和有界运动场、720p 兼容回退、实时调色及历史重置，D3D12 调试层报告 0 错误。实际程序复测 1440p XeSS 的 640×360 运动与前景深度，1080p FSR 3.1.6 的共同运动场，以及 720p、900p 回退。真实应用配置探针三次启动的 11 项检查通过，涵盖默认关闭、列表和节点联动、关闭后恢复零运动、重启保存开关。 [图形测试](<E:/项目/Veyra/logs/codex-issue391-amd-object-20261201/amd-headless-contract-final.log>) · [实际播放](<E:/项目/Veyra/tests/codex-issue391-amd-object-20261201/app-probe/amd-app-pass2/summary.json>) · [界面回执](<E:/项目/Veyra/logs/codex-issue391-amd-object-20261201/amd-object-ui-20261201-021947/receipt.json>)

首次同步开启时，AMD 驱动编译着色器约 19.9 秒并触发看门狗。改为后台预编译，着色器准备妥当前保留当前播放，完成后使用同设备的 PSO 建图，各图保留各自描述符。冷复验使用同一 HLSL 另编的未缓存测试 DXIL，后台编译约 20.25 秒，其间记录 238 次软件 Present，最长间隔 164.011 ms，随后启用前景模式，未触发看门狗。试用目录仍使用原优化编译的产品着色器。 [冷启动对照](<E:/项目/Veyra/tests/codex-issue391-amd-object-20261201/app-probe/cold-first-o1/cold-toggle/result.json>) · [本地试用](<E:/项目/Veyra/tests/codex-issue391-amd-object-20261201/Try-Veyra-AMD-Object.cmd>)

使用另外两个未缓存的 DXIL 变体复测。后台开始 768 ms 后关闭开关，期间有 10 次软件提交，最长间隔 118.699 ms，随后在编译完成前正常退出。配置保存为开时，后台编译约 25.07 秒，期间记录 243 次软件提交，最长间隔 384.459 ms（含首开），完成后自动启用。正式 O3 试用版复测默认关闭时没有启动后台编译，暖缓存全屏开启后约 314 ms 生效。EffectChain 614 项通过，九种语言无缺译。实机范围为本机 AMD 核显，RX 9070 XT 的 4K 实际游戏画质和稳态性能留待该硬件验证。 [中途关闭与退出](<E:/项目/Veyra/tests/codex-issue391-amd-object-20261201/app-probe/cold-cancel-o2/cold-cancel/result.json>) · [保存开启后冷启动](<E:/项目/Veyra/tests/codex-issue391-amd-object-20261201/app-probe/cold-saved-o1strict/cold-saved/result.json>) · [正式着色器复验](<E:/项目/Veyra/tests/codex-issue391-amd-object-20261201/app-probe/final-warm-smoke/summary.json>)

Qt Quick 完整离屏实跑为 309 通过、1 失败、1 跳过。失败的是统计读数动画的计时用例。单测重跑 1 过 1 失败，未接入本功能的对照构建三次为 1 过 2 失败，组件与用例都和本地 main 一致。 [全量结果](<E:/项目/Veyra/logs/codex-issue391-amd-object-20261201/qml-quick-final.txt>) · [旧版复现](<E:/项目/Veyra/logs/codex-issue391-amd-object-20261201/qml-telemetry-baseline-2.txt>)

## 2026-11-30 2.2.3 满载调度回退

用户要求继续处理深度性能验收缺口。原测试版的 4K60 VFG 高档 2X 增加了约 16% 的每源帧 3D 成本，并使并发 D3D11 窗口的低点下降。关闭提前解码、预合成、完成事件和精确唤醒后，GPU 成本接近旧路径。再将预算不足时的 VFG 边缘光流恢复到旧提交顺序，保留有余量时的新路径。修改与动态解码切换回归提交在隔离分支 `2699fc09`。

用 `build.ps1 -Jobs 2` 构建程序及运行契约、送显、硬解、实际播放和边缘修补目标。最终增量构建用时 56 秒。用 `stage_sync.py` 同步便携测试入口。原始日志在 `E:/项目/Veyra/logs/codex-deep-perf-repair-20261130`，逐帧报告在 `E:/项目/Veyra/tests/codex-deep-perf-repair-20261130`，驱动脚本在 `E:/项目/Veyra/tmp/codex-deep-perf-repair-20261130`。

`compare.py accepted-border-4k60` 和 `accepted-border-heartbeat` 各执行三组交替对照。4K60 高档 2X 的每源帧 GPU 3D 时间 13.350 → 13.367 ms，整卡功耗 198.8 → 198.6 W，提交 104.44 → 104.80 fps。并发 D3D11 窗口仍未稳定达到 290 次／秒，DWM 等待完成计数中位保持 320 次／秒。GPU 负担较轻的两条 NR 文件链路保持就绪收益。

`verify_repair.py final-build` 通过。提前解码关闭、开启和途中切换各 53 个像素、PTS 和标记校验点一致。文件过载恢复和 60→约 33 fps 内容采集节拍回放通过。用 `verify_border.py` 验证 VFG 2X、4X 共十个边缘修补用例，两种顺序像素相同。新版运行 `final-72-switches`，完成 72 次混合设置切换，最长无提交 2.785 秒。当前随包 VFG 的高档 effect 不接受公开的 `CudaGraph` selector，实测返回 `-5`。

`stress.py final-soak-30m` 以 4K30、双层 1440p NR 和 VFG 高档 2X 完成六段共 1800 秒。GPU 占用中位为 88%–89%，1758/1784 个采样达到 85%，无零提交采样或引擎错误，退出码为 0。补做带 48 kHz AAC 测试音轨的实际 WASAPI 过载恢复，音频等待计数保持，补帧恢复。以 `stage_sync.py --check` 核对最终暂存一致。4K60 的并发护栏和整体 10% 提升仍未通过。

[满载回退与实测记录](PERF_DEEP_2026-11-30.md) · [原始结果目录](<E:/项目/Veyra/tests/codex-deep-perf-repair-20261130>)

## 2026-11-30 接续 2.2.3 深度性能

按原深度性能方案第 7 节接续已停止的 AndyGravity 会话。施工分支 `claude/deep-perf-20261130`，接手点 `7ba76d3a`，对照基点 `6d0b9bda`。原工作树和构建目录在 E 盘沿用，交付入口使用单独的本地测试配置。

以 `build.ps1 -Jobs 2` 全量构建，`stage_sync.py --check` 核对测试版程序、着色器和 QML。原始构建日志、逐帧报告和测试录制分别保存在 `E:/项目/Veyra/logs/codex-deep-perf-handoff-20261130` 和 `E:/项目/Veyra/tests/codex-deep-perf-handoff-20261130`。测试脚本放在 `E:/项目/Veyra/tmp/codex-deep-perf-handoff-20261130`。

已验证本地 D3D12VA 解码提前提交的 53 个帧校验点、19 种局部合成、OBS 多入口实录、311 个 Qt Quick 用例、4074 条翻译和预合成送显的逐像素对照。虚拟摄像机的每用户登记指向本轮测试版目录。4K 到显示器尺寸的路径最初误判为超分预缩放，修正后实际截图、录像、回放和摄像机均按选定尺寸输出，D3D12 几何测试覆盖该分支。使用测试版运行时执行 4K NVENC 导出探针，得到 3840×2160 的 12 帧。

热切换连续取消会使预览迟迟得不到可送显的图，冷 NGX 键切换时还会合并两次等待。限制连续取消、完成冷键切换并让恢复的图先提交一帧。最终 72 次混合切换最长停顿 2.80 秒，72 次密集切换倍数为 1.02 秒。GPU 回归中，原文件过载测试在开播后更新延迟，但旧测试钩子只读一次。改为只对开播前已启用钩子的测试进程读取动态值，复测注入阶段跳过 144 个预览机会，撤去延迟后补帧恢复且音频连续。图片尺寸用例改走已验证的便携运行时入口，完整用例通过。

运行 `run_cases.py final4k30`、`run_cases.py final1080sr`、`run_cases.py final4k60`、`run_cases.py matched60` 及 `capture_final.py` 完成各场景三组对照。4K60 高档的外部 D3D11 心跳未达到验收目标，单独关闭提前解码或预合成后仍低于 290 次。执行 `soak.py` 持续播放 1800 秒，1783 个 GPU 采样全部达到 85%，进程正常退出。启动器短测与暂存比对通过。暂存目录内的本轮探针可执行文件已清除，OBS 解压副本的递归清理被自动审批拦截，录制和日志仍可查看。

[施工与指标](PERF_DEEP_2026-11-30.md) · [验收证据索引](<E:/项目/Veyra/reports/codex-deep-perf-handoff-20261130/RESULTS.md>)

## 2026-11-29 2.2.3 并入本地 main（Claude）

用户要求整合 Google（Antigravity）、Codex 与 Claude 的分支并合入 main。整合分支 `claude/integrate-main-20261129`（工作树、构建均为 `claude-223-stabilize-20261129`）合入 `claude/auto-config-20261129`（含 `feat/veyra-2.2.3-overhaul`、稳定化、一键适配与 2.2.3 性能方案）、`codex/nr-model-lab-20261129` 和 `claude/perf-diagnostics-followup-20261128`；11-26/27 的 1080i 候选按 2.2.2 整合结论继续留在分支。NR 叠层统一为 Codex 的残差层实现（兼容读取 2.2.3 测试版的 v30/v25），其余 2.2.3 改动保留；处理细节、构建代码页问题和验证结果见 [整合记录](MAIN_INTEGRATION_2.2.3_2026-11-29.md)。

## 2026-11-29 原生 NR 调节和 Model Lab

从 main `b49fd2b7` 建立 `codex/nr-model-lab-20261129`，在 `E:/项目/Veyra/worktrees/nr-native-model-lab-20261129` 独立施工。原生接入 A 的 168 轴、B 的 86 轴、逐层 Fine-tune、前后调色、真实推理／低成本残差层、同帧预览、配方与图片／视频导出。开发和验收使用已审查的 SF 310.9.16 及 310.8.0 运行时原件，修改权重仅发生在本进程内存。

并发 2 使用 `E:/项目/Veyra/tmp/codex-nr-model-lab-20261129/build.py` 构建，产物在 `E:/项目/Veyra/build/nr-native-model-lab-20261129/host`。Windows 链接器把 Ninja 响应文件内的中文依赖路径解为错误编码，构建参数改为指向同一 E 盘 SDK 和 Qt 的现有依赖别名，应用和 Qt 测试链接通过。CPU 模型设置测试的 8K AMD 光流断言依据主线既有源尺寸合同修正，NR 输入预算独立校验。

RTX 5070 上执行 254 轴的 4,992 次逐轴推理、真实播放和 QML 同帧回归、前后调色十项、4×4 分块大图、RTX Video SR／DLSS SR／DLSS FG 组合、八组真实截图、五组保留 VFR PTS 的 NVENC 导出、HDR／时域／复合 Shader 与低成本残差对照。NVOF 4／2／1 档均有实际驱动资源。HWS 4K 功能验证通过，驱动无增强基线仅约 1.4 FPS，稳态 4K60 待正常输入。低成本残差路径在本机 1080p 对照将 GPU P50 由 8.29 ms 降至 4.85 ms，显存采样峰值由 1268.37 MiB 降至 805.80 MiB。

交叉审查补齐大图以像素设置和节点顺序确认完成后保存、静态截图等待同一修订号的参数实际出图，以及快速预览保留所选的真实层。调色用例从预览历史和冷重渲染各取中性帧时产生差异，统一为缓存帧重新渲染后，中性前后逐像素相同。普通图片的测试图显式保留末端 FG 节点，复核载入视频配方时应用采用图片参数。

主程序、真实入口测试与截图组合通过 `build.py veyra_qml_ui veyra_nr_lab_playback_tests veyra_screenshot_combination_tests veyra_live_presentation_tests` 构建。也运行了 `veyra_image_dimension_tests --tiled-lab-compare`、`--tiled-color`、`NrLabExportTests.ps1`、CPU 配方/预设/节点回归、Qt Quick 和 `scripts/i18n/extract.py --check`。测试和本地试用入口位于 `E:/项目/Veyra/tests/nr-native-model-lab-20261129`。全量参数、日志和对照见验收报告。 [验收结果](<E:/项目/Veyra/reports/nr-native-model-lab-20261129/RESULTS.md>) · [应用构建](<E:/项目/Veyra/logs/codex-nr-model-lab-20261129/build-20261129-090531/receipt.json>) · [独立试用入口](<E:/项目/Veyra/tests/nr-native-model-lab-20261129/player-stage/Start-Veyra-NR-Lab.cmd>)

## 2026-11-28 性能诊断发布后跟进（Claude）

2.2.2 已收录性能诊断（`19e11bcd` 原样整合 Claude 的未完成分支，`9fd7c244` 加固 ZIP 解包与偏好导出）。本分支 `claude/perf-diagnostics-followup-20261128` 自 main `b49fd2b7` 修正发布后发现的问题：诊断对话框在窗口弹出层重开时按隐含尺寸缩小、长文本把对话框撑宽，改为隐含尺寸并约束换行文本；PS5 键鼠映射锁定时 Ctrl+Alt+M 只在诊断记录进行中留给程序；没有记录器的旧版本只分析日志时给出日志时长、说明和 `player-timing` 各阶段 P95（含 `gpuNrP95Ms`），不再显示 0；记录期间没有播放时报 G4。`docs/PERF_DIAGNOSTICS.md` 补数据包格式、分析方法、规则 R1–R18 与隐私说明。

构建 `build/claude-perf-diagnostics-followup-20261128`，测试目录 `tests/claude-perf-diagnostics-followup-20261128/app` 的运行库硬链接自 2.2.2 终版测试目录。分析器 23 项、逐帧记录 13 项、Qt Quick 309 项通过（1 项可选对照跳过），对话框测试按状态校验宽度并存截图，翻译 3739 条无缺失。界面测试在测试目录里卡死是因为目录只有 `qwindows.dll`，离屏平台缺插件时弹出隐藏错误框；测试进程指定 deps 的平台插件目录即可。

真实程序界面核对、4 分钟实录和记录开销对比需要独占 GPU，用户的 Veyra 当时在运行，未做。开发用跑分工具在 `E:/项目/Veyra/private/perf-lab`，只在本机，不进仓库和安装包。[回执](<E:/项目/Veyra/reports/claude-perf-diagnostics-followup-20261128/FINAL.json>)

## 2026-11-28 Veyra 2.2.2 正式构建与发布

合入 Y210／P210 `0103cec1` 和实时翻译下载备用线路 `52481824`。应用与源码标签对应产品提交 `52481824847b6ad20c9872af1fa3575ff8b74141`。复用 2.2.2 构建目录，以 `tmp/codex-release-2.2.2-20261128/build-local.py --ffmpeg-9.0.2` 并发 2 构建 13 个目标，保留正式更新公钥及已审查供应商运行组件。

生成 NVIDIA、AMD 安装器及便携 ZIP，二者分别核对 1,825 和 2,448 个归档文件。实际从解压包根启动器打开视频，原帧送显分别为 465 和 486 帧。Ed25519 更新索引独立验签，使用 2.2.1 正式包的更新工作器激活具体 2.2.2 包，预设、LUT 和偏好文件的摘要保持一致。首次升级验证误用了发行包未随带的 Qt offscreen 插件，旧版索引按设计保留。使用发行包的 Windows 平台插件复测通过。

对应源码包含 FFmpeg 9.0.2 补丁树、RedDuke 1.4.0 网络层和共用 Chiaki/libdovi 源码。Release 对照图分别使用 T900 逐帧实测和 Lanczos-2 同源画质截图。[构建回执](<E:/项目/Veyra/logs/codex-release-2.2.2-20261128/build-20261128-010055/receipt.json>) · [资产校验](<E:/项目/Veyra/reports/codex-release-2.2.2-20261128/ASSETS.json>) · [升级验证](<E:/项目/Veyra/reports/codex-release-2.2.2-20261128/production-update-smoke.json>) · [对照数据](RELEASE_NOTES_2.2.2.md)

## 2026-11-28 Y210、P210 原生采集

在 `codex/native-y210-p210-20261128` 接入 DirectShow Y210 与 P210。保留 10 位采样，P210 每行使用独立 UV，按驱动的范围、矩阵和传递函数转换；采集卡列表按设备枚举显示。两种格式使用独立着色器，旧 NV12、P010、YUY2 和打包格式的着色器与 2.2.2 基线一致。采集设置、格式帮助与引导同步说明 HDR10 的 PQ 设置。

复用 `build/codex-community-pr-followup-20261127`，通过 `tmp/native-y210-p210-20261128/build-local.py --ffmpeg-9.0.2` 以并发 2 编译主程序及相关测试。采集布局 312 项、8 种格式色度、FP16 154 项、采集启动 31 项、时序 573 项、60 FPS 固定 60→30 回放 34 项、新手引导 7 项通过。九种译文缺失为 0，复用测试程序可从新启动器正常打开与退出。回放初跑误用了 30 FPS 视频和缺少 NGX 配置的构建目录，改用 60 FPS 视频及已有应用运行目录后通过。v210 测试参考更新为现有着色器已使用的奇数像素色度插值。

HWS PCIe `UHD Video 1` 实测 4K60。Y210 固定 60→30、VFG 高 2× 全屏两轮送显约 59.94 FPS，1% Low 57.63／57.37 FPS，采集回调到 Present P95 38.59／38.80 ms。10 轮合计约 115 秒稳态采集丢帧增量为 0。旧 NV12 和 P010 与基线做同卡对照。用同一帧游戏原始采样验证红色，两种 4:2:2 解码与独立 BT.2020/PQ 参考的最大偏差均为 0.00208 scRGB。该卡未枚举 P210，已用实卡样本无损重排与 GPU 色条验证 P210 解码，仍缺 P210 实卡性能数据。

[测试数据和游戏截图](<E:/项目/Veyra/reports/native-y210-p210-20261128/RESULTS.md>) · [构建回执](<E:/项目/Veyra/logs/codex-native-y210-p210-20261128/build-20261128-004303/receipt.json>) · [回归日志](<E:/项目/Veyra/logs/native-y210-p210-20261128>) · [本地测试入口](<E:/项目/Veyra/tests/native-y210-p210-20261128/Start-Veyra-Y210-P210-test.cmd>)
## 2026-11-27 实时翻译模型备用下载

在 `codex/asr-download-mirrors-20261127` 给 Qwen 1.12 GB 的 GGUF 加入魔搭官方固定修订，给 Whisper Turbo、Parakeet 压缩归档和 llama.cpp Vulkan 运行库加入 GH-Proxy。原下载入口可在失败后自动切换。失败日志包含资产、起始及最终主机、HTTP 状态和已收到的字节数。模型及运行库继续按需下载并核对大小、SHA-256 和归档成员。2.2.1 的另一起完整下载后校验失败报告由已有的 Windows 解包路径修复覆盖相关路径。 [Issue #369](https://github.com/Likely7/Veyra-NRVideo/issues/369)

四个备用资产本机均完整下载，合计 2,201,443,574 字节，摘要与主线固定值一致。用 `tmp/asr-download-access-20261127/build-local.py` 复用 2.2.2 构建，主程序及实时翻译测试目标通过。实时翻译回归 61 项，下载夹具 16 项。令所有 Whisper 主地址返回 503 后，实际 Qt 下载器切换运行库、VAD 和 563,790,207 字节的 Whisper 归档，解包并验证各成员，通过 26 项。测试使用临时配置。本轮验证来自本机网络。 [镜像完整校验](<E:/项目/Veyra/reports/codex-asr-download-mirrors-20261127/full-hash-verification.json>) · [Whisper 实际下载测试](<E:/项目/Veyra/logs/codex-asr-download-mirrors-20261127/whisper-mirror-e2e.log>)

## 2026-11-27 Veyra 2.2.2 默认实时优先级与本地安装包

在 `52bb4e8f` 将新配置的 GPU 优先级切到「实时」，设置页和后端使用同一档位。已有明确保存的优先级继续按原值读取。启动音乐沿用仅在用户开启时播放的逻辑，随包附带已经确认的音乐文件、独立说明和清单。

用 `tmp/codex-222-realtime-package-20261127/build-local.py --ffmpeg-9.0.2` 复用 2.2.2 构建目录，主程序、启动器、更新器、分析器和音乐测试五个目标通过。i18n 检查 3,736 条，九种译文缺失和占位符问题均为 0。组装程序使用当前着色器、FFmpeg 9.0.2 和 DLSS SR 310.9.16，复用审计的 NVIDIA 运行组件，清单验证了 1,799 个文件，其中 118 个着色器。用 `scripts/package-windows-installer.py --local-test` 构建 2.2.2 NVIDIA 安装包。

通过同一批文件和启动器在私有配置下测试。新配置实际调度为 `requested=5 actual=5`，启动音乐停在 0.00 秒，打开本地视频后有 166 个原帧送显。有已保存的「高」和音乐开启的配置得到 `requested=4 actual=4`，以零音量启动了音乐。音乐测试覆盖打开媒体意图、加载时停止和播放中停止。该轮使用 RTX 5070 和本地视频，实卡对照见上节。

[本地安装包](<E:/项目/Veyra/test-packages/codex-222-realtime-package-20261127/Veyra-2.2.2-NVIDIA-win64-setup.exe>) · [构建回执](<E:/项目/Veyra/logs/codex-222-realtime-package-20261127/build-20261127-224603/receipt.json>) · [启动回归](<E:/项目/Veyra/reports/codex-222-realtime-package-20261127/startup-smoke.json>)

## 2026-11-27 固定 60→30 的 VFG 高档送显修复

在 `codex/vfg-stability-20261127` 提交 `538fd8d8`。MCS 4K-T900 的逐帧数据定位到固定 60→30 切换首份画面时的短对。补帧拒绝后，两张原帧被安排在一起，随后出现 29.17 ms 间隔。让短对沿用正常送显相位，并隔离其相位学习。将 VFG 第一次实际插值的冷成本归到预热，预算百分位改用 64 样本内的栈空间。预算结果对拍 117,936 项，差异为 0。

复用 `build/codex-community-pr-followup-20261127`，用 `tmp/vfg-stability-20261127/build-local.py --ffmpeg-9.0.2` 并发 2 编译主程序和相关检查。时序 573 项、呈现调度 253 项、采集启动 31 项、实时预览 57 项、精确等待 9 项通过。通过 `bench.py` 和 `metrics.py` 对比 2.2.1 正式 NVIDIA 包和 2.2.2 测试版。台架为 RTX 5070、MCS 4K-T900、2560×1440p60 NV12、固定 60→30、VFG 2× 全屏。

常规高档配对的 1% Low 为 53.52→53.80 FPS，回调到 Present 的 P95 为 35.64→35.56 ms。启用 CUDA 计时的配对 P95 为 35.90→35.83 ms，单轮 1% Low 为 55.07→54.38 FPS。压力用例每版两轮共约 38 秒，超过 25 ms 的间隔从 13 次降为 1 次，剩余一次为切镜重置。有效生成帧的 A/B 来源、时间中点与重复计数均通过。因失焦及退出全屏作废的轮次保留记录。中档和 Reflex 的显示排队变化在两版复现，并进行了配对复测。 [实卡数据和复测结论](<E:/项目/Veyra/reports/vfg-stability-20261127/VFG_STABILITY.md>) · [构建记录](<E:/项目/Veyra/logs/codex-vfg-stability-20261127/build-20261127-220750/receipt.json>)

运行 `verify-runtime.py`，1440p 的全档全倍数 GPU 夹具到达 230 秒时限，改用 720p 跑完整夹具，8 位与 10 位共 2,521 项通过。测试入口使用私有配置，已启动并正常退出。 [GPU 检查](<E:/项目/Veyra/logs/vfg-stability-20261127/native-vfg-gpu-720p.log>) · [测试版入口](<E:/项目/Veyra/tests/vfg-stability-20261127/Start-Veyra-2.2.2-VFG-test.cmd>)

## 2026-11-27 VFG 高档批次计时复核

在 MCS 4K-T900、RTX 5070 和 320 Hz 主屏上使用 1440p60 NV12、固定 60→30、VFG 2×、全屏和高 GPU 优先级。用 E:/项目/Veyra/tmp/codex-vfg-high-regression-20261127/bench.py 对 2.2.1 正式 NVIDIA 包和 2.2.2 现有测试 EXE 进行交替对照。高档标准、高档加 NVIDIA 低延迟和中档共 18 轮实卡测试，稳定窗口采集丢帧 0。使用 metrics.py 统计 16 轮的 28,435 次稳态送显，另用独立缓存、不添加逐帧或 GPU 遥测记录复跑两轮。两版加载相同的 VFG 运行组件。 [复测报告和逐轮记录](<E:/项目/Veyra/reports/codex-vfg-high-regression-20261127/VFG_HIGH_RETEST.md>)

高档常规设置的逐帧 P95 为 GPU 批次 15.79→15.84 ms，采集回调至 Present 35.75→35.97 ms，DXGI 估计的 Present 到 vblank 4.08→4.19 ms。1% Low 为 54.53→54.29 FPS。新版一轮出现 29.17 ms 提交间隔。CUDA 模型计时 14.73→14.70 ms。同 EXE 仅替换 f5c56a58 前后的送显着色器，第一次对照出现 0.59 ms 批次差，倒序对照两边均为 15.60 ms。原口径两版 GPU 批次 P95 为 16.12→15.97 ms，回调至 Present 返回 P95 为 37.08→38.47 ms。改用逐帧稳态对照，因为旧统计窗口最长覆盖约 40 秒，截取预热后的日志仍可能保留预热样本。现有证据支持更正之前的版本差值解释，补帧产品逻辑未修改。

实测结束恢复台架 QML 和当前着色器，复核二者身份，移除旧包的临时解压副本。物理屏幕光学延迟未测。

## 2026-11-27 2.2.2 主线整合与实卡版本对照

基线是 `f5c56a58`。核对 2.2.1 以来的 82 个工作树，保留主线里的 Antigravity 启动和打包修复 `72cc0161`。从 Claude 原工作树的私有索引取性能诊断源码，集成于 `19e11bcd`。修复诊断 ZIP 解包目录复用和设置导出范围，最终构建源码为 `9fd7c244`。源变更和实测范围见 [2.2.2 整合记录](INTEGRATION_2.2.2.md)。

复用 `build/codex-community-pr-followup-20261127`，运行 `tmp/codex-2.2.2-integration-perf-20261127/build-local.py --ffmpeg-9.0.2`，并发 2。主程序、性能分析器、便携启动器、更新工作器和 Qt Quick 编译通过。共用测试程序核对 118 个 DXIL。第一次从共用目录直接运行时缺 Qt QML 模块，改用项目现有 Qt 路径及独立档案启动脚本。入口实测打开并正常退出。 [构建记录](<E:/项目/Veyra/logs/codex-2.2.2-integration-perf-20261127/build-20261127-191226/receipt.json>) · [启动日志](<E:/项目/Veyra/logs/codex-2.2.2-integration-perf-20261127/user-launch-smoke.log>)

`run-final-qa.py` 验证逐帧采样 13 项、分析器 20 项、实时帧时序 568 项、GPU 缩放 36 项。Qt Quick 基础 306 项通过、1 项可选栅格对照跳过，补跑新增性能诊断界面 3 项。翻译提取 3736 项，九种语言与占位符检查均无遗漏。真实文件播放自动生成 597 条送显记录及诊断 ZIP，重分析与两份 ZIP 对比保留已有目录中的笔记。 [最终测试回执](<E:/项目/Veyra/reports/codex-2.2.2-integration-perf-20261127/validation-unit-20261127-192038.json>) · [新增界面测试](<E:/项目/Veyra/logs/codex-2.2.2-integration-perf-20261127/diagnostics-ui/qml-results.txt>) · [实际诊断回执](<E:/项目/Veyra/reports/codex-2.2.2-integration-perf-20261127/validation-diagnostics-20261127-192236.json>)

`capture-bench-full.py` 同画面 HDMI 环回实测。预检时修正 Win32 DPI 导致馈送窗口未覆盖整个 HDMI 输出的问题，按各包原始入口启动。正式测量 13 轮，T900 全部协商到 2560×1440p60 NV12。固定档的 2.2.2 高档全屏约 60 FPS 送显，1% Low 54.6–55.8 FPS，中档窗体为 53.2 FPS，三个测量窗口采集均无丢帧。相对 2.2.1，高档 GPU 批次 P95 增加 1.0–1.3 ms，兼容档仍有低帧波动。ETW 访问被拒，保留软件 Present 与 DXGI 统计。 [逐轮结果](<E:/项目/Veyra/reports/codex-2.2.2-integration-perf-20261127/capture-matrix.json>)


## 2026-11-27 Lanczos-2 AA 缩小

窗口和全屏送显原先用加宽的 Catmull-Rom，NR 处理尺寸、超分前缩小、双重超分中间缩小和超分后缩回原先用 Area。这些路径改用随缩小倍率加宽的 Lanczos-2 AA。超分页提示写明实际算法。送显通过同号权重配对取样，大于 4:1 的小窗口沿用既有核宽上限。智能超分按检测到的原放大方式反推渲染尺寸。

处理链在线性光中计算。共享纹理块复用解码和 HDR 恢复结果，HDR 高光附近限制负瓣产生的暗圈。2:1 输出使用固定对称权重和较小的共享区。支持 D3D12 同格式族转换时，SDR 超分结果通过 sRGB 视图逐像素解码，其他设备使用原有的着色器解码。配对滤波曾在 SDR 缩回中产生最多 7 个码值的误差，撤回了处理链的配对取样。 [格式兼容依据](https://microsoft.github.io/DirectX-Specs/d3d/RelaxedCasting.html)

使用 `tmp/codex-lanczos2-aa-20261127/build-local.py` 配置 FFmpeg 9.0.2、并发 2，构建主程序、GPU 像素测试、实际播放入口和翻译检查。使用公用测试程序和私有配置。将本轮变化的着色器从构建目录的硬链接单独复制后重新校验，118 个 DXIL 一致。翻译检查 9 种语言均无缺项。 [构建日志](<E:/项目/Veyra/logs/codex-lanczos2-aa-20261127/build-20261127-161505/compile.log>) · [运行目录核对](<E:/项目/Veyra/logs/codex-lanczos2-aa-20261127/verified-verify.json>)

RTX 5070 上，送显 GPU 测试检查了 1:1、缩放、旋转、黑边和 HDR 高光。4K→1440p、4K→1080p 两组频率图案相对 Lanczos-3 参考的 RMS 误差比 Catmull-Rom 分别下降约 5.6% 和 8.1%。两组 GPU 送显耗时约 0.20→0.22 ms、0.13→0.13 ms。实际 SDK 的 SDR 8K→4K 超分缩回最大误差为 1 个 8 位码值，SR 阶段本次为 4.99→4.89 ms。另验了 HDR 超分恢复、4K→1080p 双重超分、非整数缩小和智能超分两种反推。 [送显](<E:/项目/Veyra/logs/codex-lanczos2-aa-20261127/verified-present/result.log>) · [缩回](<E:/项目/Veyra/logs/codex-lanczos2-aa-20261127/verified-supersample/result.log>) · [双重超分](<E:/项目/Veyra/logs/codex-lanczos2-aa-20261127/verified-dual/result.log>) · [智能超分](<E:/项目/Veyra/logs/codex-lanczos2-aa-20261127/verified-smart-hdr/result.log>)

用 `playback-ab.py` 按旧、新、新、旧的顺序回放同一段 GTA。提交约 29.83 FPS，提交间隔 P99 旧版 34.16–34.19 ms、新版 34.23–34.43 ms。送显 GPU 时间中位数分别约 0.085 ms 和 0.085–0.086 ms。启动 NR 后另跑了 GTA 和 4K60 动态测试图，后者提交 59.95 FPS，P99 为 17.78 ms。数据来自文件回放和本机 GPU，范围限于测试显卡和应用提交环节。 [回放数据](<E:/项目/Veyra/reports/codex-lanczos2-aa-20261127/replay-metrics.json>) · [游戏画面对照](<E:/项目/Veyra/reports/codex-lanczos2-aa-20261127/gameplay-1440p-to-1080p.png>)

另将 GTA 素材转为探针要求的 1080p，验证 NR 三层在不同处理尺寸下的连接。3 帧共 9 次 NR 运算，下游读到的当帧纹理与参考全部逐字节一致，D3D12 调试层报错为 0。 [NR 测试](<E:/项目/Veyra/logs/codex-lanczos2-aa-20261127/verified-nr-stack3-1080p/result.log>)

## 2026-11-27 智能超分 PR #258

circerio 的智能超分在单层 RTX 视频超分（标准）下根据原图留下的放大特征，识别稳定的渲染尺寸，反推后再调用 VSR，默认关闭。双线性和对齐 2× 两种算法共用采样统计和异步回读，支持 SDR 和保留 HDR 输出的 HDR10。普通 4K 源若没有稳定的匹配，仍按该片源原有的超分路径处理。 [PR #258](https://github.com/Likely7/Veyra-NRVideo/pull/258)

本地基线 `90ab9246` 合入 PR 原始头 `8b2e655f`，手工合并七处冲突。与 GitHub PR 采用相同的预设 v42、预设库 v29 和会话 v24。启用智能超分的文件写 `.smart-sr`，预留相同的 FSR 锐化字段，继续解析已有 XeSS 与 FSR 锐化配置。在本地测试中，智能开关和已有锐化参数可以同时保存并分别恢复。旧预设文件保持原字节。

复用 `build/codex-community-pr-followup-20261127`，按 `tmp/codex-smart-sr-258-20261127/build-local.py` 构建，FFmpeg 9.0.2，并发 2。主程序、实际 HDR 图像和实时呈现入口均编译成功。效果链 579 项、预设库 685 项、预设文件回归和 9 种翻译校验通过。Qt Quick 使用软件渲染与离屏环境，306 项通过、1 项跳过。首次用离屏默认渲染后端的测试未通过，改用本项目验收配置复测。 [构建](<E:/项目/Veyra/logs/codex-smart-sr-258-20261127/build-20261127-114602/compile.log>) · [预设测试](<E:/项目/Veyra/logs/codex-smart-sr-258-20261127/merge-library/result.log>) · [Qt Quick](<E:/项目/Veyra/logs/codex-smart-sr-258-20261127/merge-qml-software/results.log>)

RTX 5070 的 HDR10 测试两种放大方式均从 4K 识别到 1920×1080。亮底黑字和黑底白字的笔画面积分别为参考的 95.5% 和 104.8%。用 4K60 的动态 SDR 样片验证了从 1920×1080 切到 2560×1440，耗时统计取启动后实际运行区间。同画面对照中，超分 GPU 耗时中位数从 7.53 ms 降到 2.65 ms，提交帧间隔 P99 从 18.02 ms 到 19.12 ms。另一段带额外压缩的素材没有足够的检测证据，继续做整幅超分。智能开关关闭时，该素材在旧代码与合入代码的提交间隔 P99 为 18.15 和 18.13 ms。 [实际 HDR 像素检查](<E:/项目/Veyra/logs/codex-smart-sr-258-20261127/merge-hdr/result.log>) · [SDR 检测时间线](<E:/项目/Veyra/logs/codex-smart-sr-258-20261127/merge-sdr-exact-on/engine.log>) · [回放指标](<E:/项目/Veyra/logs/codex-smart-sr-258-20261127/playback-compare.json>)

回放用 `tmp/codex-smart-sr-258-20261127/qa.py` 的 `baseline`、`local`、`exact` 模式，测试进程使用私有配置。素材源为 `tests/codex-github-fixes-20261126/media/gta-native-2997.mp4`。无损样片去饱和后分别缩到 1080p 和 1440p，用双线性放大到 4K，60 FPS，libx264 QP 0。复用 `tests/runtime-dependency-refresh-20261127/app` 的测试程序。性能数据覆盖本机文件回放和测试图案，主机实卡以及高负载 HDR 组合沿用作者的测试记录作为参考。

GitHub PR 的兼容提交为 `e38da465`，合并提交为 `55ebc7b0`。PR 分支用独立构建验证 Windows 主程序、效果链 573 项、预设库 674 项、预设往返及两种 HDR 反推。旧分支的链接器无法解析中文 Qt 路径，改用指向同一 E 盘依赖的既有 Qt 兼容入口。两边生成的 v42 预设字段顺序和字节一致，只有代表本地锐化值的字段从默认 0 变为 35。与 GitHub 主线同步时，本地继续使用已实测的兼容实现。 [GitHub 分支构建](<E:/项目/Veyra/logs/codex-smart-sr-258-upstream-20261127/build-20261127-120441/compile.log>) · [预设比对](<E:/项目/Veyra/logs/codex-smart-sr-258-20261127/preset-wire-check.log>) · [GitHub 分支 HDR](<E:/项目/Veyra/logs/codex-smart-sr-258-20261127/upstream-hdr/result.log>)

## 2026-11-27 采集卡自动去重与补帧节奏

基线是本地 main `4b0312ca`。来源为用户提供的 @George Discord 投稿，面向 2.2.1 的 UGREEN CM630 + PS5 Pro 报告和 `veyra-2.2.1-capture-fixes.zip`。报告记录了 60.01 Hz 采样与 59.94 Hz 主机约每 14 秒发生一次错位，以及静止地图开关时出现的额外停顿。

在 59–61 Hz 采集的自动去重和图内补帧路径中，检测到已拟合的 30 帧画面晚一个采样槽时，给后续补帧保留最多 1.1 槽余量。依据最近约 30 秒的活动画面更新余量，静止或慢速菜单暂停老化。学到 30 帧后，静止画面沿原节奏刷新。恢复运动后用新画面重新拟合，逐步收回内容时钟偏移和补帧呈现等待。DirectShow 单槽邮箱遇到下一份同画面的重复拷贝时可保留未读的首份及其原采样时间和序号，真实时间断点仍随最新帧送出。

余量以实测错位触发，省去投稿中的启动阶段预留一整槽。投稿的第 11–13 项为限速、会话固定余量和依赖两者的实验时钟，其中限速会丢掉真 60 帧的隔帧画面。本轮实施节奏与邮箱修复，真 60 帧仍使用全部新画面。显式“帧节奏修复”走原调度路径，专有运行库和预设格式沿用基线。

复用 `build/codex-community-pr-followup-20261127`。通过 `tmp/codex-capture-timing-20261127/build-local.py` 以 2 并发构建 `veyra_qml_ui`、`veyra_live_presentation_tests`、`veyra_live_timing_tests`、`veyra_capture_color_tests`、`veyra_presentation_worker_tests`，使用 FFmpeg 9.0.2。首次运行修正了构建目标名和测试变量与 Windows 宏的冲突。最终编译通过，时序 568 项、采集色彩及原生接收端 296 项、呈现工作线程 249 项通过。合成的一槽相位偏移随后遇到下一次拍频，最长内容帧间隔从 66.612 降至 35.369 ms。长静止余量、恢复运动、真 24/25/40/60 帧的选择均有针对性检查。 [构建记录](<E:/项目/Veyra/logs/codex-capture-timing-20261127/build-20261127-110810/compile.log>) · [测试日志](<E:/项目/Veyra/logs/codex-capture-timing-20261127/unit>)

将已有的 29.97 FPS GTA 游戏录像缩为 1080p，注入 1.5175 秒静止并无损重采样到 6001/100 FPS。夹具用原输入采样时间模拟回调，校正了早期基线用去重后时间模拟的误差。用 RTX 5070 和 VFG 2X 跑两轮 54 秒回放，顺序互换。两组均使用同一构建，关修复的对照设 `VEYRA_TEST_LEGACY_AUTO_CAPTURE_TIMING=1`。回放命令为 `python -B -X utf8 replay.py <legacy|fixed> <beat|beat-repeat> <视频> --dedup-vfg-auto 54`，脚本位于本轮 `tmp`。下表提交间隔统计剔除前三秒启动，尾段读数是界面同口径的 10 秒滚动 1% Low。

| 指标 | 第一轮 关闭 → 启用 | 倒序复测 关闭 → 启用 |
|---|---:|---:|
| 提交间隔 P99 | 21.13 → 18.66 ms | 19.93 → 18.93 ms |
| 最长提交间隔 | 50.24 → 39.81 ms | 55.23 → 35.95 ms |
| 超过 25 ms 的提交间隔次数 | 22 → 10 | 22 → 10 |
| 到期未提交的生成帧 | 1 → 0 | 4 → 0 |
| 补帧预算拒绝帧对 | 1 → 0 | 2 → 0 |
| 尾段滚动 1% Low | 51.44 → 49.40 FPS | 43.16 → 53.94 FPS |
| GPU 补帧时间中位数 | 3.29 → 3.40 ms | 3.43 → 3.53 ms |
| GPU 补帧时间 P95 | 4.73 → 10.84 ms | 9.59 → 9.95 ms |

拍频余量峰值 16.664 ms，调度等待中位数由 24.7–25.1 ms 增至 33.9–34.6 ms。真 60 帧对照两侧均处理 659 张原画面，0 张被去重跳过，余量为 0。两档 60→30 约 30 帧，120 Hz 输入中的 30 帧内容两侧各处理 366 帧。GPU 耗时和短窗低帧存在跨轮波动。回放核验了提交节奏和时序修复，CM630 实卡回调、PS5 联机结果和屏幕端到端延迟尚待专项测量。 [逐轮对比数据](<E:/项目/Veyra/logs/codex-capture-timing-20261127/comparison.json>)

本轮共用 `tests/runtime-dependency-refresh-20261127/app` 测试程序，114 个着色器与编译输出独立核验一致。保留构建、私有日志及复跑脚本，清理生成的两段测试视频和临时基线程序，共 998,569,462 字节。复跑视频的输入保留在 `tests/codex-github-fixes-20261126/media`。用于拍频的 FFmpeg 主要参数为 `-stream_loop 3 -i gta-native-2997.mp4 -t 59 -an -vf "scale=1920:1080,setpts='PTS+gte(N,495)*1.5175/TB',fps=6001/100:round=up" -c:v libx264 -preset ultrafast -qp 0 -g 120 -pix_fmt yuv420p -video_track_timescale 60010`。 [着色器配套检查](<E:/项目/Veyra/logs/codex-capture-timing-20261127/unit/shader-check.json>)

## 2026-11-27 SDK、运行库和模型更新

以本地 main `30cde02a` 为基线，公共 DLSS SDK 和签名 DLSS SR 更新到 310.9.16，NVENC 头文件更新到 n13.0.19.1 并维持 13.0 ABI。RedDuke RX 7000 worker 更新至 1.4.0 网络层，保留当前 ZLUDA、模型与缓存。构建采用 FSR SDK 2.4.0 的头文件，兼容运行库保留 2.3.0。AMD 核显 ABBA 对照的超分 GPU P50 为 16.411→17.584 ms，独立留存 2.4.0 官方运行组件。RTX 5070 和 AMD 核显的 FSR 补帧热切换分别通过 18、15 轮，共 774、660 个生成帧，D3D12 错误为 0。RX 7000 的 14 项诊断和 67 项 GPU 进程间检查通过。 [上游版本、证据和硬件范围](<E:/项目/Veyra/reports/runtime-dependency-refresh-20261127/DEPENDENCY-AUDIT.md>)

按需下载更新到 ANR B20 和 sherpa-onnx 2.0.3。实测 B15→B20 官方下载、原设置保持和重开生效，1080p HDR 两版均生成 360 帧，失效为 0。4K60 PQ 软件解码压力回放两版均未持续提交补帧。Parakeet 和 Whisper 用旧缓存升级，保留模型且新版组件验证通过，两个版本分别识别出相同的 4 句文本。Qt Quick 306 项通过、1 项跳过，九种语言无缺失。 [ANR 最终界面](<E:/项目/Veyra/tests/runtime-dependency-refresh-20261127/anr-final-ui/summary.json>) · [语音组件迁移](<E:/项目/Veyra/tests/runtime-dependency-refresh-20261127/asr/upgrade-final/summary.json>)

FFmpeg 编译采用 n9.0.2 和现用 vcpkg 构建配方，保持 PS5 256 slices、D3D12VA 引用池、异步去隔行；保留单独构建的 avfilter 模块。Veyra 用私有 `build-local.py --ffmpeg-9.0.2` 并发 2 编译并对照新旧运行库。两路去隔行各 200 帧通过，H.264 D3D12VA 与 HEVC D3D11VA 的 SDR 软硬解像素对照误差均为 0。应用正常硬解播放 4K60 HEVC PQ，启用 PQ RGB10，字幕和 597 帧 NVENC 导出通过。独立 HDR 像素图的失败来自把 PQ 源提交给只构建 SDR 图的夹具，已用 SDR 像素对照和应用 HDR 入口分别复测。 [构建回执](<E:/项目/Veyra/logs/codex-runtime-dependency-refresh-20261127/build-20261127-103300/receipt.json>) · [FFmpeg 编译记录](<E:/项目/Veyra/logs/runtime-dependency-refresh-20261127/ffmpeg-9.0.2-rebuild.json>) · [HDR 播放](<E:/项目/Veyra/tests/runtime-dependency-refresh-20261127/final-hdr-hevc-ui/engine.log>)

本机测试入口使用独立档案，运行库和模型保留在 Git 外。 [启动测试版](<E:/项目/Veyra/tests/runtime-dependency-refresh-20261127/Start-Veyra-Dependency-Test.cmd>) · [版本清单](<E:/项目/Veyra/reports/runtime-dependency-refresh-20261127/active-runtime-versions.json>)

## 2026-11-27 社区 PR 适配

从本地 main 08d2e28a 开工。对截图中的 20 个 PR 固定上游 head，逐个检查全补丁和当前实现。采用本地新版 PS5/Xbox 键鼠覆盖 #354 功能。接入 #274 的 1080p/1440p 请求和 #376 的自适应超宽预览，并分拆 #384 首页键盘与辅助功能、#331 录制状态和 Unicode 诊断路径。普通预览的三份显示与运动着色器 DXIL 保持字节一致。#382 的独立调度夹具有明显的 RIFE 容量缺口，#316 的旧对照存在读帧尾部上升，继续保留在独立验证范围。 [20 条结果](<E:/项目/Veyra/reports/community-pr-followup-20261127/RESULTS.md>)

使用 tmp/community-pr-followup-20261127/build-local.py 以并发 2 构建程序、Qt Quick、Xbox 协议、PS5 边界、界面契约、字幕和 GPU 测试。正式预览入口实时调整超宽缩放并重启恢复，实画面验证椭圆画框和拖动。Qt Quick 306 项通过、1 项既有跳过，Xbox 160 项通过，九种语言翻译无缺失。4K60 NVENC 固定帧率录制生成 482 帧，0 丢帧。第一次整套 Qt Quick 的蒙版点击被测试窗口截获，关窗后重跑通过。 [最终构建](<E:/项目/Veyra/logs/codex-community-pr-followup-20261127/build-20261127-091734/compile.log>) · [应用验证](<E:/项目/Veyra/logs/codex-community-pr-followup-20261127/app-20261127-091828>) · [CPU 界面验证](<E:/项目/Veyra/logs/codex-community-pr-followup-20261127/cpu-20261127-091213>)

RTX 5070 的两组轮换共 12 轮。GTA 1440p29.97 使用 VFG 2×，四轮基线的 P99 中位 17.038 ms，四轮候选 17.072 ms，超过 50 ms 的间隔从 1 次到 0 次。候选提交 59.66–59.67 FPS，软件统计的单轮最低 1% Low 为 58.16 FPS。120 Hz 输入仍识别 30 FPS 内容。启用超宽模式时四个旋转方向的 GPU 像素位置误差小于 0.00045。Xbox 档位验证使用回环对端，实际主机协商及 Arc XeSS 需要对应硬件。 [回放对照](<E:/项目/Veyra/logs/codex-community-pr-followup-20261127/playback-20261127-090907/summary.json>) · [GTA 复测](<E:/项目/Veyra/logs/codex-community-pr-followup-20261127/playback-repeat-20261127-091521/summary.json>)

## 2026-11-27 鼠标反向响应、死区测试和双摇杆向内推

鼠标新版映射的密集输入改用 6–12 ms 的采样窗口，按鼠标报告周期维持和释放输出。微动和单计数仍覆盖一个游戏帧，长时间停手后再次移动不会混入上一段输入。800 DPI、30 FPS 的报告回放在 125／500／1000 Hz 下，反向到摇杆输出改变方向的四相位均值由 14.0／17.75／18.875 ms 降至 3.0／3.75／3.875 ms，停手回中由 35.0／35.75／36.125 ms 降至 23.0／8.75／8.125 ms。48 组回放保持单计数和慢速跟踪，旧算法 100,000 次对拍无差异。 [输入回放基线](<E:/项目/Veyra/tmp/controller-panel-20261127/mouse-ab/baseline.json>) · [新版回放](<E:/项目/Veyra/tmp/controller-panel-20261127/mouse-ab/candidate.json>)

手动测死区可暂停扫描、微调并按空格保存。自动校准用同一稳定档位内的长间隔亮度对测慢转，区分无有效转动、背景移动和曲线不可靠。指数触及上限、明显提前封顶或与低幅扫描矛盾时保留档案原值。T900 真机以 1440p60 NV12 工作，增强和补帧关闭。PS5 串流手柄给出 5 个有效镜头响应，摇杆发送至画面提交的中位数为 197.9 ms，包含输入传输、游戏和采集呈现路径。此前两次夜景换视角估算分别为 9% 和 28.5%，其中 9% 的指数触及拟合上界。最后一轮真机因窗口被切到后台而退出校准。 [实卡基础播放](<E:/项目/Veyra/logs/codex-controller-panel-20261127/aim-t900/app.log>) · [真机测量及估算](<E:/项目/Veyra/logs/codex-controller-panel-20261127/aim-ps5/app.log>) · [前台复测日志](<E:/项目/Veyra/logs/codex-controller-panel-20261127/aim-ps5-final/app.log>)

T 默认同时向内推两根摇杆，支持步行、驾驶、PS5 和 Xbox，改键在列表和 F2 速查可见。独立测试覆盖两个轴的方向、按住和释放、备用键、实体摇杆优先级及 L3 + R3 共存。旧档案保持四组 33 槽的存储，新增动作保存为独立字段。 [发送与档案夹具](<E:/项目/Veyra/tmp/controller-panel-20261127/inward-sticks>) · [主程序输入回归](<E:/项目/Veyra/logs/codex-controller-panel-20261127/aim-boundaries/remoteplay.log>)

复用 `build/codex-controller-panel-20261127`，并发 2 构建 `veyra_qml_ui`、`veyra_remoteplay_boundary_tests`、`veyra_fg_settings_tests` 和翻译检查。按测试目录布置后 Qt Quick 303 项通过，跳过 1 项可选栅格测试。Xbox 137 项通过，九种翻译无缺失。GPU 回放在补帧关闭时收到亮度样本，恢复 VFG 和原呈现设置的检查通过。测试入口指向本轮构建，校准结果仅写入测试夹具使用的私有档案。GTA 内点火和物理屏幕的鼠标延迟尚未验证。 [构建](<E:/项目/Veyra/logs/codex-controller-panel-20261127/build-20261127-071820/compile.log>) · [界面](<E:/项目/Veyra/logs/codex-controller-panel-20261127/aim-quick/aim-quick.log>) · [GPU 回放](<E:/项目/Veyra/logs/codex-controller-panel-20261127/aim-gpu/assertions.log>)

最终版用 30／60 FPS 和 70／150 ms 模拟回传延迟对照。12 px/s 慢转在夜景底图四组均测得响应，死区估算比真值高 3–4.5 个百分点。普通测试场景的误差最大 1 个百分点。提前封顶、无纹理、静止和切档时短暂移动均被拒绝。 [最终画面夹具](<E:/项目/Veyra/logs/codex-controller-aim-20261127/guarded.log>)

## 2026-11-27 紧凑手柄图和实际键位

参考原版手柄图，把手柄键与实际键鼠映射放在同一个键帽上。图示在 380 px 侧栏中为 296 px，最大 356 px。左右摇杆的按下及四个方向均在图上录键，当前步行或驾驶布局决定显示的映射。通过编辑卡设置备用键，长组合可悬停查看。L3 + R3／LS + RS 留在图示右上，触摸板手势、慢走、菜单摇杆和半油门在列表。

复现 380 × 840 窗口改键后 UI 不再处理事件。键位已经保存，线程栈显示 Flickable 内容高度变化触发宽度调整，重新排列又改变了图和内容的高度。固定留出滚动条位置后，用同一窗口尺寸复测，PS5 与 Xbox 图示的摇杆按下、方向键、备用键和组合键均写入测试档案，并核对了图示即时更新。 [复现线程栈](<E:/项目/Veyra/logs/codex-controller-panel-20261127/compact-ui-marked-ps5-isolated/ui-thread.txt>) · [PS5 100%](<E:/项目/Veyra/logs/codex-controller-panel-20261127/panel-compact-gutter-ps5-default/result.json>) · [Xbox 150%](<E:/项目/Veyra/logs/codex-controller-panel-20261127/panel-compact-gutter-xbox-isolated/result.json>)

复用测试程序，仅同步三个 QML 文件。Qt Quick 通过 302 项，跳过 1 项可选栅格对比，覆盖图上键位、不同平台和宽度、紧凑布局以及滚动条出现前后图宽一致。 [界面回归](<E:/项目/Veyra/logs/codex-controller-panel-20261127/compact-diagram-and-gutter-quick.log>)

## 2026-11-27 手柄图点选和侧栏拖动复修

旧图示的左右标签各占一段宽度，L3 + R3 只在列表。新版手柄图使用内容全宽，实体按键直接开始录入主键，备用键显示在同页的编辑卡。L3 + R3／LS + RS 在图示右上角，步行和驾驶各自保存。手柄壳用普通图像节点绘制，软件模式的未绑定键帽用矩形边框。键位、档案与 F2 速查改用 Veyra 的细滚动条，避免 Windows 默认白条盖住按钮。

原生对照在 125% 缩放捕获到旧版原尺寸的界面短暂被新窗口边缘裁掉。侧栏改为不透明，移除整页平移动画，合并窗口位置和尺寸更新。保持拖边松手时才更新视频尺寸。 [原版实测](<E:/项目/Veyra/logs/codex-controller-panel-20261127/ui-drag-clip-before-125b/result.json>) · [新版实测](<E:/项目/Veyra/logs/codex-controller-panel-20261127/ui-drag-native-fixed-125/result.json>)

Qt Quick 软件绘制 301 项通过、1 项可选栅格对比跳过，九种翻译及占位符无缺项。Windows 播放窗口在 PS5 100% 和 Xbox 150% 下各点录四次，两次均核对了步行主键与驾驶备用键的实际档案写入。把面板从 380 拖到 500，每次只调整一次视频交换链，测试视频持续播放。借用现有构建对象和同一试用入口，新测试程序在同一构建目录。 [PS5](<E:/项目/Veyra/logs/codex-controller-panel-20261127/panel-final-ps5-100/result.json>) · [Xbox](<E:/项目/Veyra/logs/codex-controller-panel-20261127/panel-final-xbox-150/result.json>) · [全量测试](<E:/项目/Veyra/logs/codex-controller-panel-20261127/final-input-and-scroll-qml.log>) · [构建](<E:/项目/Veyra/logs/codex-controller-panel-20261127/panel-interaction-build/compile.log>)

## 2026-11-27 手柄控制侧边面板

从本地 main `08d2e28a` 建立 `codex/controller-panel-20261127`。采集卡、PS5、Xbox 共用连接、方式、键位和手感页。首次选择键鼠会显示默认键位说明及档案选择。右侧工具窗口在宽窗让出视频区域，在窄窗以覆盖模式显示。F2 的编辑入口恢复正在查看的步行或驾驶布局。原 Windows 输入模块区分视频、录键与预览的窗口，档案继续使用原 JSON 格式。 [操作说明](CONTROLLER_PANEL.md)

- 并发 2 运行 `py -3.11 -B -X utf8 E:/项目/Veyra/tmp/controller-panel-20261127/build-local.py E:/项目/Veyra/worktrees/controller-panel-20261127 veyra_qml_ui veyra_qml_quick_tests veyra_remoteplay_boundary_tests veyra_xbox_tests veyra_moonlight_protocol_tests veyra_ui_i18n_tests`。构建通过，后续 QML 调整同步到同一个构建目录。PS5 输入与重连边界通过，Xbox 137 项和 Moonlight 135 项通过。九种翻译均无缺失或占位符错误。 [构建日志](<E:/项目/Veyra/logs/codex-controller-panel-20261127/build-20261127-041202/compile.log>)
- 程序目录内运行 `veyra_qml_quick_tests.exe -platform offscreen -input ./qml-tests`，297 项通过，1 项可选栅格对比跳过。原生 Windows 测试中的两例美颜按钮坐标测试在 `08d2e28a` 同样失败，使用离屏后通过。PS5 配对、登录 PIN 和 Xbox 登录、选主机通过测试夹具验证。实体主机未联机。 [全量界面日志](<E:/项目/Veyra/logs/codex-controller-panel-20261127/final-staged-quick-tests.log>) · [基线对照](<E:/项目/Veyra/logs/codex-controller-panel-20261127/baseline-native-beauty.log>)
- 播放同一视频，展开及收回各调一次交换链，视频继续播放。Windows 录键和面板点击保护共通过 12 项。旧档案的 2449 DPI、横向灵敏度、未识别字段及新键位重启后保留。两种主题均检查了 100% 和 150% 缩放。试用入口使用单独的配置和现有程序依赖。 [原生录键与画面](<E:/项目/Veyra/logs/codex-controller-panel-20261127/shipped-keyboard-mouse/result.json>) · [重启](<E:/项目/Veyra/logs/codex-controller-panel-20261127/shipped-profile-reload/result.json>) · [试用入口](<E:/项目/Veyra/tests/codex-controller-panel-20261127/Open controller panel test.cmd>)

## 2026-11-26 实际回放与后续性能对照

- 用原始 1440p H.264 码流循环构造同一段 GTA 实录对照。29.97 FPS 输入加 VFG 2×，旧版 P99 17.011–17.038 ms、提交 1% Low 58.69–58.78 FPS，候选 P99 17.023–17.025 ms、提交 1% Low 58.74 FPS。120 Hz 无损夹具中约 26.6 ms 的长尾可与一次 10.47 ms 软件解码阻塞对齐。用户确认本轮用视频，实体主机未开。 [逐帧对照](<E:/项目/Veyra/logs/codex-github-fixes-20261126/replay>)
- `96e9ae74` 把截图的 10-bit PQ 解码改为 1,024 项查表，保留原有双精度颜色矩阵和无损 JXR 校验。4K A–B–B–A 保存从 1,229–1,243 ms 降为 698–723 ms。四份文件逐字节相同，PNG 和 JXR 图像回归通过。 [保存计时](<E:/项目/Veyra/logs/codex-github-fixes-20261126/hdr-pq-bench/result.json>) · [整合图像测试](<E:/项目/Veyra/logs/codex-github-fixes-20261126/split-checks-20261126-230934/image.log>)
- #364 拆开原生、线性和高质量三次缩放的 shader 选择。4K PQ 三次缩放 P95 两轮均降至 0.67–0.68 ms，正反序各 12 组像素逐字节一致。相同原版 DXIL 的线性模式仍测到 P95 尾部升高，候选保留隔离。#316 1084 行补边恢复底边亮度及色度，Read P95 中位增加约 0.071 ms。1082 行单拷贝色度仍错，保留两份证据。#331 的 x64 传输边界修正通过 73 项和私有 4K60 DirectShow 测试，另行保留安装验证分支。 [GPU 分项报告](<E:/项目/Veyra/reports/codex-github-review-20261126/GPU-IMPLEMENTATION.md>)
- #339 CFR 在 4K NVENC 上通过 30 和 60 FPS 时间戳网格和回放缓冲单测。4K60 录 30 时 VFR、CFR 均写出 363 帧，CFR 须额外转换 364 张随后丢弃的帧。候选留在 `1aa89472`。 [录制 A/B](<E:/项目/Veyra/logs/codex-github-fixes-20261126/cfr>)
- 测试误写了虚拟摄像机当前用户的两个 DLL 路径。按用户确认恢复到现有 Program Files 组件。后续实测前后核对了 32/64 位 HKCU 和 HKLM 的值及时间戳。 [恢复记录](<E:/项目/Veyra/reports/codex-github-fixes-20261126/CAMERA-REGISTRY-SYSTEM-COMPONENTS.json>)
- 本地 main 的产品提交 `3b3d3d31` 完成最终 Windows Release 构建，6 个目标用时 129.9 秒。实时翻译回归和 29 项更新回归通过，使用真实 Qt 窗口播放用户实录并提交 269 帧。 [最终构建](<E:/项目/Veyra/logs/codex-github-fixes-20261126/build-20261126-232239/receipt.json>) · [实际播放器测试](<E:/项目/Veyra/logs/codex-github-fixes-20261126/main-final-20261126-232543/result.json>)

## 2026-11-26 GitHub 串流、截图、AMD 和音频修复

- 在首批提交 `5d6f900d` 上接入 #287 Xbox 原生按键修正、#308 MPEG-TS 回零、#307 HTTP 内嵌字幕及 #372 采样率表。串流和音频回归共 16 项通过。MPEG-TS 文件与 HTTP 的前后两轮逐帧 PTS、亮度哈希一致。真实播放器的两个 Matroska 都显示两条字幕，扩展名为 .mkv 的 MP4 跳过扫描。三次本机 HTTP 播放合计提交 512 帧，均无缓冲停顿或重连。 [串流和音频证据](<E:/项目/Veyra/reports/codex-github-fixes-20261126/STREAM-FOLLOWUP.md>)
- #332 在自动配置时优先匹配同一 Elgato 设备实例的 DirectShow 音源，保留明确指定的端点和关闭音频选项。9 种设备身份组合通过，监听关时录制与回放 PCM 峰值均为 0.25，时间戳连续。已保存为手动关闭的旧配置可在采集页重新选自动。实体 Elgato 仍需复测。
- #313 只对要截图的原帧记录一次读回，使用同帧的 GPU 栅栏，PNG/JXR 编码移到单个后台任务。4K30 SDR 加 VFG 的截图最长呈现间隔从 285–299 ms 降至 18.5–18.6 ms。4K60 PQ 加 VFG 从 1,335–1,499 ms 降至 10.1–10.2 ms。4K60 PQ 的两秒即时回放由 73–94 帧恢复至 240–241 帧，两轮丢帧计数从 49–58 降为 0。保存耗时仍随图像和磁盘变化。 [SDR/PQ 加 VFG](<E:/项目/Veyra/logs/codex-github-fixes-20261126/screenshot/ab-vfg-results.json>) · [SDR 原画](<E:/项目/Veyra/logs/codex-github-fixes-20261126/screenshot/ab-results.json>)
- #379 释放 AMD FSR 图上下文时保留已加载的共享模块，RX 7000 异步建立 NR 时保持原画并支持取消。AMD Radeon 核显的八轮 SR/FG 开关、窗口大小变化、关闭和重开均通过，共 304 张有效生成帧，D3D12 调试错误为 0。RX 7000 异步冷启动用长耗时夹具验证 67 项，实际 RDNA3 的推理和缓存仍需同硬件验证。 [FSR 实测](<E:/项目/Veyra/tests/github-amd-recovery-20261126/fsr-amd-delta.log>) · [长耗时夹具](<E:/项目/Veyra/tests/github-amd-recovery-20261126/rdna3-contract.log>)
- #314 每个文件会话只解析一次 HDR 旁文件的身份。#312 在专业模式打开现有播放列表，快捷键可重绑，阻止与全屏锁定争抢。原生 Windows 播放列表 45 项通过，Qt Quick 总集 270 项通过、1 项既有可选项跳过。 [原生窗口](<E:/项目/Veyra/logs/codex-github-fixes-20261126/playlist/20261126-224420-native-console.log>) · [整体验收](<E:/项目/Veyra/reports/codex-github-fixes-20261126/RESULTS.md>)

## 2026-11-26 GitHub 首批构建、自动去重和采集色度修复

按 [PR 审查方案](<E:/项目/Veyra/reports/codex-github-review-20261126/REVIEW.md>)，从本地 2.2.2 主线 `9d7e1e44` 验证 #305、#334、#371、#306、#309、#304、#346、#349 与 #310。预设应用保留显式关闭的补帧节点，也保留旧预设缺节点和选项缺省时的行为。

窗口播放器完整编译通过，日志 `logs/codex-github-fixes-20261126/build-20261126-215903`。时序单测 555 项、预设 673 项、二次编码设置 23 项通过。独立 G-SYNC Controller 测试退出 0。无 CUDA 头文件的 MSVC 编译在原 stub 明确报 `comparePrevious`，修复后通过。111 个着色器和本次构建一致。

使用用户视频制作 120Hz、30fps 内容的无损回放，用同一 GPU、源和设置逐帧采集 Present。传输帧模式基线 119.90–119.91 FPS、P99 9.341–9.387 ms，候选 119.91–119.92 FPS、P99 9.373–9.389 ms，差值在重复试验波动内。自动去重恢复为约每秒 30 张真实帧，VFG 2X 提交约 60.67 FPS，仍需独立检查 VFG 时限长尾。

测试复现原 v210 打包色度最大误差 68，跨组插值调通后六种采集格式均为 0。4K v210 色彩转换实跑按基线、候选、候选、基线四轮，每轮 160 个 GPU 计时。基线中位数 0.247–0.249 ms、P95 0.377–0.460 ms，候选中位数 0.241 ms、P95 0.248–0.249 ms。完整证据 [回执](<E:/项目/Veyra/reports/codex-github-fixes-20261126/RESULTS.md>)。

## 2026-11-26 实时翻译 ASR 模型安装（#369、#341）

- Windows 旧版 bsdtar 可能把命令行里的非 ANSI 路径转成其他字符。本地源码调用系统 tar 时改用宽字符工作目录及相对归档、输出路径，继续按固定成员提取；归档字节数、SHA-256、落盘提交与成员校验依序完成。区分大小、摘要、工具启动、解压和成员失败；日志记录资产、退出值及有界 stderr，解压可取消且最多等待 10 分钟。无法回退置换时保留旧目录备份。 [上游 bsdtar 报告](https://github.com/libarchive/libarchive/issues/2092)
- 「实时翻译 → Veyra 音频 → 手动安装」从当前数据目录与选中的模型清单生成实际位置，可打开目录。Whisper 模型放在 live-asr/models/whisper-large-v3-turbo-int8 下；共享运行库目录 runtime-2.0.2 仅放列出的三件 DLL，共用 VAD 放在 live-asr 根。放好后点击「下载模型」检查，已有完整文件可就地采用。
- 用 E:/项目/Veyra/tmp/github-asr-20261126/probe/run.py 在 Qt 6.8.3/MSVC 上编译产品组件和独立夹具，复用先前核验的上游 6,071,299 字节运行库包。环回 HTTP 与 Windows 11 本机 bsdtar 3.8.9 共通过 12 项，覆盖含中英文与特殊字符的路径、严格成员校验、镜像回退、失败保留、截断、取消和重试。Qt Quick 窄窗专项通过，九语缺译和占位符差异均为零。未取得报告者的 Windows 10/bsdtar 3.5.2 环境，本轮未下载大模型或运行 ASR DLL。 [下载夹具](<E:/项目/Veyra/logs/github-asr-20261126/asset-probe-run.log>) · [Qt Quick](<E:/项目/Veyra/logs/github-asr-20261126/qml-asr-result.log>)

## 2026-11-26 主机键鼠映射第一批试用

从本地 main `9d7e1e44` 建立 `codex/keymap-feel-xbox-20261126`。PS5 画面提示限时五秒，增加 F2 速查、按实际键位显示切换操作、释放键与速查键冲突检查、动作备注。旧档案保留手感与键位，速查遇到已占用的 F2 选未绑定的备用功能键。

本轮构建命令为 `py -3.11 -B -X utf8 scripts/acceptance/build-recording-handoff.py --task codex-keymap-feel-xbox-20261126 --root "E:/项目/Veyra/worktrees/keymap-feel-xbox-20261126" --jobs 2 --timeout 880 veyra_qml_ui veyra_qml_quick_tests veyra_ui_i18n_tests`。MSVC 链接和 pkg-config 对 E 盘 Unicode 参数出现编码问题，采用现有 `C:/veyra-deps` 兼容连接后通过。产物为 `E:/项目/Veyra/build/codex-keymap-feel-xbox-20261126`，私有试用为 `E:/项目/Veyra/tests/codex-keymap-feel-xbox-20261126`，日志为 `E:/项目/Veyra/logs/codex-keymap-feel-xbox-20261126`。同步 111 个着色器并复核一致。

QML 提示、速查、窄窗与 4K 几何及编辑器验证通过。九种语言缺译与占位符错误均为零。Moonlight 135 项及 PS5 输入边界通过。用户确认切换前台后，真实 2560×1440 全屏验证 F2 开关速查时 W 仍生效，F1 释放锁定，提示超时后视频窗口恢复矩形。记录与中英截图见 `E:/项目/Veyra/reports/codex-keymap-feel-xbox-20261126/FIRST-BATCH.md`。

第二批将键鼠捕获与状态采样移出 Qt 线程。旧档案维持旧曲线和转向设置，新建和重置瞄准按 800 DPI 和游戏曲线补偿初始化。回放 100,000 次采样与旧算法逐样本一致。30 FPS 的模拟跟枪波动由 0.408 降至 0.029，满杆占比由 61.1% 降至 0%。PS5 发包采样夹具在无界面心跳的 10.2 秒内测了 1,000 个按键边沿，按键 P50/P95/最大值为 2/2.5/2.5 ms。输入、转向与混合验证使用软件夹具。

同目录构建 `build-20261126-200610` 通过，PS5 边界复测记录在 `stage2-input-boundary.log`。旧测试对切换布局后清空 W 的期望随行为更新。Qt Quick、Moonlight 和翻译的第二批日志在 `stage2-*.log`，鼠标回放数据见 `mouse-replay.json`。

第三批在映射内提供手动死区、自动校准、甩枪补偿和低延迟开关。自动校准及延迟诊断启用时才在呈现命令中生成 256×144 亮度图，使用三槽异步读回，CPU 工作线程估算画面位移。临时补帧、低队列、同步设置使用播放设置事务，不写用户首选项。构建 `build-20261126-201954` 通过并生成 `ConsoleAimLuma.dxil`。合成曲线还原 18% 死区、2.0 响应曲线，100 个速度点误差在浮点舍入范围，2.3 px 水平位移测得 2.112 px，重复图像丢弃，手动确认和取消回中通过。见 `stage3-input-boundary.log`、`stage3-quick-*.log` 和 `stage3-i18n.log`。曲线模型和测时夹具不代替实体游戏校准。

第四批把完整 Xbox 串流和采集卡的 Xbox 手柄控制接到同一发送线程。手柄控制请求 720p 保活档，收到的音视频立即丢弃并以抵达时间回报保活画面，采集卡负责实际音画。账号和主机选择复用 Xbox 页，后台转发为单独设置。采集卡与完整 Xbox 串流切换时，连接线程等待手柄会话关闭。Xbox 使用自己的按键图示，支持通用档案和 Xbox 专用档案。原生键鼠是默认关闭的实验选项。

`veyra_xbox_tests` 以脚本 HTTPS 和本机 WebRTC 对端验证设备档、原生键鼠、保活反馈和并发关闭。104 项通过。无账号夹具验证了手柄会话失败显示、替换后停止和目标释放。Qt Quick 全量 279 项通过、1 项跳过，Moonlight 135 项通过，3527 条词条的九语缺译和占位符错误都是零。日志为 `stage4-*.log`。私有 Xbox 界面夹具新建 800 DPI 档案后，复核 PS5 旧档的按键和灵敏度字段相同。

用 `veyra_fg_settings_tests.exe console-probe-60.mp4 <输出目录> console-scope` 运行 960×540、60 FPS 视频，亮度采样取得 5 个运动样本。真实 VFG 2× 正常生成，进入低延迟时暂停，释放后恢复原 VSync 和 VFG 2×，补帧开关两阶段均应用并正常退出。日志为 `console-gpu/assertions.log` 和 `console-gpu/engine.log`。尚需实机验证 PS5 和 Xbox 手感、Xbox 保活分辨率及长连、HDMI 音画、实体手柄分配和原生键鼠响应。

## 2026-11-26 2.2.2 主线整合

盘点 52 个工作树和 84 个本地与远端引用。Antigravity 的 `72cc0161` 已直接提交到本地 main。同步当前发布仓库的远端 `c4c4be1f`。Claude 光流 `7bacdb02`、回放与麦克风 `6061d901`、低延迟 `d4be12d2` 及后续缩放、国际化和虚拟摄像机均已进入主线。准星单独分支和 HUD 单独分支的产品改动已经由 PS5 稳定分支携带，采集音频旧 PR 的等价修复为 `51591bc8`。保留 11 个有本地改动的工作树、原分支和暂停的实验。分支清单为 `E:/项目/Veyra/reports/codex-main-integration-20261126/branch-inventory.json`。

从 `72cc0161` 建隔离整合分支。合入 `ff2e3161`、用户已测试的 2.2.2 双键位差异、采集重连 `225bc8df` 和软件内更新 `fa75f7b4`。字幕颜色保留新版色板与 RGB 调节。启动器沿用 Antigravity 的诊断和现有更新的共享进程锁。补齐九语词库并明确标注五处启动前双语诊断。最终送显代码没有恢复已撤回的「跟手优先」实验。

`tmp/codex-main-integration-20261126/build-local.py` 完整编译主程序及相关测试，首轮用时 384.4 秒，日志 `logs/codex-main-integration-20261126/build-20261126-005451`。Qt Quick 271 项、Moonlight 135 项通过。实例恢复、更新验证、PS5 输入、采集启动与格式能力通过。模拟采集驱动阻塞、退出、释放和无视频四组通过。NR 与 VFG 2× 回放提交 300 张原帧、300 张生成帧，fgInvalid 为 0。VFG 字幕保护夹具检查 64 张原帧和 8 张生成帧，D3D12 调试错误为 0。同步并校验 111 个着色器，实启打开 PS5 键鼠和实时翻译面板。独立启动夹具首轮更正版本记录的两个 LF 后复测通过。

私有签名夹具验证准备更新、从 2.2.1 重启到 2.2.2、保留显式 data-dir，以及新版主程序缺失时回退 2.2.1。首次核对补齐新版的进程专用备用日志，最终结果在 `logs/codex-main-integration-20261126/acceptance/restart-final`。测试密钥与回环端口从构建配置撤除后重新编译通过。所有测试日志见同任务 `acceptance`，运行目录在同任务 `tests/app`。现场 PS5、Elgato 实卡及公开发布流程仍待各自验收。

## 2026-11-24 软件内更新进度与立即重启

- 从 `main` 的 `bc59d457` 建立 `codex/in-app-update-restart-20261124`。关于页点击「立即更新」后打开进度弹窗，下载按实际字节显示。下载通过校验后在后台完成复验、解压、文件检查和私有配置启动验证，界面按实际阶段推进。点「稍后」保留已准备的版本，导出完成后可点「立即重启」。
- 重启继续使用现有启动器的退出码和安装锁。在锁内切换活动版本记录，重启进程等锁释放后打开原启动入口。启动器可回退，显式 `--data-dir` 会带到重启后的进程。
- 正式配置 `2.2.1` 使用 `build-recording-handoff.py --task codex-in-app-update-restart-20261124 --label 2.2.1 --jobs 2` 构建 `veyra_qml_ui` 和 `veyra_update_checker_tests`，104.7 秒通过。Qt Quick 261 通过、0 失败，1 项既有可选截图对比跳过。更新测试 29 通过，九语词库缺失与占位符异常均为零。首轮 UI 夹具修正了 staged QML 路径和信号名冲突。 [Qt Quick](<E:/项目/Veyra/logs/codex-in-app-update-restart-20261124/qml-quick-full.log>) · [更新测试](<E:/项目/Veyra/logs/codex-in-app-update-restart-20261124/update-checker-production-tests.log>)
- 用私有签名的 2.2.1→2.2.2 回环 ZIP 跑完整下载、准备和自动重启。NVIDIA 用正式 2.2.1 根启动器，旧窗口关闭至新版提示更新完成约 2.3 秒，并通过缺失主程序的自动回退。AMD 用正式 2.2.0 根启动器，验证镜像失败转直连、普通退出后仍从旧版打开、恢复待重启版本以及自定义配置和 LUT 保留。补测无效签名、损坏 ZIP 和探针启动失败均保留活动版。首轮夹具修正换行断言及重启进程可能使用的 PID 后缀日志匹配。 [NVIDIA](<E:/项目/Veyra/logs/codex-in-app-update-restart-20261124/restart-NVIDIA-verified.log>) · [AMD](<E:/项目/Veyra/logs/codex-in-app-update-restart-20261124/restart-AMD-deferred-verified.log>)
- 源码、构建、测试、日志和临时夹具分别位于 E 盘的同名 `worktrees`、`build`、`tests`、`logs`、`tmp` 子目录。验证使用私有配置和本机回环源。递归清理命令被工具策略拦截，解压夹具保留在任务目录。

## 2026-11-24 PS5 鼠标瞄准和快速转身

- 复核用户测试配置为横纵 6×、曲线 2.5、死区补偿 0。旧版以 32,000 counts/s 为速度基准，并将整段轴输出做 2.5 次幂。1,000 counts/s 实际只推 1.52% 右杆。以 XY-CtoPS5 的分速增益为参考，在现有报告时间采样上加入慢移和快转两个区域。瞄准曲线只调整前 30% 偏转，快段回到线性。输入过滤阈值和输出死区补偿分别可调。
- 新增快速转身倍率、输入死区和仅重置鼠标手感入口。版本 1 旧配置仍可读取，已有键位和用户显式参数沿用。新配置或手感重置采用 1× 横纵、3.6× 快转倍率、15% 死区补偿和 0% 输入过滤。重置保留已选的控制方式和鼠标控右杆开关。 [参考实现及许可证](<../THIRD_PARTY_NOTICES.md>)
- 从 Git 取旧版 MouseStick 与新版并行回放 6 档恒速相对输入。原测配置在 125 / 1,000 counts/s 的轴输出从 0.01% / 1.52% 变为 10.15% / 100%。新默认在 125 / 1,000 / 1,500 counts/s 分别为 17.12% / 71.15% / 100%。XY-CtoPS5 GTA6 预设对照为按源码计算的恒速目标。PS5 实际游戏转向未测。 [回放数值](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/turn-response-ab.csv>)
- 复用同名构建及单一测试目录，用 `build-recording-handoff.py --task codex-ps5-keyboard-mouse-20261124 --label 2.2.1-ps5-input-test --jobs 2` 构建播放器及相关测试共 5 个目标。PS5 边界回归在 1,000 counts/s 下对比 125 和 1,000 Hz，共 243 次采样，未饱和且一致。另测快转倍率、输入死区边界、对角限幅和 27 组曲线单调性。Qt Quick 262 项、Moonlight 协议 135 项通过，9 种语言无缺译和占位符错误。保留旧测试入口，新构建和运行目录 SHA-256 一致。 [构建](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/build-20261124-190507/receipt.json>) · [PS5 边界](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/turn-boundary.txt>) · [界面回归](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/turn-quick.txt>)
- Windows 英文窗口实拖快转倍率和输入死区至 5.4× / 3.5%。重启至中文窗口读回，再点击手感重置，原 Ctrl+J 和关闭鼠标控右杆的状态均保留。验证用 `tmp/codex-ps5-keyboard-mouse-20261124/turn-native-en-profile` 夹具，原测试配置哈希保持一致。 [原测试入口](<E:/项目/Veyra/tests/codex-ps5-keyboard-mouse-20261124/Open PS5 keyboard test.cmd>)

## 2026-11-24 PS5 改键弹窗与鼠标顿挫

- 在现有键鼠试用分支复现点叉键时弹窗关闭。遮罩改为只接收面板外的点击，手柄按键使用与现有按钮一致的按下和释放判定。用新版 Windows 窗口实点叉键和「改键」，录入 Ctrl+J、鼠标右键，验证 Esc 取消录键、输入预览进入与退出、面板外点击关闭。重启后在实际界面读到两个绑定。测试使用任务私有配置。
- 鼠标以相对运动报告时间估算右摇杆速度，由 PS5 串流和仅手柄控制的现有发送端采样。采样跨过正常报告间隔并渐回中。保留用户原有灵敏度、死区、曲线和绑定。失焦立即释放手柄，界面心跳超过 100 ms 时同样回到中立输入。实体手柄与 Moonlight 走原来的输入方式。
- 在同一恒速 125 Hz 输入、7/11 ms 界面心跳以及 40 ms 心跳暂停的模拟中，243 次提交侧采样的横轴范围从 7826–13649 收敛为恒定 9881。实际 PS5 队列测试中，125 Hz 与 1000 Hz 的 243 次采样全部一致。覆盖松手回中、再移动、键盘覆盖右摇杆、失焦和批次合并。PS5 真机游戏手感未测。 [旧新对比](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/followup-mouse-ab.txt>) · [PS5 边界](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/followup-boundary.txt>)
- 复用原来的构建目录和测试程序，使用 `build-recording-handoff.py --task codex-ps5-keyboard-mouse-20261124 --label 2.2.1-ps5-input-test --jobs 2` 构建 5 个目标，耗时 87.7 秒。Qt Quick 262 项通过，Moonlight 协议 135 项通过，9 种语言无缺译和占位符错误。已核对测试启动器的原映射配置 SHA-256 不变。测试配置及比较夹具在同名 E 盘 tmp 目录。 [构建](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/build-20261124-092754/receipt.json>) · [界面回归](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/followup-quick.txt>) · [启动测试](<E:/项目/Veyra/tests/codex-ps5-keyboard-mouse-20261124/Open PS5 keyboard test.cmd>)

## 2026-11-24 PS5 键鼠映射试用版

- 从本地 main bc59d457 开 codex/ps5-keyboard-mouse-20261124。在 PS5 串流和采集卡的 PS5 手柄控制页接入可点击的 DualSense 手柄图。26 个位置可绑定键盘、修饰键组合、鼠标键及滚轮。支持自动保存、恢复默认和离线输入预览，默认仍用实体手柄。触摸板提供按下动作。
- 用现有 PS5 手柄状态队列发送数字和摇杆输入。实体手柄和键鼠由用户切换，画面点击开始锁定，Esc 或失焦释放。键鼠和 Moonlight 共用 Windows Raw Input 入口，保留 Moonlight 原有协议和快捷键。鼠标映射到右摇杆，支持横纵增益、死区补偿、曲线、平滑和纵向反转。 [Steam Input](https://partner.steamgames.com/doc/features/steam_controller/input_source_modes?language=english) · [reWASD](https://www.help.rewasd.com/basic-functions/advanced-mouse-settings.html) · [Better xCloud](https://better-xcloud.github.io/mouse-and-keyboard/)
- 用 build-recording-handoff.py --task codex-ps5-keyboard-mouse-20261124 --label 2.2.1-ps5-input-test --jobs 2 构建播放器、Qt Quick、PS5 边界、Moonlight 协议和 i18n 测试。第一次配置遇到 pkg-config 的中文依赖路径，重试时链接器响应文件也遇到路径编码问题。使用现有 C:/veyra-deps 兼容入口给相关依赖传入 ASCII 路径后构建通过，耗时 151.8 秒。保留 E 盘依赖实体及现有入口。 [构建回执](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/build-20261124-053437/receipt.json>)
- Qt Quick 的 453 px 夹具重现了手柄图超出弹窗宽度，解除弹窗预设最小宽后修复。全量 261 项通过，1 项已有的独立栅格截图对照未运行。PS5 离线边界回归覆盖快按快放、组合键松手、焦点释放和鼠标批次差异，Moonlight 协议 135 项通过，9 种语言缺译和占位符错误均为 0。 [Qt Quick](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/quick-all.txt>) · [PS5 边界](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/remoteplay-boundary.log>) · [Moonlight](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/moonlight-protocol.txt>)
- 单一测试运行目录派生自已校验的 2.2.1 NVIDIA 便携运行时，程序、QML、着色器与翻译来自本轮。构建和验证使用任务自己的临时目录及配置。实际程序打开编辑器并截图。为避开正式版占用的桌面，保存和重启测试使用实际 Qt Bridge 与 SDK 中匹配版本的 offscreen 插件。确认清除映射、启用键鼠、横向 2.4 倍和反转完成保存，重启读回参数，并读出夹具写入的 Ctrl+J 键位。系统前台物理录键和 PS5 真机手感未测。本轮仅在试用分支提交。 [保存](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/persistence-save.log>) · [重启](<E:/项目/Veyra/logs/codex-ps5-keyboard-mouse-20261124/persistence-restore.log>) · [界面](<E:/项目/Veyra/reports/codex-ps5-keyboard-mouse-20261124/PS5-mapping-zh-CN-1120x760.png>) · [启动](<E:/项目/Veyra/tests/codex-ps5-keyboard-mouse-20261124/Open PS5 keyboard test.cmd>)
## 2026-11-24 准星重影与框内补帧保护

- 以本地 main bc59d457 为基线。列表和节点的「准心/HUD 保护」选择「框内 · 手绘区域」后就地显示绘图、红框、移动与羽化。全效果剔除从画质页和新增节点菜单撤下，加载旧链时把几何移到补帧节点，重接旧节点的前后连线。NR 局部保护仍使用独立数据。矩形和椭圆沿用既有预设字段。
- 首帧对亮圆点做空间识别，生成前清理两个原帧里的主体和抗锯齿边缘。短时间内允许稳定圆点经过亮背景，两条轴向轮廓仍需匹配。1440p 自动中心的笔画搜索半径从 40 增至 45 像素，圆点探针从 4 增至 5 像素。强光时用小圆形边缘混合稳定圆点，手选区域用同一套识别与合成，回贴沿已确认的笔画。绘图区域的背景继续补帧，真实帧和画质增强保持其原链路。
- 本机 VFG 使用用户 2560×1440、160 张源帧的原录屏，对照与 2.2.1 正式包一致的 5 个准星着色器。2× 中、高档各 159 个有效生成帧，按圆点模板筛查额外准星分别从 1、2 张降到 0、0。首张输入清理 32 个核心像素，160 张输入都有已清理的准星核心。高档 4× 验证 477 个有效生成帧。中心背景环带的大面积锁帧为 0。去除准星的诊断对照 160 张均无错误确认。 [圆点对照](<E:/项目/Veyra/reports/codex-reticle-fg-20261124/current-reticle-template-comparison.png>) · [逐帧模板](<E:/项目/Veyra/reports/codex-reticle-fg-20261124/current-reticle-template-screening.json>) · [背景](<E:/项目/Veyra/reports/codex-reticle-fg-20261124/current-background-metrics.json>)
- 在同一动态背景上加入偏心折线准星。初轮手绘窗口已保住主体，亮背景上仍有淡边复制，随后把已识别的变化笔画和窄羽化边也从补帧输入清掉。过滤到框外的大明显色组件由 13/159 张降至 0/159 张，其中两个及以上组件由 10 张降至 0。最差一帧的主体着色保留率从 0% 到 84.7%，统计排除起始 4 张。VFG、DLSS 的快速十字线各 119 张主体均完整，极端合成运动仍有少数残留像素。 [异形对照](<E:/项目/Veyra/reports/codex-reticle-fg-20261124/manual-chevron-comparison.png>) · [形状检测](<E:/项目/Veyra/reports/codex-reticle-fg-20261124/shape-coverage.json>) · [偏移标记](<E:/项目/Veyra/reports/codex-reticle-fg-20261124/manual-artifacts.json>)
- 构建使用 build-recording-handoff.py --task codex-reticle-fg-20261124 --label 2.2.1-reticle-test --jobs 2。首次构建 425.3 秒，最终增量 15.6 秒，单一试用目录核对全部 108 个着色器。效果链、预设库和翻译检查通过，九语缺译与占位符错误为 0。Qt Quick 在补齐测试目录后 257 通过，0 失败，0 跳过。首次离屏窗口 16×16，达不到绘图最小像素阈值。改用 Windows 原生窗口复测，矩形、椭圆、拖动、补帧页原位、切换自动和重启恢复通过。实播和 2× 两档实际导出均走 VFG，各导出解码 320 张。 [构建](<E:/项目/Veyra/logs/codex-reticle-fg-20261124/build-20261124-090518/receipt.json>) · [Qt Quick](<E:/项目/Veyra/logs/codex-reticle-fg-20261124/qml-all.txt>) · [原生编辑](<E:/项目/Veyra/logs/codex-reticle-fg-20261124/native-ui-draw-engine.log>) · [重启](<E:/项目/Veyra/logs/codex-reticle-fg-20261124/native-ui-restore-engine.log>) · [导出](<E:/项目/Veyra/reports/codex-reticle-fg-20261124/export-verified.json>)
- 使用本机显卡、SDR 文件与测试夹具，现场采集和其他游戏布局待核验。已回收本轮生成的 33 个 RGBA 对照中间文件，合计 5.21 GiB 文件数据，保留录屏原件、测试程序、日志和对照图。 [启动试用版](<E:/项目/Veyra/tests/codex-reticle-fg-20261124/Open reticle test.cmd>) · [清理回执](<E:/项目/Veyra/reports/codex-reticle-fg-20261124/scratch-cleanup.json>)

## 2026-11-23 2.2.1 正式发布

- 应用和对应源码标签指向 `b9cc86aa`。正式包继续使用 `b111dec5` 已验收的产品构建。包与版本标签之间只有文档差异。核对从旧 GitHub main 新增的 2,216 个可达对象，未发现新增的运行库、模型、私有媒体或配置文件。
- 发布页收齐 2.2.0 以来的中英文更新、硬件与测试条件、17 项社区 PR，并感谢大理喜鹊（[SAOG0721/Magpie](https://github.com/SAOG0721/Magpie)）提供部分优化与性能分析。README 更新版本摘要和下载链接。双二维码、作者主页及零起点教程已核对。
- 正式发行资产写入 `E:/项目/Veyra/releases/codex-release-2.2.1-20261123-publish`。依据验收包逐文件重打安装器和便携包，保留产品二进制和依赖。每个 GPU 包核对 108 个着色器。Windows 安装器 Authenticode 状态为 `NotSigned`，两个 ZIP 的 Ed25519 更新清单重新签名并验签。两套便携包解压实播，AMD 安装、播放和卸载通过。
- 用公开 2.2.0 更新器应用正式签名的 NVIDIA 2.2.1 ZIP。安装后从旧启动入口实测打开 2.2.1，测试预设、偏好和 LUT 保持原哈希。旧程序目录保留，活动目录逐文件匹配新包。试验预设辅助程序第一次用了错误的 MSVC CRT，改成与项目一致的 `/MT` 后通过。
- `git push --atomic` 推送 main 与两个标签。用 `gh release create --draft` 和 `gh release upload` 暂存资产，比对正文及 GitHub 的每个 SHA-256 后，先公开源码页，再公开主发行并设为 Latest。主发行 6 项、对应源码 5 项全部验证公开下载，二维码与 README 也通过公开读取核对。临时安装/解压副本已回收。 [GitHub Release](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.1) · [对应源码](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.1-sources) · [远端核验](<E:/项目/Veyra/reports/codex-release-2.2.1-20261123-publish/GITHUB-PUBLIC-VERIFICATION.json>)

## 2026-11-23 2.2.1 录制与 GPU 性能修复重打包

- 从已验收的 2.2.1 `9e428c54` 继续，移植 Asphalt 报告确认的三项行为到现有共享链路。录制和回放以源尺寸判断换段，编码尺寸向上补齐偶数，已有单次 NV12/P010 转换延展最右列和最下一行。调色仅在需要清晰度或正向去朦胧时计算低分辨率统计。双超分首段模型旁路时以实际首段输入直接降采样，省去 RGBA16F 中间纹理和同尺寸复制。
- 用 WGC 窗口夹具在 RTX 5070 复现旧版拒绝 639×359。新版覆盖奇宽、奇高、宽高均奇、偶数原尺寸及即时回放。5 个 HDR 和 4 个 SDR MP4 各解码 72 帧，共 648 帧。抽查补齐列/行的解码亮度差 P95 为 0。SDR 路径覆盖 NVENC 与 Media Foundation。Asphalt 原场景和 300 Hz 矩阵为附件中的历史数据。 [HDR 解码](<E:/项目/Veyra/reports/codex-2.2.1-asphalt-performance-20261123/recording-decode.json>) · [SDR 解码](<E:/项目/Veyra/reports/codex-2.2.1-asphalt-performance-20261123/recording-sdr-decode.json>)
- 用旧版产品静态库和着色器与本轮构建对拍。实时切换纹理、清晰度和去朦胧的 SDR/P010 PQ 各 8 个 FP16 样本逐字节一致，D3D12 调试层 0 错误。双超分 31 组通过，同尺寸 DLSS/FSR 旁路的三帧只执行三次后段模型，首段线性误差最大 0.000488，正常放大仍执行两段。FSR 运动测试 6 组通过。 [调色对拍](<E:/项目/Veyra/reports/codex-2.2.1-asphalt-performance-20261123/color-detail-ab.json>) · [双超分](<E:/项目/Veyra/reports/codex-2.2.1-asphalt-performance-20261123/dual-sr-check.json>)
- `build-recording-handoff.py --task codex-2.2.1-asphalt-performance-20261123 --label 2.2.1 --jobs 2` 复用 `E:/项目/Veyra/build/codex-magpie-perf-20261122`，31 个目标通过，产品和源码 ZIP 对应 `b111dec5`。第一次编译的 `firstVideoSr` 作用域错误已纠正。源码确认 CRLF 来自归档过滤，按 LF 重新生成并维持上一份源码包对项目宣传视频的排除。 [构建回执](<E:/项目/Veyra/logs/codex-2.2.1-asphalt-performance-20261123/build-20261123-212936/receipt.json>) · [源码清单](<E:/项目/Veyra/reports/codex-2.2.1-asphalt-performance-20261123/SOURCES.json>)
- 25 组通用回归通过，含 Qt Quick 257 项。录制回放缓冲 37 项，视频 AI 设置 299 项。实际 HEVC 导出 540 帧解码通过，用户原录屏的 VFG 中、高档各导出并解码 320 帧。 [回归](<E:/项目/Veyra/reports/codex-2.2.1-asphalt-performance-20261123/test-results.json>) · [HEVC](<E:/项目/Veyra/reports/codex-2.2.1-asphalt-performance-20261123/hevc-export-check.json>) · [VFG](<E:/项目/Veyra/reports/codex-2.2.1-asphalt-performance-20261123/vfg-final-decoded.json>)
- 四个 2.2.1 成品放在 `E:/项目/Veyra/test-packages/codex-2.2.1-asphalt-performance-20261123`。两套各核对 108 个着色器，解压后分别核验 1,806 和 2,430 个文件并实播。AMD 安装夹具走完安装、实播和卸载。NVIDIA 安装器完成构建和静态校验。更新清单重新签名并验签，安装 EXE 的 Authenticode 状态为 `NotSigned`。已回收本轮解压重复副本，保留构建、包、源码和验收证据。 [最终包实测](<E:/项目/Veyra/reports/codex-2.2.1-asphalt-performance-20261123/packaged-smoke.json>) · [成品 SHA-256](<E:/项目/Veyra/test-packages/codex-2.2.1-asphalt-performance-20261123/SHA256SUMS.txt>)

## 2026-11-23 2.2.1 本地整包

- 核对 `v2.2.0` 到构建提交 `f6ba1f22` 的 119 个提交和 52 个本地分支。2.2.0 后的 23 个开发分支均已进入构建历史。包内包含准星形状保护、播放条按钮布局、节点参数同步和视频降噪的最终提交。 [分支核对](<E:/项目/Veyra/reports/codex-build-2.2.1-final-20261123/branch-inventory.json>) · [双语更新说明](RELEASE_NOTES_2.2.1.md)
- 在 `E:/项目/Veyra/build/codex-magpie-perf-20261122` 使用 `build-recording-handoff.py --task codex-build-2.2.1-final-20261123 --label 2.2.1 --jobs 2` 构建 25 个目标。播放器、启动器和更新工具的产品版本均为 2.2.1。两套包各对照构建产物核验 108 个 DXIL。9 种语言的缺译和占位符错误均为 0。对应源码和依赖源码的哈希已核对。 [构建回执](<E:/项目/Veyra/logs/codex-build-2.2.1-final-20261123/build-20261123-105845/receipt.json>) · [源码核验](<E:/项目/Veyra/reports/codex-build-2.2.1-final-20261123/SOURCES.json>)
- 私有配置下运行 25 组回归，全部通过。Qt Quick 257 项，更新组件 29 项，虚拟摄像机 GPU 523 项。初次脚本重复复制刚退出的测试程序时遇到 Windows 文件共享锁，改用独立的测试目录且每个 exe 只复制一次后完整重跑。NVIDIA 和 AMD 便携 ZIP 分别核验 1,806 和 2,430 个文件，从解压结果验证播放和字幕窗口。AMD 安装版完成安装、播放和卸载。NVIDIA 安装器做构建和文件检查。 [回归](<E:/项目/Veyra/reports/codex-build-2.2.1-final-20261123/test-results.json>) · [整包实测](<E:/项目/Veyra/reports/codex-build-2.2.1-final-20261123/packaged-smoke.json>)
- 用用户的 1440p 游戏录屏执行 VFG 2× 中档和高档。每档生成 159 帧，导出的 60 FPS 结果各解码 320 帧。此前对同一准星实现的逐帧对照显示中央背景锁帧由每档 75 降到 0，片头还有个别单准星残影。采集回归使用夹具，实体采集卡未跑。 [最终导出核验](<E:/项目/Veyra/reports/codex-build-2.2.1-final-20261123/vfg-final-decoded.json>) · [准星逐帧报告](<E:/项目/Veyra/reports/codex-vfg-crosshair-local-blend-20261123/FINAL.md>)
- 四个成品包、更新索引、校验和及对应源码在 `E:/项目/Veyra/test-packages/codex-build-2.2.1-final-20261123`。在线更新清单使用现有 Ed25519 信任根签名，成品索引签名和两个 ZIP 的 SHA-256 均已复核。两个安装 EXE 的 Authenticode 状态是 `NotSigned`。构建、测试和打包输出在本轮同名 E 盘子目录。临时 staging 和解压副本保留，工具策略拦截了递归清理。 [成品哈希](<E:/项目/Veyra/test-packages/codex-build-2.2.1-final-20261123/SHA256SUMS.txt>) · [资产检验](<E:/项目/Veyra/reports/codex-build-2.2.1-final-20261123/ASSETS.json>)

## 2026-11-23 视频降噪

- 移植 Magpie 的 Anime4K Bilateral Mean，使用 5×5、单帧 D3D12 计算。亮度和彩噪初始强度分别为 20% 和 60%。列表卡片默认关闭，节点可独立添加，强度可实时调整。列表在源尺寸运行并先于调色、超分和补帧，节点按实际有效接线运行。SDR 与 P010 HDR 使用各自的阈值，保留线性工作域中的高光和负通道。新增一个 8,152 字节的着色器。 [来源及许可证](THIRD_PARTY_NOTICES.md)
- 预设 v26 和会话 v21 只在存在降噪节点时写入新版数据。首次保存走 `.video-denoise` 旁文件，旧文件字节不变。列表、节点、未连接草稿、单个预设导出导入及重启回归通过。GPU 渲染时可以关闭效果。关闭没有该 pass，双零强度与关闭的像素结果一致。 [预设检查](<E:/项目/Veyra/logs/codex-video-denoise-20261123/presets.log>) · [节点重启](<E:/项目/Veyra/logs/codex-video-denoise-20261123/gui-restore-engine.log>)
- RTX 5070 与 AMD 核显均通过 SDR、P010 测试及 D3D12 错误检查。RTX 5070 的暗部噪声 RMS 分别降低 34.2% 和 24.8%，SDR 一像素准星最大误差 0，HDR 峰值与负通道极值一致。开启降噪和调色时，6 块图像拼接与全图逐字节一致。 [SDR](<E:/项目/Veyra/logs/codex-video-denoise-20261123/gpu-denoise-sdr.log>) · [P010](<E:/项目/Veyra/logs/codex-video-denoise-20261123/gpu-denoise-hdr.log>) · [AMD](<E:/项目/Veyra/logs/codex-video-denoise-20261123/gpu-denoise-hdr-amd.log>) · [拼图](<E:/项目/Veyra/logs/codex-video-denoise-20261123/gpu-tiled-image.log>)
- 用用户原录屏在 1.823054 秒停到同一帧做 A/B，并实跑 NIS 加 VFG 中档 2× 和准星保护。降噪叠加链提交约 60 FPS。降噪独立实播两段逐帧变化的 60 FPS 测试片，1080p 和 4K 均提交 60 FPS。降噪 GPU P95 分别为 0.114 ms 和 1.516 ms，各 60 个采样；4K P010 单独 GPU 夹具 P95 1.781 ms，72 个采样。NVENC 导出工作进程真实执行降噪，产物 2560×1440、160 帧全部解码。 [实播 A/B](<E:/项目/Veyra/reports/codex-video-denoise-20261123/gameplay-center-ab.png>) · [1080p60](<E:/项目/Veyra/logs/codex-video-denoise-20261123/gui-playback-1080-engine.log>) · [4K60](<E:/项目/Veyra/logs/codex-video-denoise-20261123/gui-playback-2160-engine.log>) · [叠加链](<E:/项目/Veyra/logs/codex-video-denoise-20261123/gui-combo-engine.log>) · [导出](<E:/项目/Veyra/logs/codex-video-denoise-20261123/export-worker.log>)
- `build-recording-handoff.py --task codex-video-denoise-20261123 --label 2.2.1 --jobs 2` 构建播放器和回归目标。Qt Quick 257 项通过，九种译文缺失为 0，108 个着色器 SHA256 一致，最终独立测试目录以默认关闭状态解码并播放原录屏。初次 GUI 测试注入脚本的属性名和 Qt Item 冲突，改名后通过。画面与性能验证使用文件回放和 GPU 夹具，采集卡和 Intel 实机不在这组测量内。 [构建](<E:/项目/Veyra/logs/codex-video-denoise-20261123/build-20261123-084443/compile.log>) · [最终目录烟测](<E:/项目/Veyra/logs/codex-video-denoise-20261123/final-stage-engine.log>) · [启动测试版](<E:/项目/Veyra/tests/codex-video-denoise-20261123/启动2.2.1视频降噪测试版.cmd>)

## 2026-11-23 极简播放条和节点滑条

- 播放条原先把右侧锁为 308 px。860 px 极简条的眼睛点击区延伸到 x=872，自定义预设长名会进一步挤出按钮。三栏按实际控件宽度布局，缩短窄条间距和音量轨道，预设名字超长时省略并可悬停读全名。
- 节点调色的状态绑定只监听结构变化。实测拖动曝光提交到 +2.10 EV，松手显示 0。改为监听调色参数通知并按卡片索引重读。修后实测两个调色节点分别保持 +1.80 和 −1.70 EV，抗锯齿阈值、美颜保护强度、NR 模型强度、输出音量也通过拖动、切换列表与节点模式及进程重启。 [修前录证](<E:/项目/Veyra/logs/codex-player-node-ui-fix-20261123/native-before-engine.log>) · [多节点拖动](<E:/项目/Veyra/logs/codex-player-node-ui-fix-20261123/native-editors-engine.log>) · [读取保存值](<E:/项目/Veyra/logs/codex-player-node-ui-fix-20261123/native-editors-restore-engine.log>)
- 四组布局回归由失败变为通过。用原录屏在正式播放器 UI 测 860 px 极简及 760 px 全屏，眼睛点击区距右边缘均为 16 px，隐藏及恢复有效。Qt Quick 全量 256 通过，单独启用图像目录补跑跳过的栅格用例通过。i18n 缺失和占位符错误均为 0。 [Qt Quick](<E:/项目/Veyra/logs/codex-player-node-ui-fix-20261123/quick-all.log>) · [本地实播](<E:/项目/Veyra/logs/codex-player-node-ui-fix-20261123/native-playback-engine.log>)
- `build-recording-handoff.py --task codex-player-node-ui-fix-20261123 --label 2.2.1 --jobs 2 veyra_qml_ui veyra_qml_quick_tests` 复用同一构建树。测试目录保留此前的准星修复，107 个着色器均核对一致。用独立配置启动最终目录，原录屏走 D3D12 硬解并显示播放条。本轮画面验证用文件输入。 [构建日志](<E:/项目/Veyra/logs/codex-player-node-ui-fix-20261123/build-20261123-074755/compile.log>) · [启动测试版](<E:/项目/Veyra/tests/codex-player-node-ui-fix-20261123/启动2.2.1界面修复测试版.cmd>)

## 2026-11-23 准星保护的方形背景

- 用原录屏复现 2.2.1 候选版的准星方块。掩码不完整时，自动保护会把上一帧中心一整块贴到生成帧上。1440p 实录的覆盖约 308×288 像素，边缘另有羽化，导致方块内外跟随不同帧运动。
- 回贴限制为圆点、细十字或用户选择的框形，按形状羽化。合成缓冲只覆盖原配置的检测范围，移除用于旧扩张的 GPU 绑定。整段原片 VFG 2× 中、高档各测 159 个生成帧，背景锁帧由各 75 个降为 0。模板筛查只在开头两对帧检出单个残影，没有检出三准星。4× 各生成 477 个有效帧。去掉圆点的诊断对照没有误锁。
- 直接去掉所有回贴会使细十字和框选用例漏主体。最终的形状回贴保住了这些用例的主体，动态 HUD 与无准星方形负样本回归也通过。快速移动的合成细十字仍有少量分散的残留像素。 [逐帧对比和边界](<E:/项目/Veyra/reports/codex-vfg-crosshair-local-blend-20261123/FINAL.md>)
- `build-recording-handoff.py --task codex-vfg-crosshair-local-blend-20261123 --label 2.2.1 --jobs 2` 构建播放器及四项 GPU/效果链验证目标。独立测试目录核验 107 个着色器，已预设原录屏、VFG 中档 2× 和自动中心保护。 [构建日志](<E:/项目/Veyra/logs/codex-vfg-crosshair-local-blend-20261123/build-20261123-060402/compile.log>) · [测试入口](<E:/项目/Veyra/tests/codex-vfg-crosshair-local-blend-20261123/启动准星局部保护测试版.cmd>)

## 2026-11-23 Veyra 2.2.1 发布候选

- 以 `v2.2.0` 和 GitHub main `c6633121` 核验各分支祖先与产品差异。综合整合树收齐 17 项社区 PR、采集与音频、两档 60→30、字幕与超分、Magpie 优化、ANR 下载及游戏圆点准星修复。保留旧专用研究和未提交工作。
- `build-recording-handoff.py --task codex-release-2.2.1-20261123 --reconfigure --label 2.2.1 --jobs 2` 复用已核验构建目录。重编播放器、启动器、更新 worker、RX 7000 worker 与回归目标。FFmpeg 使用 256 slice、D3D12VA 参考池补丁，Chiaki 使用 0001–0005，在线更新使用原发行公钥。 [构建日志](<E:/项目/Veyra/logs/codex-release-2.2.1-20261123/build-20261123-050601/compile.log>)
- 测试候选目录为 `E:/项目/Veyra/test-packages/codex-release-2.2.1-20261123`。源版本和手测范围见 [更新说明](RELEASE_NOTES_2.2.1.md)、[构建记录](BUILD_2.2.1.md) 及 [本轮验收回执](<E:/项目/Veyra/reports/codex-release-2.2.1-20261123/FINAL.md>)。

## 2026-11-23 游戏实录 VFG 准星重影

- 用用户原始 2560×1440、约 30 FPS 的 160 帧录屏复现。旧版中档、高档 2× 各有 159 张有效生成帧，打开和关闭自动保护的读回逐像素一致。旧规则从中心跨 3 像素仍采到这枚圆点的边缘，160 张源帧未建立掩码。
- 保留原有窄准星判定，补充宽圆点判定并限制在圆形范围内回贴，避免把附近的横竖暗线一并带回。首轮改法在 720p 细十字夹具漏一个像素，最终版通过，读回与旧版结果一致。1440p 和 2160p 放大十字夹具的既有两项失败也逐项对拍一致。
- `build-recording-handoff.py --task codex-vfg-crosshair-footage-20261123 --jobs 2` 构建应用与四个测试目标。D3D12 原尺寸回放在启动学习后确认 158/160 张，去掉准星的诊断对照确认 0/160。按原片圆点模板筛查，中档和高档各 159 张 2× 生成帧，检出偏移准星的帧数分别由 81、120 变为 0、0。两档的 4× 路径各生成 477 张有效帧。
- 两档都在 Qt 播放器打开原 MP4，稳定阶段每秒提交约 60 帧。实际导出各生成 159 张，解码核验四个对照输出都为 320 张。手动框选、负样本、HUD GPU 和效果链回归通过。独立测试版已预设中档 2× 和自动中心保护，校验 107 个着色器与关键组件。 [验收记录](<E:/项目/Veyra/reports/codex-vfg-crosshair-footage-20261123/FINAL.md>) · [测试入口](<E:/项目/Veyra/tests/codex-vfg-crosshair-footage-20261123/启动准星修复测试版.cmd>)

## 2026-11-23 ANR 下载与界面刷新

- 补帧选择器和组件页接入用户触发的官方 FG V.B15 Addon 下载。复用模型下载校验和原子安装流程，保留 19 个提供方文件。当前补帧选择在安装完成后自动切到 ANR，期间手动修改的补帧选择优先。使用共享应用数据目录，支持重启和导出子进程查找。
- `build-recording-handoff.py --task codex-anr-download-ui60-20261123 --jobs 2` 构建产品、Qt Quick、ANR 设置及实时翻译目标。实际 Qt 安装首轮找到能力缓存未更新，刷新后从空目录重测。取消、写入失败、真实下载、播放中自动启用、重启继续生成通过。RTX 5070 上 121 个有效 ANR 生成帧，0 个无效。FSR 3.1 与 RIFE 可用，107 个着色器校验一致。
- 性能数值和引导高亮间隔 33 → 16 ms。软件绘制窗在 2.208 秒内的数值更新 66 → 138 次。实时翻译 61、ANR 设置 47 项通过。Qt Quick 250/2/1，两项既有美颜断言。九语词库 3319 条无缺译。 [验收记录](<E:/项目/Veyra/reports/codex-anr-download-ui60-20261123/FINAL.md>) · [测试入口](<E:/项目/Veyra/tests/codex-anr-download-ui60-20261123/启动 ANR 下载测试版.cmd>)

## 2026-11-23 T900 夜景黑位与测试组件补齐

- 截图时 T900 提供 1440p60 NV12，自动限幅、BT.709、SDR，VFG 中档 2×。用户复核 OBS 也有同样现象。与 2.2.0 核对两个颜色送显着色器哈希一致。PR #246 启用采集色度插值，已知限幅的灰阶与旧采样结果一致。原帧与 VFG 生成帧的 Y=16、17、18、24 对应 RGB 0、1、2、9。全范围保持原值。实体采集的同帧原始 YUV 未留存。
- 向字幕测试目录补回 2.2.0 清单所列 AMD FidelityFX 补帧 DLL，并补入两档 RIFE、DirectML 与 ONNX Runtime。Qt 可用性检查确认 FSR 3.1、RIFE、VFG 与 Qwen/Parakeet/Whisper。FSR 3.1.6 2×、RIFE 2×/3× 动态夹具各生成 38、38、76 帧，D3D12 错误为零。
- `build-recording-handoff.py --task codex-black-level-runtime-20261123 --jobs 2` 构建 `veyra_yuy2_color_tests` 与 `veyra_fsr_switch_tests`。修正诊断夹具的无效字段和 3× 两张生成帧的同名截图后复测通过。测试与运行库校验见 [验收记录](<E:/项目/Veyra/reports/codex-black-level-runtime-20261123/FINAL.md>)。

## 2026-11-23 实时字幕快语速与样式

- Veyra 音频的无标点定稿直接进入翻译。短暂的 PCM 断点保留完整语音段和已排队的译文。有积压时缩短换行间隔。识别队列最多等四段，每段等待上限 1.6 秒。缩短英文分段后混音口令覆盖改善，初版同样缩短中文导致字错率升至 33.09%，最终版保留多语上下文。
- 「实时翻译 → 字幕样式」独立保存字号、文字颜色、阴影及译文行数。实际 Qt 取色、调节预览、重启读回及恢复默认通过。原生字幕合成验证颜色、大小和阴影改变确实写进画面。
- 从 `f1c4d3a8` A/B 播放同一快语速混音，Parakeet 英文中位延迟 2.510 → 1.808 秒，Whisper 英文 2.487 → 1.997 秒且完整匹配由 19/22 到 22/22，Whisper 中文延迟 2.538 → 2.088 秒且字错率维持 20.14%。注入 PCM 断点及解码延迟后保留了三句，纯伴奏没有出字幕。真实游戏对话与实卡留待复核。 [数据与界面记录](<E:/项目/Veyra/reports/codex-live-asr-style-20261123/FINAL.md>)
- `scripts/acceptance/build-recording-handoff.py --task codex-live-asr-style-20261123 --jobs 2` 复用 `build/codex-magpie-perf-20261122`，构建应用、实时翻译、字幕渲染、实时节奏、Qt Quick 五个目标。修正新增 VAD 参数与局部变量重名后构建通过。核对 107 个着色器、FFmpeg 和九种语言。实时翻译 61、字幕合成 25、时序 522 项通过。Qt Quick 250/2/1，两项美颜末层删除失败在修改前复现。 [最终构建记录](<E:/项目/Veyra/logs/codex-live-asr-style-20261123/build-20261123-003448/compile.log>) · [本地测试版](<E:/项目/Veyra/tests/codex-live-asr-style-20261123/启动实时字幕测试版.cmd>)
- 同日黑场排查定位到用户视频约 00:03.467。聊天截图本身有暗色线纹，独立软件解码的同一帧中亮度为黑位 16，约 19% 的色度样本偏离中性值 128。原片的色度偏差解释了截图的红蓝暗纹。 [原片对照数据](<E:/项目/Veyra/reports/codex-video-near-black-20261123/FINAL.md>)

## 2026-11-22 屏幕捕获改为视频观看

- 首页、专业、节点、极简和全屏的「屏幕捕获」先显示维护说明和上游 Magpie 链接。「继续普通采集」进入窗口或显示器选择。从「继续上次」进入也先显示说明，保留上次选中的目标。
- 删除屏幕捕获游戏模式、鼠标穿透、输入接管和专用快捷键。旧设置中的游戏模式值会被忽略，保留普通游标、裁剪、帧率和画面设置。显示器采集中仍会排除 Veyra 自身窗口，包括开始后才显示的窗口。
- `scripts/acceptance/build-recording-handoff.py --task codex-screen-capture-notice-20261122 --jobs 2` 构建应用、Qt Quick 和独立屏幕采集测试。107 个着色器校验一致。九种翻译无缺失和占位符错误。 [构建日志](<E:/项目/Veyra/logs/codex-screen-capture-notice-20261122/build-20261122-235629/compile.log>)
- 私有配置中的实际程序通过五种入口、上次片源、旧鼠标穿透配置、窗口和显示器 WGC 出画面、裁剪预览及取消、全屏 Home 调节和采集卡对话框检查。复查中英文和 360 px 德文，缩短了窄窗口里会截断的标题。首次点击测试遇到启动动画覆盖，关闭测试配置的启动动画后按原生窗口坐标复测通过。 [实测记录](<E:/项目/Veyra/reports/codex-screen-capture-notice-20261122/FINAL.md>)
- Qt Quick 250 通过、2 失败、1 跳过，两项失败是此前已复现的美颜末层删除断言。HDR 显示器上独立屏幕采集测试的六个色条阈值断言在 2.1.9 也失败，两版读回 RGB 完全一致。WGC/DXGI 出帧、窗口排除和还原按日志核对。当前环境只有一个虚拟桌面。 [Qt Quick](<E:/项目/Veyra/logs/codex-screen-capture-notice-20261122/quick-report-screen-notice.txt>) · [2.1.9 对照](<E:/项目/Veyra/logs/codex-screen-capture-notice-20261122/screen-native-2.1.9.log>)

## 2026-11-22 专业模式片源加载进度

- 在专业模式顶部片源状态旁显示加载条，从打开片源切到增强准备。冷启动状态取自引擎快照，第一帧增强送显后清除。停采和失败回退时收起。减少动态效果开启时显示静态标记。加载条只改变横向标题分配，顶部高度保持。
- `scripts/acceptance/build-recording-handoff.py --task codex-pro-loading-progress-20261122 --jobs 2` 构建 UI 和 Qt Quick Test。最终日志 [compile.log](<E:/项目/Veyra/logs/codex-pro-loading-progress-20261122/build-20261122-230328/compile.log>)。定位并修复了 QML `Column` 的只读 `implicitWidth` 赋值，改用可设置尺寸的 `Item`。同步核对 107 个着色器和新版专业模式 QML。
- 使用私有配置和持续运动的 WGC 源实测。中文 720×600 以及英文 1280×800 的片源行显示、动画、隐藏及行内几何通过。德文减少动态效果和停采、注入 NR 故障后的原画回退通过。九种语言零缺失、零占位符错误。 [实测记录](<E:/项目/Veyra/reports/codex-pro-loading-progress-20261122/FINAL.md>)
- Qt Quick 全量 250 通过、2 失败、1 跳过。两项美颜末层删除断言在修改前的 QML 同样失败，均复现实际剩 1 层、预期 0 层。跳过项是软件渲染专用的菜单弹簧测试。 [本轮 Qt Quick 记录](<E:/项目/Veyra/logs/codex-pro-loading-progress-20261122/quick-report-patched.txt>) · [修改前对照](<E:/项目/Veyra/logs/codex-pro-loading-progress-20261122/quick-report-baseline-beauty.txt>)

## 2026-11-22 采集冷启动先播原画

- 采集卡和屏幕采集先初始化原画预览。后台在同一设备与生产队列上用独立命令槽准备增强图、首帧和呈现管线，当前采集源继续送帧。有 XeSS 或 SDR 转 HDR 交换链变更时，保留原画到新交换链第一次正常送显。加载中设置或输入变化会淘汰旧候选。
- 使用 `scripts/acceptance/build-recording-handoff.py --task codex-capture-cold-start-20261122 --jobs 2` 构建四个目标。路径 `E:/项目/Veyra/logs/codex-capture-cold-start-20261122/build-20261122-222347/compile.log`。测试版 107 个着色器通过比对。
- 原始原画实现存在切换时释放资源和第一次求值的卡顿。把这两步移出切换后，XeSS 仍需单独处理交换链。一次尝试因 Win32 跨线程窗口等待超时，最终版通过原画窗口消息派发和避免借用窗口的同步绘制复验。
- RTX 5070，T900 4K60 MJPEG 原画首帧 0.940–0.965 秒，增强接管间隔 17.598–18.052 毫秒。动态 WGC 五组原画首帧 0.348–0.844 秒，接管 22.131–25.174 毫秒。XeSS 与 RTX 视频超分的切换横线采样均未见全黑。注入 NR 失败、加载中关闭效果和停采重开均通过。
- 522 条实时送帧、6 组 FSR 动态画面、21 条文件热切换断言通过，九种语言缺译和占位符错误为零。完整数据与截图见 [实测报告](<E:/项目/Veyra/reports/codex-capture-cold-start-20261122/FINAL.md>)。本地测试入口为 [启动采集冷启动测试版](<E:/项目/Veyra/tests/codex-capture-cold-start-20261122/启动采集冷启动测试版.cmd>)。

## 2026-11-22 实时语音翻译延迟与字幕漏句

- 本地分支 codex/live-asr-latency-20261122，产品提交 2dcc2dbb，从后续测试版 0f72bcd1 的整合树接续。Parakeet 加入有预算的中间推理，稳定整句提前提交。Whisper 缩短分段和编码填充，自动语言按三段多数锁定。两种模型共享停顿判断及重叠去重。
- 音频译文独立按序等待，合并同段相邻短句，保证最短阅读时间。Qwen 请求去掉历史对白。启用 Vulkan 翻译时释放预留的 CPU 线程，界面和日志显示实际数量。
- 使用 scripts/acceptance/build-recording-handoff.py 构建 veyra_qml_ui、veyra_live_translation_tests、veyra_live_timing_tests、veyra_subtitle_overlay_tests 和 veyra_qml_quick_tests。两个并发任务，沿用集成树 CMake 缓存和依赖。最终构建回执 logs/codex-live-asr-latency-20261122/build-20261122-080629。初次构建的字符串转义和 QStringView 调用已修正。Qt Quick 测试通过相对 argv 路径加载中文工作目录中的夹具。
- 同一段 +8 dB 混音的 48 kHz 播放，字幕延迟 P50 Parakeet 3.34 → 0.99 秒、Whisper 6.34 → 1.35 秒。实时词错率 6.00% → 4.67% 和 19.33% → 14.00%，因界面被挤掉均为 0。Parakeet 预览推理增加 CPU 占用，16 kHz 文件模式原始词错率由 4.67% 升至 7.33%。Qwen 仍有数字误译。
- 实时翻译集成 61、字幕渲染 21、实时节奏 517、Qt Quick 253/0/0。100 秒 Whisper 注入迟滞、纯伴奏、中英静音后重检、Vulkan 实际 4 线程及私有配置启动通过。i18n 3294 条、9 种语言无缺失，按 SHA-256 核对 105 个着色器。
- 可运行目录 tests/codex-live-asr-latency-20261122/app，入口 tests/codex-live-asr-latency-20261122/启动实时翻译测试版.cmd。测试配置、模型与素材均位于本轮独立目录，日志和回执见 logs/codex-live-asr-latency-20261122 与 reports/codex-live-asr-latency-20261122。真实游戏、实体采集和其他 GPU 待验证。

## 2026-11-22 2.2.0 后续整合测试版

以正式标签 `v2.2.0` 的 `671f9e96` 为对照。在 `codex/post-2.2.0-test-20261122` 保留前一轮 17 个 PR，另外合入采集稳帧、清空播放历史、采集本机监听、NIS 与 AMD VideoSR、动态 HUD、实时语音识别六个独立分支。稳帧和两种半速取样各司其职。动态 HUD 先合成，经过验证的准心笔画随后覆盖。原来 AMD VideoSR 1.1 的实验预设映射到 1.0。实时翻译统一选择 Veyra 音频、Windows 实时字幕或画面 OCR，迁移既有已存来源，保留 CPU 运行库兼容。识别模型独立下载。

`scripts/acceptance/build-recording-handoff.py --task codex-post-220-test-20261122 --jobs 2` 复用同一工作树的已配置构建目录。首次构建修复直接引入的裸回车断行后重跑。源提交 `0f72bcd1` 的 19 个目标构建通过，用时 195.2 秒。测试目录同步并核对 105 个着色器。实际 Qt 程序启动成功并在桌面以独立配置保留。原始运行日志、FFmpeg 身份及编译回执在本任务 logs。

Qt Quick 252 项通过，跳过的菜单文字栅格用例补测通过。播放列表 34 项通过，脱离桌面时主题警告，Windows 原生平台重跑无警告。实时翻译 52 项，时序 517 项，视频 AI 设置 299 项，独立 NIS 和 AMD VideoSR 共 56 项通过。动态 HUD 和采集 PCM 通过。两档半速分别折算保留约 30 与 20 FPS。词库 3292 条，九种语言缺译与占位符错误均为 0。

[全量更新与手测清单](<E:/项目/Veyra/reports/codex-post-220-test-20261122/2.2.0-之后更新与测试.md>) · [复开测试版](<E:/项目/Veyra/tests/codex-post-220-test-20261122/启动 2.2.0 后续测试版.cmd>)

## 2026-11-20 实时翻译复审修复

续做 `codex/live-asr-20261120`。Qt 6.8.3 的 Windows 管道确有 1 MiB 内核缓冲。应用按子进程确认控制未消费 PCM，硬上限为 8192 字节。Silero 读入和语音解码并行，解码时最多保留一个等待段，优先保留较新的完整语音段。丢失旧 PCM 只重置 VAD，真正的播放中断才推进 epoch。字幕从同一行取原文和译文，已离开显示窗口的请求随即移除。中文脚本转换走 Windows NLS，缩写断句覆盖 `I.`、`U.S.` 和人名首字母。模型下载期间下拉框和设置入口都保持当前模型。

Parakeet 和 Whisper 异常下载会回退到固定提交的 Hugging Face 文件，或同一提交的 hf-mirror。GH-Proxy 提供相同运行库，VAD 有固定 Silero V5 备用。状态显示正在使用的下载域名。启动时利用已有 Windows CNG SHA-256，安装状态在设置和下载事件更新。用同一个测试目录各跑两轮，Parakeet 加载中位数约 5.0 → 2.2 秒，Whisper 约 7.1 → 2.8 秒。同尺寸 DLL 篡改夹具仍被拒绝。

原生程序、实时翻译、字幕光栅和 Qt Quick 目标用 `build-recording-handoff.py --task codex-live-asr-review-20261120 --jobs 2` 构建，复用同源码树的 `build/codex-live-asr-20261120`。Qt Quick 238/0/0。Whisper 每段加 2300 ms 解码延迟，跑实时 PCM 测试 270 秒，得到 61 条识别结果，最长间隔 4850 ms，结果超龄为 0。实机文件播放 6/6 句译文，暂停和跳转恢复通过，样本从语音分段结束到叠加 750–926 ms。强制主源返回 503 后，实装并核对了 Parakeet 两套备用路径和 Whisper hf-mirror，备用 VAD 用英文和中文合成 PCM 验证。复跑采集送帧测试 362/0。T900 取舍引用此前实卡 A/B，到达至提交 P95 0.9 → 5.6 ms、提交 1% low 47 → 59。游戏音频、现场采集和主机串流待实测。

本地测试入口 `E:/项目/Veyra/tests/codex-live-asr-review-20261120/启动实时翻译复审版.cmd`。构建、下载、压力和实播回执在同任务 `logs` 与 `reports/FINAL.json`。下载测试副本中相同 SHA-256 的大模型文件以硬链接复用。

## 2026-11-20 实时语音识别与逐句翻译

从 main `eb5fd6d0` 建独立分支 `codex/live-asr-20261120`。按 Claude 交接先完成 Veyra 音频首期。音量和静音前的播放 PCM 由已有音频监听接口取样，经有界缓冲和 16 kHz 降混后进入低优先级 CPU 子进程。Parakeet 英语和 Whisper Turbo 多语言、Silero VAD 及 sherpa-onnx 2.0.2 运行库按需下载。已安装文件在用户数据目录按版本保存。打开实时翻译前音频路径沿用现有监听开关。

Windows 实时字幕作为可选来源，两种来源共用按句定稿、按 ID 请求、缓存和过期处理。译文最多三行，默认两行，原文最多一行。GDI+ 按实际字宽省略溢出内容。默认日志记录耗时和丢弃数量，识别文字仅供显式测试。安装包和源码的语音模型与运行库依赖保持为下载清单。

本轮用 `scripts/acceptance/build-recording-handoff.py --task codex-live-asr-20261120 --label 2.2.0-live-asr-test --jobs 2` 完成原生程序及针对性测试构建。首次配置选错 Chiaki stage，切至 2.2.0 实际使用的 20261120 stage。修正 ASR 音频头文件的 COM 与 KS 引用顺序。独立下载测试先补齐 Qt TLS 插件路径，Parakeet 和 Whisper 均完成真实下载并通过大小与 SHA-256 校验，取消后保留已验证文件，篡改同尺寸运行 DLL 的夹具在加载前被拒绝。Qt Quick 补齐官方 QML 导入路径与私有光栅产物目录后通过。旧方式的长行与滚动用可控字幕窗口读取器夹具覆盖。

真实程序以静音播放带背景声的英文测试片。起初小模型在上下文与目标同放用户消息时会原样返回英文。把上下文放入系统消息、使用中文目标对应提示后，六句均得到中文译文，分段结束到译文进入叠加的记录为 689–941 ms。暂停、跳转、恢复与缓存命中通过。Parakeet 四线程离线英文解码约 0.041 倍实时耗时，Whisper Turbo 三句中文混音约 0.34 倍，两者在 8 秒无对白伴奏夹具上均无输出。样本来自桌面语音合成。真实游戏、电台、采集卡与串流画面及满载 NR／补帧现场待复测。

试用入口为 `E:/项目/Veyra/tests/codex-live-asr-20261120/启动实时翻译测试.cmd`。同任务 `build` 保留可重建程序，`tests` 保留独立配置与素材，`logs` 保留各次失败与通过，`reports/FINAL.json` 保存最终校验数据。

## 2026-11-19 动态 HUD 保护画面对照

在本地基线 `9552db39` 的 `codex/dynamic-hud-20261119` 加入独立、默认关闭的「动态 HUD 保护」。沿用原 HUD 静止状态，识别固定边框内发生变化的数字和状态条。在识别区域按生成帧时间选择较近的原始帧，正中间选前一张。现有自动锁定仍可单独开关，XeSS 显示端补帧不提供此选项。没有引入模型或更换运行库。

在 RTX 5070 上，用 `veyra_vfg_export_probe.exe <输入> <输出> 4 1 [--dynamic-hud]` 走实际 VFG 4X 中档和 NVENC。输入是 720p30 游戏场景测试素材加可控数字和血条，开关两档各导出 180 张原帧、537 张生成帧及 3 张起始保持帧。首轮肉眼发现开启后血条仍有断口。收窄判定为固定内底色上的前景变化，补齐确认的短断口，并修复跨格边界漏检后，用同一输入重跑。2.083 秒处关闭时数字重影、血条被拉成拖尾，开启时该血条连续，数字可读。取预热后的 18 张过渡生成帧，在发生变化的 HUD 像素上对照较近的真实帧，RGB 绝对误差平均值从 47.19 降到 0.75（0–255），18 张均改善。原场景去掉测试 HUD 后 720 张逐帧解码哈希一致。再取已有 14.4 秒游戏录屏原样跑开关，另 1724 张逐帧解码哈希一致。

`veyra_hud_lock_gpu_tests.exe` 开启 D3D12 调试层。SDR、scRGB 与 HDR10 PQ 的前后帧选择、外部运动像素、相似边框内的非 HUD 运动、消失和 reset 均通过。动态保护独立开启时，`veyra_hud_lock_gpu_tests.exe --perf` 测得一次识别加一次生成帧合成，中位数为 1080p 0.108 ms、4K 0.482 ms（各 100 样本，4K P95 0.491 ms）。静态和动态同时开启的 4K 中位数为 0.640 ms，P95 为 1.139 ms。这些是着色器链 GPU 时间。实际 VFG 2X 回放依次切换全关、只动态、同时开启、只静态、全关，生成帧和退出通过。EffectChain、Qt Quick 开关（`qmltestrunner -input tests/qml/quick/tst_dynamic_hud.qml -import qml`）、改动 QML 解析及 `scripts/i18n/extract.py --check` 均通过，3115 条词条的缺译和占位符错误均为 0。

`scripts/acceptance/build-recording-handoff.py` 在 `E:/项目/Veyra/build/codex-dynamic-hud-20261119/targets` 用两个编译任务构建定向目标。Windows pkg-config 的中文路径问题通过现有依赖兼容入口解决。探针拒绝覆盖已有导出，复测以空目标路径运行。最终引擎和着色器构建记录分别见 `build-20261119-213359`、`build-20261119-213847`。原始试验日志、逐帧哈希、复测脚本及播放素材位于 `E:/项目/Veyra/{logs,tmp,tests}/codex-dynamic-hud-20261119`。同帧放大图、同步慢放、原始 A/B 输出及 `picture-metrics.json` 在任务 `tests/picture-ab` 目录。

本轮验证仅涵盖可控固定边框 HUD、所取录屏的场景保护、本机 VFG 和三个色彩格式的 GPU 夹具。无边框小地图、其他真实游戏布局、实卡及其他 GPU 后端的实际画质未验。构建范围为专用测试目标。

清理本轮被替代的中间导出约 104 MiB，保留首轮断口截图及复测证据。构建、测试、日志、临时目录分别约 523.5、56.3、0.7、122.9 MiB。

## 2026-11-21 NVIDIA NIS 与 AMD VideoSR

独立分支 codex/amf-nis-video-sr-20261121，基线 eb5fd6d0。专业模式和节点模式的超分菜单增加 NVIDIA NIS、AMD VideoSR 1.0 及 AMD VideoSR 1.1（实验）。保存编号为 24、25、26，进入现有超分执行图。NIS 使用原版 NVScaler 的滤波核与系数，锐化设为 0.25。超过 2 倍的放大先在 GPU 把输入调至 NVScaler 支持的范围。SDR 以 sRGB 码值运行后转回线性工作纹理，HDR 使用线性 scRGB。AMD 在选定的 Radeon 上调用系统 AMF HQ Scaler，经 D3D12 fence 交换 RGBA16F，驱动初始化或处理失败交给已有后端恢复机制。

用 py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-amf-nis-video-sr-20261121 --label 2.2.0-amf-nis-test --jobs 2 构建。依赖参数见同任务 tmp/build/configure.cmd。完整构建 284.7 秒，最后一次重建 37.8 秒。超分设置 292 项、效果链和 3172 条词库校验通过。GPU 验收用 veyra_color_grade_gpu_tests --spatial-sr amd|nvidia <绝对测试目录>。两个显卡核对了 SDR、P010 PQ 高光与宽色域、连续不同帧及双重超分。两卡均实跑 NIS FP16 和 FP32。D3D12 调试层零错误。首轮夹具未释放首帧租约，又把 HDR10 的 10 位打包输出当 FP16 读。修正夹具后重跑通过。复用 AMF 工厂后，现有 AMD FRC 在两卡的 48 帧测试也通过，45 个插值帧命中位置，零 D3D12 错误。

私有配置实跑同一 640×360 图片至 2560×1440，三档输出像素各不相同。另用 1920×1080、59.94 FPS 文件播放，RTX 5070 的 NIS 至 4K 约 60 提交 FPS，Ryzen 7 9700X 核显上的 AMD VideoSR 1.0 至 1440p 约 60、1.1 约 45。切换档位后继续播放和截图。同尺寸时已验证界面提示提高目标尺寸。三个后端分别导出 12 帧的 1440p 成片，FFprobe 核对尺寸和帧数。AMD 实测为 Radeon 超分及系统 MFT 编码，本机在格式协商后选中了 NVIDIA HEVC MFT。播放读数限于本机和该片段。

本地入口 E:/项目/Veyra/tests/codex-amf-nis-video-sr-20261121/启动超分测试.cmd。构建、脚本及原始日志位于 E:/项目/Veyra/{build,tmp,logs}/codex-amf-nis-video-sr-20261121。画面对照与像素数据位于同名 reports 目录。95 个测试版着色器与构建匹配，新 NIS 着色器合计 47464 字节。物理采集卡、Intel 和其他 Radeon 型号的实机验收待补。


### 2026-11-21 AMD VideoSR 画质复审

在 \`codex/amf-nis-video-sr-20261121\` 保留 AMD VideoSR 1.0。SDR 输入转成 FP16 sRGB 码值，缩放后转回线性工作空间。HDR 保持线性 FP16。菜单暂藏 1.1，旧选择在预览、导出和界面解析为 1.0。修复 AMF 成功后清空失败归属的问题。

使用 Radeon 核显、驱动 32.0.21042.62、AMF 1.4.37.0，把同一张原生 1440p 图下采样后做 2× 和 4×。DX12 的三种 FP16 值域试验中，1.1 的最好 PSNR 约 31.23/27.78 dB，BGRA8 和 RGBA8 同样有伪影。DX11 的 FFmpeg 1.1 对照为 41.72/35.73 dB。用 FFmpeg 强制派生 DX12 时，滤镜仍初始化 DX11，不能用作独立 DX12 结果。1.0 的显式 sRGB 相比原线性为 41.31/35.67 对 40.98/35.48 dB。4× 加线性预放大后 1.0 的 PSNR 更低，采用直缩放。

实程序 1.0 截图的 PSNR 为 41.25/35.65 dB，边缘差 RMSE 2.63/3.71。NIS 为 39.93/35.11 dB，边缘差 RMSE 2.44/3.50。指标反映该帧的还原与锐化取舍。GPU 回归另外对已知图形断言 PSNR 和边缘指标，2×、4× 达 46.24/44.03 dB，P010、双超分及旧选择映射通过。RTX 5070 的 NIS、设置 292 项、效果链和实程序 2×/4× 截图均通过。首次报告脚本失败于 NumPy 数字序列化，FFmpeg 首轮漏下载 GPU 帧，修正后重跑。图和完整表见 \`E:/项目/Veyra/reports/codex-batch-review-20261121\`。构建目标 \`veyra_qml_ui veyra_color_grade_gpu_tests veyra_video_ai_settings_tests veyra_effect_chain_tests\`，日志在 \`E:/项目/Veyra/logs/codex-amf-nis-video-sr-20261121/build-20261121-232922\`。AMD 独显、多种真实动态素材与长时性能待测。

## 2026-11-20 T900 原速采集稳帧与 HDR 角标

从已发行 2.2.0 对应的 main eb5fd6d0 开隔离树。原速无补帧采集同时满足稳定设备时间戳和明显到帧抖动后，按跟踪后的源时钟调度真实帧。沿用现有两批呈现队列和原始媒体时间戳，最大额外持有为半帧或 8 ms 中较小者。断点和掉帧重新建锚。无补帧的手动 60→30 保留原帧网格。补帧模式仍过滤短暂重复画面，避免把相同画面作为插值对。采集角标使用图实际采用的输入色彩，首帧或输入格式变动时显示。

MCS 4K-T900 实卡 A/B 在用户断开正式版采集后进行。同一个测试引擎分别使用旧到帧即送和新调度，各测 19 秒。输入 2560×1440 NV12 59.94～60 FPS、DirectShow 格式 24、原 Line In，NR、SR、补帧、去重及 60→30 均关闭。两组每秒提交中位数 60 FPS、捕获丢帧计数为 0。对末尾十秒逐帧配对，提交间隔 P99 为 21.238→16.911 ms，1% Low 为 47.084→59.134 FPS。回调至提交 P95 为 0.885→5.587 ms。最长提交间隔为 24.24→17.88 ms。以 run-pacing.py --physical --idle-veyra --label t900 --seconds 19 和 analyze-physical-pacing.py 生成 t900-frame-intervals-ab.csv。实卡测试位于软件提交层。驱动的最小缓冲模式实际请求 1 个，仍返回 10 个。测试结束后释放设备。

Windows Release 构建由 scripts/acceptance/build-recording-handoff.py --task codex-capture-cadence-220-20261120 --label 2.2.0-capture-test 完成，2 个并行编译任务，初次 364.6 秒，8 个目标。着色器 91 个逐 SHA 核对。362 项时序断言通过，覆盖稳定 30/60/120、抖动、断点以及 60→30 开关补帧。断言夹具先误用了低于目标抖动的输入，后改用根据实卡节奏构造的相邻长短间隔。用两个历史实卡回放各 1455 帧，经新调度代码重算提交时刻后稳态低帧 47.02→59.68 / 47.08→59.53 FPS，额外等待中位数 4.70 / 4.66 ms。另用实际引擎复跑高抖动合成输入，送帧均为 60 FPS，低帧中位数 34.28→39.49 FPS。

采集回放与正式 Qt 入口分别验证 HDR10、HLG、SDR 标签。HLG 测试片初版色彩标签未写入，明确写入 HEVC VUI 并用 ffprobe 核对后复测。采集色彩合同、D3D12 缩放、YUY2 图到呈现、VFG 时序 GPU 检查通过。Claude 报告的人物发斑只有手机拍屏，未在同源缩放对照复现。120 Hz 窗口合成的上屏节奏和报告的原 Elgato 硬件尚未复测。

工作目录和输出位于 E:/项目/Veyra/{worktrees,build,tests,logs,reports,tmp}/codex-capture-cadence-220-20261120。测试入口为 tests/codex-capture-cadence-220-20261120/启动采集稳帧测试.cmd，使用独立配置、日志和 Qt 缓存。程序直接复用 2.2.0 的运行库并同步本次着色器。

## 2026-11-21 Elgato 4K60 Pro MK.2 本机监听入口

现场两份日志中，veyra-qml.old(4).log 记录了本机监听开/关，最后一次操作为关闭。旧日志中另有一段独立音频设备绑定失败。veyra-qml(35).log 的 6 次启动均读取 enabled=false，8 次 PCM ConnectDirect 和 8 次 Run 均成功。最后一次输入为 48 kHz / 16-bit / 双声道，音频处理连续推进到 17:57:20 UTC，期间检查过 1 MiB 输入。日志证明有样本流入，未记录游戏实际波形振幅。代码在监听关闭时将本机输出增益置零，默认值为开启，沿用用户保存的值。

发现专业模式的声音按钮在采集时隐藏，极简的音轨列表为空时也没有音频设置操作。两处共用 PlayerAudioMenu，采集时显示音频入口及监听开关，关闭时图标高亮。节点模式的输出卡增加同一偏好的开关。用户可在当前 2.2.0 的「专业模式 → 声音 → 本机音频监听」立即切换。录制取声在本机监听增益之前，切换监听独立于录制与即时回放，也无需断开采集。

基于 main eb5fd6d0 的独立分支 codex/elgato-monitor-control-20261121。只更换 QML 和翻译目录来源路径，复用经过验证的 2.2.0 程序及运行组件。命令 py -3.11 -X utf8 -B -I stage.py / product-test.py / quick-regression.py 从同名 tmp 路径运行，日志在 E:/项目/Veyra/logs/codex-elgato-monitor-control-20261121。Qt Quick 242 通过、0 失败、1 可选栅格截图跳过；独立音频菜单 3 个用例及初始化、退出通过。实际应用以模拟的无音轨采集视图验证专业和极简两处入口，调用真实桥接配置，日志显示 false→true→false→true，重启读回 true，并验证普通文件音轨及 WASAPI 渲染开始。首轮夹具找错极简独立窗口，第二轮受累加日志误判，已改用正确窗口和每次单独日志。全量 Quick Test 曾漏放 qml-tests，补齐后通过。3172 条词库校验通过，91 个着色器与发行构建逐项匹配。

本地入口 E:/项目/Veyra/tests/codex-elgato-monitor-control-20261121/启动采集监听测试.cmd。现场 Elgato 听感需实卡复核。

## 2026-11-21 播放列表清空历史

从 `main eb5fd6d0` 建立 `codex/playlist-clear-history-20261121`。播放列表右下角新增「清空历史」。确认后清空首页共用的最近播放记录并保存到 `ui-session.v1`。历史为空时按钮置灰。保存失败时恢复显示并提示错误。确认框接管 Escape、Delete 和 Enter，避免确认期间误关窗口、移除项目或触发播放。

使用 `scripts/acceptance/build-recording-handoff.py --task codex-playlist-clear-history-20261121 --label 2.2.0-playlist-history-test --jobs 2`。依赖沿用已验证的 FFmpeg、Chiaki、libdovi 与 SDK 配置。引擎构建 255.3 秒，播放器及三个测试目标追加构建 115.1 秒。播放列表窗口 34 项、Qt Quick 238 项、语言和九语词库完整性检查通过。窗口测试覆盖 420×320 最小尺寸、取消、写入失败、清空后重读以及队列和文件保留。

实测应用以法语私有配置载入两条历史与一项队列，通过播放列表确认后历史为 0，重启后按钮保持置灰，队列文件逐字节相同。测试版逐哈希核对 91 个着色器，并从独立启动入口成功打开、正常退出。产物与证据见 `E:/项目/Veyra/{build,logs,tests,tmp}/codex-playlist-clear-history-20261121`。手测入口为测试目录的 `启动播放历史测试.cmd`。测试使用私有配置与媒体夹具。

## 2026-11-22 GitHub 社区 PR 与问题交接

在 `codex/github-prs-20261122` 以 `nrvideo/main` 的 `c6633121` 为基线，逐个核验交接锁定的 17 个 PR head，再用 `git merge --no-ff` 合入。整合采集启动与看门狗、固定刷新撕裂诊断、HUD 保护和两档 60→30。保留旧版可读的预设和会话，RIFE、HUD 和原版半速的组合使用独立 v25/v20 文件。HDMI 码流直通默认关闭，两侧背景默认黑色，PSN 指南优先列 chiaki-ng。

USB 采集同图音频启动失败可退回纯视频，连续两次重开无帧时释放设备后最后重试。补齐 DirectShow 状态、Windows PnP 接口时间和原始 HRESULT。MJPEG 手动范围贯穿渲染。AMD 光流从源尺寸计算，FSR 校验尺寸并记录资源诊断，RX 7000 NR 后台初始化。Ada VFG 中档故障可降档并缓存，Xbox 软解随真实源尺寸。补齐 Ctrl+V 聚焦、隔行场频、HTTP MKV/WebM 内封字幕和关闭补帧时的预设匹配。RIFE 缺组件时菜单显示 `runtime/rife` 并拒绝启用。

`scripts/acceptance/build-recording-handoff.py --task codex-github-prs-20261122 --jobs 2` 使用同任务工作树、依赖和构建目录。集成构建 31 个目标通过，后续增量构建覆盖 Qt、采集、字幕、HDR、VFG 及 RIFE 界面检查。编译记录中可见修复的 FFmpeg 导入路径和 NASM 包含路径。FFmpeg n9.0.1 重编并核对 256-slice 与参考帧池补丁，CI overlay 追加第三处补丁及哈希。对应源码随本机交付记录保存。CI 工作流只做本地核验。

验收包括 245 项 Qt Quick、九语词库、102 项 Chiaki CTest、4 MiB UDP 和加密反馈回环、21 项核心回归、1,048,576 样本半速对拍零差异。AMD 核显通过 HDR10 + SMAA + FSR + 半尺寸光流 + FRC，呈现 12 个生成帧。4K AMD 光流 12 个有效样本的 P95 为原尺寸 19.49 ms、半尺寸 4.41 ms。RTX 5070 的 VFG 注入通过降档、重启和同进程切到 DLSS，冷切换曾进入约 12 秒的 PTX JIT。合成 MJPEG 的自动/有限范围黑位为 16/0。Xbox 软件解码夹具 1440p60 通过。无 RIFE 运行库的 Qt bridge 检查通过。短字幕夹具改用确定的门控和最终字幕断言，保留原渐进加载测试。 初次沿用 2.2.0 Qt 部署时缺少带鱼屏背景的 QtCore 与 QtQuick.Dialogs 模块，主界面未加载。按正式打包的 windeployqt 参数部署后，私有目录的最终应用正常启动、关闭。发布打包和 CI 均检查这两块 QML 模块。试运行生成的 Qt 缓存已移至本任务 E 盘临时目录。

输出目录为 `E:/项目/Veyra/{build,logs,tests,tmp,reports}/codex-github-prs-20261122`。逐项状态、失败与复测记录见 [整合与验收](<E:/项目/Veyra/reports/codex-github-prs-20261122/INTEGRATION.md>)。本机使用私有配置与夹具。实体 USB 设备、PS5、Xbox、RTX 40 和 RX 7000 独显仍缺现场验证。#47 的 Bob 底部绿线缺报告者片源，裁切边界已核验。单长 GOP MPEG-TS 在 EOF 后重定位未通过。

## 2026-11-21 DirectShow 采集时钟失败诊断

按用户选定的采集失败报告「程序侧建议」第 4 条，在 `codex/capture-busy-status-20261120` 的 `4138b97b` 上补齐诊断。创建系统时钟、查询 `IMediaFilter` 或调用 `SetSyncSource` 失败后，`[capture-clock]` 记录具体调用和原始 HRESULT。现有采集失败提示显示 `DirectShow clock` 阶段和相同错误码。保留时钟选择、原有调用顺序和失败清理。

`scripts/acceptance/build-recording-handoff.py --task codex-capture-clock-20261121 --build-dir E:/项目/Veyra/build/codex-capture-exit-20261121 --label 2.2.0-capture-exit-test --jobs 2` 构建播放器、采集启动测试和语言测试，10.3 秒通过。私有夹具编译实际时钟分支，模拟三处失败返回，核对日志、界面错误阶段与短路行为。正常设置时钟、成功但非零的 HRESULT、内嵌音频使用设备时钟三个对照也通过，共 6 项。采集启动回归 9 项、UI 语言测试及 3189 条词库的九语完整性检查通过。

构建回执和测例结果位于 `E:/项目/Veyra/logs/codex-capture-clock-20261121`，夹具脚本位于 `tmp/codex-capture-clock-20261121/check-clock.py`。夹具未连接实体采集卡。现场哪一次调用失败仍待修订版日志确认。

## 2026-11-21 采集占用审查修订

在 `codex/capture-busy-status-20261120` 的 `ec187cfd` 上补齐交接审查。配置互斥量无法创建或等待时，已核实的活跃实例仍走原有唤起与退出确认。查无活跃实例时继续启动，日志记录 Windows 错误码。安装根目录的运行锁仍负责协调启动、更新和卸载。遇到 `0x800705AA` 或 `0x800700AA` 时，采集失败提示可显示另一个 Veyra 的 PID，并注明可能占用。输入帧率或时间线提示优先时，状态详情也列出实际补帧降档。在线更新仅替换版本目录，需下载完整安装包或便携包才能更新根启动器并获得新版恢复提示。见 [下一版发布说明](NEXT_RELEASE_NOTES.md)。

`scripts/acceptance/build-recording-handoff.py --task codex-capture-review-20261121 --build-dir E:/项目/Veyra/build/codex-capture-exit-20261121 --label 2.2.0-capture-exit-test --jobs 2` 构建播放器、根启动器及六个相关测试目标，77.4 秒通过。用同名事件制造 `CreateMutexW` 错误 6，直接和根启动器两种入口都成功播放私有视频。真实测试夹具进程验证两种 HRESULT 的动态 PID 和其他错误码的原有行为。17 项既有 Windows 原生回归通过，覆盖启动切换、根锁与进程退出等待。Qt Quick 279 项和 UI 合同、配置迁移及九语词库检查通过。

本轮输出在 `E:/项目/Veyra/{logs,tests,tmp,reports}/codex-capture-review-20261121`，构建回执为 `logs/codex-capture-review-20261121/build-20261121-040346/receipt.json`。使用私有配置和模拟占用验证。#182 的实际采集卡及旧版驱动组合仍待现场复测。

## 2026-11-21 采集进程迟迟未退出时的启动恢复

继续在 `codex/capture-busy-status-20261120` 的 `260f562a` 上处理 [#182](https://github.com/Likely7/Veyra-NRVideo/issues/182)。报告描述的是已经没有响应但进程仍持有采集设备的场景。Windows 的结束操作可能要等设备 I/O 完成。报告和本机测试都不足以确定具体驱动。

启动前在配置目录记录 PID、进程创建时间和转储目录，窗口可用后更新状态。播放器和安装启动器都核对进程句柄。旧进程已打开过窗口且只剩零或一个线程时，窗口消失或连续三秒无响应会进入退出提示。并发恢复由互斥量串行化。用户确认结束后，仅在进程句柄已发出退出信号时重开。等待五秒仍未退出时，记录该次退出请求，后续启动仍会提示同一进程。匹配 PID 且时间属于本次进程的非空看门狗转储随提示列出。

验证使用私有配置与无采集设备的 Windows 进程。等待测试实测 5015 ms，覆盖已退出、仍存活和请求被拒后的结果。原生回归覆盖真实的单线程测试进程、窗口消失、互斥量被放弃、PID 创建时间不符、安装启动器及普通冷启动。Windows 最初给测试进程保留了额外的加载线程，测试先等线程真实回到一个再触发。产品、启动器和相关测试用 `build-recording-handoff.py --task codex-capture-exit-20261121 --label 2.2.0-capture-exit-test --jobs 2` 构建。Qt Quick 279 项及九语词条检查通过。

输出位于 `E:/项目/Veyra/{build,logs,tests,tmp,reports}/codex-capture-exit-20261121`。手工入口为测试目录的 `启动采集退出恢复测试.cmd`，证据见同任务 `reports/FINAL.json`。无窗口身份确认依赖旧进程先写出的配置记录。安装包需要更新根启动器才能提供同样的启动恢复提示。#182 的实际采集卡、显卡和驱动组合尚待现场验证。

## 2026-11-20 采集占用诊断、重复启动与帧率状态提示

基于主线 2.2.0 的 `eb5fd6d0`，在 `codex/capture-busy-status-20261120` 接手 Claude 的两项排查。带 PID 的日志代表主日志打开失败。现在仅在退到 PID 日志时通过 Restart Manager 记录文件持有进程及 Veyra 身份。核实同安装的旧 Veyra 持有主日志时，默认配置跳过启动自动恢复采集。手动操作仍可用。

播放器在创建引擎前以规范化配置目录取得单实例锁。重复启动恢复既有窗口，媒体和浏览器协议请求也交给该窗口处理。安装及便携启动器保留安装锁，持锁时联系对应配置的窗口。确认为同一可执行文件且窗口重复超时后，用户可选择结束该进程并重开。采集设备预约覆盖格式协商到关闭，匹配同一路径的其他 Veyra 会话会收到独立提示。驱动和 DirectShow 格式错误按实际 HRESULT 提示并带上阶段，`0x800705AA` 归为驱动报告系统资源不足。

保留现有帧率判定条件。专业模式状态灯为采集卡输入不足和补帧调度降档提供短建议和悬停说明。说明优先换行，详细指标可在悬停框中查看。补齐九语提示与错误文案，修正原有状态译文。Windows 版本根启动器随完整安装包或便携包更新，旧版内更新只更换版本目录中的文件。

使用 `scripts/acceptance/build-recording-handoff.py --task codex-capture-busy-status-20261120 --label 2.2.0-capture-status-test --jobs 2` 构建播放器、启动器和七个相关测试目标。原生复测发现安装入口原先在更新锁处直接退出，补上锁内窗口转交后通过。共享模块去除了 FFmpeg 头文件依赖，解决 MSVC 把依赖头警告当错误的构建失败。Qt Quick 279 项通过，含两种宽度、九种语言与两条状态的 36 个悬停布局用例。采集启动回归 9 项、DirectShow 格式发现 24 项、采集能力 25 项通过。另通过 UI 合同、语言、配置迁移测试和 `scripts/i18n/extract.py --check`。

产物在 `E:/项目/Veyra/{build,logs,tests,tmp,reports}/codex-capture-busy-status-20261120`，手工入口为同任务测试目录的 `启动采集与状态提示测试.cmd`。原生测试使用独立配置、测试文件和可控的窗口阻塞。真实占用的采集卡、USB 带宽不足和 4K 高负载的现场触发仍需在对应硬件复测。完整命令、样本与证据见 `reports/codex-capture-busy-status-20261120/FINAL.json`。

## 2026-11-21 固定刷新送显时序提示

从本地 `main` 的 `eb5fd6d0` 建立 `codex/tearing-diagnostics-20261121`。沿用每秒 DXGI 帧统计。在固定刷新计数正常、自动或垂直同步档下，连续观测至少 5 秒、中位数均低于 1 ms 且累计至少 30 个样本时，每次播放或采集会话最多提示一次。丢失计数、换屏、切档和显示状态变化会重新累计。可变刷新正在跟随或当前显示模式有可变刷新能力时跳过，避免把可变刷新下自然偏短的送显时间误报为撕裂。提示表述为可能的送显时序问题，记录本身无法确认驱动覆盖或屏幕撕裂。启动时后台读取全局及 Veyra 程序配置的 VSYNCMODE。沿用原有 DXGI 交换链标志。驱动读数使用 [NVIDIA 定义](https://github.com/NVIDIA/nvapi/blob/main/NvApiDriverSettings.h)，交换链行为见 [DXGI 可变刷新文档](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/variable-refresh-rate-displays)。

复算现场 4K 120 Hz 固定刷新日志，自动档无遮挡送显 P50 为 0.24 ms，被菜单覆盖时为 10.25 ms。回放 488 个统计窗口，包含无样本的时间段。检测器只触发一次，累计 5.021 秒、51 个样本，最后一个窗口 P50 为 0.151 ms。`scripts/acceptance/build-recording-handoff.py --task codex-tearing-diagnostics-20261121 --label 2.2.0-display-diagnostics-test --jobs 2` 最后五目标 143.4 秒通过。检测器 14 项、Qt Quick 238 项、异步显示查询和九语词库检查全部通过。

本机以独立配置播放移动画面，NVIDIA 全局读数为应用控制，Veyra 无独立驱动配置。320.002 Hz 显示器报告可请求 VRR。私有配置打开可变刷新后，Veyra 记录 `vrrSync=true` 并以 `Present(1,0)` 送显。驱动仍报告 `active=false`，两次播放均无撕裂提示。PresentMon 启动 ETW 会话时被 Windows 拒绝，需要管理员或 Performance Log Users 权限。本轮保留只读诊断，驱动强制关闭垂直同步的实机对照未执行。

产物位于 `E:/项目/Veyra/{build,logs,tests,tmp,reports}/codex-tearing-diagnostics-20261121`。日志 `replay-and-policy.txt`、`monitor-evidence.json` 和 `monitor-vrr-request.json` 分别记录固定刷新回放、本机默认配置及私有 VRR 配置。构建回执为 `logs/codex-tearing-diagnostics-20261121/build-20261121-040516/receipt.json`。启动入口为 `tests/codex-tearing-diagnostics-20261121/启动送显诊断测试.cmd`。

## 2026-11-20 Veyra 2.2.0 正式发行

用户授权向 Likely7/Veyra-NRVideo 发布 2.2.0、精简 README 并把完整更新和已有对比图放在 Release。安装器分支 7ecb5d1d 合入发行树，WORKLOG 的追加冲突保留两边记录。运行程序、QML、着色器及依赖构建使用主线 41d1aeb6，其中生产源码与 ecbe0543 一致。从已验证配置重用依赖参数，只加入正式 Ed25519 验签公钥及关闭回环测试。命令入口为 `scripts/acceptance/build-recording-handoff.py --task codex-release-2.2.0-20261120 --label 2.2.0 --jobs 2 --reconfigure`，8 个目标 374.0 秒通过，回执在同任务 `logs/build-20261120-055915`。

发行私钥采用加密 PEM，密码由当前 Windows 用户 DPAPI 保护，位于 E 盘的专用签名档案目录。只分发公钥与签名清单。本机代码签名证书库没有可用证书，Windows 安装器未做 Authenticode。两版均以 2.1.9 已公开虚拟摄像机包的运行资产为身份对照，保留启动音乐授权、补丁 FFmpeg 和分版限制，libdovi 使用固定源码的本地构建。对应源码提供精确 Chiaki 0001–0004 补丁及 stage、libdovi、RX7000 网络源码，其他固定依赖见 [构建记录](BUILD_2.2.0.md)。

本轮产物位于 `E:/项目/Veyra/{releases,reports,logs,tests,tmp}/codex-release-2.2.0-20261120`。发布前核对包的载荷哈希、翻译和更新回归、安装与启动、两标签和草稿资产。命令结果、失败与重试、GitHub 服务端摘要及匿名入口验证以同任务 `FINAL.json` 为准。[完整更新和对比图](RELEASE_NOTES_2.2.0.md)。

## 2026-11-19 Veyra 2.2.0 Windows 安装向导

从本地 main `613200bc` 建立 `codex/windows-installer-20261119`。采用 Inno Setup 7.1.1 x64，安装器使用 Veyra 现有日落背景、字标、图标及 10 种向导语言。当前用户安装，可浏览目录，桌面快捷方式默认不选，开始菜单和 Windows 已安装的应用都有卸载入口。安装目录的 `Veyra.exe` 启动现有版本布局。配置、LUT 和根目录里的其他用户文件归用户保留，卸载移除安装器自己的程序及更新目录。说明见 [Windows 安装包](WINDOWS_INSTALLER.md)。

用 `scripts/acceptance/build-recording-handoff.py --label 2.2.0 --jobs 2` 编译 `veyra_qml_ui`、`veyra_portable_launcher` 和 `veyra_update_worker`。首次末步因 MSVC 将 Qt 和导入库响应文件路径按 ANSI 解读而失败。核对 12 项 Qt 链接库是同一实体后，通过已有的 Qt 兼容入口及构建目录的相对 FFmpeg 导入库路径完成原对象链接。`tmp/.../relink-product.py` 和 `logs/.../product-qt-compat-link.log` 保留实际命令。EXE 数字产品版本为 2.2.0，包含当前主线的专业模式默认入口。

验证 Inno Setup 官方下载的 SHA-256 及 Pyrsys B.V. Authenticode。用封存的 2.1.9 虚拟摄像机附加包清单核对供体。NVIDIA 保留已发布的 VFG 和 VSR 运行库，AMD 保留已发布的 RDNA 3 worker。复用补丁 FFmpeg、显卡运行库、BGM 及对应许可证，使用当次 2.2.0 QML、shader、libdovi 和双架构虚拟摄像机组件。只从清单选择载荷。命令为 `scripts/package-windows-installer.py --stage <GPU-stage> --build <product> --iscc <ISCC> --output <artifacts> --work-dir <tmp> --log <编译日志> --local-test`。

实际向导核对了深色日落页、中文含空格目录和勾选桌面快捷方式后的安装摘要。首次安装成功播放，但卸载条目的条件在安装时求值，导致更新目录被漏掉。改为在卸载开始记录目录归属，在卸载后清理对应的程序目录和更新缓存。最终两个成品分别向自选 E 盘目录实际安装、逐文件验证 1711／2335 个条目、用根启动器播放，以及运行自带卸载程序。NVIDIA 勾选、AMD 取消桌面快捷方式，核对了链接目标与卸载后清除。两者均保留配置、LUT 和自建根目录文件。NVIDIA 另测运行锁拦截卸载，以及清理更新目录中的目录连接时外部目标文件保留。使用小型载荷复测修复安装、版本升级及旧版降级拒绝，实际成品也拒绝覆盖便携目录。

构建、日志、测试和临时文件在 `E:/项目/Veyra/{build,logs,tests,tmp}/codex-windows-installer-20261119`。首次播放生成的 93 个 Qt 缓存文件已移到任务临时目录，最终测试使用专用缓存根。初版安装器移到 `tmp/.../before-uninstall-fix`。最终两个 EXE、SHA256 清单见 `test-packages/codex-windows-installer-20261119/已验证`，大小 723685552、618202510 字节。正式发布签名公钥及 Authenticode 未配置。验证范围是本机 Windows 的向导、安装、文件播放和卸载。

## 2026-11-20 构建 Veyra 2.2.0

从干净的本地 `main` 提交 `ecbe0543` 全量构建 Windows x64 2.2.0，MSVC/Ninja 并发 2，成功用时 324.4 秒。命令为 `py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-build-2.2.0-20261120 --root <main工作树> --build-dir <同任务build/product> --label 2.2.0 --jobs 2 --reconfigure` 加任务的已核验依赖和目标。第一次配置时 pkg-config 误解码含中文的 json-c 前缀，在新输出目录通过已有 ASCII junction 引用同一份 E 盘依赖后通过。日志在同名任务的 `build-20261120-010302` 和 `build-20261120-010425`。使用 `FileVersionRaw` 核对两份安装程序的 2.2.0.0，避开字符串版本字段的尾部填充。

沿用安装器提交 `7ecb5d1d` 的 Inno 模板，用 `package-windows-installer.py --local-test` 生成未签名 NVIDIA、AMD 安装包。重新组装本次程序、QML、91 个着色器、32/64 位虚拟摄像机组件与对应安装器。逐文件核对既有分版运行组件和 patched FFmpeg。实时翻译模型与 CPU 运行库仍由应用内按需下载。安装程序和校验和在 `E:/项目/Veyra/test-packages/codex-build-2.2.0-20261120`，详细回执在同任务 `reports/FINAL.json`。

本次原生构建复测 Qt Quick 238 项、更新检测 29 项、语言目录、实时翻译测试字幕和 DirectShow 暂停队列通过。NVIDIA 私有目录逐哈希核对 1712 个载荷条目，播放器成功启动、打开翻译面板并播放测试片。AMD 安装实测 30.3 秒，核对 2336 个载荷条目，播放及翻译面板通过，卸载并核对注册项清除。显卡平台为 RTX 5070，AMD 专属 GPU 路径和真实语音识别未在本轮验收。临时打包阶段与测试夹具保留在 E 盘任务目录，工具自动审查拒绝了本轮递归清理命令。

## 2026-11-20 社区 PR 整合与实时翻译

锁定 GitHub 24 个开放 PR 的提交。19 个修复与功能合入，#202 采用生成文件清理部分。#176 的构建工作流、#198 的 MFG 共用解析、#199 历史清理和 #201 旧 Win32 删除留待专项。逐项决定在 `E:/项目/Veyra/reports/codex-pr-integration-20261120/PR-审查.md`，固定提交见同目录 `pinned-prs.json`。

#203 改用独立 Windows UI Automation 读取进程和现有原生字幕层。翻译开关默认关闭，支持本机 Qwen2.5 1.5B Q4、自定义 OpenAI 兼容接口和 MyMemory。模型和 CPU 推理程序由用户点击下载，共 1,142,252,715 字节，写入私有用户目录前校验 SHA-256。与上一版构建对比，15 个变更的程序、QML 及摄像机组件按相同 ZIP 参数增加 58,592 字节。数据在同目录 `package-size-delta.json`。本地模型下载、取消与再下载已测试。新环境首次下载用时 88.23 秒，测试字幕到首个本地译文约 1.78 秒。用测试接口复测了自定义 API、暂停/切源和 Key 不落盘。

隔离工作树为 `E:/项目/Veyra/worktrees/pr-integration-20261120`。用 `build-recording-handoff.py --task codex-pr-integration-20261120 --label 2.2.0 --jobs 2` 完成 Windows x64 20 个目标构建。PS5 串流使用独立 Chiaki 阶段，精确验过 0001–0004。新阶段首次编译的 nanopb 找不到 `protoc`，用仅对子进程生效的 PATH 指向已有工具后通过。修正了 Winsock/COM 头文件顺序和播放列表测试名重合。首轮字幕用例的 11 KB 夹具太小，扫描结果覆盖早期元数据通知，改用长素材验证中断和渐进加载。最终构建回执见 `build-20261120-005015` 与 `build-20261120-005411`。

17 组回归通过，包括 Qt Quick 238 通过、0 失败、0 跳过，Moonlight 协议 135 项、虚拟摄像机 RTX 5070 GPU 523 项、真实 DirectShow 暂停队列重开、字幕/配置、扳机和导出时间线。追加导出回归用独立 D3D12 测试设备触发两段续跑，再制造目标名冲突。原目标文件保留，FFprobe 可读取拼接后的 68 帧，另起导出后旧段和拼接文件仍在。中英德的实际程序翻译窗口开启成功，3172 条词库无缺项或占位符错误。原生 Windows 字幕读取进程已验证私有管道和退出。实机语音识别、PS5/Xbox 设备反馈和其他 GPU 暂无本轮证据。

本轮构建、脚本、测试素材和日志位于 `E:/项目/Veyra/{build,tmp,tests,logs,reports}/codex-pr-integration-20261120`。移除了重复下载的模型探测文件，验收配置和哈希证据保留。

## 2026-11-19 全界面回归与更新镜像

实际程序巡检复现 720×260 窗口里的首页入口、设置导航和专业模式操作条越界，以及 360 像素宽极简窗口内的固定宽度对话框裁切。修复后首页在矮窗口优先保留来源按钮并可滚动，设置两列分别滚动，共用对话框保留标题和操作按钮。专业模式保留预览空间，节点画布与「添加节点」维持可操作区。VFG 短名称在不同字体下保持单行，完整质量和显卡说明在菜单中。新手引导退出按钮的辅助名称以及首页引导目标的滚动也已修正。

首轮用了 11 月 18 日的测试执行器，旧桥接夹具缺少屏幕裁切属性，报 230 通过及 1 失败。用与当前测试接口一致的执行器确认原有 231 条通过。编译当前 `veyra_qml_quick_tests` 跑全套，增加矮窗对话框及 VFG 菜单回归后为 237 通过、0 失败、0 跳过。主窗口引导通过 1280×800、900×480、720×260 三档及取消复查。原生 UI 合同的 384 组几何检查、29 条更新检查回归、改动 QML 解析和 3113 条词库校验通过。

用 `run-tour.py` 在私有配置中启动 2.2.0 实际程序。覆盖首页、极简、专业列表、节点、导出和设置，专业模式五个页签、设置十一栏、十个弹窗、采集帮助、引导和全屏 Home 面板。测试片打开、暂停、定位至 7 秒和恢复均有原生状态记录。实测尺寸含 720×260、1707×900 及 360 像素宽极简窗口。截图和观测结果在 `E:/项目/Veyra/tests/codex-ui-regression-20261119`，命令和夹具在同名 `tmp`。打开实机采集、PS5 配对和串流属于硬件验收。本轮单独检查界面，PS5 截图复测使用空账号状态。

最终构建以中文、德语、俄语、日语实跑，每种语言 51 个检查点。覆盖软件绘制、D3D12 绘制及 100%、125%、150% 缩放。四次验收的 QML 错误为零。首次日语运行遇到 Windows 剪贴板占用重试，单独重跑通过。回执为 `prod-zh`、`prod-de`、`prod-ru`、`prod-ja-isolated` 各自的 `observations.json`。

「设置 → 关于 → 下载线路」增加 GH-Proxy 与 GHFast。默认 GitHub 直连，保存所选线路。GH-Proxy 检查版本并下载，GHFast 用 GitHub API 检查版本并代理下载。镜像失败回退一次，下载清单和二进制仍按原有 Ed25519、大小、SHA-256 和包型验证。两处公共镜像取回 v2.1.9 正式 NVIDIA 包的首 1 MiB 与直连一致，校验文件全量一致。数据在 `reports/codex-ui-regression-20261119/mirror-probe.json`。该次资料只证明本机连接及样本一致。

第一次回环升级中，签名和下载通过后有四个较深路径出现 `invalid-package-layout`，同一 NVIDIA 包在较短目录完成升级。修正更新程序遍历 Qt 文件时的 Windows 路径长度处理，保留目录和文件检查。使用测试密钥签署 2.2.0→2.2.1 回环资产。正式构建回到 2.2.0，`portable-update-trust.json` 中关闭回环并留待配置正式公钥。同名任务的 `logs` 有构建回执、首次失败、回归和打包日志。

长路径复测七项通过。直连、GH-Proxy、GHFast、镜像返回 503 以及镜像 ZIP 被改后改走直连均完成升级。两条线路均提供错误签名时未请求包，均提供损坏 ZIP 时未切换版本。直接升级用例还确认配置及 LUT 保留，并复测启动回退。请求和版本记录在同名 `reports/SIGNED_UPDATE_TESTS.json`。

本地 main 的应用提交为 `c215d8af`，更新程序长路径补丁为 `60fe4940`。用 `build-recording-handoff.py` 构建 2.2.0 后用既有 Inno 方案生成 NVIDIA 和 AMD 本地包。两包均校验 91 个与本次构建相同的着色器。AMD 包独立目录安装、2335 个载荷文件逐项哈希、合成素材播放、从 GH-Proxy 查询正式版本和卸载均通过。NVIDIA 保留供当前用户自测。包和校验和在 `E:/项目/Veyra/test-packages/codex-ui-regression-20261119/界面与更新修复`。

## 2026-11-19 专业模式底栏与补帧菜单

专业模式底栏的宽度比例原来写在 `Layout.preferredWidth` 中，Qt 布局把这些值当作像素。加入 192 像素「信号」卡最小宽度后，同一排的宽度权重失衡。改用 210、300、230 像素的初始宽度，窗口缩小时按可用空间伸缩。用模拟采集数据渲染实际 QML，1707 像素窗口中的三卡宽度由 1256、9、8 像素恢复到 361、516、396 像素。窗口宽度 720 至 1920 像素、检查器拖宽、窄窗口隐藏信号卡和全屏切换均通过。

专业列表和节点检查器的补帧选择器收起时显示短名称。VFG 保留金色皇冠，ANR 保留红色，完整质量标注、显卡和可用性说明位于下拉菜单。同宽复测 VFG 按钮从 84 像素高恢复到 30 像素，并检查选择操作、禁用提示和总开关状态。现有 `tst_menu_layout` 14 条和 `tst_telemetry` 6 条通过，`qmlformat` 解析与词库检查通过。夹具渲染及日志在 `E:/项目/Veyra/{tmp,tests,logs}/codex-pro-meters-20261119`。

本地 2.2.0 修复安装包以已校验的 613200bc 原生程序和组件为基础，随包四个 QML/JS 文件取自 0d3d103d。使用 `package-windows-installer.py --local-test` 校验 NVIDIA、AMD 两种清单并通过 Inno Setup 压缩。两个未签名修复包和 SHA-256 在 `E:/项目/Veyra/test-packages/codex-pro-meters-20261119/界面修复`。

用 `verify-repair.py` 在独立目录安装原 AMD 包，再覆装本次修复包。2335 个安装文件的大小及 SHA-256 与清单一致，活动版本、模拟用户 LUT 保留。以安装目录里的 QML 跑缩放和节点菜单用例后，卸载及注册项清理通过。回执为 `logs/codex-pro-meters-20261119/verify-repair.log`。NVIDIA 安装包通过清单和文件校验，正在使用的 NVIDIA 安装未接管，实卡补帧未参与本轮界面验收。

## 2026-11-19 采集卡从首页进入专业模式

手动连接和「继续上次」共用采集卡打开入口。该入口从首页导航到专业模式，跟随已有列表／节点设置。采集对话框仍等配置通过才关闭，页面保留原有的打开顺序与等待时间。已在播放页主动选择布局的用户可以继续使用当前布局。屏幕捕获和主机串流沿用自己的入口。

用现有 Ninja 编译参数和 MSVC `/Zs` 检查 `Capture.cpp`、`RemotePlay.cpp`，两者均通过。Qt 模拟桥接的实际主窗口 5 个场景通过，包括首页首次连接、节点布局、手动极简、无效选择留在对话框和恢复上次采集。改动 QML 解析、`scripts/i18n/extract.py --check` 和 Git 差异检查通过。

通用 `qmltestrunner` 无工程夹具，改用已构建的 `veyra_qml_quick_tests.exe` 加本次 QML 运行全套，230 条通过。屏幕裁切夹具的 1 条断言在本次与基线均为实际 0、预期 0.5。记录在 `E:/项目/Veyra/logs/codex-capture-pro-page-20261119`，主窗口夹具和语法脚本在同名 `tmp`。本轮没有构建主程序或接管实卡。

## 2026-11-19 Veyra 新手引导

在本地 `main` 基线 `02e39e97` 接入确认的 13 步引导。首页左下角可随时开启，从采集卡的设备、分辨率、帧率、像素格式、输入色彩和连接带到专业模式的超分、DLSS 5 神经渲染、RTX Video HDR、补帧、自动去重和耗时。采集帧率优先 60 FPS，四种常见格式中采集原生 HDR10 使用 P010 和 HDR · PQ。自动去重用 A A B B C C → A B C 示意内容判重。

引导跟随实际控件，并接管点击及快捷键。界面临时进入采集页和专业模式，结束时恢复首页及先前的滚动和展开状态。短窗口压缩提示导航，并在引导期间为画质控件腾出滚动空间。减少动画时保留静态高亮。

用现有 Qt 6.8.3 的 `qmltestrunner.exe -input <夹具> -import <main/qml>` 在 offscreen 软件后端测试。完整 QML 主窗口使用空设备模拟桥接，在 1280×800、900×480、720×260 各走完 13 步，并校验取消后正常枚举、去重设置与滚动状态恢复。引导组件回归覆盖遮罩、点高亮不触发底层控件、快捷键、滚轮、重开、缩放和减少动画。现有采集帮助、去重功能的定向回归通过。初测发现小窗口提示覆盖及画质面板可视区被挤满，调整布局后复验通过。

用 `qmlformat --ignore-settings` 解析改动 QML。词库加了 39 条、9 种翻译，`py -3.11 -X utf8 -B scripts/i18n/extract.py --check` 结果为 3110 条、缺失及占位符错误均为 0。原始日志在 `E:/项目/Veyra/logs/codex-onboarding-20261119`，主窗口夹具在同名 `tmp`，截图在同名 `tests`。按用户要求先不构建，原生程序与真采集卡未运行验证。

## 2026-11-19 采集格式与补帧帮助

在「采集卡」弹窗预览之前加入「如何选择采集格式？」。独立文档弹窗离线可读、可滚动，保留采集页选择。顶部先写 NV12、YUY2、RGB、P010 的区别与设置步骤。主机确实送 HDR10 时选择 P010 和 HDR · PQ，指南的三种 SDR 格式用 SDR · 709。

按[用户原帖](https://www.reddit.com/r/GTA6unmoderated/comments/1xy9xff/how_to_properly_use_frame_generation_for_gta_6/)保留 30 帧游戏以 60 帧采集的示例、去重、VFG 档位、超分、三组原帖延迟数据和三类采集卡推荐。原帖延迟作为作者的实测参考，采集规格与直通分开核对。中文源文与九种翻译使用现有词库。

用已安装的 Qt 6.8.3 `qmltestrunner.exe -input <任务 tmp/guide-qmltests> -import <main/qml>` 在 offscreen 软件后端验证。两个用例覆盖实际采集页顶部按钮、设备查询期间可用、弹窗正文顺序、翻页及 Esc、关闭后设置不变、再次打开回顶。6 条通过记录中包含测试初始化与清理，原始结果在 `E:/项目/Veyra/logs/codex-2.2.0-integrated-20261119/capture-guide-qa.log`。另运行 `qmlformat` 语法检查和 `scripts/i18n/extract.py --check`，没有构建、打包或发布软件。

## 2026-11-19 2.2.0 分支合并至本地 main

以原本地 main `af5ec15e` 和上次手测源码 `74e9bf3b` 为基础。合入 Claude 接手整合 `2be802ee`、美乐威 `1edaa7e2` 与便携签名更新 `3b5b34e8`，保留来源祖先。录制设置与桥接同时保留分段和 NVENC 两遍/AQ。按现有主线保留通用网络播放及 Dolby Vision，B 站站点模块继续移除。补齐五种新增语言的 34 条裁切、时移、录制、耗时和更新提示。

早期 Claude 工作树的产品变化以已有主线提交为准。精修光流 `7bacdb02`、回放和麦克风 `6061d901`、低延迟复审 `d4be12d2`、虚拟摄像机 `740534e4`、PS5 SDR `20a75845` 已收录。Lecram、旧 AverMedia 诊断和原生音频驱动原型继续按已有决定隔离。来源工作树与之前的测试程序保留。

检查 `git diff --check`、词库 `scripts/i18n/extract.py --check`、变动 QML 解析与合并提交祖先。证据保存在 `E:/项目/Veyra/reports/codex-2.2.0-integrated-20261119`。本轮按用户要求先不构建或打包，现有手测二进制对应旧提交 `74e9bf3b`。当前 GitHub main 为 `9c0c5352`。

## 2026-11-19 Veyra 2.2.0 本地手测构建

按用户要求从 `codex/capture-and-live-20261119` 的 `329a489a` 构建 2.2.0。CMake 产品版本和程序显示版本均为 2.2.0，PE 数字版本为 2.2.0.0。复用同一源码树的增量目录 `E:/项目/Veyra/build/codex-capture-and-live-20261119/product`，通过 `build-recording-handoff.py --task codex-test-2.2.0-20261119 --label 2.2.0 --jobs 2 --reconfigure` 构建产品及四个回归目标，86.0 秒。EXE SHA256 为 `913f7ce7fa8e9afe1b609040d90ded069554460038b3cfb0596dbe94f3793d1f`。

在新运行目录独立复制前一轮已验的运行组件，同步并逐 SHA 核对 89 个着色器、52 个既有清单条目和 21 个运行 DLL。用户批准的原启动音乐仅放运行目录。用最小 PATH 确认窗口标题、普通有声文件冷启动及 RTP／UDP 两种有声组播输入。时序合同 351 项、采集合同 296 项和 i18n 检查通过。暂存脚本初次的最小 PATH 缺 Windows PowerShell，补充子进程路径后通过。组播脚本初次打印 PowerShell 转义错误，修正后两种组播均使用活动网卡地址通过。

启动器、有声素材、组播发送器和逐项手测清单位于 `E:/项目/Veyra/tests/codex-test-2.2.0-20261119`，使用任务专用配置。构建、实验和回执在对应的 `logs`、`tmp`、`reports` 目录。原报告硬件、长录和有声采集爆音由清单继续现场验证。

## 2026-11-19 采集稳定性、录制和直播时移

从本地 main `af5ec15e` 建立 `codex/capture-and-live-20261119`。修复评审范围为 #121、#126、#145、#150/#170、#164、#169。增加 #131 拖拽裁切、#120 时长和大小分段、全屏 Home 耗时、#157 RTP／UDP MPEG-TS、#49 直播时移。实际入口和硬件边界见 [本轮方案](CAPTURE_AND_LIVE_PLAN_2026-11-19.md)。

- 用 `scripts/acceptance/build-recording-handoff.py` 构建 Windows Release 测试程序及定向用例，2 个编译任务，最新日志 `logs/codex-capture-and-live-20261119/build-20261119-131850`。最终运行目录 `tests/codex-capture-and-live-20261119/app`。第一次配置遇到 Windows pkg-config 的中文路径问题，改用已有 Qt 和静态依赖 Junction。用 `scripts/acceptance/sync-built-shaders.py` 核对 89 个着色器，四种翻译的缺失和占位符问题均为 0。
- DirectShow 捕获合同 296 项通过，包括实际 IMediaSample 的空 MJPEG、后续原 PTS 和真正错误传播。T911 的 1080p59.94 NV12、MJPEG 均冷开和重连，回调 59.95–60.10 fps，PTS 单调。时序合同 351 项通过。
- 用 RTX 5070、320 Hz 和显式垂直同步回放带 0.65 ms 抖动的 59.94 输入。60→30 + VFG 2X 取样 70 秒，呈现 2097 个真实帧与 2096 个生成帧，生成无效 0，末段软件提交 1% Low 为 59.00 fps。固定等待对照取样 35 秒，末段为 58.91 fps。无损重复样本在自动模式下识别出 29.97 fps，日志确认使用内容时钟。120 Hz 原报告条件依赖原设备复测，本机不据此估算屏幕延迟。
- 44.1 kHz 及带漂移补偿的 48 kHz 尖峰通过。5 秒抖动、650 ms 慢启动以及各 120 秒的 ±1000 ppm 时钟偏差用例均通过，两个长测缺失样本为 0，时钟偏差 P95 分别为 4.71 和 4.26 ms。关闭监听时录制和回放均收到峰值 0.25 的 PCM。T911 HDMI 硬件端点在 3 秒内收到 295 块立体声 PCM，峰值约 0.000031，属于近静音信号。
- T911 实卡在 AMD 核显上以 3840×2160 NV12 29.97 打开，XeSS SDK 计数 450 张生成帧。另用 T911 1080p 做四次 FSR 2K／4K 切换和同进程重开。RTX 5070 用独立 CUDA 上下文跑 VFG 中档，成功处理测试注入的 Run 拒绝并重开后生成超过 100 帧。现场 GPU 和驱动崩溃仍待原配置复测。
- 实际 WGC 预览从 642×392 裁成 562×352。Qt 鼠标用例覆盖拖拽角点、移动和应用。全屏 Home 实际测得 6 项 CPU 与 2 项 GPU 耗时，Qt Quick 全套 224 项通过。第一次 Qt 测试发现 CinemaSeek 夹具缺少时移属性，补齐模型后同时验证文件拖动、采集不可 seek 和直播回看按钮。
- 2 秒 H.264 录了 6 个文件，除尾段外约 2.00–2.03 秒。1 MiB HEVC 切出 3 个文件。9 个文件均可独立解码，有实际信号的 AAC 流，首帧为关键帧，音画时间起点最大差 20.7 ms。按大小在关键帧切，完整段可超过触发阈值。
- 单播、网卡组播 RTP／UDP 和真实 HTTP HLS 均验证起播、暂停收流、回拖和返回直播。UDP 缓存 60 秒实测会在暂停越界时从可播的最早关键帧恢复。组播首轮回环网卡无法发送，使用实际网卡重测。关闭时移后的首次起播检测到播放相对时钟与容器绝对 PTS 混用，精确修正原点后同一用例通过。共用解复用会话按单一连接的缓冲状态控制音画。HTTP 点播仍按文件时长正常定位，实测跳到 12.033 秒。

本轮文件及详细回执在 `E:/项目/Veyra/{build,tests,logs,reports,tmp,downloads}/codex-capture-and-live-20261119`。本地测试入口为 `tests/codex-capture-and-live-20261119/Start-Test.cmd`。

## 2026-11-18 #152 60→30 在游戏不足30帧时送入重复画面（Claude，分支 claude/issue152-halfrate-20261118，未合 main）

用户反馈PS5（2K60 NV12，VFG 2X中）掉帧时60→30剔除后31–32、补帧后61–63且卡顿。原因：`CaptureHalfRate`固定每两帧取一帧，游戏低于30帧时同一画面出现3次以上，网格会把同一画面保留两次（VFG在两张相同图之间插帧=顿挫）；同时2026-10-27的相位修正被反复触发，额外收入相邻帧导致超过30。修改：到期样本若与上次保留的画面编号相同，且距该保留不足`kHitchSlots`=5个采集周期（与ContentDedup 30帧节拍的卡顿窗口一致），则跳过并等下一张新画面，网格从新画面重新起算；超过窗口按静止画面在网格上保持（原行为）。保留原始PTS，帧间50ms按实际跨度插帧，不补帧凑30。无画面编号时（压缩采集等）行为不变。日志`capture-rate`增加repeatsSkipped/repeatsHeld。设置说明及四种译文同步。

验证（Linux aarch64 g++ 15，仅平台无关部分）：从`LivePresentationTimingTests.cpp`原样抽取CaptureHalfRate全部用例单独编译，修改前17/17通过；修改后26/26通过；新用例对旧实现10项失败。静止转60帧用例按新规则由360改为359（静止开头3个样本落在卡顿窗口内）。模拟30帧上限、三缓冲vsync游戏（30→24，含尖峰，每档20×60秒）：旧实现30–26帧时每秒保留31.0–31.3、重复2.3–4.8；新实现24帧时保留23.47（游戏23.39）、重复0.08（仅≥83ms的单帧尖峰）、无相邻帧、无丢画面。`extract.py --check`无缺失/占位符问题；dropped列表与写入模式的430行差异在未改HEAD上同样存在。

未验证：Windows完整构建、`veyra_live_timing_tests`完整运行、`LivePresentationTests --half-rate`、PS5/采集卡/VFG实机。实机判据：60→30开启时，掉帧场景下界面"当前约N fps"随游戏低于30，`capture-rate`日志repeatsSkipped增长、shifts基本不再增加，主观卡顿消失。


## 2026-11-19 便携 ZIP 在线更新

基于 main `eb8674e5` 在 `codex/portable-online-update-20261119` 实施。设置 → 关于保留原 GitHub 正式版检查，签名清单可用时显示按包型选择的更新、大小、摘要和下载进度。可取消，正常退出后复验、暂存、启动检查并原子切换。根目录 `Veyra.exe` 负责启动与回退。配置和 LUT 使用独立的便携数据目录。

用 `build-recording-handoff.py` 构建两个回环测试版本，再用 `package-portable-update.py wrap/sign --test` 签署最终 ZIP 对应的清单。测试中的 2.1.10 是本地版本标记，源码的项目版本复原为 2.1.9。原始物理路径试配出现 pkg-config 与 MSVC 响应文件编码错误，构建改用已有的 Qt 和 core 依赖兼容入口。已为静态 OpenSSL 补齐 Winsock 和 Crypt32 链接。原始回归日志和最终构建回执保存在任务日志目录。

Windows 11 26200 上，`smoke-portable-update.py` 验证 NVIDIA、AMD 两种完整包下载并安装、重开和保留设置及 LUT。改动 ZIP 的一个字节后未进入待安装状态，无效签名在请求 ZIP 之前被拒绝，启动检查失败的测试包未切换活动版本。NVIDIA 测试中移开活动版 EXE 后启动器成功找到旧版。首轮测试夹具误把写入 Qt 日志前的启动消息作为通过条件，已用状态记录与真实重开来核实并将结果日志移到事件循环内。

原更新检查 29 项、QML 数据迁移和四语目录检查通过。无测试端口配置的更新目标构建通过，实际 GitHub HTTPS 检查返回最新正式版 2.1.9。软件端完整升级验证在回环测试源运行。正式发布密钥和 Windows Authenticode 尚未配置，Defender 告警及其他系统未验。

任务目录为 `E:/项目/Veyra/{build,tests,logs,reports,tmp,test-packages}/codex-portable-online-update-20261119`。用户操作、发版命令和签名边界见 [便携更新方案](PORTABLE_UPDATE_PLAN_2026-11-19.md)。

## 2026-11-13 SDR 截图 Alpha 与暗部量化修复（独立分支）

基于公开 main 8332c8a8，在 fix/screenshot-alpha-quantization 修复 SDR 视频/采集截图：显式选择不透明 BGR PNG 编码；普通图片继续保留原 Alpha 策略，HDR JXR、处理 Shader、录制与呈现代码不改，无新增持续回读。原图 straight RGB 在 Pillow/WIC 一致，原始纯黑37像素；实际 WIC 8-bit 预乘/反预乘后为20.8582%纯黑，首次量化在该消费者转换中观察到。低 Alpha 的上游产生阶段未宣称定位。

独立及完整工程入口均构建实际 sink/device/ring/ScaleBlit，RX9070XT上21项通过、0失败；旧保存路径4项不透明截图断言失败。完整QML播放器构建通过；ASUS 4KPRO采集、FSR 4.1.2及AMD NR实际F7输出3840×2160不透明PNG，反馈显示正常，WIC消费者往返RGB完全一致。最终复查通过截图8组、HDR合成GPU、文件图处理与正常/过载EOS；HDR display state/tuning在新临时目录通过。复现和验证边界见 `@tests/screenshot-alpha/README.md`。实际HDR采集截图、录制集成与可选串流未复测，不称全部功能已验。

额外 ImageDimension --tiled-color 六例在本分支与未修改的同一上游基线均于图初始化报 invalid staged SR extent，逐例结果完全一致；尚未进入图片保存，本次不扩改该既有问题。仅公开经授权且无元数据的游戏裁剪对比图，使用Fork独立证据分支，截图、配置与日志原件不随代码提交。
## 2026-11-17 Xbox concealed-frame recovery proposal

Related #138: reject stream frames carrying FFmpeg corruption/error flags before
publication, reuse Xbox history reset/IDR recovery, add an opt-in persisted Xbox
software decoder workaround, and correct swscale output-height validation.
Field replay and a locally patched 2.1.9 executable support the diagnosis;
they are not a complete build of the new UI/source changes. Added a native
software-scaling regression; native build/test and UI persistence checks remain
pending. `python -X utf8 -B scripts/i18n/extract.py --check` reports no missing
translations/placeholder problems; `git diff --check` passes. Details and
explicit validation limits: [Xbox recovery](XBOX_STREAM_CORRUPTION_RECOVERY.md).
No binary/runtime/configuration/credential changes are part of the contribution.

## 2026-11-03 RX7000补丁后worker退出：新日志与诊断更新

用户veyra-qml(4).log与cache(1).zip表明NVAPI身份修复确实生效（m_gpuArch0x1b0），新失败是12:35之后三次worker管道中断。NGX已进入Small1920×1080网络建立，最后权重heap请求108.6MiB；不能凭末行认定显存不足或具体CUDA错误。当前只更新worker诊断：阶段/请求参数、CRT与Win32 stderr、Rust backtrace、普通未处理SEH独立记录；保持原Windows异常处理、不吞异常。算法/模型/共享GPU同步/主EXE/设置不改，附只读Windows1000/1001事件收集，不包数据库或模型。

构建23.1秒、最终增量4.2秒通过，task codex-rdna3-crash-diagnostics-20261103；最终CPU诊断14项、GPU协议54项通过（不是AMD推理），收集脚本5.1实际查询事件及输出内容/哈希验证通过。重跑旧证据目录一次被合同拒绝exit2，改独立目录；收集脚本Get-FileHash解析失败后改.NET SHA256，失败日志保留。命令/详细结果见docs/RDNA3_WORKER_CRASH_2026-11-03.md，reports/rdna3-crash-diagnostics-20261103/FINAL.json。本地诊断包test-packages/codex-rdna3-crash-diagnostics-20261103，优先收集既有崩溃事件，不让用户反复变更参数。源码/依赖/正式包原件和用户配置保持，未合main/push/Release。尚未修复新的网络创建崩溃。

## 2026-11-03 RX7000 cache.zip续查与多GPU映射修复

用户补充cache.zip，52份worker日志相同，NR创建前24GB显存可用、缓存覆盖gfx1100，NGX明确Unsupported GPU architecture 0x0/min0x1b0且m_gpuArch=0xe0。固定ZLUDA NVAPI源码硬编码CUDA设备0，而Veyra按独显上下文运行。使用正式包同SHA转发层及NVAPI实际复现“核显0/独显1”误报核显LUID。分支codex/rdna3-nvapi-luid-20261103基线ecfbb0f，重编译同源开源NVAPI，改用当前上下文设备并显式拒绝歧义/查询失败；不改模型/驱动/原件，未使用二进制补丁。

首次原源码Cargo构建48.5秒，修复2.3秒，从原源码重新套patch的正式构建脚本2.33秒通过；每次并发2，上限880秒，CARGO_HOME/target/TEMP全在E盘。最终DLL215040字节/a7adb043…。13组合同旧8失败、新13通过，双线程64次设备隔离和原NR架构身份保持；CPU夹具不冒充实卡推理。新旧正式两NVAPI原件SHA已与2.1.2 AMD ZIP比对一致。源码/许可证/构建脚本/夹具/来源记录入Git；产品补丁只一个开源DLL，夹具nvcuda.dll绝不随包。未动原app、用户配置、依赖原件、正式ZIP，未合main/push/Release。命令、边界与最终包/清理回执见docs/RDNA3_NVAPI_LUID_2026-11-03.md及reports/rdna3-nvapi-luid-20261103/FINAL.json。后续等该用户实卡确认NR是否成功创建及推理。

## 2026-11-03 RX7900 XTX的NR初始化失败（只读排查）

用户提供veyra-qml(3).log并确认软件能打开、NR开不了。原日志SHA256 d92fabe719b9c33bf287dc0e81d89b5813e49b2d0413164351ec42c8dc98f8ef，共5381170字节。三个启动会话中52次NR创建均失败，首次UTC10:36:08.991、最后12:00:52.234，全部内部1920×1080；错误为NVSDK_NGX_CUDA_CreateFeature 0xBAD00001（NVIDIA定义FeatureNotSupported）。主程序随后明确回退nr=false；未出现RDNA3 worker ready。不能把错误号等同显卡永久不支持，亦无显存不足证据。

核对Rdna3NrWorker/Backend及固定RedDuke network源：HIP加载、指定D3D12设备/共享预检和network.load/can_share均在CreateFeature之前，主日志只记录子进程返回的最终错误；具体拒绝条件应查软件目录runtime/amd-nr-rdna3/cache中的worker-*.log、gate.log及NGX日志。未提供这些文件，故本轮不猜测修改兼容层/驱动/模型参数，也未构建或运行GPU测试。只读证据回执reports/amd-rdna3-startup-20261103/FINDINGS.json（约17KB），含52个行号及分辨率上下文；原日志、配置、运行组件和源码保持，待补子进程日志继续定位。官方定义来源https://github.com/NVIDIA/DLSS/blob/main/include/nvsdk_ngx_defs.h。

## 2026-11-03 NVENC导出关键帧审查与修复

用户要求先审第三方报告再修。隔离分支codex/nvenc-export-keyframes-20261103，基线edad6e9，保留全屏/VFG实验改动，无main合并/push/Release。真实270帧H.264/HEVC MP4均复现仅首帧索引，HEVC另有2个CRA；preset实际IDR周期4294967295。仅覆盖当前codec idrPeriod=原GOP120并日志记录，不把非IDR I帧伪装成安全跳转点；码率/HDR/slot/fence和实时录制不改。普通copy重封装旧文件实测仍仅首帧索引。

构建scripts/acceptance/build-recording-handoff.py，task codex-nvenc-export-keyframes-20261103、既有build-dir、label2.1.2-test、jobs2，probe和主程序6.5秒通过。新增scripts/acceptance/verify-export-keyframes.py：修改前两用例预期失败，修改后12组SDR及2组HDR10通过，3780帧、28次中/末段跳转逐像素与完整解码一致，MP4原始stss=[1,121,241]、码流3个IDR。首次合成HDR素材未声明PQ导致两断言失败，只修正测试生成及输入校验后补测两HDR组；失败保留。全部命令、源码审查和结果见docs/NVENC_EXPORT_KEYFRAMES_2026-11-03.md及reports/nvenc-export-keyframes-20261103/FINAL.json。日志/测试/临时/补丁均在E盘同名任务目录，未动真实配置或原运行库，未占采集卡。空间和覆盖包身份以FINAL回执为准，不冒充用户原片或其他硬件验收。

完整旧日志：[截至本轮整理前的记录](history/worklog/WORKLOG_before_maintenance_2026-10-27.md)。当前状态见[CURRENT_STATUS](CURRENT_STATUS.md)，历史授权见[历史索引](history/INDEX.md)。

## 2026-11-05 RTX 视频超分三个版本与双重超分（Claude，未提交）

分支 `claude/vsr-rife-20261105`（基于 main `8eda262`，独立工作树），未提交、未合并、不 push/Release。记录见 [RTX_VIDEO_SR_FAMILIES_2026-11-05](RTX_VIDEO_SR_FAMILIES_2026-11-05.md)。

- 第一轮加入了 Video Effects VideoSuperRes 和 RIFE。用户实测 RIFE 在 4K 比 VFG 高档贵得多（本机 4K 每源帧 +32 ms，VFG 高 +13 ms，中 +7 ms），且 30 系 VFG 兼容已在 `codex/vfg-ampere-20261102`，按用户要求整个删除 RIFE，补帧代码回到 main 原样。
- 超分算法改为 RTX 视频超分 · 标准 / 高码率 / 流媒体，各自选档位（低中高超高，流媒体只有中和超高），原 1234 改为低中高超高。
- 双重超分和超采样适配三个版本，第二次超分可选不同版本；每次超分各自走 NGX 或 Video Effects，第一次不放大时直接复制。VideoSuperRes 必须用阻塞 CUDA 流（第一轮发现并修复的错帧）。
- 验证：导出 9 组（含四种双重运行库组合）全部逐帧对齐；实际界面新夹具 15 项、原双重夹具 21 项通过；新单测 240/0，VFG 设置 683/0，QtQuick 132/0/1，补帧集成两种模式通过。
- 未做：打包清单、其他显卡、HDR 内容；RIFE 下载与依赖约 1.6 GB 仍在本机，待用户决定是否删除。

## 2026-10-27 屏幕捕获帧率、采集对白与后续方向（Claude）

用户要求：屏幕捕获60帧只有55（日志67）、采集对白很轻（日志68）、后续方向只调研。分支claude/capture-fps-audio-20261027从main 7b0b64b；用户Veyra运行中，未停止、未占采集卡；不push/Release。报告[CAPTURE_FPS_AUDIO_REPORT_2026-10-27](CAPTURE_FPS_AUDIO_REPORT_2026-10-27.md)，证据reports/claude-capture-fps-audio-20261027。

- 屏幕捕获6376564：WGC默认MinUpdateInterval 16ms使165Hz下60帧只收55（日志67六个目标均止于55.0，间隔皆18.18ms倍数）。改为上限间隔一半减1ms；限速容差0.5ms→四分之一间隔；每秒HDR检查改缓存factory（原中位0.43ms/最长21.8ms）。探针60.00fps源：默认52.5–55.1，修复60.2；真实程序2.1.1为53.55/53.72，修复后60.0/59.99（60/120上限）。screen_capture_tests与main同一通过集（6项HDR桌面颜色检查原已失败）。
- 采集音频75444b3：G50仅双声道USB音频，PS5多声道LPCM时中置（对白）在卡内丢失，OBS同样；强制PCM不改PS5输出。通用16-bit立体声DirectShow引脚加PcmCarrierRouter，复用AverMediaAudioCarrier解码载波内AC3/E-AC-3/DTS（PS5位流），真PCM原路径不变。单测真实AC3 5.1中置有信号、无载波字节作PCM播放；carrier 39363、vendor 65+7、passthrough 26+8+8、IEC、采集音频（静音）通过。未上实卡/PS5。
- 调研：建议去色带、独立RCAS、对白增强优先，CRT光束模拟再评估；NR沿用10-26结论；DLSS RR（310.9.1 Preset F）需游戏G-buffer，不适用于视频/采集。

- 快捷键：截图默认Ctrl+S→F7，新增录制F8，可在设置改；游戏模式钩子扩为面板/退出/截图/录制四槽，仅在游戏或Veyra在前台时接管。老配置已占F7/F8时保留原功能、新项未设置。game_passthrough/UI合同/翻译/QtQuick及私有配置启动检查通过。

- 60→30：采集回调画面编号用于相位，连续3次第二份即挪到第一份；60帧/不规则内容取帧不变。实卡T911+PS5 30帧游戏：702保留帧中第二份19（2.7%），挪动5次。驱动缓冲：建议1/3均被无视（实际10），送达均匀无排队，缓冲不是延迟来源；T911 P010 1440p60时间戳到回调约77ms且曾跌到59.54帧累积，SDR建议NV12（需慢动作实拍确认）。

构建build-recording-handoff --task claude-capture-fps-audio-20261027（首轮--reconfigure 79.4秒，其后增量）。未验证：用户165Hz实机与游戏模式、G50位流透传、无该属性的旧Windows。

## 2026-10-27 项目整理1–4

用户授权执行全部四项：清退休产物、收拢分支/工作树、文档归档、按职责整理桥接与QML并验证。分支codex/project-maintenance-20261027，main基线7bf02d4，当前正式版仍2.1.1；不push/Release，Lecram暂停。

- 保全：全部609refs、101工作树状态；6脏树516状态原字节ZIP逐SHA核验（70,537,460字节），完整Git bundle 77,589,296字节通过verify且覆盖原引用。
- 产物：43退休目录/54,827文件，保留12,160份脚本/配置/日志/源码及应用EXE；按SHA对象去重的证据ZIP341,177,909字节，复核通过。先记录并剪枝旧runtime junction，再只unlink其入口，不递归目标。
- 执行：cleanup_native.ps1核对绝对路径/父链/进程、所有文件ID/mtime/size和链接目标；删除43旧目录。E卷空闲增加24,123,240,448字节（22.47GiB），与本轮归档成本分开报告。
- Git：retire_native.ps1重新核对HEAD/状态/ignored及bundle恢复tip，安全移除89干净工作树，122分支引用归入已验证bundle。6脏树/暂停线保留；远端refs、发行标签和共同Git库不动。
- 文档：旧日历式AGENTS/CURRENT_STATUS/WORKLOG移入history，历史计划/报告/发行过程分类并重写Markdown相对链接，旧路径映射可查；历史guard/start不改。恢复用户2026-10-20的NV/AMD纠偏，不拿旧状态当待办。

本轮全部原始证据：`E:/项目/Veyra/reports/project-maintenance-execution-20261027`；恢复归档：`E:/项目/Veyra/archives/project-maintenance-execution-20261027`。

代码整理提交`d4b1034`：桥接主文件9233→640行，14个领域CPP与私有状态头；对话框2277→134行；专业页3213→2144行，独立音频/显示/性能组件。公开头和引擎/管线/采集/音频/着色器未改；681个方法体、QML文案/objectName、2681条翻译内容一致。

构建52.7秒、后续10目标23.2秒通过；16组检查通过，QtQuick117/0/1跳过。四次真实软件/GPU/兼容启动、两种渲染器下十对话框/五页签/37%预设往返通过；软件/GPU文件播放各290实际呈现帧。View首次共享GDI初始化声明缺口已修为唯一实例；自动迁移误改三条对象名被结构检查拦下并恢复，最终复验通过；Playlist初次夹具参数错误exit2保留JSON，按合同改用新目录后通过。

611历史文档/规则归档并修正相对链接；当前和历史Markdown链接目标检查无缺失。新开发入口docs/README.md、DEVELOPMENT.md、ARCHITECTURE.md；历史guard/start保持，旧运行产物链接标注退休路径。

收尾保护检查：516条脏状态对应文件原始字节全部一致，保留树HEAD/status一致，2.1.1正式两包/源码SHA一致，两个正式运行供体全文件一致，测试运行组件179文件身份保持；461发行/检查点标签和远端refs未改。E卷空闲相对开工前净增约28.14GiB，最终值以FINAL.json为准。未重复真实采集或全硬件推理/性能验收。

最后本地整合main并关闭施工分支；不push、不Release，不修改真实配置、驱动、SDK/模型原件或暂停的Lecram。

## 2026-10-27 GitHub交流群二维码更新

用户明确授权更新GitHub群码。仅发布新群7截图、README.md/README_CN.md及RELEASE_SUPPORT中的图片地址与有效期，2.1.1 Release正文同步替换为2026-11-03前有效；赞助图、两图width220、其他发布说明与正式资产保持。README_EN.md为指向英文首页的入口，无需改动。

远端main原9520946，二维码提交a983c18；连接器上传后逐SHA/PNG解码发现图片损坏，改用原文件字节通过Git修复提交26480b2，最终远端原图77616字节、SHA256 AEDA3DF086F9C0983055A4F73EB2BD9F422C03E5C1910AF603A6ED0E79F2BDF9，与用户截图完全一致。两次远端提交均基于远端main，只含二维码范围，未推送本地项目整理提交。

GitHub连接器用于文件树/提交/引用更新，缺少Release编辑接口时用gh release edit --notes-file；随后合并远端二维码改动回本地main。verify.py核对远端三文档、原图字节与PNG解码、赞助图访问、两图宽度、Release正文仅群码/日期变化，全部通过；不涉及产品代码，无需重建。证据、原正文与最终回执：E:/项目/Veyra/reports/github-group-qr-20261027/。真实配置、依赖和正式包未改。

## 2026-10-28 单层RTX三段式超分接手完成

用户要求接手Claude额度用尽前未完成的功能。阅读原会话确认最后范围为单层RTX视频超分“先降到→超分到→再缩到”，沿用claude/sr-stage-20261028，基线7b0b64b；不合并main、不push、不Release，不把独立capture-fps-audio分支混入。保全33个改动文件/patch至archives/codex-sr-stage-handoff-20261028并逐SHA验证，起点标签checkpoint/pre-codex-sr-stage-handoff-20261028。

复查新增真实GPU边界测试，先复现4K原生NR先行→1080p先降→2K输出被旧NR≤work边界错误拒绝；修为按NR实际所在阶段nrFullExtent校验，保留逐层校验，修复后6帧处理通过。独立导出共享参数布局改变，协议11→12，补两个实际worker/NVENC任务验证新字段、执行尺寸与完整帧数。

构建：复用tmp/claude-sr-stage-20261028/build/build.py，MSVC/Ninja并发2，产品/相关测试目标均构建通过；主要增量26.8秒、后续6.9秒/3.1秒。运行目录复用tests/claude-sr-stage-20261028/app，通过新文件替换EXE/QML，不写穿供体链接。

本轮run.py记录：六组unit/contract/QML退出0（RepairContract272项0失败）；GPU stage-boundaries、stage、stage-capabilities、原单步SR四组退出0，新增24个实际VSR组合全部成功。GUI验收覆盖列表15项与节点4项，退出0、无QML错误；首次节点夹具未向空图添加SR而等待，停止本轮测试进程、保留失败记录，修正夹具后通过。两个实际导出各4源帧/4编码帧，ffprobe核对H.264、2560×1440及3840×2160。i18n extract --check缺失0、占位符0，git diff --check通过。

GPU首次runner的stdout路径重名，前组stdout被覆盖；各组exit/末尾标记仍在gpu.json，各组独立engine事件日志保留；runner已改用序号。未借机重复整轮测试。未做main二进制逐像素对照、长时动态画质/显存峰值或实卡采集；Claude原图片A/B与本轮定向验收分开陈述。

详细范围、命令、失败与验证见docs/SR_STAGE_HANDOFF_2026-10-28.md；本轮JSON/日志：reports与logs/codex-sr-stage-handoff-20261028。正式2.1.1包/SDK/模型/用户配置不改，Lecram继续暂停。

## 2026-10-28 三段式SR整机卡死后续防护

用户报告1080p先降/8K输出导致整机卡住后重启。新分支codex/sr-stage-freeze-20261028从cf84762开始，checkpoint/pre-sr-stage-freeze-20261028；旧测试构建不再推荐。只读保全实际hang dump、相关系统事件与会话参数，真实配置未改，不重跑原危险组合。

配置解码确认质量2 RTX视频超分、先降1080p、8K最终输出/不再缩、NR Ampere开启、VFG 2X开启。系统41证明非正常重启；重启后处理的旧日期141报告不能冒充本次证据。EXE无PDB，离线同OBJ/LIB重链接MAP的.text与旧构建逐字节一致，原始栈候选映射指向DXGI/PresentSink resize与VideoPresenter；线程当前IP在系统驱动查询/BitBlt。没有完整调用栈、当时显存值或对应内核dump，不把显存压力怀疑写成已证实根因。

防护：新三段式SR同时开NR/FG时，最终处理尺寸限制4K像素预算，保留8K内部评估。列表/节点参数在同一事务补齐再缩4K；旧会话恢复复制不可变节点文档后修正，明确提示；底层validateFixedExecutionPlan在分配/SDK前拒绝绕过UI的危险组合。首轮构建因写入const节点文档失败，改为复制后通过。原单步与纯SR规则保持。

复用既有MSVC/Ninja构建并发2，修复后产品和相关测试52.3秒构建通过。checks.py四组通过；EffectChain新增7项防护检查，QtQuick117/0/1跳过，i18n缺失/占位符0。sr-stage-safety-ui.py复制用户三个会话文件到私有profile，禁止自动恢复/预热，只开本地4K文件；7项断言通过，原会话SHA不变，NR/SR/VFG真实全开、内部8K/最终4K，日志无8K工作图，出帧约12秒后正常退出。未占用采集卡，也未复测原8K NR/VFG危险组合或声称长时稳定/底层驱动问题根治。

当前EXE在tests/claude-sr-stage-20261028/app原位置已更新；测试注入Main.qml恢复，97个运行依赖与正式供体逐SHA一致。诊断、离线工具和最终回执在reports/sr-stage-freeze-20261028，测试日志在logs同名目录；源文档docs/SR_STAGE_FREEZE_2026-10-28.md。无main合并、push、Release，不改SDK/驱动/模型/真实用户配置。

## 2026-10-28 真正双重超分纠偏

用户纠正了前述实现：要基础SR完成后降低其AI结果，再执行第二次SR；普通8K必须可用，第二设置放基础超分下的展开开关。新分支codex/dual-sr-20261028从67d0294开始，checkpoint/pre-dual-sr-20261028；本段覆盖上段单层语义和4K强制规则，保留旧故障证据。

实现独立第一输出RGBA8/FP16→线性面积降采样→第二RTX SR，两次Evaluate与质量参数独立；列表/节点共用开关及第二降低尺寸、50–90%比例、2K–8K目标、质量。默认关闭，旧先降/再缩字段不再改变基础SR，撤回4K限制与恢复时改参数。仅新双重图采用WDDM预算+SDK估算预留+20%余量准入，不静默缩小尺寸；普通单次沿用原预算规则。预设34/库17/会话12、独立.dual-sr旁路文件、导出worker协议13同步。

实际GPU首次双实例创建遇到FeatureAlreadyExists(0xBAD00003)，已保留gpu-create-key-before证据。按SDK返回码复用已有Feature，不取得/释放重复句柄；同一命令序列两次实际Evaluate、不同输入输出纹理，其他错误失败。本机一个SDK Feature执行两次，不宣称两个独立实例。补无效第二目标的计划拒绝，按创建逆序释放资源。

构建命令：python -X utf8 -B E:/项目/Veyra/tmp/claude-sr-stage-20261028/build/build.py 后跟产品/相关测试目标，MSVC/Ninja并发2；完整核心209.6秒，后续增量111.8/95.2/23.3秒及小目标均退出0。日志在logs/claude-sr-stage-20261028/build-*。stage_app.py以新文件替换EXE/QML，不写穿正式供体链接。

验证：reports/dual-sr-20261028/checks.py cpu/gpu、finish_checks.py qml/export，以及scripts/acceptance/sr-stage-ui.py 本地1080p30文件 --task codex-dual-sr-20261028 --fixture dual-sr-ui.qml。三组CPU全部通过；GPU每帧2次、第二输入对第一次AI结果面积平均最大差1LSB、基础8K→1080p→第二4K、相同创建键、HDR恢复、关闭双重后的真正8K均通过。实际worker/NVENC H.264导出4源帧/4编码帧，ffprobe2560×1440/4帧。QtQuick117通过/0失败/1既有跳过；翻译2691条缺失/占位符0，diff检查通过。

UI真实运行核对列表与节点的展开/关闭、两次参数独立、第二8K不改基础4K、普通8K实际输出；最后4K双重+NR+VFG2X组合约12秒短测激活三效果、末段累计275源帧、显存4054MiB/WDDM预算11175MiB，正常退出，无QML错误。截图tests/codex-dual-sr-20261028/dual-controls.png，非截图模拟控件。

复验失败保留cpu-recheck-before.json及三个原日志：旧断言仍要求退休的srOutput触发重建，已按新产品合同改成不重建；测试runner重复用了旧故意损坏文件/旁路，改成每次唯一TEMP/fixture后全部通过。旧stage*诊断模式仅作历史，当前验收用dual模式。

交付沿用tests/claude-sr-stage-20261028/app；独立interactive-profile入口tests/dual-sr-20261028/启动双重超分测试.cmd，禁自动恢复/预热，不改原设置。AGENTS（活动树与E盘共享）、CURRENT_STATUS、文档索引及旧报告已标记最新纠偏。详细合同、命令与边界见docs/DUAL_SR_PLAN_2026-10-28.md，最终摘要/保护检查在reports/dual-sr-20261028/FINAL.json。

未复测原8K最终输出+NR+VFG危险组合，不宣称整机卡死具体根因已证实或驱动挂死根治。当前双重仅RTX视频超分，未扩为所有显卡/模型/实卡/长时画质验收。不复制新完整运行包，仅复用现有运行目录；新增小型测试、日志和证据实际逻辑字节见FINAL，未测本轮净物理占用/回收。正式2.1.1资产、SDK/模型/DLL/驱动不改，不合并main、不push/Release，Lecram暂停。

## 2026-10-28 双重超分复查与修正（Claude）

用户先要求检查Codex接手完成的情况，再要求在本分支修复超分卡片摘要，并删除或改写失效的旧stage测试和A/B工具。仍在`codex/dual-sr-20261028`（HEAD `e61e497`）工作区，未提交；不合并main、不push/Release。

复查：同一构建目录的产品EXE与FINAL记录SHA一致；CPU三组、GPU `dual`、真实界面13项复现通过。发现两处遗留：列表超分卡片摘要仍按退休单层字段拼接，RTX超分时总把保留的降低尺寸显示为“1080p→4K”（双重关闭时也显示），且缺第二目标/质量；旧GPU `stage*`模式、`sr-stage-ab.py`、`sr-stage-ui.qml`、`sr-stage-safety-ui.*`仍按退休的先降/再缩语义。

修正：ProPage摘要仅在双重开启且为RTX视频超分时显示“基础目标→降低尺寸→第二目标 · 质量 基础/第二”，删除“片源尺寸”词条。SrQualityTests删除`stage`/`stage-boundaries`/`stage-capabilities`/`stage-image`，保留`dual`，新增`dual-restore`、`dual-boundaries`、`dual-capabilities`、`sr-image`；`scripts/acceptance/dual-sr-ab.py`替代旧A/B；`dual-sr-ui.qml`加三项摘要断言和截图参数，`sr-stage-ui.py`传截图路径、默认媒体改为nr-1080p30.mp4。`sr-image`名称改为UTF-8输出（原宽字符逐字截断，有C4244警告）；旧实施报告的脚本提示加退休说明，DUAL_SR_PLAN补“复查修正”节。

命令：`py -3.11 -I -B E:/项目/Veyra/tmp/claude-sr-stage-20261028/build/build.py <目标>`（并发2）重编veyra_qml_ui、i18n与测试目标，最后一次veyra_sr_quality_tests 5.4秒、0警告；`stage_app.py`以新文件替换运行目录。`tmp/claude-codex-review-20261028/run_tests.py`跑CPU/QtQuick/i18n，`gpu_final.py`用最终测试EXE重跑四个GPU模式；UI `py -3.11 -X utf8 -B -I scripts/acceptance/sr-stage-ui.py --task claude-codex-review-20261028`；A/B `py -3.11 -X utf8 -B -I scripts/acceptance/dual-sr-ab.py --mode native --image tests/claude-sr-stage-20261028/media/gta-4k-t780.png --tag gta-t780`（t95同）。

结果：产品EXE `542ad0b9…`、测试EXE `c00a86c9…`在构建与运行目录逐SHA一致。GPU `dual`、`dual-restore`（第一次1.2771、第二次1.2718，界1.319）、`dual-boundaries`（非整数降低最大差1LSB）、`dual-capabilities` 24/24全部退出0；EffectChain/PresetLibrary/RepairPreset通过；QtQuick 117/0/1跳过；i18n 0失败，`extract.py --check`缺失0（2690条）。真实界面16项断言通过、无QML错误，截图`tests/claude-codex-review-20261028/dual-controls.png`完整显示“RTX 视频超分 · 4K→1080p→2K · 质量 1/2”。ASCII与中文名称的`sr-image`各一次通过，A/B工具改动后冒烟通过。

过程失败：最初的HDR峰值判据不成立（恢复本就按钳位放大差值），改为对各自基础的恢复钳位界；摘要首版在窄面板被截断为“质量 1，…”，改为“质量 1/2”并去掉多出的词条；A/B裁切在组间同名覆盖，改加组前缀。均在最终结果前修正。

A/B（GTA VI原生4K两帧，全部质量4，完整表见DUAL_SR_PLAN“复查修正”）：两帧所有组双重的PSNR/SSIM都低于单次，如原生1080p t780单次43.38/0.9759/6.4ms、双重4K→1080p→4K 41.13/0.9673/13.4ms；梯度锐度除一例外高于单次，SR阶段GPU时间约1.2–2.9倍；放大裁切差异细微，双重1080p边缘更硬、暗边更明显。PSNR/SSIM只代表与原图的保真度（不超分/双三次高于所有RTX输出），不是主观画质结论。

追加对比（用户问双重是否有效、是否因中间分辨率过低）：`tmp/claude-codex-review-20261028/ab_extra.py`在同一运行目录用`sr-image`补跑75%/90%降低与单次超到8K，CPU线性光2×面积缩回4K；`ab_extra2.py`用浮点USM（高斯σ1）按梯度锐度匹配。结果写入`reports/claude-codex-review-20261028/ab/gta-t780|gta-t95/extra.json`：缩得越少越接近单次但都未超过，90%时SR阶段26.8–36.9ms；8K再缩回四组均高于单次、SR阶段只多1–3ms；单次锐化到双重同等锐度时四组都比双重保真。首轮用PIL UnsharpMask，100%以下整数截断小差值、匹配失效，结果作废后改浮点实现。

产物：回执`reports/claude-codex-review-20261028`（tests.json、gpu-final.json、sr-stage-ui.json、ab/、FINAL.json），日志`logs/`同名，A/B与GPU工作图`tests/`同名，任务脚本`tmp/`同名；收尾删除冒烟输出与测试缓存79,646,121字节，其余实际字节见FINAL。运行目录`tests/claude-sr-stage-20261028/app`的EXE/QML已是本次版本。

未做：未提交；`SrResolve`不会执行的再缩路径、尺寸日志`three-step prescale=`及旧注释未改；未重跑原8K最终输出+NR+VFG；未做视频动态、主观或多显卡画质评测。真实配置、SDK/模型/驱动、正式2.1.1资产未改，Lecram暂停。

## 2026-10-28 超采样选项“超分后缩回到”（Claude）

用户看过双重超分A/B后选择“做成选项”：先用RTX视频超分到更高尺寸，再精确缩回输出尺寸。仍在`codex/dual-sr-20261028`工作区，未提交；不合并main、不push/Release，不改真实配置/SDK/模型/驱动，Lecram暂停。

实现：`runningSrOutput`在单次RTX视频超分（NVIDIA、双重关闭）时恢复返回`srOutput`，执行计划与`activeVideoSettings`同步，GPU复用`SrResolve`线性光面积缩回，后续NR/补帧/显示按缩回尺寸运行。超采样图与双重图同样走WDDM预算+SDK预留+20%余量准入，纹理估算加超分结果RGBA8。列表/节点`SrStageEditor`新增“超分后缩回到”（不缩回/片源尺寸/2K–7K），双重开启时禁用并保留；实际尺寸与未生效原因移到编辑器底部，卡片摘要显示“8K→4K”。开启双重不再清空缩回选择。字段无格式升级（v33/16/11起已保存）；导出协议13→14。日志改为`supersample evaluate=… output=…`/`dual reduce=…`，三段式注释同步更新。

测试：EffectChain新增13项超采样检查，改写“双重关闭忽略再缩”旧断言；GPU新增`supersample`模式（SDR/HDR对同图8K结果的CPU面积平均、回到片源尺寸、非整数2K、双重忽略保留值）；`sr-image`增加缩回参数，A/B工具改名`scripts/acceptance/sr-ab.py`并加超采样用例；导出模式改为`sr-supersample`/`sr-supersample-2k`并核对worker日志；界面夹具加超采样步骤与截图，最后跑超采样+NR+VFG。

命令：`py -3.11 -I -B E:/项目/Veyra/tmp/claude-sr-stage-20261028/build/build.py <10个目标>` 134.0秒、改提示后3目标2.0秒，均退出0（新警告仅EnhanceGraph.cpp既有C4189）；`stage_app.py`；`py -3.11 -X utf8 -I -B E:/项目/Veyra/tmp/claude-sr-supersample-20261028/checks.py cpu|qml|gpu|export`；`py -3.11 -X utf8 -B -I scripts/acceptance/sr-stage-ui.py --task claude-sr-supersample-20261028`；`py -3.11 -X utf8 -B -I scripts/acceptance/sr-ab.py --mode native --image tests/claude-sr-stage-20261028/media/gta-4k-t780.png --tag gta-t780`（t95同）。

结果：EffectChain 453、PresetLibrary 552通过，RepairPreset退出0；GPU `supersample` SDR最大差1LSB、HDR最大差0.031超差0，`dual`/`dual-restore`/`dual-boundaries`/`dual-capabilities`(24/24)通过；导出3840×2160、2560×1440、2560×1440各4帧（ffprobe）；QtQuick 117/0/1跳过，i18n 0失败、缺失0（2698条）；界面21项断言、无QML错误，超采样8K→4K+NR+VFG约12秒显存4029MiB/预算11175MiB。产品图内A/B两帧所有组超采样都高于单次（原生1080p t780 44.21/0.9799对43.38/0.9759，原生2K t95 46.52/0.9812对45.74/0.9781），超分阶段多约1.2ms。

过程失败：首轮界面截图显示“目标尺寸”说明换行6行，缩短两条提示并补翻译后重编复测；`checks.py`首版按项目FFmpeg目录找ffprobe不存在，改用PATH中已安装的ffprobe（同先前runner）。均在最终结果前修正。

未做：未提交；无长时播放、实卡、其他显卡验收，超采样+NR+VFG仅约12秒短测；原8K最终输出+NR+VFG未重跑。双重超分保留、默认关闭，是否撤掉待用户决定。详细见docs/SR_SUPERSAMPLE_2026-10-28.md，回执reports/claude-sr-supersample-20261028/FINAL.json。

## 2026-10-28 合入本地main（Claude）

用户明确要求“直接合并到Main即可”，覆盖此前各段“不合并main”。在`codex/dual-sr-20261028`把复查修正与超采样选项提交为一个提交，再以合并提交并入本地`main`（原`7b0b64b`，是该分支祖先，无分叉），沿用以往“Merge … for local integration”的做法；仓库没有启用的git钩子。活动树随后切回`main`，内容与已测试的工作区一致，无需重编。

并入内容：claude/sr-stage-20261028（cf84762）、codex/sr-stage-freeze-20261028（67d0294）、codex/dual-sr-20261028（e61e497）及本次提交。独立`claude/capture-fps-audio-20261027`未并入；施工分支保留未删。未push、未Release，正式版仍2.1.1，运行目录与真实配置不变。提交与合并哈希、合并后检查见reports/claude-sr-supersample-20261028/FINAL.json。

## 2026-10-28/29 英伟达低延迟三档与Reflex补帧接入

用户要求完善NVIDIA低延迟并命名“英伟达低延迟”，提供关/开/开＋增强。基线main4351bbd，隔离分支`codex/nvidia-low-latency-20261028`，存档`checkpoint/pre-nvidia-low-latency-20261028`。本轮不合并main、不push/Release。单Agent，复用既有构建和一份测试运行目录，所有新增证据/临时数据在E盘。

完成：独立三档配置和旧lowQueue迁移（旧开启仅迁移到开，不自动Boost；非法值关）；列表/节点共享控件；实际驱动状态、错误回退、XeSS提供方所有权说明及重启持久化。直接NVAPI原生SetSleepMode区分Boost，interval=0不另加限帧。源输入前Sleep并复用等待ID，增强提交后renderEnd；独立呈现队列注册带外工作，复制9/10和生成Present11/12使用公开SetLatencyMarker(queue)，真实Present4/5正常标记。生成帧不增加Sleep/模拟ID。暂停、模式切换、图重建和切源清理准备ID；关闭撤销Boost，失败不能假报成功。XeSS沿用自身XeLL调度。未引入Streamline或改动驱动、SDK/模型/运行DLL。

主要命令（均在活动源码树执行）：

- `python -X utf8 -B E:/项目/Veyra/tmp/claude-sr-stage-20261028/build/build.py veyra_qml_ui veyra_presentation_pacing_tests veyra_repair_contract_tests veyra_ui_i18n_tests veyra_qml_quick_tests`；后续按变更仅重建相关目标，并发2/单次≤900秒。主要批次73.8/72.1秒，最终产品增量15.7秒、测试增量4.1秒退出0；原始MSVC/Ninja日志保留`logs/claude-sr-stage-20261028/build-20261028*.log`及`build-20261029-001739.log`/`build-20261029-002204.log`，不把既有编译警告写成零警告。
- `python -X utf8 -B E:/项目/Veyra/tmp/claude-sr-stage-20261028/stage_app.py`：以unlink后写新文件更新EXE/QML，不写穿供体硬链接。
- `python -X utf8 -B E:/项目/Veyra/reports/nvidia-low-latency-20261028/run.py cpu|qml`；GPU用`gpu <档位> <倍率> <场景> [后缀]`，档位-1关/1开/2增强。场景native-plain、native-dlss-queue、native-dlss、native-vfg、native-fsr、native-xess、native-effects、native-lifecycle。最终组合及生命周期分别`gpu 2 2 native-effects final`/`gpu 2 2 native-lifecycle final`。每测试≤300秒。
- `python -X utf8 -B E:/项目/Veyra/reports/nvidia-low-latency-20261028/ui.py --retry`及`--retry --verify`：真实GUI/驱动、旧设置迁移与Boost重启恢复；`python -X utf8 -B scripts/i18n/extract.py --check`、`git diff --check`。
- `python -X utf8 -B E:/项目/Veyra/reports/nvidia-low-latency-20261028/finalize.py`：交互入口启动、源QML/翻译与EXE身份、供体与运行组件全核验。

结果：RepairContract293项0失败，QtQuick117通过/0失败/1既有跳过，i18n2704条缺失/占位符错误0；10个最终GPU用例退出0。真实RTX5070文件1080p30测试包括关/开/增强、DLSS2X/6X、VFG2X、FSR2X、XeSS提供方回退；最终NR＋SR＋DLSS组合21.03秒、生命周期20.94秒通过，组合源速0.988793、测量期间149处理帧。列表/节点/关后VFG继续/保存恢复真实GUI通过，无QML错误。162成功Sleep对应160真实/159生成Present为软件和驱动接口计数，不能冒充物理显示帧或延迟收益。

失败如实保留：初始AsyncFrameMarker返回-1（清内部字段仍失败），当场回退；改用NVIDIA公开queue目标SetLatencyMarker后9–12返回0，原两次engine.log保留。GUI初始夹具误用fg键，改现有vfg-fg后新配置复验通过。组合首次15秒首帧夹具超时、之后真实处理成功但整体仍记失败；只把该新增组合夹具等待改30秒后另目录通过，不修改产品或历史guard。清理脚本首版Split-Path参数集合不兼容、尚未删除即退出，改用IO.Directory.GetParent后通过。

保护及空间：EXE构建/运行SHA一致；QML/翻译全一致；97个运行组件与正式供体一致，正式供体1730个manifest文件全核验。GUI与最终交互启动前后真实配置SHA一致。只清本轮19个数字TEMP子目录，删除逻辑46,093,122字节，先核对绝对路径、父链/子项无reparse和进程占用；脚本、原始失败日志、配置、交互入口及运行目录保留。未测本轮净物理空间变化，收尾剩余任务逻辑字节见FINAL。

入口`E:/项目/Veyra/tests/nvidia-low-latency-20261028/启动英伟达低延迟测试.cmd`使用私有interactive-profile，初始关闭、不自动开媒体；启动冒烟退出0。运行目录仍`tests/claude-sr-stage-20261028/app`。回执/脚本`reports/nvidia-low-latency-20261028`，日志`logs/nvidia-low-latency-20261028`，截图`tests/nvidia-low-latency-20261028/controls.png`，执行细节`docs/NVIDIA_LOW_LATENCY_2026-10-28.md`。

未测30/40系持卡、采集卡、真实VRR/物理屏幕端延迟与长时稳定性；不重跑原8K最终输出＋NR＋VFG整机卡死组合。主线仍4351bbd，正式版仍2.1.1；本分支本地提交哈希与干净状态写入FINAL，不push/Release。Lecram继续暂停。

## 2026-10-29 英伟达低延迟复查修正与效果实测（Claude）

用户请Claude复查Codex的`4edcb49`后选择“修完再测效果”。修正提交到同分支，未合并main、未push/Release；真实配置、驱动、SDK/模型/DLL不动，测试全部用私有data-dir。

复查实测（修前，`reports/claude-nvidia-ll-review-20261029/ui-amd.json`、`ui-en.json`）：保存开＋增强后把运算显卡切到本机AMD核显，关掉旧“低延迟队列”后引擎仍`requested=false effective=true`；英文界面状态显示“英伟达低延迟：关 · Display sync: allow tearing”；专业页摘要只写“低延迟队列”。另从代码看出未补帧时带外队列通知失败会整段降级。DLSS 6X文件播放关/仅低排队/开/开＋增强各两轮（`fg-ab.json`）均180帧/秒、生成帧0过期，四档无可测差别。本机RTX5070在Veyra关闭时也停在P0约2730MHz，增强档在本机测不出时钟/功耗差别。

修正：`syncNvidiaLowLatencyQueue`统一低排队归属（英伟达上三档决定，其他显卡普通开关决定、英伟达选择只保留），`configurePresentation`只在英伟达适配器上折算；状态行改为无分隔符片段拼接并补17条翻译（`extract.py`→填写→`--check`缺失0）；摘要显示英伟达三档；未补帧时通知失败退回设备内标记。附带：关闭日志记录驱动Sleep耗时，测试程序新增`latency-screen[-sr]`屏幕采集场景。

构建（`tmp/claude-nvidia-ll-review-20261029/build/build.py`，并发2）：五目标78.6秒、增量16.4/4.4秒退出0；新增代码无新警告（日志中C4244来自既有PreviewView.h）。暂存：EXE、测速程序、1个QML、翻译以新文件写入`tests/claude-sr-stage-20261028/app`，97个运行组件与2.1.1供体manifest一致。

验证（脚本`tmp/claude-nvidia-ll-review-20261029/review.py`，每项≤300秒）：RepairContract 300项0失败（新增7项：归属规则4项、通知失败3项）；i18n 0失败（新增英文状态两项）；QtQuick 117/0/1既有跳过。真实GUI：AMD核显上关低排队后`requested=false effective=false`，英伟达控件显示“关”；切回英伟达重开后开＋增强恢复且驱动已启用；英文界面关/开/开＋增强在自动与垂直同步下状态无中文残留，摘要“NVIDIA Low Latency · On + Boost”。两次GUI前后原配置SHA不变、Main.qml复原，无QML错误。GPU回归9组（plain开/增强、DLSS 2X/6X、VFG、FSR、XeSS回退、NR＋SR＋DLSS、生命周期）全部通过；驱动Sleep平均约0.002毫秒、最长0.13毫秒。

效果实测（`review.py latency <场景> <倍率> 10 <显示同步>`，档位-1关/0仅低排队/1开/2开＋增强各两轮，窗口采集60fps代替采集卡；拆分脚本`latency_split.py`）：驱动Sleep平均约0.003毫秒；DLSS 2X窗口采集四档采集到呈现p50 16.87–17.03毫秒，SR 4K＋DLSS 2X 17.93–18.15毫秒，档位差别<0.2毫秒；GPU处理各档相同。无补帧窗口采集另发现与本功能无关的旧问题：呈现按首帧锚定，整场固定多等3.1–52毫秒（读到GPU完成<1毫秒），因此无补帧绝对延迟不用于档位比较。垂直同步DLSS 2X四档p50 16.87–17.05毫秒，同样无差别。未测采集卡、串流、30/40系与屏幕光电延迟。

## 2026-10-29/30 RX7000 NR接入

用户明确授权加入7000系。基线e7a9ae1，checkpoint/pre-amd-rdna3-nr-20261029；隔离分支codex/amd-rdna3-nr-20261029，不合并main、不push/Release。代码/运行协议/来源/许可/失败记录与完整命令读docs/AMD_RDNA3_NR_PLAN_2026-10-29.md，最终回执E:/项目/Veyra/reports/amd-rdna3-nr-20261029/FINAL.json。

复用RedDuke固定MIT网络层ab455d1、ZLUDA b135e23，每层独立worker，D3D12/CUDA原生共享纹理/fence；主进程不加载兼容替身。不使用ReShade/OptiScaler、游戏代理或旧帧残差。输入RGBA16F显示代理，网络每帧reset/零guide，Veyra原有HDR基底/残差/保护/历史合成保留；强度用解码混合，不随滑条重建Feature。RX7000和RX9000按真硬件选择不同后端，保存runtime数字ID4不变。Small性能模型和Original、25–100%手动内部比例在列表/节点独立保存。现有AMD1080p像素预算保持，未给7000虚开FSR4。

最终构建6.1秒退出0（logs/codex-amd-rdna3-nr-20261029/build-20261030-005622/compile.log）；CPU能力72、repair300、原lmxxf fake ABI66、GPU协议与parity54项均0失败；QtQuick123通过/0失败/1既有跳过；设置/导出冻结兼容和i18n2712条通过。真实GUI保存与重启通过，无QML错误，原用户配置SHA未变。复用原NVIDIA runner测NR+SR+DLSS2X+Boost，22.47秒通过，149处理帧/源速0.987573，回执真实位于reports/nvidia-low-latency-20261028/gpu-native-effects-2-2-rdna3-regression.json。失败夹具/编译记录完整保留，未篡改历史验收。

本地复用tests/claude-sr-stage-20261028/app，新增审计27项RX7000组件及guard shader；原NVIDIA runtime97项、正式供体manifest1730项核验不变。五个固定外部源码SHA与prepared源码核验，native worker和EXE与构建一致，未把测试copy worker装入产品runtime。310.9.16.0网络原件Valid/NVIDIA，SHA2bc19bc09a7b89dd44f73e2ac0108fcc586e2154bdd0830f242f4f040e28789f；保留本地依赖/manifest/许可，不扩展正式Release白名单。入口tests/amd-rdna3-nr-20261029/启动RX7000-NR测试.cmd，独立interactive-profile、默认不自动开媒体；启动冒烟退出0，原配置SHA不变。

本机没有RX7000，54项GPU检查使用明确copy测试worker，不是AMD推理。没有实测RX7000画质、性能、HDR、导出、采集、VRR或长时稳定；没有重跑原8K最终输出+NR+VFG危险组合。不改真实配置/驱动/已有SDK与运行组件；Lecram继续暂停。本轮清理仅自己的重复下载ZIP及数字TEMP，删除身份/路径检查与逻辑字节另记cleanup.json，不宣称物理净回收。
## 2026-10-31 用户veyra-qml(69).log补帧间歇掉帧只读排查

本次读取用户提供的7940394字节日志（SHA256 f0b04d276358e98b01fafd7bd33d61e5c0a65d270e92c268f329361905ab7d9f），22611行、3次启动，按启动/session/revision及前5秒预热分开统计；未构建、未运行软件/占用采集卡、未修改产品代码/驱动/配置/运行组件，不push/Release。代码参考3172262，不假定用户包与本机提交一致。报告及原始派生证据E:/项目/Veyra/reports/fg-intermittent-20261031/README.md、analysis.json、segments.json、intervals.csv、steady-medium.json、evidence.json；可重算脚本analyze.py。仅新增诊断文档记录。

RTX5060Ti、4K30 NV12→VFG2X/60Hz，主要稳定段NR/SR关闭。中档84.016秒原帧呈现2518，评估补帧2518，生成呈现2420、过期98（约3.89%），邮箱覆盖/无效结果新增均0；GPU补帧P95指标中位5.573ms。另1秒样本原帧+30、生成+20、过期+10、邮箱不变、提交50fps，主要定位到软件生成帧过期路径而非证明采集不稳。源码采集生成帧deadline容忍10ms；优先调查自适应配对相位、ready观察/唤醒与VSync反压，但低频日志尚不能确定每张过期帧的实际GPU完成时刻。

分开处理：部分高档配置3030候选中2302次预算准入跳过，GPU约23ms；后续高档也有接近全执行的段，不能只以23>16.7断言整体吞吐不足。显示接口错误附近Present/输出检查路径单次约0.73–1.38秒，GPU耗时仅约8ms，属于独立显示调用停顿，根触发源未证实；overlay注入存在但不能直接归罪。DLSS段1838无效明确是contentDuplicate，不是providerDisabled；不冒充DLSS错误。起流discontinuity仅source1，无持续断线/device-removed证据。没有旧版同条件对照，不能确认新版回归，也未修复。

## 2026-10-31 继续复核VRR旧问题与4K30上选择60→30

用户指出现象类似已修VRR周期查询，并询问4K30 NV12上选择60→30的影响。只读复核正式v2.1.1与3172262代码及原日志，未改产品/配置/驱动，未运行或占用采集设备。报告E:/项目/Veyra/reports/fg-intermittent-20261031/RECHECK.md，脚本recheck.py/数据vr-recheck.json；源日志SHA未变。用户暂不清楚是肉眼卡顿还是仅FPS数字下降，未把静止画面过滤直接认作可见故障。

原31分钟/3次启动共22次后台显示query，7ui/13session-start/2display-change；271.988秒连续0次query，仍有8150次FG评估及249评估后丢弃，排除旧2秒周期查询复发。10:48首次728.741ms慢呈现开始比对应display-change query早1.842秒，不能颠倒因果。正式版仍在Present owner同步查DXGI统计，和旧NVAPI VRR探测不同；逐帧查询混在callMs、每秒统计位于presentEnd之后，是待单独计时盲点，未证明其为根因。

纠正上一轮表述：generatedExpiredAfterEval合计三种s.dropped（deadline过期、输出限帧跳过、显示容量最多2ms等待失败），98不能全部称为deadline过期。中档84秒中84条限频deadline日志均expired=false，无法据此分解实际每帧原因；当前优先调查60Hz VSync容量2ms策略与限帧，但尚未有用户设备单变量复现。原README同步更正，原计数证据未改。

五次连接均3840x2160 NV12/30.000030，softwareLimiter=0。37条rate日志requested60To30为true30/false7，而active=false37；1610条frame-rate capture60To30=false、rateSkipped=0，未把30变15。源码supported只接受59–61fps。但选项仍以contentRate=5进入图，上层排除Capture60To30的输入去重，下层却仅排除Transport而开启luma SAD重复判定；正式v2.1.1同样存在。DLSS段1838次contentDuplicate、providerDisabled=0与此策略一致，不能因halfRate未激活就说开关完全无影响，也不能无原画认定1838次均误判。VFG中档无invalid/contentDuplicate仍有98评估后丢弃，故不是单一根因。后续若授权修复，须分开丢弃原因与验证未激活半帧模式下的内容合同；本轮未修改软件。

## 2026-10-31 用户澄清最初为原始时间戳、未开60→30

现场确认与最初日志一致，不能将后期contentPolicy5重复判定倒推为首发原因。已单列reports/fg-intermittent-20261031/INITIAL_TRANSPORT.md并在README置顶。最早可连续统计VFG高档rev6为contentPolicy0/requested60To30=false、无contentDuplicate，显示Automatic/displayQueuePaced=false/vrrSync=false，故后期VSync容量2ms规则也不解释该段。101.089秒3030候选中2302（75.97%）在评估前被预算准入跳过，GPU FG P95指标约23ms；原帧呈现3030、邮箱新增覆盖0。具体日志remaining17.238ms+10ms不足predicted29.847ms（减已有进度约0.181ms），admitted=false。首发主线应查高档4K VFG的预算与配对相位，尚未证明是成本估计还是相位策略错误；后期中档/同步/去重分开保留。本轮只读分析及文档，不改软件，不运行测试、不发布。
## 2026-10-31 用户补充任何补帧都一样：跨提供方复核

不得将此前高档VFG预算拒绝当作全局结论。报告reports/fg-intermittent-20261031/MULTI_PROVIDER.md；原日志还含DLSS和XeSS。XeSS行9884（10:30:19.447）Present调用80.881ms、总81.097ms，前置记录提交0.207ms；生成和节奏在代理内部，不能将0.207ms冒充GPU推理耗时。SDK各短阶段有效样本大多58–62fps、cycleMismatches=0，关闭尾窗低FPS不代表播放持续掉帧；普通frame-flow原帧30也不是XeSS最终帧率。

源码明确XeSS生成帧不经Veyra生成子帧预算/10ms期限/2ms容量分支，每帧显示统计trackScanout也排除XeSS（每秒统计仍调用）；上述机制均不能被当作全提供方同症状的唯一原因。调查范围应扩至共用采集、owner调度、呈现入口、Windows/驱动/合成及窗口状态，但现有证据不能确定同一根因。无产品修改/新构建/现场测试/发布。后续需要同设置分提供方的丢弃原因计数及API耗时分解，不能继续把单段关联提升为定论。

## 2026-10-31 补帧接近刷新率修复

用户确认“开始修”。分支claude/fg-60hz-pacing-20261031，基于c6c28b9；未合并main、未push/Release，未提交。记录docs/FG_60HZ_PACING_2026-10-31.md，回执reports/claude-fg-60hz-pacing-20261031/FINAL.json。

改动：输出不超过刷新率×1.02时生成帧等到下一帧到期前0.5 ms；输出在0.65–1.02倍时自动模式走一帧队列，迟到容忍与准入预算同步放宽（60 Hz 2X为16.2 ms）；实时VFG跳帧后前2次不计入成本；新增fg-near-refresh、fg-drops、replacedAtLeast日志。第4项到达时刻平滑未做。

命令：tmp/claude-fg-60hz-pacing-20261031/build/build.py（并发2）；check.py unit/ab/near/gpu-regress/qml/stage，sweep.py，func.py，ui_smoke.py，脚本已复制到报告tools。

失败与修正：timing测试目标不带/utf-8，包含DisplayFgBudget.h编译失败，比值断言改放realtime测试；pacing日志漏传参数编译失败；测试脚本写入NUL字符常量编译失败；首轮从构建目录运行缺DLSS运行库，FG未生效，改在共享运行目录运行。窗口输入16 ms定时器加GetTickCount只能产出约28 fps，改高精度重绘后才达到目标速率。

05:50–05:53与06:06后用户自行打开E:/App下2.1.1，首轮上限/低比值A/B被污染（GPU约48%），已移到contaminated目录并重跑；未停止用户进程，之后脚本记录userVeyraRunning。首轮用samples比较时发现自动模式samples只是下限、与垂直同步口径不同，会高估旧版丢帧，新增replacedAtLeast后重测，结果按范围报告。

结果：320 Hz自动模式比值0.74–1.0，旧版实际显示少3–15%（范围），新版被替换0、容量丢帧不超过生成帧的2%；捕获→呈现P50差≤0.3 ms，P95 0至+1.8 ms。垂直同步回放容量丢帧78–101→18–22。高于刷新率规则不生效，结果在波动内。单元回放：6000对丢153→0；VFG陷阱600对评估10→600。repair/timing/scheduler/realtime/i18n 0失败，QtQuick 123/0/1跳过，9个原生GPU场景通过，运行目录97个运行组件哈希一致。

未验：真实60 Hz屏、采集卡、RTX 5060 Ti；VFG陷阱本机不能复现，只有日志数字回放；跳帧后高成本的原因未证实。屏幕采集固定延迟修复分支也改同几个文件，未合并、未联合测试。

## 2026-10-29 屏幕采集无补帧时的首帧锚定扣留（Claude）

上级会话复查英伟达低延迟时测到：60fps窗口采集、关闭补帧时，读取→GPU就绪每帧<1ms，但每帧在Present前被固定扣留，每轮p50 3.1–52ms，等于该轮首帧的合成→读取延迟；低队列下扣留超过一个源间隔还使下一次读取晚约15ms。此问题main已有，与Reflex无关。按要求从本地main `4351bbd`新建工作树`worktrees/screen-capture-hold-20261029`（分支`claude/screen-capture-hold-20261029`），不碰共享树中未提交的低延迟改动；未提交、未合并、未push/Release，未改真实配置/驱动/运行组件。

原因：`EngineController.cpp`无补帧分支用`paceSourcePts=options.fg||!physicalCapture`。2026-09-11（history/reports/CAPTURE_LATENCY_AUDIT_2026-09-11.md）只把物理采集改为GPU就绪即呈现；1.4.2加入屏幕采集时只接入了FG成对重锚，无FG仍走文件回放的源PTS时钟——每epoch只锚一次，`deadline=host_+(pts-source_)`把首帧晚读的偏移带到整段会话。同类第二条路径：开/关补帧会重建图，新图epoch从1重新计数，最后一个FG成对锚（按PTS）可能以相同epoch号留到关闭补帧之后继续扣留，物理采集同样受影响。

修改：
- `LivePresentationTiming.h`新增`livePacesSourcePts(fg,physicalCapture,screenCapture)`：物理与屏幕采集无FG按就绪呈现；文件回放、串流（每帧重锚）和FG成对相位保持源PTS。
- `PresentationScheduler::anchored(epoch,paceSourcePts=true)`同时比较锚定模式，另一模式的锚视为未锚定；默认参数让其他调用行为不变。
- `EngineController.cpp`该段改用以上两者；屏幕无FG的`capture-timeline pacing=`由`source-pts`变为`capture-ready`。文件回放、串流与FG路径的参数与原来一致。
- 测试：`LivePresentationTimingTests`新增6项（各来源策略、首帧晚读52ms后600帧的扣留、文件回放保留PTS钟、FG锚在重复epoch中不再扣留、锚记录模式）；`PresentationPacingTests`新增`latency-screen`（60fps窗口采集、开详细帧日志；与低延迟分支同名同义，但无英伟达模式映射），1X时断言`schedulingWaitP95Ms`不超过一个显示刷新+2ms。

构建：`py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task claude-screen-capture-hold-20261029 --root E:/项目/Veyra/worktrees/screen-capture-hold-20261029 --label 2.1.1-hold --jobs 2 veyra_live_timing_tests veyra_repair_contract_tests veyra_presentation_pacing_tests veyra_live_presentation_tests`，新建`build/claude-screen-capture-hold-20261029`，配置+编译218.6秒退出0，改动文件无警告。A/B基线：detached工作树`worktrees/screen-capture-hold-main-20261029`（main加本次测试文件，引擎未修复），同脚本加`--build-dir E:/项目/Veyra/build/claude-screen-capture-hold-20261029-main --label 2.1.1-main`构建两个集成目标210.7秒退出0。

运行：`py -3.11 -X utf8 -B -I E:/项目/Veyra/tmp/claude-screen-capture-hold-20261029/run.py stage|stage-main|unit|latency 3 10|pacing …|live …`（`--main`跑基线EXE，`--warm`共用CUDA缓存）。私有运行目录`tests/claude-screen-capture-hold-20261029/app`由2.1.1 NVIDIA供体硬链接，EXE/着色器以新文件替换，97个运行组件与manifest逐一一致；基线EXE以`*_main.exe`并存，两侧着色器字节相同。每进程≤290秒，TEMP/TMP/CUDA缓存私有。

结果：
- unit：live timing 106/0（含新6项），RepairContract 272/0。RepairContract首次以0xC0000135退出，是runner没给Qt/FFmpeg DLL路径，补PATH后重跑通过。反向检查`tmp/claude-screen-capture-hold-20261029/negative/negative.py`：恢复main的策略时新检查4项失败、其余102项通过；只恢复不比较模式的`anchored`时2项FG关闭检查失败、其余104项通过。
- latency-screen A/B（RTX 5070，2560×1440@320Hz，60fps窗口，无FG，每轮10秒，关/低队列/Reflex各3轮，hold=GPU就绪→Present开始）：修复后9轮hold p50均0.002ms、p95≤0.016ms、max≤0.087ms，`pacing=capture-ready`，9/9通过，读取max≤−0.05ms，未见延后。同一工具的main基线hold p50：关4.08/32.33/27.41、低队列36.74/33.38/32.01、Reflex 36.44/29.61/36.27ms（p95最高55.4ms），低队列/Reflex 6轮读取p95延后13.9–39.1ms（其中3轮p50也延后10.5–20.2ms），`pacing=source-pts`；9轮中8轮新断言失败（关第1轮4.1ms低于320Hz阈值5.1ms，所以确定性回归以单元检查为准）。两侧read(process−pts)约−1.4ms：WGC时间戳早于读取时刻，不能当作合成→读取年龄（上级会话数据同样如此）。
- 原有节奏测试（修复版）：lifecycle 13项、回放6X垂直同步4项、screen-dlss 4X 10项（capture-pair）、screen-xess 2X 10项、回放无FG 3项（仍`source-pts`）、文件2X低队列5项、overload 9项全部通过。effects在冷CUDA缓存时“first frames”（15秒内>10帧）失败、其余5项通过：NGX初始化约7.9秒；main基线同样失败；共享缓存后修复版2/2通过。
- live presentation（修复版）：默认回放28/0、--overload 3/0、--settings-rebuild 21/0、--reset-rollback 33/0、--inactive-effects 69/0。--source-gap用120秒片源时2过4失败（EOF须90秒内到达而片源太长，首项8秒内12帧赶不上冷启动），main基线完全一致（EOS 2726/2726/2723）。改用40秒切片（`tests/claude-screen-capture-hold-20261029/media/nr-1080p30-40s.mp4`，1200帧，ffmpeg流复制）：冷缓存修复版与main都4过2失败（启动项及EOF快照1199/1198；跨epoch日志“每帧恰好呈现一次”通过），预热后修复版6/0（1200/1200/1200）。

合并提示：引擎、两个头文件与单元测试补丁可直接应用到低延迟分支提交`4edcb49`（临时索引`git apply --cached --check`）；`PresentationPacingTests.cpp`第31行冲突，该分支未提交工作区已有同义`latency-screen`，合并时保留其版本、补上本次1X扣留断言即可。

空间：新增构建411,825,958字节、工作树88,250,651字节、运行目录新文件（4个EXE+着色器）56,796,288字节、40秒切片77,515,754字节、40个证据目录66,153,977字节、日志/回执约0.33MB；基线工作树已恢复为干净后正常移除，基线构建405,895,676字节确认无reparse/进程后删除，每次运行的临时CUDA缓存84,422,224字节已回收。

未做/边界：未用采集卡（物理采集无FG本已就绪呈现，只新增FG关闭后重复epoch的处理，由单元覆盖）；未测串流；运行中切换FG的屏幕采集只做了单元检查；未重编产品`veyra_qml_ui`（同一引擎库已编译通过）及独立probe工程的`veyra_remoteplay_core_tests`（未调用`anchored`）；Present开始是CPU侧观测，不是屏幕端到端延迟；仅本机RTX 5070/320Hz。回执`reports/claude-screen-capture-hold-20261029/`（FINAL.json及各阶段JSON），日志`logs/claude-screen-capture-hold-20261029/`，证据`tests/claude-screen-capture-hold-20261029/`。

## 2026-10-31 各分支修复合入本地main

用户要求“给目前各分支的修复都合并到main去，包括Codex那边对7000系的支持，和其他的修复，处理好兼容，冲突”。覆盖此前各段“不合并main”。未push/Release，正式版仍2.1.1，真实配置/驱动/运行库不改。回执E:/项目/Veyra/reports/claude-main-integration-20261031/FINAL.json。

并入（先在`claude/main-integration-20261031`合并并测试，再快进main）：`claude/fg-60hz-pacing-20261031`（8544c0c，含英伟达低延迟4edcb49/e7a9ae1、RX7000 3172262、现场诊断记录）、`claude/screen-capture-hold-20261029`（b819891，提交时取自其工作树未提交内容）、`claude/capture-fps-audio-20261027`（54c942e）。

未并入：`codex/lecram-native-20261019`、`codex/lecram-nr-113-20261019`（暂停线）、`codex/avermedia-51-switch-20260917`（诊断存档）。远端`nrvideo/pr-31`的修复main已有等价提交51591bc。6个旧脏树未动，最新改动早于10-24，没有新近未提交的修复。

冲突：只在合并扣留修复时出现。`PresentationPacingTests.cpp`保留已有latency场景并带上1X扣留断言；`LivePresentationTimingTests.cpp`和本日志两边都留。其余自动合并，翻译2717条无缺失。

兼容修正：
- RX7000把NR后端open拆开后，CMake给`veyra_amd_nr_graph_tests`注入假适配器的字符串替换不再匹配且没有报错，128项118项失败（“requires an AMD adapter”）。改匹配新调用，匹配不上时配置直接失败；修后128项0失败。Codex当时未跑此测试。
- `PresentationPacingTests` lifecycle在2X时期望Reflex变LowQueue，PacingMode自2026-09-22已不起作用，VideoPresenter里main和合并版都没有这个转换，所以2X必失败，属过时断言。改后1X/2X通过。

构建：`tmp/claude-main-integration-20261031/build/build.py all`（并发2，-k 0），只有`veyra_fsr_probe`、`veyra_fsr_upscale_probe`失败：缺`third_party_local/amd/FidelityFX-SDK-2.3.0`，文件未被本次合并改动。其余全部通过。首次未带-k时在此停止，随后补跑。

回归（`verify.py`，运行目录tests/claude-sr-stage-20261028/app，97个运行组件哈希一致）：
- CPU/合同：timing、scheduler、realtime、repair 300、i18n、effect availability 72、effect chain、preset、qml data、playlist、game passthrough、game mode 44、AverMedia carrier/vendor/passthrough、IEC、capture audio、NR model settings全部0失败。第一轮有7项因没传参数退出，补参数后通过。
- RX7000/AMD：rdna3合同54项、lmxxf ABI、metadata、AMD合成图128项0失败；都是假provider/复制worker，不是AMD推理。
- 界面：QtQuick 123/0/1跳过，启动无QML错误，F7/F8私有配置两例通过（未注入真实按键）。
- GPU：9个原生场景、screen-dlss/vfg/xess、latency 1X三档、2X Boost、SR 2X、overload、回放6X垂直同步、lifecycle 1X/2X、settings transaction、fg settings（含backend switch）全部通过。
- 扣留修复合并后仍生效：窗口采集无补帧hold P50 0.002 ms，`capture-ready`。
- 接近刷新率合并后仍生效：回放319.2呈现/秒，旧规则samples 287、被替换≥11/秒；新规则samples 320、被替换0、容量丢帧10秒6帧。垂直同步容量丢帧29→6。窗口39.6→40.0×6在合并后旧规则也不再被替换（samples 238/239.9），新规则P95 26.2→26.5，说明此前窗口场景的丢失与WGC抖动有关。
- 实时呈现：replay、overload、settings-rebuild、reset-rollback、inactive-effects通过。`--source-gap`的EOF快照检查不稳定：合并版3次过1次，未合并main基线3次过1次，差1–2帧；“每帧恰好呈现一次”每次通过。原有问题，未修。

未解决：屏幕捕获真实程序60上限接收59.8–60.0、处理57.0–57.4（3次），120上限60.0/60.0。10-27分支测得60.0/60.0，限速器代码与该分支逐字相同；此后驱动从32.0.16.1656变为32.0.16.2101，2.1.1正式版今天也从53.55/53.72变为56.27/55.27。推断来自环境（合成时间戳抖动），但没有在今天的环境单独构建分支对比，原因未证实。

未验：RX7000实卡推理/画质/性能；真实60 Hz屏、采集卡、RTX 5060 Ti；PS5加采集卡的载波音频；串流；打包。未重跑8K最终输出+NR+VFG危险组合。

## 2026-11-01 补帧延迟不增长返工与 VFG 快模型

用户：“全部都修复，并且保持好低延迟，延迟增长是我不能接受的”；后来“我现在把我显示器调整到60hz了，你重新短测一下，而且VFG高档为什么会掉百分之20？VFG的问题也要解决”。分支claude/fg-no-latency-growth-20261101，基于main 13016a8；未提交、未合并、未push/Release。记录docs/FG_NO_LATENCY_GROWTH_2026-11-01.md，回执reports/claude-fg-sidefx-20261101/FINAL.json。

改动：撤掉自动模式队列、长等待、放宽的VFG预算；LiveArrivalSmoother平滑呈现锚点（提前0.5 ms）；垂直同步容量等待随输出间隔变化；VFG 2X赶不上刷新或预算不够时这一对改用下一档模型（显存预算余量≥4.3 GB才加载）；FgCostSettling改为空转1秒后才记预热、失败探测2/4/8秒重试。更正10-31记录里算错的三组数字（模型把落在刷新边界的呈现算早了一个刷新）。

命令：tmp/claude-fg-sidefx-20261101/build/build.py（并发2）；verify.py stage/cpu/cpu2/qml/smoke/lifecycle/gpu/live/hz60/ab，脚本已复制到报告tools。片源：`ffmpeg -i tests/nr-manual-scale-20261024/media/nr-1080p30.mp4 -t 26 -vf fps=29.87,scale=3840:2160:flags=bilinear -an -c:v h264_nvenc -preset p1 -b:v 40M -pix_fmt yuv420p card-4k.mp4`；4.6K用hevc_nvenc。

失败与修正：
- 第一个抖动钩子在引擎线程空转，挡住调度器，VFG 30×2回调P50假增1.9 ms；两组数据作废，改为等待时继续advanceLive。
- 单个离群回调会把基线带偏十几帧；改为同侧连续两个才跟随。
- P99“增长”来自每轮开头约13帧慢10 ms，新旧规则都有；统计改为跳过开头。
- 垂直同步容量等待固定1 ms在320 Hz实测丢3–6%呈现且P99无收益；改为随间隔变化。
- 快模型第一版几乎全程跑中档：高档耗时估计卡在启动时的39 ms，且新探测全被当预热不计；改为取低包络，4秒没跑过就按七折试一次，结果高档/快模型128/235对。
- 第一版4K高档在本机只要约16 ms，复现不出丢帧；在VFG工作线程加9.4 ms模拟5060 Ti。
- 用户中途叫停一轮约26分钟的320 Hz全量A/B：“为什么跑那么久？我没时间和你耗”。最终代码的320 Hz全量A/B未跑完（1/22组）。

真实60 Hz结果（每项1轮14秒，自动模式显示帧/秒是下限）：模拟5060 Ti速度高档，自动43.0→59.2，垂直同步58.2→60.0；本机速度高档自动56.7→58.5；中档自动57.6→58.8，垂直同步59.0→59.8。真实帧呈现距采集时钟线的P95：34.30对37.65，34.34对44.01，22.33对25.59，22.52对25.64。回调→呈现P95高约2 ms。显存3973→5834 MB。

回归（60 Hz屏）：cpu2 12/0；qml 123/0/1跳过；smoke无QML错误；lifecycle 2/0；gpu 20/0；live 5/1，--source-gap的EOF快照失败，同一项在未改动的main上3次也只过1次。cpu里7项无参数报用法错误，由cpu2带参数跑。翻译2715条无缺失。全量构建只有veyra_fsr_probe/veyra_fsr_upscale_probe因缺本地SDK失败（原有）。

空间：tests/claude-fg-sidefx-20261101 868 MB（含片源295 MB），tmp 98 MB，日志1.7 MB，报告0.75 MB。

未验：真实采集卡、真实5060 Ti、全屏下高档单次39.6 ms现象、模型切换的可见程度、可变刷新和144/240 Hz上的快模型。

## 2026-11-01 VFG 自动调控开关与“自动剔除重复帧”改名

用户：“这个功能的话，放到VFG的参数里面吧，叫做VFG自动调控，然后还有一个自动识别内容节奏这个东西，很多人搞不懂是啥意思，你给改成自动剔除重复帧”。同一分支，未提交。

改动：EnhancementSettings::vfgAutoRegulate（默认开，存界面偏好，不进预设，切换重建图）；列表页和节点页加开关，低档和3X以上置灰；“自动识别内容节奏”改名（QML、Status、Chain、旧版SettingsWindow、四语翻译），只改文字。翻译2718条无缺失。

验证：tmp/claude-fg-sidefx-20261101/regulate_ui.py 真实程序两次启动，默认开、置灰条件、重启保持、中英文新名称都通过，截图 reports/claude-fg-sidefx-20261101/ui-edit.png。hz60 toggle 运行中开→关→开通过。cpu2 12/0，qml 123/0/1跳过，smoke、lifecycle通过。gpu、live未重跑。全量构建340秒，只有两个fsr探针因缺SDK失败（原有）。

注意：用户中途把屏幕调回320 Hz，所以开关这轮是320 Hz，hz60-on/off/toggle.json 的文件名不代表60 Hz，看里面的refreshHz。60 Hz丢帧数据仍是上一节那轮。节点页开关没有点过。


## 2026-11-01 用户授权将Claude最新补帧返工合入main（Codex）

识别claude/fg-no-latency-growth-20261101的37个未提交文件，起点main13016a8。先保全到archives/codex-main-integration-20261101（working-files.zip、binary diff、37项SHA），检查与测试后逐字节确认产品文件未被本轮改写，原样提交6e79a5e，main --ff-only合入，无代码冲突。前后checkpoint tags见docs/MAIN_INTEGRATION_2026-11-01.md。后续仅更新文档/AGENTS，保留原分支回溯，未push/Release；正式版仍2.1.1。

本轮构建15个相关目标0.7秒通过，日志logs/codex-main-integration-20261101/build-20261101-053508/compile.log（dirty=true/head旧值为提交前事实，由before.json快照映射到fix提交）。8组CPU合同/设置通过（含repair300、NR模型设置/旧预设兼容）；QtQuick123/0/1既有跳过；GPU三组VFG4K回放运行中开关、DLSS6X、XeSS2X退出0、真实提供方生成/干净退出、无D3D12错误。GPU与offscreen QtQuick有重叠，otherVeyra为本轮测试进程，只作功能回归，不作性能结论。沿用脚本的captureToPresent字段把相对PTS和host相减，数值无意义，未采信为延迟。

真实GUI两次启动、独立profile：列表开关、低档/超过2X置灰、节点实际双向切换及置灰、中文/英文改名、保存重启均通过，无QML错误；补上Claude只加载节点页未点开关的空缺。Main.qml恢复。EXE/worker/shader与构建一致，QML/翻译一致；正式供体1730项、原默认运行组件97项核验，原用户配置7文件SHA未变；i18n2718条缺失/占位符问题0。

证据reports/codex-main-integration-20261101：before/merge/cpu-merge/qml/gpu-merge/ui-regulate/audit/FINAL.json与复现脚本；日志logs同任务；运行目录仍tests/claude-sr-stage-20261028/app。没有重做60Hz性能A/B、实卡采集/5060Ti/RX7000/VRR验收，没有重复全量测试或跑原8K危险组合；Claude的已知source-gap/FSR探针依赖问题边界保持，不冒称全部通过。仅清本轮可再生TEMP，清理逻辑字节和保留路径见cleanup.json；未测物理净回收。

## 2026-11-02 垂直同步容量等待跟随回调抖动（Claude）

用户问60 Hz垂直同步为何仍丢部分帧、有什么办法，看完选项后选“上限3 ms”。分支claude/vsync-jitter-wait-20261102从main 8535791，未提交、未merge、未push/Release。执行记录[VSYNC_JITTER_WAIT_2026-11-02](VSYNC_JITTER_WAIT_2026-11-02.md)，分析reports/claude-vsync-slots-20261102/FINDINGS.md，脚本tmp/claude-vsync-slots-20261102。

分析：现场日志`[capture-callback]`算出回调到达抖动，T911和G50为0.01–0.06 ms，KUHAIMI 4K60 Version（veyra-qml(69).log，4K30）为1.87 ms，所以11-01注入的1.9 ms只代表最后这张卡。先试“预分配刷新格点”，模型显示没有优势，撤回；屏幕刷新率匹配同样无效；只有等待时长能换丢帧，且代价随抖动增加。

改动：`liveSmoothedCapacityWaitMs`增加抖动参数，输出不高于80 fps时等待为`1+3.125×平均偏差`，下限原规则，上限3 ms；自动模式、高刷MFG、内容去重、串流不变。`[live-anchor]`加`capacityWaitMs`，`VEYRA_TEST_FIXED_CAPACITY_WAIT=1`恢复固定等待。

失败与修正：第一次构建失败（error C3493，显式捕获的lambda没有`liveArrival`），因为输出经过管道，后台任务报退出码0，那轮单测跑的是引擎未更新的程序，已作废。补捕获后69.4秒通过，并改为直接核对build.py退出码。

结果（320 Hz）：timing 151项、preview通过；cpu 14项通过，另7项是没传参数的usage退出（名单和上个任务相同）；cpu2 12/0；gpu 20/0；live 5/1，`--source-gap`失败，是已记录的不稳定项，这次没有再查。`wait sanity`注入0.05/0.6/1.9 ms，测得平均偏差0.048/0.514/1.623，等待1.15/2.60/3.00 ms，容量丢帧都是0，面板平均24.15–24.25 ms（固定规则24.33 ms）。320 Hz队列不紧张，这只说明没有副作用。

真实60 Hz（用户切屏，日志核对60.000 Hz；`wait hz60/hz60b/hz60c`共14轮全部退出0，每轮跳过前5秒）：DLSS注入1.9 ms，固定→新，少显示生成帧37.7→5.6/分（各43秒，27→4帧），上屏估算平均30.93→32.20 ms，P95 38.64→39.73，P99 39.97→40.68，最大46.68→41.69。VFG中档注入1.9 ms，5.6→2.8/分（4→2帧，样本少），平均30.78→31.17，P99 39.35→39.73，最大49.30→40.55。DLSS注入0.05 ms（等待1.02→1.15 ms，各9秒），都是0，平均30.05→29.97。上屏时刻是按刷新格点估算的，拟合误差0.16–0.89 ms。中途纠错：第一版统计含DLSS启动段，呈现P95读成34 ms，逐秒看后确认是启动的2–3秒、新旧规则都有，统计改为跳过前5秒。证据reports/claude-vsync-slots-20261102。

未验证：真实采集卡、高抖动实卡、FSR和VFG高档的60 Hz对比。未改真实配置、运行组件、采集卡。


## 2026-11-01 Codex接手Claude垂直同步3 ms等待收尾

完整核对最新Claude会话9720f799-88ff-48b9-847a-6fef8a5f00e5的用户选择、切屏确认、测试完成和额度中断。当前claude/vsync-jitter-wait-20261102基于main8535791，7文件原始SHA/ZIP/补丁保全在archives/codex-vsync-handoff-20261101。没有新功能要求，不改算法；头文件注释撤回不成立的物理上屏收益，保持Claude代码/测试主体。

本节纠正上一节“少显示生成帧”和“上屏估算”口径：14轮日志复算，DLSS高抖动稳态真实/生成提交1284/1257→1285/1281，VFG中档1284/1280→1286/1284；分别是提交差27→4、4→2，不是扫描显示计数。原panel_est.py强制每次提交占不同刷新格点，不能验证被替换帧及真实上屏延迟；+1.27/+0.39 ms和重复帧率/P95/P99等推估不作验收。原captureToPresent*混用相对PTS和host时间无意义。有效软件时刻拟合线→Present均值DLSS21.88→21.97 ms、VFG21.85→21.83 ms，不是物理延迟或零增长保证。原始报告保留，正文和当前入口纠正。

命令：python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-vsync-handoff-20261101 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.1-test --jobs 2 veyra_live_timing_tests veyra_realtime_preview_tests veyra_presentation_pacing_tests veyra_qml_ui；11.8秒退出0。reports/codex-vsync-handoff-20261101/verify.py stage/handoff：两组CPU和DLSS/VFG中档8秒实测窗口通过，真实60Hz、预算跟随至3ms、提供方实际生成、干净退出、无D3D12错误。没有重跑全量或更改显示/用户进程；继承Claude的source-gap失败如实保留。

运行目录仍tests/claude-sr-stage-20261028/app，测试入口tests/claude-fg-60hz-pacing-20261031/启动补帧刷新率测试.cmd。最终配置/运行组件SHA、清理、空间与产物在reports/codex-vsync-handoff-20261101/FINAL.json。未提交、未合并main、未push/Release；真实采集卡与物理显示延迟未验。详见docs/VSYNC_JITTER_WAIT_2026-11-02.md。

收尾核验：原用户配置7文件SHA未变、默认运行组件97项一致；EXE/worker/shader均匹配构建。自动审批两次拒绝本轮可再生TEMP清理，仅返回blocked by policy，无具体理由；未删除任何缓存，保留两个run目录共7617338逻辑字节，见cleanup.json。无物理空间回收声明。


## 2026-11-01 极简播放条音量交互修复

用户反馈难拖、输入后空白与回车不确认。在当前claude/vsync-jitter-wait-20261102保留此前未提交改动，只修QML与对应测试。FullscreenBar固定可激活标志、交互结束归还焦点，外部失焦/隐藏提交；VSlider完整按下位移、端点命中音量专用扩展、空白被动提交与键盘确认/取消/隐藏焦点清理；CineBar扩大音量区域并禁止其手势触发移动窗口；全屏编辑不自动隐藏。

构建产品与QuickTest最终0.7秒通过（并发2，build-20261101-235611）；新旧夹具分开检查后最终132/0/1既有跳过、33.4秒，包含单次快速/两端拖动、模型绑定、Return/Enter、空白、焦点、Esc及原NR控件。i18n2718条缺失/占位符0，diff检查通过。真实Windows极简窗口操作确认100%→21.95%快速拖、63回车→0.63、41点击空白→0.41，未随之移动窗口，测试观测代码已恢复为产品源码。不是声学音量测试；人工未覆盖全屏。详细记录docs/MINIMAL_VOLUME_FIX_2026-11-01.md，回执reports/codex-cinema-volume-20261101/FINAL.json。

失败/纠正：动态窗口flag导致软件渲染内容丢失，已改稳定flag；一次整轮130/2/1，快速拖改用centroid总位移，公共扩大命中影响NR选择则缩到音量opt-in，最终全过。一个原型测试进程核对PID/EXE/私有data-dir后停止；未停用户进程。首次123项使用旧夹具，未计入新测试证明。原补帧代码及原配置/运行组件保护结果、产物空间见FINAL。未提交、未合并main、未push/Release。


## 2026-11-02 全部已完成修复合入main，准备2.1.2测试包

用户授权本地合并及构建2.1.2，不发布。开工核对所有20个本地分支/13个工作树和Claude最新会话文件：所有已完成产品分支tip已是main祖先，仅Lecram两条暂停线和AverMedia诊断存档含独立提交；其他旧脏树保护原状。14未提交文件保全到archives/codex-build-2.1.2-20261102，逐SHA和工作树状态在reports同任务/before.json。提交9e836ab后main从8535791 --ff-only快进，无冲突；前态checkpoint/pre-main-2.1.2-20261102。

版本将项目/显示字符串统一到2.1.2，新增当前打包入口和测试说明；按BUILD_2.1.2_TEST_2026-11-02.md复用既有Release构建、并发2。NVIDIA沿用已核验2.1.1默认组件，AMD另加入已授权本地RX7000子集，自有worker单独编译，禁止把测试替身、用户配置和整套SDK入包。所有阶段结果、失败和最终保护核验继续记reports/codex-build-2.1.2-20261102/FINAL.json。


### 2.1.2本地测试构建交付完成

47b5e84作为已提交产品快照、PE2.1.2.0；build-recording-handoff.py按上节参数构建12目标87.8秒通过。reports/codex-build-2.1.2-20261102/run.py cpu-merge八组通过、verify.py qml132/0/1、run.py gpu-merge VFG调控切换/DLSS请求6X/XeSS2X三组实际生成/正常停止通过（不作为性能A/B）。i18n2718条缺译/占位符0。package-2.1.2.py stage/seal/cold全部通过；NVIDIA1634项/676470641字节ZIP，AMD2260项/716404207字节ZIP，27项RX7000子集单列清单。主EXE7f9ee826…，两包依赖闭包、默认运行组件SHA和PE2.1.2.0通过；应用源码ZIP和prepared网络源码ZIP、校验文件一并交付，4个未变依赖源码档在原位SHA核验。

冷启动为从ZIP实际解压、最小PATH和独立配置，NVIDIA/AMD各退出0、214/222真实提交、无QML/D3D12错误；RTX5070默认效果关闭，不替代AMD实卡。清理cleanup.ps1先校验每个文件在验证副本和保留目录都等于manifest，再删除两个重复验证目录，共2623969881逻辑字节；保留两个可直接运行目录/ZIP/源码和独立启动脚本，未测净物理回收。stage第一次因自生成未跟踪pyc正确拒绝，精确删除该单个缓存后通过，没有绕过干净源码检查。原配置7文件、旧97运行组件、旧工作树和Git refs保护结果及空间清单在FINAL。准确命令、过程与证据见docs/BUILD_2.1.2_TEST_2026-11-02.md和reports/codex-build-2.1.2-20261102/FINAL.json。后续仅文档提交，不改已打包产品；未推送或发布。


## 2026-11-02 用户现场运行只读监测（已按要求停止）

PID61528，用户直接运行2.1.2 NVIDIA包；不激活窗口、不启动额外GPU负载、不改设置/驱动/进程。reports/live-monitor-2.1.2-20261102/watch.py只读日志约120秒（UTC10:37:28–10:39:28）；用户要求停止后仅分析已保存数据，没有重启采样。当前4K60、NR1080p、VFG高2X、自动去重、Reflex增强/VRR请求；软件回调59.99–60.01，7120输入、4076有效真实帧全部提交，采集丢弃/邮箱覆盖新增0；625次候选在计算前跳过、6张生成后过期，容量/限帧丢弃新增0，另89对内容重复过滤。输出采样中位60.5、范围45–90，开头数秒45–52；本段错误/告警0、音频欠载增量0、显存3237–3254MiB。不把正常内容去重或提交FPS当物理显示证据。观察脚本的start.latest字典引用导致末态覆盖，已按独立落盘baseline.json复算增量、保留原记录并修正脚本，未采信错误零增量。简单报告及原始证据在上述reports目录。仅本工作日志追加，产品源码、用户设置和运行进程不改。

用户要求标出时间/日志交Claude：已生成reports/live-monitor-2.1.2-20261102/CLAUDE_HANDOFF.md及per-second-deltas/evidence-anchors。只复核保存数据。更正归因：UTC10:37:28–34低45FPS段，fgSkippedBeforeEval和expired增量均0，fgInvalid/contentDuplicate新增89；后段625次预算跳过与6张过期单列，不能混为同一成因。报告含PST/UTC对应、原始完整日志、固定筛选片段与行号、epoch6→7和呈现revision14→15时间。未恢复监测、未修产品或改用户设置。

## 2026-11-02 自动剔除重复帧容忍零星噪点（Claude）

用户读完上节监测交接后要求排查，结论是去重把重复帧误判成新帧（E:/项目/Veyra/reports/claude-live-monitor-20261102/FINDINGS.md）。随后用户要求按方案重修、尽量精准；VFG自动调控不要自动开启，即原方案第2项不做；PS5开着，用同一个30帧游戏实测。分支claude/dedup-precise-20261102，基于main 30337c8，未提交。上节Codex的未提交记录原样保留。

**实测**：Veyra关闭、采集卡空闲时，用已安装的ffmpeg 8.1.1以dshow原格式NV12 3840x2160@60读取T911。
- 5秒NUT原始片段，296帧，3.7GB，分析后已删：重复帧亮度最多差3级，新帧至少10.6万个分量超界。
- 失败一次：Python从管道读，10秒画面跑了39秒，ffmpeg丢帧，这轮数据作废。改为ffmpeg每秒写一段到SSD、读完即删。
- 90秒共5401个采样、没有丢帧。同一批画面上旧规则误判5次，都是单点差4级、位于HUD白字边缘；容差64时误判0次，每秒恒为30。
- cv2.imwrite不支持中文路径，裁图改用imencode后写文件。

**改动**：
- PictureCompare.h：toleranceFor=分量数/196608（4K NV12为63），超界分量不超过它仍算重复。
- EnhanceGraph：删除64×36的contentDuplicate弃帧，连同相关字段和计数。
- EngineController：[content-dedup]增加repeatMaxOver；[fg-validity]去掉contentDuplicate/both。
- CaptureCardSource：日志文字补上容差。ContentDedup.h：注释同步。时序单测新增8项。
- 失败一次：EngineController.cpp用Python整体替换时被写成LF，已恢复CRLF，git diff只含实际改动的12行。

**构建与回归**：
- build.py：veyra_live_timing_tests 19.8秒；veyra_qml_ui加三个呈现测试33.2秒；均exit 0。
- 时序单测159项全过。
- verify.py stage：运行目录EXE换为fb1e3ad7…，97个运行组件一致。
- cpu：14过，另7个缺参数打印用法退出（同前）。cpu2：12/12。gpu：20/20，无D3D12错误。
- live：5/6，--source-gap失败。gap对照1次：本分支和10-29的旧main基线同样失败，EOS都是1200/1198，属于原有问题。

**实机**：live_run.py把用户2.1.2配置复制到私有目录（原文件不改），VEYRA_VERBOSE_FRAME_LOGS=1，--exit-after 75000。
- 失败一次：第一次依靠自动恢复来源，因用户会话里恢复是关的，没有打开采集卡，作废。之后改为传入用户采集对话框给出的原样URI。
- 旧版（与2.1.2同一EXE，7f9ee826…）稳定段51秒：每秒保留30–31，有2秒到32；误判2；跳过0.58%。
- 新版稳定段57秒：每秒恒30–31；1735张重复帧里86张带超界点（最多30个、差7级），仍判为重复；误判0；跳过0.29%；过期和无效均为0。

**未验证**：其他采集卡、其他分辨率、P010实机、更吵的场景；60帧内容下VFG高档的预算跳帧（本次未改）；主观观感。
记录见docs/DEDUP_PRECISE_2026-11-02.md，回执见E:/项目/Veyra/reports/claude-dedup-precise-20261102/FINAL.json。

## 2026-11-02 去重修复合并main并重新打包2.1.2（Claude）

用户：“那不管他，把修复合并到main，然后重新打包2.1.2吧”（“他”指原有的--source-gap失败）。

**提交与合并**：
- WORKLOG里Codex未提交的监测记录，用hash-object/update-index单独暂存，原样提交为a90b4a9。
- 修复、文档和package-2.1.2.py的--task参数一起提交为358be8c。
- main从30337c8快进到358be8c，活动树回到main。
- 失败一次：为检查语法跑了py_compile，在scripts/acceptance/__pycache__生成了一个pyc。核对路径后只删除该文件，同目录10-21的旧pyc保留；stage的干净源码检查没有受影响。

**构建与检查**（任务claude-build-2.1.2-dedup-20261102）：
- build-recording-handoff.py --reconfigure --label 2.1.2，12个目标61.5秒通过，回执head为358be8c、dirty=false，主EXE 33d8e615…。
- run.py cpu-merge 8/8；verify.py qml 132/0/1；run.py gpu-merge 3/3，无D3D12错误。gpu-merge前只把共享运行目录的veyra_presentation_pacing_tests.exe换成本次构建；用户的测试实例（PID 3384）占着该目录的主程序，没有停止它，GPU短测时它也在运行。

**打包与验证**（package-2.1.2.py --task claude-build-2.1.2-dedup-20261102）：
- stage：20秒，两包通过。
- seal：147秒。NVIDIA ZIP 676472179字节/1634项，AMD ZIP 716405735字节/2260项，源码ZIP 73389714字节。
- cold：55秒。两包各约10.5秒退出0，提交214/222帧，无错误。
- cleanup.ps1核对后删除两个解压副本，合计2623978645逻辑字节；未测净物理回收。
- finalize.py：旧2.1.2包、用户配置7个文件、旧ZIP、2.1.1供体均未变。

**未验证**：AMD实卡推理；新包在真实采集卡上的效果（修复本身已在去重任务里用PS5实测）；用户主观观感。
记录见docs/BUILD_2.1.2_TEST_2026-11-02.md末节，回执见E:/项目/Veyra/reports/claude-build-2.1.2-dedup-20261102/FINAL.json。


## 2026-11-02 2.1.2公开发行准备（用户授权）

以Claude最新去重包为供体，整理2.1.1以来最终功能/修复及迁移步骤；原字节更新交流群7二维码（11月9日前），双二维码各220。正常合并远端独有star-history提交27d04bd。产品358be8c、EXE33d8e615…保持，原测试目录/进程/用户配置不动。发行新目录releases/codex-release-2.1.2-20261102，核验/上传回执reports/codex-release-2.1.2-20261102；发布状态以最终回执为准。


## 2026-11-02 2.1.2公开发行完成与远端核验

2026-11-02，已发布 [2.1.2运行包](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.2) 和 [对应源码](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.2-sources)。Latest 指向 v2.1.2，均为正式发布，非草稿/预发布。发布准备提交 `899590f6864391b89fcb24d1842e88a41addb780`；产品构建提交358be8c，主EXE33d8e615…保持。

- Veyra-2.1.2-NVIDIA-win64-portable.zip: 676597909 bytes，SHA256 `34d91df21a6a6c5928c7e32e2ce4b17fa9deaf484e9e1e4f0aaf441c1ab21142`。
- Veyra-2.1.2-AMD-win64-portable.zip: 716543875 bytes，SHA256 `94dab9547146cc595436158ab64708c7d460a9d20da602d8adae2cc4a2462c92`。

应用源码 SHA256 `950fb21830918ba8e12a4c4ead75f60022c361d8074c830dd38de4ad2c14cb15`；新增网络源码 `0b4657f1340ed4775e702a9eda27cbc558a49ee5d4a2ed25bbecdd2447d3eb48`。两个运行包只替换文档/二维码/发行元数据，旧payload新增/变动路径已记录PACKAGING.json。未改程序/QML/shader/运行组件/模型字节。原供体两个ZIP摘要校验并逐文件验证，未触碰原测试目录或用户设置。

执行：`git fetch nrvideo main --no-tags`、正常合并远端star-history；`git archive`生成899590f源码；`python -X utf8 -B scripts/acceptance/release-2.1.2.py`完成ZIP/路径/清单/模型/运行组件身份审计；`git push --atomic nrvideo main refs/tags/v2.1.2 refs/tags/v2.1.2-sources`；`gh release create --draft`、逐资产上传校验服务端摘要，先公开sources（非Latest），再公开运行包（Latest）。外部编排/回执在reports/codex-release-2.1.2-20261102。

远端核验通过：5个资产的GitHub SHA256、字节数和uploaded状态均等于本地；全部下载URL匿名HEAD为200；两张二维码实际匿名下载成功，各width220，新群码SHA256 fe347a447849bd7257ab5f343fa488e54a271ce88c4223c1b0773ccf383bc9ab与用户原图完全相同；README双语及support群码/有效期正确；发布标签解析为上述源码提交；4份固定依赖源码服务端SHA256与声明一致。

发布编排曾遇REST按tag查询草稿返回404，已改用认证release列表取得ID后操作，未误报发布成功或修改二进制。产品源码无变动，沿用Claude同一构建的针对性测试，没有重复占用采集卡。保留最新正式ZIP及对应源码、摘要和必要报告；本轮无解压副本，新增发行文件约1.37GiB，不声称测量了物理回收量。原测试包/用户配置保留。

群公告990字符，保存reports/codex-release-2.1.2-20261102/GROUP_ANNOUNCEMENT.txt，仅交付文字，未向群聊发送。


## 2026-11-02 GitHub交流群更新到8群

用户明确授权：7群已满，替换为8群原图。当前README双语、支持区、2.1.2更新说明与2.1.2/源码两个Release正文同步；有效期仍11月9日前，赞助图与双码各220布局保持。只改图片及当前入口，不重写发布标签或打包资产。执行git diff --check，推送后匿名读取当前文档/新图，对比用户原图SHA256，并核对两Release正文和所有资产id/摘要保持；具体结果及原正文保全见reports/codex-group8-qr-20261102/FINAL.json与before.json。文档更新不运行产品构建/测试。


## 2026-11-05 撤销补帧延迟预算实验

用户明确删除功能并停止研究，按失败方向记录。`git for-each-ref --contains be3f7ff`确认仅独立分支包含实验；保全未提交探针文本后 `git restore --worktree -- tests/integration/LiveLatencyBudgetProbe.cpp`，`git switch main`，`git branch -D codex/fg-latency-budget-20261104`。main基线fedd7fc，产品7个树哈希未改，未merge/push/Release。

受控清理54个实验程序／启动入口／缓存文件，完整绝对路径及SHA256见reports/fg-latency-retirement-20261105/DELETE_PLAN.json与REMOVAL.json。遍历明确跳过reparse point和用户配置目录，保留SDK、模型、shader、正式包、其他工作树及日志；逻辑文件大小不冒充实测释放空间。共享build.ninja移除，下一次须--reconfigure main。

没有找到可重复的最低差而增加预算稳定满帧案例；早期182→240包含首次加载等待，已剔除。本轮只做撤销和文档，不再运行性能试验；验证采用分支引用、代码接口搜索、产品树哈希与删除清单复核。详见[失败方向与终止记录](FG_LATENCY_BUDGET_RETIRED_2026-11-05.md)。

## 2026-11-02 全屏进度条修复

在codex/fullscreen-seek-20261102隔离修复。旧版真实Windows按下7ms后MouseArea取消；进度条遗漏于interacting，焦点被交还主窗口。纳入scrubbing、窗口移动排除、预览mask及完整隐藏条件，取消/禁用时清理120ms延迟seek。构建2.2s/最终0.7s通过；新增用例在旧代码5失败；初版完整139/2/0暴露禁用不触发cancel，修复后141/0/0（35.819s）。真实全屏3次分别提交33.770/5.902/20s，无取消，退出全屏正常；原用户配置保留。首轮人工到EOF重开未算通过，日志保全。源QML观察探针逐字节去除，使用小型2.1.2通用补丁交付，不复制完整包，不修改GitHub资产/运行库/真实配置。命令、回执与验证边界见docs/FULLSCREEN_SEEK_FIX_2026-11-02.md，FINAL与日志在E:/项目/Veyra/reports及logs/codex-fullscreen-seek-20261102。无合并main/push/新发布。


## 2026-11-02 RTX30 VFG实验兼容

用户授权移植，分支codex/vfg-ampere-20261102基于4895549。来源Xchen991/RTX30-Broadcast-FrameGen固定07536ab32a508b7daa714a4a9bda5b56f031bbc3/MIT，移植CUDA查询和内核元数据重定向，替换固定IAT地址/轮询为按名称发现和生命周期租约；私有副本不写原kernel，选中设备和当前CUDA上下文隔离，退场逐项读回指针与页保护；40/50原生无补丁。菜单、节点、硬件能力和四语提示同步，包含上一轮全屏修复。主程序增量和覆盖补丁按FINAL.json，VFG原DLL/模型不新增不改动。

构建最终4.2s通过；合同180、真实模块/62个fatbin/3轮共享租约342、能力75、VFG设置683、repair300、i18n0失败；QtQuick140/0/1。RTX5070原生GPU各质量/倍率/8与10位回归2425项0失败，最终结果和独立GUI 2X60FPS功能检查见FINAL.json。首次repair因子进程库路径缺失启动失败，补充子进程PATH后通过，失败日志保留。无30系实卡推理/画质/速度结论；不以本机50系代替。临时GUI Loader已去除，原7配置文件和5个VFG运行DLL逐摘要保护，未复制完整包。实际命令、日志、来源与局限见docs/VFG_AMPERE_PLAN_2026-11-02.md，E:/项目/Veyra/reports及logs/vfg-ampere-20261102。本轮不合main、不push/发布。

## 2026-11-03 RX7000 NR：多 GPU 时工作进程只看选中的显卡（Claude）

用户：“直接修复吧”。

**依据**：现场 7900 XTX 加 gfx1036 核显，HIP 0 号是核显。ZLUDA b135e23 有两处默认用 0 号设备：
- NVAPI 报的 LUID（Codex 已修）；
- `Context::new` 在 `hipSetDevice` 之前就建了 `alloc_stream`，导致 `cuMemAlloc` 通过核显的流去给独显显存清零。

**工作树**：独立工作树 `worktrees/rdna3-hip-visible-20261103`，分支 `claude/rdna3-hip-visible-20261103`，基于 Codex 的 `77fcd89`。共用施工树（Codex 分支 `codex/rdna3-nvapi-luid-20261103`，Codex 进程在运行）未触碰。

**改动**：
- 新增 `Rdna3HipDevices.h`：探测、按 LUID 匹配、设置 `HIP_VISIBLE_DEVICES`。
- 工作进程在加载 HIP 7 之前做设备选择，并新增 `--hip-probe` 模式。
- 新增 `tests/integration/Rdna3HipDevicesTests.cpp`，以及 CMake 目标。

**命令与结果**：
- `py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task claude-rdna3-hip-visible-20261103 --root <工作树> --label 2.1.2 --option VEYRA_RDNA3_NETWORK_SOURCE_DIR=E:/项目/Veyra/deps/amd-rdna3-nr-20261029/prepared veyra_amd_nr_worker veyra_amd_nr_test_worker veyra_rdna3_worker_diagnostics_tests veyra_rdna3_hip_devices_tests`
  - 新构建目录，43.7 秒通过。
- `veyra_rdna3_hip_devices_tests`：单元测试 15 项通过，0 失败。
- 加 `--hip C:\Windows\System32\amdhip64_6.dll`：19 项通过，0 失败。
  - 本机 gfx1036 的 LUID 0x16583 与 DXGI 一致。
  - 在进程内设置后，HIP 只剩所选设备。
  - 设置超出范围的序号后，设备数为 0。
- `veyra_amd_nr_worker.exe --hip-probe`：
  - 对 HIP 6：退出码 0，列出 1 块设备。
  - 对缺失的 HIP 7：输出 `load-failed-win32-126`，退出码 2。
- `veyra_rdna3_worker_diagnostics_tests`：14 项通过，0 失败。
- 新旧 worker 的导入 DLL 相同：d3d12、dxgi、kernel32、version。

**打包**：`tmp/claude-rdna3-hip-visible-20261103/package.py`。
- 输出：`test-packages/claude-rdna3-hip-visible-20261103/Veyra-2.1.2-RX7000-NR-multiGPU-fix2.zip`。
- 第一次生成的源码补丁带进了 Codex 的 RTX30 VFG CMake 段落，公开源码缺这些文件，会导致配置失败。改为只保留 RX7000 段落后，重放比对通过。
- 第二次运行报 `PermissionError`：shell 的当前目录停在 verify 目录里。切换目录后重跑成功。

**未做**：
- 没有在 RX7000 实卡上推理；本机没有 HIP 7。
- 没有跑 RDNA3 合同测试：改动不进入合同测试 worker。
- 未提交、未合并、未 push。

## 2026-11-02 英伟达低延迟“开＋增强”高负载提示（Claude）

用户：“那算了，加个提示好了，建议高负载的情况下开而不是开+增强，增强有概率导致掉帧”。

**依据**：现场 RTX 5090 日志（4K60 采集＋NR＋DLSS FG/VFG，见 `E:/项目/Veyra/reports/claude-ll-boost-field-20261103/FINDINGS.md`）。
- 增强档下，驱动在每个源帧读取前的 Reflex Sleep 平均 4–18 ms，最长 27 ms；补帧比应有的少 8–21%。
- “开”档的 Sleep 约 0.003 ms。两档 GPU 耗时相同。

**分支**：
- 分支 `claude/ll-boost-hint-20261102`，独立工作树 `E:/项目/Veyra/worktrees/ll-boost-hint-20261102`，基于 main `fedd7fc`。
- 共用施工树当时在 Codex 的 `codex/vfg-ampere-20261102`，Codex 进程在运行，所以没有切换或改动那棵树，也没有动它的构建目录。

**改动**：
- `qml/Veyra/NvidiaLowLatencyEditor.qml`：
  - 提示改为“减少处理排队。高负载时建议选「开」而不是「开＋增强」：增强有概率导致掉帧，还会提高 GPU 频率、增加功耗。”
  - 该行加 objectName，供测试使用。
- `i18n/catalog.json`：更新同一条目的 zh / zh-TW / en / ja，条目位置不变；格式按 `json.dumps(indent=1)` 校验后写回。
- `tests/qml/QuickSmokeTests.cpp`：模拟 `veyra` 补 4 个属性（默认值与之前未定义时等价）；注册 NvidiaLowLatencyEditor。
- 新增 `tests/qml/quick/tst_nvidia_low_latency.qml`，3 项：
  - 提示引用真实的选项文字。
  - 提示显示在选项下方。
  - 不可用时仍显示“需要 NVIDIA 显卡”。
- `tests/unit/UiLanguageTests.cpp`：新提示的英文译文须精确匹配。

**命令与结果**：
- `py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task claude-ll-boost-hint-20261102 --root <本工作树> --label 2.1.2 veyra_qml_quick_tests veyra_ui_i18n_tests`
  - 新构建目录 `build/claude-ll-boost-hint-20261102`，46.6 秒通过。
- `tmp/claude-ll-boost-hint-20261102/run_tests.py`
  - QtQuick 137/0/1（35.9 秒，含新增 3 项）。
  - i18n 0 失败。
- 离屏渲染 `reports/claude-ll-boost-hint-20261102/hint-render.png`：
  - 第一次中文全是方块：离屏平台没有中文字体。加 `QT_QPA_FONTDIR=C:/Windows/Fonts` 后正常。
  - 第二次选中高亮还没到位就截图了，等 600 ms 后重渲。

**空间**：新增工作树约 90 MB，构建目录约 47 MB。

**未做**：
- 没有构建主程序，也没有在真实界面里看。
- 没有改低延迟或驱动的行为本身。
- 未提交、未合 main、未 push。

## 2026-11-05 用户授权整合全部保留工作到本地 main，并研究 NR 网状调节

存档点8eda262／checkpoint/pre-main-integration-20261105；Claude三工作树先保存差异和文件摘要，提交3593e52（低延迟提示）、19a8680（HIP选择）、ba00ce3（三类超分，不含RIFE），再经5209442／974fa9f／79d1ac9合并。19a8680继承全屏、VFG30、NVENC及RX7000全部6个待合提交。记录冲突两侧内容，CMake保留两个新后端，能力判断同时保留Ampere VFG和流媒体，另增5条针对性断言。旧脏树不覆盖，暂停Lecram／AverMedia诊断不并，预算与RIFE产品接口扫描为空。

实际命令 `python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-main-integration-20261105 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --reconfigure --label 2.1.2-test --jobs 2 --option VEYRA_RDNA3_NETWORK_SOURCE_DIR=E:/项目/Veyra/deps/amd-rdna3-nr-20261029/prepared <19目标>`，134.4秒通过，能力断言增量1.3秒。恢复了正确main配置及patched FFmpeg。reports/main-integration-20261105/stage-and-test.py、gpu-checks.py记录完整测试命令；日志logs/codex-main-integration-20261105，私有运行tests/codex-main-integration-20261105，临时tmp/codex-main-integration-20261105。

验证：SR设置240、VFG设置683、能力80、VFG模块342、HIP单元15/真实HIP6枚举可见性19、worker诊断14、GPU协议54、原生VFG GPU2425、效果链/预设/NR模型/UI合同/i18n通过。QtQuick最终146/0/0；实际界面15项冷／热两轮通过。7组各60帧SR导出无错位；H.264/HEVC各270帧，IDR0/120/240且原始stss1/121/241。首轮测试参数及Qt模块/截图目录部署缺口保留失败，修正夹具后重测，未为夹具失败修改产品。冷启动新VFX模型12.4秒JIT曾触发无进展诊断；热缓存1.3–1.5秒无engine/QML错误，保留首开停顿限制。没有30系／RX7000本地推理或新超分HDR通过声明。上游许可原文字节保留，其新增文件EOF空行的diff-check提示不擅改许可；本轮其余差异check通过。

合并后仅删除已合入且无工作树检出的本地冗余分支，SHA/分支映射和保护检查见reports/main-integration-20261105；不删旧脏树、依赖、正式包和用户文件。NR仅完成三个设计方向研究及真实参数映射建议，未改NR界面。当前事实及最终状态读docs/MAIN_INTEGRATION_2026-11-05.md和回执FINAL.json；未push/Release。

## 2026-11-05 NR网状调节器实施

用户授权按分组网方案开分支，要求原滑条保留、开网后置灰，全部功能统一到网状面板。基线main f1f8298，分支codex/nr-web-editor-20261105。NrLayerEditor只管理所有权，完整参数提取到共享NrParameterEditor；四轴变化、六轴保护、总倍率/本层旁路在NrWebControls；NrWebPad处理拖动/键盘/数值/默认/撤销/取消。既有参数与预设结构不变，只新增UI偏好布尔白名单和只读有效保护map。没有改引擎/Shader/Runtime。

构建命令及五目标见docs/NR_WEB_EDITOR_PLAN_2026-11-05.md；首次--reconfigure121.4秒通过，快照增量1.1秒。reports/nr-web-editor-20261105/check.py记录私有部署和测试：GPU完整首轮163/0/0；加入滚动与跨层数字拖动后软件完整166/0/0，GPU Pad最终12/0/0；UI合同、i18n、NR模型均0失败，16条新增文案三语完整，extract2746条缺译/占位均0。

真实主程序nr-web-ui.qml13项及nr-web-restart.qml通过，开启SF NR CreateFeature18成功，内部792x446/输出1280x720；最后一轮engine/QML错误为空。原滑条同步、两网实际修改、自动真实系数、手动值保留、尺寸/模型额外滑条和重启恢复已验。截图nr-web-ui-final.png已查看。第一次启用SDK约8秒等待时诊断栈在nvapi/nvngx_dlssd，后恢复；保留首轮，未改无关SDK。Quick中的原PlaybackRate快照两条undefined范围警告仍在，实际程序无QML错误。

失败与修正：逗号声明语法、测试误覆盖Item.data、软件等待帧信号、恢复默认的绑定更新顺序、数字滑条跨层后连续live及release过滤、Flickable阈值后持续移动夹具。完整失败与最终命令均保留。产物tests/codex-nr-web-editor-20261105，logs同名、tmp同名；报告reports/nr-web-editor-20261105。运行库以现有测试供体硬链接只读复用，不新增整包/ZIP或复制工程；实际空间按最终回执，不以逻辑文件大小冒充物理占用。用户配置、主线和其他工作树保持，未merge/push/Release。

最终缺组件对照回归首轮165/1：测试快照只有effectCapabilities map、缺实际EffectSupport调用的effectAvailability方法，导致模拟模型控件始终可用。补齐同义只读查询后验证，不为夹具缺口改变产品可用性逻辑；此轮失败原样保留full-parity-final.log。

## 2026-11-05 NR调节方式归回参数组，补齐九项

用户纠偏后从684d906继续原分支，checkpoint/nr-web-before-inline-20261105存档。取消独立块、全局开关及灰色副本；NrLayerEditor回到一份参数树，两组独立list/web偏好。变化四轴与总量滑条、手动完整九轴与列表使用同一规格数组。删除旧NrParameterEditor/NrWebControls和只读自动map，旧全局偏好只作迁移，原自动控制保持。早期六轴/三滑条拆分不再是当前布局。

使用build-recording-handoff.py --task codex-nr-inline-editor-20261105 --root <活动树> --build-dir <共享构建> --label 2.1.2-nr-inline-test --reconfigure --jobs 2 --option VEYRA_RDNA3_NETWORK_SOURCE_DIR=E:/项目/Veyra/deps/amd-rdna3-nr-20261029/prepared构建五目标，73.9s通过。软件QtQuick170/0/0（38.98s）、GPU Pad13/0/0、分组控件11/0/0；UI合同/i18n/NR模型通过，catalog2739条缺译与占位0。真实主程序23项逐参数读回、模式独立、自动手动保留、截图及重启通过，退出0，engine/QML错误0。

用户旧测试PID23760在开工时运行，所以没有替换旧app或停止进程，另建tests/logs/tmp/codex-nr-inline-editor-20261105和reports/nr-inline-editor-20261105。运行库硬链接只读复用，未再复制完整工程/ZIP；配置迁移只复制白名单到新manual-profile，原配置不改。实际完整截图nr-web-ui.png已查看，九项标签均显示。单组截图保留透明背景，展示以整体深色面板为准。完整命令、最终SHA、空间及保护见FINAL.json；本轮不合main、不push/Release，不变更算法或导出协议，不宣称新的实卡性能收益。
## 2026-11-06 选框弹出文字“抖两下”（Claude）

分支 `claude/menu-jitter-20261106`，基线 main `f1f8298`，未提交。

**原因**：软件绘制（2.1.1 起默认）把文字横坐标向下取整到整像素。VMenu 打开的弹簧缩放在终点附近越过 1 三次（约 87、181、266 ms），每次越过都把选项文字左移 1 像素再移回，共两次。GPU 绘制下同一段弹簧是不到半像素的平滑移动，不跳。

**改动**：只在软件绘制下，弹簧第一次到达终点后，缩放和位移就停在终点；GPU 绘制以及 enter/exit 的曲线和时长不变。用户一度误以为弹簧被改掉、叫停，撤回后又确认“修复效果是正确的”，恢复原补丁。

**验证**：
- 菜单 QtQuick 测试：软件 100/150/200% 各 6/0，d3d12 100/150% 各 5/0/1。
- 全套 QtQuick：147/0/1；截图用例单独 3/0。
- 240 fps 录屏：软件原版 3 次都左跳 1 像素来回两次；修复后 3 次都一路靠拢、无回跳。GPU 修复后与原版相同。

**入口与记录**：手动入口 `tests/claude-menu-jitter-20261106/启动选框修复测试.cmd`。执行记录 `docs/MENU_TEXT_JITTER_2026-11-06.md`，回执 `E:/项目/Veyra/reports/claude-menu-jitter-20261106/FINAL.json`。

**未验证**：真实程序只在 100% 缩放下录屏；对话框等同类弹簧缩放没有测，也没有改。

## 2026-11-06 2.1.3整合与测试构建（进行中）

用户授权把Claude与Codex修复合入main并构建2.1.3测试。17工作树状态与改动SHA已保存reports/codex-build-2.1.3-20261106/BEFORE.json；Claude四文件原补丁/ZIP在archives同名目录。新菜单05181bf、NR259ef8f经e1bfbde/3556608整合，只在WORKLOG追加冲突保留双方；版本快照4fde59a，main已快进3e532a9。旧脏树不覆盖，撤销/暂停方向不恢复。
build-recording-handoff.py --task codex-build-2.1.3-20261106 --build-dir <共享构建> --reconfigure --label 2.1.3 --jobs 2 --option VEYRA_RDNA3_NETWORK_SOURCE_DIR=<prepared> 共23目标105.6秒通过，日志logs同名/build-20261106-041552，receipt为干净产品快照。后续只改打包脚本/文档，不改产品。
首次package-2.1.3.py stage在签名检查拒绝：当前PowerShell7继承的PSModulePath导致子Windows PowerShell无法加载Security模块；之前从当前shell直接核验两DLL签名均Valid。已按既有stage脚本清除该子进程PSMODULEPATH，不修改全局环境或放宽签名校验，随后重新执行。此时尚未生成app目录。验收最终结果待记录。

2.1.3打包首轮QtQuick发现QtQuick.Layouts/Shapes等模块缺失：新脚本原先排除了整个qml目录，错误地把Qt部署模块也排除。改为仅替换qml/Veyra，新增按正式供体逐项校验Qt模块；对尚未交付的两包只补回经SHA核对的原Qt模块，不重拷整包。第一轮日志/CHECKS-FIRST及payload-first保留。两个设置测试另因夹具提前创建了测试要求的新目录退出2，修正为单独output子目录；未修改产品逻辑或测试断言。

2.1.3修正后QtQuick172/0/0、菜单多DPI、NR GPU13/0+11/0、真实NR界面23项/重启、7组420帧SR对齐、双编码各270帧IDR/stss通过；详见BUILD_2.1.3_TEST_2026-11-06.md实际验证。额外pacing缺参数/输出目录夹具已纠正；冷DLSS初始化首帧15s门槛仍失败，热缓存14.3s生命周期通过、mediaSpeed0.99211；不声称解决冷启动。ACCEPTANCE.json区分首次失败与热结果。GUI观察Loader已逐字节恢复，不修改产品QML。

2.1.3两ZIP封包/逐SHA/CRC、解压最小PATH冷启动均通过（NVIDIA209/AMD207真实帧，12.5/12.61s，退出0、错误为空，RTX5070效果关闭）。SOURCE-FREEZE为b19846a，后续仅验收文档，当前产品与归档一致。最终交付及保护/清理以reports/codex-build-2.1.3-20261106/FINAL.json为准，未push/Release。

自动审批拒绝了验收解压副本递归清理和同批分支引用整理命令（CreateProcess前拒绝，原文仅blocked by policy）。没有执行删除、没有换工具绕过；两份verify副本和两个已合并分支引用仍保留。CLEANUP.json记录路径与逻辑字节，不宣称空间已回收；交付包、源码、main及全部验收结果不受影响。

## 2026-11-06 2.1.3默认中档／Boost红字重构建

用户追加要求超分默认中、低延迟警告红字且只在开＋增强出现、删除旧构建产物后重建。产品b143ebf：kDefaultVideoSrQuality=2，双重默认共用；列表/节点fresh及srQualityFor无既有档位回退一致；既有显式选择保留。NvidiaLowLatencyEditor仅available+Boost显示Theme.err警告，Off/On隐藏，缺硬件普通说明保留。更新既有UI合同及QML交互回归，没有改驱动逻辑/运行库。
新reports/codex-rebuild-2.1.3-20261106/cleanup-old.ps1先生成计划再-Execute，在已核验E盘根范围内只删除SHA匹配的构建文件，不递归删除非空目录、不跨Shell、不停止进程。9422文件逻辑8,000,253,348字节已unlink，旧交付包和验收副本已退休；保留未知/配置/日志、少量测试源码、共享构建缓存、依赖和正式版。净物理回收未测。旧interactive-NVIDIA配置仍在原位。这次有用户明确删除授权并缩小到文件白名单，自动执行通过；上轮拒绝历史保留。
后续新产物用codex-rebuild-2.1.3-20261106；构建与测试结果待FINAL.json，本记录不假定通过。完整计划docs/REBUILD_2.1.3_DEFAULTS_2026-11-06.md。

## 2026-11-06 默认中档/Boost红字重构建验证

## 本轮实际验证（2026-11-06）

产品源码7a2d15d，PE 2.1.3.0。9目标首构建127.6秒；发现预设写入格式对第二次超分默认值写死4，修正PresetStore/PresetLibrary的五处判定为统一常量后，最终增量构建11.8秒。没有改写已有明确保存的档位。

最终设置、效果链、预设库、NR模型、UI合同/i18n及翻译提取检查通过；完整软件QtQuick173/0/0，GPU低延迟提示6/0/0。实际程序新配置基础/第二次SR均为中档，三种RTX版本在没有原档位时均为中档，明确高档值保留；列表和节点逐项验证关/开不显示警告、开＋增强显示红字。截图已查看。保存4/19与低延迟“开”后重启恢复通过，无引擎/QML错误。

保留失败记录：首次旧默认判定导致设置/预设测试失败（一个测试进程退出生成转储），修正后所有相关检查通过；仅本测试的转储经路径证据和SHA核对搬至E盘日志。中间一次完整Quick有5个既有菜单几何断言失败；同源码/最终程序的菜单独立14/0和完整173/0复测通过，未确定其间歇原因，也不宣称本轮修复菜单。真实UI夹具先误用旧interfaceMode键、继而遗漏节点模式首次空图，已纠正夹具并重新用私有配置验证；不改变产品迁就夹具。

上一轮产物逐SHA清理9,422文件，逻辑8,000,253,348字节，不等于实际磁盘净释放。旧个人配置/日志、依赖、历史正式包保留。新包路径test-packages/codex-rebuild-2.1.3-20261106，独立启动器使用新的测试配置。ZIP逐文件核验、最小PATH解压播放的后续结果以本任务FINAL.json为准。NVIDIA/AMD两包本机RTX5070默认效果关的冷启动不代替AMD推理或实卡采集验收。未push/Release。

复现命令：`python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-rebuild-2.1.3-20261106 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.3 --jobs 2 --option VEYRA_RDNA3_NETWORK_SOURCE_DIR=E:/项目/Veyra/deps/amd-rdna3-nr-20261029/prepared veyra_qml_ui veyra_amd_nr_worker veyra_qml_quick_tests veyra_ui_contract_tests veyra_ui_i18n_tests veyra_video_ai_settings_tests veyra_effect_chain_tests veyra_preset_library_tests veyra_nr_model_settings_tests`。检查脚本reports/codex-rebuild-2.1.3-20261106/check.py、ui_runner.py/defaults-ui.qml/defaults-restart.qml；实际命令、环境、首败/复测和日志路径在ACCEPTANCE.json及logs同任务。封包命令为`python -X utf8 -B scripts/acceptance/package-2.1.3.py seal`及`cold`。

## 封包与清理实际完成

应用源码归档1177696、产品7a2d15d；两ZIP逐文件SHA/CRC与独立解压最小PATH播放通过（NVIDIA=207真实呈现帧, AMD=208真实呈现帧，默认效果关闭，本机RTX5070）。最终包、源代码与网络源码摘要见test-packages/codex-rebuild-2.1.3-20261106/DELIVERY.json。两包无个人配置/日志/测试程序/SDK。临时验证副本逐SHA清理5541文件，新旧交互配置、日志与最终包保留。系统自动生成的本次单测转储经路径与SHA确认已搬至E盘日志。Git仅验收文档在归档后继续更新；未push/Release。完整实际命令、首次失败、修正和日志在本任务reports/logs。

本轮临时副本清理预检首次被Windows PowerShell 5.1按本地编码误读UTF-8无BOM脚本，路径解析失败即退出，未执行删除；只给临时脚本补UTF-8 BOM后预检通过，逐SHA删除5541文件。最终交付文件与源码QML再次逐SHA核对通过，Main.qml无测试Loader残留。

## 2026-11-06 用户授权2.1.3公开发布

目标Likely7/Veyra-NRVideo，发布计划docs/RELEASE_2.1.3_EXECUTION_2026-11-06.md。2.1.2以来提交已逐项核对；原图已查看并原样复制docs/images/2.1.3/sr-comparison.png。保留群8/赞助各220；沿用重构建程序，发行仅更新文档/元数据。报告reports/codex-release-2.1.3-20261106。

## 实际公开与远端核验完成

发行准备0a09d376a7d0a185bdb1d1a54b1b666dc25e7a60，产品7a2d15d9222a98fac69e5343c01b443e1d7060be。main与v2.1.3/v2.1.3-sources已原子推送；两个Release均为公开正式发布，运行版为Latest。7个资产服务端SHA256/大小/状态及匿名下载HEAD200、群8/赞助各width220、超分原图字节、远端README/标签/Latest核验通过；4份固定依赖对应源码摘要和可访问性核验通过。

Veyra-2.1.3-NVIDIA-win64-portable.zip：726570478 bytes，SHA256 `464a46ac1874acf36e43f7d3f53db336c3e7a0c59f156237d8226d94e63f7b7f`。

Veyra-2.1.3-AMD-win64-portable.zip：717577602 bytes，SHA256 `dc1223f0aff0feb397f2c40706a3f608b9e147d5390892d7631295759e17a692`。

应用源码SHA256 `52e73bfa40422238f3fe35f7d3fbb0188c2ff759671cb6bda90a782824161d5b`。实际执行scripts/acceptance/release-2.1.3.py；git push --atomic nrvideo main refs/tags/v2.1.3 refs/tags/v2.1.3-sources；reports同任务publish.py body/drafts/sources/packages/publish/verify。AMD首次上传被原300秒脚本上限中断，服务端无残留；延长至1800秒重试，既有NVIDIA资产按摘要跳过。每个上传先核验远端摘要，再公开；源码先公开，运行版后设Latest。产品字节与供体ZIP逐文件一致，不重复占用采集卡；新产物仅在E盘。全部ZIP清单与SOURCE校验通过，无专有二进制/SDK混入源码Git，无用户配置进入运行包。群公告810字符，文件reports同任务GROUP_ANNOUNCEMENT.txt，未代发群消息。

## 2026-11-06 RTX3080三种RTX超分跳回DLSS日志诊断


用户日志35447行，SHA256 2975caad86b74be9ce09be500176a700bbbcc345db1e6eea7b6fd58df8c91df3；RTX3080 10GB，驱动32.0.16.2101。用户明确新目录解压，不归因覆盖残留。

日志第996行选择高码率，997行却accepted quality=0；第20228行从FSR选标准，20229行同样accepted quality=0。其他RTX点击没有提交对应2/17/21，未看到RTX模型创建失败。DLSS/FSR正常提交和创建。注意日志Z时间为UTC11月7日，对应客户端太平洋时间11月6日；原证据保持UTC。

源码与已发布NVIDIA ZIP核对，ProPage/NodePage均使用srQualityFor(string family,tier)；旧2.1.2 ProPage则Number(id)。本地RTX5070私有应用关闭所有效果、不打开媒体，实际菜单点击RTX三种与DLSS/FSR分别得到2/17/21/0/5，全部通过。只在私有ProPage换回旧Number(id)处理器，同样真实菜单点击得到0/0/0/0/5，与用户日志高度吻合。正式包无qmlc/jsc文件。此对照不是用户实际文件内容的证明，也不是RTX3080推理验收。

当前定位为模型ID在选择链路被错误转换的强证据，不能把责任归于GPU算力、驱动或缺DLL；下一步核对用户实际加载的qml/Veyra/ProPage.qml、NodePage.qml及EXE SHA256，确认文件和加载来源。未改产品、不发覆盖补丁、不推送或发布；不要求反复换驱动/重跑模型。证据reports/sr-menu-investigation-20261106/FINDINGS.json，命令ui_runner.py配menu-real.qml/menu-legacy.qml，实际日志logs同任务。

首个QtTest夹具when:windowShown在独立应用中未触发，已停止唯一私有路径测试进程并改Timer显式调用测试方法；两次有效检查均exit0，无engine/QML错误。未碰用户运行进程、配置和原日志。仅作为受控对照把旧处理器放入私有QML，已恢复原字节。

本轮删除SHA白名单隔离测试副本的命令被自动审批以blocked by policy拒绝，未执行；保留tests/sr-menu-investigation-20261106/app，不改shell/工具绕过，配置和日志保留。证据CLEANUP.json。产品代码和已发布包均未修改。

## 2026-11-06 2.1.3 选不了三种 RTX 视频超分：每个构建使用自己的界面编译缓存（Claude）

**状态**：分支 `claude/qmlcache-20261106`，基线 main `edd901e`，未提交。

**排查**：见 `E:/项目/Veyra/reports/claude-sr-qmlcache-20261106/FINDINGS.md`。
- 发布 ZIP 把文件时间统一成 1980-01-01，而 Qt 界面编译缓存只按“路径＋时间”判断是否过期。
- 所以 2.1.3 覆盖 2.1.2 后，沿用 2.1.2 编译的 ProPage，`Number(id)` 把三种 RTX 模型变成 DLSS。

**修复**：新增 `QmlDiskCache`。
- 启动时按 `qml/Veyra` 的内容摘要，把 `QML_DISK_CACHE_PATH` 设为 `<缓存>/qmlcache-<摘要>`。
- 外部明确设置的路径或关闭缓存的设置保留。
- 系统代码页无法表示路径时关闭缓存。
- 日志新增 `[qml-cache]` 一行。

**验证**：
- 构建 301.0 秒通过；`veyra_qml_cache_tests` 通过。
- 真实程序在“2.1.2 → 2.1.3 原地覆盖”的安装里：
  - 未修复程序：宽 150，提交 0/0/0；
  - 修复版：首次重新编译、宽 210，提交 17/2/21；第二次复用缓存；
  - 同大小、同时间地改动 ProPage 后，立即换目录并生效；改回后复用原目录。

**记录**：`docs/QML_CACHE_PER_BUILD_2026-11-06.md`，回执 `E:/项目/Veyra/reports/claude-qmlcache-20261106/FINAL.json`。

**未验证**：未在用户 RTX 3080 上验证，代码页回退分支未实测，未重跑全套 QtQuick。


## 2026-11-06 Issue #88：RX 9060 XT 开 AMD NR 第一帧崩溃，改为 HIP 子进程自检（Claude）

**状态**：分支 `claude/issue88-hip-preflight-20261106`，基线 main `edd901e`（代码与 2.1.3 `7a2d15d` 相同），未提交，未在 issue 上回复。

**证据**（报告人 zip）：14 次崩溃都在 `amdhip64_7.dll+0x4A40A0`，都是读地址 0x390。
- 自写 minidump 读取脚本显示，崩溃线程是 HIP 内部线程；同一时刻，播放线程停在 lmxxf 网络初始化的 `hipStreamCreate`（`LmxxfNrRuntime.dll+0xA4A2E`，前后操作名 hipInit/device/stream）。
- HIP 和 COMGR 都来自驱动的 System32。
- 上游 lmxxf issue 18：另一台 RX 9060 XT 在 Magpie 里能正常跑同一套内核。Veyra 进程默认处于 Realtime GPU 调度等级，是最可疑的差异，未证实。
- 本机核显 + HIP 6 在四种进程状态下创建流都正常，不能代表 RDNA4。

**修复**：新增 `AmdHipPreflight`。
- `LmxxfNrBackend::open` 在 Create 之前，让本程序以 `--amd-hip-preflight` 子进程模式先在同一块卡上执行 D3D12、调度等级、hipInit、按 LUID 选卡、hipSetDevice、hipStreamCreate、显存清零。
- 当前等级失败时依次试 High、Normal，第一个通过的等级通过新的 `setGpuPriorityComputeCap` 应用到本进程。
- 全部失败则拒绝 AMD NR，播放继续。

**验证**：
- 构建 295.5 秒，增量 9.6 秒。
- 新单测在本机核显上全部通过：真实调度等级 5→4→2→5；正常、只在 Realtime 崩溃、每档都崩溃、缓存、缺库。
- 原 AMD 合成图 128/0、lmxxf ABI 66/0。
- 真实 exe 子进程模式无钩子退出码 0，加钩子 0xC0000005；普通启动冒烟正常。

**交付**：测试补丁 `test-packages/claude-issue88-20261106/Veyra-2.1.3-issue88-test.zip`。

**记录**：`docs/ISSUE88_AMD_HIP_PREFLIGHT_2026-11-06.md`，报告 `E:/项目/Veyra/reports/claude-issue88-20261106/`。

**未验证**：RDNA4/HIP 7 实卡结果要等报告人运行；本机走不到 lmxxf 真实路径。

# Claude两项修复合并与组合验收（2026-11-06）

用户要求合并Claude最新修复到main。开工main edd901e，存档checkpoint/pre-claude-fixes-merge-20261106。工作树仍为E:/项目/Veyra/worktrees/screen-recording-fix-20261022。

- claude/qmlcache-20261106：将原未提交7文件保存为a66f7e9，merge a625787。QML内容摘要隔离编译缓存；保留外部环境设置，不删除旧缓存。
- claude/issue88-hip-preflight-20261106：原未提交10文件保存为b15152b，merge f3b103d。AMD lmxxf建立前运行独立HIP自检，按通过的等级限制调度，全部失败拒绝开启NR。RX9060XT现场根因仍未证明为Realtime，属于崩溃前置防护，不宣称已在该卡治愈。
- CMake/main.cpp自动合并成功；唯一WORKLOG冲突按原始共同前缀保留两边完整追加内容。原两个工作树干净，无SDK/DLL/模型入Git，不恢复暂停Lecram或撤销预算/RIFE。外部NR优化只是调研，没有产品代码可合。

组合构建f3b103d，8目标86.8秒通过，标签2.1.3-integration-test，复用build/claude-screen-recording-20261022；不是公开正式包。实际命令在logs/codex-claude-merge-20261106/build-20261106-204917/receipt.json，入口build-recording-handoff.py --reconfigure --jobs 2，目标qml_ui/qml_cache_tests/amd_hip_preflight_tests/lmxxf_nr_tests/amd_nr_graph_tests/qml_quick_tests/ui_contract_tests/ui_i18n_tests。

验收：QML缓存单测通过；HIP自检本机核显/HIP6真实子进程及调度5→4→2→5、单档崩溃降级、全部崩溃拒绝、缓存和缺库路径通过；UI合同、i18n/提取通过；完整软件Quick173/0/0。AMD合成图128/0（HDR108、D3D12调试层0错误）、lmxxf ABI66/0，不是RDNA4推理。

合并主程序实际--amd-hip-preflight：正常exit0/done ok，受控stream崩溃exit0xC0000005，未启动Qt界面。实际普通程序使用隔离配置、关闭所有效果且不打开视频，开启QML编译缓存进行真实下拉点击，首次和再次均为RTX标准2/高码率17/流媒体21，DLSS0、FSR5；无engine/QML错误。再次启动的ProPage缓存mtime与SHA完全不变，证实复用。私有Main探针已恢复源码原字节。命令check.py、amd-regression.py gpu --task codex-claude-merge-20261106、ui_runner.py配menu-real.qml；日志和JSON在reports/logs同任务。

本轮首个缓存单测调用漏传必需的新scratch目录，exit2 usage，已补参数单独复测通过，保留CHECKS.json首败与QML-CACHE-CORRECTED.json，不重跑已通过无关检查。未碰用户运行进程/配置，未发布新包、未push；当前GitHub仍2.1.3。现有测试副本保留作本轮可用组合构建，不声称删除或回收。真实RX9060XT/HIP7推理仍需现场验收。

此前Codex私有UI测试设置QML_DISABLE_DISK_CACHE=1，验证了ID映射却漏掉升级缓存条件。Claude在保留缓存的真实跨版路径复现了旧ProPage执行Number(id)并产生0/0/0。今后界面升级验收至少包含开启缓存的首次/再次启动及同路径跨版升级，不以禁用缓存的孤立通过替代。


## 2026-11-06 项目产物安全清理

删除122372文件，逻辑53.72 GiB，E盘实测可用净增33.73 GiB；项目路径累计152.89→99.28 GiB。34关键文件/正式与源码ZIP SHA不变，19工作树原HEAD/修改清单不变，依赖/Junction/用户配置/当前build与app保留。只清编译中间文件、旧测试部署与未发布包、私有缓存、旧性能读回；保留修改与用户数据候选315项，首次预检20个Profile命名obj保守排除。单文件1.4.0旧下载ZIP删除被自动审批blocked by policy拒绝，未执行、未绕过，仍保留。详情docs/PROJECT_CLEANUP_2026-11-06.md和reports/codex-project-cleanup-20261106/FINAL.json，命令及逐文件证据在同任务。产品代码/正式包不改，未push/发布。

## 2026-11-07 NR 推理复用（自动推理复用，Claude，未提交）

**来由**：用户不复制、不移植 SAOG0721/Magpie 代码，选了自研方案 A，要求开关名为“自动推理复用”，另提供手动 1/2、1/3、1/4。

- 分支 `claude/nr-reuse-20261107`，基于 main 0079ed9；
- 工作树 `worktrees/claude-nr-reuse-20261107`，构建目录 `build/claude-nr-reuse-20261107`；
- 没有动共用施工树和当前可用构建。

**行为**：

- 只用于实时预览。复用帧不跑 NR，输出“本帧源 + 上一推理帧的 NR 变化”，变化按光流搬运。
- 变化拆成两部分：邻域均值按 3×3 邻域是否匹配决定是否搬；细节只在本像素细节也一致时才搬。对不上、出界或在保护区内时显示原图。
- 复用帧之后一定重新推理。那一帧给 NR 和时域稳定器的运动换成串接后的运动。
- 手动 1/2、1/3、1/4 表示每 2/3/4 帧复用 1 帧。
- 自动由 AutoNrReuseController 选档：平均增强耗时对比 80% 帧间隔，超预算 0.5 秒升档；预测降档仍低于 0.85 倍预算并持续 3 秒才降档；最多每 2 帧复用 1 帧。
- 开关切换会重建图，档位之间实时切换。
- 暂停时若最后一帧是复用帧，补做一次完整推理重绘。
- 导出、图片、预热图、最近图缓存、COMPUTE 准入和自动 NR 尺寸池都不收复用配置。

**验证**：

- 新单测 33/0，新 GPU 测试 7/0（调试层 0）；
- QtQuick 172/0/1；
- 设置、预设、合同、翻译、抗闪烁、稳定器 GPU 回归通过；设置事务和 AMD 合成图 128/0 在运行目录内通过。
- 真实程序：
  - 1 层 4K60，1/2 时平均增强耗时 4.49 → 3.11 ms；
  - 4 层超载，自动约 2 秒升到每 4 帧复用 1 帧，15.24 → 11.64 ms，跳帧停止；
  - 实时切档和暂停重绘通过。
- 画质（对比每帧推理）：720p 真实平移，复用帧平均差 0.70/255、PSNR 45.7 dB；合成测试卡上差异集中在随机噪点块和移动细线。

**记录**：`docs/NR_INFERENCE_REUSE_2026-11-07.md`，回执 `E:/项目/Veyra/reports/claude-nr-reuse-20261107/FINAL.json`。手动入口 `tests/claude-nr-reuse-20261107/启动推理复用测试.cmd`，独立配置。

**范围**：未打包、未提交、未合 main、未 push。只在本机 RTX 5070 验证，其他显卡、HDR、节点模式、采集卡未验证。

## 2026-11-07 NR 推理复用界面调整、提交 fps 的 1% low、色温冷端修正（Claude，未提交）

同一工作树 `worktrees/claude-nr-reuse-20261107`，按用户截图反馈修改：

- **NR 推理复用**：
  - 去掉“已复用 N 帧”；
  - 卡片改名“NR 自动推理复用”；
  - “输出稳定器 · 抗闪烁”“NR 自动推理复用”“NR 全局保护区域”挪进“NR 画面增强”，与 NR 层并列；
  - 复用帧给 NR 阶段记零长度计时样本，底部阶段耗时的平均随复用实时下降（4 层 4K60：NR 第4层 3.50 → 1.77 ms，总 16.24 → 8.36 ms），P95 仍是单次推理；自动档改用 P95 估算单次推理成本。
- **图标**：两张卡的 `shield` 图标原本不在图标库，一直空白，已补 Lucide shield 并重新生成 IconData。
- **帧率卡**：“显示 fps”从未接入测量、永远未测，已删除。RTSS 也是按 Present 计帧，等同于提交 fps。
  - 现在提交 fps 是主数字，旁边显示 1% low，算法为最近 10 秒 Present 间隔的第 99 百分位；三处界面统一；
  - 实测“60.0 提交 fps | 39.5 1% low”。
- **色温**：普朗克曲线 2222–4000 K 段 y 常数项写错（−0.0317，应为 −0.1675），−100 时蓝通道 ×23、在约 −70 处突跳。已修正，并把冷端按迈尔德与暖端镜像（−100 = 4333 K），暖端不变；真实画面 −100 偏冷但不爆。

**验证**：
- 新单测：NR 复用 33/0、播放计时 164（含 1% low 5 项）、色彩表 54（含色温 3 项）；
- 色彩 GPU 通过，slot 回归在运行目录内 12/12，QtQuick 172/0/1，翻译 0 缺失。

**记录**：`docs/NR_INFERENCE_REUSE_2026-11-07.md`、`docs/FPS_LOW1_AND_COLOR_TEMPERATURE_2026-11-07.md`，回执 `E:/项目/Veyra/reports/claude-nr-reuse-20261107/FINAL.json`。

**范围**：未提交、未合 main、未 push；只在本机 RTX 5070 验证，没有与 RTSS 读数逐帧对照。


## 2026-11-08 接手Claude：音量记忆与全后端双重超分

读取Claude最新会话9720f799，原任务为“音量每次回100%”“其他超分也支持双重”。独立树worktrees/claude-volume-dual-sr-20261108，分支claude/volume-dual-sr-20261108，基线0079ed9；原20文件逐SHA核对未改字节，保存产品提交356013b。音量500ms防抖及退出保存；双重SR扩展DLSS/FSR，两个独立时域实例/历史、运动坐标、生命周期和内存估算，UI两模式共用并支持混合算法，新格式与旁文件保护旧设置。

Claude初次构建305.9s，原完整Quick172/0/1、25 GPU用例、原双重/超采样、真实UI、设置事务及导出通过；本机RTX5070。Codex补真实程序音量23%立刻退出/重启/越界值，保持编译缓存；设置274/0、效果链和预设库通过；给单个跳过的栅格测试显式目录后成功保存6图。六组既有NVENC导出重新比对360帧，错位0，不冒充画质全面验收。原启动器cmd引号/控制字符/工作目录问题已修并实际运行、独立配置、定时退出通过。未改用户配置/其他进程/运行库或驱动。

最终命令build-recording-handoff.py --task claude-volume-dual-sr-20261108 --root E:/项目/Veyra/worktrees/claude-volume-dual-sr-20261108 --label 2.1.3-volume-dual-sr-test --jobs 2，12目标，干净产品提交增量1.0s通过；完整目标及receipt见docs/VOLUME_DUAL_SR_2026-11-08.md和logs同任务/build-20261108-023124。EXE91b93b45…与既有验收字节相同，未因文档变化盲目重测全套。

独立命令：python -X utf8 -B E:/项目/Veyra/reports/claude-volume-dual-sr-20261108/codex_verify.py --remaining；full_align.py 对六个tests同任务/out/*.mp4与源pan720p-16s.mp4比较。首个设置测试误先建scratch触发exit2，改为不存在路径后274/0；之前失败日志保留。Claude旧RTX-only断言、默认档位和错误尺寸测试输入的修正也保留记录。

报告reports/claude-volume-dual-sr-20261108/FINAL.json；手动入口tests同任务/启动音量与双重超分测试.cmd，manual-profile独立；docs/VOLUME_DUAL_SR_2026-11-08.md说明限制。只保留任务现有可用stage/build/证据，未多做重复整包。本轮未合main、未push/Release；NR推理复用独立分支保持原状态，无AMD实卡验收，不重跑历史8K+NR+VFG卡死组合。


## 2026-11-08 录制、HDR超分、DLAA交接与11条审查修复

工作树 `E:/项目/Veyra/worktrees/claude-record-hdr-dlaa-20261108`，分支 `claude/record-hdr-dlaa-20261108`，基线 `84e2cb5`。Claude主体完成后接手，原23文件SHA快照在任务报告目录。最新用户追加要求修复Claude审查的11条。原始审查与处理逐项见 `reports/claude-record-hdr-dlaa-20261108/CLAUDE-REVIEW.json` 和 `AUDIT-RESOLUTION.json`，细节见 `docs/RECORD_HDR_DLAA_2026-11-08.md`。

构建 `python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task claude-record-hdr-dlaa-20261108 --root E:/项目/Veyra/worktrees/claude-record-hdr-dlaa-20261108 --label 2.1.3-record-hdr-dlaa-test --jobs 2 veyra_qml_ui veyra_anti_alias_gpu_tests veyra_preset_library_tests veyra_effect_chain_tests veyra_video_ai_settings_tests veyra_ui_contract_tests veyra_settings_transaction_tests veyra_qml_quick_tests veyra_ui_i18n_tests veyra_sr_quality_tests`。初次Codex构建118.3s，审查后增量72.3s。主程序 `52a86650…`，同任务build和app，不制作额外发布包。

验收运行 `python -X utf8 -B E:/项目/Veyra/reports/claude-record-hdr-dlaa-20261108/audit_checks.py` 与 `quick_run.py suite-audit`。30次调用通过，QtQuick175/0/0，设置274/0，设置事务D3D12错误0，1440p DLAA 3个历史帧获得光流，DLSS/FSR HDR色块通过，8组HDR双重超分通过。先前合并运行SDR后超时，分算法对重跑并独立执行事务检查。预设同TEMP两次通过。真实F8开停各记录Qt Quick实际事件，进出全屏无额外录制请求，431帧及文件完整性核对通过。现场旧日志不含触发源，AMD实卡和采集卡现场未验。

独立配置入口 `E:/项目/Veyra/tests/claude-record-hdr-dlaa-20261108/启动录制HDR与DLAA测试.cmd`。新增约9.1 MB录制证据及测试日志，复用单份当前测试程序。已核验旧app213重复副本1,079,122,186字节，自动审批blocked by policy拒绝删除，未绕过。最终回执同任务FINAL.json。未合main、未推送、未发布。用户要求汇报后正常关机。


## 2026-11-08 当前修复整合到本地 main

用户暂停防闪烁并授权本地合并。main从0079ed9，经8123c82（含356013b、84e2cb5）与原39文件a375afa整合成77d6c09。WORKLOG保留两边追加；合并显存估算，DLAA保留相邻帧光流，NR历史可使用跨帧运动。

执行 `python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-main-fixes-20261108 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.3-main-fixes-test --jobs 2 --reconfigure --option VEYRA_RDNA3_NETWORK_SOURCE_DIR=E:/项目/Veyra/deps/amd-rdna3-nr-20261029/prepared`，16目标清单在build-20261108-214335/receipt.json，147.7s。实际命令与结果另见reports同任务verify.py、quick_retry.py、CHECKS.json、QUICK-RETRY.json、EXPORT-ALIGNMENT.txt和FINAL.json。

首轮QtQuick退出0xC0000409，固定SDK环境独立复跑175/0/0；不推断原因。真实1440p/4K SR＋DLAA＋NR复用通过，音量29%重启通过；设置事务0 D3D错误，AMD模拟128/0，混合4K导出60帧无错位。复用原build及测试app，101运行DLL核验，保留现有测试和证据；无新完整包。文档docs/MAIN_FIXES_INTEGRATION_2026-11-08.md，入口tests/codex-main-fixes-20261108/启动main组合测试.cmd。

## 2026-11-08 可选虚拟扬声器

隔离分支 `codex/virtual-capture-audio-20261108` 从本地 main `34a72ee` 开始。采集卡面板按系统播放端点识别基础版 VB-CABLE。安装和卸载均从说明及确认弹窗启动 VB-Audio 原安装器。确认后才从官网下载 Pack46，核验 ZIP 和安装器 SHA-256。Authenticode 实查为 Valid，核验结果在 `logs/virtual-capture-audio-20261108/vendor-verification.json`。驱动独立于 Veyra 版本，启动或更新不会触发安装。使用说明从 Windows「声音 → 录制」进入所选采集音频设备的「侦听」属性。

新增专用 eRender Loopback，明确选择 VB-CABLE 播放端点后接入既有 CaptureAudioSession。保留音画同步、输出路由和音频选择持久化。渲染器在实际解析输出后仍禁止回灌同一端点。普通录音设备、DirectShow 和原有连接串继续使用各自的路径。

使用 MSVC 2022 的 CMake 对 `build/claude-screen-recording-20261022` 执行 `--build --parallel 2 --target veyra_qml_ui veyra_wasapi_input_tests veyra_qml_quick_tests veyra_ui_contract_tests`，最终增量通过。WASAPI `--offline` 19/0，`--blocked-output` 2/0 且提交音频帧为零，UI contract 包含新模式端点保存和加载。QtQuick 软件渲染 175/0/0。首次 QuickTest 用错 Qt 导入环境，按实际 Qt SDK 路径重新运行。真实 QML 实例核对未安装状态、安装说明、取消不启动安装、卸载确认。快捷按钮实际打开 Windows 录制标签，验证后关闭窗口。翻译目录检查无缺失和占位符错误。

日志位于 `E:/项目/Veyra/logs/virtual-capture-audio-20261108`。本机测试入口为 `E:/项目/Veyra/tests/virtual-capture-audio-20261108/启动虚拟扬声器测试.cmd`，使用独立配置与现有运行时供体。验收没有实际安装或移除系统驱动，故障采集卡的侦听转接和端到端听感仍需实卡复测。本轮在本地隔离分支交付。

## 2026-11-09 虚拟扬声器离线安装

在 `codex/virtual-capture-audio-20261108` 续作。Veyra 里显示「Veyra 虚拟扬声器」。Windows 继续注册 VB-Audio 原签名驱动的播放端点，使用说明提供从播放设备属性将 CABLE Input 改名为「Veyra 采集音频」的步骤。设备识别继续按适配器名称，音频选择仍按稳定端点 ID 保存。

构建选项 `-DVEYRA_VB_CABLE_PACKAGE=E:/项目/Veyra/deps/vb-audio/pack46/VBCABLE_Driver_Pack46.zip` 将 SHA-256 固定的 1,324,680 字节原 ZIP 编入 `veyra_qml_ui.exe`。使用 [VB-Audio 原包](https://download.vb-audio.com/Download_CABLE/VBCABLE_Driver_Pack46.zip) 和厂商署名说明。正式和测试打包都沿用已编入资源的 EXE。纯源码构建可以留空此选项，此时没有离线安装包。应用内安装和卸载读取同一内置资源，确认前不会启动安装器，安装包不进入源码 Git。

MSVC/CMake 使用共享构建目录按上述选项重新配置，再以 `--parallel 2 --target veyra_qml_ui` 构建成功。字节比对证实原 ZIP 在 EXE 中恰好出现一次且完整一致。真实 QML 验证离线资源可读、名称与说明、安装与卸载确认，以及取消无安装动作。多语言目录无缺失和占位符错误。日志 `E:/项目/Veyra/logs/offline-virtual-capture-audio-20261109`。本机入口 `E:/项目/Veyra/tests/offline-virtual-capture-audio-20261109/启动离线虚拟扬声器测试.cmd`。本轮未在系统安装驱动或修改 Windows 端点名称。

## 2026-11-09 2.1.4 本地测试包与虚拟音频实机验收进度

产品提交 `5ca4b82`。共享构建用 MSVC 2022 和 CMake 重新配置 `-DVEYRA_DISPLAY_VERSION=2.1.4` 与固定的 `VEYRA_VB_CABLE_PACKAGE`，以两路并发构建 QML、WASAPI、UI contract 和 QtQuick，另构建 capture audio 测试。PE 文件与产品版本均为 2.1.4。QtQuick 175/0/0，WASAPI 离线 19/0、防回灌 2/0，UI contract 通过。合成采集 PCM 经真实 WASAPI 输出的同步测试通过，手动补偿为 100 ms。该测试覆盖现有 PCM 同步管线。

在实际软件的采集卡面板确认安装，内置 ZIP 经校验和解压后成功启动 VB-Audio 2.1.5.8 安装器。对 Install Driver 的两次桌面自动点击未推进安装，系统未注册 CABLE 端点。已把按钮交给用户操作。独立 FFmpeg DirectShow 测试 T911 HDMI 3 秒得到 308700 个样本，最大 −80.8 dBFS。未观察到可用于比较延迟的节目声音。未把安装器启动或合成 PCM 测试计为故障采集卡的侦听取音验收。

从哈希锁定的 2.1.3 NVIDIA 和 AMD 正式便携 ZIP 复用供应商运行时。替换本轮构建的 EXE、QML、着色器、翻译和本地测试说明，逐文件核验两个新 ZIP 的大小和 SHA-256。两个解压形态在最小 PATH 与独立配置下均播放 H.264 测试素材并提交 90 个真实源帧。档案在 `E:/项目/Veyra/test-packages/2.1.4-virtual-audio-20261109`。打包脚本与最终回执在 `reports/virtual-capture-acceptance-2.1.4-20261109`，构建和测试日志在同名 `logs` 目录。核验后清理了重复的临时解压目录。当前为本地隔离分支测试包。

## 2026-11-09 虚拟扬声器面板与独立端点可行性

采集卡面板独立显示安装状态、使用说明和卸载。采集运行时允许查看卸载说明，确认按钮在采集结束前禁用。弹窗内的断开动作由用户触发，后端在打开卸载器前复查最新引擎状态。安装器运行期间禁止以同一虚拟端点开始采集。

MSVC 2022 在 `build/claude-screen-recording-20261022` 执行 `cmake --build <build-dir> --parallel 2 --target veyra_qml_ui veyra_qml_quick_tests`，成功。QtQuick 175/0/0，翻译检查 0 缺失、0 占位错误。执行 `python -X utf8 -B E:/项目/Veyra/tests/virtual-audio-controls-20261109/run-controls-test.py`。真实安装检测和 Windows 小窗口采集覆盖查看说明、取消仍采集、主动断开、停止状态后启用确认。未安装界面使用独立 QML 副本模拟，确认入口和取消通过。各测试使用独立配置，未执行系统驱动卸载。证据在 `E:/项目/Veyra/logs/virtual-audio-controls-20261109`。

用户已运行的 2.1.4 现场日志 `test-packages/2.1.4-virtual-audio-20261109/Veyra-2.1.4-NVIDIA-win64-portable/logs/veyra-qml.log` 第 2024、2066、4705、4710 行表明虚拟端点回录已启动、Realtek 输出已打开、累计 25000 个 WASAPI 数据包且该时刻 PCM 电平非零、无欠载。音画补偿为 0 ms，现场未测手动偏移和物理端到端延迟。

覆盖包 `E:/项目/Veyra/test-packages/virtual-audio-controls-20261109/Veyra-2.1.4-virtual-audio-controls-win64-overlay.zip` 含 EXE 与两个 QML 文件，校验两个 2.1.4 原包均有对应位置，逐文件比对和 ZIP 校验通过，内嵌 VB-CABLE ZIP 与原包字节一致。独立测试入口 `tests/virtual-audio-controls-20261109/启动虚拟扬声器面板测试.cmd`。用户正在运行的目录不变。

VB-Audio 许可允许在符合捐赠软件条款时附带原安装包，未找到可修改的 VB-CABLE 源码。独立 Veyra 播放端点可参考 Microsoft SysVAD 的 WaveRT 播放部分，使用 Windows 共享模式 WASAPI 软件回录，继续接入 Veyra 现有同步管线。VirtualDrivers 的播放端点为另一源码参考，其 Microsoft 衍生部分仍为 MS-PL。此轮只核实可行性，本机 SDK 未见 WDK 内核头和 Inf2Cat，Secure Boot 已开启。独立驱动的构建、签名与安装验收单独进行。

## 2026-11-09 用户决定继续使用 VB-Audio

后续虚拟扬声器工作沿用本分支的原版 VB-CABLE Pack46、应用内离线安装及现有 WASAPI 回录。已安装的设备随 Veyra 升级继续复用。自研驱动原型留在独立分支 `codex/veyra-native-audio-20261109`（`f562770`）作为存档，暂停推进，不纳入后续构建或合并。可用的 2.1.4 面板覆盖包见上一节。

## 2026-11-09 2.1.4 本地待发布重构建

基线 `6c84bd2a84a2e97b85de3d75dfe3d08b9dcd243d`，包含本地 main `34a72ee` 及其后 VB-CABLE 面板修复。执行 `scripts/acceptance/build-recording-handoff.py --task codex-release-2.1.4-20261109 --label 2.1.4 --jobs 2`，使用新构建目录和固定 AMD 网络源码及 Pack46。14 目标干净构建 306.6 秒，PE 2.1.4.0。EXE SHA-256 `f3201556663aca24880e172d0155207e951f4a212f59c449c495a84a8a9a750f`。补编此前随包的 `veyra_shader_test_pattern` 后重新打包。构建回执 `logs/codex-release-2.1.4-20261109/build-20261109-071334/receipt.json`。

两套正式 2.1.3 ZIP 作为哈希锁定的运行库供体，保留其对应源码及许可。本轮替换为新 EXE、QML、翻译和着色器，内嵌 Pack46 原 ZIP 核对通过，安装器 Authenticode Valid。逐文件比对验证 NVIDIA 1655 项、AMD 2279 项，含各自运行时和源资产清单。无自研驱动、用户配置、日志或测试程序进入 ZIP。应用源码 ZIP 精确对应产品提交，RX 7000 网络源码沿用上版同一字节内容。

执行 `reports/codex-release-2.1.4-20261109/verify.py contracts` 和 `portable`。Qt Quick 175/0/0，WASAPI 合同 19/0、防回灌 2/0，合成 PCM 经真实 WASAPI 的手动偏移 100 ms。两包最小 PATH 冷启动各呈现 90 个真实文件帧。RTX 5070 上 NR 复用、DLAA 1440p 光流及 DLAA/FSR/DLSS HDR 回归通过。采集音频面板识别既有驱动，取消与断开后确认通过。私有目录从 2.1.3 同目录覆盖到 2.1.4，旧缓存保留，新缓存 81 个文件第二次复用。临时解压清理首次遇 Windows 文件占用，重试已全部移除。AMD 包仅在本机验证启动与播放，无本轮 AMD 实卡推理或驱动重装验收。

交付目录 `E:/项目/Veyra/releases/codex-release-2.1.4-20261109`，含 NVIDIA、AMD、应用源码、RX 7000 网络源码、校验和与双语更新说明。最终回执 `E:/项目/Veyra/reports/codex-release-2.1.4-20261109/FINAL.json`。本地待发布，未合并 main 或执行 GitHub 发布。


## 2026-11-09 2.1.4 GitHub 正式发布

已发布 [2.1.4 便携包](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.4) 与 [对应源码](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.4-sources)，便携包为 Latest。产品构建提交 `6c84bd2`，两个发布标签指向 `560cf8e`。远端已有的 Wiki 入口和 Star 历史图改动保留。README 与两个 Release 更新到 8 群新码及 Discord 邀请。群码按图在 11 月 16 日前有效，两张二维码各 220 px。

执行 `git push --atomic nrvideo main refs/tags/v2.1.4 refs/tags/v2.1.4-sources`，随后用 `promote.py` 从已验收包更新文档、社区图和发布清单，程序及运行组件逐文件哈希一致。第一次打包遇到 Markdown CRLF 导致中英分段失败，读取时统一换行后通过。上传到草稿并验证 GitHub 资产 SHA-256 和大小后，先公开对应源码，再把应用 Release 设为 Latest。执行 `verify-github.py docs/draft/published` 核对正文、两个标签、六个公开资产下载 HTTP 200、两个二维码、Discord 邀请及四个历史固定依赖源码链接。

正式包目录 `E:/项目/Veyra/releases/codex-publish-2.1.4-20261109`，逐项校验及发布回执 `E:/项目/Veyra/reports/codex-publish-2.1.4-20261109/FINAL.json`。群公告在同目录 `GROUP_ANNOUNCEMENT.txt`，正文 802 字符。


## 2026-11-09 2.1.4 NR 推理复用致谢

按用户要求，在 GitHub Release 和版本说明中补充 Magpie Experimental v0.6.12 的 DLSSNR「隔帧」模式、SAOG0721 与 yejincheng420 的贡献，并标明 Veyra 的独立实现。用 gh release edit 更新正文，复查公开正文、资产 ID/大小/SHA-256 和 Latest。群公告同步更新。


## 2026-11-10 采集去重后的 40 帧补帧送帧修复

独立分支 `codex/capture-dedup-pacing-20261110`，起点 `c5782a5`。40 帧在 60 Hz 采样后的有效回调间隔交替约 17/33 ms。原先组内按校正 PTS 插值，组间仍按回调重新锚定。现在物理采集卡的图内补帧把去重内容 PTS 映射到平滑采集时钟，自适应相位按同一个锚点统计 GPU 就绪时间。保留两批队列、原始采集时间、原判重和倍率。去重以外的 VFG 模型快档及垂直同步等待逻辑保持原合同。

运行 `scripts/acceptance/build-recording-handoff.py --task codex-capture-dedup-pacing-20261110 --label 2.1.4-dedup-pacing-test --jobs 2 veyra_qml_ui veyra_live_timing_tests`，首次 278.0 秒，最终增量 11.9 秒。时序测试 166 项通过，含 40-in-60/30-in-60 3X 的实际时序组件模拟。先只启用去重时间戳平滑的首轮实卡 P99 14.16 ms，仍有首张生成帧晚于期限。最终版改用采集时钟映射并给自适应相位保留有界采样余量。

用户退出正式版后，用隔离 NVIDIA 包对 MCS 4K-T911 的 4K60 NV12、约 40 FPS 内容、VFG 中档 3X 做 20 秒 A/B。使用同一程序的 `VEYRA_TEST_LEGACY_LIVE_PACING=1` 对照原去重路径。提交 119.95→119.93 FPS，界面 1% low 中位 57.66→110.03，逐帧提交间隔 P99 17.33→9.04 ms。真实帧回调到提交返回的中位 24.12→31.54 ms，P95 24.81→37.69 ms。稳定采样窗内两轮均无邮箱覆盖、降档、生成过期或容量丢弃增量。固定 60→30 复测 90.00 FPS，P99 11.87 ms，未走新去重锚点。未测物理屏幕扫描或手柄到屏幕延迟。

回执 `E:/项目/Veyra/reports/codex-capture-dedup-pacing-20261110/FINAL.json`，逐帧日志在同任务 `logs` 目录。独立启动入口 `E:/项目/Veyra/tests/codex-capture-dedup-pacing-20261110/启动去重补帧测试.cmd`。验收后核对 QML 探针已恢复，E:/App 的正式 EXE 哈希保持发布值。

用户恢复画面后复测。初轮输入几乎静止，补帧状态退出导致夹具终止。重测的起始信号切换期有 8 次采集丢弃记录，未纳入稳态。04:41:32.000–04:42:01.809（PST）稳态 29.809 秒，采集内容 40.02 FPS、提交 119.90 FPS、1% low 中位 109.75、提交间隔 P99 9.11 ms，采集丢弃、邮箱覆盖、补帧降档和过期均无新增。复测日志 logs/codex-capture-dedup-pacing-20261110/fixed-soak-retry/engine.log，同任务 FINAL.json 已补充逐帧统计。


## 2026-11-10 59.94 采集的异常预览时间戳校正

隔离分支 `codex/capture-pts-clock-20261110` 基于已验的去重呈现分支 `8b20d55`。针对原生 59–61 FPS 物理采集预览，在内容去重及 60→30 之前比较驱动 PTS、序号和单调回调时间。协商速率附近的稳定回调在跨 16 个采集序号的窗口内，与 PTS 累计跨度偏差达到 12.5% 才锁定校正。校正时间轴以采集序号推进，缓慢跟随回调时钟并抑制单帧抖动。正常 PTS 保留，持续恢复正常或真实断档时退回原时间轴并显式断开图历史。音频路径仍使用驱动原始时间和到达时间。

复用 `build/codex-capture-dedup-pacing-20261110`，用 `scripts/acceptance/build-recording-handoff.py` 固定依赖重新配置显示版号 2.1.4-capture-clock-test，构建 veyra_qml_ui 和 veyra_live_timing_tests。首次 82.7 秒，恢复无注入版本后增量 13.4 秒。时序 172 项通过，包含正常 59.94、真实可变到达、20.83 ms 错标、531 ms 断流、原 PTS 恢复和邮箱跳号。

T911 实卡 4K NV12 接受指定 59.94，协商 59.939820，正常回调和驱动帧长约 16.68 ms。默认格式协商 60.000240，实际回调也约 60。两个正常输入都没有触发校正。保持 T911 59.94 回调、60→30、FSR 3.1 2X，用独立测试编译把视频 PTS 改成 20.8333 ms。20 秒 A/B 原帧 749→600，提交 67.884→59.942 FPS，提交间隔 P99 27.33→17.33 ms，生成帧过期 135→0。最终测试程序不含注入代码，独立 QML 探针已恢复。未复测故障用户的 Elgato/AMD 或物理屏幕扫描。

入口 `E:/项目/Veyra/tests/codex-capture-pts-clock-20261110/启动采集时钟测试.cmd`。回执 `E:/项目/Veyra/reports/codex-capture-pts-clock-20261110/FINAL.json`，原始逐帧日志在同任务 logs 目录。


## 2026-11-10 Veyra 2.1.5 GitHub 正式发布

按用户授权，将已验证的采集去重节奏和异常采集时间戳修复快进合入 main，发布 NVIDIA、AMD 便携包、对应源码和 SHA-256 校验表。构建产品提交 01dc81b3b4acc15f525b3865e62a54a052ce8219，PE 2.1.5.0。标签 v2.1.5 与 v2.1.5-sources 指向 dc6f6e1e5e51b31d027e4d369949332c130238de。版本说明、README 中英文及两个 Release 更新为 9 群原图，图示 11 月 17 日前有效。核对 GitHub 原图字节、赞助图和 Discord 链接。

使用 scripts/acceptance/build-recording-handoff.py，任务 codex-release-2.1.5-20261110，显示版号 2.1.5，14 目标，构建 246.3 秒。首次 CMake 配置中旧 pkg-config 将 E 盘中文依赖路径解码错误，清除本任务的失败 CMakeCache 后沿用已有 ASCII 兼容入口，通过配置与构建。回执 logs/codex-release-2.1.5-20261110/build-20261110-071859/receipt.json，失败缓存及日志保留。使用上版正式 ZIP 的已核验运行组件，应用 EXE 更新，内置原版 VB-CABLE 与 RX 7000 对应网络源码保持同一身份。

执行 reports/codex-release-2.1.5-20261110/verify.py contracts 和 portable。采集时序 172 项、Qt Quick 175 项、WASAPI 离线 19 项和防回灌 2 项通过。两包在本机 RTX 5070 独立环境各播放 90 帧，2.1.4 覆盖升级复用 81 个 QML 缓存文件。T911 采集实测来自前置功能分支，见本日志前两节。AMD 包在本机验证基础播放，未做 AMD 实卡增强验收。

执行 git push --atomic nrvideo main refs/tags/v2.1.5 refs/tags/v2.1.5-sources。草稿核对资产后先公开源码，应用 Release 设为 Latest。verify-github.py draft 和 published 核对标签、正文、全部资产大小和服务端 SHA-256、匿名下载及群码。交付 releases/codex-release-2.1.5-20261110，最终回执 reports/codex-release-2.1.5-20261110/FINAL.json。自动审批拒绝移除本轮约 7 MB 测试配置与缓存目录，保留在任务 tmp 下。临时解压目录已由测试流程自行清空。


## 2026-11-11 GitHub 赞助入口改为 Patreon

用户提供 Patreon 主页 https://www.patreon.com/cw/Likely7 和 US$5 咖啡赞助页面 https://www.patreon.com/Likely7/posts/buy-me-coffee-175018110，授权替换 GitHub README 和 Release 的旧 Ko-fi 入口。main 提交 f4bda2f 更新中英文 README、RELEASE_SUPPORT 和已有更新说明中的旧按钮，新增两个随仓库保存的 36px SVG，分别用 Patreon 图标与咖啡杯图标，并附中英文用途说明。Patreon 图标取自 Simple Icons，固定提交 cd796c98565fc466923fc1128b962e133fa3c612，CC0 1.0，来源写入 SVG metadata。

执行 reports/codex-patreon-support-20261111/update.py prepare、assets、releases、verify。GitHub Markdown 渲染、两图 SVG 格式/尺寸与公开 HTTP200、12份公开文件内容核对通过。扫描41条 Release，将其中21条的旧赞助按钮替换为两个 Patreon 入口。更新逐条比较完整正文并核对资产ID/大小/摘要、发布日期和标签身份。首次核验遇旧Release混合CRLF/LF，被错误的通用换行读取触发断言；按原始字节读取后通过，并支持已完成项续验。Latest 核对仍为 v2.1.5。

Patreon 主页 HTTP200。咖啡页面自动访问返回HTTP403，按用户给定原链接接入，未作付款流程验收。初始远程徽章服务HTTP403后，按钮改用仓库内自包含SVG。所有快照、21份新正文、原始图标和CC0许可、渲染HTML与核验回执位于 E:/项目/Veyra/reports/codex-patreon-support-20261111。最终回执 FINAL.json。


## 2026-11-11 软件内 Patreon 与全效果遮罩/独立 NR 节点

Patreon 软件入口基线提交 37f13a0，位于前一分支 codex/patreon-sponsor-20261111，设置页/赞助页双入口、图标和多语言已更新。前一轮应用构建119.3秒，Qt Quick175/0/0、合同与i18n通过；用户随后要求暂缓构建并新增遮罩，实际赞助窗口未验。证据 E:/项目/Veyra/reports/codex-patreon-sponsor-20261111。

当前分支 codex/effect-exclusion-nodes-20261111。用户明确遮罩连补帧也排除、区域内保持原始帧节奏。实现全效果剔除（最多四个矩形/圆形/椭圆、羽化0–64像素），图内生成帧恢复A、真实帧恢复B，XeSS接UI/HUD-less合成接口；保留未遮罩补帧历史。恢复独立NR保护区域、NR输出稳定器节点和节点存储，停止自动删除保护节点。共享列表/节点编辑器，保护/稳定器滑条独立通知、不刷新整图。预设库21/会话16旁文件、平面预设37及导出worker15；旧文件保留，删除新节点后也不丢后续存储。

执行 reports/codex-effect-exclusion-nodes-20261111/check_syntax.py：18个翻译单元 MSVC /Zs全部通过，不生成OBJ/链接程序。Qt6.8.3 qmltestrunner -input tests/qml/quick/tst_mask_editor.qml -import qml，QT_QPA_PLATFORM=offscreen、QT_QUICK_BACKEND=software，6/0/0。qmllint检查MaskEditor/ProPage/NodePage无语法错误，存在动态上下文等警告；两着色器DXC -Fo NUL通过，不更新程序着色器。python -B scripts/i18n/extract.py --check：2812条，三语言缺失0、占位符错误0；git diff --check通过。首次ComPtr重载取址和HLSL保留字错误修复后复查；不支持的DXC语法检查参数和首次错误日志保留。

本轮不构建、打包、运行Veyra，不改真实配置、运行库或驱动，未合main或推送。新增C++回归用例仅语法通过，未执行；真实GPU画面、补帧帧节奏（特别是XeSS相位/HDR羽化）、播放/采集/导出、生命周期及显存压力待后续应用构建验收。方案 docs/EFFECT_EXCLUSION_NODES_2026-11-11.md，证据 E:/项目/Veyra/reports/codex-effect-exclusion-nodes-20261111，日志 E:/项目/Veyra/logs/codex-effect-exclusion-nodes-20261111，临时响应文件 E:/项目/Veyra/tmp/codex-effect-exclusion-nodes-20261111。


## 2026-11-11 列表美颜删除与 PSNTools Account ID

用户追加两项：列表美颜只能添加不能删除，废弃失效的内置PSN登录，改用 https://www.psntools.com/psn/checker。分支 codex/beauty-delete-psn-checker-20261111，基线3e179db。检查发现removeEffect仅对节点/NR/调色调用实时提交，美颜只更新待定设置；改为所有删除均revalidate(true)，保留拒绝回滚。每层新增直接删除按钮，菜单不再先淡出，避免拒绝时卡片永久透明。旧版对照确认拒绝后opacity0；中间层复用隐藏在测试中未复现，未当成根因。

删除PSN OAuth源码/头文件、CMake目标/专属JSON导入、桥接登录/回调/刷新/ready状态和失效专用测试。串流与设置页面改为浏览器打开用户给定固定网址，不带账号参数；手动填写数字/Base64 Account ID与八位配对码，保留已有配对、唤醒和设备登录PIN。主机配对实现及原用户数据保持，历史psn.auth不自动删除。README双语、i18n、历史来源标注同步。

执行 reports/codex-beauty-psn-20261111/check_syntax.py，MSVC /Zs四单元（含启用REMOTEPLAY的实际编译宏）通过，不生成程序。Qt6.8.3 qmltestrunner离屏软件后端，美颜6/0/0、PS5窗口5/0/0，均无QWARN；包含启用/关闭最后一层真实鼠标点击、中间层菜单删除、拒绝保留、网页按钮路由和Account ID编辑信号。模拟桥接，不等于实时GPU或PS5串流验证。旧3e179db QML对照3pass/3fail，首轮因私有组件导入缺失失败，补齐导入后复测，原日志保留。测试VeyraTest qmldir直接指向源码，不修改现有应用/构建目录。

qmllint检查ProPage/Ps5SourceDialog/SettingsPage无语法错误，有动态上下文等警告；python -B scripts/i18n/extract.py --check：2803条、三语言缺失0、占位符错误0。git diff --check及旧OAuth引用清除检查通过。外部网页自动读取HTTP403，没有登录或查询真实账号。继续遵守暂缓构建，不构建/启动应用、不运行C++回归程序、不合main/push/发布。方案docs/BEAUTY_DELETE_PSN_CHECKER_2026-11-11.md；证据和日志 E:/项目/Veyra/{reports,logs,tmp,tests}/codex-beauty-psn-20261111。

补充：最终Qt复测使用任务专用QML_DISK_CACHE_PATH。初轮未指定该项，Qt默认共享缓存目录现有72文件/1,647,592字节；没有假定全部属于本轮，也未删除共享缓存，清单reports/codex-beauty-psn-20261111/qt-cache.json。


## 2026-11-11 GitHub 交流群更换为 10 群

用户提供10群原图，明确9群已满。原图314×470、75186字节、SHA256 0dcc82e304b5313b37049ec0cb6102877a9391fc5802610cb69886b12bbdad92，原字节保存docs/images/community/group-10-20261111.png。独立文档分支codex/group10-qr-20261111从远端main e91882a创建，图与README双语/RELEASE_SUPPORT提交fdc6265后推送main；没有发布尚未验收的软件源码或重构建安装包。

执行 E:/项目/Veyra/reports/codex-group10-qr-20261111/update.py prepare、releases fdc626547b4020b888efd8d420d6dc28743b0d88、verify。两个含旧9群码的Release（v2.1.5和v2.1.5-sources）只替换群图URL、群号和图示11月18日前有效的说明；逐字反向还原验证其余正文不变。Release使用图提交的固定URL，README和模板引用main。赞助与群图仍各220，Patreon两个入口和Discord保持。匿名GET核对群图原字节和赞助图可达，API核对文档Git blob、Latest2.1.5、资产ID/大小/digest及发布元数据不变。首次将GitHub LF文本与Windows CRLF工作副本直接比较导致误报；改为比较提交blob后通过，无需改远端内容。

报告、前后Release快照及patch、图片身份和更新脚本在 E:/项目/Veyra/reports/codex-group10-qr-20261111，最终回执FINAL.json。用户原图不裁剪、不重绘、不改像素；不修改发布标签、产品配置或运行库，不代发群消息。


## 2026-11-11 去除重复帧：精简为60→30与自动去除

用户要求将内容节奏改名去除重复帧、只留60→30和自动去除。分支codex/dedup-mode-simplify-20261111从288772b继续，保留此前软件工作。两页统一DedupModeRow，独立开关保持默认关闭，下拉只含5和1两个ID，按ID查值而不是数组下标，关后在当前界面保留上一次模式。UI偏好、待定/提交设置、旧预设应用统一currentContentRate；旧2/3/4变自动，0关闭与5隔帧原意不变，不重排存储枚举、不改变偏好键或worker ABI，不改去重/采集/补帧算法。同步状态、预设摘要及多语言。

执行reports/codex-dedup-modes-20261111/check_syntax.py，8个MSVC /Zs单元通过。执行native_tests.py，单独编译/链接预设测试工具（3个翻译单元、复用现有未改veyra_base.lib），--dedup-migration共251项通过，覆盖旧预设实际保存/读取/不覆盖/应用、非法ID拒绝、全部32个内容组合和后端质量组合；不是应用构建或GPU测试。qmltestrunner离屏软件，tests/qml/quick/tst_dedup_modes.qml：7/0/0，无QWARN，含开关与默认、稀疏ID5、同步、旧值和240px布局。QML静态无语法错误但有动态上下文警告；i18n2797条、繁体/英文/日文缺失0、占位符错误0，git diff --check通过。所有TEMP/TMP/QML缓存定向本任务E盘目录。

方案docs/DEDUP_MODES_2026-11-11.md；证据E:/项目/Veyra/{reports,logs,tmp,tests}/codex-dedup-modes-20261111。本轮不构建应用、不运行真实采集/GPU、不合main/push/发布。用户曾追加“搞好电脑关机”，随后明确“不要关机了”，关机授权已撤回。shutdown /a 返回1116（无正在执行的关机），本任务目录关联关机辅助进程为0；未启动关机。取消回执在任务报告shutdown-cancelled.json。


## 2026-11-12 NVIDIA低延迟增强档移除、全屏日志与真实T911验收

用户要求移除开＋增强并排查全屏1% low降30，随后明确本机实测（覆盖此前暂缓构建）；保持取消关机。基线0fd8a68，分支codex/remove-reflex-boost-fullscreen-20261111。UI关/开，旧偏好2迁1并写回，桥接别名2只解释为1；删除Boost枚举/启用参数，NVAPI ABI字段固定0，不改全屏/补帧节奏或统计。

python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-reflex-fullscreen-20261111 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --reconfigure --label 2.1.5-reflex-test --jobs 2 veyra_qml_ui veyra_qml_quick_tests veyra_repair_contract_tests veyra_presentation_pacing_tests veyra_live_timing_tests veyra_preset_library_tests：81步骤、131.9s通过；补充veyra_ui_i18n_tests 3.2s通过。当前QtQuick199/0/0、合同301、计时172、预设629项，MSVC/Zs7单元、i18n2793缺失/占位0，git diff --check通过。原合同启动缺DLL搜索路径、Quick暂存旧测试、独立runner测试类型导入、诊断helper路径/导入/未创建节点编辑器问题均保留首次证据并纠正复测，不包装成产品失败或通过。

python E:/项目/Veyra/reports/codex-reflex-fullscreen-20261111/live.py baseline-vfg-signal、baseline-dlss-signal、fixed-vfg-signal、fixed-dlss-signal：真实T911 3840x2160 60NV12，1080p NR一层实际启用，DLSS/VFG2X、VFG中，自动显示同步、VRR开关关、输出不限。首轮无信号且新NR未启用不算验收，用户接通后重测，Computer Use看见游戏与全屏画面。旧增强各窗口/全屏/窗口，新版关/开各同组三段，4s稳定+12s采样，18段共25922个提交样本、6次进全屏。新VFG全屏关/开120.005/120.003提交fps，折算1% low108.630/108.661；DLSS120.010/120.007，105.817/105.649。每段NR/FG均活动、mailbox覆盖增量0。本机RTX5070/320Hz也未复现旧增强掉30，不能冒充4070TiSUPER/160Hz现场根治或物理刷新/屏幕延迟验收。

原用户ZIP c75fe89a…：07:06:33–51Z输入稳定59.94、VFG GPU批次P95读数约1.44ms、Present CPU P95约0.65ms，而提交中位31（30–61）。对应Reflex Sleep均值25.964ms、最大27.497ms，补帧期限为负而不准入；退出全屏后短等恢复120。定位到读帧前驱动长等待；不是仅数字显示假象，不支持归因采集输入不稳。没有普通开有效对照，不证明增强开关是唯一根因；为何该驱动在特定全屏组合下等待仍未证实。原文行号见user-evidence.json、user-reflex-intervals.json，不额外修调度。

migration.py：真实应用旧2→1写回、实际列表两选项、桥接请求2仍1、同配置重启再验通过。源码docs/NVIDIA_BOOST_REMOVAL_FULLSCREEN_2026-11-12.md，外部报告/日志/测试/tmp统一E:/项目/Veyra相应子目录/codex-reflex-fullscreen-20261111；FINAL.json、LIVE.json、QA-final.json、migration.json。用户ZIP自存原字节，10大日志SHA核验gzip，展开与重复日志逻辑减少207.4MiB（非卷净回收）；程序/依赖不重复整份复制，共享只读依赖改动用新文件替换。可启动入口tests同任务/启动低延迟移除测试.cmd，EXE787cf3e8…；不合main/push/发布，不关机。


## 2026-11-12 Claude送帧时序与采集延迟续接

用户要求继续Claude未完成的两项排查，随后确认保持PS5信号继续实测。基线1cd2ff7，新分支codex/live-deadline-latency-20261112，保留原桌面脏树和其他分支。单owner精确等待仅限已就绪实时原生帧，尾段≤1ms，可由到帧/围栏/停止/暂停/seek退出；GPU/显示容量轮询不自旋。SDR实时FG图检查点只呈现旧租约，独立ring，不重入图/收查询/改结构设置；XeSS、HDR输出、文件、图片、导出、reset不进入。物理采集无FG沿用GPU队列Wait提前提交，完成观察和租约保持；修正无期限/未知ready日志语义。输出队列/PTS/1%low统计公式保持。

执行scripts/acceptance/build-recording-handoff.py --task codex-live-deadline-20261112 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.5-latency-test --jobs 2；首次--reconfigure六目标103.4s，最终产品/呈现/合同29.2s、AMD图8.7s。最终EXE SHA256 4b0e2b7b82250ad22747cd71014c06a1938804a7094ccdf8bcf04a854a212a20。scheduler156、时序172、预览57、合同301、等待/事件9通过，AMD模拟图128/0、D3D12 Debug0（不是HIP实卡推理）；原生文件DLSS生命周期及VFG播放通过。等待微测旧P99 0.988ms→新0.010ms。AMD夹具缺测试DLL、文件生命周期错传Off及FFmpeg DLL-only前缀无CLI的首次失败保留，纠正参数/夹具后复测通过；合成输入由本机CLI生成，产品patched FFmpeg保持。

实卡命令reports/codex-live-deadline-20261112/live.py、quiet_matrix.py；T911 3840x2160 60NV12、一层1080p NR，RTX5070/9700X/320Hz，独立配置。旧版为上轮去Boost测试EXE787cf3e8…。相同8秒稳定测量：DLSS2X窗口/全屏1%low105.39/106.66→115.19/115.76，原帧迟到P50 0.954/0.922→0.095/0.091ms；VFG107.08/109.10→114.67/115.36，迟到P50 0.304→0.001ms；均约120提交fps。无FG回调到Present返回1.548/1.564→1.067/1.081ms，约60fps。DLSS4X/60→30、FSR3.1+Vsync、XeSS+VRR、VFG+普通Reflex/VRR及自动去重、暂停/恢复/停止/重启实测完成。非物理刷新或光学延迟，不扩展成4070TiSUPER/160Hz现场根治、其他卡或HDR收益。

最初夹具重复每帧stdout到console.log，Logger在全局锁内每条fflush；连续批测有100–300ms CPU停顿与源丢弃，控制PASS未算性能通过，失败数据完整保留。仅改夹具stdout→NUL、保留引擎文件与stderr后，9组18段全部满足逐帧帧率/长迟到/错误检查；另补同条件VFG2段及VFG40秒稳定样本。该结果与重复输出I/O干扰相符；三轮监测未捕到原停顿栈，不能称唯一根因已由栈证明。实验第二版唤醒后直接advance捷径撤掉，不拿其116读数作交付。PresentMon权限不足，没有改系统权限或编造独立上屏状态。原始Claude run1全屏DXGI等待约1.9ms，不沿用“始终合成”的未分析结论。

身份脚本identity.py：128组件/便携DLL与既有清单SHA256/大小一致，旧供体EXE不变、QML探针已恢复。入口E:/项目/Veyra/tests/codex-live-deadline-20261112/启动送帧与采集延迟测试.cmd，manual-profile独立，原应用/配置/运行组件不改。证据与脚本在reports同任务，原始日志在logs同任务，临时文件在tmp同任务；清理/逻辑占用和保留清单见CLEANUP.json，不把硬链接逻辑大小当卷实占。方案与结果：docs/LIVE_DEADLINE_LATENCY_PLAN_2026-11-12.md、docs/LIVE_DEADLINE_LATENCY_2026-11-12.md，最终FINAL.json。未合main、未推送发布，不关机；本轮为自审，没有独立Reviewer。

收尾：系统自动审批以blocked by policy拒绝删除6个已核验的本轮测试EXE（22,372,352字节），未给出更具体原因。未执行删除，未尝试替代方式；工具/缓存/原始日志保留，CLEANUP.json记录路径与逻辑字节，不声称回收。手动启动入口实际启动版本正确、私有配置session0未自动连接，随后正常退出；遮挡的截图不作视觉验收。最终产品源码提交5ab263b，后续仅补充这条收尾文档。


## 2026-11-12 两份用户附件的间歇卡顿日志诊断

用户提供 logs fg-probe(1).zip 与 logs(1).rar，要求排查玩着玩着突然卡一下。活动树 codex/live-deadline-latency-20261112 / cefce81 起始干净，未停止或启动用户程序；本轮只读分析日志与源码，无产品修改、构建、GPU/采集卡实测或发布。

原件只读复制后逐 SHA256 核验；ZIP 路径/类型检查后 Python 解压，RAR 先 tar -tf 确认仅目录和日志后固定 E 盘目录解压，不执行附件。5 日志共277322行；ZIP中7个旧dump的日期为10月24日至11月8日，不能作为当前卡顿调用栈。报告 reports/codex-user-stutter-logs-20261112/INPUT.json、INVENTORY.json、EVENTS.json、STALL_ANALYSIS.json、FINDINGS.md、FINAL.json，原始解压 logs/codex-user-stutter-logs-20261112，临时 tmp 同任务为空。

执行 py -3.11 -X utf8 -B -I reports/<task>/analyze.py 及 verify_analysis.py，通过原件/副本SHA和所有数值锚点断言：381条engine-stall中，≥90ms的29条有28条与图重建对应；5070旧日志313条约50ms停在frame666且前有live pause。实际异常分开报告：①5070最新日志12:08:46.175Z回调间隔1282.3259ms、PTS跳2575.914ms，随后几秒调度等待约87ms、VFG延后探测；不能从中判定USB/HDMI/硬件/驱动/回调阻塞哪项是根因，也未证去重误判。②5080旧日志11月10日19:03:01.854Z播放线程348.092ms，control346.080ms，GPU span18.667ms；相邻fg-deadline/fg-drops日志差328ms，源码同步日志持全局锁并flush，日志I/O/锁或线程失去调度是重点嫌疑，未抓栈不称唯一根因证明。③5080最新12:42:00.126–12:42:59.962，同revision/epoch，输入+3591、处理+2872、mailbox覆盖+718、图前去重/跳过+1、生成后过期+0，即60输入/48处理/96提交，确有处理或调度欠速，不能称该分钟主要是去重或生成帧过期。

Reflex Sleep汇总不足以解释数百ms突停；两机overlay已注入但无因果证据；未见对应GPU移除或frame-ready超时。部分最初源码路径检索不存在，改用rg --files定位实际src/base/Log.cpp并复核v2.1.5与当前实现；未把检索失败当检查通过。现场EXE精确哈希/提交未知，不用附件证明刚交付latency-test已解决现场问题。具体原始行号、下一步需抓日志锁/stdout/file flush调用栈及输入断点恢复时钟的范围见FINDINGS.md。本轮为单Agent自审，没有独立Reviewer。

必要原附件副本/解压证据/分析约123.4MiB逻辑字节保留，不代表物理卷新增空间；无重复运行包或缓存需回收，无删除操作。未改真实配置/驱动/运行库，无merge/push/Release或关机。诊断已交付，全部随机卡顿的最终根因和现场修复仍未证明。

## 2026-11-12 自动识别、60→30与间歇卡顿修复及测试视频

用户追加把自动识别仅稳定帧率有效、60→30容易顿卡与附件间歇卡顿一起修复，并在本人不在电脑前时要求制作测试视频。前轮诊断存档57c75cd，检查点checkpoint/pre-dedup-stutter-repair-20261112，隔离分支codex/dedup-stutter-repair-20261112。沿用E盘活动树与共享build，不改桌面脏树、驱动、真实用户设置或运行库；单Agent自审，无独立Reviewer。

ContentDedup将独立滚动内容率与固定周期拟合分开；回调picture serial区分软件漏读与源低帧率，静止刷新不虚构新图。CaptureHalfRate使用相邻新→重复证据和回调序列，每对取一份；静止不误触发相位换挡，驱动PTS漂移与mailbox漏读不触发相邻追取。软件Drop不重启整个内容时钟，静止hold周期与此前停顿跨度分开，FG预算与VFG旧成本在硬断点／呈现代之间隔离。QML在实时生产前启用异步有界日志，排队4096行／2MiB，上限丢弃／截断明确报告，显式flush／关闭排空。另修Waiting／EOF真实完成快照滞后，没有造帧或改计数公式。

构建命令：py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-dedup-stutter-20261112 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.5-dedup-stutter-test --jobs 2 veyra_qml_ui veyra_live_presentation_tests veyra_repair_contract_tests veyra_presentation_pacing_tests。最终产品相关4目标13.3s通过，logs/codex-dedup-stutter-20261112/build-20261112-172824/receipt.json；此前完整8目标213.2s，后续仅测试工具全片时长入口5.3s。构建并发2，所有单进程测试≤300s。当前EXE Product/FileVersion 2.1.5-dedup-stutter-test，SHA256 e0e8d66ad55387cfc0c8b22e996d5f2a61aa42d501cae2a030206330f257eb60；最后仅纠正日志锁归属注释，不影响二进制行为。

执行报告目录cpu_qa.py、replay.py／replay_matrix.py、supplementary.py、final_followup.py、diagnostic_matrix.py、integrity.py（均py -3.11 -X utf8 -B -I）。CPU-QA最终日志12、时序230、调度156、预览57、合同301、等待9全通过；预设251、半速热切换34、回滚33通过，SDR/HDR各8次图切换debugErrors0；QML显式文件输出qml-dedup-final.txt实际7/0/0。REPLAY-MATRIX-final 13组生产引擎回放覆盖无FG/DLSS/VFG/XeSS/FSR/NR+VFG、稳定／变帧率／半速／注入漏读，全部通过，无观察到的新图误丢、PTS单调不超前；正常运行日志丢弃0。最新产品FINAL-FOLLOWUP：Waiting与EOF6项通过，1800处理／1800完成／1800真实呈现；稳定30→DLSS60约59.952提交fps，间隔P99 16.999ms；半速VFG约59.953、P99 17.371ms；自动VFG漏读恢复最大phase35.277ms。所有Present与分位数均为软件提交，非屏幕刷新或光学延迟。

按用户要求生成60秒1080p60技术测试片。media/diagnostic60.mp4 H264全I固定QP18，374011919字节，SHA256 009e37ea094237e3d823da91fc2cfadaf4ef19131f9d7103de889090ae7ce0f9；FFV1无损参考MKV284983614字节，二者3600帧完整解码，重复图不一致0、新图不可见0。Pillow/FFmpeg管道生成，图中计数仅随真实新图更新；没有原始大文件落盘。另有1.65MiB观看版preview.mp4及已检查JPG，观看版不作像素真值。片段30/40/20–60变帧/60/30带已知250ms源停顿/静止/恢复30，真值JSON、CSV、framemd5和make_diagnostic_video.py保留。DIAGNOSTIC-MATRIX与独立DIAGNOSTIC-AUDIT：三组全片回放通过，自动无FG及NR+VFG各3600连续采样、1898次画面变化全部保留（包括最后一组），半速索引0到3598步长2共1800帧，间隔33.3333/33.3334ms。帧迹环仅代表采样窗口，完整全片结论来自完整决策日志；素材故意停顿不算软件新卡顿。

实卡PHYSICAL-MATRIX：T911 4K60 NV12＋1080p一层NR，自动DLSS2X、60→30 DLSS4X、自动VFG2X，窗口/全屏请求6段，VFG暂停/恢复/停止/重启通过，无ERROR。但连续像素maxDiff0，是静止PS5画面，未把它冒充动态游戏识别；用户不在场后用上述技术片验证生产采集回放入口。其他现场GPU、HDR动态去重与屏幕端到端延迟未验。外部1.28秒回调断档的USB/HDMI/驱动/阻塞根因未证实；348ms停顿未抓当时调用栈，异步日志测试证明消除生产者的sink I/O依赖，不证明现场唯一根因；GPU欠速不能承诺凭软件调度完全消除。

失败证据完整保留：旧实现先失败两项新回归；Logger测试对象过大在启动前0xC00000FD，改堆分配后12项通过，生产单例未因此改造；365次scene cut的首版随机图夹具改为连续运动，未关闭检测；冷缓存NR+FG约10s超过最初8s测试启动窗，放宽启动至30s后仍要求第12帧同一400ms等待内进展；源尾帧快照1798实际1800属于产品统计缺口，最终补发真实快照通过。第三方ANSI日志解码的首次失败、QML空输出不算通过、cmd多嵌套引号及Unicode/管道观察失败分别留回执后纠正，没有隐藏。已确认Logger首败PID27168／dump UTC与回执相同秒，SHA25680e69bd1…迁到E盘logs同任务/logger-first-stack-overflow-27168.dmp，C盘该系统自动dump入口移除，其他用户dump不动。

最终启动入口E:/项目/Veyra/tests/codex-dedup-stutter-20261112/启动自动与60转30修复测试.cmd，manual-profile独立，默认无输入连接；实际cmd启动/进程路径/退出0已核对，无ERROR，104个QML文件与源码一致，无测试探针。97运行组件与供体逐字节一致，产品与测试EXE私有拷贝，其余只读运行库／资源硬链接，无SDK/模型/二进制入Git。产物统一E:/项目/Veyra/{tests,logs,reports,tmp}/codex-dedup-stutter-20261112；CLEANUP.json按逻辑字节与硬链接分别记账，保留当前构建／视频真值／失败与最终证据，未做重复整包。源码方案／验收见DEDUP_STUTTER_REPAIR_PLAN_2026-11-12.md、DEDUP_STUTTER_REPAIR_2026-11-12.md，最终提交与回执见reports同任务/SOURCE-COMMIT.json、FINAL.json。未合main、未推送或发布，不关机。

## 2026-11-12 ANR FG 全功能本地实验

用户要求开分支并完整接入上游现有FG，不交只支持SDR2X的菜单演示。单Agent，起点6e3747a，独立工作树/分支anr-fg-experiment-20261112、checkpoint/pre-anr-fg-20261112；未改Claude脏树和共享build，未合main/push/Release/关机。

实现与事实见 `docs/ANR_FG_EXPERIMENT_PLAN_2026-11-12.md`、`docs/ANR_FG_EXPERIMENT_2026-11-12.md`、`THIRD_PARTY_NOTICES.md`。官方FG-V.B15 addon原件19文件只在任务私有运行目录，未入Git；核心未公开/明确分发许可未找到，不复制无许可核心。自主直连AnrProvider，共享增强/输出/导出图，实际能力2–6X、完整持久化和界面、SDR/HDR、NR/SR共存与故障回退。精确平移揭示ANR像素运动契约与DLSS归一化反向不同；D3D12严格调试揭示depth/motion的COPY_DEST边界，转换和恢复后0错误。共享模块最后释放和新Init串行，防旧图销毁关闭替换图。

产物全部 `E:/项目/Veyra/{build,tests,logs,reports,tmp}/codex-anr-fg-20261112`。构建命令 `py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-anr-fg-20261112 --root E:/项目/Veyra/worktrees/anr-fg-experiment-20261112 --label 2.1.5-anr-test --jobs 2 veyra_qml_ui veyra_repair_fg_tests veyra_live_presentation_tests veyra_hdr_enhancement_tests veyra_vfg_export_probe veyra_fg_lifecycle_tests`，首次235.3s/最终6.7s通过，日志build-20261112-233112。i18n/extract.py --check：2796条、三语缺失0/占位错误0。

48项ANR设置、301合同、251预设、683 VFG和230时序通过。SDR全倍率176生成帧像素/PTS真值，HDR全倍率270生成帧＋20NR/20SR每例＋JXR对比通过；最新HDR6X再次90帧正确。原生DLSS/ANR双向共存和双ANR中途释放，6→2→5→3→4→6/尺寸/reset均通过。GUI列表/节点/暂停改倍率/跨后端切换/保存重启、非法尺寸回退继续播放、ANR5X独立导出worker通过。六输出独立解码/帧数/时间戳/非黑/HDR元数据通过。4组最新回放与完整60秒3600决策覆盖无新画面误丢/重复；60→30约59.95提交FPS/P99 17.35ms，有界NR+SR回放仍有一次33.45ms间隔，不宣称零卡顿。T911三组（普通/自动/半速）静态4K60＋NR1080＋ANR2X及重启通过；当前输入完全不变，不能替代动态PS5验收。未验证其他GPU/远端串流/光学延迟，不承诺ANR质量优于DLSS。

失败原始记录全部保留：低于640×360；初始运动单位错误但API成功；调试层27项错误；非法SDR/HDR夹具；HDR夹具漏out目录、VFG单测漏目录参数；独立解码首版误用绝对恒定帧间隔门槛（修正为真实源PTS插值真值，误差≤0.667us）。修复后相关复测通过，没有删日志或造通过。诊断GPU回读仅测试，产品未新增像素回读/CPU逐帧等待。

97既有运行二进制和19ANR原件SHA不变；104QML恢复、Claude脏树branch/head/diff/status开工至收尾一致；自有独立启动器实启/子进程退出0。无中间分发包或整工程备份；保留当前独立构建、必要原始失败/验收证据和源码。入口tests同任务/启动ANR补帧测试.cmd，预选ANR2X、其他效果默认关闭且不自动连接输入。EXE ffee8327c84e86b70b37ac42fbe7f0c95a2911360458e1ce40e60a256223a752。来源提交与最终状态在报告FINAL.json；本轮自审，未称独立Reviewer。


## 2026-11-13 Claude复审Codex送帧/去重修复与1% low、采集延迟修正

用户要求复审Codex顺着Claude排查所做的修复并修好，指出1% low仍未解决、软件延迟未看。读Codex线程原始记录中的用户原话（只取用户输入作背景）。基线6e3747a，新分支claude/live-latency-review-20261113，活动树未提交；Codex分支与提交原样保留。

复审：5ab263b检查点送帧（独立队列、不重入图、resolveFrame只读围栏/状态位、租约不在处理中释放）、无补帧GPU交接（读下一帧前仍等完成）、6e3747a去重滚动帧率/相邻证据/序号取帧/Drop不重置与异步日志均未发现实现缺陷；先怀疑flush目标行被挤掉会永久等待，复核后不成立（挤掉目标的必是更新的行），仅补关闭时同步/异步切换窗口。记录未改的行为变化：硬断点重置补帧预算与相位。

改动：advanceLive先送到期帧再完成轮询；图处理前、VFG每次生成提交后增加检查点（不等待未到期帧）；1% low按DXGI Present调用开始计时；PictureReference新画面超4096分量即停、参考帧拷贝由采集回调在发布后提交；ReflexSession实时源Sleep 16次中10次超max(6ms,0.6×源帧间隔)即本次关闭并给新状态（四语翻译）。撤回：检查点最多0.3ms精确等待（真实帧P99迟到0.2–0.39→0.01–0.07ms，但推后下一帧GPU、相位学大、撞车时延迟+0.3–0.4ms，1% low不变）；相位改256对P99（生成帧迟到比例不降，尖峰使4X真实帧P95 34.9→38.4ms）。

构建：py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task claude-low-latency-audit-20261112 --root <活动树> --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --reconfigure --label 2.1.5-latency-review-test --jobs 2 veyra_qml_ui veyra_live_timing_tests veyra_repair_contract_tests veyra_logger_tests veyra_presentation_worker_tests veyra_realtime_preview_tests。首次因测试变量名small与Windows宏冲突失败，改名后通过（67.0s），后续增量通过。CPU-QA：日志12、时序238（新增8）、调度156、预览57、合同308（新增7）全通过；i18n 2794条缺失0。

实机：reports同任务live2.py/probe2.qml，T911 4K60 NV12+1080p NR，进程内探针无模拟输入，stdout→NUL。首次基线运行时有真实鼠标操作并退出全屏，该段不计；之后只测窗口。探针移除补帧的写法错误使前两次未跑完后两段，改为开关补帧后完整。同探针段末界面1% low：DLSS2X 115.0/113.8→117.1/116.1，60→30+4X 115.2→116.6，VFG2X 114.5→115.5，仅NR 57.5→58.2；提升主要来自计时口径，实际节奏改善小，各条件单次、运行间±1–2fps。自动去重段画面逐像素静止，新画面路径仅有微基准（交出前0.5→0.001ms）。剩余主因为生成帧期限按就绪P95（约5–8%晚0.1–0.4ms），实测回放推算期限后移0.25ms约119–119.8（VFG116.6–119.6），未实施，待用户取舍。延迟现状：无补帧回调→Present约1.5ms，窗口合成多一刷新（320Hz约3ms），全屏直接上屏，补帧2X真实帧约到达后17ms。

最终实测EXE 3b6a458c…，之后仅改一行日志注释重编为4a1ba8d9…。入口E:/项目/Veyra/tests/claude-low-latency-audit-20261112/启动送帧精度与延迟复审测试.cmd（manual-profile独立）；测试stage为硬链接加私有EXE/catalog。证据reports同任务FINDINGS.md/FINAL.json，原始日志logs同任务。未合main、未推送或发布，不关机。

### 2026-11-13 续：补帧期限后移0.25ms（用户选择）

LiveArrivalSmoother::kLead100ns 5000→2500：原0.5ms提前量抵消了LivePairLatency按回调学习的0.5ms余量，生成帧期限落在GPU就绪P95。只影响按回调锚定的采集补帧（含60→30），去重内容锚点按锚点自身学习、余量本就完整，不变；串流不用该锚点。单测：新增余量关系1项；原“60Hz回放上报P95不增长”改为“增长不超过所选0.25ms”（实测模拟42.09→42.43ms，平均采集到屏仍低于旧锚点），时序239通过，其余同前。

实机ab-shift（EXE a911f3f1…）：生成帧迟到DLSS 23–28→2–5/360、VFG 23–28→6、4X 4/539，P99迟到0.3–1.4→0.07ms；段末界面1% low DLSS2X 117.2/117.5、60→30+4X 116.3、VFG 115.0、仅NR 57.7（基线e0e8d66a为115.0/113.8、115.2、114.5、57.5），真实帧采集到上屏P50 17.4ms。推算的119未达成：期限后移后7–12%的呈现落在下一帧图处理中，在检查点晚0.1–0.3ms。随后试检查点最多0.3ms等待并把等待从相位学习中扣除（ab-hold，e21eae88…）：4X 119.2、VFG 118.1，但DLSS首段113.1、真实帧P95 18.6ms，生成帧迟到回升，撤回。最终源码与ab-shift逻辑相同（仅注释），重编9d077495…，CPU-QA全通过，测试stage已替换。剩余差距需要独立送帧线程，未实施。

### 2026-11-13 续：补帧期限余量改为自动（用户要求，≤1ms）

用户问固定0.25ms是否只对本机有效后，要求自动控制、1ms以内可接受。kLead100ns恢复5000：屏幕捕获（固定相位，余量本就充足）及其他非自适应路径不再多0.25ms。新增LiveDeadlineMargin（LivePairLatency.h），只作用于采集卡补帧对（adaptiveCapturePhase且非XeSS，含60→30与去重）：样本为生成帧在无额外余量时的期限余量，目标为P1+0.05ms，0–1ms，起点0.25ms，上升0.1ms/0.25s、回落0.04ms/0.25s，窗口240帧/4s，单帧最多计2ms晚，重置后前2s不学习；修订/硬断点/排空时重置。只计期限前已观察到就绪、或本步骤见过未完成（完成由事件即时观察）的生成帧，排除仅因线程忙而晚看的帧及historyReset/fgRecovery对。live-anchor日志增加deadlineExtraMs。

第一版（ab-auto，5a7aea25…）只计“期限后仍未完成”，漏掉晚0.1–0.2ms的帧，某段生成帧迟到2.5%；开播热身把余量顶到0.9ms、6s才回落。改为“见过未完成即计入”（ab-auto2，c69cb393…）后迟到约1%；再加2s热身不学习、回落加倍（ab-auto3，d1a3d1f9…）后开播不再冲高。ab-auto3：生成帧迟到DLSS1–2/360、VFG3/359、4X8/539，去重0/180且余量降到0；余量DLSS0.30–0.53、VFG0.25–0.47、4X0.13–0.37ms；界面1% low DLSS 115.9/115.6、VFG115.9、4X116.1，真实帧采集到上屏P50 DLSS17.8ms。与固定0.25（ab-shift 117.2/117.4、115.0、116.2）及ab-auto2（115.6/117.5、116.7、116.2）相当，运行间差异明显；推算119未达成，原因是期限越后真实帧越常落入下一帧处理而在检查点晚送。单测调度164（新增8）、时序238（去掉固定提前量检查、回放P95恢复原界）、日志12、预览57、合同308通过。stage与手动入口已换d1a3d1f9…。用户决定暂不做独立送帧线程。


### 2026-11-13 续：实机30帧复测与两处修复（用户要求）

实机30帧游戏（T911 4K60+1080p NR，只测VFG）复测上一轮修复后，用户要求修两处。①FgRecoveryBudget::phaseAllowance：基础+补帧P95能在一个源间隔内完成时，60→30/直通采集补帧相位上限加补帧耗时；去重保持transport/2。②LiveFgRejectionHold：补帧连续被拒1s后真实帧就绪即送（准入仍用补帧相位），保持期间探测对的生成帧自动过期，连续8对被接纳恢复（第一版3对被每次预算探测解除，已改）。单测调度179（+15）、时序238、预览57、合同308、日志12通过。同时段A/B（d1a3d1f9→afea9bef）：60→30高+低4X 1% low 97.5→111–114、GPU迟到300→2–9/段，高2X 56→57–59，真实帧+0.3–2.2ms；高3X被拒时真实帧38–46→6.5ms，1% low 29.8→26.5–29.4（预算探测拖慢少数帧）。自动识别路径与修复前相同。只改注释重编为2a93ed2c，已放入手动入口tests/claude-low-latency-audit-20261112/启动送帧精度与延迟复审测试.cmd。另：同条件对照2.1.4正式包，高3X/4X同样被拒，非退化。报告E:/项目/Veyra/reports/claude-game30-live-20261113/FINDINGS.md。

## 2026-11-12 ANR（Apex Neural Rendering）接入可行性调研

用户提供ANR第三方帧生成文章截图，要求调研能否加入Veyra。本轮只读源码/官方资料并做静态包清单，不执行接入、不构建/跑GPU、不改驱动/真实配置/现有运行库、不联系作者。活动树已为Claude的claude/live-latency-review-20261113，HEAD6e3747a且已有未提交复审改动；保持分支与这些改动，仅追加本记录，不暂存或提交。

官方仓库固定20a5e7731d899eca3a289904929879588448664d，核对最新FG-V.B15（11月12日17:49Z）。README仍称核心源码coming soon，公开的是nr-record/回放对比工具，SR/RR尚未开放Beta。官方nr-replay的provider路径直接调用ANR自身NGX D3D12导出，故可设计独立后端复用Veyra共享图/FG末端/调度，不必接OptiScaler注入或Streamline；这是接口可行性推断，没有加载DLL实测。当前Veyra估算运动/常量深度与上游游戏原生guidance不同，不能外推视频效果；官方RTX5090 4K2X 1.26→1.01ms仅生成阶段约少19.8%，214对562MB约少61.9%，均未本机复现，非Veyra全链路收益。B15刚修原生D3D12重建泄漏，实例可能延迟5秒释放，需后续生命周期/显存验证。

GitHub工具不支持二进制下载，Python urllib仅HTTPS下载官方addon/full两小包，分别3231158/10856642字节，SHA256717e93b3…/45969be1…与API digest/大小一致；zipfile仅列目录和在内存读取README/ini/许可，未解压、执行安装器、加载DLL。Addon未见许可，Full唯一许可名为OptiScaler-GPL-3.0.txt，仓库license为null；未找到ANR核心明确集成/分发授权，Issue9已有第三方问许可未得维护者答复。不能把OptiScaler GPL自动套到ANR核心，也不能把自行下载DLL当许可问题已解决。没有上游代码/SDK/模型/二进制加入Veyra Git或依赖。

报告E:/项目/Veyra/reports/codex-anr-research-20261112/FINDINGS.md及FINAL.json，官方API/原始源码参考快照在upstream，原ZIP只保留E:/项目/Veyra/downloads/codex-anr-research-20261112（约13.4MiB，无解压副本、构建或临时产物）。文档给出独立provider、先1080p SDR2X、真值/估算输入画质对照、GPU与全链路分开计时、去重/断点/热切换与5秒释放后的显存检查、再到4K/HDR/其他GPU的门槛。结论为可列实验候选，许可与视频实际验证未补齐前不作为成熟支持或随包分发；没有实现完成/性能通过声明。本轮没有merge/push/Release或关机。

## 2026-11-13 Claude／Codex／ANR整理与本地main合并

用户明确要求整理Claude后续修复及Codex内容、全部合入main。原main8332c8a打checkpoint/pre-main-claude-anr-20261113。Claude活动树基于6e3747a的20个未提交文件原字节归档，独立worktrees/main-claude-anr-20261113原样提交d4be12d；原脏树、分支、HEAD、index/status及每文件SHA保持。ANRbc4cbfa合入组合2c278af，只有AGENTS/WORKLOG追加冲突，双方保留。43个非共同修改Git blob与来源完全一致；全部已完成产品分支均为组合祖先，仅Lecram两线/原生音频原型/AVerMedia诊断存档继续保留。

组合17目标独立构建332.4s，label2.1.5-main-integration-test，receipt logs/codex-main-claude-anr-20261113/build-20261113-051520。日志12/时序238/调度179/预览57/合同308/预设629/ANR48/VFG683/效果链466/UI合同通过；QtQuick199/0/0，第一轮默认stdout空没有用exit0冒充验收，显式txt+junitxml取得完整结果；i18n2797条三语0缺失/占位错误0。9组真实像素/精确运动/HDR纵向/原生DLSS与双ANR共存均debug0，ANR全倍率176生成子帧正确；HDR6X NR/SR20/20/90生成和JXR通过，生命周期6→2→5→3→4→6通过。

7组生产回放加60秒3600采样决策逐条覆盖、0新画面误丢/重复、无隐藏日志丢行、PTS合法。ANR稳定30→60/P99=16.95ms，ANR与VFG半速约59.95提交FPS/P99约17.2ms。GUI热切换/暂停改倍率/列表节点/保存重启、320尺寸拒绝后播放继续和UI倍率回退、真实导出worker均通过。4输出独立解码计数/PTS/非黑/4K尺寸/HDR10元数据通过，插值PTS误差≤0.667us。实卡T9114K60＋1080NR：DLSS4X半速末120提交/1%low113.18/captureDropped1；VFG高3X半速因算力不足末30提交/26.62/drop14，正确触发拒绝保持保护，不能算90FPS通过；ANR自动2X末60提交/58.76/drop0，1061采样/531不同picture/maxDiff102证明确有动态画面。无ERROR，不是全部游戏质量或屏幕端延迟验收。

97运行二进制、19ANR原件SHA一致；104QML探针恢复；私有默认效果关闭启动器实启/退出0，EXE c343e4286a429357f6530ad65847d0fec927e367b16ad460cd4ebca6e8cb1c09。当前源码与独立build/tests入口更新；源代码与2c278af产品部分无差异，后续整理只改文档。详细命令/回执/失误及剩余边界见docs/MAIN_CLAUDE_ANR_INTEGRATION_2026-11-13.md和reports同任务。VFG高档窗口上屏减半、周期预算探测慢帧、参数切换重建等保留未解决，不擅自改GPU优先级或重启已撤销实验。公开Release保持原字节，无push/发布/消息或关机。

## 2026-11-13 GPU优先级与VFG自动调控默认值

用户明确授权默认GPU改高、VFG自动调控默认关。main起点325f300，checkpoint/pre-gpu-vfg-defaults-20261113。7文件最小实现：GPU初始请求High、缺失偏好回退High、设置页high和四语提示；EnhancementSettings与EnhanceGraphDesc的vfgAutoRegulate=false。保留显式普通/高/实时、VFG开关和无上限cap，不改用户真实配置/驱动全局设置。

build-recording-handoff.py --task codex-gpu-vfg-defaults-20261113 --root E:/项目/Veyra/worktrees/main-claude-anr-20261113 --build-dir E:/项目/Veyra/build/codex-main-claude-anr-20261113 --reconfigure --label 2.1.5-main-integration-test --jobs 2 veyra_qml_ui veyra_vfg_settings_tests veyra_repair_contract_tests veyra_preset_library_tests：235.0s通过。日志logs同任务/build-20261113-070817，VFG683/合同308/预设629通过，i18n2797条三语缺失与占位错误0。真实私有配置：新配置高4/4+VFG自动false；手动普通2/2+true保存重启保持；已有实时5/5+true保持，三组VFG2X实际播放通过。首轮从设置页开视频导致host矩形尚未就绪ERROR，严格判失败并保留；测试先切专业页待布局后复测无ERROR，未修改几何逻辑。

当前main测试app EXE与SettingsPage已原子替换，其他运行组件不变、104QML与源码一致/探针恢复。原c343e428 EXE单独归档archives同任务，未备份整个包；新身份见FINAL.json。范围仅默认值，未声称VFG高档窗口上屏已修好；无push/Release/关机。详细记录docs/GPU_VFG_DEFAULTS_2026-11-13.md，所有新产物在E盘。

## 2026-11-13 VFG／ANR选项质量标注

用户指定VFG加👑、金色、“顶级补帧质量”，ANR红色、“极差质量”。main起点ccbf9d5，4产品文件最小变更：同一桥接选项源保留硬件/本地实验说明和后端ID，VMenu/VSelect消费gold/danger标志，菜单与已选项一致，三语翻译同步。文案为用户指定，不是本轮新增客观画质评测。

build-recording-handoff.py --task codex-fg-quality-labels-20261113 --root E:/项目/Veyra/worktrees/main-claude-anr-20261113 --build-dir E:/项目/Veyra/build/codex-main-claude-anr-20261113 --label 2.1.5-main-integration-test --jobs 2 veyra_qml_ui veyra_ui_contract_tests：12.2s通过。UI合同通过，QtQuick198/0/1（旧spring raster需显式输出目录，未设），i18n2797条缺失/占位0。独立真实软件UI列表/节点两后端菜单及选中项颜色、6选项完整/硬件限制/长文案无裁切和👑通过，截图已目视检查，无ERROR；104个QML模块文件（86个.qml）恢复并与源码一致。

原用户实例12588及旧app保持，不打断播放。新app tests/codex-fg-quality-labels-20261113/app，EXE 3b5d20a3…，397个不变文件硬链接、可变小文件与QML私有复制。原main启动入口仅改目标EXE到新app，保留原manual-profile，原脚本字节备份reports同任务；新独立配置入口“启动补帧质量标注测试.cmd”实启退出正常。日志/报告/TEMP均E盘同任务；详细命令、结果与边界docs/FG_QUALITY_LABELS_2026-11-13.md、reports同任务FINAL.json。没有改算法/运行库/真实配置，没有push/Release/关机。

## 2026-11-13 全效果剔除修复（用户要求完成后关机）

起点main2271bc9。用户选区accepted=true，但日志反复EffectExclusion.dxil missing：Agent私有stage继承旧包shaders漏新文件且PresentBlit_ps过旧。原子同步两项后88个build着色器逐SHA一致；新增sync-built-shaders.py默认只查、--apply拒绝活动app、不写穿硬链接，纳入开发指南。

GPU另抓出ANR生成帧区域平均差57.55/255：Vulkan桥接在列表提交时生成，同列表遮罩先跑后被覆盖。仅ANR＋剔除先提交生产者、下一列表消费，不加CPU fence wait或额外源帧。RepairFgTests新增独立EffectExclusionCases.h，以无效果图为真值。最终4目标28.4s/完善夹具单目标4.3s；11组66真实80生成通过，矩形/椭圆/羽化/尺寸/SDR/PQ/VFG3X/DLSS2X/ANR2X和6X/NR＋SR，D3D12错误0；内部采样均差≤0.424/255，区域外0。合同308/0、预设629、i18n2797三语0缺失/占位错误。

真实UI绘制两区/39px羽化/启停/切ANR/seek/导出通过；GUI worker60→120，独立解码120帧、PTS单调且插值误差0.333us，生成帧遮罩内均差0.80–1.48/255，区域外增强差31.67。HDR首夹具错误SDR→HDR被合同拒绝，改P010/PQ后过；UI首轮漏--export-out进入目录选择并createDIB错误，仅终止本任务实例，保留失败回执/日志；补参数新配置重试0ERROR。XeSS本轮仅图内真实帧，不冒称SDK生成节奏/其他显卡/实卡或光学延迟通过。

新EXE00b39a4f…已原子部署到现有app，入口和原manual-profile保持；旧EXE单归档，19ANR原件/104QML模块文件核验。最终程序实启退出0/0ERROR，活动app资产保护拒绝实测。临时QA app1779文件退役（逻辑1.088GB非物理回收，E可用实测+46.1MB）；当前构建/交付和必要证据保留。所有输出E盘codex-effect-exclusion-repair-20261113，详细命令/失败/边界docs/EFFECT_EXCLUSION_REPAIR_2026-11-13.md及reports同任务FINAL.json。未push/发布，收尾后按用户明确要求正常关机。

## 2026-11-13 DLSS/FSR/ANR接入精修光流（Claude，用户选择）

用户问高速运动下补帧糊UI、UI闪、边缘闪能否解决，选“先接个精修光流”。分支claude/fg-refined-flow-20261113基于main 3682f8a，未提交。XeSS原有FlowRefine/FlowFill（边缘神盾）现也给图内DLSS/FSR/ANR：flowRefine_对图内补帧启用，运动输入改fgBaseFlow_；设置归一化、图原地套用检查、界面文案与词库同步。

构建：py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task claude-fg-refined-flow-20261113 --root <本工作树> --label 2.1.5-refined-flow-test --jobs 2 …，334.3s，EXE fac1630c…；着色器88个与测试副本一致。

单测：效果链475、合同308、VFG683/0、预设629、调度179、界面合同3、Quick199/0/0（首跑缺产物目录及已知间歇弹簧断言各1失败，重跑通过）、i18n 2797/0。GPU（RepairFgTests，1080p NVOF）：DLSS2X/3X、ANR、FSR真实光流及ANR精确均全部有效、调试层0错误。新-hud测量边缘带误差ANR 5.08→0.80、FSR 2.64→0.27，DLSS不变；静止UI误差不降（ANR6.97→7.12、FSR9.38→9.54）。GPU耗时和实机效果未测。详见docs/FG_REFINED_FLOW_2026-11-13.md与E:/项目/Veyra/reports/claude-fg-refined-flow-20261113/FINAL.json。


## 2026-11-13 接手Claude并构建2.1.6

原样保存精修光流7bacdb0、即时回放/麦克风6061d90；原29树HEAD/status/修改文件SHA与原始补丁保留于archives/reports的codex-build-2.1.6-20261113任务。修回放音频突破内存上限、单GOP超限/依赖帧、保存过程中结束片段截取未来、过期请求及快速切源积压。负例32/4、中间夹具35/1和目录夹具误测保留并纠正；缓冲最终37/0、原生第五快捷键真实重复触发/效果链/合同308/VFG683/预设629/调度179/UI合同、Quick199/0/0、i18n2844/0、GPU19组/debug0通过；实际回放/普通录制并存、混音/双轨/单声源/静音、切源尺寸/seek/暂停/保存并发/关闭重开/错误目录及恢复/退出中保存、MF与HDR10通过。独立解码/频谱/时间戳确认，不用合成麦克风冒充真实设备；真实T911-MIC 48k float stereo开关hr0。构建12目标+AMD可选worker固定源码路径完成，早期两次worker命令错误不冒称产品失败。命令/日志/失败/边界见docs/BUILD_2.1.6_2026-11-13.md及logs同任务；完整便携包与源码用scripts/acceptance/package-2.1.6.py从2.1.5固定ZIP供体生成，包装后逐文件审计/冷启动，收尾看FINAL.json。仅本地授权，无push/Release/关机。


2.1.6打包复核拦截：首轮两包的旧打包脚本只glob顶层，漏19个shaders/dis子目录文件；基础冷启动虽通过但不等于完整包。保留首轮ZIP SHA/manifest与失败检查，不交付；改rglob相对路径，并把完整88个shader集合/SHA检查加入打包audit，重新封包/独立解压冷启动。Quick文本为本机编码，读取时保留ASCII Totals并替换不可解码字符，未重写原报告。


2.1.6收尾完成：产品/包源码1e6d303，EXEd821a4cdd0d3ff724fcd700b0ff4963c2c15e8327e4ec14bdc519a65fac21158，PE2.1.6.0。NVIDIA ZIP728844308字节/SHA5c979ea427870826ab82d5366be50ba0ad9a685077e7b3336b3102938083e87b，AMD719838876/SHAdd40d9359d7239cdbcb2e4504a3e5ebc4f8733506b7734896a852b4928c85d8c；应用/网络源码与SHA256SUMS齐全。最终1669/2293文件、71/700运行清单，全部88着色器；独立解压最小PATH冷启动227/228真实帧、0错误，仅RTX5070基础播放。启动器实启关闭/默认高4/4通过。12组E2E/28实际输出独立解码及设置控件通过；29原树指纹复核、43分支39已合4暂停诊断未动。cleanup.py验证路径/无reparse/无活动进程后退役QA与解压副本5779文件，E空闲增加2729005056字节（逻辑量不冒充物理量）。首次坏包SHA/manifest/错误shader报告保留package-attempt1，坏包已退役。正式产物与DELIVERY在test-packages/codex-build-2.1.6-20261113，完整FINAL/BRANCHES/CLEANUP在reports同任务；后续仅补本验收文档，不改交付二进制。未push/Release/关机。


## 2026-11-13 即时回放按钮与HDR收纳

用户要求专业页录制旁加即时回放开关、设置HDR高级区默认折叠。分支codex/replay-controls-hdr-fold-20261113，基线main2dcff36；ProPage常显开关写replayEnabled并与设置同步，原保存/F9保留；曲线预设/曲线参数/元数据默认折叠，输出格式仍外露，HDR已有值不改。补展开三语译文，i18n2845/0。沿用2.1.6 build，3目标7.7s；UI合同、Quick199/0/0、四语双宽八组布局、实际程序同步/保存/收纳/重启保持通过。初始夹具缺qml-tests、同tick/隐藏页视觉树查找失败已修，失败日志保留。新完整包及验收见docs/REPLAY_HDR_UI_2026-11-13.md与reports/test-packages的codex-replay-hdr-ui-20261113；不push/Release/关机。


收尾完成：产品/包源码f46df7f，EXEbf27ebed5d81a79814441671e933c7a8ef6be584c784f75b8ec80493642c10f3，PE2.1.6.0。NVIDIA 728848705字节/SHA3c11ec9ac6629ede4e62d4c5e585b3d90dee7158fb9056169796bef38734dd38；AMD 719843259字节/SHAbeef54c411b880ba1452820193b468e5a028a28e2a9af38ff71d512129da3a37。两包1671/2295文件及全部88着色器审核，ZIP逐SHA与重新解压最小PATH冷启动213/222真实帧、0错误通过（仅本机RTX5070基础播放）。旧/新启动器均指向新app且保留旧manual-NVIDIA/AMD data-dir，配置JSON逐SHA未变；仅本轮QA/解压副本按路径/reparse/进程检查后退役。完整包/源码/摘要/当前build与必要证据保留。最终main后续仅补文档，不改变交付产品；完整事实见reports/codex-replay-hdr-ui-20261113/FINAL.json，交付见test-packages同任务。未push/Release/关机。


## 2026-11-13 发布2.1.6（用户明确授权）

对照v2.1.5至main6cb960b的32条提交，汇总回放/麦克风、全效果剔除/NR节点、美颜删除/PSNTools、自动/半速去重、送帧/Reflex/异步日志、精修光流和默认/界面/社区更新。RELEASE_NOTES/VALIDATION列明本机阶段A/B条件、CPU/真实帧延后及高3X探测代价，不冒充两正式包对照或光学延迟。GitHub连接器已核对最新2.1.5/远端main8332c8a；连接器无Release上传接口，使用已登录gh。

ANR协作者于2026-11-13T15:49:32Z在Issue9明确禁止Beta第三方再分发，最新公开包不带任何ANR DLL/模型/配置/程序包/生成loader，保留自写适配源码；原本机包/配置保持。固定其余运行身份、source/binary分离，复用EXEbf27ebed（源f46df7f），不改引擎/运行库。准备NVIDIA/AMD公开ZIP、精确应用/网络源码和摘要，两Release与两固定QR支持块；所有新产物E盘codex-release-2.1.6-20261113。实际结果/失败/命令与最终发布以本次执行记录及reports同任务FINAL为准；不关机、不代发群消息。


## 2026-11-13 2.1.6正式发布已核实

用户授权公开，发行7244307/产品f46df7f、EXEbf27ebed/PE2.1.6.0。NVIDIA/AMD公开完整包与应用/网络源码、SHA256SUMS已上传，源码Release先公开，应用v2.1.6随后设Latest；服务端大小/SHA、正文、标签、匿名HTTP200/ZIP前缀、摘要GET、两QR字节/各220及四固定源码链接核验。公开包无ANR资产：作者最新Beta禁止再分发；自写适配保留，当前本机完整ANR包/用户配置不改。两公开包重新解压最小PATH播放213/221帧、无ERROR，实际UI明确ANR不可用、回放/麦克风默认关、顶部开关/HDR折叠存在。旧2.1.5正文/标签/资产与源码SHA保持，29原树指纹保护。脚本/日志/失败边界/包SHA及清理详见RELEASE_2.1.6_EXECUTION_2026-11-13.md与reports/codex-release-2.1.6-20261113/FINAL.json；仅退役本轮验证副本，公开包/对应源码/build/证据保留。最后只追加本验收文档，不改tag/二进制；未群发、未关机。


## 2026-11-14 NVIDIA G-SYNC 程序配置入口与提交前审查

全局已允许窗口/全屏但程序专用范围仍为仅全屏时，现有VRR开关不足以解释固定最高刷新的现象。新增专业显示页“检查／修复／恢复原设置”，显式后台操作仅处理当前完整路径的自定义单程序配置及两个范围ID；备份、回读、继承恢复与冲突拒绝保护原设置。原有同步、NR/SR/FG、录制、HDR及优先级逻辑不变；复用VRow/VButton/Theme，窄面板按钮自动换行，增加三语译文。显示器查询处只修正“永不修改驱动”的绝对日志措辞。

提交前审查修正：未完成驱动读取时不将默认结果误判为有效配置；恢复成功但记录删除失败时允许再次清理；驱动接口与互斥量匹配后台任务的进程生命期。新增可独立运行的MSVC2022/Qt6.8.3检查与GitHub工作流，控制器通过链接期模拟驱动验证存储失败、权限失败、恢复重试及独立修改保护，不接触真实配置。

本轮未执行本地编译，按用户要求将后续编译检查交由GitHub环境。当前四语离屏界面各9项、共36项通过，包含初始化无驱动调用及280/360/520宽度；相同宽度的前后界面预览无QML警告，复用原样式。翻译2867项／三语缺失0／占位符0；EngineController、PresentSink、呈现setter、录制桥接与公共样式组件无逻辑改动。前阶段同一策略头文件的62项断言和只读真实配置核对不等同于本轮完整产品构建；新增控制器测试与远端CI结果须在执行后记录。真实驱动写入／恢复与GPU性能尚未验收。

当前分支codex/vrr-profile-button-20261114；实现与操作见NVIDIA_GSYNC_PROFILE_2026-11-14.md，独立验证入口tests/vrr-profile。所有本机日志、界面图、依赖与诊断记录留在任务目录，不随PR提交。提交状态以实际PR链接和后续记录为准。

2026-11-14（Claude）合并PR #104/#108并处理Issue #107：分支claude/merge-pr104-108-20261114（main 20955b5），PR #108 G-SYNC配置按钮8efd5ac、PR #104其他虚拟桌面窗口捕获043615e，去掉PR #104未运行过的分支打包脚本89e75a8，无冲突，词库2874条缺失0。#107本机复现：60fps片源WGC采集关NR，同卡/跨卡（AMD核显运算）均60–61帧/秒，跨卡只增延迟（1440p约13ms），“关NR只有50多”未复现，两块NVIDIA与60Hz显示器未验证。改动：按显示路径找出驱动显示器的显卡，采集日志记gpu path，跨卡时屏幕捕获对话框提示并建议把显示器接到处理卡；不改帧路径和默认值。构建通过，QML 208/0/0，界面合同、G-SYNC策略62项、PR #108独立检查6/6通过；屏幕采集31/6，6项与改动前EXE同环境同像素失败（HDR桌面颜色检查），新增3项通过。详见docs/MERGE_PR104_PR108_ISSUE107_2026-11-14.md与reports同任务FINAL.json；仅本地，未push/未在GitHub合并或回复。

2026-11-14（Claude）FSR 4 ML补帧给RX 9000用户默认启用：用户要求“让9000用户用上”。FSR 4 ML（AMD ML帧生成，SDK 2.3.0 提供方4.0.1）2.0.0起已可在RX 9000手动选择；本轮RX 9000新配置默认FSR 4 ML，不可用的已存后端优先改FSR 4 ML；ML不可用/失败时实时预览改用FSR 3.1保持2X并提示（不再关闭补帧或整套回退），导出仍不替换后端；菜单去“实验”，提示写明不可用时改用3.1且未经实卡验证。修复合同/ANR设置/界面合同、QML、FSR切换与引擎级fsr4-fallback在本机RTX 5070通过（只验证回落，ML本身未实卡运行）。详见docs/FSR4_ML_RX9000_2026-11-14.md与reports同任务FINAL.json；分支claude/fsr4-ml-rx9000-20261114未合main/未push。

2026-11-14（Claude）AMD AMF FRC补帧接入：用户确认A卡视频补帧是AMD AMF FRC并要求接入。下载AMF SDK v1.5.3头文件（MIT，57文件约0.6MB）到deps/amf-sdk-1.5.3-20261114；本机核显（RDNA2 2CU，AMF运行时1.4.37）实测FRC每帧给出前后两帧正中的中间帧。新增AmdFrc后端（2X，只在AMD显卡且System32有AMF运行库时可选）：真实帧复制进AMF输入贴图→AMF自身队列插帧→队列等AMF栅栏后复制回补帧缓冲，无CPU等待；设置/预设/节点/状态/组件页/导出/词库5条同步，不改默认。详见docs/AMD_AMF_FRC_2026-11-14.md与reports同任务FINAL.json；分支claude/amf-frc-20261114叠在FSR4分支上，未合main/push。
## 2026-11-15 采集录制与本机监听解耦

用户截图反馈2.1.6关闭监听就录不到采集卡音频。对照2.1.5/6，渲染取声和采集PCM链路没改，原“不监听”实际关闭了音频输入；不把未复现的版本回归归咎于麦克风。独立codex/capture-record-audio-20261115基于main2f0e499：输入选择与本机监听拆开，captureAudioMonitor保存/启动/实时/恢复/重连生效，录制/回放仍在增益前取声，不自动选输入；三处共用开关与四语说明同步。

585项构建305.9s、翻译2876/0/0；生产CaptureAudioSession零增益220块：实际输出210240样本全零，取声峰值0.25，双消费者52800/105600帧且时间戳单调。缓冲37/0、UI合同、Quick退出0（未输出项数不伪报）、四语实际开关/保存/重启及三组6个录制/回放MP4独立解码/频谱通过。测试stage先漏QtTest DLL、再漏qml-tests，失败回执保留，补齐后Quick47.17s退出0。真实Elgato/其他GPU/无输出端点未验，合成麦克风不冒充实物。执行命令、详细边界见docs/CAPTURE_RECORD_AUDIO_2026-11-15.md，所有输出E:/项目/Veyra下codex-capture-record-audio-20261115任务；最终包/源码/SHA见reports同任务FINAL。未合main/push/Release/关机。

交付收尾：产品dfa2328/EXEbe83186d，完整NVIDIA ZIP725809972字节/SHA69977c0e…，精确源码ZIP/SHA256SUMS与独立手动入口齐全。1664包文件逐SHA、97原DLL、88着色器与最小PATH新配置冷启动176真实帧/0错误通过。封包首轮保护拦截PR104/108新增QML，按精确源码差异补全NvidiaVrrProfileRow/qmldir后通过，拒绝记录保留；不是忽略保护继续打包。打包与冷启动命令/失败/结果见reports同任务package.py、cold.py、PACKAGE/COLD/FINAL.json及执行文档末节。最终保留当前app/build/完整包/对应源码/必要证据，不改真实配置/主线/已发布包，不关机。
## 2026-11-14 日落配色与经典切换（Claude，未提交）

分支 claude/dusk-palette-20261114（main 20955b5）。按用户参考 GTA6 封面的要求，新增日落配色（默认）：靛紫底、日落渐变强调色、暮色背景图；设置 → 外观 → 界面配色可切回经典，经典取值与原型完全一致。Theme 令牌、VAccentFill 渐变填充、shade() 着色、make-backdrop-dusk.py 背景图、palette 偏好与 6 条词库。QML 199/0/0、界面合同 3/3、翻译 0 缺失；两套配色真实程序截图（软件与 GPU 绘制）及手动入口冒烟通过。详见 docs/DUSK_PALETTE_2026-11-14.md 与 reports/claude-dusk-palette-20261114。

同日追加：日落配色下 Logo 换成用户提供的霓虹渐变像素手柄（原图存 assets/veyra-logo-dusk.webp，make-logo-dusk.py 生成同画布的 logo-dusk.png），首页/顶部栏/关于三处同位置替换，首页呼吸光改淡粉；经典仍为原白色 Logo；程序文件/任务栏图标未改。QML 199/0/0，两套配色截图核对。

同日追加：用户觉得日落配色饱和度偏高，色相明度不变下调约1/4（底色/卡片/背景图×0.72按亮度保持，强调色与渐变HLS×0.8，shade偏移与首页呼吸光同步）；QML 199/0/0，前后对比图见reports同任务dusk-saturation-before-after.png。

## 2026-11-15 日落首页字标、启动动画与启动音乐（Claude，未提交）

用户要求日落主题下首页换成其"Veyra NR"字标（饱和度稍降），并加入场动画；随后参考其GTA6 Logo出场录屏、要求去塑料光效、拆字做视差、动效更炸，最后要求BGM随启动卡点播放一次、打开任意播放源自动暂停、角落可关声音。同一分支/工作树/build继续：make-wordmark-dusk.py生成色度×0.8字标、柔光与三层视差（尾巴边缘填色抠出、被挡处按纸片调和补画）；新DuskIntro.qml 3.26s卡BGM实测拍；新StartupMusic（Media Foundation媒体引擎纯音频）读程序目录media/startup-music.mp3，动画以音乐位置为时钟；首页右下角静音按钮与设置→外观"启动动画""启动音乐"。BGM来源/授权未知，不进Git/包，仅复制到测试stage。EXE9a27ebb7…；QML199/0/0、合同3、i18n2859、真实程序14场景（静音播放）通过，同步0–1ms。测试中BGM曾意外外放约7秒、测试窗被真实点击一次。记录见DUSK_PALETTE_2026-11-14.md末节与reports/claude-dusk-intro-20261115/FINAL.json；未合main/push/发布。
## 2026-11-15 GitHub主页与教程入口

用户要求X/YouTube作者主页与英中教程，放README顶部及Release底部。账号从现有Preferences.cpp核对为x.com/likely2002、youtube.com/@Likely7Ai；教程按用户原地址，英文保留t=324s，中文BV1KvsE6bEPw。README英/中/兼容入口三份及RELEASE_SUPPORT模板复用CREATOR_AND_TUTORIAL_LINKS块；当前v2.1.6应用/源码两Release底部同步添加。远端main有独立star-history提交、本地main另有Claude未发布功能，故从nrvideo/main独立docs分支施工，仅推文档，不携带未发布引擎改动。站点抓取受YouTube节流/X403/B站限制，不把HTTP状态冒充账号正确；主账号以用户既有程序常量、教程以本轮明确链接为准。原Release正文/资产/tag和README已归档至E:/项目/Veyra/{archives,reports}/codex-creator-links-20261115，实际远端验证与资产未变结果见FINAL.json。无程序/运行库/标签/包替换，不群发、不关机。


## 2026-11-15 英文教程改为从头播放

用户明确纠正英文教程应从零开始。移除英文YouTube链接t=324s与05:24标签，同步三份README顶部、作者/教程标准块、RELEASE_SUPPORT及当前v2.1.6应用/源码Release底部。执行：py -3.11 -X utf8 -B -I E:/项目/Veyra/reports/codex-creator-links-20261115/from-zero.py；git diff --check、远端README内容、两Release正文与原资产/标签/二维码保护检查，实际发布结果见reports/codex-creator-links-20261115/from-zero/FINAL.json。仅文档和Release正文，不携带本地main未发布改动。
## 2026-11-15 2.1.9整合、区域可视编辑与启动音乐

用户授权本地main整合并跳到2.1.9，BGM仅进运行包。隔离codex/integrate-2.1.9-20261115基于main2f0e499，原工作树HEAD/脏文件SHA与变动快照在reports/archives同任务；Claude日落81498ed、AMF/FSR4 b31d536、录音10e502e、浏览器挂起61c9f9c及nrvideo/main文档均已并入整合分支。WORKLOG冲突保留双方，Preferences保留录音监听、启动动画/音乐全部开关。暂停的四分支不并。

全效果剔除持久红框、选中拖动、仅释放提交、独立显示层；音乐独立片头播放一次，媒体打开意图/手动关闭立即停止，加载前取消也不能复活。原曲SHA3005aa60…1847011字节留deps，不进源码。构建与测试命令：scripts/acceptance/build-recording-handoff.py --task codex-build-2.1.9-20261115 --root E:/项目/Veyra/worktrees/integrate-2.1.9-20261115 --label 2.1.9 --jobs 2 --option VEYRA_AMF_SDK_ROOT=E:/项目/Veyra/deps/amf-sdk-1.5.3-20261114 [本次目标]；reports同任务qa.py stage/cpu/music/mask/resize/amf、fg.py、regress.py、visual.py/verify_visual.py。实际命令参数在这些脚本和构建receipt。测试、日志、临时文件均E盘同任务目录。

209/0/0 Quick、原曲115.826秒自然结束（全程静音）与四种取消、四语实际区域编辑、Windows真实鼠标窗口/全屏各拖一次及截图/14帧录制独立检查通过；XeSS2X/4X各六次WGC resize、FSR4回退/后端切换、AMF核显45/45中间帧/最大误差0.5px/debug0、全效果剔除GPU、静音PCM双消费者/回放缓冲/呈现工作线程通过。失败构建、按钮重叠与修复、运行中stage拒绝和报告解码错误保留，详见BUILD_2.1.9_2026-11-15.md。最终包/源码/main提交/冷启动及清理以reports同任务FINAL.json和收尾记录为准；不push/Release/关机。

2.1.9封包收尾：main已快进08edece，产品EXE5363b83e…/PE2.1.9.0；两ZIP分别730927504与721921977字节，SHA d365cd7d…/940a2715…；源ZIP0b5dd8ac…，不含MP3/DLL/LIB/PDB。两包1687/2311文件、97/90原DLL、88递归shader、ZIP CRC/逐文件SHA通过；BGM原字节及单独manifest均已封入。NVIDIA/AMD各首页和视频四次最小PATH冷启动退出0/无错误，片头完成后音乐继续，视频入口音乐未出声就停止，分别180/183真实提交帧。冷启动首轮断言误用ended（实际finished），改报告后重跑通过；无代码变更。脚本package219.py/cold219.py/merge_main.py/finalize.py及PACKAGE/MAIN/COLD/FAILURES/CLEANUP/FINAL在reports同任务。包对应源码08edece，后续提交仅收尾记录。全程无push/Release/关机。
## 2026-11-15 2.1.9角落静音误存永久关闭

用户反馈第二次启动无音乐。manual-NVIDIA原日志14:46:18.304停止7.33秒、18.514写introMusic=false、18.515记录stopped(button)，后两次新进程无源且从0秒停止，确定为本次按钮误写长期偏好，并非曲目只允许终身播一次。codex/startup-music-session-stop-20261115基于main d9e7c11：角落按钮仅stopStartupMusicForSession，不写偏好；设置开关保留长期保存，四语提示明确区分。按已证实日志只恢复manual-NVIDIA被按钮误写的false，原文件与证据归档，未全局重置用户偏好。

同一配置8次实际启动（临时停止/重启两轮、设置关/重启关、设置开/重启开）退出0/无错误、偏好true/true/true/true/false/false/true/true；提前静音。命令py -3.11 -X utf8 -B -I E:/项目/Veyra/reports/codex-startup-music-restart-20261115/{prepare.py,restart.py}，记录RESTART.json/PREFERENCE-REPAIR.json；i18n提取检查0缺失/0占位问题。源/包/缓存/日志均E盘，C++算法及运行组件不改，EXE因内嵌翻译资源重链；封包保护拦截未同步的旧QA EXE，更新后复测，不绕过校验。后续本地main、两完整包和原入口原子替换/冷启动结果见该任务FINAL.json。无push/Release/关机。

启动音乐跟进交付：产品b430d98，EXE因内嵌词库资源重链c8a53dc7…，新EXE下8次实际重启与两包四次冷启动通过。NVIDIA/AMD ZIP分别730929571/721924034字节；两包及对应源码/SHA已逐文件核验后原子同步原2.1.9下载路径和app，原测试启动器仍使用已修复的manual-NVIDIA配置。全部DLL和BGM原件不变，源码无MP3/DLL。相关旧Main/词库/manifest及之前摘要/报告归档archives/codex-startup-music-restart-20261115，不覆盖其他任务或用户设置。原日志已明确的按钮false修正true；设置页明确的长期关闭未全局迁移。包校验第一次正确拦截旧QA EXE，按实际资源重链更新并重测后封包。实际部署变更文件见该任务DEPLOY.json与FINAL.json；不push/Release/关机。

## 2026-11-15 公开发布2.1.9《迎接GTA6降临》

用户确认测试正常并明确授权GitHub发布、全量更新公告、最新12群原图和1000字以内群公告。发行分支codex/release-2.1.9-20261115基于main ca614ef，远端main c327d45；已归档2.1.6两Release正文/标签/资产身份、本地最终交付。仅发行文档/README/二维码/包元数据，不重编译已验EXEc8a53dc7，产品b430d98生产源码不变。双语更新、条件/边界、对应源码/固定依赖文档齐全；原图复制12群，11月22日前、两QR各220、作者/英中教程保留且英文零起点；群公告669字符。

脚本reports同任务init.py/docs.py/freeze.py及后续package/upload/verify，全部输出E盘同任务目录。先草稿上传与服务端SHA检查再公开/Latest，音乐不进源码，ANR禁止Beta再分发不扩大。远端验证及清理最终以FINAL.json/发行执行记录为准，不群发、不关机。

2.1.9正式发布并核验：https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.9，发行tag d442b4e、实际产品b430d98、EXEc8a53dc7/PE2.1.9.0；两完整包/两源码/SHA上传，服务端digest/大小、匿名入口、Latest、正文/README/12群原图/双码各220及零起点教程通过。音乐只运行包、无ANR、DLL/88shader和四次解压冷启动通过，原2.1.6两Release保护通过。脚本路径/失败与纠正/实际资产SHA见RELEASE_2.1.9_EXECUTION_2026-11-15.md与reports同任务FINAL。发布后仅追加验收文档，不改tag/二进制/已发布ZIP；群公告669字符提供用户自行发，不群发、不关机。
## 2026-11-15 README顶部替换日落新Logo

用户要求用新Logo替换README顶部老图。README.md/README_CN.md现有顶部手柄图改为已发布的assets/veyra-logo-dusk.webp，保持原140/160宽度和位置。英文兼容README_EN.md原无Logo且指向README.md，保持该入口。无图像重绘/裁剪、无程序/发行包/版本标签改动，作者/教程及12群/赞助区保持。命令git diff --check、main快进/推送nrvideo main，远端README与Logo原字节验证结果见E:/项目/Veyra/reports/codex-readme-dusk-logo-20261115/FINAL.json；不关机。

## 2026-11-15 README改用用户指定的Veyra NR动态字标

用户纠正：要的是附图Veyra NR字标，要求录制软件里的动效GIF。隔离分支codex/readme-wordmark-gif-20261115，基于62d8f56；README.md/README_CN.md顶部现改为assets/veyra-wordmark-dusk.gif、宽480。英文兼容入口、教程零起点、作者主页、12群与赞助各220保持。

直接用已发布2.1.9 EXE（c8a53dc7…）加载原封未改的DuskIntro.qml，通过组件现有ms时钟与Qt grabToImage采集1–2640ms、25fps共67张1280×800帧，未重制动画。仅私有QA副本注入采集器，独立配置/缓存/日志，无media目录且introMusic=false；供体EXE/Main/组件SHA不变，进程退出0、QML错误0。FFmpeg裁剪/轻度空间降噪以压缩颗粒/缩到480×390，保留入场和日落，完整字标停留1秒后0.4秒淡出，循环起点放完整字标；最终GIF 6497964字节、102帧、4.08秒、无限循环，SHA256 db0d89d34a1716e055d29a146a47dee113a78cae27caad9b01da1a227245b0bb。逐帧解码、首帧/过程接触表与循环时长检查通过。额外Pillow无损重编码候选未通过像素一致性检查，未采用，原FFmpeg成品保留。

实际命令：py -3.11 -X utf8 -B -I reports任务目录/capture.py、encode.py及git diff --check；脚本、FFmpeg完整参数、CAPTURE.json、ENCODE.json、画面证据与远端核验FINAL.json统一在E:/项目/Veyra/reports/codex-readme-wordmark-gif-20261115。采集副本tests同名、缓存tmp同名、日志logs同名。本轮只更新文档展示资产，不重编译、不改版本标签或已发布包；按用户README更新授权合main并推送nrvideo main，不关机。

## 2026-11-15 README字标改为仅文字与太阳、透明背景

用户要求去掉GIF背景，只留文字和太阳。分支codex/readme-wordmark-transparent-20261115基于87f3d2c，私有展示QML只保留已发布DuskIntro原动画方程、原字标三层及条纹太阳，去掉天空/海面/倒影/地平线/光晕/颗粒/火星，不改软件中的QML或其原件。仍通过2.1.9 EXE、独立配置且禁用音乐采集67张RGBA帧；供体EXE/Main/DuskIntro SHA不变、退出0、QML错误0。

生成assets/veyra-wordmark-sun.gif替换README.md/README_CN.md顶部引用，480×364、133帧、6.28秒循环、3441610字节，SHA256 7e87d95d4366f6dd319fdee3c2e55b06ce151cc42afda4251bf03e5974cef75d。原入场倒放再正放，首帧完整字标停留1秒；采用全画布透明清除，每帧至少91089个透明像素。初次Pillow delta编码在全透明帧写入重复文件头，被逐帧/时长校验拦截；改用其帧编码器逐张写完整画布并显式disposal=2后，133帧全部像素与时序一致通过，不带底色、不留残影。GIF只有二值透明，边缘按alpha128量化；深浅背景实际解码预览已检查。旧有背景GIF在Git历史中保留，当前树移除；作者/零起点教程/双码各220及远端并发的Trending/下载数改动保持。

执行命令：py -3.11 -X utf8 -B -I reports任务目录/prepare.py、capture.py、encode.py、verify.py；git diff --check及main快进/推送nrvideo main。脚本/命令参数/CAPTURE.json/ENCODE.json/深浅底预览/独立FFmpeg解码与远端逐字节验证FINAL.json统一在E:/项目/Veyra/reports/codex-readme-wordmark-transparent-20261115；私有app/profile在tests同名、缓存tmp同名、日志logs同名。仅文档展示资产，不重编译或改Release包/标签，不关机。

## 2026-11-16 更新13群二维码

用户提供13群新码并要求替换。隔离分支codex/community-group13-20261116基于8a690f5；原PNG直接复制到docs/images/community/group-13-20261116.png，360×544、67186字节，SHA256 4034bbef9ad68d535ce1f3a43ef28caad4d5a66bac8094df60250b42f2486b6f。PNG校验及原图逐字节一致通过；普通OpenCV解码未成功，改用QRCodeDetectorAruco对原图解码成功，无需修改图片。群号/图片原标注有效期同步为13群、2026-11-23前。

更新README.md/README_CN.md、docs/RELEASE_SUPPORT.md与2.1.9更新说明；双码各220、赞助原图、透明Logo、作者主页及零起点教程保持。对应同步当前2.1.9应用与源码两个Release正文，群码链接固定到本次提交的新原图；仅更换群码/群号/有效期，保留源码ZIP原含12群图的事实描述，不改标签或已发布下载文件。GitHub连接器负责读取，缺少Release修改接口的部分用gh api PATCH body字段，更新前备份并核对正文，更新后检查完整正文和资产ID/大小/摘要保持。

命令：py -3.11 -X utf8 -B -I reports任务目录/prepare.py、releases.py及verify.py，git diff --check、main快进并push nrvideo main。原正文、具体PATCH JSON、元数据与前后证据/远端README/双码实际可访问性记录在E:/项目/Veyra/reports/codex-community-group13-20261116/及FINAL.json；其他产物不新建、不重打包、不关机。

## 2026-11-17 虚拟摄像机施工与用户手动测试入口

用户要求OBS类虚拟摄像机输出处理后完整画面，开关紧邻录制。隔离分支codex/virtual-camera-20261117，基线bf596e1；施工方案docs/VIRTUAL_CAMERA_PLAN_2026-11-17.md。适配固定OBS/libdshowcapture源码，独立Veyra设备身份和当前用户32/64位注册；三槽GPU转换/异步读回，只在开启时运行，SDR NV12输出及HDR转SDR边界，不含音频或XeSS显示端生成帧。

本轮产品和摄像机两架构构建通过，最近构建命令为scripts/acceptance/build-recording-handoff.py --task codex-virtual-camera-20261117 --root E:/项目/Veyra/worktrees/virtual-camera-20261117 --build-dir E:/项目/Veyra/build/codex-virtual-camera-20261117/app --label 2.1.9-virtual-camera-test --jobs 2，具体目标/日志见logs同任务build-20261117-075700/。真实DirectShow原生消费者32/64位及4K、I420/YUY2转换、源退出黑帧、慢消费者时间戳共10项通过；共享队列x64 30项通过。首次仅出两帧的问题为绝对参考时钟误用为相对流时间，修正后通过；慢消费者诊断发现CaptureGraphBuilder自动插SmartTee/FIFO，改直接连接图检验来源背压，并保留真实时钟。最终产品新增分配器Stop取消修正和GPU颜色测试目标已构建，相关完整复测尚待完成。

实际产品验证暂停后开启、1280×720小窗口/最小化持续输出、停止源变黑；第一次测试脚本退出等待ACK错误导致报告异常，产品本身正常退出0，修正测试退出逻辑。隔离OBS 33.0.1真实摄像机源收到1920×1080处理结果：灰阶均值95→曝光调整后180.269，缩小Veyra窗口后截图SHA完全相同，关闭黑帧、重新启用恢复；OBS.json、OBS-DEVICES.json与截图在reports/tests同任务。尚不能据此声明实际产品4K、HDR、并行录制/回放、四语窄布局和其他GPU已验收。

用户按Esc终止上一轮电脑操作后已停；本轮用户明确要求拉起手动测试，执行reports同任务manual-launch.py，从现有审计供体准备独立manual-app，以最新构建EXE/两架构自有DLL/QML/89 shader替换，保留供体原件，独立manual-profile且关闭自动恢复/预热/启动音乐。PID和SHA见reports同任务MANUAL-LAUNCH.json；窗口Veyra 2.1.9-virtual-camera-test已通过computer-use观察并置前，顶部录制旁摄像机开关可见。入口tests/codex-virtual-camera-20261117/启动虚拟摄像机测试.cmd；用户正在测试，不关闭或覆盖该实例。当前源码未提交，未合main/推送/发布；完整验收与正式封包未完成。

### 2026-11-17 手动测试采集卡无声：独立配置修正与用户确认

用户反馈测试版Veyra本身采集不到声音，正式2.1.9正常。先核对manual-profile与manual.log：原测试配置绑定MCS T911-MIC（MIC+LINE IN），系统另有T911-HDMI输入，音量1/监听默认开启，输出MOONDROP MM3A。输入日志存在非零convertedPeak，不能将“初始化成功”或“选了MIC”单独当作回归已排除。一次WASAPI 0x88890004设备失效已由原恢复链路重连；本次未改此逻辑。

为分开验证，先对固定带声视频实测：正式2.1.9和测试版Windows会话峰值分别0.050401与0.050401，摄像机开/关均非零；此结果只覆盖文件播放，不作为采集卡验收。其首轮在WASAPI尚未创建会话时过早测量，等待真实音频就绪后重测通过。接着同一实卡3840×2160 NV12 60、同一明确T911-HDMI稳定设备路径依次实测：正式版1188输入块、输入峰值0.06759、Windows会话峰值0.009717；测试版1191输入块、输入峰值0.20806、会话峰值0.040118，摄像机开启后0.178491、关闭后0.182931，均0错误。素材为实时信号且测试中音量被调整，这些峰值仅证明输入/输出非零，不作跨版本性能、音量或画质比较。

备份manual-profile的capture-preferences.v1与qml-preferences.v1.json到reports同任务audio-profile-before-20261117-090130，再仅将已验证的T911-HDMI稳定路径写入该测试配置、确认captureAudioMonitor=true，保留用户音量和视频格式。重新打开测试版采集卡对话框供用户连接；用户实际复测明确回复“现在有声音了”。本次症状经测试配置修正恢复，没有为此修改采集音频引擎或正式版配置；不将其扩大为所有音频故障均已排除。该实例留给用户使用，不停止/覆盖。

命令/证据：reports/codex-virtual-camera-20261117/audio-probe/build.py（只读Windows端点/会话静音、音量、峰值；无系统设置修改）、audio-ab.py、capture-audio-ab.py、fix-manual-audio.py、manual-launch.py --capture-dialog；AUDIO-AB.json/CAPTURE-AUDIO-AB.json/AUDIO-MANUAL-REPAIR.json；日志logs同任务。临时C++探针首次NOMINMAX缺失已修。未保存采集卡声音内容、未修改默认设备/驱动/系统音量、未合main/推送/发布。虚拟摄像机其余最终验收及正式封包仍按施工方案待完成。

### 2026-11-17 OBS列表缺摄像机：管理员权限兼容已修复

用户报告OBS列表没有设备。现场两个OBS32.1.2日志均Running as administrator:true；HKCU两架构设备/模块键完整，普通FFmpeg仍能枚举Veyra，之前仅普通OBS33.0.1通过，未覆盖用户权限组合。新增静态CRT独立veyra-camera-setup.exe与设置内安装/修复/卸载；载荷SHA嵌入构建，runas由Windows处理管理员确认，不修改UAC/OBS/驱动/其他相机。安装目录C:/Program Files/VeyraVirtualCamera（此为本功能实际安装的系统组件，不是研发临时产物），散列版本目录中仅自有x64/x86 DLL、三份许可和安装验证JSON；管理员/系统拥有和写入，Users仅RX；验证不是reparse且DACL受保护。成功后清除本用户旧覆盖，正常Veyra保持普通权限并使用machine注册；安装失败回滚本设备注册。

构建通过：logs同任务build-20261117-093030。setup-preflight.py验证原件成功、未授权普通进程安装返回740且注册不变、隔离篡改自有测试DLL返回CRC23；预检脚本首次ctypes未声明伪句柄位宽已修。安装经Windows runas完成且用户明确回复“已确认Windows管理员安装”；退出0，系统文件SHA与构建相同，受保护ACL O:BAG:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;0x1200a9;;;BU)。安装程序在其真正管理员上下文实际枚举并绑定本设备，install-result.json记录成功，HKLM两架构键及文件已核对。源码首次copy函数与std::filesystem::copy ADL冲突已更名copySecure，保留失败日志build-20261117-092406。

实际管理员OBS33.0.1测试通过：原生源宽高3840×2160，Veyra窗口1100×800，保存源图均值95；关闭黑帧均值0，重新启用源图SHA与之前完全一致。独立配置无麦克风/桌面音频源，原OBS配置不改。日志与OBS-ADMIN.json/OBS-ADMIN-DEVICES.json在reports同任务，截图tests同任务obs-admin-captures。该QA OBS在清理前已退出或无法查询，未停止用户OBS；随后CIM已确认原QA PID不存在。另补跑产品GPU转换149项/9组SDR、scRGB、PQ、奇数尺寸、线性/有界立方恢复尺寸、丢弃命令/重启，debugErrors=0，见GPU-COLOR.log；不将此算其他GPU或物理屏幕延迟验收。

更新测试入口至tests/codex-virtual-camera-20261117/manual-app-system，显示2.1.9-virtual-camera-fix，继续使用manual-profile保留已确认HDMI音频。当前PID见MANUAL-LAUNCH.json；computer-use已观察用户连接T911、3840×2160/60 FPS且虚拟摄像机开关亮起；manual-console.log明确registration=machine与NV12 3840×2160。用户自己的管理员OBS32.1.2随后已实际选择Veyra Virtual Camera，证据C:/Users/123/AppData/Roaming/obs-studio/logs/2026-11-17 09-42-51.txt的09:43:04.308，摘录回执USER-OBS-CAMERA-RESTORED.json。保持该Veyra和用户OBS运行。

当前修复仅本地分支，未合main/推送/Release；其余长期/并行录制回放、四语窄布局及不同硬件最终验收仍以计划待办为准，不称完整发行已完成。安装授权与实际设备恢复均已具体核对，不再以“普通权限可用”替代管理员验收。

### 2026-11-17 用户OBS画面不及本地流畅：限帧容差修复

现场OBS32.1.2的09:42:51日志：60/1 FPS、NV12、源关闭缓冲；09:43:04源3840×2160@60，09:44:53改6144×3456@60，画布与输出2560×1440。录制设置NVENC AV1/CQP16/P7/HQ/全分辨率多次编码，未发现能证明编码/渲染过载的统计，不将输出/绘制总帧数差值当作掉帧数。Veyra曾本地提交约119FPS而摄像机60，之后60→30与图内2X稳态约60；6K图创建约18.7秒是重建过程，不当作稳态卡顿证明。

确认VirtualCamera::record严格now<nextDue会舍弃轻微提前到达的源帧。只在摄像机限帧加入interval/4到达容差，与现有LiveRecorder一致；不加深队列、不改音频/SDK/DirectShow DLL或系统安装。GPU回归新增真正逐帧变化640×360纹理，59.94 Hz输入、±0.75ms交替抖动，独立读取NV12确认变化。受控旧版120张仅接收/发布93，修复120/120，读取初始帧加120变化帧，三槽资源丢帧0，523项/调试错误0。普通Sleep首版夹具受15.6ms计时粒度影响，曾110/115接收且读者漏采；修正为高精度waitable timer后重新对照，保留GPU-CADENCE-COARSE-TIMER.log与前后日志，不以首版夹具的重复率作为结论。名义60 Hz另一次受控旧版118/120、修复120/120，只说明不同相位下影响程度不同。

命令：build-recording-handoff.py --task codex-virtual-camera-20261117 --root E:/项目/Veyra/worktrees/virtual-camera-20261117 --build-dir E:/项目/Veyra/build/codex-virtual-camera-20261117/app --label 2.1.9-virtual-camera-fix --jobs 2 veyra_virtualcam_gpu_tests veyra_qml_ui，最终构建5.0秒，logs同任务build-20261117-095913。reports同任务gpu-check.py，最终GPU-CADENCE-5994-AFTER.log；qa.py refresh和cadence-product.py实际产品动态1080p60→已注册DirectShow摄像机→FFmpeg读取360帧，299稳态相邻对零完全重复，见CADENCE-PRODUCT.json/log。此为FFmpeg消费者短测，不冒充用户OBS/实卡/6K负载/其他GPU验收。

更新现有manual-app-system的主EXE为8506a1b43ef8d0306d23965cb41f22e58eb3b702b6f292301182862ce5bd487d（原实例已退出才替换），保留manual-profile及已确认HDMI音频。系统x64/x86摄像机模块不变，不重新触发管理员安装。建议Veyra最终输出4K、摄像机60、OBS自定义4K60/NV12/709/局部；OBS画布/输出按实际直播目标，缓冲自动/启用与关闭实测平滑性/延迟取舍。当前仅本地分支，未合main/推送/Release，也不自动修改用户OBS配置。


## 2026-11-17 虚拟摄像机3X/4X直播卡顿修复与带摄像机的2.1.9本地包（Claude）

用户反馈：软件里3X、4X或超过60帧时OBS明显变卡，30帧游戏2X正常、3X/4X卡，OBS采集改120也没用；要求修好并构建带虚拟摄像机的2.1.9版本，随后要求AMD包也弄好。在本工作树Codex未提交改动上继续，改动前快照reports/claude-virtual-camera-cadence-20261117/codex-snapshot。

根因：摄像机模块按自身时钟取最新帧，与Veyra出帧拍频（重复/跳帧，3X/4X最明显，OBS设120时摄像机端仍按自身节拍）；Veyra端2ms轮询、按槽位而非录制顺序发布、产出上限60；OBS实测又发现模块自适应延迟每2秒下调2ms，送帧相位一直漂，扫过OBS取帧时刻即成串重复/跳帧，OBS对本设备默认不缓冲、每节拍只取最新一帧。

修复：队列协议2（6帧有序环、序号、网格时间、写入时间、最多8个消费者帧率登记取最快）；CameraGrid按消费者帧率均匀挑帧并打网格时间、GPU栅栏事件唤醒、按录制顺序发布、帧率默认自动（30/60/120为上限）；模块按序每帧只送一次、延迟立即上调且600帧都富余2ms才一次下调、OBS进程内经libobs公开接口obs_get_video_frame_time/obs_get_frame_interval_ns把送帧放在两次取帧正中间、采集帧率为画布整数倍时按画布帧率送、样本时间按目标时刻、单调保护改+1（回推时间戳与原+一帧保护叠加会让带时钟下游在Receive里卡住送帧线程一帧，本轮测试中发现并修正）、送帧线程HIGHEST；设置页“更新组件”、自动帧率、“直播画面节奏”提示（输出帧率非直播帧率整数倍时，3X=90对60显示，2X/4X隐藏），四语译文；探针生产端改用协议2时钟。说明docs/VIRTUAL_CAMERA_CADENCE_2026-11-17.md。

实测（本机RTX5070，1080p30纹理平移每源帧8px，按纹理互相关测位移）：便携OBS33.0.1非管理员、1080p60画布录像逐帧，修复前4X采集60为443步重复53/跳54、采集120为重复60/跳61/错帧107；修复后4X采集60/120、2X、缓冲开/关均全部均匀（443/443级），3X仅90→60固有2.67/5.33px严格交替；CPU全核满载437/441，剩余4步与Veyra自身满载时呈现卡顿对应（同条件普通优先级对照出现一簇送帧型错帧，单次对照仅作参考）。直连消费端实际程序4X→60/120、3X、2X均0重复、送达抖动0.2–0.3ms；合成8组0重复。回归：传输64/32位各73项、原生64+32位同时采集10项（含4K、ffmpeg两种格式、生产端退出黑屏、慢消费端）、GPU摄像机523项0调试错误、UI合同、QtQuick209/0/0、i18n三语缺失0（4条旧启动音乐遗留词条未动）。

打包：test-packages/claude-virtual-camera-cadence-20261117。底包为已发布2.1.9两包，逐文件按发布ZIP核对后硬链接，改动文件一律新建；带本次EXE（PE2.1.9.0，导入表与2.1.9相同）、QML/i18n/89着色器、virtualcam/x64+x86模块与安装器、许可证与说明。NVIDIA ZIP 731459840字节SHA256 b34d3da3206b522b030244eff18089facbce8eecc8b026d554ea05ff2d9e10f9；AMD ZIP 722472974字节 ebf8943413cebd0ace05162a4248f0cb1561c8d946ba1baaeef3cd570095bc5e；源码ZIP（打包时工作树，未提交）7034a89223ef0a14ad96045ea23f3f3cb5dc264670cc0151d5c88ea77f3fe7da。AMD首次封装被本人脚本的exe白名单拦下（底包自带RX7000降噪worker），改为允许按发布ZIP核对过的底包exe后重封。两包解压后逐文件核对清单、最小PATH冷启动（主页0错误、视频178/177帧）；用解压包本身跑OBS：NVIDIA 4X采集60为440/440、采集120为443/443，AMD包FSR3.1 2X为444/444，OBS加载的模块SHA 725091b9…与包清单一致。启动入口test-packages同任务/启动2.1.9虚拟摄像机测试-NVIDIA/AMD.cmd（独立配置）。

发现：releases/codex-release-2.1.9-20261115的NVIDIA发行目录package-manifest.json于09:42被reports/codex-virtual-camera-20261117/manual-launch.py经硬链接测试目录原地改写（candidate 2.1.9-virtual-camera-test）；其余1695文件与发布ZIP一致，AMD目录一致，发布ZIP与SHA256SUMS一致。未修改，待用户决定是否从发布ZIP恢复；本次打包不取该文件。

收尾：测试中注册到当前用户的摄像机已删除，系统级v1-fd0d325098133a6999af7531未动（管理员OBS需在设置点“更新组件”并确认UAC）；解压校验副本与测试stage已删，测量证据保留在reports/logs/tests同任务。未提交、未合main、未push/Release。未验证：AMD/Intel实卡、用户5090/实采集卡/真实直播、管理员OBS加载新系统组件、Zoom/Teams/浏览器等消费端。


## 2026-11-17 两个（虚拟摄像头）包追加到GitHub v2.1.9（Claude，用户授权）

用户要求紧急把带虚拟摄像机的两个包发布到GitHub 2.1.9 Release并加说明；原两个包不删，新增两个在名字后括号“虚拟摄像头”。发布前从已测包重封发布版（releases/claude-release-2.1.9-virtual-camera-20261117）：除RELEASE_NOTES.md、GPU-PACKAGE.txt、package-manifest.json与两份release-runtime-manifest.json改写为“已作为v2.1.9附加下载发布”外，其余文件均为已测包硬链接并逐一核对哈希；两包解压逐文件核对与最小PATH冷启动通过（视频NVIDIA181/AMD188帧，0错误）。Likely7/Veyra-NRVideo的v2.1.9新增Veyra-2.1.9-virtual-camera-NVIDIA/AMD-win64-portable.zip与校验文件，显示名“Veyra-2.1.9-NVIDIA/AMD-win64-portable（虚拟摄像头）.zip”“SHA256SUMS（虚拟摄像头）.txt”，SHA256 NVIDIA 4e00e26197da82053d359dc0edec25c56876eae17a5a54789919b07ee445999a、AMD 6e962bc4c7298f04bfffea33edfd4fc4e4373a1435612d38b4cf7ec37c9eeb40；v2.1.9-sources新增Veyra-2.1.9-virtual-camera-source.zip（显示“Veyra-2.1.9-source（虚拟摄像头）.zip”，7034a892…）。两Release说明在最前加追加段落，原文保留（备份reports同任务github/）。服务端摘要/大小与本地一致、匿名下载可用；原两包、SHA256SUMS与Latest不变。首次上传v2.1.9时读取Release即EOF失败、未产生半截资产，重试成功。代码仍未提交、未合main、未push分支或标签；群公告未发。

## 2026-11-18 全分支整合与项目整理（本地main）

用户授权把Claude最新虚拟摄像机及各分支功能/修复并main并整理项目。inventory.py核对40个工作树/60个分支；main54aa357落后远端跟踪bf596e1三条已有文档提交，虚拟摄像机同树72文件未提交。原样提交740534e（Codex完整接入+Claude协议2/OBS节拍修复）后快进main，无代码冲突；checkpoint/pre-main-integration-20261118及checkpoint/virtual-camera-claude-snapshot-20261118留档。旧产品分支内容已入main，脏树产品文件另核对历史blob并查回放按钮、DLSS模型、精修光流等现实现，未将旧文件倒合；4条暂停/诊断/原型继续隔离。

从唯一main源码全新构建10目标641步325.3秒，build-recording-handoff.py --task codex-main-integration-20261118 --root E:/项目/Veyra/worktrees/main-claude-anr-20261113 --label 2.1.9-main-integration-test --jobs 2，日志logs同任务build-20261118-003913，附加Win32测试目标通过。EXE6c1a1fc1…、89着色器逐SHA；回放37/0、修复合同328/0、时序/UI合同退出0、GPU摄像机523/调试0、x64/x86传输各73、QtQuick209/0/0，i18n缺失/占位符0。实际新程序DLSS4X→60/120分别420/839稳态样本，0重复/倒退；摄像机+录制+回放同时开启，两份1080p文件267/275帧完整解码无错，30FPS静音夹具，不冒充60源帧或采集音频。actual OBS/管理员新系统组件、其他GPU/实卡/长期直播本轮未重验，Claude前轮证据单独保留。

archive-branches.py先tip映射/bundle verify/逐ref校验，再移除23干净E盘树与45已合分支引用，9脏树/4隔离/摄像机对照树保持；无强制删除、无远端或标签删除，依赖/用户配置/原包保持。bundle94032300字节、源路径减少2100030553字节（均非实际净磁盘回收）。收拢AGENTS/CURRENT_STATUS/DEVELOPMENT当前入口，全文归档历史；更新E盘根入口，补齐第三方修改清单。旧发行NVIDIA package-manifest从原ZIP原子恢复，qa.py防写穿硬链接；恢复脚本编码名错误与收尾注册核对夹具GUID/输出编码错误已纠正，未删系统模块，实际移除本任务x64/x86当前用户注册。所有失败证据/脚本/恢复清单在reports/archives同任务。

当前源码main-claude-anr-20261113，build/tests/logs/reports/tmp统一codex-main-integration-20261118，独立启动tests同任务/启动main整合测试.cmd，保留原HDMI配置。详细结果docs/MAIN_INTEGRATION_2026-11-18.md及FINAL.json；不push、不新Release、不关机。本轮单Agent自审，不宣称独立Reviewer或全硬件验收。
## 2026-11-16 Elgato 4K X：自动识别 HDR 信号源（Claude，未提交）

用户 4K X + P010 时“自动”保持 SDR，需手动选 HDR·PQ。原因：4K X 不支持厂商属性集（720/721/722），驱动也不声明 PQ。实机核查（USB\VID_0FD9&PID_009B）：只有 UVC 视频与 UAC 音频接口，没有 HID 接口，因此 Elgato 官方 HID 协议不适用；厂商控制在 UVC 扩展单元 {961073C7-49F7-44F2-AB42-E940405940C2}（拓扑节点 3）。

改动：`readElgato4kxHdrPacket`（`src/source/ElgatoHdrControl.cpp`）按 Nitlink f39b909（MIT）的邮箱协议读取信号源 HDR InfoFrame；`configure` 在非 MK.2、厂商属性读不到有效包时改走该路径，之后沿用原有 InfoFrame 校验与自动 PQ/HLG 逻辑。每次连接只查询一次；首个写入被拒即停止。手动选择、MK.2 与其它采集卡路径不变。

验证：本机无项目依赖，未构建应用或 `veyra_capture_color_tests`。用 MSVC 14.50 /W4 单独编译 `ElgatoHdrControl.cpp`+`Log.cpp`+`ElgatoHdrCases.h`：34/34 通过（新增 4 项邮箱用例）。真实 4K X 上 `configure` 返回成功，应答 37 字节 A1/22、校验通过、内容全零（当时信号源为 SDR）→ 保持 SDR。**HDR 信号源下的真实应答未验证**，应用内整体流程未验证。未提交、未 push。

补充（同日，HDR 信号源实测）：用户确认主机输出 HDR 后复测，真实应答为 `A1 22 00 00 87 01 1A 02 00…00 99`：InfoFrame 头后直接是载荷，**没有 InfoFrame 校验字节**（EOTF 在第 3 字节），原严格解析因此判无效、保持 SDR。修正：`readElgato4kxHdrPacket` 复制时补回校验字节恢复标准布局（完整性已由邮箱校验和覆盖）；测试夹具改为真实布局。重编后 34/34，/W4 无警告；真实 4K X：`InfoFrame valid=true eotf=2`，`configure` 得到 PQ、hdrPath=1。该信号源的静态元数据全零（peak/MaxCLL=0），元数据字段偏移与 HLG 未能实测。应用仍未构建，未提交。

补充（同日，应用内实测，两处修正）：用户授权后在本机搭建最小构建（Qt 6.8.3、FFmpeg n9.0.1 头文件＋由已安装 2.1.9 DLL 生成的导入库、DLSS SDK 310.7、NVOF 头文件、nv-codec-headers n13.0.19.0；FSR/XeSS/AMF/串流/libass 未编入），产物在 D:\veyra-build，用已安装 2.1.9 的副本和独立 data-dir 运行。发现并修正：(1) `tests/unit/ElgatoHdrCases.h` 直接包含 `<ksproxy.h>` 抢在 `__STREAMS__` 设置之前，导致 `veyra_capture_color_tests` 中 IKsPin 未声明、无法编译；改为包含 `DirectShowCaptureSetup.h`。(2) 应用内自动识别到 PQ 后图形链报“Unsupported PQ/HLG colorimetry”：4K X（UVC）驱动无论信号源如何都显式声明 BT.709，自动路径原先保留驱动显式色域。现仅 MK.2 保留驱动显式矩阵/原色，其它 Elgato 卡在信号源为 HDR 时采用 BT.2020（与手动 HDR 一致），并新增对应用例。`veyra_capture_color_tests` failures=0；用户在真实 4K X + PS5 上确认“自动”已进入 HDR。NVIDIA 功能、MK.2 实卡、HLG、元数据偏移仍未验。

### 2026-11-18 PR integration candidate

All eight requested features are present in the isolated integration tree.
Seven PR heads are retained as merge parents. PR #136 is imported as source
only because its original history contains DLL/LIB dependencies; source-built
libdovi is staged externally. Candidate is not yet accepted: full build and
regressions are ongoing, with exact logs under
`E:/项目/Veyra/logs/codex-pr-integration-20261118` and reports in the matching
`reports` directory. Linux CI is being added to validate the separate OBS module.

### 2026-11-18 八项社区 PR 完成兼容验证，准备更新 GitHub main

用户授权 #140/#136/#133/#127/#115/#99/#96/#75 全部整合并做好兼容。隔离分支 codex/pr-integration-20261118；七个原 PR head 是合并祖先，#136 从 db5a4e5 纯源码采用，外部 libdovi 3.4.0 从 quietvoid/dovi_tool d1abe0e 自建，DLL/LIB 不进入新源码历史。完整说明见 PR_INTEGRATION_2026-11-18.md。

本轮真实结果：Windows 产品构建；预设634/0、Quick220/0/0、RPU256/0、HTTP20/0、修复合同370/0、bridge音量16/0、音频DSP51/0、replay37/0、GPU摄像机523/debug0、截图/压缩软硬解/颜色合同/PS5加密回环均通过；4X->60/120实际消费者0重复0倒序，录制+回放+摄像机同时运行且监听静音仍录得AAC RMS约0.0882。Linux Ubuntu24 CI run44283832801构建/14 LUT输入/安装布局通过。命令与旧失败/修复均保留 E:/项目/Veyra/{reports,logs}/codex-pr-integration-20261118；ACCEPTANCE.json 明确最终结果替代来源。所有测试配置、音视频、SDK/生成头和运行库在E盘任务目录，不改用户配置、系统摄像机或正式ZIP。

发现并修复：预设v16-21误读自动倍率字段、节点编辑器v17嵌套上限、重复旧显示面板/HDR观察失效、跨拖动seek抑制、MMR常量漏整数、GUI线程网络解析/过期结果、回环HTTP边界、韩语侧栏宽度、Linux透明度/LUT失败残留。初次测试stage缺Qt测试/offscreen组件已补齐，保留原失败；没有拿跳过当通过。B站真实账号写操作、实Elgato/Xbox/PS5、其他GPU、完整P7双层片库与Linux GPU视觉本轮未验，详见记录。

当前 GitHub main 仍 bf596e1，八个原head未变化；#96已从draft转ready。下一步推送已测兼容提交，通过整合PR更新main，并核对原PR状态。未授权新Release或关机。


### 2026-11-18 八项 PR 已更新 GitHub main

GitHub #146 merge 成功：bd35431a6fe42ff4757fba4dec887e72a066e545，输入 head 5d9a2aee 已通过 Windows run44288445771、Linux runs44288361404/44288445800；七个原 PR (#140/#133/#127/#115/#99/#96/#75) 远端 merged=true。#136 的所有源功能已按纯源码导入，原 PR 已关闭为 adopted 并附 #146/合并提交/排除 DLL/LIB 历史原因，merged=false 的事实保留。

本地 main-claude-anr-20261113 干净树已 ff-only 同步。摄像机传输32/64位各73项通过；临时HKCU注册仅指向本任务stage的两项已撤销，HKLM/用户配置/既有Release不改，QML测试探针撤下。收尾补 source-root cache guard，拒绝把隔离树的旧构建冒报为main；开发示例改用新的 main-app 输出目录。完整远端/源码/产物 SHA 与 CI 摘要存 reports/codex-pr-integration-20261118/FINAL.json。

### 2026-11-18 main 合并后 CI 的依赖源超时

main run44346915750 在 us-east-2.ec2.archive.ubuntu.com 的 HTTP 包下载阶段耗尽10分钟，被取消；配置、编译、测试未执行，不记录为通过。此前5d9a2aee的Windows和两次Linux CI成功保留。CI改用官方Ubuntu HTTPS端点、仅必要依赖和20秒网络超时/2次重试，保留原Ubuntu仓库和签名验证，不换第三方包。YAML、内嵌Python及镜像替换范围本地检查通过；实际重跑结果追加到外部FINAL.json。此次只改CI，不改已验播放器代码。

补充：run44349210234 同样在依赖安装超时。完整日志确认runner用 file:/etc/apt/apt-mirrors.txt 的 mirror+file 间接源，上一条直连URL替换未覆盖，仍访问旧HTTP镜像。已适配 mirror+file、传统.list 与deb822.sources，并以5个源文件夹具执行实际内嵌CI代码，Ubuntu源/安全源/签名keyring/第三方源保留全部通过；本次失败仍保留不算通过。

测试清理纠错：cleanup-qa.py调用复用write函数，曾经由硬链接误写本地正式NVIDIA目录的package-manifest.json；从已发布SHA256=4225ecb1…的原ZIP原子恢复清单fb19ef3c…，正式目录1695文件逐SHA全部一致，ZIP未变。当前QA清单已断链；本任务及前序main任务的cadence_app.py写JSON改为原子替换，并用真实硬链接夹具验证原文件不变。记录reports/codex-pr-integration-20261118/MANIFEST-REPAIR.json；旧错误内容保留作证据。

最终结果：main run44351556868（b4015dd4）已成功，依赖安装、模块配置/编译、14项LUT输入与安装布局全部通过；mirror+file真实适配解决了旧源残留。与此前Windows/整合分支Linux结果分别保留，两次超时没有改写成通过。正式NVIDIA目录1695文件与原始发布ZIP清单逐项一致，ZIP SHA256仍4225ecb1…，测试清单误写已恢复并修正复用写入函数。至此八项PR功能、兼容修复、GitHub/local main同步、测试、依赖与清理记录完成；未发布新运行包、未改系统组件或关机。

### 2026-11-19 PS5 SDR 码值修复开工

用户图片反馈的 BT.1886 解码/sRGB输出不匹配已在当前main33dfdf71源码核对。隔离 codex/ps5-sdr-code-values-20261119，计划 PS5_SDR_CODE_VALUES_PLAN_2026-11-19.md。只改PS5颜色合同，保留通用shader/HDR矩阵与增强；加入实际源初始化/软硬解/8位回退/10位PQ与GPU输出对照。产物 E:/项目/Veyra/{build,tests,logs,reports,tmp}/codex-ps5-sdr-code-values-20261119；复用已核验的外部SDK/Chiaki/libdovi/patchedFFmpeg。无主机连接、用户设置、远端发布操作。结果待本轮执行后记录。


### 2026-11-19 PS5 SDR暗部修复完成本地验证

原因确认：RemotePlaySource在SDR置displayReferred709，BT.1886解码后由SDR sink以sRGB编码，压暗灰阶。现在初始化合同与实际帧级都设置SDR preserveSdrCodeValues，HDR/10位PQ与decoder reset关闭该策略，8位回退恢复；不改全局shader/范围矩阵/主机/增强算法。测试目标更新旧remote-yuv错误参考并增加旧策略负对照，真实SourceTests接入CMake、共用生产初始化且增加HDR10/8位回退，生成夹具同时适配Unicode路径。

构建命令：scripts/acceptance/build-recording-handoff.py --task codex-ps5-sdr-code-values-20261119 --root E:/项目/Veyra/worktrees/ps5-sdr-code-values-20261119 --label 2.1.9-ps5-sdr-test --jobs 2，libdovi/Chiaki三项option沿用开发入口，目标qml_ui/remoteplay_source_tests/yuy2_color_tests/hdr_color_tests/capture_color_tests/source_fidelity_tests。首编译测试参考删代码时漏花括号失败，已修正，原build-20261119-024957日志保留；build-20261119-025700六目标通过。

prepare-qa.py生成H264/HEVC8/PQ10；run-qa.py完成9/9预期结果（8正向+1旧策略负对照）。GPU四组旧策略误差13，新策略1，呈现回读误差0；实际软硬解SDR/HDR/8位回退、文件/采集/HDR、冷启动通过；89shader独立核验一致。日志及SHA在 E:/项目/Veyra/{logs,reports}/codex-ps5-sdr-code-values-20261119；私有app和media在tests同任务，临时目录在tmp同任务。stage独立复制，没有硬链接，不改正式包、真实配置/凭据或系统组件。真实PS5/Chiaki/显示器同场景未复测，不宣称现场画质验收。记录 PS5_SDR_CODE_VALUES_2026-11-19.md / FINAL.json。本轮本地提交/合main，不推送或发布。


### 2026-11-19 项目页更新至15群

用户授权把新交流群二维码更新到GitHub项目页。隔离分支codex/community-group-15-20261119从远端main创建，仅更新README.md、README_CN.md及RELEASE_SUPPORT模板；README_EN.md继续链接首页。原图无修改复制为docs/images/community/group-15-20261119.png，标注15群与2026-11-26前有效，双图width220及赞助图保留。准备脚本和图像/源码校验记录位于E:/项目/Veyra/reports/codex-community-group-15-20261119；执行git diff --check及原图逐字节核验。本次仅授权项目页公开更新，不发布软件包，也不将前轮未推送的PS5产品改动附带推送。远端更新后核对README和图片原始字节。

### 2026-11-19 社区 PR 整合与 B 站功能移除

用户授权按审查结果适配 #168、#156、#59、#166、#167、#161，评估 #158、#165、#62 并关闭未采用项。隔离分支 `codex/community-prs-20261119` 从远端 main `0dac67a0` 建立。已移除应用内 B 站站点模块和扩展 Cookie 转交。沿用通用播放、字幕和 Dolby Vision，旧预设继续读取。详细改动和验收在 [社区 PR 整合](COMMUNITY_PRS_2026-11-19.md)。

Windows 用 `scripts/acceptance/build-recording-handoff.py --task codex-community-prs-20261119 --jobs 2` 构建。首次 MSVC 响应文件中的非 ASCII Qt 路径导致 LNK1181，核验既有 ASCII Qt 入口指向相同实体后完成链接。真实 MCS-T911 1080p60 NV12 验证经过重连。HDR10 DXGI 元数据发送与清除、P8.4 色彩、libdovi、AV1 硬软解、PS5 队列和虚拟手柄回归均已执行，未触发真实主机连接。日志、测试夹具、构建及回执存于 `E:/项目/Veyra/{logs,tests,build,reports}/codex-community-prs-20261119`。


### 2026-11-19 全屏发糊/像素化：送显缩放改为高质量（Claude，未提交）

原因：PresentBlit 精细采样此前只给 PS5 远程游玩，其他来源全屏放大用双线性（软）、缩小时双线性跳过源像素（锯齿闪烁）。现在所有来源与大图预览默认精细采样，VEYRA_TEST_PRESENT_BILINEAR=1 可恢复旧算法对比；1:1 原样拷贝、放大有界 Catmull-Rom 不变，新增缩小：Catmull-Rom 按倍数加宽，≤2:1 16 次、2–4:1 64 次配对取样（与逐像素卷积一致），>4:1 封顶 2:1 宽度；取样值>1.0（scRGB 线性 HDR）时限制在正瓣样本范围防暗圈。虚拟摄像机非 1:1 跟随为有界三次插值。新 veyra_present_scaling_tests（真实着色器对 CPU 模型、HDR 亮块、波带片、耗时）全部通过，波带片误差降为 1/2.1–1/2.5，GTA 1080p→1440p PSNR 44.62→46.91dB；RTX5070 送显 4K→1440p 0.044→0.295ms、1080p→1440p 0.060→0.095ms。preview_geometry 旧/--fine 各 23/23，虚拟摄像机 GPU 523/0。真实程序窗口 A/B 因用户正运行 2.1.9 与 OBS 未执行；实卡全屏和其他显卡未测。分支 claude/present-scaling-20261118（main 20a75845），记录 docs/PRESENT_SCALING_2026-11-18.md 与 reports/claude-present-scaling-20261118/FINAL.json。

### 2026-11-19 Claude 工作接手：本地综合测试版

在 codex/claude-handoff-20261119 整合 PushFPS 移植、全来源送显缩放和多语言界面。之前三个工作分支均保留源码提交。主程序构建使用 scripts/acceptance/build-recording-handoff.py --task claude-pushfps-ports-20261119 --jobs 2，复用同一源目录的构建缓存。专有依赖保持在源码树外。

语言选择、系统匹配、偏好设置和词库维护工具支持西班牙语、法语、德语、巴西葡萄牙语及俄语。从固定 PushFPS 版本按原文和语境复用翻译，缺项采用本地机器翻译并校对常用操作及视频术语，来源见 THIRD_PARTY_NOTICES。没有母语全面审校。修复 B 站整句、GPU 耗时栏和多语言控件排版。extract.py --check 覆盖当前提取的 3189 条消息，各语种缺失 0、占位符问题 0；运行时切换测试通过。QtQuick 初测有一项滑杆宽度回归、两项截图输出目录错误；修复宽度与测试环境后 220/0/0。两种尺寸的巡检计数及长文本边界见外部回执。

综合测试版的 91 个着色器已核对。真实窗口缩放新旧算法 A/B 共 4 次成功抓图，图像放大及缩小均有输出差异，最终四次的引擎错误均为 0；没有将窗口抓图当作物理屏幕测量。PushFPS 设置、实际窗口捕获和硬件边界见 PUSHFPS_PORTS_2026-11-19.md。命令、失败日志及结果存 E:/项目/Veyra/reports/codex-claude-handoff-20261119 和同任务 logs；启动程序与独立手测配置在同任务 tests。未推送、未发布软件包。


### 2026-11-19 美乐威低延迟掉帧

用户现场 `logs(3).rar` 的两份日志经 tar 只抽取日志文件到 E:/项目/Veyra/logs/codex-magewell-low-latency-20261119/field。明细见 MAGEWELL_LOW_LATENCY_2026-11-19.md，时间段与统计脚本/回执见 E:/项目/Veyra/reports/codex-magewell-low-latency-20261119/field.py 与 FIELD.json。开关对照 4K P010 59.94 Hz，SDK 计数 56.33/56.40 FPS，普通回调中位数 59.94 FPS。启动双路与稳态串行 DMA/交付分别处理。两个锁页缓冲只允许单笔在途 DMA，下一笔就绪时在拷贝前发起，保持单帧邮箱。失去 DMA 完成或卡内确认持续漏帧时释放 SDK，再按原协商方式恢复 DirectShow，并标记时钟边界。

在 E:/项目/Veyra/worktrees/magewell-low-latency-20261119 从综合测试版 2be802ee 隔离修复，产品提交 4e29ff4a。build-recording-handoff.py --task codex-magewell-low-latency-20261119 --jobs 2 启用原版 Magewell SDK 和既有 libdovi、Chiaki 固定输入，首次完整构建 336.7s，提交后增量构建 8.4s，最终回执 build-20261119-082706/receipt.json。部署脚本独立复制既有 QA stage，91 个着色器逐哈希核对。8 个预期结果均通过，包括无卡探针按预期返回 1，DLSS/VFG 四组 P010 回归 debugErrors=0，以及产品采集对话框启动。extract.py --check 缺失和占位符问题均为 0。

初次启动自动生成的约 2.7 MB Qt 缓存已从 C 盘对应本次唯一摘要路径移至 E 盘任务 tmp。显式重定向后复测通过，手测入口默认采用同一隔离策略。实卡端到端帧率和延迟需现场验证，未改运行库、用户配置、驱动或发行包。可运行入口在 tests/codex-magewell-low-latency-20261119/启动美乐威低延迟测试版.cmd。

### 2026-11-22 启动器诊断与采集驱动断连恢复

在 `codex/capture-busy-status-20261120` 的 `f03fe1ba` 上继续。现场 2.2.0 日志和转储见 `E:/项目/Veyra/reports/claude-launch-hang-20261122`。现场的引擎线程分别阻塞在 DirectShow 图的 Stop 和设备枚举或打开调用。启动器故障当时没有具体的 Windows 错误记录，现场拦截原因仍缺乏证据。

便携启动器检查版本路径与主程序，区分找不到文件、路径类型异常、创建进程、等待、读取退出码及已知加载器错误。原生提示显示中英文、实际路径及适用的系统错误。诊断覆盖写 UTF-8 的 `launcher-last-error.txt`，优先写入持有安装锁的安装目录，回退至 `%LOCALAPPDATA%/Veyra/`。自动回滚会保留导致回滚的诊断。目录属性检查若没有系统错误码则写 `n/a`。19 条本次新增消息的 9 种翻译已入词库。

采集重连等待按 1、2、4、8、15 秒递增，5 次未收到有效新帧即失败。正常 Run 后仍保留计数，只有有效视频帧重置计数。DirectShow `EC_DEVICE_LOST` 按参数区分设备移除和重新出现，两种通知均要求重新建图。10 分钟内累计第 10 次移除时停止自动重连。断连提示覆盖现场的三个 HRESULT。Watchdog 在采集 Stop、枚举、建图、Run 和释放期间单独记录诊断，首次超过 8 秒时推送采集提示。同一会话、相同阶段和完整调用栈只写一份转储，每会话最多写 16 份采集转储。真实驱动的 COM 图、回调释放和 GPU 资源仍由引擎线程串行管理，单独增加等待超时无法取消已阻塞的驱动调用。界面独立的格式查询退出时限、按设备阻止后续查询属于后续范围。

复用同一源码树的 `E:/项目/Veyra/build/codex-capture-busy-status-20261120`，使用 `py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-launch-hang-20261122 --jobs 2 --build-dir <同一构建目录> --root <本分支工作树> <targets>` 及固定依赖选项。11 个目标成功，包括主程序、启动器、采集和实例测试、界面与词库测试、回放集成测试。`scripts/i18n/extract.py --check` 的 3208 条源文案缺失和占位符异常均为零。91 个着色器部署后逐文件核对一致。

验收命令和产物在 `E:/项目/Veyra/{tmp,tests,logs,reports}/codex-launch-hang-20261122`。用 `launcher-smoke.py` 验证 13 项，包括原生弹窗与 UTF-8 记录的错误 2、5、216、模拟的 NTSTATUS、路径类型、备用日志、参数转发、两种回滚和工作进程。Windows 实际给测试用损坏文件返回 216，夹具接受处理范围内的 193 或 216。初轮脚本改用 cl 的完整路径和只发往夹具窗口的 WM_CLOSE 后完成复测。签名更新夹具在本机回环完整安装 2.1.10，再因主程序缺失回滚到 2.1.9。更新测试使用已有测试签名和旧版更新工作进程。

`veyra_live_presentation_tests --capture-no-video` 用视频回放和假采集重开验证真实计时与状态。45.055 秒完成 5 次重开和无帧超时，进入手动重试提示。采集启动测试 23 项通过，包括 3 个 HRESULT、收到视频后清零、10 分钟限制和独立夹具进程的 PID 建议。其余执行的 7 个套件通过，Qt Quick 为 241 通过、0 失败，色彩面板夹具的已知 `groupBypassMask` 警告次数仍为 7。真实 Veyra Qt 进程以 `VEYRA_TEST_ENGINE_HANG_MS=9000` 和 `VEYRA_TEST_CAPTURE_DRIVER_STALLS=1` 测试两次相同驱动等待，中文和英文均两次出现正确提示，每会话只有 1 份转储。普通引擎等待的负对照继续使用原提示。窗口操作、配置及截图探针限于私有夹具，部署的 QML 最后核对与源码一致。

未连接实体采集卡，实卡正常取流、换格式、拔插、厂商驱动行为及安全软件实际隔离场景未复测。仅本地提交，未合并 main、推送或发布。

### 2026-11-22 PS5 高码率 UDP 接收缓存

Windows 有线局域网下，请求 100 Mbps 时周期性卡顿，降到 15/20 Mbps 后改善。固定 Chiaki 的两个 SO_RCVBUF 初始化分支都复用了 0x19000（100 KiB）的协议窗口；新增 0005 补丁，独立请求 4 MiB socket 接收缓存，保留协议窗口和握手不变。同步 build-native.ps1、完整来源验证器、依赖锁与开发文档；新增真实 loopback socket 回归，覆盖新建及传入 socket 两条路径。相同容量的既有社区方案见 [CrisBuen/NLFork](https://github.com/CrisBuen/NLFork)。

本次从 PR 源码配置 services/remoteplay-probe，Release/MSVC 19.33，构建并发 2。复用已核验的固定 Chiaki stage 与 /MD 静态依赖；本机 probe 对已有 sscanf/getenv 报 C4996，私有 CMake 配置补充 _CRT_SECURE_NO_WARNINGS 并保留 /EHsc，未修改产品编译选项。构建目标为 veyra_remoteplay_udp_buffer_tests、veyra_remoteplay_feedback_wire_tests、veyra_remoteplay_native_probe、veyra_remoteplay_core_tests；ctest --test-dir <build-native> -V -E "rp[.]dpapi_profile" --timeout 30 --output-on-failure：82/82 通过（79 个 offline-core、native 初始化、UDP buffer、feedback wire）。两条路径均读回 SO_RCVBUF=4194304、a_rwnd=102400；feedback wire 为 8 个加密 history 报文和 1 个 state 报文。未构建的 DPAPI profile 测试明确排除。完整命令、失败日志和通过记录保留在本次私有验证目录。

此前包含同一 UDP 补丁的 2.2.0 本地产品测试包已编译并完成启动检查，用户反馈 100 Mbps 已流畅；该包另含本机编译适配，不将其视为严格单变量对照。本 PR 本次仅重建上述原生目标，没有重新构建完整 GUI，也没有自动连接 PS5。未测修改后丢包率、端到端延迟或其他机器效果；本次提交仅包含 UDP 修复、构建接线、回归与记录。

### 2026-11-21 撕裂提示复审

在 \`codex/tearing-diagnostics-20261121\` 分开判断 VRR 能力与实际状态。已生效或应用使用 VRR 时跳过，可用 VRR 且送帧率达到刷新率的 90% 时也跳过。其余在固定刷新、持续五秒和有足够样本时可以提示。送帧数用 DXGI 统计差值。提示改成琥珀色并停留 6.5 秒。

构建 \`veyra_tearing_detector_tests\` 和 \`veyra_qml_ui\`，并发 2，记录在 \`E:/项目/Veyra/logs/codex-tearing-diagnostics-20261121/build-20261121-231937\`。单测含现场统计复放共 17 项通过，488 个窗口复放只报告一次。RTX 5070 接 320 Hz 显示器，在实跑窗口和全屏时均检测到可用 VRR、实际未开启。每组 11 个样本，窗口各窗中位数 3.688–4.644 ms，全屏 4.735–7.639 ms，共 0 次误报。私有 UI 探针确认琥珀色提示及原有红色错误样式。全屏样本合成模式未知，独立翻转及驱动强制关闭垂直同步的实机正对照待测。日志在 \`E:/项目/Veyra/logs/codex-batch-review-20261121/tearing\`，手测版在 \`E:/项目/Veyra/tests/codex-tearing-diagnostics-20261121\`。

## 2026-11-21 补帧准心/HUD 保护与剔除区域模式

从本地 main \`eb5fd6d0\` 起独立分支 \`codex/fg-hud-protect-20261121\`。新增默认关闭的独立 HUD 保护，将局部位移估计、置信度、背景修补、补帧专用流向量和生成帧恢复接入共享图。XeSS 收到无 HUD 的输入和预乘 UI。每个剔除区支持全部效果、仅补帧和准心/HUD，旧预设及新画框默认全部效果。仅补帧保留增强真实帧的超分、NR 和 HDR。编辑、几何和模式随预设及会话保存。

\`scripts/acceptance/build-recording-handoff.py --task codex-fg-hud-protect-20261121 --label 2.2.0-hud-protect-test --jobs 2\` 构建主程序及相关目标。日志在 \`E:/项目/Veyra/logs/codex-fg-hud-protect-20261121\`，构建与私有测试版分别在 E 盘同名 build、tests 目录。实际回归和完整命令见 [验收记录](<E:/项目/Veyra/reports/codex-fg-hud-protect-20261121/RESULTS.md>)。修正初次探针漏选生产导出设置、旧测试枚举和测试运行库路径后重测。

RTX 5070 同帧对照，DLSS 2X/4X 拖影 7/13、19/39 → 0，FSR 3.1 和 ANR 2X 各 13/13 → 0，启用时真准心误差 0。真实 HDR 录屏里「仅补帧」框内外亮度差 39.52% → 2.87%，DLSS 2X HEVC 导出 96 帧/60 FPS、64 帧样本的拖影 10 → 0。XeSS HDR10 从真实软件跑过三组配置。1440p/4K 每张真实帧新增 GPU 阶段中位数之和约 0.13/0.21 ms，每张生成帧合成约 0.007/0.009 ms。DLSS 框外逐像素一致性仍有误差，FSR 4 ML、采集卡和真实游戏待实机验收。独立测试版仅本地，用户配置及运行库身份保持。

### 2026-11-21 动态 HUD 复审

\`codex/dynamic-hud-20261119\` 的 \`70241356\` 保留作实验记录，停止并入它的独立开关和事后掩码。在 \`codex/fg-hud-protect-20261121\` 复用固定细边框和稳定底色的识别思路。框选的数字或血条在 A/B 之间变化时写入同一张保护掩码。掩码参与补帧前修复和生成帧恢复，恢复仍取时间最近的真实帧。新增证据只在当前配对有效。保留用户确认的独立 HUD 自动锁定。

\`veyra_qml_ui veyra_repair_fg_tests\` 构建通过，日志 \`E:/项目/Veyra/logs/codex-fg-hud-protect-20261121/build-20261121-233256\`。RTX 5070 上的动态细框夹具，关闭时 DLSS 2× 最大通道误差 196/255。开启后 DLSS 2× 检查 6,738 个变化像素、4× 检查 20,214 个、VFG 2× 检查 6,738 个，最大误差均为 0。静态自动准心、手动椭圆及 200×200 静止块回归通过，真实帧像素误差 0，D3D12 调试层无错误。初版连续平移时误以为是切镜，从而跳过一对帧，最终让跨帧稳定的双边框独立提供屏幕空间证据。

新的动态识别要求窄框里的固定细边框与稳定底色。无边框动态数字、半透明动态 HUD、其他游戏实机和 XeSS 的 SDK 生成图待测。着色器经 staging 校验，测试版仍在 \`E:/项目/Veyra/tests/codex-fg-hud-protect-20261121\`。过程数据和对照见 \`E:/项目/Veyra/reports/codex-batch-review-20261121\`。

### 2026-11-22 平滑背景准心/HUD 复审

同一 HUD 分支在 `c9a8b3a3` 上加强背景位移验证、保守修补和柔边合成。可用的外部光流中位数作为候选，仍须通过图像验证。VFG 独立匹配。不可信时当前补帧输入和流保持原样。动态细框 HUD 仍保留同一对帧内的变化。

`scripts/acceptance/build-recording-handoff.py --task codex-hud-review-20261121 --jobs 2` 构建 UI 与 GPU 测试，96 个着色器校验一致。RTX 5070 的 58 个连续匀速配对最大误差 2 px，开启时两后端 119 张生成帧均保住 84 个准心本体像素，原噪点素材开启时强拖影为 0。命中短标记和 VFG 切镜仍见残留。首次录制误带整框剔除，最终关闭后重跑。八段录屏、1440p/4K GPU 耗时、原始日志和未验边界见 [复审验收](<E:/项目/Veyra/reports/codex-hud-review-20261121/RESULTS.md>)。本轮日志、测试程序、录像和临时文件位于 E 盘同名任务目录。本地隔离测试分支。

### 2026-11-22 两档 60→30 采样

从本地 main `eb5fd6d0` 建立 `codex/half-rate-variants-20261121`。兼容自动去重保留 ID 5 与 #156 行为，原版用 ID 6。保留首份相位、PTS 和半速送显策略。两档实时切换只重置采样器。新档的预设 v24 / 会话 v19 在 `.half-rate-variants` 保存，HUD 的预设 v23 / 会话 v18 保留。列表、节点、预设摘要和状态统一显示九语档位名。

`scripts/acceptance/build-recording-handoff.py --task codex-half-rate-variants-20261121 --jobs 2` 构建主程序和相关测试，91 个 shader 校验一致。时序 506 项通过，1,048,576 项对拍差异 0。生产引擎回放菜单原版/兼容档每秒保留 30/20 张，锁 30 时均取首份。来回切换只创建一次图，revision 保持 2。真应用中英文 320 px 界面、老偏好、两档存档与旧应用的版本错误提示通过。历史预设负对照改用未分配后端号，QA stage 补齐 QtQuick 测试依赖后重跑，控件 7 项和全量 238 项通过。命令、诊断和截图见 [验收](<E:/项目/Veyra/reports/codex-half-rate-variants-20261121/RESULTS.md>)。临时文件和日志位于 E 盘同任务目录。实际采集卡和实体主机待测。本地测试分支。


### 2026-11-22 快速转镜的准星保护与暂停日志

在 bf0aacd6 的综合测试版上建立 \`codex/crosshair-recovery-20261122\`。产品提交 0a14a135 将准星匹配从背景位移可信度解耦。固定笔画学习、外观保留、局部背景修复和按时间取较近真实帧的局部兜底在同一补帧流程中完成。异步小计数缓冲记录识别、修复和兜底。961cc45f 排除暂停轮询空等，约 5.16 秒的空等 \`engine-stall\` 从 101 条降为 0 条，播放时注入 60 ms 的实际处理仍记录。

使用 \`scripts/acceptance/build-recording-handoff.py --task codex-crosshair-recovery-20261122 --jobs 2\` 构建 UI、GPU 与效果链测试，复用 \`E:/项目/Veyra/build/codex-github-prs-20261122\`，final 构建记录 build-20261122-131212。测试程序和独立配置在 tests 下同名目录，构建、探针和计时日志在 logs 下同名目录，测试脚本在 tmp 下同名目录。stage 校验 105 个着色器，patched FFmpeg 指纹沿用上一测试版。临时 RGBA 源与早期中间副本已按清单清理，保留播放素材、实录、逐帧统计、对照图和日志。

RTX 5070 的实际 4K 文件逐帧对照中，VFG 中档 2×、VFG 高档 2×、VFG 中档 4× 和 DLSS 2× 的可归因拖影帧分别 39、37、86、60 张降至 0。主方案 VFG 中档 2× 在 258 张有效生成帧中核验两张输入均抠除 247 张。准星移除后约 233 ms 停止修复，0.5 秒后的 74 张生成帧中心裁图一致。八组 HUD 回归通过，平滑夹具两种后端各 119 张生成帧均保留 84 个本体像素。效果链 489 条通过。

e68c597e 缩减稠密光流搜索的粗排采样，保留完整颜色验证。同片段 DLSS 2× 额外 GPU 开销 P95 从 0.739 ms 降至 0.646 ms，仍有 11/252 张超过 0.7 ms。VFG 输入、输出和诊断表的逐文件 SHA-256 对照一致，中档 2× 额外开销 P95 为 0.537 ms。实际程序录制 10 段，加优化后复测 3 段，全部核对为 3840×2160，包含 VFG 中档 2× 与 NR 同时运行。第一次录制脚本仅添加 NR 层，补上显式启用后才计入结果。暂停脚本复核时区分收到暂停请求前正在处理的那一帧和后续轮询。

[T911Ultra 实卡边界、录制、计时与验收](<E:/项目/Veyra/reports/codex-crosshair-recovery-20261122/RESULTS.md>)
### 2026-11-22 GitHub Issue 跟进

从整合版 `bf0aacd6` 建立 `codex/github-issue-followup-20261122`。处理新虚拟摄像机授权重入、采集补帧准入的相位反馈、采集驱动时钟漂移与自动重连、静止画面去重节奏、MJPEG 残留色彩设置、全屏提交 FPS、NR 窄面板、PS5 触摸板与会话诊断、DLSS 不可用提示以及 DRED 的按进程开关。WAVLINK 现场日志是原生直连，重连按回调频率、时间戳和丢帧共同判断。

`scripts/acceptance/build-recording-handoff.py --task codex-github-issue-followup-20261122 --jobs 2` 构建 16 个目标。已有 ASCII Qt Junction 指向 E 盘物理依赖以避开 MSVC 链接乱码。107 个 shader 与构建校验一致，翻译缺失与占位异常均为 0。补帧预算的 1,800 对夹具与 1440p29.97 DLSS 2X 回放拒绝均为 0。回放提交约 59.9 FPS，1% Low 58.50 FPS。静止 1440p30 开 VFG 2X 后提交约 60 FPS，1% Low 58.98。全屏帧率首版绘制在本机快速失败，改用单个 GPU 绘制后四角像素对照通过。

构建、日志、私有测试程序及临时文件分属 E 盘同名任务目录。逐条处理、复现命令、数据与现场边界见 [验收记录](<E:/项目/Veyra/reports/codex-github-issue-followup-20261122/RESULTS.md>)。

断流夹具中，尾帧已呈现，结束状态却一度读到上一份 50 ms 缓存。结束后改用排空时发布的快照，实时统计缓存继续用于播放中。

## 2026-11-22 · Magpie 优化移植

在 `codex/magpie-perf-20261122` 汇入 `bd8d8a5e`、`3bb19a5d` 和共同基线 `bf0aacd6`。三项优化依据 Magpie 作者提供的私有 `veyra-optimizations.patch`，按现有光流、VFG 准心处理和 F10 统计路径适配。保留 `excludeIdle()`。运行使用已有测试依赖和本地构建产物。

- 构建用 `scripts/acceptance/build-recording-handoff.py --jobs 2 --timeout 870`，编译 QML 应用和 VFG、LiveTiming、SrQuality、LivePresentation、Yuy2Color、GpuTiming 测试。首次增补单测的变量重名修复后通过。目录为 `E:/项目/Veyra/{build,tests,logs,tmp}/codex-magpie-perf-20261122`，stage 核对 107 张着色器、零差异。
- RTX 5070 实测 NVOF、FidelityFX 全分辨率和半分辨率、双重 FSR 第一遍、4K RGB 夹具加 NR 并将 NVOF 限制到 1080p。移动画面 64 次、HDR 双重 FSR 6 次评估，零次派发拒绝。初版夹具手动关掉计划中的 NR，导致计划校验失败，保持生产计划后通过。移动纹理按位移对齐后的像素 MAE 为零运动 1.758、NVOF 0.281，保留实际输出 PNG。
- VFG 异步路径 SDR 和 HDR 两种纹理共 2521 项检查通过，包含跳过帧对、切镜和恢复插值。节拍单测 522 项、HDR 全屏统计图层和 GPU 时间戳测试通过。320 FPS 十秒样本的统计快照 P95 为完整计算 3.7 μs、跳过分位计算 0.1 μs。

### 逐帧记录器与补测

- 记录器依据 Magpie 作者私有 `veyra-frame-trace.patch` 适配，使用当前调度、暂停排除和 XeSS 周期。新建文件与最终改名均防覆盖。分析器和测试保留 GPL-3.0-only，HTML 模板内嵌于 Python，用户包审核拒绝分析器源文件和可执行文件。
- 同一私有 App 的 1440p30 播放 A/B，录制开关两档均为 29.97 次送显每秒。记录模式取得 16813 条事件，记录器丢失 0。与闭环日志对拍为 701 个输入、692 次送显、退出时 9 个未送显任务取消、稳态预览丢弃 0。生成 HTML 报告。半速重放对拍 631 个取样舍弃、1259 次送显和退出时取消 4 个帧。XeSS 确认实际生成，记录到 371 个 Sleep、370 个 Bind、370 个 Present 周期。
- 构建使用同一 build 脚本和两路并发，耗时 275 秒，含 QML App、Native recorder、Logger、LivePresentation 和 PresentPacing 目标。原生记录器 10 例、Python 分析器 4 例及 Logger 回归均通过，覆盖计时落盘、提前退出、空文件、两种输出文件冲突、溢出和排除暂停。用户包审核的三个分析器拒绝用例通过。
- T900 实卡使用设备提供的 4K60 MJPEG。实际应用送显约 60 FPS，NR 与 FSR 均运行，NVOF 从 1920×1080 转回 3840×2160。462 次 FSR 评估，0 次派发失败和采集丢帧。RGB 夹具也通过 4K 至 1080p 光流的几何验证。实卡 4K60 NV12 尚未验证。
- WGC 320 Hz 跟随默认 NR 实测约 125.8 个原始帧、12.5 个生成帧每秒。在本次 HDR 测试场景每秒均有生成帧，数量波动 5 至 29。50% NR 内部尺寸时生成约 95.5 帧每秒。WGC 本轮保持既有节拍策略。冷启动从 WGC 打开到首轮送显，DLSS SR 24.34 秒、RTX Video SR 15.67 秒、Video Effects SR 14.71 秒，模型加载期的原画预览仍待实现。
- 确认可用管理员权限启动 PresentMon。2.6.0 和 2.5.1 分别只输出 6 条和 2 条记录，无法验收稳定的屏幕显示间隔。完整命令、日志及产物路径见 `E:/项目/Veyra/reports/codex-magpie-perf-20261122/RESULTS.md`。

## 2026-11-25　HUD 全效果保护、实时译文样式与启动音乐

从中心准星修复版 `7316a468` 创建本地分支 `codex/hud-captions-20261125`。源码工作树为 `E:/项目/Veyra/worktrees/hud-captions-20261125`。

- 把 HUD 设置收进一个默认折叠组。列表模式在补帧页独立显示，节点模式放在始终存在的输出节点。新增“剔除所有效果”，原有保护范围仍为默认。用户单独开启新范围时，若没有选中任何识别方式，一并开启静态文字识别。已选的中心准星、手绘 HUD 和动态识别保持各自选择。全效果模式复用源帧保留和末端 GPU 合成，在未经增强的原画上识别、在输出尺寸按遮罩还原。生成帧中的动态 HUD 按子帧位置从相邻原画中选择。未命中像素保留增强。
- 首次以真实 NGX NR 加曝光跑静态笔画，原来基于增强结果的识别在第 61 帧出现约 11.26/255 的偏差。改为原画识别后，同一用例的采样误差为 0。中心准星和固定边框内变化的状态条也在关闭补帧时对照原画，另以 VFG 3× 验证生成帧。手绘矩形、椭圆的旧范围继续通过对照。RTX 5070 的 13 个 D3D12 图形用例均通过，调试层错误数为 0。HDR 静态文字采样误差为 0；640×360 到 1280×720 的 SR + NR 用例，保护区采样与原画双线性放大的最大窗口平均误差为 0.25/255，区外为 0。素材为合成图形，未做当事人游戏内或 XeSS 送显端到端验收。
- 实时翻译的“字幕样式”支持视频可见区域内的横纵百分比位置，原文、译文和临时字幕作为一个组布局。色块、RGB 和实时预览取代原生选色窗口。原生字幕窗口像素测试覆盖双语顺序、两个对角和裁切边界。默认启动音乐关闭，用户明确设置为开启时保留。
- 移除会话自动选择倍率的定时器、参数和控件，手动倍率与已保存的预设继续可读。v25 导入测试实际将旧自动倍率标志置 1 并检验其余字段完整保留。按帧自适应倍率保持独立。严格节奏在文件音频时钟调度里有单独作用，默认关闭，界面仅在文件来源显示。
- 构建使用 `python -X utf8 E:/项目/Veyra/tmp/hud-captions-20261125/build-local.py <源码工作树> veyra_realtime_preview_tests veyra_subtitle_overlay_tests veyra_repair_fg_tests veyra_preset_library_tests veyra_qml_ui veyra_qml_quick_tests veyra_ui_i18n_tests`，编译输出在 `E:/项目/Veyra/build/codex-hud-captions-20261125`。
- 同一目录下的 `stage.py --final` 准备隔离的 NVIDIA 本地测试版，`verify.py cpu`、`verify.py gpu` 、`exercise_ui.py` 和 `restart-ui.py` 检查预设、文件调度、字幕栅格、Qt Quick 控件、像素与真实播放器偏好。Qt Quick 共 257 项通过。启动程序实测 RGB (31,151,250) 写为 `#1f97fa`，字幕位置 (72%,18%) 保存，音乐默认静音、可手动开启。重启后实测 HUD 范围、字幕位置、颜色与静音设置全部保留。另运行 `python -B -X utf8 scripts/i18n/extract.py --check` 检查九种翻译。日志目录为 `E:/项目/Veyra/logs/codex-hud-captions-20261125`，试用目录为 `E:/项目/Veyra/tests/codex-hud-captions-20261125`。
- 最终构建用时 150.7 秒。私有测试 EXE 的 SHA-256 为 `4A4A32AAE4706269968D13A59C066AA0BBAD19BEC6A15D41C301C0C4F8004801`，与构建目录一致。真实应用控件验证结束后，已核对试用目录中 Main.qml 与源码哈希一致。

## 2026-11-25 PS5 键鼠映射与游戏字幕防拖影联测

本地分支 `codex/ps5-input-subtitle-20261125` 从 `af3c59ac` 带入前轮准星与 HUD/译文改动。新增 PushFPS 4.5.3 的游戏字幕识别、补帧前修复与生成帧恢复（`8665f77e`），以及 PS5 微秒鼠标采样、250 Hz 发送目标、动作映射（`d315dd89`）、多档案、界面与输入锁定（`4dc25b55`）。来源及改动记录于 THIRD_PARTY_NOTICES。

构建调用 `python -B -X utf8 E:/项目/Veyra/tmp/codex-ps5-input-subtitle-20261125/build-local.py <工作树> veyra_qml_ui veyra_repair_fg_tests veyra_qml_quick_tests veyra_remoteplay_boundary_tests veyra_moonlight_protocol_tests veyra_ui_i18n_tests`。同一目录的 `stage.py --final` 准备 NVIDIA 手测版；`verify-new.py input quick gpu`、`verify-new.py providers`、`verify-new.py anr-local`、`response.cmd`、`native.py`、`native-cancel.py`、`fullscreen.py cinema|fullscreen`、`persist.py`、`paint.py` 和仓库的 `scripts/i18n/extract.py --check` 执行验收。修正了仅补帧的贴字误差及原生鼠标点击取消改键被吃掉的问题。ANR 首次独立配置缺少可选组件，校验本地已有 19 个文件后重测通过。

构建目录 `E:/项目/Veyra/build/codex-ps5-input-subtitle-20261125`。11 个 D3D12 用例调试层错误为 0，输入边界、135 个 Moonlight 协议检查和 262 个 Qt Quick 检查通过。A/B 为 288 行。中文布局的真实窗口检查了按键与滚轮、光标释放、影院和全屏；真实 PS5 游戏、物理端到端延迟和当事人游戏中的字幕效果待用户手测。播放器已使用独立配置启动并打开键鼠面板。[完整验收、截图、日志和 A/B 表](<E:/项目/Veyra/reports/codex-ps5-input-subtitle-20261125/RESULTS.md>)。

## 2026-11-25 PS5 双布局和鼠标慢移

在 `codex/ps5-input-subtitle-20261125` 的上一版 `b63368db` 后检查手测日志及「继续排查 Claude 线索」的 XY-CtoPS5 调研。行为参考是独立步行／驾驶布局以及精细瞄准与满杆速度分开调节，实现在 Veyra 内完成。步行键位按原档案加载。驾驶默认 W→R2、S→R1，A/D 保持左杆方向并在 80 ms 内渐推满。F6 默认切换且可重绑。切换清除旧动作、积压滚轮和旧鼠标位移，按住的键要松开再触发。各档案持久化两套独立键位。

26 段旧手测的 Windows Raw Input 最大排队记录为 16 ms ×22、31 ms ×3、0 ms ×1，陈旧报告丢弃为零。PS5 鼠标采集移到单独的消息线程。慢移根据非零报告的间隔延长保持期，普通速度仍快速回中。鼠标硬件 DPI 用于归一化，灵敏度单独调整，新增 800 DPI 参考下的满杆速度。336 行回放覆盖 125/500/1000/4000 Hz 和 800/1600/3200 DPI。125 Hz、35 counts/s 的 240 个稳态采样中，归零 12 次变为 0 次。1000 Hz、1000 counts/s 的默认输出从 31.0% 提高到 46.3%，回放末尾归零均为 6 ms。这里的时间由模拟输出读数得到，未测 PS5 实机屏幕端到端延迟。

`tmp/ps5-drive-aim-20261125/build-local.py` 在现有构建目录 `build/codex-ps5-input-subtitle-20261125` 增量构建，日志为 `logs/codex-ps5-input-subtitle-20261125/build-20261125-094539`。`compare.cmd`、`verify.py input quick`、`stage.py --final` 和 `scripts/i18n/extract.py --check` 分别复算回放、运行回归、生成独立本地测试版及核对翻译。远程游玩边界、135 项 Moonlight 协议和 263 项 Qt Quick 检查通过，九种目标语言缺译与占位符错误均为零。测试版沿用用户上次手调配置的本地副本，路径 `tests/ps5-drive-aim-20261125`。真实窗口探针收到鼠标报告，并观察到步行 W、切换时归零、驾驶 W/R2、S/R1 和 D 渐推。重复探针期间前台被切换，完整的真实窗口流程以手测为准。本轮采用手动切换，真机驾驶手感和实际画面延迟仍未验。测试窗口已打开并停在映射面板。

## 2026-11-25 PS5 驾驶刹车与点选录键

用户确认驾驶的刹车／倒车为 L2。驾驶默认 W→R2、S→L2，L2 随 S 释放，并且不触发默认的开镜倍率。读取前版档案时，匹配旧 W/R2、S/R1 且 L2 仍和步行键位相同的驾驶配置才迁移到 L2。其它已保存的驾驶改键继续读回。

手柄图和列表点中按键时立即录入，同一次点击保留粉色高亮，点另一按键改录该按键。原生鼠标事件允许这些界面控件正常接收左键，其他可录制位置仍支持绑定鼠标左键。已去掉第二次点击「改键」，保留取消与清除。

`tmp/ps5-brake-rebind-20261125/build-local.py` 使用原构建目录增量编译，构建日志在 `logs/codex-ps5-input-subtitle-20261125/build-20261125-101239`。输入边界覆盖 S 按住和松开、步行 L2 的切换设定，以及换档时释放输入。实际播放器读入上一版布局，确认 L2 为 S、R1 恢复 R、用户的自定义驾驶叉键 K 保留。Windows 原生点击探针因前台归其它窗口而没有发送点击。界面回归单独验证手柄图、键位列表和取消。九种翻译缺失和占位符错误为 0。运行目录为 `tests/ps5-brake-rebind-20261125`，日志目录为 `logs/ps5-brake-rebind-20261125`。修正版已用独立档案对着映射页启动。

## 2026-11-25 PS5 镜头响应与 GTA V 键位

用户反馈鼠标先动、画面镜头后动。复查 `E:/项目/Veyra/logs/ps5-drive-aim-20261125/manual-player.log`，该轮走采集卡画面加 PS5 仅控制，协商约 60 FPS。仅选采集回调帧率至少 58 的日志窗口。revision 2 保留输入帧率且关闭补帧，11 个窗口的回调到 Present 返回的 P95 中位数为 6.04 ms。revision 4 保留原始帧率并开启补帧，10 个窗口为 17.13 ms。revision 10 启用 60→30 兼容和补帧，256 个窗口为 24.26 ms，其中调度等待 P95 的中位数为 19.23 ms。日志范围从软件收到采集帧起算，未包含主机输入处理、HDMI/采集卡内部、显示器扫描和最终像素发光。

键鼠面板添加「跟手优先」。它保留图及内容帧率选项，给 PS5 串流启用以观测 GPU 就绪为基准的补帧相位。在自动显示同步的采集与 PS5 串流中，最初单独把原帧提前最多 4 ms 的尝试使 1% 低帧落到 47.8。最终改为根据 GPU 就绪分位数提前整组，保持组内间隔。已经拒绝或过期的组可立即送出增强原帧。显示端补帧提供器、固定垂直同步和自定义输出限速沿用既有呈现。GTA V 独立档案复用既有用户鼠标参数，按 Rockstar PC/PlayStation 控制文档映射常用步行和车辆键。F 上下车，F6 独立切换布局，ESC 送游戏菜单，F1 解锁软件。驾驶为 W/R2、S/L2、A/D 和空格/R1。已存在的用户档案保留，首次添加 GTA V 后可以继续改键。参考 [Rockstar PC 操作说明](https://www.rockstargames.com/newswire/article/51974aa3a724o2/rockstar-game-tips-tailoring-your-settings-and-controls-in) 和 [PS5 镜头切换说明](https://support.rockstargames.com/articles/4SLMPiZCrVUVcuL71dBD29/changing-camera-perspective-to-1st-person-in-gtav)。

构建使用 `tmp/ps5-gta-response-20261125/build-local.py`，主程序、实时呈现探针及调度测试的最终构建日志为 `logs/codex-ps5-input-subtitle-20261125/build-20261125-103447`。`fg-ab.py` 以 RTX 5070、1080p60 合成源模拟采集卡，用相同 NR、VFG 2×、60→30 和自动显示同步比较。取稳定后同长 8 秒窗口，两组各 240 张增强原帧，实际送出 240／239 张生成帧。输入帧抵达后到 Present 返回的增强原帧 P95 从 29.334 降至 26.543 ms，生成帧从 12.860 降至 10.310 ms，送帧间隔 P95 为 17.270／17.286 ms，输出 1% 低帧为 56.61／55.94。原始数据在 `reports/ps5-gta-response-20261125/fg-ab.csv`，两次逐帧日志分别在同任务 logs 的 normal 与 responsive。测试值未包含真实鼠标到屏幕的完整链路。

`verify.py input quick`、现有实时调度与时钟单元测试以及九语言提取通过。Qt Quick 265 项通过，输入回归核对 GTA V 两套布局和 135 项 Moonlight 检查。测试版在 `tests/ps5-gta-response-20261125`，使用独立档案。完整 PS5 串流与采集实卡手感待用户验证。

## 2026-11-25 撤回 PS5 跟手优先实验

用户选择稳定性。移除实验开关、偏好读取、提前相位、过期组提前呈现和对应的实验测试分支。送显引擎、桥接和调度回归源码与加入实验之前的 `3810018c` 逐文件一致。GTA V 档案、步行／驾驶切换、L2 刹车／倒车与点击开始改键包含在稳定测试版中。前一节的 A/B 结果仅供追溯。

通过过去的 GTA V 测试档案复制配置到独立的 `E:/项目/Veyra/tests/ps5-gta-stable-20261125/manual-profile`，去除实验偏好。原档案及正在运行的测试进程由用户继续掌控。稳定版沿用原应用的画面处理设置。

`tmp/ps5-gta-stable-20261125/build-local.py` 构建通过，日志在 `logs/codex-ps5-input-subtitle-20261125/build-20261125-104151`。同目录下 `stage.py --final`、`verify.py input quick`、`fg-smoke.py`、实时呈现和时钟单元测试及 `scripts/i18n/extract.py --check` 均已核对。Qt Quick 265 项通过。10 秒 NR + VFG 2× + 60→30 回放送出 301 张增强原帧及 300 张生成帧，送显时限过期记录为 0。日志位于 `logs/ps5-gta-stable-20261125`。稳定版已打开映射面板，前版生成的启动器已指向稳定版。

### 2026-11-25 采集驱动阻塞时停止播放和退出

从本地 main `bc59d457` 建立 `codex/capture-reconnect-isolation-20261125`。现场 Elgato 4K Pro 的 P010 无新帧后，原版在播放线程同步调用 DirectShow Stop、重建采集图和写入 HDR 硬件色调映射属性。转储确认设备控制请求等待时间很长。此轮修复等待期间的应用响应，首次断帧的触发条件需实卡核对。

- 采集图的配置、启动、重连、释放和需要停图的音频恢复在同一个 COM 工作线程上执行。播放线程保留原有帧邮箱和 GPU 身份，在操作完成后再读取采集状态。重连继续沿用原设备和格式、退避预算、第一帧确认以及历史重置。
- 停止时终止当前播放会话，作废未执行操作和迟到结果。工作线程继续持有采集图、设备租约和解码所用的 D3D12 引用，驱动返回后在原线程收尾。旧会话仍在释放时，新采集轮次会给出稍后重试提示。本地文件可继续播放。经典 DirectShow 枚举的异步结果也可在界面析构时放弃。
- 保留采集线程专用的等待提示和挂起诊断。模拟永久等待时，最终版的 Stop 到引擎空闲为 61 ms，同一进程随后成功播放本地文件。直接关闭运行中的采集恢复也以退出码 0 结束。播放切换用例中 FFmpeg 打印过一次 D3D12 输入像素格式警告，随后确认文件呈现和正常退出。

构建使用 `python -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-capture-reconnect-isolation-20261125 --root E:/项目/Veyra/worktrees/capture-reconnect-isolation-20261125 --build-dir E:/项目/Veyra/build/codex-capture-reconnect-isolation-20261125/app --label 2.2.1-capture-reconnect-test --jobs 2 veyra_qml_ui veyra_live_presentation_tests veyra_scheduling_chain_tests veyra_capture_startup_tests veyra_capture_capability_tests`。首次配置时 pkg-config 把物理路径中的中文转成了损坏的路径。使用指向同一依赖实体的现有 ASCII 兼容入口和任务内独立缓存后，通过完整构建和量产入口增量构建。最终构建目录为 `logs/codex-capture-reconnect-isolation-20261125/build-20261125-191451`。

采集启动和格式能力测试分别通过 31 项和 25 项。无首帧时的五次退避与释放设备后的末次尝试均经过真实引擎回放夹具验证。调度回归首次漏传夹具参数退出 2，补齐无音轨素材、输出目录和 playback 模式后通过播放、暂停、定位、恢复与停止。独立启动入口验证可用，测试运行目录从已核验的 NVIDIA 2.2.1 发行包取得运行组件，108 个着色器与本次构建逐文件核对。九语词库 3326 条，缺失和占位符错误均为 0。

本地入口在 `E:/项目/Veyra/tests/codex-capture-reconnect-isolation-20261125/Veyra-capture-reconnect-test.cmd`。原始构建和测试日志在同名 `logs`，过程回执和二进制指纹在同名 `reports/FINAL.json`。无限等待由测试注入，未连接 Elgato 4K Pro 实卡。物理设备何时释放仍取决于 Windows 驱动，整机硬锁和实际 4K60 P010 长跑需现场验证。

## 2026-11-26 Veyra 2.2.2 本地测试版 PS5 双键位

从 2.2.1 稳定测试版的「默认」档案提取步行、驾驶、切换键与鼠标参数，作为唯一内置档案。两套布局新增 V→L3 + R3；F6 切换布局，F1 解锁，驾驶 W→R2、S→L2。旧版生成的 GTA V 档案退出，升级读取时仍保留用户另存档案。本机 2.2.2 启动器使用独立配置，其中只保留用户指定的「默认」。源测试档案未改动。

双键位写入现有 v1 档案的新字段。两个键独立计入按住状态，同布局同快捷键移动到新位置。按键列表改为原始按键及两个映射列，点击单元格立即录键。新建档案使用共用的 DialogTextField。保留上一版已经回退的画面调度。

用 `E:/项目/Veyra/tmp/ps5-keymap-222-20261126/build-local.py` 编译 2.2.2，日志 `E:/项目/Veyra/logs/codex-ps5-keymap-222-20261126/build-20261126-002013`。输入回归初次仍用旧解锁默认值重置测试对象，修正测试并新增组合键队列的按下与释放验收后重新通过，最终日志 `E:/项目/Veyra/logs/ps5-keymap-222-20261126/boundary-final.log`。Qt Quick 266 项及 Moonlight 135 项通过，九语缺译和占位符错误为 0。实际程序私有档案核对全套内置键位和参数、旧档案迁移及两个映射列重开。测试阶段没有连接实体 PS5。

`package.py` 复用 2.2.1 审计通过的 NVIDIA 运行组件，替换 2.2.2 程序、词库、QML 和着色器，校验 ZIP 内 1774 个清单文件。通过 `accept.py cold` 从 ZIP 重新解压并打开映射面板。包和本机启动器在 `E:/项目/Veyra/test-packages/2.2.2-test-20261126`，测试日志及打包清单验收在 `E:/项目/Veyra/logs/ps5-keymap-222-20261126`。

## 2026-11-26 用户态更新后台下载

`codex/github-update-20261126` 从 `5d6f900d` 提取 PR #370 的性能改进。归档请求、写盘、SHA-256 与校验后的清单提交由同一后台线程负责。归档重定向继续使用原有 HTTPS 允许名单和三跳上限，每跳重新设置 512 KiB 接收缓冲。进度在镜像回退时维持单调，取消或退出会丢弃未准备的归档。现有签名检查与独立更新程序继续负责复验、解压、探测和激活。

`E:/项目/Veyra/tmp/github-update-20261126/bench/build.py` 以 `-j1` 编译实际 Qt 更新逻辑和现有更新程序，`serve.py` 运行私有签名夹具。12 路回归通过，覆盖签名和 SHA-256 拒绝、截断、镜像回退、取消、重复启动、退出、三跳限制及准备后显式激活。实际 `UpdateWorker` 的夹具保留上一版本和独立预设。公网、完整播放器的重启窗口及管理员安装未参与。 [回归与性能数据](<E:/项目/Veyra/reports/codex-github-review-20261126/UPDATE-FOLLOWUP.md>)

`compare.ps1` 对照同机回环的 74.1 MB 和 296.4 MB 归档，直连和 302 分别各跑两轮。296.4 MB 经 302 时界面最大事件间隔从 840–1108 ms 降至 21–24 ms，峰值工作集从 264–315 MiB 降至约 21 MiB。下载至进入安装从约 1.35–1.39 秒到 1.55–1.61 秒。直连两档内存差均小于 0.4 MiB。 [原始对照日志](<E:/项目/Veyra/logs/github-update-20261126/final-ab-performance.log>)

对比后保留 512 KiB，归档校验采用 Veyra 已有 OpenSSL Crypto 的 EVP SHA-256。签名清单与安装子进程的独立复验沿用原实现。`compare-tuning.ps1 -Copies 4` 在同机 296.4 MB 回环测得，1 MiB 和 2 MiB 缓冲的 302 下载约 1.39–1.45 秒，工作集升到约 22 或 24 MiB。512 KiB 加 EVP 时，经 302 从基线的 1.382–1.403 秒降至 0.408–0.430 秒，界面最大间隔从 890–1081 ms 降至约 24 ms，工作集约 21 MiB。直连从 1.423–1.517 秒降至 0.442–0.454 秒。模拟 100 Mbps 的直连及 302 在 74.1 MB 下约 5.94–5.96 秒，两版本 P95 均约 4.6 ms。 [缓冲和 SHA-256 对照](<E:/项目/Veyra/logs/github-update-20261126/tuning-buffer.log>) · [100 Mbps 原始日志](<E:/项目/Veyra/logs/github-update-20261126/tuning-limited.log>)

最终源码独立编译，12 路下载、失败与实际更新器用例重跑全过。以 `compare-tuning.ps1 -Limited -OpenSsl -RedirectOnly -Copies 1 -PairCount 2` 复查同一 100 Mbps 302，流式下载期间最大心跳间隔从 5.45–5.95 ms 到 5.21–5.66 ms，进入安装的交接间隔从 32.15–33.83 ms 到 22.40–22.44 ms，首次的单次 57 ms 峰值未复现。 [最终功能回归](<E:/项目/Veyra/logs/github-update-20261126/evp-archive-regressions.log>) · [交接相位对照](<E:/项目/Veyra/logs/github-update-20261126/tuning-limited-recheck.log>)

## 2026-11-27 GitHub 审查续办、分项验收和积压关闭

从本地 main `e9a60ec3` 开始，复查 11 月 26 日的 47 个 PR、当天新增修复和 173 条当时仍开放的 Issue。复用 `build/codex-github-fixes-20261126` 与同任务单套应用。`3ed0d003` 纳入 PS5 唤醒、Xbox 控制器、加密的网络历史、虚拟摄像机和 WASAPI 增量，`05c47411` 纳入 CFR、自启、PS5 触觉和 Xbox D3D11VA。`3f710380` 集成 #343 的 FSR 版本和 RCAS、#253 的 RIFE 中点预算、#356 的本机授权录制、#275 的 PS5 启动音画、#262 的 LAN 登录 PIN、#331 的 Unicode 着色器和部分预设，以及普通视频截图。 [验证报告](<E:/项目/Veyra/reports/codex-github-completion-20261127/RESULTS.md>) · [关闭依据](<E:/项目/Veyra/reports/codex-github-completion-20261127/CLOSED.md>) · [保留的范围](<E:/项目/Veyra/reports/codex-github-completion-20261127/OPEN-PR-REVIEW.md>)

Windows Release 使用 `build-local.py` 和 `-j2`，授权与性能测试使用独立配置。节点预设初次适配误用了主线已删除的字段，修正为保全现有 VFG 后端、档位及倍数。更新 PS5 会话指针后同步修复产品边界测试的旧字段名。最终 `build-20261127-014724` 的 11 个目标通过，3,568 条文案九语无缺失。 [构建日志](<E:/项目/Veyra/logs/codex-github-fixes-20261126/build-20261127-014724/compile.log>) · [预设、回环与 UI 回归](<E:/项目/Veyra/tests/codex-github-completion-20261127/candidate-cpu-20261127-014815/result.json>)

4K60 文件截图四轮的预览跳帧 16 → 0，PNG 后台完成中位 121.4 → 146.0 ms。GTA 1440p29.97 加 VFG 2× 的最终 A–B–B–A 均约 59.67 FPS，候选 1% Low 58.66–58.83 FPS，无超过 50 ms 的送显间隔。CFR 30/60、F9、32 位/64 位虚拟摄像机、D3D11VA、PS5 静音 WASAPI、Whisper/Parakeet 全模型都有原始验收记录。实体采集卡、主机、Arc、管理员安装和缺现场证据的报告保留复测。 [最终实片与 HDR 截图](<E:/项目/Veyra/logs/codex-github-fixes-20261126/final-abba-20261127-014913>)

## 2026-12-01 补帧启用、送显状态与热切换

从 AntiGravity 2.3.0-beta.2 的 `b1ad97c0` 建立 `codex/fg-activation-20261201`。工作树、Windows Release 构建和试验材料分别位于 `E:/项目/Veyra/worktrees/codex-fg-activation-20261201`、`E:/项目/Veyra/build/codex-fg-activation-20261201-win64` 和 `E:/项目/Veyra/tests/codex-fg-activation-20261201`。

RIFE 在图分配前检查 SDR 输出，并按实际选中模型的输入结构计入 64 对齐的张量缓冲。模型元数据无法读取时按七通道布局预留。HDR 输入通过 SDR 预览时允许 RIFE，选择 HDR 预览时在下载和启用入口说明限制。档位提示使用同一设置版本最近提交到 Present 的生成帧计数，预算降档原因仍单独保留。

排空和复用 GPU 槽位时检查本次 fence 目标值。RTX 5070 上用独立队列屏障与已经置位的旧通知验证，旧版的上传等待与整队列排空均提前返回，修复后两项通过。固定 NR 策略只在完整处理计划和各层实际尺寸一致时沿用当前图，Auto 仍按原规则评估。4K30 SDR 回放模拟采集，双 NR、AMD 前景光流和 XeSS 2X 同时开启。首层由原尺寸切到手动 100% 后保持原图，切到 75% 后重建为 2880×1620 加 1920×1080，两轮均持续生成帧并正常退出。现场 RTX 5090 的 4K60 Y210 HDR 采集退出缺异常栈，本次实测覆盖 5070 的 SDR 回放。

使用 `scripts/acceptance/build-recording-handoff.py` 构建，日志位于 `E:/项目/Veyra/logs/codex-fg-activation-20261201`。MSVC 链接器读取含中文的 Qt 和 vcpkg 库路径时出现编码错误，改用已有兼容入口指向 E 盘物理依赖。回放夹具使用产品的 8 MiB 栈，XeSS 夹具补齐同一便携包的 NGX 配置。现场与回放均保留 SDK 提交统计，屏幕实际扫描刷新不在此次测试范围。

720p30 SDR 回放中，下载版 RIFE 2X 与 3X 均完成六秒稳定测量，分别提交 180 与 359 张生成帧，生成帧跳过、过期和预算降级均为 0。VFG 2X 回放在自动调控往返切换后继续出帧。4K 模型预算夹具覆盖下载版和两种旧三输入文件命名共六项。原始记录见 `tests/codex-fg-activation-20261201/{rife-2x-720p,rife-3x-720p,vfg-toggle-720p,xess-native-manual-final}`，fence A/B 日志在 `tmp/codex-fg-activation-20261201/fence-baseline`。

Windows Release 主程序和六个测试目标构建通过，记录在 `logs/codex-fg-activation-20261201/build-20261201-110748`。效果链 627 项、实时调度 595 项、补帧节奏 21 项、DXGI 等待 13 项、GPU 时序与 fence 8 项、RIFE 界面 11 项全部通过。RIFE 界面测试覆盖 HDR 文件、HDR 采集、切回 SDR、直接下载、节点和倍率入口。九语目录校验通过。

## 2026-12-01 实时采集 DXGI 送显等待恢复

在基于 beta.3 `66f51350` 的独立分支 `codex/dxgi-capacity-recovery-20261201` 修复采集卡预览的真实帧容量等待。已就绪的真实帧在容量门等待 250 ms 后，撤下滞留批次，保留在途 GPU 完成跟踪。下一次取得呈现容量后读取最新采集帧并重建时序，恢复批次优先呈现原帧。原生 VSync 交换链仅在 DXGI 两项统计均成功并确认最后一次提交已退休时补一次容量。采集停止、设置切换和原生容量信号继续由现有调用链处理。

`E:/项目/Veyra/tmp/codex-dxgi-capacity-recovery-20261201/build-fixed.cmd` 构建 Qt Release、实时呈现回放、调度与帧同步目标。独立构建启用 MSVC UTF-16 响应文件适配，解决首次链接对中文依赖路径的编码问题。调度、实时节奏、帧同步及 Windows 等待句柄回归通过。 [最终构建](<E:/项目/Veyra/logs/codex-dxgi-capacity-recovery-20261201/build-fresh-frame.log>) · [Qt 启动和退出](<E:/项目/Veyra/tests/codex-dxgi-capacity-recovery-20261201/app-startup/result.json>)

RTX 5070 使用 `run-replay.py --fault` 经正式实时调度和原生 DXGI 呈现对照。在最多遮挡 3.565 秒容量通知的夹具中，逐帧记录的最长真实帧呈现间隔由 3,585.08 ms 降为 296.94 ms。基线中会滞留的 241 号帧被撤下，恢复后的首个提交是 243 号原帧，约 10 ms 后恢复生成帧提交。关闭补帧时，读帧前的同类故障由一次容量恢复重新推进，最长真实帧间隔 286.62 ms。 [故障基线](<E:/项目/Veyra/tests/codex-dxgi-capacity-recovery-20261201/red-withheld-capacity/console.log>) · [修复回归](<E:/项目/Veyra/tests/codex-dxgi-capacity-recovery-20261201/fixed-withheld-capacity/console.log>) · [无补帧回归](<E:/项目/Veyra/tests/codex-dxgi-capacity-recovery-20261201/fixed-vsync-without-fg/console.log>)

无故障的 4K60 HDR VFG 对照中，完整 trace 两组均提交 1,111 张原帧与 1,110 张生成帧，最长真实帧间隔分别为 19.78 与 19.95 ms。XeSS 2× 回放正常结束，SDK 报告 991 张生成帧。报告者的 RTX 5090 实卡环境尚未复测，11:33 日志截断的原因仍未定位。 [VFG 基线](<E:/项目/Veyra/tests/codex-dxgi-capacity-recovery-20261201/normal-vfg-base/console.log>) · [VFG 修复版](<E:/项目/Veyra/tests/codex-dxgi-capacity-recovery-20261201/normal-vfg-fixed/console.log>) · [XeSS 流程日志](<E:/项目/Veyra/tests/codex-dxgi-capacity-recovery-20261201/normal-xess-fixed/engine.log>)

## 2026-12-01 VFG 满档试探退避还原

按用户决定从本地 main `764bcc6e` 另开 `codex/vfg-probe-backoff-20261201`。采集和文件预览恢复 beta.2 的 8/16/32/64 秒退避及 45 秒成本判断。一次满档实测超过预算 2% 停止试探，连续 10 秒处于预算内清除退避。去掉 beta.3 的 30 秒强制重试，由设置、倍率和场景成本变化驱动重新判断。

使用 `E:/项目/Veyra/tmp/codex-vfg-probe-backoff-20261201/build-engine-only.py` 隔离编译引擎并重新链接呈现测试。`test-policy.py` 以实际满档试探代码做固定成本和时间输入对照，原策略不满足断言，还原后断言通过，包括 80 秒内保持停试。 [构建回执](<E:/项目/Veyra/logs/codex-vfg-probe-backoff-20261201/build-result.json>) · [策略验证](<E:/项目/Veyra/tmp/codex-vfg-probe-backoff-20261201/policy-probe/restored.txt>)

`run-vfg.py` 在 RTX 5070 上完成 66 秒 4K30 VFG 高档 3× 回放并正常退出。两次实际满档试探的成本分别为 34.123 和 33.748 ms，预算 33.478 ms，记录的退避为 16 和 64 秒。超过预算 2% 的停试条件由定向策略验证覆盖。本轮交付源码与验证。 [回放结果](<E:/项目/Veyra/tests/codex-vfg-probe-backoff-20261201/vfg-high-3x-4k30/console.log>)
