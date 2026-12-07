# GameSub 原生识别开发入口

2.2.2 的宿主仍使用原 VASR 协议、播放时钟和离线字幕资源。此目录构建两个独立的 C++20 动态库；当前不是独立的 gamesub-core.exe。关闭播放器以外的测试进程不会改动玩家数据。

- **兼容检索**（gamesub_compat）：直接读取旧倒排数组，生成与旧算法等价的偏移及独立命中。Windows 将 DLL 放在 GameSub/app/gamesub 下即可用于候选热路径。没有 DLL 的旧包可继续运行。
- **流式检索**（gs_stream_native）：只处理新采样，使用连续音频的绝对采样网格、有限前瞻的短/长峰对、滚动偏移投票和有界候选。GSSTRM02 索引必须由同一提取器从参考音频重建。运行时不读取参考原声。
- **NPC 原库检索**（gamesub_compat 内的 NPC API）：NPC 的 `landmark` 资源默认通过 C++ 直接只读查询现有 SQLite 指纹库，完成全库和对话范围内的偏移投票、当前声音的定向命中查询，以及峰值裁剪和峰对计算。SQLite 使用 CPython 随包运行库；无需新增 NPC 指纹索引。FFT、重采样仍用 NumPy/SciPy，最终候选判断、双观测、对话跟踪及字幕时轴仍由原宿主管理。旧 DLL 未提供 NPC API 时保留原库路径；已加载的新 API 执行出错时报告错误。独立声道与中混音查询不变，歌曲和警频不使用此 SQLite 接口。

NPC 原生路径在精准模式首次取得真实录音锚点前，可每 125 ms 增加一次全库检查。额外查库使用独立、有界队列和自己的只读库连接，不占普通匹配队列；额外窗口必须通过原有强确认（全库身份/位置、竞争候选、当前音量和新鲜声音支持）。结果回到原匹配线程重新核验当前声音，早于或等于已处理普通窗口的结果及旧代结果不接受。失败不计入普通连续确认、不重置候选、不发布字幕。普通匹配参数和查询节拍保留，首次真实锚点后取消额外检查。补全模式沿用原路径；单独启用 NPC 时采集节拍也提供 125 ms 窗口。

首次锚点之前，混音中无关声音的指纹可能压低目标命中占比。全库身份和位置明确、没有声道歧义且领先竞争候选至少 2 倍时，可补充现有参考谱峰核验：同一句录音在当前位置与故意错开的时间位置比较，排除稳定背景峰；另要求至少 `max(12,min_votes+3)` 个目标指纹、最新命中不超过 200 ms，以及与候选一致的时间位置。原占比门槛保留，此分支提供另一项必须单独通过的参考声音证明。普通首次窗口和额外检查共用此规则；同一 PCM、时刻和候选的证明只计算一次，reset 后失效，首次锚点之后不改变原准入。它不是参考指纹召回率，也不累计重叠弱窗口或启用推测式显示。

NPC 也支持将原 SQLite 的全部指纹无损转换为按哈希分组的 `packed32` 数组。`fingerprints.sqlite` 保留其他元数据，`meta.npc_postings` 声明相邻的 `npc.postings.index.json`；四个 `npc.postings.*` 文件与元数据必须一起替换。现有 `resources.json` 自动识别该声明，无需修改配置。C++ 的可选 `gs_npc_open_index` 接口直接借用只读映射数组，保留原全库/局部查询的热哈希门槛、顺序、偏移投票和新鲜声音核验；旧 SQLite 接口仍可用。已知录音的参考行按下述两条录音缓存读取，无需另附完整反向索引。转换工具在 GTA6Sub 项目的 `scripts/compact_npc_library.py`：先在新目录生成，再逐条解码核对全部指纹、比较其他元数据，并检查原库没有变化；工具不改写安装目录。

在 x64 C++ 开发终端，从仓库根目录执行：

```powershell
cmake -S scripts/gamesub/native -B build/gamesub-native -A x64
cmake --build build/gamesub-native --config Release --parallel 2
ctest --test-dir build/gamesub-native -C Release --output-on-failure
cmake --install build/gamesub-native --config Release --prefix build/gamesub-native-dlls
```

打包脚本 stage_runtime.py 可用 --native-dir 读取安装目录中的两个 DLL。开发时也可显式指定 GAMESUB_COMPAT_LIBRARY、GAMESUB_STREAM_NATIVE_DLL 的绝对路径。

在集成此代码并随包提供 gamesub_compat.dll 的 Windows 测试版中，默认走独立进程的快速发现，DCT、Tracker 与字幕仍归原 worker 所有。GAMESUB_GROUPED_COMPAT=1 可在测试中对照同进程的旧库分组发现，=0 可回退至原发现调度；每路警频索引独立过滤热哈希，但基础查询与增强补查各自在三库间共用特征。快速发现和增强补查有独立的执行队列，已有候选在新 PCM 到来时可以独立续验。电台节目、播客、歌曲保留各自的候选及字幕语义，路人 NPC 独立追踪。

新规则的离线建库及测试入口：

```text
python scripts/gamesub/build_stream_police.py --resources <resources.json> --references <原声资产目录> --output <新文件.bin>
python scripts/gamesub/replay_grouped_worker.py --module-root <包含gamesub的目录> --resources <resources.json> --audio <实录.wav> --expected-id <只用于结果断言的ID> --output <报告.json>
```

建库工具也支持用 --bank RESOURCE BANK 构建整银行子集。试验时将 GAMESUB_STREAM_INDEX 指向 bin；它旁边的 .bindings.json 绑定原始资源修订。程序比较索引里的全部录音 ID，只有完整资源可以替换对应旧库。回放工具的 --evaluate-stream-catalog 是显式的子集实验选项，结果写出准确库规模，不用于玩家配置或全库验收。

测试：scripts/gamesub/tests 测宿主侧车、状态和绑定，native/stream/test_stream_native.py 测库与 Python 接口，test_rolling_votes.cpp 独立逐窗重算对照。运行时的 200 ms 是单次验证提交预算；不能据此延长声音有效期或让同一个窗口提供两次确认。完整玩家资源、Windows 实时回放和 HUD 显示应分别验收。

经测试的 2.2.2 完整包叠加补丁含两个启动入口。Veyra.exe 默认每 125 ms 用四个频谱起点检查三个警频库。若要减少 CPU 用量，退出播放器，再用随补丁的「启动Veyra-标准警频检索.cmd」启动；它为当次进程设置 GAMESUB_POLICE_FAST_SCAN=0，恢复 250 ms 和两个起点。验证器没有放宽相关度、时效或双观测规则；早于原节拍的重复提案，必须有新尾部的定向验证，或在原候选的实际新尾部有至少两个不同的匹配终点。路人、歌曲与节目的资源查询间隔不变。相同音频视图和规则可以共用，但不同相位仍有计算成本。

### 歌曲和电台的全时长流式检索（实验）

在 2.2.2 源码中，`GAMESUB_BROADCAST_STREAM_INDEX` 指向包含 `music` 和 `radio` 的 GSSTRM02 及其相邻的 `.bindings.json` 时，两个通道共用单路中混音的连续重采样、指纹提取和同一窗口的候选列表。每个资源分别与原有指纹核验 ID 和录音位置，并保留独立的确认状态。歌曲用原音乐时钟定位歌词；电台口播、新闻、节目和播客用原字幕时轴。广播类的初搜、核验、续验和切换检测均只使用中混音，未配置流式索引或索引不可用时的原检索路径同样如此。采集端保留原始多声道，NPC 和警频继续独立查询各声道及混音；NPC 不读取这个开关。

`build_stream_music.py` 按 `--resource-id music|radio` 分别从完整源录音建库；`merge_broadcast_indices.py --music music-full.bin --radio radio-full.bin --output broadcast-full.bin` 合并排序过的指纹，不重新提取。每个资源单独保留音频版本及全部 ID／时长的绑定。两库的得票不相加，同首歌的两个不同位置互为竞争候选。只有尚无有效位置时才申请共享流式候选。锁定后，更新、换歌、跳段以及静音均由原引擎按原查询节拍处理；两个节目通道都已锁定时不再请求新的流式指纹。

### 已知录音的参考指纹读取

全长紧凑库在继续核对一条已知录音时，缺省只在首次需要时从原倒排取出它的完整参考指纹；同一个打开的库最多保留最近两条录音，再按指定时间范围查找。缓存的是原始参考行，不是“当前在播什么”的判断。无须录音从零开始、重写歌词或每95秒重新匹配。识别未知内容的首轮仍从按哈希倒排查候选。

如需避免第一次转置的耗时，完整、按metadata SHA绑定的库可在候选索引的同目录放置对应的 `postings.by-track-<metadata_sha256>.{index.json,offsets.npy,packed.npy}`。构建入口在GTA6Sub项目的 `scripts/build_long_track_postings.py`。v2分段存储全长绝对帧位置；v1短对白侧文件仍按原方式读。字幕版号或文件名相近不能替代资源绑定。静态补充文件不兼容时，完整库仍可从原始倒排按需读取。
