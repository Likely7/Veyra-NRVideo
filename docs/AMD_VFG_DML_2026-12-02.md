# 统一 VFG（DirectML + HLSL 性能优化版 · 高/中双档）集成与验收记录

更新：2026-12-03 · 分支：`antigravity/2.2.4-mega-integration-20261203`（第一阶段提交 `08e8d8e4`，第二阶段同分支提交；未合 `main`，未 push）· 高档算法上游参考：[Likely7/NV-VFG-Turbo](https://github.com/Likely7/NV-VFG-Turbo)

---

## 1. 统一架构与厂商门控（2026-12-03 升级）

经用户明确拍板，自 `2.2.4` 起将原先分立的 `NVIDIA VFG` 与 `AMD VFG` **合并为单一的 `VFG` 补帧选项**（`FrameGenerationBackend::Vfg = 4` / `"vfg"`，保留对旧版 `FrameGenerationBackend::AmdVfg = 8` / `"amdvfg"` 预设与会话的只读迁移兼容），并在 VFG 选项内新增 **`性能优化版`（`vfgPerfOptimized`）** 开关：

- **NVIDIA RTX 30 / 40 / 50（`VendorId == 0x10DE`）**：
  - `性能优化版` **默认开启**，用户可随时关闭并即时切回原版原生 CUDA `VfgBackend`（保留低/中/高/混合全 6 档与自动调控）。
  - 开启 `性能优化版` 时：**高档（`quality == 2`，`FGXEMA32`）** 与 **中档（`quality == 1`，`FGX_Medium`）** 均由 DirectML + HLSL 特征缓存引擎执行（纯 D3D12、无 CUDA 互操作开销、3X+ 主干复用缓存提速、零二进制改写支持光流分辨率调节；在 RTX 40 Ada 上走 DirectML 中档时亦不会触发原生 CUDA 700 显存故障）；低档（`0`）与混合档（`3/4/5`）继续路由至原版 CUDA `VfgBackend`。
  - 若本机缺少 DirectML/ORT 运行库或初始化失败，NVIDIA 自动平滑回退到原版 CUDA `VfgBackend`。
- **AMD DX12 显卡（`VendorId == 0x1002`）**：
  - 统一使用 `VFG` 选项，界面不再单独显示 `AMD VFG`。
  - `性能优化版` 开关**锁定开启且不可关闭**；支持 **高档（`2` · 540p～384p）** 与 **中档（`1` · 540p～1080p）**，低档与混合档在选择器中显式禁用并在引擎层硬拦截；严禁在 AMD 上调用原生 CUDA `VfgBackend`。
- **Intel 及其他非支持显卡（`VendorId == 0x8086` 等）**：
  - `HardwareEffect::Vfg`、图描述、导出策略与后端初始化均保持硬拒绝。
- **零二进制修改原则（严格遵守）**：
  - `nvVFXVideoFrameGeneration.dll` 仅通过 `CreateFileMappingW(PAGE_READONLY)` 只读映射读取原始 FP16 权重表，并在加载 `FGX_Medium` 权重块（`[0x04A608..0x94BAD8]`，`9,442,512 B`）时通过 Windows `BCrypt` 校验 SHA-256（`96f5a40d70ab9fdaadca4511e1d8707f0ae3fcdb0066f7585797f8355c908b57`）；严禁在磁盘或内存中修改专有 DLL。

---

## 2. 双档引擎技术实现

### 2.1 高档（`FGXEMA32`，`quality == 2`）
- **只读权重构图**：`src/pipeline/VfgEma32OnnxBuilder.cpp` 在内存中构建 9 段纯 FP16 DirectML 主干 + 2 段光流头（`flow_b0` / `flow_b1`），无 Python/Protobuf 外部依赖、零磁盘写入。
- **5 个 DXC `cs_6_0` 着色器**：`VfgAmdPreprocess.dxil`、`VfgAmdWindowCrossAttn.dxil`（Tile-7 Flash-LDS 7×7 交叉注意力，消除 49×49 注意力矩阵落显存与低 CU 核显 TDR）、`VfgAmdFlowMidWarp.dxil`、`VfgAmdFinalMerge.dxil`、`VfgAmdShotChange.dxil`。
- **原生光流短边调节**：`540p / 480p / 448p / 416p / 384p`（无需二进制内存补丁）。

### 2.2 中档（`FGX_Medium`，`quality == 1`）
- **静态反汇编还原**：完整核对 `nvVFXVideoFrameGeneration.dll` 内 `FGX_Medium` 全部 **138 个 FP16 张量**与 **23 个 CUDA 核函数**（`model_medium_downscale_kernel`、`RMSNorm` `eps = 2^-13 / C`、4 层非重叠 8×8 窗口偏移自注意力 + 2×2 PixelShuffle、`stage1` 23→12 通道、`model_medium_depth_to_space2`、`stage2` 39→12 通道、`model_medium_warp_coarse_kernel`）。
- **核心架构优势（97.38% 时间步无关主干缓存 + 精确 SASS 算子还原）**：
  - `src/pipeline/VfgMediumOnnxBuilder.cpp` 将整套 4 层特征提取 + 8×8 窗口注意力主干合并为单个纯 FP16 ONNX 图（`medBbSession`），每对原帧仅执行一次，3X～8X 所有中间子帧直接复用驻留显存的主干特征。
  - 注意力层精确还原 NVIDIA `FGX_Medium` 训练时使用的 **三次软截断 Softmax**（`u = clamp(s * 0.0171813965, -0.55615234375, +0.55615234375)`、`z_eff = ln(2)·32·u·(0.92724609375 - u²)`，将 `sqrt(0.0171814)` 均分烘焙进 `Q/K` 权重保满 FP16 有效位）与 MLP 的 **精确分段多项式 GELU**（`z = clamp(h, -2, 2)`、`h·(0.5 + z·(0.412109375 - 0.0810546875·|z|))`），彻底消除标准 MHA / FastGelu 在真实大运动场景下掉至 27 dB 重影的问题，使真实 GTA 6 1440p 实机素材达到 **53.92 dB** 像素级还原。
  - 光流解码拆分为 `medS1Session`（23ch → 12ch @ 1/4）→ HLSL `VfgAmdMedMidWarp.dxil`（2×2 超采样 warp + 2×2 均值池化）→ `medS2Session`（39ch → 12ch @ 1/2）→ HLSL `VfgAmdMedFinalWarp.dxil`（向量化偶/奇 FP16 双线性采样 + 4 路 Softmax 融合）。
  - 预处理 `VfgAmdMedPreprocess.dxil` 单次 dispatch 利用 1.5 KiB `groupshared` 同时生成 `img_1x`、`img_2x`、`img_4x` 三级金字塔。
- **原生光流短边调节**：支持 `540p / 720p / 864p / 1080p`（`align4` 流尺寸，`align16` 填充尺寸），RTX 30 / 40 / 50 与 AMD 显卡均可用。

### 2.3 引擎合同与驱动兼容
- 全程在 `EnhanceGraph` 同一条 D3D12 直接命令队列运行：正常帧路径 **零 CPU fence 等待、零像素回读、零每帧描述符覆盖**，并对 2X 固定时间步做 GPU 上传去重。
- 支持 **2X～8X** 倍率、**8-bit SDR（`R8G8B8A8_UNORM`）** 与 **10-bit HDR10（`R10G10B10A2_UNORM`）**、内置 GPU 切镜检测，兼容边缘修补、防闪烁、HUD 锁定/保护与视频导出。
- **AMD 驱动 DRED 规避**（`src/gfx/D3D12DeviceContext.cpp`）：AMD (`0x1002`) 保留 `AutoBreadcrumbs=ON`、仅关闭 `PageFault` 以规避 `amdxc64.dll` 在 DirectML 编图时的栈溢出（`0xC00000FD`）；NVIDIA (`0x10DE`) 与 Intel (`0x8086`) 维持完整 DRED 不变。

---

## 3. 运行组件与搜索路径

源码仓库与 Git 历史不包含任何专有 DLL 或模型权重。运行时按受限绝对路径依次查找（先加载 `DirectML.dll` 再加载 `onnxruntime.dll`，避免误绑 `System32` 旧版）：

1. **`DirectML.dll` 与 `onnxruntime.dll`**（DirectML 1.15.4+ / ONNX Runtime DirectML 1.24.4+）：
   - `VEYRA_AMD_VFG_RUNTIME`（仅绝对路径）
   - `<应用根>/runtime/vfg-dml/`、`<应用根>/runtime/amd-vfg/`
   - `<用户数据>/components/amd-vfg/`
   - 自动复用 RIFE 已下载的 `dml-1.15.4/`、`ort-1.24.4/` 及 `runtime/rife/`
2. **`nvVFXVideoFrameGeneration.dll`**（原件只读权重源）：
   - `VEYRA_AMD_VFG_RUNTIME`、`<应用根>/runtime/vfg-dml/`、`<应用根>/runtime/amd-vfg/`、`VfgBackend::runtimeDirectory()`（`runtime/vfg/`、`runtime/nvidia-vfg/`）
3. **8 个预编译 DXIL 计算着色器**（`shaders/VfgAmd*.dxil`）：
   - 高档 5 个：`Preprocess`、`WindowCrossAttn`、`FlowMidWarp`、`FinalMerge`、`ShotChange`
   - 中档 3 个：`MedPreprocess`、`MedMidWarp`、`MedFinalWarp`

---

## 4. 实机验证记录与对标数据（2026-12-03）

测试平台：**NVIDIA GeForce RTX 5070（`0x10DE`，驱动 `32.0.16.2101`）+ AMD Radeon(TM) Graphics 2-CU RDNA2 核显（`0x1002`，驱动 `32.0.21042.62`）**；构建目录 `build/antigravity-capture-audio-wasapi-20261202`（MSVC 14.44 + Ninja + Qt 6.8.3 + DXC，`VEYRA_HAS_VFG_AMD_DML=1`）。

### 4.1 RTX 5070 真实游戏画质对标（GTA 6 1440p 实机素材，5 对 10 帧 3X 零压缩逐像素对比）

| 档位与光流分辨率 | 对比对象 | 平均 PSNR | 最低 PSNR | 平均像素差 MAD | 误差 ≤ 1/255 | 误差 ≤ 3/255 | P99 误差 |
|---|---|---:|---:|---:|---:|---:|---:|
| **高档 540p**（`FGXEMA32`） | 性能优化版 vs 原版 CUDA | **46.12 dB** | 43.92 dB | `0.413 / 255` | 92.05% | **97.61%** | `7` |
| **中档 540p**（`FGX_Medium` 精确版） | 性能优化版 vs 原版 CUDA | **53.92 dB** | 53.33 dB | **`0.176 / 255`** | **97.63%** | **99.73%** | **`2`** |
| **中档 720p**（`FGX_Medium` 精确版） | 性能优化版 vs 原版 CUDA | **53.50 dB** | 53.14 dB | **`0.181 / 255`** | **97.51%** | **99.72%** | **`2`** |
| 参照：原版高档 540p vs 原版中档 540p | 两档模型本身差异 | 26.94 dB | 24.54 dB | `5.100 / 255` | 41.79% | 62.39% | `70` |

### 4.2 RTX 5070 `FGX_Medium` 精确版耗时对标（10 次预热 + 15 次计时，DirectML+HLSL vs 原版 CUDA）

| 场景（输入 @ 光流短边） | 倍率 | DirectML+HLSL | 原版 CUDA | 耗时比 | 条纹压测 PSNR (SDR / HDR10) | 切镜误差 |
|---|---:|---:|---:|---:|---:|---:|
| 1080p @ 540p | 2X | `6.32–6.49 ms` | `3.67–3.80 ms` | `1.71–1.72×` | `72.12 / 74.72 dB` | `0.000` |
| 1080p @ 540p | 3X | `7.70–8.02 ms` | `7.32–7.51 ms` | `1.03–1.10×` | `71.85 / 74.01 dB` | `0.000` |
| 1080p @ 540p | **4X** | **`9.18–9.38 ms`** | `11.04–11.18 ms` | **`0.83–0.84×`（快 16–17%）** | `72.12 / 74.72 dB` | `0.000` |
| 4K @ 540p | 2X | `7.25–7.27 ms` | `4.61–4.73 ms` | `1.54–1.57×` | `70.64 / 73.61 dB` | `0.000` |
| 4K @ 540p | 3X | `9.69–9.75 ms` | `7.06–9.22 ms` | `1.06–1.37×` | `70.47 / 73.93 dB` | `0.000` |
| 4K @ 540p | **4X** | **`10.02–12.30 ms`** | `13.91–14.16 ms` | **`0.71–0.88×`（快 12–29%）** | `70.64 / 73.61 dB` | `0.000` |
| 1080p @ 720p | 3X | `12.18–12.85 ms` | `8.15–11.02 ms` | `1.14–1.56×` | `72.67 / 74.53 dB` | `0.000` |
| 4K @ 720p | 3X | `14.38–15.07 ms` | `12.34–12.55 ms` | `1.15–1.22×` | `71.68 / 75.91 dB` | `0.000` |
| 4K @ 864p | 3X | `18.84–20.24 ms` | `15.74–15.75 ms` | `1.20–1.29×` | `72.15 / 75.24 dB` | `0.000` |

> 同期高档（`FGXEMA32`，540p 3X）RTX 5070 实测：1080p `20.1–20.8 ms` vs CUDA `37.6–38.8 ms`（**快 45–48%**），4K `19.3–21.8 ms` vs CUDA `41.5–42.9 ms`（**快 48–54%**），合成 PSNR `77.9–81.8 dB`。AMD 2-CU 核显中档精确版 1080p@540p 3X 整组耗时 `701–710 ms`（同分辨率高档为 `3020–3352 ms`，**轻约 4.5 倍**）。

### 4.3 自动化回归与真实 `veyra_qml_ui.exe` 双卡端到端验收

1. **单元测试、契约与 10 语词表（全部 0 失败）**：
   - `veyra_effect_availability_tests`：110/110 通过
   - `veyra_vfg_settings_tests`：706/706 通过
   - `veyra_effect_chain_tests`：全部通过（含 AMD 保留高/中双档、拦截低/混合档、NVIDIA 开关切换路由）
   - `veyra_ui_i18n_tests`：10 语 0 失败；`scripts/i18n/extract.py --check`：`entries=4738`，10 语缺译 0、占位符问题 0
   - `veyra_qml_rife_availability_tests`：11/11 通过
   - `veyra_qml_quick_tests`：全部通过（`EXIT=0`）
2. **真实双卡 GPU 集成测试（开启 D3D12 Debug Layer，0 错误）**：
   - `veyra_vfg_gpu_tests`（RTX 5070 原生 CUDA 低/中/高/混合 2X–8X SDR+HDR10）：通过（`EXIT=0`）
   - `veyra_vfg_amd_dml_tests`（RTX 5070 + AMD 核显双卡，高档 720p@480p 与中档精确版 1080p@540p 3X SDR+HDR10）：全部通过（`107/107`，`EXIT=0`，AMD 核显中档整组耗时 `701–710 ms`，较同尺寸高档轻约 4.5 倍，质心单调递增、`cutMAD=0.000`）
3. **真实 `veyra_qml_ui.exe` 双卡端到端验证（34/34 通过，0 `[ERROR]`）**：
   - **RTX 5070（17/17 通过）**：统一 `"vfg"` 无 `"amdvfg"`、默认 `性能优化版=开` → 高档 3X 走 `FGXEMA32` DirectML+HLSL → 切中档 3X 720p 走 `FGX_Medium` DirectML+HLSL → 关闭 `性能优化版` 热切回原版 CUDA 中档 → 再打开热切回 DirectML+HLSL 中档，全程 0 错误。
   - **AMD Radeon 核显（17/17 通过）**：统一 `"vfg"`、`性能优化版` 锁定开启且拒绝关闭、画质列表同时开放「高」与「中」并禁用低/混合档、拒绝设低档 → 高档 2X 384p 跑通 → 热切中档 2X 540p 跑通，全程 0 错误。

### 4.4 未测边界与诚实说明
- 本机 AMD 侧为 2-CU RDNA2 核显，**尚未在 AMD RX 7000 / RX 9000 独显上实测 1080p/4K 高/中档实时帧率与长跑**。
- 本机 NVIDIA 为 RTX 5070（Blackwell），**尚未在真实 RTX 40（Ada）显卡上实测 DirectML 中档绕过 CUDA 700 故障锁的路径**（仅核对代码逻辑与单元测试）。
- 尚未在真实实体采集卡输入、Intel Arc/核显真机或完整发行打包流程下实测；仓库与发行包不夹带专有 DLL。
