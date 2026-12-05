# 维护中的版本分支

仓库：[liusihang/Veyra-LocalizationPlus](https://github.com/liusihang/Veyra-LocalizationPlus)。本目录为 **2.2.3**。

| 版本 | 分支 |
| --- | --- |
| 2.2.2 | [codex/veyra-2.2.2](https://github.com/liusihang/Veyra-LocalizationPlus/tree/codex/veyra-2.2.2) |
| 2.2.3 | [codex/veyra-2.2.3](https://github.com/liusihang/Veyra-LocalizationPlus/tree/codex/veyra-2.2.3) |

两个分支各自沿用对应版本历史，保留该版本的播放器、图形后端与 GameSub 接入。后续按版本切换到对应分支维护。此前的开发分支和已有发行标签保留。

本次整理包含已完成的歌词改进、NPC 时间修正、离线警用波形模板及短播报频谱补查支持。模板说明见 [POLICE_WAVEFORM_TEMPLATES.md](POLICE_WAVEFORM_TEMPLATES.md)。指纹库、字幕库、音频、模板二进制、运行库及本机缓存继续单独维护，不纳入源码 Git。

本次只整理与推送源码，不编译播放器、创建版本标签或发布发行包。整理提交带 `[skip ci]`，不触发 push 构建。

后端测试从仓库根目录运行。macOS/Linux：

```sh
PYTHONPATH=scripts/gamesub/python:scripts/gamesub python -m unittest discover -s scripts/gamesub/tests -v
```

Windows 使用分号分隔这两个 PYTHONPATH 路径。资源分包工具 `scripts/split_resource_pack.py` 与测试夹具均已保存在各版本分支内。
