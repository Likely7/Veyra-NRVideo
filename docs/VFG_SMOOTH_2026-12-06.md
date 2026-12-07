# VFG 补帧丝滑（`fgSmooth`）、120 Hz 拍频防振荡与 HAGS CUDA 时间片守卫（2026-12-06）

- **分支**：`claude/vfg-smooth-20261206`（工作树 `E:/项目/Veyra/worktrees/claude-vfg-smooth-20261206`，未合 `main`、未推送、未发版）
- **基线**：`eccba614`（Codex 2026-12-06 未提交状态存档）；前序提交 `ee3e183b`（Claude：固定 120 Hz 拍频 V6 修正 + `CudaSliceGuard` 初版）
- **构建与私有运行目录**：`E:/项目/Veyra/build/claude-vfg-smooth-20261206` · `E:/项目/Veyra/tests/claude-vfg-smooth-20261206/app`（对照组基线 `app-base`）
- **根因定位记录**：[FINDINGS.md](../../reports/claude-vfg-stutter-locate-20261206/FINDINGS.md)

## 1. 本轮改动摘要

### 1.1 「补帧丝滑」（`fgSmooth`，默认关闭，opt-in）
针对主机游戏（如 PS5 30 fps）偶发自身掉帧产生的 50 ms 三槽拉长帧对，在原有 2× 下最多只能拆成 33+17 ms 或 25+25 ms，仍会产生单刷重复/卡顿。开启「补帧丝滑」后：
- **生效边界**：仅采集卡实时流（`cardTiming && (halfRate || dedupActive)`）的 2× `FrameGenerationBackend::Vfg` 生效；默认关闭（`EnhancementSettings::fgSmooth = false`），关闭时执行路径与默认延迟完全零变更；文件播放、静图、导出、3× 及以上、DLSS/XeSS/AMD 专属 `AmdVfg` 均归一为未启用且不触发多余图重建。
- **图分配与热更新**：`effectiveFgGraphMultiplier()` 在实时非静图 2× VFG 且开启 `fgSmooth` 时为图预分配 `desc.fgMultiplier = 3` 输出槽，`VfgBackend` / `VfgAmdDmlBackend` 正常帧对仍只生成 1 张（2×），遇到 50 ms 拉长帧对（`nominalPhaseInterval * 5/4 < liveInterval <= nominalPhaseInterval * 7/4`）时动态升档至 3× 生成 `t = 1/3, 2/3` 两张帧（超过 1.75× 如 66.7 ms 四槽掉帧不强升）。修正 `EnhanceGraph::applySettings()` 使用 `effectiveFgGraphMultiplier` 与 `nextFgSmooth` 判定，避免实时滑块微调把 `desc_.fgMultiplier` 误写回 2 或误触发图重建。
- **相位与防 `#401` 饥饿**：`pairLatency` 维持纯 2× 学习（排除 `smoothPromoted3x` 样本）；在 `pairLatency` 之外叠加 `smoothPhaseOffset = nominalPhaseInterval / 2`（~16.67 ms），并受 `schedulerSafeCap = max(legacyPairDelay + 6 ms, 2 * nominal - clamp(nominal/8, 3 ms, 5 ms))`（30 fps 下 62.5 ms < 66.67 ms）硬限幅，确保容量为 2 的 `LiveGpuScheduler` 不违反 Little's Law。
- **预算准入与降级隔离**：3× 升档对分别校验 `G1`（1/3）与 `G2`（2/3）截止期（含 +10 ms 宽限）、总 GPU 成本及队列积压，不污染 `fgBudget.limited_`、不触发降档退避、不计入 `vfgChosenFgMs` / `deblurOverBudgetFrames` / UI 降档横幅；若 3× 预算不足则单对回落 2×（`Reduced` / 开启自动调控时支持 `MixedForBudget` / `FastForBudget`）。
- **固定刷新锁步兼容**：`DisplayLockedPacing.h` 保持零改动；调用侧（`EngineController.cpp`）对 `smoothPromoted3x` 3 帧批传入实际帧对跨度 `rawPairSpan` 并保持 `lockCadenceBatchCount = 2`，使 2→3→2 切换在 60/120 Hz 固定刷新下零重置、零丢帧。
- **设置、UI 与多语言**：接入 `QmlPlayerBridge::fgSmooth`、`qml-preferences.v1.json` 持久化、`PlayerUiFacade` 回滚与降级恢复；专业模式（`ProPage.qml`）与节点模式（`NodePage.qml`）在 VFG 区域提供「补帧丝滑」开关与代价说明；补齐 10 语词表（4,743 条 0 缺译，同时补齐既有缺失条目并清理 2 条已废弃词条）。

### 1.2 `CudaSliceGuard` 校准与运行修复
- 修复 `VfgBackend.cpp` 中 `sliceWatchDisabled` 未检查 `VEYRA_TEST_CUDA_SLICE_PROBE_MS` 导致 `GUARD=0 + PROBE_MS>0` 时 `runWatcher` 未启动、校准扫频失效的缺陷；将 `launchValue`/`launchHost` 环形数组由 8 扩至 16（匹配 `kOutputs = 14`）；将 `[cuda-slice-guard]` 计数器改为会话级局部变量并仅在原生 CUDA VFG 激活时记录。

## 2. 已实测验证项（RTX 5070，2026-12-06）

### 2.1 编译与离线/单测回归
- 增量构建（`--parallel 2`）：`veyra_qml_ui`、`veyra_live_timing_tests`、`veyra_vfg_settings_tests`、`veyra_effect_chain_tests`、`veyra_ui_i18n_tests`、`veyra_qml_quick_tests`、`veyra_presentation_pacing_tests` 全部 0 错误。
- `ctest -R veyra_live_timing`：**1/1 PASS (0.49 s)**（含 60/120 Hz 拍频仿真、`fgSmooth` 2→3→2 60/120 Hz 仿真、`CudaSliceGuard` 单测，证据 `reports/claude-vfg-smooth-20261206/ctest-live-timing.log`）。
- `veyra_vfg_settings_tests`：**710 checks, 0 failures**。
- `veyra_effect_chain_tests`：**all checks passed**（含 12 项 `fgSmooth` 归一/图倍率/重建契约检查）。
- `veyra_ui_i18n_tests`：**0 failures**；`scripts/i18n/extract.py --check`：**4,743 条，10 语全 0 缺失，0 占位符错误**。
- `veyra_qml_quick_tests`：**385 passed, 0 failed, 2 skipped**。

### 2.2 真实 RTX 5070 GPU + 虚拟固定刷新网格对照（原生 CUDA VFG 高 2×）

| 场景 | 版本 / 开关 | 真实上屏 1% Low (10s p99) | 丢帧 (`dP>dR`) | `dR` 分布 / 重复 | 3× 升档 | `phaseP50 + p2sP50` | 门禁 |
|---|---|---:|---:|---|---|---:|---|
| 4K30 无缝 · 虚拟 60 Hz (45s) | `app-base` (`eccba614`) | 60.00 fps | 0 | `singleRep=2, multiRep=0` | — | 23.03 + 9.68 = 32.71 ms | PASS |
| 4K30 无缝 · 虚拟 60 Hz (45s) | 新版默认 (`fgSmooth=0`) | **60.00 fps** | **0** | `singleRep=2, multiRep=0` | 0 | 22.20 + 8.59 = **30.79 ms** | **PASS** |
| 4K30 无缝 · 虚拟 60 Hz (45s) | 新版 (`fgSmooth=1`) | **60.00 fps** | **0** | `singleRep=1, multiRep=0` | 0 | 39.06 + 3.98 = 43.04 ms | **PASS** |
| 4K30 无缝 + NR1440 · 虚拟 119.995 Hz (28s) | `app-base` (`eccba614`) | 59.998 fps | 0 | `{1:4, 2:1745, 3:5, 4:2}` | — | 30.44 + 5.14 = 35.58 ms | — |
| 4K30 无缝 + NR1440 · 虚拟 119.995 Hz (28s) | 新版默认 (`GUARD=1`) | **59.998 fps** | **0** | **`{2:1753, 3:5}`**（0 次 `dR=1/4`） | 0 | 32.50 + 5.13 = 37.63 ms | — |
| 4K30 无缝 + NR1440 · 虚拟 119.995 Hz (28s) | 新版 (`GUARD=0`) | 39.998 fps | 0 | `{1:13, 2:1729, 3:9, 4:2, 5:1}` | 0 | 34.65 + 4.64 = 39.29 ms | — |
| 无损 4K60 50 ms 掉帧 + NR1440 · 虚拟 60 Hz (32s) | 新版 (`fgSmooth=0`) | 30.00 fps | 0 | `singleRep=33, missed=5` | 0 | 49.38 + 6.22 = 55.60 ms | FAIL |
| 无损 4K60 50 ms 掉帧 + NR1440 · 虚拟 60 Hz (32s) | 新版 (`fgSmooth=1`) | **60.00 fps** | **0** | **`singleRep=4, missed=0`** | **30/30** (`fallback2x=0`) | 62.50 + 5.70 = 68.20 ms (+12.6 ms) | **PASS** |
| 无损 4K60 50 ms 掉帧 + NR1440 · 虚拟 119.995 Hz (32s) | `app-base` (`eccba614`) | 29.999 fps | 0 | `{1:8, 2:1532, 3:41, 4:12}` | — | 47.94 + 3.99 = 51.92 ms | — |
| 无损 4K60 50 ms 掉帧 + NR1440 · 虚拟 119.995 Hz (32s) | 新版 (`fgSmooth=0, GUARD=1`) | 39.998 fps | 0 | `{1:21, 2:1497, 3:69, 4:5}` | 0 | 49.43 + 5.84 = 55.26 ms | — |
| 无损 4K60 50 ms 掉帧 + NR1440 · 虚拟 119.995 Hz (32s) | 新版 (`fgSmooth=1, GUARD=1`) | **59.998 fps** | **0** | **`{1:5, 2:1606, 3:8}`**（0 次 `dR=4`, `missed=0`） | **30/30** (`fallback2x=0`) | 62.50 + 4.39 = 66.89 ms (+11.6 ms) | — |

### 2.3 实体 PS5 PCIe 采集卡 + 真实物理显示器亮屏复测（`hr=0x0, occ=0`）
在主桌面（`WinSta0\Default`）对 MSI MAG 276QRM32（2560×1440）与实体 PS5 4K60 P010 SDR 采集（`UHD Video 1`，NR 1440p + 兼容 60→30 + 原生 CUDA VFG 高 2× + GPU 实时）完成全部 15 组实测，证据目录 `E:/项目/Veyra/reports/claude-vfg-smooth-20261206/lit-monitor/`（汇总 `gsync-summary.json`、`fixed-summary.json`）：

1. **真实物理 60 Hz 门禁（`fixed60-real-gate`，`mode=real-60hz`，45 s）**：**7/7 全过（PASS）** — `source=physical-dxgi`、`measuredRefreshHz=59.998 Hz`、`display_lock_frames=2706`、`trueDrops=0`、`multiRepeats=0`、`singleRepeats=2`、**`scanoutLow1Fps(10s p99)=59.998 fps`**、`lock missed=0`。
2. **真实物理 G-SYNC（144 Hz，全程确认 `vrrLevel=4, requested=true, active=true`）**：
   - **HAGS `CudaSliceGuard` 三点偏移扫频（`GUARD=0` + `PROBE_MS`，各 30 s）**：
     - `1.50 ms`（`holds=1609`）：`displayed=1798, noDistinctObs=0, >30ms=0, max=19.924 ms, Cap→Obs P50=45.772 ms`
     - `1.97 ms`（`holds=1944`）：`displayed=1797, noDistinctObs=1, >30ms=0, max=26.207 ms, Cap→Obs P50=46.074 ms`
     - `2.30 ms`（`holds=2120`）：`displayed=1798, noDistinctObs=0, >30ms=0, max=27.015 ms, Cap→Obs P50=46.265 ms`
     - 结论：`>=1.97 ms` 出现约 7–9 ms 尾部轻度抬升（`19.9 → 26.2–27.0 ms`），但不是每帧必现的 13.5 ms 跳变（与此前 10 分钟 0–3 次罕见竞态一致）。
   - **G-SYNC 四方 60 s 对照**：
     - `app-base`（`eccba614`）：除 `t=10.48 s` 鼠标触发全屏控制栏窗口内的 9 次间隔外其余 0 卡顿；`phaseP50=43.497 ms`，实测 `Cap→Obs P50/P95 = 45.740 / 46.996 ms`。
     - 新版 `GUARD=0`：`displayed=3597, noDistinctObs=0, >30ms=0, max=19.629 ms`；`phaseP50=43.379 ms`，`Cap→Obs P50/P95 = 45.969 / 46.784 ms`。
     - **新版默认（`GUARD=1, fgSmooth=false`）**：**`displayed=3597, noDistinctObs=0, >30ms=0, max=20.001 ms`**，`holds=202`；`phaseP50=43.460 ms`（`−0.037 ms`），**`Cap→Obs P50/P95 = 45.756 / 46.628 ms`（较基线 `+0.016 / −0.368 ms`，零延迟回退）**。
     - 新版 `fgSmooth=true`：除 `t=56.33 s` 鼠标触发控制栏后 3 s 外前 56.3 s **0 卡顿**；`phaseP50=60.404 ms`、`Cap→Obs P50/P95 = 62.906 / 63.773 ms`（与界面说明的约 +16.7 ms 代价吻合）。
3. **真实物理固定 120 Hz（`119.995 Hz`，关 G-SYNC，各 60 s）**：
   - `app-base`：`dR={'2':3589, '3':7}`（0 `dR=1/4`），0 丢帧，10 s 1% Low `59.997 fps`，`observedOnePercentLow=54.681 fps`，`Cap→Shown P50/P95 = 48.895 / 52.645 ms`，`phaseP50=43.361 ms`，`[display-lock] repeat=12, tooLate=2, missed=3`。
   - **新版默认（`fgSmooth=false`）**：**`dR={'2':3590, '3':6}`**（0 `dR=1/4`，0 乒乓振荡），0 丢帧，10 s 1% Low `59.997 fps`，`observedOnePercentLow=55.382 fps`（`+0.70 fps`），**`Cap→Shown P50/P95 = 49.052 / 52.911 ms`（较基线 `+0.157 / +0.266 ms`，远低于 +1.0 ms 上限）**，`phaseP50=43.278 ms`（`−0.083 ms`），**`[display-lock] repeat=6`（减半）、`tooLate=1`**。
   - 新版 `fgSmooth=true`：`dR={'2':3589, '3':6}`，0 丢帧，10 s 1% Low `59.997 fps`，`Cap→Shown P50/P95 = 62.473 / 68.008 ms`，`phaseP50=60.372 ms`，`missed=1`。
4. **真实物理固定 60 Hz（`59.998 Hz`，关 G-SYNC，各 45 s）**：
   - `app-base`：`dR={'1':2695, '2':2}`，0 丢帧，10 s 1% Low `59.998 fps`，`sameFreqGate=PASS`，`Cap→Shown P50/P95 = 52.735 / 59.688 ms`，`phaseP50=43.235 ms`。
   - **新版默认（`fgSmooth=false`）**：`dR={'1':2695, '2':2}`，0 丢帧，10 s 1% Low `59.998 fps`，`sameFreqGate=PASS`，**`Cap→Shown P50/P95 = 53.602 / 60.171 ms`（较基线 `+0.867 / +0.483 ms`，`phaseP50=43.253 ms` 仅差 `+0.018 ms`，满足 `<= 基线 +1.0 ms`）**。
   - 新版 `fgSmooth=true`：`dR={'1':2695, '2':2}`，0 丢帧，10 s 1% Low `59.998 fps`，`sameFreqGate=PASS`，`Cap→Shown P50/P95 = 61.570 / 68.723 ms`，`phaseP50=60.299 ms`，**`[display-lock] behind=0, dropped=0, missed=0`**。

## 3. `fgSmooth` 与「60→30（智能兼容）」去重绑定（2026-12-06 后续迭代）

根据用户真机试用反馈，将「补帧丝滑（`fgSmooth`）」与 `ContentRate::Capture60To30`（「60→30（智能兼容）」/ 兼容自动去重）双向强绑定，避免用户在非兼容去重模式（如关闭去重、`自动` 或 `固定 60→30`）下打开开关却无法触发 50 ms 拉长帧对 3× 升档或误增延迟：

- **UI 桥接与持久化**（`src/ui/bridge/FrameGeneration.cpp`、`src/ui/QmlPlayerBridge.cpp`、`src/ui/bridge/Chain.cpp`）：
  - 打开「补帧丝滑」（`setFgSmooth(true)`）时自动同步切换 `contentRate = ContentRate::Capture60To30 (5)` 并原子提交与持久化；关闭 `fgSmooth` 保持当前去重模式不变。
  - 手动将去重模式切离 `Capture60To30`（含关闭去重、切至固定 60→30 / 自动，以及加载去重非 `Capture60To30` 的预设/场景方案）时，自动关闭 `fgSmooth` 并同步持久化 `fgSmooth=false`。
  - 启动恢复时若持久化状态出现 `fgSmooth=true` 且 `content != Capture60To30`，自动对齐（默认启动预设显式设置了非兼容去重时关闭 `fgSmooth`，否则自动切回 `Capture60To30`）。
- **引擎与图契约**（`EnhancementSettings.h`、`GraphDescription.h`、`EnhanceGraph.cpp`、`EngineController.cpp`）：
  - `activeVideoSettings()`、`effectiveFgGraphMultiplier()`、`describeStages()`、`EnhanceGraph::applySettings()`、`preserveWorkingFg` 及 `fgSmoothSession` 全部要求 `content == ContentRate::Capture60To30`，非兼容去重下归一为未激活且不分配 3× 槽、不增加延迟。
- **界面文案与 10 语词表**（`ProPage.qml`、`NodePage.qml`、`i18n/catalog.json`）：更新「补帧丝滑」提示说明与 10 语翻译（4,743 条 0 缺译）。
- **回归与 GPU 复测**：
  - `ctest -R veyra_live_timing` 1/1 PASS；`veyra_effect_chain_tests` 全过；`veyra_vfg_settings_tests` 711/0；`veyra_ui_i18n_tests` 0 失败；`veyra_record_multipass_pref_tests` 68/0（含真实 `QmlPlayerBridge` 开关联动、预设切换、持久化与启动对齐测试）；`veyra_qml_quick_tests` 385/0/2；`scripts/i18n/extract.py --check` 0 缺译。
  - RTX 5070 32 s 4K60 50 ms 掉帧片段虚拟 60 Hz 复测（`VEYRA_TEST_PACING_FG_SMOOTH=1` 自动绑定 `content=5`，`NR1440=0`）：7/7 **PASS**，`promoted3x=30/30, fallback2x=0`，0 丢帧、0 多连帧、真实上屏 1% Low **60.0 fps**。

## 4. 内置字幕时间轴对齐修复（2026-12-07）

针对用户反馈的“播放视频内置字幕对不齐时间轴”完成全链路排查、实机复现与修复（遗留自早期 `79c1fa26`/`850c90aa`，非本次补帧改动引入）：

- **容器 `start_time` 基准统一**（`src/engine/Subtitles.cpp`、`src/sink/WasapiAudioSink.cpp`、`include/veyra/media/NetworkInput.h`）：
  - `loadDemuxedSubtitleTracks` 对内封多流容器（要求同时具备音/视频主轨且 `input->start_time > 0`）统一减去 `containerStartSec`，覆盖位图 PGS/DVD/DVB（含 PGS `BlockDuration`）、嵌入式 ASS（含 `libass` `events.startMs`）与文本字幕；独立外挂字幕文件（`.sup`/`.idx`/`.mpl` 等无主媒体轨）保持不减，避免首句被错移到 `0 s`。
  - 补齐 `packet->pts == AV_NOPTS_VALUE` 时回退 `packet->dts`、文本/ASS `UINT32_MAX` 时长与零时长 ASS 兜底。
  - 将 `WasapiAudioSink` 与 `seekMediaInput` 对负 `start_time`（AAC/Opus priming、MP4 edit list）的判断统一为 `startTimeUs > 0`，与 `MediaFileSource::framePts()` 一致，消除音画字幕相位差。
- **字幕偏移 `offsetMs` 正负号与自动对齐修复**（`src/ui/bridge/Subtitles.cpp`、`src/engine/Subtitles.cpp`）：
  - `tickSubtitles()` 查询时间修正为 `s.position - double(track.offsetMs) / 1000.0`，与界面“正值 = 字幕推后”及 `alignSubtitleToAudio()` 契约一致。
  - `alignSubtitleToAudio()` 按音频首帧相对容器 `start_time` 的真实 PTS 对齐包络原点，并直接对原始未偏移 cue 相关性求解总偏移，多次点击幂等不漂移。
- **验证**：`veyra_subtitle_text_tests --timeline` 13/13 PASS（`+5 s` 容器内封 SRT/ASS + `libass` 事件 + 外挂/纯字幕轨 10 s 保留 + `+5 s` 容器自动对齐 `offsetMs=980 ms, score=0.991` 幂等）；`veyra_subtitle_overlay_tests`、`veyra_audio_timeline_tests`（含 `--startup-seek`）、`veyra_record_multipass_pref_tests` 68/0、`ctest -R veyra_live_timing` 均通过；`veyra_qml_ui.exe` 实机播放 `+5 s` 偏移内封 SRT/ASS MKV 在 `+0.53 s` / `+4.03 s` 准时弹出字幕（修复前恒定滞后 `+5.0 s`）。

## 5. 游戏字幕防拖影（`SubtitleHold`）弹出/滚动优化（2026-12-07）

针对用户上传的 GTA 6 实机多行堆叠字幕片段（1080p30，开启原生 NVIDIA VFG 高 2× + 字幕防拖影时仍出现字幕从底部闪上来、新旧行 50/50 叠字乱码与次帧下拉重影），排查确认四重叠加根因并完成全链路优化：

- **字幕保护区高度与宽度扩展**（`include/veyra/pipeline/SubtitleHoldRule.h`）：`subtitleZoneFor()` 扩至宽 `70%`、高 `544/2160`（1080p 下 `1344×272+288+764`），完整覆盖 3–4 行堆叠字幕（`y=828..984`）与底部任务提示（`y=1010..1032`），同时避开右下角按键提示。
- **首帧轮廓文本即时检测 + 次帧回溯提升**（`include/veyra/pipeline/SubtitleHold.h`、`src/pipeline/SubtitleHold.cpp`、`shaders/PushOverlay.hlsl`）：
  - Stage 0/1 统计每 `16×16` 块的运动、暗描边高亮笔画（`isCrispOutlined`）、上帧字幕消失（`lostPrevSub`）及新出现笔画（`appearedOutlined`），汇总区域字幕切换标记 `zoneSubTransition`；Stage 3 新增 `inOutlinedTextRow()` 行级首帧接收（仅写当帧掩码、不写入 60 帧持久记忆，避免污染背景），消除 2 帧预热滞后导致的首帧漏罩。
  - 新增 Stage 5（`promotePrev`）：当新出现字幕次帧站稳（`|curr-prev| <= 0.03`）且前一帧被漏罩时，在送入 VFG 前将其回溯补入 `maskBefore` 并刷新 `input_[1-parity]` 的擦除背景，彻底消除 `(B含字, C已擦)` 人造次帧下拉重影。
  - Stage 4 输出两级掩码（`1.0` 笔画核心与闭孔、`0.5` 外圈填充裙边），`PushOverlayFill.hlsl` 阈值同步降至 `0.25`。
- **过渡帧端点清晰切换 + 外圈羽化**（`shaders/PushOverlayCompose.hlsl`）：
  - 通过局部 3×3 线性回归拟合残差（`maxFitErr <= 0.06`）与掩码一致性区分**稳态字幕**与**过渡字幕**（弹出、消失、上顶滚动、换字）。
  - 稳态保留原半透明叠加回归，并对 `0.5` 外圈纯背景裙边羽化回干净生成帧 `G`；过渡态按 `useB = (t > 0.5)` 端点清晰切换（2× 时在 `t=0.5` 保持清晰 `A` 帧字幕、对仅 `B` 帧新增行输出纯 `G` 并在真帧 `B` 干脆弹出；3×/4× 时在 `t > 0.5` 切至清晰 `B`），杜绝 50/50 叠字与半透明残影。
- **实机验证（RTX 5070，原生 NVIDIA VFG 高 2×/3×）**：
  - 用户 GTA 6 片段逐帧实测（残影像素占比 / 与 A 帧 MAE）：`0–5 s` 1→2 行上顶 `48.1% / 45.9 → 0.6% / 2.8`、2→3 行上顶 `67.7% / 60.2 → 0.0% / 0.8`；`13–17 s` 字幕消失 `98.6% / 83.8 → 0.0% / 0.1`、空屏首次弹出 `97.0% / 86.0 → 0.0% / 1.8`（空屏段 0 背景伪影）；`19–24 s` 3 行密集滚动 `75.6% / 72.0 → 0.7% / 2.5`；`23–37 s` 4 行堆叠与任务提示全部清晰无裁切；3× VFG 单帧干脆切换无叠字。
  - 耗时零回退：`13–17 s` 120 源帧管线耗时由 `3782.0 ms` 变为 `3715.7 ms`。
  - 回归全过：D3D12 调试层开启下 `veyra_repair_fg_tests` 4 项（`exclusion-hud-scope-subtitle` off/fgonly/vfg/hdr-vfg）全部 `pass=1, debugErrors=0`；`ctest -R veyra_live_timing` 1/1 PASS。
- **拖动世界 UI / 场景贴纸防撕裂加固（2026-12-07 续修）**：针对用户实录 4K HDR10 片段（`Veyra-2026-12-07-020256.mp4`）中 3D 世界交互提示（`△ 喂德洛丽丝`）及冰箱高对比贴纸随镜头拖入字幕区时撕裂问题，定位到双重原因——① 首帧即时检测未按分辨率缩放且未拒判前帧已有运动的未确认轮廓特征；② 原准星遗留的 `memory=60`/`fresh=24` 扩散记忆与未检验像素静止的水平条 `stand=2` 计数会在停顿再拖动或水平平移时对纯色自重叠笔画单点误罩。修复（`PushOverlay.hlsl`、`PushOverlayFill.hlsl`、`PushOverlayCompose.hlsl`、`SubtitleHold.cpp`）：
  - 掩码升级为四级编码（`1.0` 已确认核心、`0.75` 首帧试探核心、`0.5` 已确认外圈、`0.35` 首帧试探外圈）；Stage 0 新增区域内与边界外延 `3×scale` 块的未确认运动轮廓统计 `prevMovingLoose`，仅对已确认核心（`>0.90`）计入 `lostConfirmedSub` 消除链式误触发。
  - 首帧行级检测按分辨率尺度 `scale = max(1, blocksY/16)` 缩放，无字幕冷启动限定在下半 `60%` 区域且要求 `nearPrevMoving < 20·scale²` + 新出现笔画；Stage 2 对已确认/试探核心保持像素级静止（`≤0.035`）续命、对非静止或相对邻域背景异常变化的笔画置顶 `count=1.0` 阻止误攒 `stand=2`；Stage 3 收紧字幕记忆至 4 帧与 `≤1 px` 跟随，并增加 `7×5` 局部明暗笔画刚性一致拒判；Stage 5 新增对移动试探掩码的回溯撤销（`PushOverlayFill.hlsl` 同步恢复原帧像素）。
  - 复测：原生 4K HDR10 实录还原 30 fps 真帧（145 帧生成帧）相对 `SubtitleHold OFF` 差异 `>200 px` 帧数由 76 降至 10，`△ 喂德洛丽丝` 进入/停顿再拖/高速平移、冰箱贴纸与灰衣变暗提示均无撕裂；GTA 6 全部 5 组字幕切换保持 `0.0%–0.8%` 残影（`f26: 0.8% / 2.9`、`f89: 0.0% / 0.8`、`f51: 0.0% / 0.2`、`f62: 0.0% / 1.9`、`f6: 0.7% / 4.0`）；D3D12 调试层 `veyra_repair_fg_tests` 4 项（含 HDR10 3× VFG，`fgonly` 8/8 子帧误差 `0`）与 `ctest -R veyra_live_timing` 全过。

## 6. 实时 HUD 锁定（`HudLock`）补帧前擦除与半透明/按钮全覆盖修复（2026-12-07）

针对用户 4K HDR10 实录（`e61c4a0ecf9b3743ca405509070e5d6d_raw.mp4`）右下角 HUD（`+ ♥ □`、`交谈 ×`、`拉手 R2`、半透明分割横线、`● 露西娅 L2`）在开启 HUD 锁定与动态 HUD 后仍明显抖动、分割线裂成双影波浪的问题，经逐帧测量定位 4 项根因并完成重构：
1. **补帧前擦除（`HudLockMask.hlsl` + `HudLockInpaint.hlsl` + `EnhanceGraph.cpp`）**：此前 `HudLock` 仅在补帧后覆盖像素，VFG 光流在原图上仍看到完整 HUD 并向外拖出 10–25 px 残影。现将 `HudLock::update()` 移至 FG 采样之前并接入共享 `fgInput` 链（`HudProtect → HudLock → SubtitleHold → FG`），对两级掩码（`1.0` 核心 / `0.5` 外圈裙边）先执行 8 方向最近邻背景擦除再送入补帧；同时移除 `otherPostOverlap` 中的冗余后置调度。
2. **四通道状态与运动见证门控（`HudLockUpdate.hlsl`，`R16G16B16A16_FLOAT`）**：`.x` 采用前 4 帧严格 `0.17` 耐心 + 邻域运动时 `0.30` 加速预热（~7 帧锁定，防背景噪点误锁）；`.y` 改用双帧实时边缘对比度并按 `0.55` 快速衰减，消除平移地图在平坦区域残留 50 帧的陈旧对比度拖尾；`.z` 采用双侧最小对比度有符号半透明条检测（零侧翼回声，已建立条带在石子遮挡时回退 `±7*scale` 并做短缺口桥接）；`.w` 仅在邻域背景真实运动时累积运动见证凭证，确保暂停地图在恢复平移首帧零误擦除。
3. **按钮/粗笔画内部闭合与半透明回归合成（`HudLockMask.hlsl`、`HudLockCompose.hlsl`、`HudLockWeight.hlsli`）**：旧版 `3×3` 邻域使 4K 按钮 `×/R2/L2/●` 内部约 50% 像素权重为 0。新版通过四向射线闭合（`>=3` 侧命中静态边或对边距离 `<=12*scale`）100% 覆盖按钮/圆点/粗笔画，半透明条带锚定至 `±44*scale` 内已确认静态 HUD；`HudLockCompose.hlsl` 保持原地 UAV RMW（无 4K 拷贝），对稳态半透明条带与抗锯齿边缘执行 `lerp(A, B, t) + m · (G - lerp(fA, fB, t))` 回归，让泥土背景在笔直分割线后顺滑流动，外圈按残差羽化回 `G` 消除泥土光晕，HUD 消失或场景开始移动时当帧即时释放。
4. **动态 HUD 回归缺陷顺带修复（`HudLockDynamic.hlsl`）**：`findRail` 改为优先返回真实 `thinRail`、无细轨时再回退 `stepEdge`，并在 `shouldProtectAnchored` 排除已静止边框单元，修复既有 `exclusion-hud-scope-dynamic` 失败与静态横线外沿误触。
5. **四套实机视频与 GPU/单测联合验证（RTX 5070，原生 VFG 高 2×，三开关全开 `--hud-lock --dynamic-hud --subtitle-hold`）**：
   - `e61c4a0ecf9b3743ca405509070e5d6d_raw.mp4`（4K HDR10，249 静态 HUD 帧）：`meanMAE 1.62 (OFF) / 1.00 (旧版) → 0.70`、`jit(>10) 3.36% / 1.58% → 0.41%`（单开 HUD 锁 `0.41%`，HUD+动态 `0.38%`）、半透明分割线 `sepJit(>14) 58.81% / 34.92% → 7.57%`；1:1 4K 目视横线笔直无双影、按钮/文字无形变拖影。
   - `Veyra-2026-12-05-071532.mp4`（4K HDR10 全屏地图，446 生成帧）：地图内区相对 OFF `>200 px = 0`，最坏帧 `138 px`（优于旧版 `160 px`），最坏帧 `f=705` 全图无撕裂。
   - `Veyra-2026-12-07-020256.mp4`（4K HDR10 移动世界 UI，146 生成帧）：字幕区 `>200 px = 10` 持平；全图差异热力图 100% 落在真正静止的右上角现金与左下角小地图边框，`△ 喂德洛丽丝` 与冰箱贴纸 0 撕裂。
   - GTA 6 字幕片段（`0–5 s` / `13–17 s` / `19–24 s`）：三开关全开残影与单开字幕防拖影误差 ≤ `0.3%`（`f26 2.9%`、`f89 0.1%`、`f62 1.4%`、`f6 2.3%`）。
   - GPU / 排除 / 节奏回归：`veyra_hud_lock_gpu_tests`（D3D12 调试层）0 失败 0 错误（`spill=0`，`--perf` 1080p `0.231 ms` / 4K `1.147 ms`）；`veyra_repair_fg_tests` 7 项 HUD/动态/字幕排除测试（含 VFG 与 HDR10）全部 `pass=1, debugErrors=0`；`ctest -R veyra_live_timing` 1/1 PASS。

## 7. 剩余未实测边界

1. **PS5 动态游戏掉帧段实卡长跑**：本轮 15 组实卡录测期间 PS5 输出稳定 30 fps 画面（0 次游戏自身 50 ms 掉帧，故 `fgSmooth=true` 实卡组 `promoted3x=0`）；50 ms 掉帧的 3× 动态升档已在 RTX 5070 真实 GPU 无损 4K60 掉帧片上以虚拟 60/119.995 Hz 实测通过（`promoted3x=30/30, fallback2x=0`，1% Low 30→60 fps）。
2. **驱动内核层 ETW 与其他硬件**：未录管理员 UAC DxgKrnl ETW 队列包，未在 AMD/Intel 独显、HDR10 实卡、3×/4× 补帧实时采集长跑、DLSSG/FSR/RIFE/XeSS 后端或 `veyra_qml_ui.exe` 实机交互回放窗口下实测新版 `HudLock`（本轮实测均在 RTX 5070 原生 VFG 高 2× 导出管线与 D3D12 调试层 GPU/排除集成测试上完成）；此外 HUD 首次弹出仍需约 7 帧（30 fps 下约 230 ms）稳健预热以防止背景噪点误锁。
