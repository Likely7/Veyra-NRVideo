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

### 2.3 实体 PS5 PCIe 采集卡冒烟（4K60 P010 SDR + NR 1440p + 原生 CUDA VFG 高 2×）
在私有运行目录 `tests/claude-vfg-smooth-20261206/app` 上实测接入 `UHD Video 1`（3840×2160 @ 60.000 fps P010 SDR），验证基线、新版默认、`GUARD=0`、`PROBE_MS=1.50/1.97/2.30` 及 `fgSmooth=true` 均可稳定运行与退出（`exitCode=0`，`gpuReadyP95Ms=23.4–23.9 ms`，`slotWaits=0`，`presentationSkippedGenerated=0`，`fgSmooth=true` 启动时日志确认 `[vfg] multiplier=3` 与 `[fg-smooth]`）。

## 3. 未实测边界及原因

1. **真实亮屏物理显示器的 G-SYNC 与固定 60/120 Hz 上屏对照**：本轮采集卡实测期间，物理显示器处于待机/关闭遮挡态（`GetForegroundWindow()==0`，每次 `Present()` 返回 `hr=0x087A0001 / DXGI_STATUS_OCCLUDED`，调用 `SetThreadExecutionState(ES_DISPLAY_REQUIRED)` 后仍未亮屏），导致驱动无法激活 G-SYNC（停在 `vrrLevel=3, active=false`），DXGI 帧统计退化为 ~45 Hz 合成态（连未改动的 `app-base` 同样如此）。因此以下实屏项需在**屏幕亮屏且 `Present()` 返回 `hr=0x0`** 后补跑复验（命令见 `reports/claude-vfg-smooth-20261206/HANDOFF.md`）：
   - 亮屏 G-SYNC 下 `CudaSliceGuard` 的 `PROBE_MS=1.50/1.97/2.30` 抢占崖面校准及 Guard 开/关 60–180 s 实屏对照；
   - 亮屏真实固定 60 Hz / 120 Hz 屏（需用户确认切刷新率）下 `app-base` vs `app`（默认 `fgSmooth=false`）端到端上屏延迟（确认 ≤ 基线 +1.0 ms）与拍频防振荡复验，以及 `fgSmooth=true` 真实 PS5 游戏掉帧段实屏对照；
   - 如需驱动层确认 HAGS 队列抢占，需用户点击 UAC 录一段短 DxgKrnl ETW。
2. **其他硬件边界**：未在 AMD/Intel 独显、HDR10 实卡、4× 补帧或 1080p/1440p 采集流上实测 `fgSmooth` 实卡长跑。
