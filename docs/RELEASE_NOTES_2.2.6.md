# Veyra 2.2.6

**已有 2.2.5 字幕版的用户无需重新下载字幕库。** 推荐在原版「设置 → 关于」检查更新，按提示更新并重启。新版标准包会在启动时自动修复原版字幕更新脚本。保留根目录的 `GameSub`，不要另装补丁。没有字幕库的标准版用户无需操作。

手动升级时，请将同显卡的标准便携 ZIP 解压到新目录，退出旧版后将整个 `GameSub` 文件夹复制到新 `Veyra.exe` 旁边，再启动。不要直接覆盖旧目录。已安装完整 2.2.6 字幕版、已打过补丁或使用自定义更新脚本的用户，现有脚本会保留。

本版汇总从 2.2.5 开始的修复与功能。重点是采集预览的补帧稳定性、长时间运行的内存占用，以及切换预设和重启后的设置恢复。

## 采集与补帧

- VFG 高档性能优化路径复用已准备好的 DirectML 计算图，减少重复提交开销，修复连续推理时队列引用持续积累的问题。初始化受阻时保留原有回退路径。
- 固定刷新、正常速度采集并使用 2× 性能优化版补帧时，改用最近几个接近标称周期的输入间隔判断持续负载。一次偏短的时间戳间隔不再轻易收紧随后两秒的补帧排程。实际插帧时刻与过期判断仍逐对计算。丝滑开关、画质档位、处理分辨率与倍率保持用户选择。
- 连续输入发生预览时钟校正时保留 NR 和补帧历史。实际断流、跳转或切源时仍会重置。空闲、暂停、采集驱动等待和重连退避期间可由控制操作唤醒，改善停止与切换响应。感谢 cachememoney 和 CodyKoInABox 的 #664、#627。
- 集成 BoldWinds 的 #675，适配 AMD VFG 原生 DirectML 与 FP16 计算路径，保留兼容回退。速度取决于显卡、档位和分辨率。
- 整合 Antigravity 的 NVIDIA 电源策略修复。启动时尝试为 Veyra 当前程序路径设置“最高性能优先”，减少部分机器的自动降频。保留已有手动覆盖，不改全局设置。该策略可能提高运行时功耗。启动前设置环境变量 `VEYRA_NO_NVIDIA_POWER_PROFILE=1` 可跳过。

## 采集卡、播放与画质

- 支持按名称保存、恢复、覆盖和删除采集配置。恢复时重新匹配设备和格式。隔离设备、格式与音频能力查询，修复选卡界面重建后点击失效和多卡重新排序的问题。对应 #670、#660 和 NanChen042 的 #594。
- 专业页增加输入编码、分辨率、帧率、原音轨格式、声道及音视频码率。切轨、重连或跳转后重新统计。采集卡按实际接收数据统计，预览尺寸按当前可见区域显示。对应 #426。
- 修复部分隔行 MPEG-2 硬解表面耗尽、首场重复、末场遗漏和场顺序偏移。改善本地 MPEG-PS 片尾时间戳及跳转后首个 AC-3 包被截断时的音频恢复。
- 按标记处理 YUY2、UYVY、YVYU 的居中色度位置。保留左对齐及未标记输入的兼容行为。感谢 CodyKoInABox 的 #630。
- 修复窗口拖动结束标记残留后，全屏缓冲仍停留在小窗口尺寸的问题。对应 #634。
- 修复 NR 防闪烁档位看似已切换、实际参数未生效的问题，校正多层历史和“保留纹理”采样。对应 #521。
- 整合 Antigravity 的固定 HUD 锁定和字幕防拖影修复。自动锁定范围收至四角，减少静止场景误锁、地图破损与字幕弹出时的闪烁。位于画面中部的固定元素不再享受同样的自动保护。对应 #604。
- VFG 高档 2× 开启固定 HUD 保护后，稳定四角的文字笔画，减少边框和标记拖到地图外的情况。识别到完整矩形边框后，小地图内部单独补帧，30 fps 输入可生成 60 fps 的转动效果。地图消失后重新判断，避免持续锁住左下角。快速旋转时个别图标仍可能变形，圆形和无边框地图尚未验证。
- 专业页和节点页的 HUD 自动锁定、准心/HUD 保护、动态 HUD 保护和游戏字幕防拖影加上 GTA6 前缀，已有配置与快捷操作保持不变。

## 预设与重启恢复

- 保存并恢复 VFG 中、高档处理分辨率和性能优化开关。修复完整预设、只保存补帧、默认启动预设与列表和节点模式切换时的丢失或互相覆盖。
- 补齐增强链、VSR 强度、NIS 锐度、光流、稳定器、补帧、音频同步与偏移、导出参数、录制 AQ 和 NR 调参窗口状态的保存。修正当前预设名称判断和导出队列实际使用的参数。
- 分别保存列表、节点运行值及草稿。只应用预设勾选的设置组，旧预设缺少的字段沿用当前值。保留旧格式文件，避免覆盖旧版数据。剪辑区间和所选音轨仍跟随当前文件。

## 录制、IPTV 与字幕

- 全屏录制时，中间的浮窗显示实际录制时长，支持点击暂停和继续。默认使用 F8 开始或停止。暂停期间手动录制时间冻结，音画接续到同一文件，播放和即时回放继续。浮窗不进入 Veyra 内置录制画面。
- 整合 Antigravity 的 IPTV 播放列表支持。导入本地或网络 M3U / M3U8、按组筛选、搜索频道、刷新或移除订阅，并可通过播放栏和 PgUp / PgDn 切台。识别 HLS 直播地址，保留按频道指定的请求头，保存时通过 Windows DPAPI 保护地址和请求头。
- 字幕完整包保留电台与播客、歌词、NPC 对话、警频四库，字幕更新器增加 2.2.6 宿主识别。标准包保留功能入口，不预装四库。

## 启动、更新与安装

- 移除开场音乐、相关选项和包内音乐资源，保留开场动画。对应 #671。
- 缩小 QML 启动缓存检查范围，仍能识别等长的代码变更。感谢 CodyKoInABox 的 #629。
- 兼容 2.2.2 和较新版便携更新布局，缩短部分 Qt 插件路径。覆盖清理仅处理能确认归属且内容未被替换的旧文件，保留第三方文件与用户修改。对应 #508、#607。
- 按显卡选择 NVIDIA 或 AMD。标准版可使用安装向导或免安装 ZIP。字幕版只提供免安装分卷。将同一显卡版本的所有分卷放在一起，从 `.zip.001` 开始解压，推荐使用 7-Zip。解压到新目录后运行根目录的 `Veyra.exe`，首次准备字幕库需要额外时间和磁盘空间。

## English summary

Upgrading from 2.2.5 RadioSub? Use Settings → About to update and restart. The refreshed standard build fixes the stock updater on launch and keeps your libraries. For a manual upgrade, extract the matching standard ZIP into a new folder, close Veyra, then copy the entire old `GameSub` folder next to the new `Veyra.exe`. Existing fixes and customized scripts are preserved. Standard users without GameSub need no extra steps.

Veyra 2.2.6 improves frame pacing for 2× capture, bounds retained DirectML queue references on the optimized path, and restores more settings across presets and restarts. It adds a fullscreen recording timer with pause and resume, IPTV playlist import and channel switching, capture profiles, and more detailed input information. It also fixes interlaced playback, NR anti-flicker controls, HUD locking, subtitle transitions, and portable updates. Startup music has been removed.

With fixed HUD protection enabled, VFG High 2× stabilizes text and interpolates the contents of detected rectangular minimaps separately. It checks for the frame again when the map disappears. Fast turns may still distort small icons. Circular and borderless maps remain untested. The four HUD and game subtitle protection controls now have a GTA6 prefix. Saved settings carry over.

The player may set an NVIDIA application-specific maximum performance preference while preserving existing user overrides. Set `VEYRA_NO_NVIDIA_POWER_PROFILE=1` before launch to skip this step.

Choose the NVIDIA or AMD package. Standard builds offer a Setup EXE and a portable ZIP. For the portable RadioSub build, place all parts for the same GPU in one folder, extract from `.zip.001` with 7-Zip, then run `Veyra.exe` from the extracted folder.
