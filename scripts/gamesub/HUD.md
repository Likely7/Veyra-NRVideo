# GameSub 字幕与增强 HUD 显示包

本包由 Qt Quick/QML 绘制电台、播客、NPC、警频字幕和被动 HUD，安装位置为 `GameSub/ui/`。播放器只保留透明窗口、画面几何和 `VideoHudHost.qml` 加载入口，显示包使用播放器已有的 Qt 运行库。打包时可选附带 `GameSub/app/gamesub/` 后端源码，供已有兼容运行时的用户一起更新。

需要包含 HUD 加载入口的 Veyra。逐句歌曲歌词还需要宿主提供 `gameSubMusic` 快照桥；此前只有普通字幕桥的 EXE 需要随宿主更新。此包不包含识别运行时、指纹或字幕数据库。

## 安装与更新

完全退出播放器，将 ZIP 中的 `GameSub/ui/` 放到 Veyra 根目录。分版本便携版使用 `Veyra.exe` 所在根目录，位于 `versions/` 外部。首次安装直接复制；更新时先将原 `ui` 文件夹重命名保留，再放入新文件夹。重开播放器并启用 GameSub。关闭 GameSub 即卸载显示实例；移走 `ui` 可以关闭附加显示，播放不受影响。

后端更新位于 `GameSub/app/` 和所需的独立运行库中；资源更新使用既有 `resources.json` 或数据库。显示更新只需替换 `ui`，不修改播放器的 EXE、主界面 QML、着色器和资源库。QML 及 Python 代码更新均需重开播放器，资源清单热重载不等于代码热重载。

## HUD 接口 1

入口为 `ui/Hud.qml`，根对象提供 `readonly property int hudApiVersion: 1`、可写 `property var hudState` 和 `readonly property bool hasContent`。宿主只在接口匹配后传入状态并显示该对象。缺包、加载失败或接口不兼容时隐藏附加显示并报告原因；关闭功能时不加载包。

`hudState` 是值快照，不传入 Veyra QObject、Theme、视频纹理或渲染器。字段如下：

| 字段 | 含义 |
|---|---|
| `active` | 是否允许显示，false 清空字幕和 HUD |
| `caption` | 已通过后端和宿主时效核验的字幕；字段沿用 `visible/original/translation/source/audioId/channels` |
| `layout` | QML 逻辑坐标中的 `videoRect`、`captionRect` 和 `fontPx`，沿用宿主画面投影；空字幕矩形明确表示隐藏 |
| `displayMode` | 0 中文优先、1 原文、2 双语 |
| `size` / `position` | 现有三档字号和 `belowOfficial/top/aboveOfficial` 位置 |
| `music` | 可选歌曲快照：`visible/audioId/title/artist/currentIndex/cues`；每条歌词含 `index/original/translation`，由后端音频时钟选择当前句 |
| `musicEnabled` / `musicPosition` | 歌词开关和 `right/left/top/bottom` 位置；左右位置显示曲目信息 |
| `bottomInset` / `reducedMotion` | 控件避让和减少动画设置 |
| `timeSeconds` / `policeStatus` | 可选的同一时间基准及定稿警情状态；未接入生产归并器时省略，不填演示状态 |

歌曲、电台节目和路人对白按互斥来源呈现。歌曲使用滚动歌词组件，电台/播客与路人使用逐句字幕组件；异常同时收到电台和路人时只显示电台，不堆叠、不排队补播路人。有效歌曲快照存在时也隐藏路人，包括前奏、间奏与纯音乐；歌词开关只控制歌词显示。电台/歌曲清空后，仅显示当前仍有效的路人快照。警频独立显示，不参与这一来源选择。

### 电台逐句歌词

设置中的“电台逐句歌词”默认开启，位置可选右侧、左侧、顶部、底部。左右歌词距画面边缘约 1.5%，占宽 22%，显示前句、当前句和后句，另留歌名与歌手区域。顶部在罗盘下方纵向显示三句，底部在 87.2%–95% 字幕带内横向显示三句；顶部和底部不显示歌名、歌手。当前句加亮和加粗，邻句降低明度，双语模式仅为当前句显示原文辅助行。没有进度条、播放按钮、时间或封面。

控件在 `videoRect` 内以 1920×1080 画布统一缩放；字号、留白与占比一起变化。左侧和顶部避让警情状态卡，底部继续避让游戏原生主线对白。滚动缓存最多九句，顺序前进时执行 200ms 滚动，减少动画时立即切换。

后端只将 `tracks.info.categories` 明确包含 `music` 的曲目送入该组件，歌名、歌手来自实际记录元数据，歌词来自该游戏录音对应的字幕时间轴。前奏、间奏不提前高亮未来句；左右仍显示有效曲目信息。未匹配、锁定过期、暂停、切源、RESET/GAP 时清空。纯音乐沿用资源中的“纯音乐，请欣赏”提示。

歌曲库单独安装。使用随歌曲库提供的 `music` 资源条目，将数据库、字幕与 `engine.json` 路径按安装目录加入现有 `GameSub/resources.json`；保留原来的电台、路人和警频条目。仅替换显示或后端代码包不会自动安装歌曲数据库。

音频管道另发 `event: "music"`，携带与普通字幕相同的 `epoch/offset_ms/npc_mode/npc_mode_revision`。快照内含 `audio_id/title/artist/instrumental/current_index/cues/position_seconds/playout_us/valid_until_us`；每次最多传三条歌词。宿主沿用播放时钟、偏移及修订号校验，并在有效期结束后清空，再把字段转成上述 QML 值快照。显示包不另设歌曲计时器，也不从视频画面识别歌曲。

路人字幕采用白字黑边、无底板，来源前缀“路人：”用冷灰；电台/播客前缀保留粉色。支持中文优先、原文和双语，译文缺失回退原文。默认位于原生对白区下方，窄窗先收起英文辅助行，容纳不下最小主行时隐藏；不推断人物姓名、位置或声线。低误报/会话补全仍由后端控制，显示样式相同。

电台、路人和歌曲沿用旧字幕版选定的 `Microsoft YaHei UI` 常规字重（400），不因运行平台改换字体或自动加粗。Windows 使用系统自带字体；包内不分发该商业字体。跨平台开发预览须从本机合法可用字体中临时加载同名字体，才能验收字形和换行。

警频字幕仍使用实际原声对应的定稿译文；状态栏保留各事实自己的更新时间。普通视频字幕轨和既有实时翻译继续使用其原有绘制路径。

显示包只导入标准 QtQuick 模块，目标为宿主已有的 Qt >= 6.8。使用新 Qt 类型或改变根接口前需要升级接口并验证宿主；增加可选状态字段不改变接口版本。当前 Windows D3D12、菜单裁剪、DPI、全屏及录制输出仍须以实际 Windows 包验收。

## 音频接口

接口 1 保留现有 VASR 二进制帧和 16 kHz 单声道 float32 PCM。后端 `ready` 返回 `protocol: 1`；已发行两端缺少该字段时仍按接口 1 处理。后端同时声明 `audio_protocols: [1, 2]` 时，新宿主可用接口 2 传送 48 kHz 原始声道 PCM。此时 CONFIG 携带 `protocol: 2`、`sample_rate`、`channels`、`channel_mask` 和 `sample_format: "f32le"`。旧宿主或旧后端继续使用接口 1。

两种接口共用播放时钟、epoch、RESET/GAP 和按字节计的 credit 流控。接口 2 支持 1–8 声道，格式变化会清除旧音频窗口和在途结果。字幕有效期和 NPC 模式修订号的既有规则保持不变。

## 打包

在 Veyra 源码目录运行：

```sh
python3 scripts/gamesub/package_hud.py --output /absolute/path/GameSub-HUD.zip
python3 scripts/gamesub/package_hud.py --with-backend --output /absolute/path/GameSub-Modules.zip
```

显示源码继续在 `qml/Veyra/overlay/` 编辑，显示 ZIP 只含 `GameSub/ui/`；带后端的代码更新 ZIP 另含 `GameSub/app/gamesub/`，不覆盖运行库、用户配置或数据库。保留当前编辑与预览路径，播放器运行时不再从 `qml/Veyra/overlay/` 加载具体字幕/HUD。完整运行时 staging 也会自动放入同一份显示包。

## 警用音频 metadata 到 UI（2026-12-04）

本版接入 schema 3 的 `音频元数据.sqlite`。识别后的入口是 `police_metadata.update_from_audio_id(catalog, state, audio_id, confirmed=True, timestamp=播放时钟秒数, occurrence=本次播报唯一标识)`；返回 `report` 和 `status`。重复通知使用同一个 occurrence，下一次独立播报使用新标识。候选输入不改状态；前端 RESET/GAP 时新建 PoliceState 并清空显示。

资源清单可以为警频条目添加 `"police_metadata": "police/音频元数据.sqlite"`。该路径与指纹及字幕数据库独立；库在识别线程只读打开，确认音频后按 asset_id 查询，不参与匹配评分。声音匹配结果的原始 PCM 别名全部参与核对；冲突时仅提交共同信息。数据库及现场喊话范围保持原交付约定。

中央/航空调度保留完整 DispatchEvent 编号集合；警用无线电保留 SpeechContext 名称和哈希。UI 字段仅投射有明确语义的目视、地点、车辆、外观、威胁、追踪及部署信息，其余释义使用“无线电通报”提示，完整信息保留在 status.lastReport。请求、尝试、结果不相互替换。语境中文释义不是逐字字幕；字幕继续使用独立的实际录音字幕。

载具栏按具体型号、车辆类别、未知车辆依次显示；徒步沿用“移动：徒步”。`mobility` 增加 `model/modelKey`、`vehicleClass/vehicleClassKey`、`colorKey/colorLabel`，`description` 是用于显示的名称。型号来自 `automobile model` 或 `a automobile model`；汽车、摩托、自行车、航空器、船只和特殊车辆的类别均使用已核验原始参数。确定色相由字体颜色表达；多色、鲜艳、深色/浅色、贴膜、品牌标识保留短文字，避免虚构色相。黑色使用可读灰阶。

描述第一部分的类别/颜色与第二部分的型号可以补充合并；明确换车、移动方式改变、型号/类别/颜色冲突时清除旧车属性。字段保留各自 `…UpdatedAt`；行计时采用当前可见信息的最早时间，补报型号不刷新旧颜色。保留原始参数和完整播报，不从外部车型知识推断类别。

后端另发 `event: "police"`，沿用 epoch、offset_ms、npc_mode、npc_mode_revision；status 为警情快照或 null。新宿主通过 `gameSubPolice` 传入 `hudState.policeStatus` 与同一播放时钟的 `timeSeconds`，每 250 ms 刷新事实年龄。静默只改变新鲜度；暂停、切源、RESET/GAP 清空。需要包含此桥的新版宿主，单独更新显示/Python ZIP 不会给旧 EXE 增加 C++ 接口。本轮验证为真实数据库到 Qt Quick 的后半段，未构建或安装 Windows EXE。


### 官方地点译名修正

schema-3 metadata 可以包含 `official_parameter_translations`，以槽位及原始英文为键保存官方中文、原译文和游戏文本 label 证据。PoliceCatalog 在返回参数和中文释义时应用该表，原始 JSON、英文和事件集合保留。参数同时返回 original_value_zh、translation_basis、translation_evidence。当前 86 个地点/建筑参数已批量修正，覆盖 9,034 条已核验音频；旧库没有该表时仍可读取。位置行保留“最后位置”与原始计时，tracker 来源不显示右侧标识。


### 位置栏内容

位置行仅显示非空的 `place`。`direction`、`heading` 保留在 metadata 值快照中，不绘制方向文字或箭头；只有方向、没有地点的报告不生成位置行。地点的来源、角色和原始时间继续按现有字段处理。
