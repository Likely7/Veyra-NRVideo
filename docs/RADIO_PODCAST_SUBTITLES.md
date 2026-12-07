# 电台／播客字幕（可选）

Veyra 可以用本地音频指纹识别一段已知录音，从对应的播放位置显示预制字幕。适用于采集卡和本地视频，不要求读游戏内存，也不需要在线转录或翻译。默认关闭。未安装运行时和字幕库时，播放器仍可正常使用。

## 安装与更新

在 Windows 上准备 Python 3.12 和 uv，退出 Veyra，在源码目录运行：

```powershell
py -3.12 scripts/gamesub/stage_runtime.py --prepare --player-dir "D:\Veyra" --cache "D:\Veyra-deps\GameSub"
```

对使用 `Veyra.exe` 启动的便携安装，支持 `app/` 与 `versions/<ver>/` 布局；传入含 `portable-package.txt` 的根目录或可执行文件目录。普通构建传入含 `veyra_qml_ui.exe` 的目录。脚本只首次下载固定版本的 Windows Python 和依赖，生成独立的 `GameSub` 文件夹，不覆盖已有内容。将兼容的数据库放入该文件夹，与 `engine.json` 相邻，支持以下文件名：

| 文件名 | 字幕库 |
| --- | --- |
| `Radio_library_CHS.sqlite` | 简体中文 |
| `Radio_library_CHT.sqlite` | 繁体中文 |
| `library.sqlite` | 兼容旧版命名 |

繁体中文界面优先使用 `Radio_library_CHT.sqlite`，其他界面优先使用 `Radio_library_CHS.sqlite`。首选文件不存在时，先尝试 `library.sqlite`，再尝试另一种中文库；只安装其中一个文件即可使用。三者同时存在时只加载一份，不合并字幕或指纹。切换简繁界面会清除旧字幕、重启识别器并重新选库，无需重启 Veyra；实际使用的文件名写入日志。文件名只用于选库，不转换字幕文字，也不改变数据库格式；损坏或不兼容的首选库仍会报错，不会悄悄改用另一份。

更新字幕时关闭播放器、单独替换对应数据库，文件不必改名。便携安装切换播放器版本时仍使用根目录下的同一份库。

本分支基于官方 Veyra 2.2.4，保留多资源清单、音乐歌词、NPC、警频 HUD 和录制叠加。存在 `resources.json` 时优先使用多资源配置，见 [多资源部署](../scripts/gamesub/MULTI_RESOURCES.md)。便携根目录 `GameSub/` 中的用户资源优先；没有用户资源时可使用 `app/GameSub/` 的随包资源。在「设置 → 游戏字幕增强」可打开实际资源目录。

官方 2.2.4 的打包接口同样可用：`--include-gtavi-db` 下载、核验并组装固定发行的简繁电台库，`--in-dir` 供发行组装脚本直接写入指定 stage。现有 `--resources`、`--compact-resources` 及 Opus 部署参数继续有效。部署脚本仍拒绝覆盖已存在的 `GameSub`。

## 使用

在「专业模式 → 字幕」或「设置 → 游戏字幕增强」启用；窗口在前台时也可按 **Shift+F7**。可以选择中文优先、仅原文或双语，调整字号与位置，并微调同步偏移（正值提前）。显示时钟使用 Veyra 已补偿的音频播放时间。启用期间让出内置实时翻译的显示位置，不改其设置；关闭或启动失败后恢复原有行为。普通字幕轨保持独立。

识别器会重复比对采集窗口和索引中的频谱峰值。已锁定后跟踪预计播放位置；换台或临时听不清时允许当前句播到句末，没有新证据就不显示下一句。暂停、停止、跳转或换源立即清除旧句。OBS 的可选浏览器源为 `http://127.0.0.1:8765/`；设置 `GAMESUB_OBS_PORT=0` 可以禁用。识别不依赖网络或 GPU。

## 用自己的素材建立测试库

在播放器目录（分版本便携安装用根目录）执行以下命令。第一条导入你有权使用的录音并建立库；第二条导入同一录音对应的中文字幕（SRT 或 VTT）。这里的 `demo` 只要在两条命令中保持一致即可。源码与测试不含游戏录音、字幕或指纹数据库。

```powershell
.\GameSub\runtime\python.exe -m gamesub --db GameSub/library.sqlite --config GameSub/engine.json add example.wav --id demo --title Demo
.\GameSub\runtime\python.exe -m gamesub --db GameSub/library.sqlite --config GameSub/engine.json cues demo example.zh.srt --role translation
```

## 开发验证

从源码根目录运行后端测试和翻译检查：

```powershell
$env:PYTHONPATH = ((Resolve-Path scripts/gamesub/python).Path, (Resolve-Path scripts/gamesub).Path, (Resolve-Path .).Path) -join ";"
uv run --no-project --python 3.12 --with-requirements scripts/gamesub/requirements.txt python -m unittest discover -s scripts/gamesub/tests -v
py -3 -B scripts/i18n/extract.py --check
```

按上游的 Windows 构建流程编译 `veyra_qml_ui`、`veyra_gamesub_host_tests` 和 `veyra_subtitle_overlay_tests`。在仅用于测试、无用户数据库的平铺播放器目录中部署运行时，先运行两个原生测试，再执行：

```powershell
D:\test-player\GameSub\runtime\python.exe scripts/gamesub/ci_smoke.py --stage D:\test-player --work D:\new-smoke-output
```

冒烟测试会生成短音频和临时库，以真实播放器回放、验证字幕、暂停清除以及缺库时关闭功能，并清除临时库。它不需要游戏、网络、采集卡或真实用户资料。
