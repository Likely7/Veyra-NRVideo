# 2.2.3 稳定化修复（2026-11-29，Claude）

- 分支：`claude/223-stabilize-20261129`，从 Antigravity 改造的 `06cac58c` 拉出；工作树 `worktrees/claude-223-stabilize-20261129`，构建 `build/claude-223-stabilize-20261129`，私有运行目录 `tests/claude-223-stabilize-20261129/app`。
- 依据：`reports/claude-antigravity-review-20261129/{REVIEW,RECTIFICATION,CODEX-HANDOFF}.md` 与 `reports/claude-stability-223-20261129/STABILITY-TEST.md`。用户要求“先全部修复，让当前版本回到相对稳定的状态”。
- 未合 main、未 push、未发版。每条修复单独提交，提交说明写明编号。

## 需要用户拍板的事项（未答复，按交接默认值处理）

| 编号 | 事项 | 本分支的处理 |
|---|---|---|
| U1 | 英伟达低延迟“开＋增强” | 删除，恢复 11-12（1cd2ff74）的行为和测试；存档值 2 读成“开”；“极速竞技”也不再开 Boost |
| U2 | 压缩 4K 片源的 1:1 RTX 视频超分修复（#357） | 保持 2.2.3 的删除，未改代码；更新说明需写清楚 |
| U3 | 自动去重帧对的补帧相位 | 恢复 11-13 的排除 |
| U4 | AMD NR 处理上限 | 恢复 1080p（含 RDNA3 协议尺寸检查与界面说明） |
| U5 | DRED 默认值 | 恢复始终开启 |
| U6 | 送显队列优先级 | 恢复默认普通 |
| U7 | GPU 优先级“自动” | 一律“高”；“实时”仅手动，满载时引擎自动退回“高”（见 P0-1） |
| — | 画面边缘修补默认开 | 未改；4K 下每张生成帧约 +0.5 ms，降档提示里已写明，可由用户决定默认值 |

## 修复清单

| 编号 | 提交 | 内容 |
|---|---|---|
| U1/B1 | df2b2e32 | 去掉“开＋增强”，NvidiaLowLatencyTests.h 与 2.2.2 一致 |
| U3/B2 | ce9d94e6 | 去重帧对不加补帧相位（保留 #401 的名义间隔） |
| U4/B4 | 26662e44、dafd6d70 | AMD NR 1080p；EffectAvailability/NrModelSettings/EffectChain/tst_nr_web_editor 断言恢复 2.2.2 |
| U5/B8 | 15b7b5d4 | DRED 始终开，删掉“下次启动才开”的标记文件 |
| U6/B7 | 31d884c2 | 送显队列默认普通优先级 |
| P0-4/A5 | c30699e2 | HDR 输出不在处理中途送显 |
| P0-5/A2 | ddc0751a | 采集卡补帧相位超预算即为 0（去掉 1.00–1.10 倍的保留） |
| P0-3/A3+A4 | 54c60e00 | GPU 等待不再喂看门狗/中途送显；删除 GPU 软恢复；新增 `VEYRA_TEST_SLOT_FENCE_STALL_MS` 注入 |
| build | 8da5f0dd | 修好被改造弄坏的 amd_nr_graph 与 remoteplay_profile 两个测试目标 |
| P0-1 | 5e181e8e | “自动”=高；新增引擎侧 GpuOverloadGuard：手动“实时”在持续超载 1 s 后退回“高”，连续 10 s 正常才恢复 |
| P0-2 | a59daeba、e8ce9edd、57f90d89 | 降档提示（状态栏、补帧面板）；满档成本保留；试探退避 8→16→32→64 s，超预算 2% 停止试探 |
| P0-6 | c6564d5e | 文件播放排进 GPU 的活最多一个源帧间隔 |
| P1/B5 | b6d7f3c8 | 恢复每 2 秒刷新功能可用性 |
| P1/B6 | 44f6f75c | 恢复影子显卡过滤；计数器名单由 GPU 采样线程带回，不占启动时间 |
| P3/D1 | a90e9403 | VFG CUDA 流恢复默认创建 |
| P3/D2 + i18n | 22eb692f | 词表检查缺译文就失败；补齐全部新文案和 SettingsPage:240 |
| P2/C1 | 99239c91 | 启动目录以版本记录为准；app\ 存在时切换失败不退回旧式激活；启动器端到端检查 |

## D4：2.2.3 改造改过的旧测试（相对 2.2.2）

| 测试 | 2.2.3 的改动 | 本分支处理 |
|---|---|---|
| NvidiaLowLatencyTests.h、tst_nvidia_low_latency.qml | 改成“开＋增强”可用 | 恢复 2.2.2（U1）；采集延迟策略的新测试保留 |
| EffectAvailabilityTests、NrModelSettingsTests、EffectChainTests（AMD 尺寸）、tst_nr_web_editor.qml | 改成 AMD 1440p | 恢复 2.2.2（U4） |
| LiveGpuSchedulerTests（phaseAllowance） | 新增“1.05 倍平滑保留” | 改成“1.05 倍为 0”（P0-5）；2.2.2 原有断言不变 |
| LiveGpuSchedulerTests（FgCostSettling 常量） | 试探组数 4→3、最多翻倍 2→4（2/4/8/16/32 s） | 保留：更保守，与稳定化方向一致；仍请用户知悉 |
| EffectChainTests（1:1 RTX 视频超分） | 改成不做同尺寸修复（#357） | 保留，对应 U2 默认“保持删除”，待用户决定 |
| EffectChainTests（AMD 光流尺寸） | 改成只有 NR 用光流时跟随 NR 第一层 | 保留（Wave 1 的正确修复，与 11-28 交接一致） |
| tst_dedup_modes.qml | 去重模式文案改名（Wave 3） | 保留，界面文案属产品决定，请用户知悉 |
| tst_mask_editor.qml | 剔除编辑器默认展开状态 | 保留，请用户知悉 |
| NrCorrectionGpuTests、NrTemporalGpuTests | 跟随性能 NR 层着色器绑定变化 | 保留；D3 的客观画质对比未做 |

## 验证

完整报告与对照表：`reports/claude-223-stabilize-20261129/REPORT.md`，回执 `FINAL.json`，原始数据 `tests/claude-223-stabilize-20261129/runs/`。

- 构建：完整构建（2 并发）通过，含原本编不过的两个测试目标。
- 单元/契约：presentation_worker 278、repair_contract 390、effect_chain 593、effect_availability 83、nr_model_settings 46、live_timing 577、realtime_preview 57、preset_library 691、ui_contract、ui_i18n 等全部 0 失败；Qt Quick 309/0/1；词表 3889 条 0 缺失。
- 实机（RTX 5070，监测窗口空闲 320 帧）：
  - 4K 文件 VFG 高 3X 窗口（你卡死的场景）：2.2.2 监测窗口平均 17 帧、最长卡 1–1.9 s；修复版平均 295 帧、最长停顿 18.7 ms、桌面最长 11 ms，Veyra 自动改用 2X 并提示“VFG 高 3X 每对约 39.2 ms，超出 33.5 ms 预算，已自动改用 2X”。
  - 全屏同场景：平均 297 帧、最长 18.7 ms；手动“实时”：第 5 秒自动退回“高”，最长 31.4 ms。
  - 采集卡回放 4K 3X（手动实时）：第 2 秒退回“高”；试探一次（37.6 ms，超预算 2% 以上）后停止，60 秒每秒 59–60 帧；开播初始化时有一次 115.7 ms 停顿。
  - 文件接近满载（VFG 高+中 3X）：GPU 就绪 P95 中位 26.8 ms（帧间隔 33.5 ms）。
  - 长跑 4K NR + VFG 高 2X 120 s：0 错误，显存不涨，最长停顿 15.8 ms。
  - 热切换：停住采样点 26/72，与 2.2.2 相同；最长连续停住 10–14 s，2.2.2 这次 8 s（未达“不超过 2.2.2”）。
  - 看门狗注入：命令槽卡 9 s，第 8.06 s 写出转储，之后恢复。
- 启动器端到端：修复版 6/6，06cac58c 在“记录新版/app 旧版”场景跑了旧版。

## 没做或没验证的

- P0-2 第 4 条：2.2.3 的 4K 3X 每对比 2.2.2 贵约 0.35 ms，来源没有逐波次二分，未优化。
- P0-3：没有做 D3D12 调试层下 2 分钟 4K NR + VFG 3X 的 0 报错验证（需要调试层构建）；栅栏超时（>10 s）后的失败路径沿用 2.2.2，未新增注入。
- P2：更新器只做了启动器布局端到端检查（假播放器 6 个场景）。真实 2.2.2→2.2.3 升级、2.2.3→2.2.4 签名更新包的原子切换、切换时文件被占用、启动器自我替换都需要签名的更新包和正式打包脚本，本次没有跑。
- P3/D3：性能 NR 层（Oklab 新算法）的客观对比（三段素材的平均 ΔE、亮度直方图、HDR）没有做。
- RECTIFICATION 第三节的性能重测（开 QML 缓存、同优先级、交替 3 次、CPU 斜率）没有做；本次只验稳定性。
- 30 分钟长跑、真实采集卡、其他显卡（AMD/Intel/30/40 系）都没有测；所有实机数据来自本机 RTX 5070、320 Hz HDR/VRR 屏，后台开着 UU 远程。
- U2（1:1 RTX 视频超分修复删除）、画面边缘修补默认开，仍待用户决定。
