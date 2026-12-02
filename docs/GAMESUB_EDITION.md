# Veyra GameSub Edition（基于 v2.2.2）

在「专业模式 → 字幕」或「设置 → 播放」打开 **GameSub 游戏字幕**。初始关闭。打开后匹配 Veyra 播放或采集的音频，匹配状态或运行错误显示在开关旁。成功匹配时，画面优先显示译文；没有译文时显示原文。关闭 GameSub、丢锁、暂停或切换/关闭片源均会清除 GameSub 字幕。

Veyra 主窗口在前台时，按 **Shift+F7** 启动 GameSub，再按一次关闭。全屏也可用，长按只切换一次。按键可在「设置 → 快捷键 → GameSub 游戏字幕」修改；若先前已把 Shift+F7 分配给别的操作，原设置保留，可在此另选。使用主机键鼠映射并锁定键鼠时，若要改键，请选带 F7–F10 的未占用组合，这些键会由 Veyra 接收。

「设置 → 播放」还可以调节 GameSub 字幕时间和显示方式。时间默认 0 毫秒，范围 −5000 到 +5000 毫秒；正值让字幕提前，负值让字幕延后。可拖动滑块、双击输入整数或恢复为 0。显示可选中文优先（默认）、仅原文、双语；缺中文时显示原文。这两项只作用于 GameSub。

同页的「GameSub 字幕大小」有小、中（默认）、大三档，按游戏画面缩放，在 1080p 对应 24、30、38 像素字号。「GameSub 字幕位置」有上方和下方（默认），均水平居中。样式参考 [PS5 游戏内字幕预览](https://howtovideogame.com/wp-content/uploads/2026/11/gta-6-subtitles-capture-2.webp)，使用浅色无衬线字、细暗描边、轻阴影和透明背景，不改变普通字幕轨道的样式。

上方模式从可见画面高度的 8% 起向下排；下方模式以 70% 为下边界，多行向上排。最底部 30% 保留给游戏自身对白；字形、描边和阴影都限制在所选区域内。位置根据画面而非播放器外框计算，避开黑边和可见的播放控制条。此处是固定留白，不读取游戏内当前字幕；若某种 HUD 布局把原字幕移得更高，可以选上方。Veyra 驱动的本机 OBS 浏览器源跟随这两项设置；将浏览器源铺在与游戏画面相同的位置和宽高比上。

GameSub 使用现有的原生字幕层和本地音频索引。打开时暂停 Veyra 的内置实时翻译，不改变实时翻译设置；关闭后恢复原有行为。内嵌和外部字幕继续独立显示。此版本不检查、下载或安装 Veyra 官方更新。

部署时在 `veyra_qml_ui.exe` 所在目录旁放置 `GameSub/`，其中包括 `runtime/python.exe`、可导入的 `gamesub` 模块及依赖、`engine.json` 和 `library.sqlite`。运行 Veyra 不需要联网下载 GameSub 模型。

## 验证

Windows 构建入口仍为 `veyra_qml_ui`，GameSub 控制器随 `veyra_qml_bridge` 编译。构建并运行 `veyra_gamesub_host_tests` 检查字幕选择和播放状态规则，构建并运行 `veyra_update_checker_tests gameSubEditionDoesNotRequestOfficialUpdates` 检查禁用版无自动或手动请求。后一项使用本机 HTTP 夹具，不连接 GitHub。

无 Qt 的环境可验证纯 C++ 规则：

```sh
c++ -std=c++20 -Wall -Wextra -Iinclude tests/unit/GameSubSubtitlePolicyTests.cpp -o /path/to/test-output/gamesub-host-policy
/path/to/test-output/gamesub-host-policy
python3 -B scripts/i18n/extract.py --check
```

实际 Windows 冒烟使用私有配置目录启动，例如 `veyra_qml_ui.exe --data-dir <测试目录> --page pro <已知游戏音频的视频>`。请先保留普通字幕轨道，再启用 GameSub，观察本地匹配状态和译文。使用另一个只有原文的匹配样本检查回退；按暂停、切换只含无关音频的片源、停止和关闭开关分别检查清除，确认原有字幕轨照常显示。另用采集源确认专业模式字幕菜单仍可打开。缺运行时的测试包应在开关旁报告错误，应用本身仍可播放。

**HDMI capture build profile.** In a Windows x64 MSVC developer shell, stage the SDKs pinned by the upstream `scripts/ci/fetch-sdks.ps1` and call `scripts/gamesub/build.ps1` with the Qt, patched FFmpeg, libdovi, OpenSSL, libass and ORT/DirectML prefixes. This profile builds the DirectShow/WASAPI capture and local media player. Optional PS Remote Play, Moonlight and Xbox protocol backends are off; it does not use the optional Blackmagic proprietary DeckLink SDK. A DeckLink device with a standard DirectShow endpoint uses that endpoint. The matching unchanged virtual camera components may be taken from a SHA-256 verified v2.2.2 portable. The official installation and update trust roots are not used for private updates.
