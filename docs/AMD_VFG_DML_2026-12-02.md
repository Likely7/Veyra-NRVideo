# AMD VFG（DirectML + HLSL）后端集成与严格隔离规范

更新：2026-12-02 · 分支：`antigravity/amd-vfg-20261202`（未合 `main`，未 push）· 上游算法参考仓库：[Likely7/NV-VFG-Turbo](https://github.com/Likely7/NV-VFG-Turbo)

---

## 1. 强制隔离规则（严禁混用）

> **永久架构约束（已同步写入项目规则 `AGENTS.md`）**
>
> - **AMD 显卡（`VendorId == 0x1002`）**：使用专属的 **`AMD VFG`** 后端（`FrameGenerationBackend::AmdVfg = 8` / `"amdvfg"` / `HardwareEffect::AmdVfg` / `pipeline::VfgAmdDmlBackend`），基于 DirectML + 预编译 DXIL HLSL 计算着色器执行 `FGXEMA32`（高档）补帧架构。
> - **NVIDIA 显卡（`VendorId == 0x10DE`）**：**必须继续维持原版原生 CUDA VFG**（`FrameGenerationBackend::Vfg = 4` / `"vfg"` / `HardwareEffect::Vfg` / `pipeline::VfgBackend`）。原生 CUDA 在 NVIDIA 硬件上支持低/中/高/混合多档及自动调控，表现优于 DirectML 路线。
> - **严禁混用、严禁跨厂商路由或回退**：
>   - 绝不允许将 NVIDIA 显卡路由或回退到 `VfgAmdDmlBackend`（DirectML）。
>   - 绝不允许将 AMD 或 Intel 显卡路由到原生 CUDA `VfgBackend`。
>   - 绝不允许通过统一开关隐式切换两者导致行为漂移或互相污染预设。

### 五层代码硬门控

1. **硬件能力门控**（`include/veyra/ui/EffectAvailability.h`）：
   - `HardwareEffect::Vfg` 仅允许 `0x10DE`（Ampere / Ada / Blackwell），保持 100% 不变。
   - `HardwareEffect::AmdVfg` 仅允许 `gpu.vendor == 0x1002`。
2. **界面与能力扫描**（`src/ui/bridge/Hardware.cpp`、`src/ui/bridge/FrameGeneration.cpp`）：
   - 在 NVIDIA 显卡上，`"amdvfg"` 明确禁用并提示「仅限 AMD 显卡（NVIDIA 显卡请直接使用原生 NVIDIA VFG）」。
   - 在 AMD 显卡上，`"vfg"` 保持禁用，`"amdvfg"` 在运行组件齐全时可用。
3. **图描述与导出门控**（`include/veyra/engine/GraphDescription.h`、`include/veyra/engine/ExportFeaturePolicy.h`）：
   - `FrameGenerationBackend::AmdVfg` 仅在 `request.amdAdapter == true` 时开启预览与导出；在 NVIDIA 或 Intel 适配器上即使加载了含 `AmdVfg` 的预设也会被拒绝，不会尝试初始化。
4. **渲染图初始化门控**（`src/pipeline/EnhanceGraph.cpp::initAmdVfg()`）：
   - 创建 `VfgAmdDmlBackend` 之前再次校验 `context_.adapter().vendorId == 0x1002`。
5. **后端初始化最终硬防线**（`src/pipeline/VfgAmdDmlBackend.cpp::initialize()`）：
   - 任何 `vendorId != 0x1002` 的 D3D12 适配器直接记录错误日志并返回 `false`。

---

## 2. 技术实现概览

- **只读权重读取与零磁盘修改**：`src/pipeline/VfgEma32OnnxBuilder.cpp` 通过只读内存映射读取未经修改的 `nvVFXVideoFrameGeneration.dll` 中的 `FGXEMA32` FP16 权重表，在内存中直接组装静态形状 FP16 ONNX 计算图（无 Python、无 Protobuf 外部依赖、不写盘、不修改任何专有二进制）。
- **混合 DirectML + HLSL 管线**：
  - 9 段纯 FP16 DirectML 主干（`com.microsoft::FastGelu`、单步 `Gather` 窗口重排、预缩放融合 QKV `Gemm`）+ 8 次 **Tile-7 Flash-LDS** HLSL 7×7 窗口交叉注意力（`shaders/VfgAmdWindowCrossAttn.hlsl`），避免 49×49 注意力矩阵落显存，消除低 CU AMD 核显 2 秒 TDR 风险。
  - 纯 FP16 拆分光流头（`flow_b0` → `shaders/VfgAmdFlowMidWarp.hlsl` → `flow_b1`），彻底消除 ONNX `GridSample` 在 DirectML 图融合中的异常。
  - 全部 5 个计算着色器均在构建时由 DXC 编译为 SM 6.0 `.dxil`：`VfgAmdPreprocess.dxil`、`VfgAmdWindowCrossAttn.dxil`、`VfgAmdFlowMidWarp.dxil`、`VfgAmdFinalMerge.dxil`、`VfgAmdShotChange.dxil`。
- **与 Veyra 引擎合同一致**：
  - 全程运行在 `EnhanceGraph` 同一条 D3D12 直接命令队列上，正常帧路径 **零 CPU fence 等待、零像素回读、零每帧描述符覆盖**（全部 SRV 经 `DescriptorStager` 静态创建）。
  - 支持 **2X～8X** 倍率；3X 及以上仅在第 1 个子帧计算主干网络，第 2～(M-1) 个子帧直接复用驻留显存的主干特征。
  - 支持 **8-bit SDR（`R8G8B8A8_UNORM`）** 与 **10-bit HDR10（`R10G10B10A2_UNORM`）**。
  - 原生支持 **540p / 480p / 448p / 416p / 384p** 内部光流短边分辨率（无需任何二进制内存补丁）。
  - 内置 GPU 切镜检测（`VfgAmdShotChange.hlsl`，与原生 `VfgShotChange.hlsl` 完全一致的 64×36 亮度直方图/SAD 阈值与 256 字节谓词缓冲布局），兼容画面边缘修补（`BorderGuard`）、补帧防闪烁（`FgAntiFlicker`）、HUD 锁定/保护与剔除区域。
  - 预设与会话向后兼容：仅当保存了 `AmdVfg` 时升级到预设库 v32 / 会话 v27（`.amd-vfg` 侧车文件）/ `PresetStore` v44，不影响任何既有 v1–v31 / v1–v26 / v1–v43 配置文件。

---

## 3. 运行组件与搜索路径

源码仓库与 Git 历史不包含任何专有 DLL 或模型权重。AMD VFG 运行时按需定位以下外部文件（均使用受限绝对路径加载，先加载 `DirectML.dll` 再加载 `onnxruntime.dll`，避免误绑 `System32` 旧版 `DirectML.dll`）：

1. **`DirectML.dll` 与 `onnxruntime.dll`**（DirectML 1.15.4+ / ONNX Runtime DirectML 1.24.4+）：
   - 环境变量 `VEYRA_AMD_VFG_RUNTIME`（若为绝对路径）
   - `<应用根>/runtime/amd-vfg/`
   - `<用户数据>/components/amd-vfg/`
   - 自动复用 RIFE 已下载的 `<用户数据>/components/rife/dml-1.15.4/`、`<用户数据>/components/rife/ort-1.24.4/`、`<用户数据>/components/rife/` 与 `<应用根>/runtime/rife/`
2. **`nvVFXVideoFrameGeneration.dll`**（未经修改的原件，仅作只读权重源）：
   - 环境变量 `VEYRA_AMD_VFG_RUNTIME`
   - `<应用根>/runtime/amd-vfg/` 或 `<用户数据>/components/amd-vfg/`
   - `VfgBackend::runtimeDirectory()`（`VEYRA_VFG_RUNTIME`、`runtime/vfg/`、`runtime/nvidia-vfg/`）

---

## 4. 验证记录与未测硬件边界（2026-12-02）

- **分支与隔离目录**：
  - 源码工作树：`E:/项目/Veyra/worktrees/antigravity-amd-vfg-20261202`（分支 `antigravity/amd-vfg-20261202`，基线本地 `main` `764bcc6e`；未合并 `main`、未推送远端）。
  - 独立构建目录：`E:/项目/Veyra/build/antigravity-amd-vfg-20261202`（MSVC 14.44 + Ninja + Qt 6.8.3 + DXC，`chcp 65001`，并发 `-j 2`，`VEYRA_HAS_VFG_AMD_DML=1`）。
  - 私有运行暂存：`E:/项目/Veyra/tests/antigravity-amd-vfg-20261202/app`（以 `tests/claude-release-prep-20261201/app` 硬链接为底，原子替换 `veyra_qml_ui.exe`、同步全部 152 个 `.dxil` 着色器 0 偏差，在 `runtime/amd-vfg/` 放置 `DirectML.dll` 1.15.4 + `onnxruntime.dll` 1.24.4 + `onnxruntime_providers_shared.dll`，复用既有 `runtime/nvidia-vfg/nvVFXVideoFrameGeneration.dll` 只读权重源）。
  - 独立算法上游仓库：`https://github.com/Likely7/NV-VFG-Turbo`（主分支 `792213e`）。
- **实机暴露并修复的驱动问题（AMD DRED PageFault 栈溢出）**：
  - 首次在真实 AMD Radeon (`0x1002`，驱动 `32.0.21042.62`) 上编译 DirectML 图时，`D3D12DeviceContext` 在建设备前全局强制开启 DRED `AutoBreadcrumbs + PageFault` 触发 `amdxc64.dll+0x156A0B` 栈溢出（`0xC00000FD`）。
  - 逐项二分实测确认根因仅在 `PageFault FORCED_ON`：`src/gfx/D3D12DeviceContext.cpp` 改为在选定显卡后、调用 `D3D12CreateDevice` 前配置 DRED——**NVIDIA (`0x10DE`) 与 Intel (`0x8086`) 维持 `AutoBreadcrumbs=ON + PageFault=ON`（完全不变）**，**AMD (`0x1002`) 保留 `AutoBreadcrumbs=ON`、仅关闭 `PageFault`**。修复后即便开启 D3D12 调试层亦 0 崩溃、0 验证错误。
- **构建与测试结果**（本机：NVIDIA GeForce RTX 5070 `0x10DE` + AMD Radeon(TM) Graphics 2-CU RDNA2 核显 `0x1002`）：
  1. **着色器与编译**：5 个新 DXC (`cs_6_0`) HLSL 着色器、`veyra_pipeline`、`veyra_qml_ui` 及全部测试目标 0 错误编过。
  2. **契约与单元回归（全部 0 失败）**：
     - `veyra_effect_availability_tests`：通过（`HardwareEffect::AmdVfg` 仅 AMD 通过，NVIDIA/Intel 拒绝；`HardwareEffect::Vfg` 仅 NVIDIA 通过）。
     - `veyra_vfg_settings_tests`：683/683 通过。
     - `veyra_effect_chain_tests`、`veyra_preset_library_tests`、`veyra_repair_contract_tests`、`veyra_adaptive_fg_multiplier_tests`、`veyra_ui_i18n_tests`、`veyra_ui_contract_tests`：全部通过。
     - `veyra_qml_rife_availability_tests`：11/11 通过。
     - `veyra_qml_quick_tests`：**338 passed / 0 failed / 1 skipped**。
     - `py -3.11 -X utf8 scripts/i18n/extract.py --check`：`entries=4466`，9 语缺失全为 0，占位符问题 0。
  3. **真实双卡 GPU 集成测试（D3D12 Debug Layer ON）**：
     - `veyra_vfg_amd_dml_tests`（`640x360 flow=384p`）：**67/67 通过**——真实 RTX 5070 被 `VfgAmdDmlBackend` 硬拒绝；真实 AMD Radeon 被原生 CUDA `VfgBackend` 拒绝；AMD Radeon 端到端 3X 缓存主干 + GPU 场景切换检测通过（`RGBA8` init `406 ms`，质心 `252.5 → 264.1 → 276.7 → 288.5`，`cutMAD=0.000`；`RGB10A2` HDR10 init `351 ms`，质心相同，`cutMAD=0.000`）。
     - `veyra_vfg_amd_dml_tests`（`1280x720 flow=480p`，`pad=864x480`）：**67/67 通过**（`RGBA8` init `621 ms` / `RGB10A2` init `357 ms`，质心 `505.5 → 517.3 → 529.6 → 541.5`，`cutMAD=0.000`）。
     - `veyra_vfg_gpu_tests`（RTX 5070，`1280x720`）：**通过（EXIT=0）**，确认原生 NVIDIA CUDA VFG 零退化。
  4. **真实 `veyra_qml_ui.exe` 私有暂存端到端验证（11/11 通过）**：
     - **RTX 5070（默认显卡）**：UI 能力 `vfg.available=true`、`amdvfg.available=false`（提示“仅限 AMD 显卡（NVIDIA 显卡请直接使用原生 NVIDIA VFG）”）；原生 CUDA VFG 高档 2X 播放 720p 实测中位 `60 fps`（`fgActive=true`）；尝试切换到 `amdvfg` 被立即拦截并保持在原生 `vfg`，0 错误退出（`rc=0`）。
     - **AMD Radeon 核显（通过正式偏好 `monitorGpu="1002:13c0:88771043"` + `computeOnMonitorGpu=true` 选择）**：UI 能力 `amdvfg.available=true`、`vfg.available=false`；`EnhanceGraph` 自动从 `runtime/amd-vfg/` 加载 DirectML/ORT 并只读复用 `runtime/nvidia-vfg/nvVFXVideoFrameGeneration.dll`，`1238 ms` 初始化就绪（`1280x720 flow=384p pad=704x384 2X`），真实播放中位 `10 fps`（2-CU 核显受限算力下稳定跑通 `fgActive=true, backend="amdvfg"`），日志 0 `[ERROR]`，正常退出（`rc=0`）。
- **未测范围与诚实边界**：
  - 本机 AMD 侧仅为 2-CU RDNA2 核显，**尚未在 AMD RX 7000 / RX 9000 独显上实测 1080p/4K 实时帧率、显存占用与 30 分钟长跑稳定性**。
  - 尚未在真实实体采集卡输入或 RIFE 运行库共存下载流程下实测 `amdvfg` 与其他效果组合。
  - 当前按既有项目规则，**不在仓库与发行包中夹带 `nvVFXVideoFrameGeneration.dll`、`DirectML.dll` 或 `onnxruntime.dll`**；发行/按需下载清单需另行评审与授权。
