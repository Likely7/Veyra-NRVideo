# Qt Quick 字幕与 HUD 显示层

2026-12-04，本机源码接入。这里记录的是可审阅的实现与本机验证，不代表已安装的 Windows 发行包。

当前源码已将具体字幕/HUD 从 Main.qml 的直接引用改为可选显示包。`VideoHudHost.qml` 只保留加载和接口核验，实际入口为便携根目录 `GameSub/ui/Hud.qml`。电台、播客、NPC 与警频继续使用这里的 Qt Quick 组件。独立更新方式、HUD 接口 1 和音频接口 1 见 [显示包说明](../scripts/gamesub/HUD.md)。下文的组件示例用于源码开发和预览，生产宿主通过 `hudState` 值快照接入。

在「设置 → 录制」打开「录制时包含 GameSub HUD」，下次手动录制会在 MP4 的视频画面中叠加已启用的 GameSub 字幕、歌词和警频显示。默认关闭，不影响预览；即时回放仍保持原样。录制复用同一份 `Hud.qml`，按实际录制帧尺寸布局，不受预览窗口尺寸、菜单和控制条影响。此功能随宿主更新，HUD 接口仍为 1。

## 数据与绘制

`GameSubController` 继续管理识别进程、epoch、音频时间及字幕有效期。`channelCaptions()` 保留已校验包中的频道，不改变识别算法。`QmlPlayerBridge.gameSubCaption` 输出原始英文、定稿译文、来源、audioId 及可选 channels；暂停、禁用、切源及重置继续由现有播放合同清空。

`qml/Veyra/overlay/VideoOverlayLayer.qml` 是共同显示入口。`GameSubCaption.qml` 绘制电台/播客，`PoliceChannelOverlay.qml` 绘制警频字幕和状态，未来被动 HUD 通过 `hudItems` 默认子项插槽加入。额外 HUD 的坐标原点在 videoRect 左上角，父项尺寸是实际视频内容尺寸。

```qml
VideoOverlayLayer {
    anchors.fill: parent
    videoRect: projectedVideoRect
    gameSubCaption: veyra.gameSubCaption
    gameSubDisplayMode: veyra.gameSubDisplayMode
    policeStatus: confirmedPoliceStatus // 外部事件归并器的定稿状态
    Rectangle { x: 16; y: 16; width: 80; height: 24; color: "#AA18202B" }
}
```

`gameSubCaption` 单频道格式为 `{visible, original, translation, source, audioId}`。多频道时可另有 `channels: [{visible, original, translation, source, channel, audioId}]`。来源使用识别进程明确提供的 `radio`、`podcast`、`police`；不从音频 ID 猜测。警频使用左上条，其他字幕留在 GameSub 区。保留多个娱乐声道的换行文本；多个警用资源同时给出候选时，沿用 worker 既有优先顺序显示第一条警频，不另建延迟队列。

警用外观使用 `policeStatus.appearances` 完整快照，每项为 `{subjectId, description, marking?, updatedAt, name?, identityConfirmed?}`。稳定的 `suspect_a`、`suspect_b` 显示“嫌犯 A/B”，姓名需要显式身份确认；无归属条目显示“未归属”。两人的衣着、标记与时间独立，身份确认不刷新衣着时间；归并器更新一人时须保留另一人。UI 不根据性别代词、数组位置或主角名单推断归属。空数组明确清空；旧单对象 `appearance` 仅在未提供数组时作为未归属条目显示。所有窗口尺寸均保留标题、独立计时和完整标记，整套警频 HUD 随实际视频内容等比缩放。

模式编号保持 0=译文优先、1=原文、2=双语。译文缺失回退原文；原文模式缺原文时隐藏。相同中英文不重复。娱乐字幕在底部小窗先收起英文辅助行，再减少主字幕行数；若视频保留区域连最小可读主行都容纳不了则隐藏，不覆盖游戏原生对白。文字先转义，只给本地来源前缀/暂定颜色添加受控 StyledText 标记。StyledText 支持实际的行数限制与省略，不依赖 RichText 被忽略的 maximumLineCount。

## 原生视频与透明窗口

Veyra 视频位于独立 D3D12 子 HWND，普通主窗口 QML 文字会被其遮住。`Main.qml` 增加同进程的透明 Qt Quick 附属 Window，使用 Tool、Frameless、TransparentForInput、DoesNotAcceptFocus，跟随 videoHost 位置、大小和屏幕 DPI。它不读回视频、不把视频搬入 QML，也不切换用户选择的 UI 绘制后端。

`VideoOverlayLayout.h` 复用既有 PreviewView 与 GameSubBand，在物理像素中投影缩放、平移、旋转、黑边、原生像素及自适应宽屏，再转换成 QML 逻辑坐标；控件避让距离也按同一 DPI 转换。无有效视频或字幕区域时返回空矩形。

`main.cpp::syncVideoCovers` 使用现有菜单/对话框区域裁剪该透明窗口。全遮挡时隐藏窗口，不能用空 QWindow mask 表示全遮挡，因为空 mask 会恢复无裁剪。窗口不设置置顶全桌面标志；页面切换、最小化、无内容和引导页会隐藏它。GPU 场景图重建纳入现有恢复通知。

`Subtitles.cpp` 停止把 GameSub 重复交给旧 GDI 叠加层；普通外部/内嵌字幕、ASS、PGS 和既有实时翻译继续使用其专用路径。游戏原生对白已经包含在视频像素中，位置避让仍保留 76%–86% 视频高度。

## 验证与剩余边界

可在源码根运行：

```bash
clang++ -std=c++20 -Wall -Wextra -I include tests/unit/VideoOverlayLayoutTests.cpp -o /tmp/veyra-overlay-layout-test
/tmp/veyra-overlay-layout-test
uv run --with PySide6-Essentials python3 tests/qml/test_video_overlay.py --out-dir /tmp/veyra-overlay-tests
PYTHONPATH=scripts/gamesub/python uv run --with numpy --with scipy python3 -m unittest discover -s scripts/gamesub/tests -p test_veyra_worker.py -q
```

几何测试也接入 CMake 的 `veyra_video_overlay_layout_tests`。QML 测试使用真实 Qt Quick，覆盖透明像素、三种字幕模式、长句限行、多频道分区、窄窗、额外 HUD 坐标，以及从生产 Main.qml 直接加载的透明窗口生命周期合同。本轮增加双人衣着独立更新、姓名确认、未知归属、标记归属、单人/未来通报和明确清空检查。GTA6Sub 根项目的警用演示覆盖完整状态与双人外观，当前帧和验收 JSON 位于 `qml/police/previews-people/`，之前的验收帧保留。

本机 Qt 版本为 6.12.1；Windows 源码基线要求 Qt >=6.8。尚未完成 Windows C++ 编译和原生 D3D12 合成验收；发布前应在实际 Windows 包检查点击透传、菜单层级、全屏/最小化、跨屏 DPI、GPU/软件 UI 两种设置与录制输出行为。本轮不生成安装包或替换用户运行版本。

警频字幕已具备显示桥；结构化 HUD 目前仍由演示/调用方提供 `policeStatus`。从音频匹配事件到同一警情、同一目标状态的归并与清理不属于本轮显示层接入，不能把演示状态视为生产识别结果。

## 2026-12-04 审阅修订与双行阅读

警用组件现在保留末次目视图形与状态、合并同时间的失视/搜索行、统一地点角色，并将载具/地点的视觉新鲜度与无关的追踪信号解耦。失联追踪器不再显示“未报新位置”；旧到场部署保留历史阶段特征。身份事实在外观标题旁保留独立时间，风险使用 certainty 分级。

GameSubCaption 在 authoritative captionRect 或默认布局之后应用 `topObstacle`，VideoOverlayLayer 从警用卡片实际矩形提供障碍。警频字幕两行分页，所有页面保留原译文的源切片；页码只属于显示层。警频 HUD 按 1080p 基准画布等比缩放，缩小不改变字幕位置、换行或分页。

`veyra_worker._Stream` 仅对明确 police 来源增加 4–60 秒、按文字长度计算的阅读保持。首次确认时固定期限，原音频结束更晚则保留原结束时间；新确认句立即打断，RESET/GAP/offset 清除。`presentation_id` 由既有 timeline revision、audioId 和 cue 边界组成，经 GameSubController 的 channel map 到 QML identity，用于区分同文的独立播报，不建立字幕队列。暂停/切源仍由既有播放门控清空。来源依据显式 metadata source_kind 或 police category，不从文件名猜测。

独立透明预览入口为 GTA6Sub 根目录的 `qml/police/render_police_only.py`；当前预览位于 `qml/police/previews-reviewed/`，历史帧保留。Windows 编译和 D3D12 实机验收、生产事件归并器仍未在本轮完成。

## 2026-12-04 对齐精修

依据现有视觉规范与 impeccable/polish 统一组件网格，不改状态模型或来源语义。fact 标签宽、图标宽、间距和公共年龄列宽集中定义；人物衣着预留同一图标栏，车辆/地点/衣着内容左缘一致，主行/追踪/各事实的时间右缘一致。不同字号的文本和行内徽标通过 baselineOffset + AlignBaseline 对齐；页码列居中，状态胶囊共用 FontMetrics 推导的高度。

纯 UI 渲染器记录 106 项实际几何差值，覆盖三档密度，最大 0 逻辑像素；当前图片与 JSON 在 GTA6Sub/qml/police/previews-aligned/。19 帧/603 项原回归和共享层 122 项检查通过，无 QML 警告。自动翻页的动态检查等待真实 pageIndexChanged 信号并设置有界超时，避免测试计时竞速。Windows/原生 D3D12 的既有未验边界不变。

## 2026-12-04 按浏览器批注修订

新增可选 caption.speakerRole：dispatcher/officer 对应中央调度/警员及不同图形，未知保留警频。角色来自显式录音元数据，不从句型或措辞推断。GameSubController 保留 speaker_role（回退 speaker）到 channel map 的 speakerRole；VideoOverlayLayer 将其传入警频字幕。两个角色的底板按内容收紧，图标与名称整体居中，各侧保留 4px 内边距；底板左缘、图标及正文起点固定，底板上缘对齐正文首行字形上缘。

移除独立车辆追踪器条和仅由该字段撑起的状态卡，其他位置来源语义不变。状态卡右侧内边距为 10，移除隐式尺寸叠加；底板尺寸取整并添加前景描边；短划线 9 高/5 间隔、两端对称。验证位置/人物基线、角色标识顶部、内边距、短划线以及底边像素，当前结果在 GTA6Sub/qml/police/previews-feedback/。


### GTA VI HUD Skill 样式（2026-12-04）

警频面板与字幕采用 2px 小圆角、1px 低对比边框和中性白灰文字；徽标 1px 小圆角，颜色只承担状态或来源语义。角色框按内容宽度收紧并居中。主体底板 87%、字幕底板 86%，静默降亮仅应用于内容，底板不跟随淡化。元信息在 1080p 设计坐标下限为 11px；进场 150ms、退场 200ms，减少动态效果时均为 0。所有值集中在 PoliceChannelOverlay 既有样式区，不新增宿主依赖或显示接口。Qt Quick 6.12.1 样式与显示包验证通过；Windows Qt/D3D12 验收仍待实际构建。


### 游戏画面比例（2026-12-04 用户确认）

警频组件采用统一 1920×1080 设计画布，hudScale=min(videoRect.width/1920,videoRect.height/1080)，单一缩放因子保持几何与字体纵横比。仅物理 videoRect 裁切层使用显示坐标；内部布局使用设计坐标，topInset/bottomInset 反算，statusBounds 乘回 hudScale 供共享字幕避让。窗口缩小不切换信息密度，不收起计时/英文，不将字幕移到右侧；同句分页和当前页码保持稳定。模块 API 与宿主依赖未增加。
