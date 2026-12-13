# AMD VFG 原生 DirectML + SM 6.6 纯 FP16 融合引擎优化报告（2026-12-12）

> 本文保留 [BoldWinds 的 PR #675](https://github.com/Likely7/Veyra-NRVideo/pull/675) 随附的作者测试记录，提交 `49799f58`。文中 RX 9070 XT 数据来自贡献者。2.2.6 本地候选另加了硬件能力检查与初始化失败回退。本机 AMD 核显、RTX 5070 和采集卡的验证范围见 2026-12-13 的 [工作日志](WORKLOG.md)。

## 1. 目标、原则与对比基线

- **对比基线（Baseline）**：Veyra **`v2.2.5`**（提交 `4be50a12`）现有 `VfgAmdDmlBackend`（ONNX Runtime `1.24.4` DirectML EP + SM 6.0 HLSL）。
- **优化方案名称**：**Native DirectML + SM 6.6 Fused FP16 Engine**（原生 DirectML + SM 6.6 纯 FP16 融合引擎）。
- **严格约束**：
  - **纯原生 FP16 精度**：FP16 权重/激活 + FP32 累加，**零 FP8/INT8 量化**（与 `nvVFXVideoFrameGeneration.dll` 原版纯 FP16 推理精度保持一致）。
  - **100% 标准 API**：仅使用标准 DirectML（`DML_FEATURE_LEVEL_6_3`）与标准 inbox D3D12 `Shader Model 6.6`（`WaveSize(32)`、`dot2add`、`128-bit Load4/Store4`），**零 AMD 私有 AGS 扩展指令**，**零预览版驱动依赖**。
  - **完整向后兼容**：运行时同时检查 DirectML FL 6.3 与 `D3D_SHADER_MODEL_6_6`；旧代显卡或旧驱动不支持时自动平滑回退到原 `v2.2.5` ORT + SM 6.0 路径，亦支持 `VEYRA_VFG_DML_FORCE_ORT=1` 强制回退。
  - **严格隔离**：未触碰五层 AMD/NVIDIA 隔离门控及 `DisplayLockedPacing`、`EngineController`、`PresentSink`、`VfgBackend` 等受保护模块。

### 实测环境
- **GPU**：AMD Radeon RX 9070 XT（`VendorId=0x1002`, `DeviceId=0x7550`, RDNA 4 `gfx1201`, 16,191 MiB VRAM）
- **驱动与运行时**：AMD D3D12 UMD `32.0.32029.2010`（FL `12_2`, `maxShaderModel=6.6`, `agility=false`），DirectML `1.15.4`（FL `6.3`），ONNX Runtime `1.24.4`（回退与 A/B 精度参考）。
- **兼容性说明**：全部优化基于标准 DirectML FL 6.3 与 SM 6.6（Wave32 + `dot2add`），无 RDNA 4 专属指令，理论上 RDNA 2（RX 6000）/ RDNA 3（RX 7000）/ RDNA 4（RX 9000）全系均适用；不支持 SM 6.6 或 FL 6.3 的更老硬件/驱动会自动回退至原 ORT + SM 6.0 路径。

---

## 2. 核心优化方法拆解

### 2.1 原生 DirectML 单命令列表引擎 + 端点 Stem 缓存
- 引入 Microsoft MIT 协议的 `DirectMLX.h`（[`third_party/directmlx/`](../third_party/directmlx/)，固定提交 `8700779fe7a09ea7a007cf3d7ab4293c78e41017`，已在 [`THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md) 登记）。
- 新增 [`src/pipeline/VfgDmlGraphBuilder.h`](../src/pipeline/VfgDmlGraphBuilder.h) / [`src/pipeline/VfgDmlGraphBuilder.cpp`](../src/pipeline/VfgDmlGraphBuilder.cpp)，直接调用 `IDMLCompiledOperator` / `IDMLOperatorInitializer` / `IDMLCommandRecorder` 构建 `FGX_Medium` 与 `FGXEMA32 High` 纯 FP16 计算图，权重通过 `DML_TENSOR_FLAG_OWNED_BY_DML` 在初始化时一次性打包为持久缓冲。
- [`src/pipeline/VfgAmdDmlBackend.cpp`](../src/pipeline/VfgAmdDmlBackend.cpp) 将完整主干、流头与 HLSL 算子录入**单条 D3D12 命令列表**并共用**单一 Shader-Visible 描述符堆**，消除 ORT 每次 `RunWithBinding` 的命令列表切分与队列气泡，初始化时间由 `2.3–5.0 s` 降至 **`89–215 ms`（提速 11×–56×）**。
- High 档新增 `batch=1` 端点 `endpointStem` 缓存：相邻帧对复用上一帧的 Stem 特征，稳态每对帧只跑 1 次 Stem 卷积（省去 50% Stem 算力）。

### 2.2 五个标准 SM 6.6 纯 FP16 融合算子 + DirectML 布局修复
在 [`cmake/VeyraShaders.cmake`](../cmake/VeyraShaders.cmake) 新增 `veyra_add_compute_shader_sm66`（`dxc -T cs_6_6 -enable-16bit-types -O3`），新增 5 个标准 SM 6.6 着色器：

1. **NHWC 融合深度卷积 + 激活**（[`shaders/VfgAmdHighDwGelu.hlsl`](../shaders/VfgAmdHighDwGelu.hlsl)）：替代 High MLP 中 16 次 NHWC↔NCHW 转置与 8 次慢速 DML 分组卷积，采用 `[WaveSize(32)]`、128-bit `Load4/Store4`、4 像素水平滑动窗口与 FP32 累加。实测 `b4_dwGelu = 0.109 ms`（613 GB/s）、`b5_dwGelu = 0.058 ms`（576 GB/s），接近 RX 9070 XT 显存带宽极限。
2. **紧凑零填充 7×7 窗口交叉注意力**（[`shaders/VfgAmdWindowCrossAttnCompact.hlsl`](../shaders/VfgAmdWindowCrossAttnCompact.hlsl)）：直接从真实 `[2, H*W, 3*C]` token 读取 QKV（越界使用预计算常量 `QKV(LN1.bias)`），LDS 以 `uint4`（`half8`）压缩减半至 `7.05 KiB`（2× 占用率），`dot2add` FP32 累加并全 128-bit `Store4` 写回真实 token，彻底消除全部 32 次 `Gather/Concat` 与 ~8.1% 无效填充 GEMM，实测 `b4/b5` 注意力降速 `27%–29%`。
3. **High 多尺度直采合成与双槽中段 Warp**（[`shaders/VfgAmdFinalMergeDirect.hlsl`](../shaders/VfgAmdFinalMergeDirect.hlsl)、[`shaders/VfgAmdFlowMidWarpSlot.hlsl`](../shaders/VfgAmdFlowMidWarpSlot.hlsl)）：直接从 `b1Out (1/2)` 与 `b0Out (1/4)` 双线性直采合成，消除 6 次全分辨率 DML `Resample+Add` 与 `12.5 MiB/subframe` 流量；中段 Warp 以只读 UAV 直接读取端点槽 `tImgSlot[prev/curr]`，消除 `tImgsPad` 拼接拷贝与跨队列状态转换屏障。
4. **Medium 8×8 移位窗口注意力 SM 6.6 升级**（[`shaders/VfgAmdMedWindowAttnSm66.hlsl`](../shaders/VfgAmdMedWindowAttnSm66.hlsl)）：LDS 从 `16 KiB` 减半至 `8 KiB` + `dot2add` FP32 累加 + 保留与 NVIDIA 原版一致的 bit-shift `fast_exp`，实测 `a1_attn` 最高提速 49%、`a2_attn` 提速 **57%**。
5. **DirectML 1.15.4 大通道 `stride=2` 卷积布局修复**：通过 GPU 时间戳剖析定位到 `patch_embed5.proj`（`256→512, s=2`）与 `conv_proj2`（`128→256, s=2`）在 NHWC 下触发 DirectML 慢速退化，在 `VfgDmlGraphBuilder.cpp` 中将其物化为 NCHW 并复用于 `DepthToSpace`，单步分别提速 **`1.19 ms`**（High）与 **`0.15 ms`**（Medium）。

### 2.3 Bit-Exact 异步计算队列粗流重叠（3×/4×）
- 在 `multiplier >= 3` 时启用独立 `D3D12_COMMAND_LIST_TYPE_COMPUTE` 队列（`asyncQueue`）、双缓冲粗流输出 `tB0Out[0..1]` / `tMedStage1[0..1]`、独立临时工作区 `dmlTempBufAsync` 与纯 GPU Fence 同步（可通过 `VEYRA_VFG_DML_ASYNC_COARSE=0` 开关对比）。
- 在第 `k` 个子帧于 Direct 队列执行 `MidWarp + FineHead + FinalMerge` 时，`asyncQueue` 并行预计算第 `k+1` 个子帧粗流（`flowB0` / `medStage1`），既降低满载耗时 `0.20–0.53 ms`，又在 30fps 节拍播放下显著改善 RDNA 4 频率爬升，将 High 540p 3X/4X 的 30fps 播放耗时压低 **44%–46%**，且 192 帧跨 5 组配置全像素 **SHA-256 100% Bit-Exact**。

---

## 3. 性能对比与全量 27 档实测数据（RX 9070 XT，4K→1080p PS5 RGB10A2）

> 基准工具：零落盘内存基准 [`tests/integration/VfgDmlBench.cpp`](../tests/integration/VfgDmlBench.cpp)（含 `capture + Preprocess + ShotChange + generate + copyOutput` 完整 GPU 耗时）。GPU 推理耗时不等于物理显示器端到端延迟。

### 3.1 常用 12 档：Baseline (`v2.2.5`) vs Native DML + SM 6.6

| 档位 | `v2.2.5` 满载 | 优化后满载 | 满载提速 | `v2.2.5` 30fps | 优化后 30fps | 30fps 提速 | `v2.2.5` 初始化 | 优化后初始化 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Med 540p 2X | 6.745 ms | **5.064 ms** | **-24.9%** | 7.115 ms | **6.531 ms** | **-8.2%** | 5048 ms | **89 ms** |
| Med 720p 2X | 7.660 ms | **6.089 ms** | **-20.5%** | 9.538 ms | **8.070 ms** | **-15.4%** | 4024 ms | **93 ms** |
| Med 864p 2X | 10.346 ms | **7.076 ms** | **-31.6%** | 11.915 ms | **9.969 ms** | **-16.3%** | 2330 ms | **98 ms** |
| Med 1080p 2X | 22.463 ms | **9.220 ms** | **-59.0%** | 15.434 ms | **13.634 ms** | **-11.7%** | 2500 ms | **101 ms** |
| Med 540p 3X | 7.119 ms | **5.977 ms** | **-16.0%** | 9.566 ms | **8.201 ms** | **-14.3%** | 3980 ms | **94 ms** |
| Med 1080p 3X | 12.703 ms | **10.792 ms** | **-15.0%** | 20.373 ms | **13.325 ms** | **-34.6%** | 3979 ms | **107 ms** |
| Med 540p 4X | 8.024 ms | **6.600 ms** | **-17.7%** | 10.919 ms | **9.740 ms** | **-10.8%** | 4065 ms | **93 ms** |
| High 384p 2X | 9.337 ms | **8.028 ms** | **-14.0%** | 12.055 ms | **10.539 ms** | **-12.6%** | 3088 ms | **192 ms** |
| High 480p 2X | 14.717 ms | **9.600 ms** | **-34.8%** | 17.335 ms | **13.498 ms** | **-22.1%** | 2571 ms | **204 ms** |
| High 540p 2X | 15.466 ms | **10.702 ms** | **-30.8%** | 21.632 ms | **15.843 ms** | **-26.8%** | 2435 ms | **210 ms** |
| High 540p 3X | 14.368 ms | **11.474 ms** | **-20.1%** | 23.974 ms | **12.987 ms** | **-45.8%** | 2416 ms | **212 ms** |
| High 540p 4X | 15.893 ms | **12.535 ms** | **-21.1%** | 26.367 ms | **14.850 ms** | **-43.7%** | 2369 ms | **215 ms** |

### 3.2 优化后全量 27 档性能与逐像素画质精度矩阵

| 档位 | 满载 p50 | 满载 p95 | 30fps p50 | 30fps p95 | 初始化 | Baseline 真值 PSNR | 优化后真值 PSNR | Δ真值 PSNR | vsORT MAE (10-bit) | vsORT Max | vsORT PSNR |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Med 540p 2X | 5.064 ms | 5.822 ms | 6.531 ms | 6.760 ms | 89 ms | 28.4897 dB | 28.4886 dB | -0.00110 dB | 0.1116 | 100 | 70.01 dB |
| Med 540p 3X | 5.977 ms | 7.155 ms | 8.201 ms | 8.391 ms | 94 ms | 25.4343 dB | 25.4345 dB | +0.00023 dB | 0.1590 | 220 | 68.84 dB |
| Med 540p 4X | 6.600 ms | 8.387 ms | 9.740 ms | 9.968 ms | 93 ms | 24.9493 dB | 24.9491 dB | -0.00018 dB | 0.1830 | 269 | 67.85 dB |
| Med 720p 2X | 6.089 ms | 7.149 ms | 8.070 ms | 8.640 ms | 93 ms | 28.4180 dB | 28.4179 dB | -0.00008 dB | 0.1068 | 131 | 70.59 dB |
| Med 720p 3X | 7.016 ms | 8.543 ms | 10.170 ms | 10.405 ms | 96 ms | 25.4385 dB | 25.4385 dB | +0.00002 dB | 0.1600 | 161 | 68.77 dB |
| Med 720p 4X | 7.798 ms | 10.106 ms | 12.206 ms | 12.699 ms | 96 ms | 24.8952 dB | 24.8954 dB | +0.00020 dB | 0.1914 | 187 | 67.52 dB |
| Med 864p 2X | 7.076 ms | 8.495 ms | 9.969 ms | 10.260 ms | 98 ms | 28.4867 dB | 28.4867 dB | +0.00001 dB | 0.1099 | 159 | 70.67 dB |
| Med 864p 3X | 8.422 ms | 10.097 ms | 12.413 ms | 12.952 ms | 99 ms | 25.3588 dB | 25.3589 dB | +0.00012 dB | 0.1723 | 216 | 68.64 dB |
| Med 864p 4X | 9.483 ms | 11.873 ms | 14.901 ms | 15.476 ms | 102 ms | 24.7026 dB | 24.7026 dB | +0.00006 dB | 0.1802 | 405 | 67.91 dB |
| Med 1080p 2X | 9.220 ms | 11.122 ms | 13.634 ms | 14.170 ms | 101 ms | 27.9801 dB | 27.9806 dB | +0.00048 dB | 0.1085 | 141 | 70.76 dB |
| Med 1080p 3X | 10.792 ms | 13.109 ms | 13.325 ms | 15.572 ms | 107 ms | 25.1761 dB | 25.1762 dB | +0.00006 dB | 0.1622 | 165 | 68.59 dB |
| Med 1080p 4X | 12.979 ms | 14.875 ms | 15.651 ms | 19.307 ms | 104 ms | 24.4053 dB | 24.4052 dB | -0.00007 dB | 0.1727 | 211 | 68.37 dB |
| High 384p 2X | 8.028 ms | 9.257 ms | 10.539 ms | 10.945 ms | 192 ms | 28.4838 dB | 28.4795 dB | -0.00428 dB | 0.2688 | 272 | 62.84 dB |
| High 384p 3X | 8.236 ms | 10.031 ms | 12.602 ms | 12.797 ms | 198 ms | 25.4293 dB | 25.4282 dB | -0.00113 dB | 0.3444 | 232 | 61.73 dB |
| High 384p 4X | 8.374 ms | 11.683 ms | 14.638 ms | 14.924 ms | 199 ms | 24.7994 dB | 24.7982 dB | -0.00122 dB | 0.3948 | 281 | 60.46 dB |
| High 416p 2X | 8.725 ms | 11.535 ms | 11.130 ms | 11.711 ms | 198 ms | 28.4451 dB | 28.4425 dB | -0.00261 dB | 0.2596 | 255 | 63.21 dB |
| High 416p 3X | 8.605 ms | 10.491 ms | 13.224 ms | 13.515 ms | 198 ms | 25.4855 dB | 25.4844 dB | -0.00113 dB | 0.3249 | 258 | 62.20 dB |
| High 416p 4X | 8.822 ms | 12.169 ms | 15.366 ms | 15.674 ms | 202 ms | 24.8918 dB | 24.8903 dB | -0.00151 dB | 0.3762 | 262 | 60.80 dB |
| High 448p 2X | 9.031 ms | 12.143 ms | 12.167 ms | 12.516 ms | 196 ms | 28.4785 dB | 28.4749 dB | -0.00359 dB | 0.2575 | 175 | 63.44 dB |
| High 448p 3X | 9.073 ms | 11.190 ms | 12.574 ms | 14.375 ms | 202 ms | 25.4376 dB | 25.4372 dB | -0.00048 dB | 0.3626 | 191 | 61.26 dB |
| High 448p 4X | 9.309 ms | 13.108 ms | 14.709 ms | 16.786 ms | 205 ms | 24.7527 dB | 24.7514 dB | -0.00134 dB | 0.4398 | 417 | 60.25 dB |
| High 480p 2X | 9.600 ms | 11.430 ms | 13.498 ms | 13.833 ms | 204 ms | 28.5586 dB | 28.5553 dB | -0.00338 dB | 0.2357 | 168 | 63.98 dB |
| High 480p 3X | 9.864 ms | 12.354 ms | 12.971 ms | 14.693 ms | 207 ms | 25.4690 dB | 25.4688 dB | -0.00028 dB | 0.3412 | 245 | 62.09 dB |
| High 480p 4X | 10.381 ms | 14.427 ms | 14.338 ms | 17.047 ms | 211 ms | 24.7631 dB | 24.7624 dB | -0.00078 dB | 0.4469 | 317 | 60.66 dB |
| High 540p 2X | 10.702 ms | 13.055 ms | 15.843 ms | 16.409 ms | 210 ms | 28.6128 dB | 28.6084 dB | -0.00432 dB | 0.2365 | 195 | 64.19 dB |
| High 540p 3X | 11.474 ms | 14.213 ms | 12.987 ms | 15.728 ms | 212 ms | 25.4568 dB | 25.4552 dB | -0.00161 dB | 0.3122 | 184 | 62.76 dB |
| High 540p 4X | 12.535 ms | 15.543 ms | 14.850 ms | 18.191 ms | 215 ms | 24.7561 dB | 24.7543 dB | -0.00174 dB | 0.4274 | 449 | 61.19 dB |

---

## 4. 逐项精度对齐审计

1. **Medium 全 12 档**：相对 `v2.2.5` ORT 的 10-bit `MAE = 0.1068–0.1914 / 1023`（8-bit 约 `0.03–0.05 / 255`），`vsORT PSNR = 67.52–70.76 dB`，`ΔTruth PSNR ∈ [-0.00110, +0.00048] dB`，仅源于纯 FP16 GEMM/Conv 累加顺序的 1-ULP 舍入差异。
2. **High 全 15 档**：相对 `v2.2.5` ORT 的 10-bit `MAE = 0.2357–0.4469 / 1023`（8-bit 约 `0.06–0.11 / 255`），`vsORT PSNR = 60.25–64.19 dB`，`ΔTruth PSNR ∈ [-0.00432, -0.00028] dB`。其中相比纯图编译版本（`MAE ≈ 0.12`）多出的约 `0.12` 码值（`-0.0043 dB`），明确来自 `VfgAmdFinalMergeDirect.hlsl` 将 ORT 的两级双线性上采样改为 FP32 单级直采（与 Medium 架构一致，省去 6 次全分辨率 DML 算子与 `12.5 MiB/subframe` 带宽）。
3. **异步计算队列粗流重叠**：对比 `VEYRA_VFG_DML_ASYNC_COARSE=0` 与 `1` 在 5 组 3×/4× 配置共 192 帧上的输出，全帧 **SHA-256 100% Bit-Exact（0 bit 差异）**。

---

## 5. 物理 60 Hz 真实上屏 A/B 门禁与全套回归验证

### 5.1 物理 60 Hz 显示器（3840×2160 @ 60 Hz）真实上屏 A/B 对比
使用官方 4K 30fps PS5 视频（`ps5-4k30-reference.mkv`）、全屏 Automatic 同步、20 秒、0.5 ms 物理 DXGI `scanout.csv`，通过 `scripts/acceptance/frame-pacing-60hz-gate.py --mode real-60hz` 评判（[`PresentationPacingTests.cpp`](../tests/integration/PresentationPacingTests.cpp) 补充了 `replay-amdvfg-high/medium` 测试场景参数）：

| 档位 | `v2.2.5` Baseline (ORT) | Native DML + SM 6.6 优化版 | 门禁标准 |
|---|---|---|---|
| **High 2X** | **FAIL**（平均 `50.88 fps`，1% Low **`30.00 fps`**，多刷卡顿 `5`，错过 vblank `5/15`） | **PASS**（平均 **`59.93 fps`**，1% Low **`59.95 fps`**，丢帧 `0`，多刷卡顿 `0`，错过 `0/0`） | 0 丢帧、0 多刷、1% Low ≥ 55 fps |
| **Medium 2X** | **PASS**（平均 `60.01 fps`，1% Low `60.00 fps`，丢帧 `0`，多刷 `0`） | **PASS**（平均 **`60.00 fps`**，1% Low **`59.90 fps`**，丢帧 `0`，多刷 `0`） | 0 丢帧、0 多刷、1% Low ≥ 55 fps |

### 5.2 单元、契约与集成回归测试
- **完整构建**：`veyra_qml_ui` 及全部测试目标零错误编译链接通过。
- **`veyra_vfg_amd_dml_tests`**（RX 9070 XT 实卡 RGBA8 + RGB10A2 + 运动质心单调性 + 硬切直通 `cutMAD=0.000`）：
  - Native DML + SM 6.6：Medium 3X（`90/90`）、High 3X（`90/90`）、High 4X（`90/90`）全通过；
  - `VEYRA_VFG_DML_FORCE_ORT=1` 回退路径：Medium 3X（`90/90`）、High 3X（`90/90`）全通过。
- **`ctest -R veyra_live_timing`**：`1/1 Passed`。
- **`veyra_presentation_pacing_tests`**：`--deadline-wait` 全通过；`lifecycle`（暂停/seek/恢复/切换同步模式/缩放窗口/干净退出）`13/13 PASS`。
- **`veyra_vfg_settings_tests`**（`711/711`）、**`veyra_effect_availability_tests`**（`110/110`）、**`veyra_pipeline_tests`**（`52/52`）、**`veyra_scene_tests`**（`30/30`）、**`veyra_export_timeline_tests`**（PASS）、**`veyra_ui_contract_tests`**（PASS）。

### 5.3 未验范围
- NVIDIA GPU（`0x10DE`）实机路径（本机无 N 卡）。
- RDNA 2 / RDNA 3 实体卡实测（代码已包含 DirectML FL 6.3 + `D3D_SHADER_MODEL_6_6` 运行时门控与自动 ORT 回退，未在旧代实体卡上复测）。
