# 警用波形模板资源

警用候选检索仍使用现有指纹索引。第二道波形复核可以读取本地 DCT 模板，运行时不需要 AWC 原声、Opus 解码器或网络服务。模板只替换参考表示；候选门槛、时间对齐、两次确认和新进入片段检查保持原逻辑。

每套库的模板包含三份文件：

- `templates.json`：资源 ID、音频版本、指纹参数、采样率、预滤波版本和完整条数。
- `entries.npy`：按原指纹库 `tracks.n` 定位的 64 bit 字节偏移与 32 bit 长度。
- `packets.bin`：连续存储的独立 DCT 模板包。

资源条目使用 `templates` 字段，例如：

```json
{
  "id": "police_dispatch",
  "backend": "police_target",
  "database": "police/dispatch.fingerprints.sqlite",
  "index": "police/dispatch.postings.index.json",
  "templates": "police/dispatch.dct.templates.json",
  "spectral_templates": "police/dispatch.spectral.templates.json",
  "config": "police/dispatch.engine.json",
  "subtitles": {"default": "police/dispatch.subtitles.zh-Hans.sqlite"}
}
```

`templates` 与旧的 `references` 字段互斥。旧原声模式保留给建库和独立核查；选中模板模式后，不会因缺失模板而回退原声。版本、索引或模板数据不完整时，该资源报告错误。警员库和补充电台库分别使用 `officers.` 和 `supplement.` 文件名前缀，并与各自的指纹库版本绑定。

### 短播报的二次频谱补查

`spectral_templates` 只可与本地 DCT `templates` 一起使用。第一次确认仍通过现有指纹检索和 DCT 波形复核；已有候选不足 2 秒、且本次 DCT 未能定向复核时，才在原预测偏移附近验证二值频谱。补查必须在新进入的音频中找到足够的完整频谱帧，不改变首次候选检索、原 DCT 判定或已有切换规则。旧清单不写 `spectral_templates` 时照常只使用 DCT。

频谱库只包含不足 2 秒的原声对应的特征，按原 `tracks.n` 使用稀疏索引。它与同资源的音频版本、指纹参数和短音频编号绑定。配置了此字段但文件缺失或版本不符时，资源加载会报错；不会联网或读取原声。

准备模板时，使用包含原始 `references` 路径的开发资源清单：

```sh
python scripts/gamesub/build_police_templates.py \
  --resources /path/to/source-audio-resources.json \
  --output /path/to/template-banks \
  --workers 2
```

用同一份开发资源清单生成频谱补查库（Veyra 源码中的两个脚本位于 `scripts/gamesub/`）：

```sh
python scripts/gamesub/build_police_spectral_templates.py \
  --resources /path/to/source-audio-resources.json \
  --output /path/to/spectral-template-banks \
  --workers 2
```

把生成好的模板路径填入组包用的清单，去掉 `references`，然后运行 `python scripts/stage_gamesub_resources.py --resources /path/to/source-resources.json --output /path/to/GameSub`。Veyra 源码中的脚本位于 `scripts/gamesub/`，也可以在组装运行时时向 `stage_runtime.py` 传入 `--resources`。成品将各类资源直接放在 `GameSub/police`、`GameSub/music`、`GameSub/npc`、`GameSub/radio`，路径没有日期层。`resources.json` 保留数据版本。DCT 和频谱分别用 `dispatch.dct.*`、`dispatch.spectral.*` 等同前缀的三份文件，指纹索引和字幕库按原数据复制。

编码先应用 11025 Hz、300–3500 Hz 四阶带通和原有瞬态增强。不足 2 秒的原声使用 176 点 DCT 块、全系数、4 bit 量化；其他原声使用 352 点块、最大两个系数、4 bit 量化。与已完成实录实验的包字节完全一致。客户端只按需逆变换参考，并标记为已滤波，避免再次滤波。

生成器保留分片进度，同一命令可以恢复中断的准备工作。每条模板在写入前解码校验；最终条数和偏移索引核对通过后才写入 `templates.json`。完整资源的三份最终文件供客户端部署，`part-*` 是可恢复的准备产物，不随客户端分发。

2.2.2 与 2.2.3 共用同一模板格式和数据。两版各自保留原有播放器、音乐、NPC、HUD 与偏好行为，仅同步本地模板读库模块、资源字段和波形参考识别。现有 EXE、发行 ZIP 和播放器安装目录不会由源码合并自动更新。
