# 维护中的版本分支

仓库：[liusihang/Veyra-LocalizationPlus](https://github.com/liusihang/Veyra-LocalizationPlus)。

| 版本 | 分支 |
| --- | --- |
| 2.2.4 + GameSub（当前主线） | [main](https://github.com/liusihang/Veyra-LocalizationPlus/tree/main) |
| 2.2.2（独立维护） | [codex/veyra-2.2.2](https://github.com/liusihang/Veyra-LocalizationPlus/tree/codex/veyra-2.2.2) |

当前源码状态与验证范围见[当前项目状态](CURRENT_STATUS.md)。旧 2.2.3 的提交历史已保存在主线中；需要查看当时的源码时，可打开[原维护分支的最后提交](https://github.com/liusihang/Veyra-LocalizationPlus/tree/09b1ab19ed2706c9dc1cd12fbd6c97d894551231)，或按[发行标签](https://github.com/liusihang/Veyra-LocalizationPlus/releases)查找已发布版本。

## 2026-12-05 版本整理记录

当时的版本整理包含已完成的歌词改进、NPC 时间修正、离线警用波形模板及短播报频谱补查支持。模板说明见 [POLICE_WAVEFORM_TEMPLATES.md](POLICE_WAVEFORM_TEMPLATES.md)。指纹库、字幕库、音频、模板二进制、运行库及本机缓存继续单独维护，不纳入源码 Git。

当时只整理与推送源码，不编译播放器、创建版本标签或发布发行包。整理提交带 `[skip ci]`，不触发 push 构建。

后端测试从仓库根目录运行。macOS/Linux：

```sh
PYTHONPATH=scripts/gamesub/python:scripts/gamesub python -m unittest discover -s scripts/gamesub/tests -v
```

Windows 使用分号分隔这两个 PYTHONPATH 路径。资源分包工具 `scripts/split_resource_pack.py` 与测试夹具均已保存在各版本分支内。
