# Veyra GameSub Edition（基于 v2.2.2）

[2.2.2-GameSub.2 Windows x64 便携版](https://github.com/liusihang/Veyra-GameSub/releases/tag/v2.2.2-GameSub.2)：解压后，把单独维护的字幕库放到 `GameSub/library.sqlite`，再运行 `veyra_qml_ui.exe`。

本版改进了路人对白盖过电台时的识别：已锁定节目时，用预计位置的原始指纹核对仍然可听见的声音；首次查找时，只有在常规匹配没有结果、也没有明显歧义时才追加查询。两种查询不合并票数。字幕库格式不变；未将实验性的多候选跨窗口识别加入此版本。

在「专业模式 → 字幕」或「设置 → 播放」打开 **电台/播客字幕**。初始关闭。打开后匹配 Veyra 播放或采集的音频，匹配状态或运行错误显示在开关旁。成功匹配时，画面优先显示译文；没有译文时显示原文。音频失锁或游戏内换台时，已显示的字幕播到本句结束；之后只显示当前仍有效的匹配结果。关闭字幕功能、暂停或切换/关闭播放器片源会立即清除字幕。

Veyra 主窗口在前台时，按 **Shift+F7** 开启字幕，再按一次关闭。全屏也可用，长按只切换一次。按键可在「设置 → 快捷键 → 电台/播客字幕」修改；若先前已把 Shift+F7 分配给别的操作，原设置保留，可在此另选。使用主机键鼠映射并锁定键鼠时，若要改键，请选带 F7–F10 的未占用组合，这些键会由 Veyra 接收。

字幕按 Veyra 计划播放音频的时刻显示。实时输入的自动估算补偿或手动音频偏移已经计入这条时间轴，不用再填进字幕偏移。「设置 → 播放」可以查看自动估算值，并单独微调电台/播客字幕时间（默认 0 毫秒，范围 −5000 到 +5000 毫秒；正值提前、负值延后）。显示可选中文优先（默认）、仅原文、双语；缺中文时显示原文。

电台节目、DJ、广告和新闻的每条字幕在主行前显示粉红色「电台:」；点播播客显示粉红色「播客:」。正文颜色不变，换行和双语副行不重复标记。Veyra 和 OBS 使用相同的标记规则。

同页的「电台/播客字幕大小」有小、中（默认）、大三档，按游戏画面缩放，在 1080p 对应 24、27、32 像素字号。「电台/播客字幕位置」可选上部、官方字幕上方和官方字幕下方（默认），均水平居中。样式参考 [PS5 游戏内字幕预览](https://howtovideogame.com/wp-content/uploads/2026/11/gta-6-subtitles-capture-2.webp)，使用浅色无衬线字、细暗描边、轻阴影和透明背景，不改变普通字幕轨道的样式。

上部从可见画面高度的 8% 起向下排；另外两档在官方默认字幕区的两侧排字，下方保留约 5% 的画面余量。Veyra 按画面缩放和裁剪更新位置，避开黑边和可见的播放控制条。这里按默认字幕区域留空，不识别实时画面；游戏内调大官方字幕时，可选上部。OBS 浏览器源跟随大小和位置；请把浏览器源铺在与游戏画面相同的位置和宽高比上。

GameSub 使用现有的原生字幕层和本地音频索引。打开时暂停 Veyra 的内置实时翻译，不改变实时翻译设置；关闭后恢复原有行为。内嵌和外部字幕继续独立显示。此版本不检查、下载或安装 Veyra 官方更新。

这个 Fork 提供 Veyra 接入和 [GameSub Python 后端](../scripts/gamesub/python/gamesub)源码。字幕、指纹库和游戏音频单独管理。GameSub 在运行时不需要语音识别或翻译模型。指纹提取使用 Dan Ellis 的 [audfprint](https://github.com/dpwe/audfprint/tree/cb03ba99feafd41b8874307f0f4e808a6ce34362) 的 STFT 与峰值分析器（[MIT 许可](../scripts/gamesub/python/gamesub/vendor/LICENSE-audfprint)）。

日常用 [GameSub Windows x64](https://github.com/liusihang/Veyra-GameSub/actions/workflows/windows-build.yml) 在 GitHub Actions 构建。可手动运行，`main` 的程序源码改动也会触发。构建成功后，运行页面的 **Artifacts → veyra-gamesub-win64-ci** 提供 Windows 便携 ZIP、SHA-256 和后端自检回执。解压到新目录、放入外部字幕库后直接双击 `veyra_qml_ui.exe`。CI 会检查补帧后端的编译配置、组件文件、RIFE 模型、字幕像素和音频到字幕的冒烟路径；实际显卡、采集卡与游戏画面需要实机验证。

便携 ZIP 随附 FSR 3.1 / FSR 4 ML、XeSS FG 与 RIFE 2×/3× 运行件，来源、文件和散列见 `FRAME-GENERATION.json`，许可证在 `licenses/frame-generation/`。AMD FRC 使用系统显卡驱动；ANR FG 可在应用内从原厂按需安装。CI 编译 NVIDIA DLSS/VFG 后端，NVIDIA 运行件可从 [Veyra 2.2.2 正式 NVIDIA 便携包](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.2) 加入个人副本：

```powershell
py -3.12 scripts/gamesub/stage_frame_generation.py local-nvidia --stage D:\Veyra-GameSub --donor D:\Downloads\Veyra-2.2.2-NVIDIA-win64-portable.zip
```

该命令校验官方 ZIP 的 SHA-256，只添加 DLSS 超分、DLSS 补帧和 VFG 所需的文件与许可，保留 CI 的程序、界面、着色器及字幕运行时。各后端的可用性仍取决于显卡、驱动和输出格式。

已有 Windows 构建、但未装入 GameSub 运行时的开发目录，可用 Python 3.12 和 `uv` 单独部署。以下路径是示例；先选一个没有 `GameSub/` 的构建目录：

```powershell
py -3.12 scripts/gamesub/stage_runtime.py --player-dir D:\veyra-build --cache D:\gamesub-runtime-cache --prepare
```

`--prepare` 下载嵌入式 Windows x64 Python 和固定版本的依赖；缓存已齐全时，可以省掉该参数。把兼容的 `library.sqlite` 放进新建的 `GameSub/`，再运行 `veyra_qml_ui.exe`。更新字幕时，退出播放器后只替换 `GameSub/library.sqlite`，程序和运行时继续使用原文件。

## 验证

Windows 构建入口仍为 `veyra_qml_ui`，GameSub 控制器随 `veyra_qml_bridge` 编译。构建并运行 `veyra_gamesub_host_tests` 检查字幕选择和播放状态规则，构建并运行 `veyra_update_checker_tests gameSubEditionDoesNotRequestOfficialUpdates` 检查禁用版无自动或手动请求。后一项使用本机 HTTP 夹具，不连接 GitHub。

无 Qt 的环境可验证纯 C++ 规则：

```sh
c++ -std=c++20 -Wall -Wextra -Iinclude tests/unit/GameSubSubtitlePolicyTests.cpp -o /path/to/test-output/gamesub-host-policy
/path/to/test-output/gamesub-host-policy
python3 -B scripts/i18n/extract.py --check
```

从仓库根目录可单独跑 Python 后端测试，无需字幕库、采集卡或构建 Veyra：

```sh
PYTHONPATH=scripts/gamesub/python uv run --no-project --python 3.12 --with-requirements scripts/gamesub/requirements.txt python -m unittest discover -s scripts/gamesub/tests -v
```

实际 Windows 冒烟使用私有配置目录启动，例如 `veyra_qml_ui.exe --data-dir <测试目录> --page pro <已知游戏音频的视频>`。请先保留普通字幕轨道，再启用 GameSub，观察本地匹配状态和译文。使用另一个只有原文的匹配样本检查回退；按暂停、切换只含无关音频的片源、停止和关闭开关分别检查清除，确认原有字幕轨照常显示。另用采集源确认专业模式字幕菜单仍可打开。缺运行时的测试包应在开关旁报告错误，应用本身仍可播放。

**HDMI capture build profile.** In a Windows x64 MSVC developer shell, stage the SDKs pinned by `scripts/ci/fetch-sdks.ps1` and call `scripts/gamesub/build.ps1` with the Qt, patched FFmpeg, libdovi, OpenSSL, libass and ORT/DirectML prefixes. Use `py -3.12 scripts/gamesub/stage_frame_generation.py cuda-headers --cache <cache> --output <cuda-headers>` and pass that output directory as `-CudaDriver` for VFG. This profile builds the DirectShow/WASAPI capture and local media player. Optional PS Remote Play, Moonlight and Xbox protocol backends are off; it does not use the optional Blackmagic proprietary DeckLink SDK. A DeckLink device with a standard DirectShow endpoint uses that endpoint. The matching unchanged virtual camera components may be taken from a SHA-256 verified v2.2.2 portable. The official installation and update trust roots are not used for private updates.
