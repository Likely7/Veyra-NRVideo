# 电台／播客字幕

Veyra 使用本地音频指纹识别已知录音，从对应的播放位置显示预制精校字幕。适用于采集卡和本地视频，不要求读游戏内存，也不需要在线转录或翻译。默认关闭；开启即可直接匹配随包附带的字幕库。

## 随包内置与独立更新

正式发行版（便携 ZIP 与安装程序）默认在 `app/GameSub` 内附带嵌入式 Python 3.12 运行时、识别脚本以及简体/繁体双语字幕库（`Radio_library_CHS.sqlite` 与 `Radio_library_CHT.sqlite`，来源 [GTAVI-Radio-ZH](https://github.com/liusihang/GTAVI-Radio-ZH)），开箱即用。

如需从源码手动部署到独立目录（含可选自带 GTA VI 简繁字幕库），在 Windows 上准备 Python 3.12 和 uv，退出 Veyra，在源码目录运行：

```powershell
py -3.12 scripts/gamesub/stage_runtime.py --prepare --include-gtavi-db --player-dir "D:\Veyra" --cache "D:\Veyra-deps\GameSub"
```

对使用 `Veyra.exe` 启动的分版本便携安装，支持新版稳定布局 `app\` 与旧版 `versions\<ver>\`；传入根目录或可执行文件目录均可。程序运行时优先读取便携根目录 `GameSub/` 下的用户自定义字幕库（跨版本更新不丢失），未放置时自动使用随包内置的 `app/GameSub/` 字幕库。支持以下文件名：

| 文件名 | 字幕库 |
| --- | --- |
| `Radio_library_CHS.sqlite` | 简体中文 |
| `Radio_library_CHT.sqlite` | 繁体中文 |
| `library.sqlite` | 兼容旧版命名 |

繁体中文界面优先使用 `Radio_library_CHT.sqlite`，其他界面优先使用 `Radio_library_CHS.sqlite`。首选文件不存在时，先尝试 `library.sqlite`，再尝试另一种中文库；只安装其中一个文件即可使用。三者同时存在时只加载一份，不合并字幕或指纹。切换简繁界面会清除旧字幕、重启识别器并重新选库，无需重启 Veyra；实际使用的文件名写入日志。文件名只用于选库，不转换字幕文字，也不改变数据库格式；损坏或不兼容的首选库仍会报错，不会悄悄改用另一份。

更新字幕时关闭播放器，在便携根目录的 `GameSub/` 目录放入新版对应数据库即可覆盖内置库（也可直接在「设置 → 字幕与实时翻译 → 电台/播客字幕库目录」点「打开目录」）。

## 使用

在「极简/全屏播放条 → 字幕／更多操作」、「专业模式 → 字幕」、「字幕设置」或「设置 → 字幕与实时翻译」启用；窗口在前台时也可按 **Shift+F7**。可以选择中文优先、仅原文或双语，调整字号与位置，并微调同步偏移（正值提前）。显示时钟使用 Veyra 已补偿的音频播放时间。启用期间让出内置实时翻译的显示位置，不改其设置；关闭或启动失败后恢复原有行为。普通字幕轨保持独立。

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
$env:PYTHONPATH = (Resolve-Path scripts/gamesub/python).Path
uv run --no-project --python 3.12 --with-requirements scripts/gamesub/requirements.txt python -m unittest discover -s scripts/gamesub/tests -v
py -3 -B scripts/i18n/extract.py --check
```

按上游的 Windows 构建流程编译 `veyra_qml_ui`、`veyra_gamesub_host_tests` 和 `veyra_subtitle_overlay_tests`。在仅用于测试、无用户数据库的平铺播放器目录中部署运行时，先运行两个原生测试，再执行：

```powershell
D:\test-player\GameSub\runtime\python.exe scripts/gamesub/ci_smoke.py --stage D:\test-player --work D:\new-smoke-output
```

冒烟测试会生成短音频和临时库，以真实播放器回放、验证字幕、暂停清除以及缺库时关闭功能，并清除临时库。它不需要游戏、网络、采集卡或真实用户资料。
