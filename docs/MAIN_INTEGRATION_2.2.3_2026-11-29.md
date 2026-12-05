# 2.2.3 并入本地 main（2026-11-29 晚）

用户要求：把 Google（Antigravity）和 Codex 昨天以来做的 NR 及其他修复与 Claude 的修复一起审查、整合并合入 main，留下干净的工作区。整合分支 `claude/integrate-main-20261129`，工作树 `worktrees/claude-223-stabilize-20261129`，构建 `build/claude-223-stabilize-20261129`。未 push、未发版。

## 合入的分支

| 分支 | 头 | 内容 |
|---|---|---|
| `claude/auto-config-20261129` | `87e6f532` | Google 2.2.3 改造 `06cac58c`（`feat/veyra-2.2.3-overhaul`）＋ Claude 稳定化（`claude/223-stabilize-20261129`）＋ 一键适配 / 自动配置 ＋ 2.2.3 性能方案及两轮 Fable 5.2 复审修复 |
| `codex/nr-model-lab-20261129` | `8037f083` | 原生 NR 调节与模型实验室：A 168 轴、B 86 轴，逐层画质微调，NR 前后调色，残差层，NVIDIA 光流网格 4/2/1，配方，图片 / 视频导出 |
| `claude/perf-diagnostics-followup-20261128` | `6ad62171` | 内容早已拣入稳定化分支，这次只合入它的工作记录 |

## 不合入的分支

- 11-26/27 Codex GitHub 跟进分支里的 NVIDIA 1080i 候选修复（`codex/github-interlace-*` 等）：#316 的 1084 行补边让读帧 P95 从 1.063 ms 升到 1.134 ms；1082 行的候选没修好色度。Codex 做 2.2.2 整合时已决定留在分支（`docs/INTEGRATION_2.2.2.md`）。这批分支其余的提交，都已经通过 GitHub 合并进了 main。
- `claude/perf-diagnostics-20261127`：已被 Codex 的 `19e11bcd` 取代。
- Lecram 两线、AverMedia 诊断存档：仍暂停。

## 冲突处理原则

Google 改造带进来的社区 PR #325“NR 叠层”（预设 v30、会话 v25、`.nr-residual-stack` 旁文件），与 Codex 的“残差层”是同一功能的两套实现。Codex 的读取器已逐字段兼容 v30/v25。

**统一用 Codex 的实现。** 格式为 v31/v26、`.nr-lab` 旁文件，仍能读旧格式和旧旁文件。Google 那套数据结构（`NrStackControls`、`nrStackStrengths`、`createStack`、`nrStackBases`）及其滑块界面全部删除。

**Google 和 Claude 的其余改动全部保留：**
- NR 末层直写视频帧（常量 40/41）
- 屏障批处理
- AMD NR 推理复用
- 边缘修补对光流的需求
- AMD 光流半分辨率 / 金字塔的重建判断
- 实时生效的参数：HDR 曲线、DoVi、FSR 锐度、稳定器、残差调控
- 长路径 compact 旁文件（PR #331）
- 显存估算的新增项：视频降噪、RIFE、边缘修补
- NR 界面的口语化文案

逐项处理：

- **降采样＋代理编码融合。** 两边各自新增了一个 `NrDownsampleEncode.hlsl`，取 Codex 版：先按 FP16 取整再编码代理，与原来的两步路径逐字节一致，融合通道建不起来时退回两步。宿主代码同样按 Codex 的条件，只在通道存在时写描述符和派发。我方 LDS 半精度打包（`Lanczos2Reduce.hlsli`）保留。
- **`NrResidualComposite.hlsl`。** Codex 版已经移植了 Google 的直写编码和 Oklab 叠层算法。在它的基础上补回两处：1:1 尺寸直取（2 次读取，代替 8 次）；`NrMapLab` 的新签名（调用方预先算好立方根）。常量布局为 0–39 原有、40/41 直写编码、42 起画质微调，与 `kNrFineTuneConstantOffset` 一致。
- **删除或停用被残差层依赖的真实 NR 层。** Codex 版会先播淡出动画再被校验拒绝，卡片停在透明状态。改为保留 Google 的“被依赖就直接提示、不播动画”。依赖判断改得和 `validateChain` 一致：只有后面某个启用的残差层前面不再有真实层时才拒绝。Google 原版在中间还有别的真实层时也会拒绝。提示文字用 Codex 已有的“残差层前需要已启用的真实 NR 层”。
- **复位残差层。** 层仍是残差层，只把叠加强度、变化限制、细节叠加和变化量恢复默认。Codex 的节点复位会把它变回真实推理层。
- **残差层不显示“防闪烁”组。** 图里残差层不做时域稳定。
- **名称统一为“NR 残差层”。** 列表按钮、效果列表、耗时明细三处都改了，新增 2 条 10 语译文。“叠加强度”“细节叠加”取 Codex 的译文。
- **导出工作进程共享内存版本。** 我方是 18、Codex 是 19，合并后改为 20。
- **测试。** Google 的叠层单元测试改写成 Codex 的数据结构；v30/v25 的写出测试被 Codex 的 v31/v26 与旧格式迁移测试取代；compact 旁文件测试保留。

## 构建

CMake 在控制台代码页 936 下会静默丢掉 `CMakeFiles/rules.ninja`，项目脚本 `scripts/acceptance/build-recording-handoff.py` 里已有记载。这次表现为新目标报 `unknown build rule`。改为先 `chcp 65001` 再调用 cmake，脚本见 `tmp/claude-integrate-main-20261129/build.ps1` 和 `regen.ps1`。

## 验证（RTX 5070，单机；数据在 `tmp/claude-integrate-main-20261129`、`tests/claude-223-stabilize-20261129/runs`）

**构建与静态检查**
- 全量构建：538 步，0 错误，并发 2，359 s。
- 词表：`scripts/i18n/extract.py --check` 共 4062 条，9 语 0 缺译，0 占位符问题；另有 13 条已无代码使用的旧条目（Google 叠层界面）已清理。

**单元测试，21 组全部通过**
- 原有 18 组 ＋ `veyra_nr_lab_recipe_tests`、`veyra_repair_preset_tests`、`veyra_frame_analysis_tests`（23 项）。
- 用 Codex 保存的 2.2.3 测试版会话样本跑旧格式迁移：v25 会话、v30 预设能恢复残差层，旧文件不被覆盖，6 项。
- `veyra_nr_model_settings_tests` 有一条断言按现行规则恢复，原因：
  - 8K、AMD、只有 NR 用光流的导出场景，光流应为 1080p 预算。main 原断言就是 1080p。
  - Codex 曾按 main 当时的代码（光流按源尺寸）把它改成源尺寸。合并后走 Google 的“只有 NR 用光流时 AMD 光流跟随 NR”，所以改回 1080p。

**GPU 着色器测试，全部通过**
- `veyra_nr_downsample_encode_gpu_tests`、`veyra_nr_temporal_gpu_tests`、`veyra_repair_shader_tests`。
- `veyra_nr_correction_gpu_tests`：FP32 与 FP16 各 63 项，其中包括“关闭调控时输出与 2.2.2 正式版着色器一致”。
- 合并过程中发现并修正两处：
  - **Lanczos 降采样精度。** Google Wave 7 的 LDS 半精度打包会把横向中间结果舍入到 FP16，达不到修补测试要求的 FP32 精确到 1e-5（后面一串 shadow 失败是连带失败）。改回单精度 LDS。这项改动没测出性能收益，而且可能是此前“NR 输出与 2.2.2 有固定 ΔE 差”的来源之一。
  - **调控测试栈溢出。** 我方为直写编码把常量数组扩到 42，Codex 是 56，合并后 56 个常量写进 42 的数组，测试崩溃（0xC0000409）。改回 Codex 写法。

**Qt Quick 界面测试**
- 308 通过、2 失败、1 跳过。
- 失败的 2 项 BeautyListDelete 在原始 06cac58c 构建上同样失败，不是这次引入的。
- 通过数多出的 1 项是 Codex 新增的模型实验室界面测试。

**Codex 模型实验室真实回归**
- 在私有运行目录用真实 NGX 运行库跑：预览 17 项、分块大图 10 项、NR 前后调色 60 项，全部通过。

**真实程序（私有运行目录，探针注入）**

| 场景 | 结果 |
|---|---|
| 4K 文件，效果全关 | 30 帧，0 错误 |
| VFG 高 2X | 1081 对全部放行、0 拒绝，60 帧，桌面心跳最低 265 帧 |
| 单层 NR ＋ 残差层 | 日志 `[nr-stack] layer=2 composite=3840x2160 baseLayer=1 bypass=false`；第一层标为“被依赖”；GPU 就绪 P95 9.18 ms，比单层 NR 多约 0.2 ms |
| 用户场景：4K、VFG 高 3X、窗口 | 3X 超预算后降为 2X（1826 对），59–60 帧，桌面心跳最长 18.8 ms，与稳定化分支一致 |

以上各组都是 0 错误、0 警告。

**默认 NR 路径对比 2.2.2**（同一段 4K 文件，单层 NR 1080p）

| 版本 | GPU 优先级 | 就绪 P95 中位 | GPU 占用 |
|---|---|---|---|
| 2.2.2 正式版 | 实时 | 8.68 ms | 20.3% |
| 合并版 | 实时 | 7.95 ms | 19.7% |
| 合并版 | 高（现默认） | 8.97 / 9.05 ms | 21.1 / 21.2% |

同优先级下合并版不慢，变快主要来自 NVIDIA 光流也跟随 NR 尺寸。高优先级多出的约 1 ms，是让出 GPU 给其他程序的代价。

## GPU 占用显示（#435）

2.2.3 改动 D2 把读数改成按单个引擎节点（luid/phys/eng/engtype）跨进程求和、取最忙节点，与任务管理器算法一致。旧算法按引擎类型把所有节点加在一起。

本机核对方法：采集同一时刻的界面读数（探针，每 0.5 s）、按同一查询采的 PDH 计数器（每 1 s，离线分别按新、旧两种算法计算），以及 nvidia-smi。

| 场景 | 界面 | 任务管理器算法 | 2.2.2 算法 | nvidia-smi | 界面与任务管理器逐点差（中位 / 最大） |
|---|---|---|---|---|---|
| 效果全关 | 7.5% | 7.5% | 7.5% | 8.0% | 0 / 0.2 |
| VFG 高 2X | 63.1% | 62.7% | 62.7% | 61.0% | 0.6 / 3.5 |
| 单层 NR | 21.1% | 21.1% | 21.1% | 21.0% | 0.1 / 1.2 |
| NR ＋ 残差层 | 22.2% | 22.2% | 22.2% | 22.5% | 0.2 / 1.4 |

这块 5070 上有 1 个 3D 节点、6 个 Copy 节点，最忙的始终是 3D 节点；复制引擎合计最多 7.7%，所以旧算法在这里最多只偏高 0.1。#435 中 4090 在全关效果时显示 95–100% 的情况本机无法复现，需要报告人用新版确认。

## Codex NR 代码审查（子代理只读审查 `8037f083`，未修，留给后续）

没有发现 P0（崩溃、数据损坏、安全问题）。权重表 254 轴 / 718 区域 / 索引经脚本核对无越界。其他版本或被篡改的 DLL 会因哈希不符而回退原权重。不写磁盘，也不改 DLL 文件。

**P1（条件性，需实测确认频率）：隔离状态不会解除。** `DlssNrRuntimeAdapter.cpp:852–866`：改过权重的模块在 `FreeLibrary` 后若仍被映射（例如叠加层持有引用），会被永久隔离。
- 之后 `load()`（`:493–502`）连原权重也拒绝加载，NR 最终被关掉，但界面提示的是“已使用原权重”。
- 模块解除映射后，`:601` 仍拒绝所有配方，约 260 MB 内存页保留到重启。
- 只在启用模型实验室后才可能出现。

**P2：**
1. 只有 DLAA 用光流时，所选 NVIDIA 光流网格不生效。`prepareNvofGrid` 在 `dlaa_` 填好之前就运行了（`EnhanceGraph.cpp:929` / `:543`）。
2. 每次松开模型实验室滑块都在引擎线程上重算哈希：276 MB DLL ＋ 148 MB 资源（两次）＋ 两次整份拷贝。作者日志约 150–400 ms，慢机器可能更久。
3. 配方只检查轴 ID 和 |v| ≤ 1024，不按各轴范围检查（`NrModelLabSettings.h:29,85`、`NrEditingCodec.h:37–54`）。越界值能载入，然后每次建图都失败、回退原权重。
4. `replaceModel`（`:74–83`）没有容量检查，目前靠调用方保证安全。
5. 超大图片分块处理时，会静默去掉超分、补帧、RTX 视频 HDR 和美颜（`TiledImageProcessor.cpp:29–35`）；以前开超分会明确报错。
6. 暂停 / 图片截图的新等待条件可能在界面 30 秒超时后仍保留保存请求（`EngineController.cpp:2550–2556` / `Export.cpp:77`）。
7. `sameSnapshot` 不比较 `activeNvidiaFlowGrid`，实际网格的显示可能不刷新（`PlayerUiFacade.cpp:64`）。
8. 套用不含模型实验室数据的旧预设会清空当前配方（`EffectChain.cpp:723`）。

## 仍未解决（与本次合并无关，沿用此前记录）

热切换最长停住约 10 s；采集卡开播初始化停顿；U2（1:1 RTX 视频超分修复仍删除）待用户定；性能方案未做的项（A3/B9/C4/D5、独立送显线程等）见 `docs/PERF_IMPL_2.2.3_2026-11-29.md`。
