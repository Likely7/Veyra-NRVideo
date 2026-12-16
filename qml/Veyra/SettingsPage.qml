// 设置, rebuilt from the design (pages-b.js PAGES.set + pages.css .set).
//
// Design: a 220px nav column (外观 / 启动与窗口 / 播放 / 音频 / 性能 / 兼容 /
// PS5 串流 / 快捷键 / 组件与许可 / 关于 / 赞助作者; split 2026-10-05 because one page held
// almost every setting) and a large body. The design deliberately has NO
// capture-card section here: capture settings live in the capture dialog.
//
// Rows that would need engine support this build does not have say so, rather than
// being drawn as switches that would do nothing.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

VPage {
    id: root
    component GameSubLanguageRow: VRow {
        id: languageRow
        required property string preferenceKey
        required property string controlName
        label: qsTr("字幕语言")
        opacity: enabled ? 1 : 0.5
        VSelect {
            objectName: languageRow.controlName
            options: [{ id: "-1", label: qsTr("跟随默认") },
                      { id: "0", label: qsTr("中文优先") },
                      { id: "1", label: qsTr("仅原文") },
                      { id: "2", label: qsTr("双语") }]
            value: (options.find(o => Number(o.id) === Number(veyra.preferences[languageRow.preferenceKey] ?? -1))
                    || options[0]).label
            onPicked: id => veyra.setPreference(languageRow.preferenceKey, Number(id))
        }
    }

    signal requestPage(string page)
    property Item fullscreenBackground
    property var fullscreenDisplays: []
    property real topChromeInset: 0
    dragStripHeight: 56 + root.topChromeInset

    property string section: "look"
    property bool hdrAdvancedExpanded: false
    // The shortcut row waiting for a new key ("" = none).
    property string capturingKey: ""
    onSectionChanged: {
        capturingKey = ""
        if (settingsBodyScroll) settingsBodyScroll.contentY = settingsBodyScroll.originY
        if (section === "ps5") veyra.ps5Load()
        if (section === "xbox") veyra.xbox?.load()
        // M32: the section's groups redraw one after another (pages-b.js
        // render(true): 480 ms, i*40 ms, y 12).
        Qt.callLater(() => stagger(sectionColumns[section] || null))
    }
    readonly property var sectionColumns: ({ look: secLook, window: secWindow, play: secPlay, record: secRecord, sub: secSub, gamesub: secGameSub, audio: secAudio, perf: secPerf, compat: secCompat, ps5: secPs5, xbox: secXbox, keys: secKeys, comp: secComp, about: secAbout, sponsor: secSponsor })
    readonly property var portableUpdate: veyra.updates.portable
    Component { id: staggerComp; VRise.Stagger {} }
    function stagger(col) {
        if (Theme.reduced || !col) return
        let i = 0
        for (let k = 0; k < col.children.length; ++k) {
            const c = col.children[k]
            if (!c.visible || c.motionDy === undefined) continue
            staggerComp.createObject(root, { target: c, delay: i * 40, span: 480, dy: 12 }).start()
            ++i
        }
    }

    readonly property var sections: [
        { id: "look",   label: qsTr("外观"), icon: "palette" },
        { id: "window", label: qsTr("启动与窗口"), icon: "appwin" },
        { id: "play",   label: qsTr("播放与解码"), icon: "play" },
        { id: "record", label: qsTr("录制与摄像机"), icon: "video" },
        { id: "sub",    label: qsTr("字幕与翻译"), icon: "type" },
        { id: "gamesub", label: qsTr("游戏字幕增强"), icon: "cc" },
        { id: "audio",  label: qsTr("音频"), icon: "vol" },
        { id: "perf",   label: qsTr("性能与诊断"), icon: "gauge" },
        { id: "compat", label: qsTr("兼容"), icon: "monitor" },
        { id: "ps5",   label: qsTr("PS5 串流"), icon: "gamepad" },
        { id: "xbox",  label: qsTr("Xbox 串流"), icon: "gamepad" },
        { id: "keys",  label: qsTr("快捷键"), icon: "zap" },
        { id: "comp",  label: qsTr("组件与许可"), icon: "box" },
        { id: "about", label: qsTr("关于"), icon: "info" },
        // The one entry with a coloured icon, so it can be found.
        { id: "sponsor", label: qsTr("赞助作者"), icon: "heart", tint: "#FF6B81" }
    ].filter(entry => entry.id !== "xbox" || !!veyra.xbox)

    // --- nav ---------------------------------------------------------------
    Rectangle {
        id: navCard
        anchors.left: parent.left
        anchors.leftMargin: 14
        anchors.top: parent.top
        anchors.topMargin: 14 + root.topChromeInset
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        width: 220
        radius: Theme.rCard
        color: Theme.card
        border.width: 1
        border.color: Theme.stroke

        Flickable {
            id: navScroll
            objectName: "settings-navigation"
            anchors.fill: parent
            anchors.margins: 10
            contentWidth: width
            contentHeight: navColumn.implicitHeight
            flickableDirection: Flickable.VerticalFlick
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            ScrollBar.vertical: VScrollBar { }
        }
        ColumnLayout {
            id: navColumn
            parent: navScroll.contentItem
            width: navScroll.width - (navScroll.contentHeight > navScroll.height ? 8 : 0)
            spacing: 2
            VH2 { text: qsTr("设置"); Layout.margins: 8 }
            Item { implicitHeight: 6 }
            Repeater {
                model: root.sections
                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: 36
                    radius: 9
                    color: root.section === modelData.id ? Theme.card3
                         : navHover.hovered ? Theme.tint(0.05) : "transparent"
                    Behavior on color { ColorAnimation { duration: Theme.d(200) } }
                    // .setnav button: icon, 10px, label.
                    RowLayout {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 10
                        VIcon {
                            name: modelData.icon
                            size: 15
                            color: modelData.tint !== undefined ? modelData.tint : navLabel.color
                        }
                        Text {
                            id: navLabel
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            elide: Text.ElideRight
                            text: modelData.label
                            color: root.section === modelData.id ? Theme.t1 : Theme.t2
                            font.family: Theme.fontUi
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }
                    }
                    ToolTip.visible: navHover.hovered && navLabel.truncated
                    ToolTip.text: navLabel.text
                    ToolTip.delay: 500
                    HoverHandler { id: navHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: root.section = modelData.id }
                }
            }
        }
    }

    // --- body --------------------------------------------------------------
    Rectangle {
        id: bodyCard
        anchors.left: parent.left
        anchors.leftMargin: 14 + 220 + 10
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.top: parent.top
        anchors.topMargin: 14 + root.topChromeInset
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        radius: Theme.rCard
        color: Theme.card
        border.width: 1
        border.color: Theme.stroke
        clip: true

        Flickable {
            id: settingsBodyScroll
            anchors.fill: parent
            contentHeight: body.implicitHeight + 44
            clip: true
            ScrollBar.vertical: VScrollBar { }

            ColumnLayout {
                id: body
                x: 26
                y: 22
                // .setbody section { max-width: 720px }
                width: Math.min(parent.width - 52, 720)
                spacing: 12

                // --- 外观 ---
                ColumnLayout {
                    id: secLook
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "look"
                    VH1 { text: qsTr("外观") }
                    Text {
                        text: qsTr("界面随时可调，不影响播放和增强设置。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    Loader {
                        Layout.fillWidth: true
                        active: !!root.fullscreenBackground && root.section === "look"
                        sourceComponent: Component {
                            PortraitBackgroundSettings { controller: root.fullscreenBackground }
                        }
                    }
                    VGroup {
                        // 经典 (default), 浅色 (light paper), or 日落 (dusk twilight).
                        VRow {
                            label: qsTr("界面配色")
                            hint: qsTr("经典：黑灰暗房配色（默认）；浅色：低眩光纸白配色；日落：深靛紫与日落渐变")
                            VSeg {
                                objectName: "set-palette"
                                options: [
                                    { id: "classic", label: qsTr("经典") },
                                    { id: "light", label: qsTr("浅色") },
                                    { id: "dusk", label: qsTr("日落") }
                                ]
                                current: (veyra.preferences.palette === "light" || veyra.preferences.palette === "dusk")
                                         ? veyra.preferences.palette : "classic"
                                onPicked: id => veyra.setPreference("palette", id)
                            }
                        }
                        // Each palette has its own startup intro (ClassicIntro / LightIntro / DuskIntro).
                        VRow {
                            label: qsTr("启动动画")
                            hint: qsTr("打开软件时播放对应配色的开启动画，单击或按任意键可跳过")
                            VSwitch {
                                objectName: "set-intro"
                                checked: veyra.preferences.introAnimation !== false
                                onToggled: checked => veyra.setPreference("introAnimation", checked)
                            }
                        }
                        // This saved switch controls future launches. The corner button
                        // stops only the current launch and leaves this preference intact.
                        VRow {
                            label: qsTr("启动音乐")
                            hint: typeof vyMusic !== "undefined" && vyMusic.available
                                  ? qsTr("每次启动播放一次，动画结束后继续；此开关会保存，角落按钮仅停止本次")
                                  : qsTr("未找到音乐文件：程序目录下的 media/startup-music.mp3")
                            VSwitch {
                                objectName: "set-intro-music"
                                checked: veyra.preferences.introMusic === true
                                onToggled: checked => {
                                    veyra.setPreference("introMusic", checked)
                                    if (!checked && typeof vyMusic !== "undefined") vyMusic.pause()
                                }
                            }
                        }
                        VRow {
                            label: qsTr("页面切换栏")
                            hint: qsTr("平时隐藏；鼠标碰到窗口顶部时弹下来")
                            VSeg {
                                objectName: "set-dock"
                                options: [{ id: "auto", label: qsTr("自动隐藏") }, { id: "always", label: qsTr("始终显示") }]
                                current: veyra.preferences.dockPinned === true ? "always" : "auto"
                                onPicked: id => veyra.setPreference("dockPinned", id === "always")
                            }
                        }
                        VRow {
                            label: qsTr("强调色")
                            hint: qsTr("开关、进度、选中状态")
                            // .swatch: two colour dots, the chosen one ringed and 1.12x.
                            Row {
                                objectName: "set-accent"
                                spacing: 10
                                Repeater {
                                    model: [{ id: "orange", c: "#FF8A3D", lightC: "#E56717", tip: qsTr("橙色"), lightTip: qsTr("琥珀橙"), duskTip: qsTr("日落渐变") },
                                            { id: "white", c: "#F3F3F5", lightC: "#1A1E28", tip: qsTr("白色光晕"), lightTip: qsTr("石墨黑"), duskTip: qsTr("白色光晕") }]
                                    delegate: Rectangle {
                                        id: swatch
                                        required property var modelData
                                        readonly property bool on: (veyra.preferences.accent || "orange") === modelData.id
                                        objectName: "set-accent-" + modelData.id
                                        width: 24; height: 24; radius: 12
                                        color: Theme.dusk ? "#FFF6FB" : Theme.light ? modelData.lightC : modelData.c
                                        gradient: Theme.dusk && modelData.id === "orange" ? sunset : undefined
                                        Gradient {
                                            id: sunset
                                            orientation: Gradient.Horizontal
                                            GradientStop { position: 0.0; color: Theme.accentFrom }
                                            GradientStop { position: 1.0; color: Theme.accentTo }
                                        }
                                        border.width: 2
                                        border.color: on ? (Theme.light ? Theme.accent : "#FFFFFF") : (Theme.light ? Theme.stroke2 : "transparent")
                                        scale: on ? 1.12 : 1
                                        Behavior on scale { NumberAnimation { duration: Theme.d(400); easing.bezierCurve: Theme.spring } }
                                        HoverHandler { id: swHover; cursorShape: Qt.PointingHandCursor }
                                        TapHandler { onTapped: veyra.setPreference("accent", modelData.id) }
                                        ToolTip.visible: swHover.hovered
                                        ToolTip.text: Theme.dusk ? modelData.duskTip : Theme.light ? modelData.lightTip : modelData.tip
                                    }
                                }
                            }
                        }
                        VRow {
                            label: qsTr("减少动画")
                            hint: qsTr("关闭弹性与转场")
                            VSwitch {
                                checked: veyra.reducedMotion
                                onToggled: checked => veyra.reducedMotion = checked
                            }
                        }
                        VRow {
                            label: qsTr("滑块键盘微调")
                            hint: qsTr("点一下滑块后用 ← → 调整，每次的幅度；Esc 或单击画面交还方向键给快进快退")
                            VSeg {
                                objectName: "set-slider-step"
                                options: [{ id: "1", label: "1" }, { id: "0.1", label: "0.1" }, { id: "0.01", label: "0.01" }]
                                current: String(veyra.preferences.sliderKeyStep !== undefined ? veyra.preferences.sliderKeyStep : 0.1)
                                onPicked: id => veyra.setPreference("sliderKeyStep", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("背景渐变强度")
                            hint: Theme.dusk ? qsTr("日落天空的渐变强度，带抖动防色带")
                                : Theme.light ? qsTr("浅色纸白底上的柔和光影与抖动（防色带）")
                                : qsTr("深黑底上的极轻渐变与抖动（防色带）")
                            VSeg {
                                objectName: "set-backdrop"
                                options: [{ id: "0", label: qsTr("无") }, { id: "1", label: qsTr("轻") }, { id: "2", label: qsTr("中") }]
                                current: String(veyra.preferences.backdrop !== undefined ? veyra.preferences.backdrop : 1)
                                onPicked: id => veyra.setPreference("backdrop", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("界面缩放")
                            hint: (veyra.preferences.uiScale || 0) !== veyra.uiScaleActive ? qsTr("重启后生效") : qsTr("自动 = 跟随 Windows 显示缩放")
                            VSeg {
                                objectName: "set-scale"
                                options: [{ id: "0", label: qsTr("自动") }, { id: "100", label: "100%" }, { id: "125", label: "125%" }, { id: "150", label: "150%" }]
                                current: String(veyra.preferences.uiScale || 0)
                                onPicked: id => veyra.setPreference("uiScale", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("界面语言")
                            hint: qsTr("立即生效；日志保持中文，方便反馈问题")
                            VSelect {
                                objectName: "set-language"
                                implicitWidth: 170
                                // Each language is named in itself, so it can be found from any of them.
                                options: [
                                    { id: "auto", label: qsTr("跟随系统") },
                                    { id: "zh-CN", label: qsTr("简体中文") },
                                    { id: "zh-TW", label: qsTr("繁體中文") },
                                    { id: "en", label: "English" },
                                    { id: "ja", label: qsTr("日本語") },
                                    { id: "ko", label: "한국어" },
                                    { id: "es", label: "Español" },
                                    { id: "fr", label: "Français" },
                                    { id: "de", label: "Deutsch" },
                                    { id: "pt-BR", label: "Português (Brasil)" },
                                    { id: "ru", label: "Русский" },
                                    { id: "tr", label: "Türkçe" }
                                ]
                                value: (options.find(o => o.id === (veyra.preferences.language || "auto")) || options[0]).label
                                onPicked: id => veyra.setPreference("language", id)
                            }
                        }
                    }
                }

                // --- 启动与窗口 ---
                ColumnLayout {
                    id: secWindow
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "window"
                    VH1 { text: qsTr("启动与窗口") }
                    Text {
                        text: qsTr("程序启动时的页面、窗口和恢复行为。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        VRow {
                            label: qsTr("打开时的默认页面")
                            hint: qsTr("首页 = 选择片源的页面（点顶部 Logo 也能回到这里）")
                            VSeg {
                                objectName: "set-default-page"
                                options: [
                                    { id: "home", label: qsTr("首页") },
                                    { id: "min", label: qsTr("极简模式") },
                                    { id: "pro", label: qsTr("专业模式") },
                                    { id: "last", label: qsTr("上次") }
                                ]
                                current: veyra.defaultPage
                                onPicked: id => veyra.defaultPage = id
                            }
                        }
                        VRow {
                            label: qsTr("启动窗口大小")
                            hint: qsTr("下次启动生效；超过屏幕时按屏幕缩小并居中")
                            VSelect {
                                objectName: "set-window-size"
                                readonly property var sizes: [
                                    { id: "1280x800", label: "1280 × 800" },
                                    { id: "1600x1000", label: "1600 × 1000" },
                                    { id: "1920x1200", label: "1920 × 1200" },
                                    { id: "last", label: qsTr("记住上次大小") }
                                ]
                                options: sizes
                                value: (sizes.find(o => o.id === (veyra.preferences.windowSize || "1600x1000")) || sizes[1]).label
                                onPicked: id => veyra.setPreference("windowSize", id)
                            }
                        }
                        VRow {
                            visible: root.fullscreenDisplays.length > 1 || !!veyra.preferences.fullscreenDisplay
                            label: qsTr("全屏显示器")
                            hint: (veyra.preferences.fullscreenDisplay && !root.fullscreenDisplays.some(
                                      screen => screen.id === veyra.preferences.fullscreenDisplay))
                                  ? qsTr("所选显示器未连接，将使用当前显示器。") : qsTr("下次进入全屏时生效。")
                            VSelect {
                                objectName: "set-fullscreen-display"
                                options: [{id: "", label: qsTr("当前显示器")}].concat(root.fullscreenDisplays)
                                readonly property string selected: veyra.preferences.fullscreenDisplay || ""
                                value: (options.find(o => o.id === selected) || options[0]).label
                                onPicked: id => veyra.setPreference("fullscreenDisplay", id)
                            }
                        }
                        VRow {
                            label: qsTr("启动后自动继续上次内容")
                            hint: qsTr("视频恢复上次进度；采集卡沿用上次设备与设置")
                            VSwitch {
                                objectName: "set-auto-resume"
                                checked: !!veyra.preferences.autoResume
                                onToggled: v => veyra.setPreference("autoResume", v)
                            }
                        }
                        VRow {
                            label: qsTr("自动继续后进入全屏")
                            hint: qsTr("自动继续的画面出现后直接全屏，无需按键；需开启上一项")
                            VSwitch {
                                objectName: "set-start-fullscreen"
                                enabled: !!veyra.preferences.autoResume
                                checked: !!veyra.preferences.startFullscreen
                                onToggled: v => veyra.setPreference("startFullscreen", v)
                            }
                        }
                        VRow {
                            label: qsTr("登录 Windows 时启动 Veyra")
                            hint: qsTr("为当前 Windows 账户添加启动项，是否运行也受 Windows 启动应用设置控制")
                            VSwitch {
                                objectName: "set-launch-at-login"
                                checked: veyra.launchAtLogin
                                onToggled: v => veyra.setLaunchAtLogin(v)
                            }
                        }
                        VRow {
                            label: qsTr("记住播放位置")
                            hint: qsTr("重新打开同一个文件时从上次位置继续")
                            VSwitch {
                                objectName: "set-resume"
                                checked: veyra.preferences.rememberPosition !== false
                                onToggled: checked => veyra.setPreference("rememberPosition", checked)
                            }
                        }
                    }
                }

                // --- 播放与解码 ---
                ColumnLayout {
                    id: secPlay
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "play"
                    VH1 { text: qsTr("播放与解码") }
                    Text {
                        text: qsTr("解码方式、网络流缓冲、按片源记忆预设与截图目录。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        VRow {
                            label: qsTr("解码")
                            hint: (veyra.preferences.decode || "auto") === "hardware"
                                  ? qsTr("强制硬解 = 只用硬件解码，打不开时报错不回退；下次打开文件生效")
                                  : qsTr("自动 = 优先硬解，失败回退软解；下次打开文件生效")
                            VSeg {
                                objectName: "set-decode"
                                options: [{ id: "auto", label: qsTr("自动") }, { id: "hardware", label: qsTr("强制硬解") }, { id: "software", label: qsTr("软解") }]
                                current: veyra.preferences.decode || "auto"
                                onPicked: id => veyra.setPreference("decode", id)
                            }
                        }
                        VRow {
                            label: qsTr("HDR 输出格式")
                            hint: qsTr("HDR10（推荐，兼容全部补帧）；高精度浮点仅用于无补帧精细调色，均需开启 Windows HDR")
                            VSeg { options: [{id:"0",label:"HDR10"},{id:"1",label:qsTr("高精度浮点")}]; current: String(veyra.hdrOutputMode); onPicked: id => veyra.hdrOutputMode = Number(id) }
                        }
                        VRow {
                            label: qsTr("HDR 亮度曲线与杜比视界")
                            hint: qsTr("可在播放画面旁实时看曲线图与高光抽样，调节更直观")
                            VButton {
                                text: qsTr("前往专业模式调节")
                                ghost: true
                                onClicked: root.requestPage("pro")
                            }
                        }
                        VRow {
                            label: qsTr("按片源自动记住预设")
                            hint: qsTr("开启后自动记住采集卡、PS5、Xbox、本地视频各自上次使用的场景方案或预设，切换片源自动套用")
                            VSwitch {
                                objectName: "set-source-preset-memory"
                                checked: veyra.preferences.sourcePresetMemory === true
                                onToggled: checked => veyra.setPreference("sourcePresetMemory", checked)
                            }
                        }
                        VRow {
                            label: qsTr("全屏自动开启系统 HDR")
                            hint: qsTr("仅在全屏播放 HDR 片源（或开启 RTX Video HDR）且未强制 SDR 预览时自动开启 Windows HDR，退出全屏或关闭后恢复")
                            VSwitch {
                                objectName: "set-auto-windows-hdr"
                                checked: veyra.preferences.autoWindowsHdr === true
                                onToggled: checked => veyra.setPreference("autoWindowsHdr", checked)
                            }
                        }
                        VRow {
                            label: qsTr("自动去隔行")
                            hint: veyra.deinterlaceAvailable ? qsTr("只处理标记为隔行的视频，优先使用 GPU；软解使用兼容算法。下次打开视频生效。") : qsTr("当前软件包未包含去隔行组件")
                            VSwitch { enabled: veyra.deinterlaceAvailable; checked: veyra.preferences.deinterlace !== false; onToggled: checked => veyra.setPreference("deinterlace",checked) }
                        }
                        // Network / server playback (#48). Read when a source opens.
                        VRow {
                            label: qsTr("网络缓冲")
                            hint: qsTr("网络地址、直播与服务器视频先攒一段再播放；服务器速度低于视频码率时暂停缓冲并说明原因，不会报错黑屏。下次打开网络视频生效")
                            VSeg {
                                objectName: "set-network-buffer"
                                options: [{ id: "auto", label: qsTr("自动") }, { id: "off", label: qsTr("关闭", "off") },
                                          { id: "small", label: qsTr("小") }, { id: "medium", label: qsTr("中") }, { id: "large", label: qsTr("大") }]
                                current: veyra.preferences.networkBuffer || "auto"
                                onPicked: id => veyra.setPreference("networkBuffer", id)
                            }
                        }
                        VRow {
                            label: qsTr("起播预缓冲")
                            hint: qsTr("开始播放前先攒够的秒数；“跟随缓冲档”按上面的缓冲档位决定。下次打开网络视频生效")
                            VSelect {
                                objectName: "set-network-prebuffer"
                                implicitWidth: 170
                                options: [{ id: "-1", label: qsTr("跟随缓冲档") }, { id: "0", label: qsTr("不等待") },
                                          { id: "3", label: qsTr("%1 秒").arg(3) }, { id: "5", label: qsTr("%1 秒").arg(5) },
                                          { id: "10", label: qsTr("%1 秒").arg(10) }, { id: "20", label: qsTr("%1 秒").arg(20) },
                                          { id: "30", label: qsTr("%1 秒").arg(30) }]
                                value: (options.find(o => o.id === (veyra.preferences.networkPrebuffer === undefined ? "-1" : String(veyra.preferences.networkPrebuffer))) || options[0]).label
                                onPicked: id => veyra.setPreference("networkPrebuffer", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("断线自动重连")
                            hint: qsTr("网络中断后自动重连：点播从断点继续，直播重新连接；关闭后断线即停止。下次打开网络视频生效")
                            VSwitch {
                                objectName: "set-network-reconnect"
                                checked: veyra.preferences.networkAutoReconnect !== false
                                onToggled: checked => veyra.setPreference("networkAutoReconnect", checked)
                            }
                        }
                        VRow {
                            label: qsTr("损坏画面处理")
                            hint: (veyra.preferences.networkCorrupt || "conceal") === "keyframe"
                                  ? qsTr("等待关键帧 = 丢弃损坏的画面，停在上一帧直到下一个完好的关键帧；只对网络视频与 MPEG-TS 生效")
                                  : qsTr("保持画面 = 显示解码器修补后的画面，动作不中断；只对网络视频与 MPEG-TS 生效")
                            VSeg {
                                objectName: "set-network-corrupt"
                                options: [{ id: "conceal", label: qsTr("保持画面") }, { id: "keyframe", label: qsTr("等待关键帧") }]
                                current: veyra.preferences.networkCorrupt || "conceal"
                                onPicked: id => veyra.setPreference("networkCorrupt", id)
                            }
                        }
                        VRow {
                            label: qsTr("HDR 截图格式")
                            hint: veyra.hdrScreenshotMode === "both"
                                  ? qsTr("HDR 画面同时保存色调映射后的 PNG（便于分享）与无损 JPEG XR（保留 HDR 亮度）；SDR 画面仍存 PNG。")
                                  : veyra.hdrScreenshotMode === "hdr"
                                    ? qsTr("HDR 画面仅保存无损 JPEG XR（.jxr）；SDR 画面仍存 PNG。")
                                    : qsTr("HDR 画面自动经 BT.2390 色调映射保存为 PNG，方便直接分享与预览；SDR 画面仍存 PNG。")
                            VSeg {
                                objectName: "set-hdr-screenshot-mode"
                                options: [
                                    { id: "sdr", label: qsTr("自动转 SDR") },
                                    { id: "both", label: qsTr("同时保存 SDR + HDR") },
                                    { id: "hdr", label: qsTr("仅保存 HDR") }
                                ]
                                current: veyra.hdrScreenshotMode
                                onPicked: id => veyra.setPreference("hdrScreenshotMode", id)
                            }
                        }
                        VRow {
                            label: qsTr("截图保存位置")
                            hint: veyra.screenshotDirectory + (veyra.hdrScreenshotMode === "both"
                                  ? qsTr("（HDR 同时存 PNG + JPEG XR）")
                                  : veyra.hdrScreenshotMode === "hdr"
                                    ? qsTr("（SDR 存 PNG，HDR 存 JPEG XR）")
                                    : qsTr("（默认存 PNG，HDR 自动转 SDR）"))
                            RowLayout {
                                spacing: 6
                                VButton { text: qsTr("打开"); ghost: true; onClicked: veyra.openScreenshotDirectory() }
                                VButton { objectName: "set-shotdir"; text: qsTr("更改…"); onClicked: veyra.chooseScreenshotDirectory() }
                            }
                        }
                    }
                }

                // --- 录制与摄像机 ---
                ColumnLayout {
                    id: secRecord
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "record"
                    VH1 { text: qsTr("录制、回放与虚拟摄像机") }
                    Text {
                        text: qsTr("实时录制增强后的画面与声音、随时保存精彩片段回放，或输出虚拟摄像机给 OBS 等直播软件。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        objectName: "set-recording"
                        VRow {
                            visible: !!veyra.localCaptureControlAvailable
                            label: qsTr("允许本机控制录制和截图")
                            hint: qsTr("仅本次运行有效。将连接信息提供给信任的本机工具。")
                            VSwitch {
                                objectName: "set-local-capture-control"
                                checked: !!veyra.localCaptureControlEnabled
                                onToggled: v => veyra.setLocalCaptureControlEnabled(v)
                            }
                        }
                        VRow {
                            visible: !!veyra.localCaptureControlEnabled
                            label: qsTr("本机控制连接")
                            VButton {
                                objectName: "copy-local-capture-connection"
                                text: qsTr("复制连接信息")
                                onClicked: veyra.copyLocalCaptureConnection()
                            }
                        }
                        VRow {
                            label: qsTr("录制保存位置")
                            hint: veyra.recordingDirectory + qsTr("（MP4，录下处理后的画面和正在播放的声音）")
                            RowLayout {
                                spacing: 6
                                VButton { text: qsTr("打开"); ghost: true; onClicked: veyra.openRecordingDirectory() }
                                VButton { objectName: "set-recdir"; text: qsTr("更改…"); onClicked: veyra.chooseRecordingDirectory() }
                            }
                        }
                        VRow {
                            label: qsTr("录制码率")
                            hint: qsTr("自动按画面尺寸和帧率选择；数字为 Mbps，越高越清晰、文件也越大")
                            VSeg {
                                objectName: "set-recbitrate"
                                options: [{ id: "0", label: qsTr("自动") }, { id: "8", label: "8" }, { id: "16", label: "16" }, { id: "20", label: "20" }, { id: "40", label: "40" }, { id: "50", label: "50" }, { id: "60", label: "60" }, { id: "80", label: "80" }]
                                current: String(veyra.recordingBitrateMbps)
                                onPicked: id => veyra.setPreference("recordBitrateMbps", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("录制帧率")
                            hint: veyra.preferences.recordCfr === true
                                  ? qsTr("恒定帧率按所选帧率录制。跟随会在录制开始时确定帧率，并在当前录制段内保持固定。")
                                  : qsTr("跟随显示可录到补帧后的画面；限速则按该帧率抽帧")
                            VSeg {
                                objectName: "set-recfps"
                                options: [{ id: "0", label: qsTr("跟随") }, { id: "30", label: "30" }, { id: "60", label: "60" }, { id: "120", label: "120" }]
                                current: String(veyra.recordingFpsLimit)
                                onPicked: id => veyra.setPreference("recordFps", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("录制分段")
                            hint: qsTr("达到任一限制后，在下一关键帧分段。0 表示关闭，设置在下次录制时生效。")
                            RowLayout {
                                DialogHost.VTextField {
                                    objectName: "record-split-seconds"
                                    implicitWidth: 74
                                    text: String(veyra.preferences.recordSplitSeconds || 0)
                                    validator: IntValidator { bottom: 0; top: 86400 }
                                    onEdited: veyra.setPreference("recordSplitSeconds", Number(text))
                                }
                                Text { text: qsTr("秒"); color: Theme.t3; font.pixelSize: Theme.fsSmall }
                                DialogHost.VTextField {
                                    objectName: "record-split-mib"
                                    implicitWidth: 88
                                    text: String(veyra.preferences.recordSplitMiB || 0)
                                    validator: IntValidator { bottom: 0; top: 1048576 }
                                    onEdited: veyra.setPreference("recordSplitMiB", Number(text))
                                }
                                Text { text: "MiB"; color: Theme.t3; font.pixelSize: Theme.fsSmall }
                            }
                        }
                        VRow {
                            label: qsTr("录制编码")
                            hint: qsTr("HDR 画面固定使用 HEVC 10bit；宽或高超过 4096 时自动使用 HEVC")
                            VSeg {
                                objectName: "set-rechevc"
                                options: [{ id: "0", label: "H.264" }, { id: "1", label: "HEVC" }]
                                current: veyra.recordingHevc ? "1" : "0"
                                onPicked: id => veyra.setPreference("recordHevc", id === "1")
                            }
                        }
                        VRow {
                            label: qsTr("录制帧率模式")
                            hint: qsTr("恒定帧率供剪辑软件使用。缺帧时重复上一画面；下次录制生效。")
                            VSeg {
                                objectName: "set-reccfr"
                                options: [{ id: "vfr", label: "VFR" },
                                          { id: "cfr", label: "CFR" }]
                                current: veyra.preferences.recordCfr === true ? "cfr" : "vfr"
                                onPicked: id => veyra.setPreference("recordCfr", id === "cfr")
                            }
                        }
                        VRow {
                            label: qsTr("双通道画质编码")
                            hint: qsTr("先快速预分析画面再分配码率，同等文件大小下动作场面更清晰（仅 NVIDIA NVENC，四分之一更省算力）")
                            VSeg {
                                objectName: "set-recmultipass"
                                options: [{ id: "0", label: qsTr("关闭") }, { id: "1", label: qsTr("四分之一") }, { id: "2", label: qsTr("完整") }]
                                current: String(veyra.preferences.recordMultipass !== undefined ? veyra.preferences.recordMultipass : 0)
                                onPicked: id => veyra.setPreference("recordMultipass", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("智能暗部码率分配")
                            hint: qsTr("把更多码率分配给暗部、天空和细腻表面，减少画面色块（仅 NVIDIA NVENC）")
                            VSwitch {
                                objectName: "set-recpsychoaq"
                                checked: veyra.preferences.recordPsychoAq === true
                                onToggled: v => veyra.setPreference("recordPsychoAq", v)
                            }
                        }
                        VRow {
                            label: qsTr("录制时包含 LocalizationPlus HUD")
                            hint: qsTr("将增强字幕、歌词和 HUD 写入手动录制的 MP4，下次录制时生效")
                            VSwitch {
                                objectName: "set-rec-gamesub-hud"
                                checked: veyra.preferences.recordGameSubHud !== false
                                onToggled: v => veyra.setPreference("recordGameSubHud", v)
                            }
                        }
                        VRow {
                            label: qsTr("录制声音")
                            hint: qsTr("录入所选音频输入，不受音量、静音和本机音频监听开关影响；采集卡需选择音频输入")
                            VSwitch {
                                objectName: "set-recaudio"
                                checked: veyra.recordingAudio
                                onToggled: v => veyra.setPreference("recordAudio", v)
                            }
                        }
                        // Microphone (#101): mixed into the sound, or a track of its own.
                        VRow {
                            label: qsTr("录制麦克风")
                            hint: qsTr("同时录入麦克风；默认混进录制声音，也可以放在单独的音轨")
                            VSwitch {
                                objectName: "set-recmic"
                                checked: veyra.recordingMicrophone
                                onToggled: v => { veyra.setPreference("recordMic", v); if (v) veyra.refreshMicrophones() }
                            }
                        }
                        VRow {
                            visible: veyra.recordingMicrophone
                            onVisibleChanged: if (visible) veyra.refreshMicrophones()
                            label: qsTr("麦克风设备")
                            hint: qsTr("需要在 Windows 设置 → 隐私和安全性 → 麦克风 中允许桌面应用访问")
                            VSelect {
                                objectName: "set-recmic-device"
                                implicitWidth: 230
                                options: [{ id: "", label: qsTr("系统默认麦克风") }].concat(veyra.microphoneDevices)
                                value: (options.find(o => o.id === veyra.recordingMicrophoneId)
                                        || { label: qsTr("已选设备（未连接）") }).label
                                onPicked: id => veyra.setPreference("recordMicDevice", id)
                            }
                        }
                        VRow {
                            visible: veyra.recordingMicrophone
                            label: qsTr("麦克风单独音轨")
                            hint: qsTr("开启后麦克风在第 2 条音轨，剪辑时可单独调整；普通播放器通常只播放第 1 条")
                            VSwitch {
                                objectName: "set-recmic-track"
                                checked: veyra.recordingMicrophoneTrack
                                onToggled: v => veyra.setPreference("recordMicTrack", v)
                            }
                        }
                    }
                    VGroup {
                        objectName: "set-virtual-camera-group"
                        VRow {
                            label: qsTr("直播软件兼容组件")
                            hint: {
                                const c = veyra.virtualCameraState || {}
                                if(c.installing) return qsTr("正在安装或卸载，请完成 Windows 管理员确认")
                                if(c.setupError) return c.setupError
                                if(c.systemOutdated) return qsTr("系统级组件是旧版本，管理员运行的 OBS 等直播软件会看不到画面；请点击“更新组件”")
                                return c.systemInstalled ? qsTr("已安装系统级组件，支持管理员运行的直播软件")
                                                         : qsTr("当前仅注册到本用户；管理员运行的 OBS 等直播软件需要安装系统级组件")
                            }
                            VButton {
                                objectName: "set-virtual-camera-install"
                                primary: !!(veyra.virtualCameraState || {}).systemOutdated
                                text: (veyra.virtualCameraState || {}).systemOutdated ? qsTr("更新组件")
                                    : (veyra.virtualCameraState || {}).systemInstalled ? qsTr("修复组件") : qsTr("安装组件")
                                enabled: !(veyra.virtualCameraState || {}).installing
                                onClicked: veyra.installVirtualCamera()
                            }
                        }
                        VRow {
                            label: qsTr("虚拟摄像机")
                            hint: qsTr("在直播软件的视频采集设备中选择 Veyra Virtual Camera；输出处理后的完整画面，不需要全屏")
                            VSwitch {
                                objectName: "set-virtual-camera-toggle"
                                checked: veyra.virtualCameraEnabled
                                onToggled: enabled => veyra.setVirtualCameraEnabled(enabled)
                            }
                        }
                        VRow {
                            label: qsTr("摄像机输出帧率")
                            hint: qsTr("自动：跟随直播软件为摄像机选的帧率（如 OBS 设 60 或 120），补帧 3X、4X 时按均匀时间挑帧；固定值为上限。SDR 视频输出，声音请单独采集；XeSS 显示端生成的帧不包含在内")
                            VSeg {
                                objectName: "set-virtual-camera-fps"
                                options: [{id: "0", label: qsTr("自动")}, {id: "30", label: "30"}, {id: "60", label: "60"}, {id: "120", label: "120"}]
                                current: String(veyra.virtualCameraFps)
                                onPicked: id => veyra.setPreference("virtualCameraFps", Number(id))
                            }
                        }
                        VRow {
                            objectName: "set-virtual-camera-subtitles"
                            label: qsTr("虚拟摄像头包含字幕与游戏 HUD")
                            hint: qsTr("开启后，将普通字幕、实时翻译与电台/警用游戏 HUD 直接合成进虚拟摄像头画面，便于推流或共享。")
                            VSwitch {
                                objectName: "set-virtual-camera-subtitles-switch"
                                checked: veyra.preferences.virtualCameraSubtitles !== false
                                onToggled: v => veyra.setPreference("virtualCameraSubtitles", v)
                            }
                        }
                        VRow {
                            label: qsTr("摄像机状态")
                            hint: {
                                const c = veyra.virtualCameraState || {}
                                if (c.error) return c.error
                                if (!c.active) return qsTr("已关闭；每次启动软件后需手动启用")
                                if (!(c.width > 0)) return qsTr("已启用，等待处理后的画面")
                                const size = qsTr("%1 × %2 · 已输出 %3 帧 · 跳过 %4 帧").arg(c.width).arg(c.height).arg(c.frames).arg(c.dropped)
                                           + (c.consumerFps > 0 ? qsTr(" · 直播软件请求 %1 帧/秒").arg(c.consumerFps) : "")
                                return c.processingWidth !== c.width || c.processingHeight !== c.height
                                     ? size + qsTr("（处理尺寸 %1 × %2）").arg(c.processingWidth).arg(c.processingHeight) : size
                            }
                            VButton { objectName: "set-virtual-camera-uninstall"; text: qsTr("卸载摄像机"); ghost: true; enabled: !(veyra.virtualCameraState || {}).installing; onClicked: veyra.uninstallVirtualCamera() }
                        }
                        // The consumer takes evenly spaced pictures: from a rate that is not a whole
                        // multiple of its own (90 against 60: 3X on a 30 fps game) they cannot be even.
                        VRow {
                            objectName: "set-virtual-camera-rhythm"
                            readonly property var cam: veyra.virtualCameraState || {}
                            readonly property real ratio: cam.presentedFps > 0 && cam.consumerFps > 0
                                ? Math.max(cam.presentedFps, cam.consumerFps) / Math.min(cam.presentedFps, cam.consumerFps) : 1
                            visible: !!cam.active && Math.abs(ratio - Math.round(ratio)) > 0.1
                            label: qsTr("直播画面节奏")
                            hintColor: Theme.warn
                            hint: qsTr("画面 %1 帧/秒不是直播软件 %2 帧/秒的整数倍，直播画面会一快一慢交替。请换成整数倍的补帧倍数，例如 30 帧游戏直播 60 帧时用 2X 或 4X")
                                  .arg(cam.presentedFps).arg(cam.consumerFps)
                        }
                    }
                    // Instant replay (#103): the last few seconds or minutes in memory.
                    VGroup {
                        objectName: "set-replay-group"
                        VRow {
                            label: qsTr("即时回放")
                            hint: qsTr("在内存中保留最近一段画面和声音，按 %1 保存到录制保存位置；会多占用一路硬件编码").arg(veyra.shortcuts.replay || qsTr("快捷键"))
                            VSwitch {
                                objectName: "set-replay"
                                checked: veyra.replayEnabled
                                onToggled: v => veyra.setPreference("replayEnabled", v)
                            }
                        }
                        VRow {
                            visible: veyra.replayEnabled
                            label: qsTr("回放长度")
                            hint: {
                                const s = veyra.replayState || {}
                                if (!s.active || !(s.seconds > 0)) return qsTr("播放时开始缓存；录制码率越高，占用内存越多")
                                if (s.memoryLimited) return qsTr("内存上限只够保留 %1 秒（约 %2 MB），可降低录制码率").arg(s.seconds).arg(s.megabytes)
                                return qsTr("已缓存 %1 秒，占用内存约 %2 MB").arg(s.seconds).arg(s.megabytes)
                            }
                            VSeg {
                                objectName: "set-replay-seconds"
                                options: [{ id: "15", label: qsTr("15 秒") }, { id: "30", label: qsTr("30 秒") }, { id: "60", label: qsTr("1 分钟") },
                                          { id: "120", label: qsTr("2 分钟") }, { id: "300", label: qsTr("5 分钟") }, { id: "600", label: qsTr("10 分钟") }]
                                current: String(veyra.replaySeconds)
                                onPicked: id => veyra.setPreference("replaySeconds", Number(id))
                            }
                        }
                    }
                }

                // --- 字幕与翻译 ---
                ColumnLayout {
                    id: secSub
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "sub"
                    VH1 { text: qsTr("字幕与实时翻译") }
                    Text {
                        text: qsTr("配置视频外挂/内嵌字幕外观，以及采集卡主机游戏、外语视频的画面文字 OCR 与语音实时翻译。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        VRow {
                            label: qsTr("字幕默认字号")
                            hint: qsTr("双行不自动缩小；更多字体、描边与位置样式在字幕设置里")
                            VSeg {
                                objectName: "set-subsize"
                                readonly property int size: veyra.preferences.subtitleSize || 22
                                options: [{ id: "18", label: qsTr("小") }, { id: "22", label: qsTr("中") }, { id: "28", label: qsTr("大") }]
                                current: size <= 19 ? "18" : size >= 26 ? "28" : "22"
                                onPicked: id => veyra.setPreference("subtitleSize", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("字幕外观与延时")
                            hint: qsTr("调整字体、描边、背景半透明与时间偏移")
                            VButton {
                                text: qsTr("字幕设置…")
                                ghost: true
                                onClicked: veyra.openSubtitleDialog()
                            }
                        }
                        VRow {
                            visible: (veyra.liveTranslation || null) !== null
                            label: qsTr("实时翻译（语音 / 画面文字 OCR）")
                            hint: qsTr("支持本地视频与采集卡主机画面实时翻译，免切窗口")
                            VButton {
                                objectName: "set-live-translation"
                                primary: true
                                text: qsTr("实时翻译设置…")
                                onClicked: root.requestPage("translation")
                            }
                        }
                    }

                }

                // --- 游戏字幕增强 ---
                ColumnLayout {
                    id: secGameSub
                    objectName: "sec-gamesub"
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "gamesub"
                    onVisibleChanged: if (visible && typeof veyra.refreshGameSubLanguages === "function")
                        veyra.refreshGameSubLanguages()
                    readonly property bool radioEnabled: Number(veyra.preferences.gameSubRadioEnabled ?? 1) !== 0
                    readonly property bool npcEnabled: Number(veyra.preferences.gameSubNpcEnabled ?? 1) !== 0
                    readonly property bool belowDialogueAllowed: veyra.gameSubDisplayMode !== 2 || !(radioEnabled || npcEnabled)
                    readonly property int dialoguePosition: Number(veyra.preferences.gameSubPosition ?? 0)
                    readonly property bool lyricsEnabled: Number(veyra.preferences.gameSubLyricsEnabled ?? 1) !== 0
                    readonly property bool policeEnabled: Number(veyra.preferences.gameSubPoliceEnabled ?? 1) !== 0
                    readonly property bool customHudAvailable: veyra.gameSubHudConfig?.version === 1
                    readonly property bool customHudRequested: Number(veyra.preferences.gameSubCustomHudEnabled ?? 0) === 1
                    readonly property bool customHudActive: customHudAvailable && customHudRequested
                    VH1 { text: qsTr("游戏字幕增强") }
                    Text {
                        text: qsTr("实时监听游戏音频，为原本缺少字幕的电台播客、音乐歌词、街头路人对话和警用电台补充字幕与战术 HUD。4 类字幕可独立开关并分别调整样式。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VEyebrow { text: qsTr("总开关与通用") }
                    VGroup {
                        objectName: "gamesub-general-group"
                        VRow {
                            objectName: "gamesub-status-row"
                            label: qsTr("启用 LocalizationPlus")
                            hint: veyra.gameSubStatus || qsTr("总开关。开启后自动加载字幕库并监听游戏音频；关闭后完全停止后台识别，不占用性能。")
                            hintColor: veyra.gameSubStatus ? Theme.t2 : Theme.t3
                            hintBelow: hint.includes("\n")
                            VSwitch {
                                objectName: "set-gamesub-subtitles"
                                checked: veyra.gameSubEnabled === true
                                onToggled: checked => veyra.gameSubEnabled = checked
                            }
                        }
                        VRow {
                            objectName: "gamesub-display-mode-row"
                            label: qsTr("字幕语言")
                            hint: qsTr("统一设置所有游戏字幕的语言显示方式：中文优先（无译文时显示原文）、仅显示原文，或中英双语对照。")
                            VSelect {
                                objectName: "set-gamesub-display-mode"
                                options: [{ id: "0", label: qsTr("中文优先") },
                                          { id: "1", label: qsTr("仅原文") },
                                          { id: "2", label: qsTr("双语") }]
                                value: (options[veyra.gameSubDisplayMode] || options[0]).label
                                onPicked: id => veyra.gameSubDisplayMode = Number(id)
                            }
                        }
                        VRow {
                            objectName: "gamesub-hdr-brightness-row"
                            label: qsTr("HDR 输出字幕亮度")
                            hint: qsTr("仅在 HDR 输出时调整 LocalizationPlus 字幕和 HUD 的亮度。")
                            VSelect {
                                objectName: "set-gamesub-hdr-brightness"
                                implicitWidth: 190
                                readonly property int nits: Number(veyra.preferences.gameSubHdrSubtitleNits ?? 203)
                                function brightnessLabel(n) {
                                    return n === 203 ? qsTr("203 尼特（默认）") : qsTr("%1 尼特").arg(n)
                                }
                                options: [100, 150, 203, 250, 300, 350, 400, 450, 500].map(n =>
                                    ({ id: String(n), label: brightnessLabel(n) }))
                                value: brightnessLabel(nits >= 100 && nits <= 500 ? nits : 203)
                                onPicked: id => veyra.setPreference("gameSubHdrSubtitleNits", Number(id))
                            }
                        }
                        VRow {
                            objectName: "gamesub-media-stereo-filter-row"
                            label: qsTr("电台、播客和歌词过滤")
                            hint: qsTr("实验性功能。尝试过滤来自玩家所乘车辆以外的电台字幕，以及不通过玩家耳机播放的播客和音乐译文。节目声源的左右声道相差超过 8 dB 时，暂时隐藏对应字幕或歌词。")
                            VSwitch {
                                objectName: "set-gamesub-media-stereo-filter"
                                checked: veyra.preferences.gameSubMediaStereoFilter ?? true
                                onToggled: checked => veyra.setPreference("gameSubMediaStereoFilter", checked)
                            }
                        }
                        VRow {
                            objectName: "gamesub-hud-layout-row"
                            label: qsTr("使用自定义 HUD 布局")
                            hint: secGameSub.customHudAvailable
                                ? qsTr("开启时使用自定义布局，暂时锁定下方的预设位置与字号。关闭后恢复之前保存的预设。")
                                : qsTr("当前使用内置预设。请将编辑器导出的 hud-layout.json 放入 GameSub/ui，再重启播放器。")
                            VSwitch {
                                objectName: "set-gamesub-custom-hud"
                                enabled: secGameSub.customHudAvailable || secGameSub.customHudRequested
                                checked: secGameSub.customHudRequested
                                onToggled: checked => {
                                    if (!checked || secGameSub.customHudAvailable)
                                        veyra.setPreference("gameSubCustomHudEnabled", checked ? 1 : 0)
                                }
                            }
                        }
                        VRow {
                            objectName: "gamesub-offset-row"
                            label: qsTr("字幕时间微调")
                            hint: veyra.audioSyncMode === 0 && veyra.audioSyncLive
                                ? qsTr("已自动跟随音频延迟补偿（%1 ms）。如果字幕仍然偏快或偏慢，可拖动微调：正值让字幕提前，负值让字幕延后。").arg(veyra.audioCompensationMs.toFixed(0))
                                : qsTr("当字幕与声音不同步时可手动微调：向右拖（正值）让字幕提前出现，向左拖（负值）让字幕延后出现；双击右侧数值可直接输入。")
                            value: gamesubOffset.displayedValue + " ms"
                            VSlider {
                                id: gamesubOffset
                                objectName: "set-gamesub-offset"
                                from: -5000; to: 5000; stepSize: 1
                                value: veyra.gameSubOffsetMs || 0
                                valueFromModel: true; center: true
                                resettable: true; defaultValue: 0
                                live: false
                                onMoved: ms => veyra.gameSubOffsetMs = Math.round(ms)
                            }
                        }
                        VRow {
                            label: qsTr("电台/播客字幕库目录")
                            hint: veyra.gameSubDatabaseName.length > 0
                                ? qsTr("当前字幕库：%1（替换或放入新版数据库可覆盖内置库）").arg(veyra.gameSubDatabaseName)
                                : qsTr("未找到字幕库文件；请检查资源目录")
                            VButton {
                                objectName: "set-gamesub-open-dir"
                                ghost: true
                                text: qsTr("打开目录")
                                onClicked: veyra.openGameSubDirectory()
                            }
                        }
                        VRow {
                            objectName: "gamesub-language-pack-row"
                            label: qsTr("字幕语言包")
                            hint: qsTr("也可手动把语言包 ZIP 解压到资源目录的 languages 文件夹，再点刷新。")
                            RowLayout {
                                spacing: 8
                                VSelect {
                                    id: subtitlePackSelect
                                    objectName: "set-gamesub-language-pack"
                                    enabled: !veyra.gameSubUpdates.subtitleInstalling
                                    implicitWidth: 200
                                    readonly property string language: veyra.gameSubLanguage ?? "auto"
                                    options: {
                                        const choices = [{ id: "auto", label: qsTr("自动（跟随界面）") }]
                                        for (const pack of (veyra.gameSubAvailableLanguages ?? []))
                                            choices.push(pack)
                                        for (const pack of (veyra.gameSubUpdates.publishedLanguages ?? [])) {
                                            if (!choices.some(o => o.id.toLowerCase() === pack.id.toLowerCase()))
                                                choices.push(pack)
                                        }
                                        if (!choices.some(o => o.id.toLowerCase() === language.toLowerCase()))
                                            choices.push({ id: language, label: language })
                                        return choices
                                    }
                                    value: (options.find(o => o.id.toLowerCase() === language.toLowerCase()) || options[0]).label
                                    onPicked: id => veyra.gameSubLanguage = id
                                }
                                VButton {
                                    objectName: "reload-gamesub-language-pack"
                                    ghost: true
                                    text: qsTr("刷新")
                                    onClicked: veyra.reloadGameSubLanguage()
                                }
                            }
                        }
                    }
                    VEyebrow {
                        text: qsTr("LocalizationPlus 更新")
                        Layout.topMargin: 4
                        visible: updateGroup.visible
                    }
                    VGroup {
                        id: updateGroup
                        visible: veyra.gameSubUpdates.available || veyra.gameSubUpdates.subtitleAvailable
                            || veyra.gameSubUpdates.recognitionAvailable
                        Flow {
                            id: updateChecks
                            Layout.fillWidth: true
                            spacing: 8
                            VButton {
                                objectName: "check-gamesub-component-updates"
                                width: Math.min(implicitWidth, updateChecks.width)
                                visible: veyra.gameSubUpdates.available
                                text: qsTr("检查字幕组件更新")
                                enabled: !veyra.gameSubUpdates.busy
                                onClicked: veyra.gameSubUpdates.check(true)
                            }
                            VButton {
                                objectName: "check-gamesub-subtitle-updates"
                                width: Math.min(implicitWidth, updateChecks.width)
                                visible: veyra.gameSubUpdates.subtitleAvailable || veyra.gameSubUpdates.recognitionAvailable
                                text: qsTr("检查字幕更新")
                                enabled: !veyra.gameSubUpdates.busy && (subtitleUpdateRow.locale.length > 0
                                    || veyra.gameSubUpdates.recognitionAvailable)
                                onClicked: veyra.gameSubUpdates.checkSubtitles()
                            }
                        }
                        VRow {
                            id: subtitleUpdateRow
                            objectName: "gamesub-subtitle-update-row"
                            visible: veyra.gameSubUpdates.subtitleAvailable
                            readonly property var result: veyra.gameSubUpdates.subtitleResult ?? ({})
                            readonly property var modes: Object.values(result.resources ?? ({})).map(item => item.mode)
                            readonly property int availableCount: modes.filter(mode => mode === "available").length
                            readonly property string locale: veyra.gameSubUpdates.subtitleLanguage ?? ""
                            readonly property string languageName: (subtitlePackSelect.options.find(
                                option => option.id.toLowerCase() === locale.toLowerCase()) || {}).label || locale
                            label: qsTr("字幕更新")
                            hint: {
                                const notes = [qsTr("当前字幕语言：%1").arg(languageName)]
                                if (veyra.gameSubUpdates.subtitleInstalling)
                                    notes.push(qsTr("正在安装字幕，完成后将恢复显示。"))
                                else if (result.status === "checking")
                                    notes.push(qsTr("处理中…"))
                                else if (result.status === "legacy")
                                    notes.push(qsTr("当前发布版尚不支持在线字幕更新。"))
                                else if (result.status === "unpublished")
                                    notes.push(qsTr("该语言尚未发布字幕包。"))
                                else if (result.status === "error")
                                    notes.push(qsTr("字幕更新未完成，请重试。"))
                                else if (result.status === "ok") {
                                    if (availableCount)
                                        notes.push(qsTr("%1 项字幕资源可更新。").arg(availableCount))
                                    if (modes.some(mode => mode === "patch" || mode === "baseline"))
                                        notes.push(qsTr("已安装可用的字幕更新。"))
                                    if (modes.some(mode => mode === "incompatible-audio" || mode === "missing-audio"))
                                        notes.push(qsTr("部分字幕需要先更新指纹库。"))
                                    if (modes.includes("different-tier"))
                                        notes.push(qsTr("已安装社区版字幕，请手动更换。"))
                                    if (modes.includes("failed"))
                                        notes.push(qsTr("部分字幕更新未完成，请重试。"))
                                    if (notes.length === 1)
                                        notes.push(qsTr("当前语言的字幕已是最新。"))
                                }
                                return notes.join(" ")
                            }
                            VButton {
                                objectName: "install-gamesub-subtitle-updates"
                                text: qsTr("下载并安装")
                                visible: subtitleUpdateRow.availableCount > 0
                                enabled: !veyra.gameSubUpdates.busy
                                onClicked: veyra.gameSubUpdates.installSubtitles()
                            }
                        }
                        VRow {
                            id: recognitionUpdateRow
                            objectName: "gamesub-recognition-update-row"
                            visible: veyra.gameSubUpdates.recognitionAvailable
                            readonly property var result: veyra.gameSubUpdates.recognitionResult ?? ({})
                            readonly property var items: Object.values(result.resources ?? ({}))
                            readonly property var patches: items.filter(item => item.mode === "available")
                            readonly property var full: items.filter(item => item.mode === "full-required")
                            readonly property int patchCount: patches.length
                            readonly property real downloadMB: patches.reduce((sum, item) => sum + item.bytes, 0) / (1024 * 1024)
                            label: qsTr("指纹库更新")
                            hint: {
                                if (veyra.gameSubUpdates.recognitionPending)
                                    return qsTr("将在下次启动时下载并安装指纹库更新。")
                                if (result.status === "checking") return qsTr("处理中…")
                                if (result.status === "error") return qsTr("指纹库更新检查或安排失败，请重试。")
                                if (result.status === "disabled") return qsTr("字幕组件更新检查已停用")
                                if (result.status !== "ok") return qsTr("检查字幕更新时一并检查指纹库。")
                                const notes = []
                                if (patchCount)
                                    notes.push(qsTr("%1 个指纹库可更新，需下载 %2 MiB。")
                                        .arg(patchCount).arg(downloadMB.toLocaleString(Qt.locale(), 'f', 1)))
                                if (full.length) notes.push(qsTr("部分指纹库没有适用的增量包，请使用完整库。"))
                                return notes.length ? notes.join(" ") : qsTr("没有可用的指纹库更新。")
                            }
                            RowLayout {
                                spacing: 8
                                VButton {
                                    objectName: "queue-gamesub-recognition-updates"
                                    text: qsTr("安排指纹库更新")
                                    visible: recognitionUpdateRow.patchCount > 0 && !veyra.gameSubUpdates.recognitionPending
                                    enabled: !veyra.gameSubUpdates.busy
                                    onClicked: veyra.gameSubUpdates.queueRecognition()
                                }
                                VButton {
                                    objectName: "restart-gamesub-recognition-updates"
                                    text: qsTr("重启完成更新")
                                    visible: veyra.gameSubUpdates.recognitionPending
                                    enabled: !veyra.gameSubUpdates.busy
                                    onClicked: veyra.restartApplication()
                                }
                                VButton {
                                    objectName: "download-gamesub-full-recognition"
                                    text: qsTr("查看完整库")
                                    visible: recognitionUpdateRow.full.some(item => item.full_url)
                                        && !veyra.gameSubUpdates.recognitionPending
                                    enabled: !veyra.gameSubUpdates.busy
                                    onClicked: veyra.gameSubUpdates.openFullRecognition()
                                }
                            }
                        }
                        VRow {
                            visible: veyra.gameSubUpdates.available
                            label: qsTr("字幕组件")
                            hint: veyra.gameSubUpdates.pending ? qsTr("更新已下载，下次启动生效")
                                : veyra.gameSubUpdates.plugin > 0 ? qsTr("有可用更新")
                                : qsTr("与 Veyra 主程序分开更新")
                            VButton {
                                text: qsTr("下载更新")
                                visible: veyra.gameSubUpdates.plugin > 0
                                enabled: !veyra.gameSubUpdates.busy && !veyra.gameSubUpdates.pending
                                onClicked: veyra.gameSubUpdates.download()
                            }
                        }
                        VRow {
                            visible: veyra.gameSubUpdates.available
                            label: qsTr("组件更新源")
                            hint: qsTr("可修改下载地址及备用顺序")
                            VButton {
                                text: qsTr("编辑配置")
                                enabled: !veyra.gameSubUpdates.busy
                                onClicked: veyra.gameSubUpdates.editSources()
                            }
                        }
                        VRow {
                            visible: (veyra.gameSubUpdates.database.version || "").length > 0
                                && (!recognitionUpdateRow.visible || recognitionUpdateRow.result.status !== "ok")
                            label: qsTr("语音识别库有更新")
                            hint: veyra.gameSubUpdates.database.notes || ""
                            VButton {
                                visible: (veyra.gameSubUpdates.database.url || "").length > 0
                                text: qsTr("查看下载")
                                onClicked: veyra.gameSubUpdates.openDatabase()
                            }
                        }
                    }
                    VEyebrow { text: qsTr("电台与播客"); Layout.topMargin: 4 }
                    VGroup {
                        objectName: "gamesub-radio-group"
                        VRow {
                            objectName: "gamesub-radio-enabled-row"
                            label: qsTr("电台与播客字幕")
                            hint: qsTr("开启后显示车内电台主持人发言、电台广告以及播客节目字幕；播放电台或音乐时会自动优先显示，不与路人对话混在一起。")
                            VSwitch {
                                objectName: "set-gamesub-radio"
                                checked: secGameSub.radioEnabled
                                onToggled: checked => veyra.setPreference("gameSubRadioEnabled", checked ? 1 : 0)
                            }
                        }
                        GameSubLanguageRow {
                            objectName: "gamesub-radio-language-row"
                            controlName: "set-gamesub-radio-language"
                            preferenceKey: "gameSubRadioDisplayMode"
                            hint: qsTr("单独设置电台主持人、广告和播客的字幕语言。")
                            enabled: secGameSub.radioEnabled
                        }
                        VRow {
                            objectName: "gamesub-size-row"
                            label: qsTr("对白字幕大小")
                            hint: qsTr("调整电台、播客和路人 NPC 对白字幕的字体大小，不影响音乐歌词与警用电台。")
                            enabled: !secGameSub.customHudActive && (secGameSub.radioEnabled || secGameSub.npcEnabled)
                            opacity: enabled ? 1 : 0.5
                            VSeg {
                                objectName: "set-gamesub-size"
                                options: [{ id: "0", label: qsTr("小") }, { id: "1", label: qsTr("中") }, { id: "2", label: qsTr("大") }]
                                current: String(veyra.preferences.gameSubSize ?? 1)
                                onPicked: id => veyra.setPreference("gameSubSize", Number(id))
                            }
                        }
                        VRow {
                            objectName: "gamesub-position-row"
                            label: qsTr("对白字幕位置")
                            hint: secGameSub.belowDialogueAllowed
                                ? qsTr("选择电台、播客与路人字幕的显示位置，自动避开游戏自带字幕；放在上部也会避让警情面板。")
                                : qsTr("双语") + "： " + qsTr("官方字幕下方") + " → " + qsTr("官方字幕上方")
                            enabled: !secGameSub.customHudActive && (secGameSub.radioEnabled || secGameSub.npcEnabled)
                            opacity: enabled ? 1 : 0.5
                            VSeg {
                                objectName: "set-gamesub-position"
                                options: [{ id: "1", label: qsTr("上部") },
                                          { id: "2", label: qsTr("官方字幕上方") },
                                          { id: "0", label: qsTr("官方字幕下方"), disabled: !secGameSub.belowDialogueAllowed }]
                                current: secGameSub.dialoguePosition === 0 && !secGameSub.belowDialogueAllowed
                                    ? "2" : String(secGameSub.dialoguePosition)
                                onPicked: id => {
                                    if (id !== "0" || secGameSub.belowDialogueAllowed)
                                        veyra.setPreference("gameSubPosition", Number(id))
                                }
                            }
                        }
                    }
                    VEyebrow { text: qsTr("路人 NPC"); Layout.topMargin: 4 }
                    VGroup {
                        objectName: "gamesub-npc-group"
                        VRow {
                            objectName: "gamesub-npc-enabled-row"
                            label: qsTr("路人 NPC 字幕")
                            hint: qsTr("开启后显示街头行人、商店等环境路人的闲聊字幕。播放电台或歌曲时会自动让位。")
                            VSwitch {
                                objectName: "set-gamesub-npc"
                                checked: secGameSub.npcEnabled
                                onToggled: checked => veyra.setPreference("gameSubNpcEnabled", checked ? 1 : 0)
                            }
                        }
                        GameSubLanguageRow {
                            objectName: "gamesub-npc-language-row"
                            controlName: "set-gamesub-npc-language"
                            preferenceKey: "gameSubNpcDisplayMode"
                            hint: qsTr("单独设置路人字幕语言。")
                            enabled: secGameSub.npcEnabled
                        }
                        NpcSubtitleModeRow {
                            bridge: veyra
                            enabled: secGameSub.npcEnabled
                            opacity: enabled ? 1 : 0.5
                        }
                    }
                    VEyebrow { text: qsTr("音乐歌词"); Layout.topMargin: 4 }
                    VGroup {
                        objectName: "gamesub-lyrics-group"
                        VRow {
                            objectName: "gamesub-lyrics-enabled-row"
                            label: qsTr("音乐歌词字幕")
                            hint: qsTr("开启后在识别到电台歌曲时显示逐句滚动歌词；关闭后不再显示任何音乐歌词、歌名或歌手信息。")
                            VSwitch {
                                objectName: "set-gamesub-lyrics"
                                checked: secGameSub.lyricsEnabled
                                onToggled: checked => veyra.setPreference("gameSubLyricsEnabled", checked ? 1 : 0)
                            }
                        }
                        GameSubLanguageRow {
                            objectName: "gamesub-lyrics-language-row"
                            controlName: "set-gamesub-lyrics-language"
                            preferenceKey: "gameSubLyricsDisplayMode"
                            hint: qsTr("单独设置音乐歌词的语言。")
                            enabled: secGameSub.lyricsEnabled
                        }
                        VRow {
                            objectName: "gamesub-lyrics-size-row"
                            label: qsTr("歌词字号")
                            hint: qsTr("单独调整滚动歌词的文字大小，不影响电台播客、路人或警用电台字幕。")
                            enabled: !secGameSub.customHudActive && secGameSub.lyricsEnabled
                            opacity: enabled ? 1 : 0.5
                            VSeg {
                                objectName: "set-gamesub-lyrics-size"
                                options: [{id:"0",label:qsTr("小")},{id:"1",label:qsTr("中")},{id:"2",label:qsTr("大")}]
                                current: String(veyra.preferences.gameSubLyricsSize ?? 1)
                                onPicked: id => veyra.setPreference("gameSubLyricsSize", Number(id))
                            }
                        }
                        VRow {
                            objectName: "gamesub-lyrics-position-row"
                            label: qsTr("歌词位置")
                            hint: qsTr("选择歌词停靠在画面哪一侧：“左/右”附带显示歌名与歌手，“上/下”仅显示精简歌词。")
                            enabled: !secGameSub.customHudActive && secGameSub.lyricsEnabled
                            opacity: enabled ? 1 : 0.5
                            VSeg {
                                objectName: "set-gamesub-lyrics-position"
                                options: [{id:"2",label:qsTr("上")},{id:"3",label:qsTr("下")},
                                          {id:"1",label:qsTr("左")},{id:"0",label:qsTr("右")}]
                                current: String(veyra.preferences.gameSubLyricsPosition ?? 0)
                                onPicked: id => veyra.setPreference("gameSubLyricsPosition", Number(id))
                            }
                        }
                    }
                    VEyebrow { text: qsTr("警用电台"); Layout.topMargin: 4 }
                    VGroup {
                        objectName: "gamesub-police-group"
                        VRow {
                            objectName: "gamesub-police-enabled-row"
                            label: qsTr("警用电台字幕")
                            hint: qsTr("开启后在画面左上区域独立显示警方调度与警员无线电播报字幕，不遮挡底部对白；关闭后同时隐藏警方情报面板。")
                            VSwitch {
                                objectName: "set-gamesub-police"
                                checked: secGameSub.policeEnabled
                                onToggled: checked => veyra.setPreference("gameSubPoliceEnabled", checked ? 1 : 0)
                            }
                        }
                        GameSubLanguageRow {
                            objectName: "gamesub-police-language-row"
                            controlName: "set-gamesub-police-language"
                            preferenceKey: "gameSubPoliceLanguageMode"
                            label: qsTr("播报字幕语言")
                            hint: qsTr("只调整无线电逐句播报的语言。警情面板和说话人标签仍用中文。")
                            enabled: secGameSub.policeEnabled
                        }
                        VRow {
                            objectName: "gamesub-police-radio-size-row"
                            label: qsTr("警频字幕字号")
                            hint: qsTr("一起调整警频译文、原文和说话人标签的字号，不影响警情卡。")
                            enabled: !secGameSub.customHudActive && secGameSub.policeEnabled
                            opacity: enabled ? 1 : 0.5
                            VSeg {
                                objectName: "set-gamesub-police-radio-size"
                                options: [{id:"0",label:qsTr("小")},{id:"1",label:qsTr("中")},{id:"2",label:qsTr("大")}]
                                current: String(veyra.preferences.gameSubPoliceRadioSize ?? 1)
                                onPicked: id => veyra.setPreference("gameSubPoliceRadioSize", Number(id))
                            }
                        }
                        VRow {
                            objectName: "gamesub-police-display-row"
                            label: qsTr("警用电台显示")
                            hint: qsTr("简洁播报：仅显示警用电台逐句字幕，画面更清爽；详细信息：额外在所选位置显示警方情报面板（目视状态、最后位置、载具与增援动态）。")
                            enabled: Number(veyra.preferences.gameSubPoliceEnabled ?? 1) !== 0
                            opacity: enabled ? 1 : 0.5
                            VSeg {
                                objectName: "set-gamesub-police-display-mode"
                                options: [{id:"0",label:qsTr("简洁播报")},
                                          {id:"1",label:qsTr("详细信息")}]
                                current: String(veyra.preferences.gameSubPoliceDisplayMode ?? 1)
                                onPicked: id => veyra.setPreference("gameSubPoliceDisplayMode", Number(id))
                            }
                        }
                        VRow {
                            objectName: "gamesub-police-radio-position-row"
                            label: qsTr("警用无线电位置")
                            hint: qsTr("小地图上方往上叠放；通缉状态下方向下叠放。")
                            enabled: !secGameSub.customHudActive && secGameSub.policeEnabled
                            opacity: enabled ? 1 : 0.5
                            VSelect {
                                objectName: "set-gamesub-police-radio-position"
                                implicitWidth: 172
                                options: [{id:"0",label:qsTr("左上角")},
                                          {id:"1",label:qsTr("右下角")},
                                          {id:"2",label:qsTr("小地图上方")},
                                          {id:"3",label:qsTr("通缉状态下方")}]
                                value: (options.find(o => Number(o.id) === Number(
                                    veyra.preferences.gameSubPoliceRadioPosition ?? veyra.preferences.gameSubPolicePosition ?? 0))
                                    || options[0]).label
                                onPicked: id => veyra.setPreference("gameSubPoliceRadioPosition", Number(id))
                            }
                        }
                        VRow {
                            objectName: "gamesub-police-status-position-row"
                            label: qsTr("详细情报位置")
                            hint: qsTr("两者都在右下时，无线电叠在情报卡上方。")
                            enabled: !secGameSub.customHudActive && secGameSub.policeEnabled
                                && Number(veyra.preferences.gameSubPoliceDisplayMode ?? 1) === 1
                            opacity: enabled ? 1 : 0.5
                            VSeg {
                                objectName: "set-gamesub-police-status-position"
                                options: [{id:"0",label:qsTr("左上角")}, {id:"1",label:qsTr("右下角")}]
                                current: String(veyra.preferences.gameSubPoliceStatusPosition ?? veyra.preferences.gameSubPolicePosition ?? 0)
                                onPicked: id => veyra.setPreference("gameSubPoliceStatusPosition", Number(id))
                            }
                        }
                    }
                }

                // --- 音频 ---
                ColumnLayout {
                    id: secAudio
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "audio"
                    VH1 { text: qsTr("音频") }
                    Text {
                        text: qsTr("声音同步、音量与输出设备。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        VRow {
                            label: qsTr("声音同步")
                            hint: veyra.audioSyncMode === 0 ? (veyra.audioSyncLive ? qsTr("软件估算补偿 ") + veyra.audioCompensationMs.toFixed(0) + " ms" : qsTr("自动估算 · 采集卡 / PS5 实时输入时生效"))
                                  : veyra.audioSyncMode === 1 ? qsTr("手动偏移 · 实时输入时生效") : qsTr("关闭补偿")
                            VSeg {
                                options: [{ id: "0", label: qsTr("自动估算") }, { id: "1", label: qsTr("手动") }, { id: "2", label: qsTr("关闭", "off") }]
                                current: String(veyra.audioSyncMode)
                                onPicked: id => veyra.audioSyncMode = Number(id)
                            }
                        }
                        VRow {
                            label: qsTr("音频偏移")
                            hint: qsTr("正值延后音频")
                            value: veyra.audioOffsetMs + " ms"
                            VSlider {
                                implicitWidth: 150
                                center: true
                                from: -250; to: 250; value: veyra.audioOffsetMs; enabledControl: veyra.audioSyncMode === 1
                                onMoved: veyra.audioOffsetMs = Math.round(value)
                            }
                        }
                        VRow {
                            label: qsTr("音量")
                            value: Math.round(veyra.volume * 100) + "%"
                            VSlider {
                                objectName: "settings-volume"
                                implicitWidth: 150
                                from: 0; to: veyra.maximumVolume; value: veyra.volume; inputScale: 100
                                valueFromModel: true; defaultValue: 1
                                onMoved: veyra.volume = value
                            }
                        }
                    }
                    VGroup {
                        VRow {
                            label: qsTr("输出设备与下混")
                            hint: veyra.audioOutputStatus
                            VButton { text: qsTr("音频设置…"); onClicked: veyra.openAudioDialog() }
                        }
                    }
                }

                // --- 性能与诊断 ---
                ColumnLayout {
                    id: secPerf
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "perf"
                    VH1 { text: qsTr("性能与诊断") }
                    Text {
                        text: qsTr("一键卡顿诊断、显卡调度优先级、送显缩放与全屏帧率。默认设置适合绝大多数电脑。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        VRow {
                            objectName: "set-perf-diagnostics-primary"
                            readonly property var diag: veyra.perfDiagnostics
                            function clock(seconds) {
                                const s = Math.max(0, Math.floor(seconds))
                                return String(Math.floor(s / 60)).padStart(2, "0") + ":" + String(s % 60).padStart(2, "0")
                            }
                            label: qsTr("一键性能诊断（卡顿自动体检）")
                            hint: !diag ? ""
                                  : diag.state === "recording" ? qsTr("记录中 %1 / %2 · 觉得卡时按 Ctrl+Alt+M 标记").arg(clock(diag.elapsedSeconds)).arg(clock(diag.durationSeconds))
                                  : diag.state === "analyzing" ? qsTr("正在分析…")
                                  : diag.state === "done" ? diag.headline
                                  : diag.state === "failed" ? diag.message
                                  : qsTr("录 3–10 分钟，自动定位掉帧/卡顿/显存/设置冲突原因并生成报告；也可直接点击专业页「性能球」打开")
                            VButton {
                                objectName: "set-perf-diagnostics-primary-open"
                                primary: true
                                text: parent.diag && parent.diag.state === "idle" ? qsTr("开始诊断…") : qsTr("查看进度")
                                onClicked: root.requestPage("perf-diagnostics")
                            }
                        }
                    }
                    VGroup {
                        VRow {
                            label: qsTr("GPU 优先级")
                            hint: veyra.gpuPriorityStatus + qsTr("。默认使用「实时」。自动模式在窗口使用「高」，全屏确认直出后可切到「实时」。")
                            VSeg {
                                objectName: "set-gpu-priority"
                                options: [{ id: "auto", label: qsTr("自动") }, { id: "normal", label: qsTr("普通") }, { id: "high", label: qsTr("高") }, { id: "realtime", label: qsTr("实时") }]
                                current: veyra.gpuPriorityMode
                                onPicked: id => veyra.setPreference("gpuPriority", id)
                            }
                        }
                        VRow {
                            label: qsTr("送显画面缩放")
                            hint: qsTr("默认高质量（Lanczos-2 AA 抗混叠），全屏和窗口缩放更清晰锐利；中端显卡高刷吃紧时可切「省性能」（双线性）。")
                            VSeg {
                                objectName: "set-present-scaling"
                                options: [{ id: "high", label: qsTr("高质量（默认）") }, { id: "fast", label: qsTr("省性能") }]
                                current: (veyra.preferences.presentScaling || "high") === "fast" ? "fast" : "high"
                                onPicked: id => veyra.setPreference("presentScaling", id)
                            }
                        }
                        VRow {
                            // G2b (deep-perf 2026-11-30): option, default off.
                            label: qsTr("处理尺寸跟随显示器")
                            hint: qsTr("默认关闭。片源比显示器大且没开超分时，按显示器尺寸做 NR 和补帧（例如 4K 片源在 1440p 屏上按 1440p 处理），省一部分 GPU；录像、回放、虚拟摄像机和截图也变成显示器尺寸。下次打开视频或重建处理链时生效")
                            VSwitch {
                                objectName: "set-process-at-display-size"
                                checked: veyra.preferences.processAtDisplaySize === true
                                onToggled: v => veyra.setPreference("processAtDisplaySize", v)
                            }
                        }
                        VRow {
                            label: qsTr("启动时预热增强组件")
                            hint: !veyra.enhancementPrewarmAvailable
                                  ? qsTr("当前显卡不支持预热")
                                  : qsTr("默认关闭。开启后首页空闲时预先准备已启用的单层 NR 或超分，首次打开约快 2 秒；准备好后会一直占用约 0.8–1.8 GB 显存，直到打开视频")
                            VSwitch {
                                objectName: "set-prewarm-enhancement"
                                enabled: veyra.enhancementPrewarmAvailable
                                checked: veyra.preferences.prewarmEnhancement === true
                                onToggled: v => veyra.setPreference("prewarmEnhancement", v)
                            }
                        }
                        VRow {
                            // R5 (deep-perf 2026-11-30): setting, default off.
                            label: qsTr("启动时只预热 NVIDIA 核心")
                            hint: !veyra.enhancementPrewarmAvailable
                                  ? qsTr("当前显卡不支持预热")
                                  : qsTr("默认关闭。首页空闲时只建立 NVIDIA 增强核心（不预建效果），可缩短首次打开已启用 NR 或超分的视频的等待时间。预热会占用显存和驱动对象，直到打开视频。上一项开启时以上一项为准")
                            VSwitch {
                                objectName: "set-prewarm-ngx-core"
                                enabled: veyra.enhancementPrewarmAvailable
                                checked: veyra.preferences.prewarmNgxCore === true
                                onToggled: v => veyra.setPreference("prewarmNgxCore", v)
                            }
                        }
                        VRow {
                            label: qsTr("GPU 占用监控")
                            hint: qsTr("专业页「GPU 占用」只统计这一块显卡") + (veyra.gpuMonitorName ? qsTr("；当前：") + veyra.gpuMonitorName : "")
                            VSelect {
                                objectName: "set-monitor-gpu"
                                implicitWidth: 230
                                options: veyra.gpuMonitorChoices
                                value: (options.find(o => o.id === (veyra.preferences.monitorGpu || "")) || options[0] || { label: "—" }).label
                                onPicked: id => veyra.setPreference("monitorGpu", id)
                            }
                        }
                        VRow {
                            label: qsTr("同时用这块显卡运算")
                            hint: veyra.computeGpuHint
                            VSwitch {
                                objectName: "set-compute-gpu"
                                checked: veyra.preferences.computeOnMonitorGpu === true
                                onToggled: v => veyra.setPreference("computeOnMonitorGpu", v)
                            }
                        }
                        VRow {
                            label: qsTr("全屏帧率")
                            hint: qsTr("在视频上显示提交 FPS、上屏 FPS 和真实上屏 1% Low（允许撕裂或 XeSS 模式下上屏与 1% Low 显示 --）。全屏时按 %1 切换。").arg(veyra.shortcuts.fullscreenStats || qsTr("快捷键"))
                            VSwitch {
                                objectName: "fullscreen-frame-stats"
                                checked: !!veyra.preferences.fullscreenFrameStats
                                onToggled: v => veyra.setPreference("fullscreenFrameStats", v)
                            }
                        }
                        VRow {
                            label: qsTr("帧率显示位置")
                            visible: !!veyra.preferences.fullscreenFrameStats
                            VSelect {
                                objectName: "fullscreen-frame-stats-corner"
                                options: [{id:"0",label:qsTr("左上")},{id:"1",label:qsTr("右上")},
                                          {id:"2",label:qsTr("左下")},{id:"3",label:qsTr("右下")}]
                                value: options[veyra.preferences.fullscreenFrameStatsCorner ?? 1].label
                                onPicked: id => veyra.setPreference("fullscreenFrameStatsCorner", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("全屏显存增长保护")
                            hint: qsTr("检测异常增长时自动退出全屏；默认关闭")
                            VSwitch {
                                objectName: "set-fullscreen-memory-protection"
                                checked: !!veyra.preferences.fullscreenMemoryProtection
                                onToggled: v => veyra.setPreference("fullscreenMemoryProtection", v)
                            }
                        }
                    }
                }

                // --- 兼容 ---
                ColumnLayout {
                    id: secCompat
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "compat"
                    VH1 { text: qsTr("兼容") }
                    Text {
                        text: qsTr("界面绘制、OBS、监控软件兼容需重启；HDR 补帧兼容可在播放中切换。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        VRow {
                            // 界面绘制 (veyra/ui/InterfaceRenderer.h, read by main.cpp at start).
                            // Software by default: no swapchain or D3D12 device of its own for
                            // overlays to hook, and no video memory. OBS 游戏采集兼容 and
                            // 监控软件兼容 still draw in software when GPU is chosen.
                            readonly property bool gpuChosen: veyra.preferences.uiRenderer === "gpu"
                            label: qsTr("界面绘制")
                            hint: gpuChosen
                                  ? (!veyra.softwareUiActive
                                     ? qsTr("显卡绘制：动画更顺，带阴影与模糊；占用显存和 GPU，可能与小飞机等监控软件冲突")
                                     : veyra.obsGameCaptureActive
                                       ? qsTr("直播 / OBS 兼容生效时，界面始终软件绘制")
                                       : veyra.overlayCompatActive
                                         ? qsTr("本次检测到监控软件，仍用软件绘制（监控软件兼容：自动）")
                                         : qsTr("重启后生效"))
                                  : (veyra.softwareUiActive
                                     ? qsTr("软件绘制：兼容性最好，不占显存，不和视频抢 GPU；部分阴影与模糊简化")
                                     : qsTr("重启后生效"))
                            VSeg {
                                objectName: "set-ui-renderer"
                                options: [{ id: "software", label: qsTr("软件") }, { id: "gpu", label: "GPU" }]
                                current: veyra.preferences.uiRenderer === "gpu" ? "gpu" : "software"
                                onPicked: id => {
                                    // A restart changes the renderer unless a compatibility rule
                                    // keeps the interface in software anyway.
                                    const changes = id === "gpu"
                                        ? veyra.softwareUiActive && !veyra.obsGameCaptureActive
                                          && !((veyra.preferences.overlayCompat || "auto") === "auto" && veyra.presentationOverlayRunning())
                                        : !veyra.softwareUiActive
                                    if (veyra.setPreference("uiRenderer", id) && changes)
                                        obsRestart.open()
                                }
                            }
                        }
                        VRow {
                            label: qsTr("HDR 补帧闪黑兼容")
                            hint: qsTr("默认关闭。仅 NVIDIA HDR10 补帧时生效；4K 额外约 32 MiB 显存，可能增加 GPU 开销。切换时画面可能短暂停顿。")
                            VSwitch {
                                objectName: "set-hdr-fg-compatibility"
                                checked: !!veyra.preferences.hdrFgCompatibility
                                onToggled: v => veyra.setPreference("hdrFgCompatibility", v)
                            }
                        }
                        VRow {
                            // O1 (deep-perf 2026-11-30): 直播 / OBS 兼容, replacing the on/off
                            // "OBS 游戏采集兼容" (its saved value still selects 开). In effect when
                            // on, or on 自动 while OBS runs: GPU priority at most High (Realtime
                            // starved other programs, OBS included), the interface drawn in
                            // software (decided at start), and a hint when the output rate is
                            // not a whole multiple of a 60 fps canvas.
                            id: obsCompatRow
                            readonly property string mode: {
                                const m = veyra.preferences.obsCompat || ""
                                return m === "auto" || m === "on" || m === "off" ? m
                                     : (veyra.preferences.obsGameCapture === true ? "on"
                                        : veyra.preferences.obsGameCapture === false ? "off" : "auto")
                            }
                            label: qsTr("直播 / OBS 兼容")
                            hint: mode === "off"
                                  ? qsTr("不做直播适配；GPU 优先级为“实时”时，OBS 合成和编码可能掉帧")
                                  : veyra.obsCompatActive
                                    ? (veyra.softwareUiActive
                                        ? qsTr("生效中：GPU 优先级最高用“高”，界面软件绘制。OBS 可用游戏采集或 Veyra 虚拟摄像机；窗口采集选 Windows 图形捕获，会带上菜单和提示。")
                                        : qsTr("GPU 优先级最高用“高”。重启 Veyra 后界面将使用软件绘制。"))
                                    : mode === "auto"
                                      ? qsTr("检测到 OBS 运行时自动生效：GPU 优先级最高用“高”，界面软件绘制")
                                      : qsTr("始终生效：GPU 优先级最高用“高”，界面软件绘制")
                            VSeg {
                                objectName: "set-obs-compat"
                                options: [{ id: "auto", label: qsTr("自动") }, { id: "on", label: qsTr("开") }, { id: "off", label: qsTr("关闭", "off") }]
                                current: obsCompatRow.mode
                                onPicked: id => {
                                    // The interface renderer is chosen at start: offer a restart when
                                    // this choice would change it now (GPU drawing chosen).
                                    if (veyra.setPreference("obsCompat", id)
                                            && veyra.preferences.uiRenderer === "gpu"
                                            && veyra.obsCompatActive !== veyra.obsGameCaptureActive)
                                        obsRestart.open()
                                }
                            }
                        }
                        DialogNote {
                            text: qsTr("直播建议开启 Veyra 虚拟摄像机，在 OBS 中添加「视频采集设备」，选择 Veyra Virtual Camera。")
                        }
                        VRow {
                            // RivaTuner (MSI Afterburner's OSD), NVIDIA's in-game overlay and GamePP: see
                            // main.cpp. Auto draws the interface in software when one runs at start, so
                            // they only hook the video. With 界面绘制 = 软件 (the default) the interface
                            // is drawn in software anyway, and this choice changes nothing.
                            id: overlayCompatRow
                            readonly property bool automatic: (veyra.preferences.overlayCompat || "auto") === "auto"
                            readonly property bool gpuChosen: veyra.preferences.uiRenderer === "gpu"
                            label: qsTr("监控软件兼容")
                            hint: veyra.obsGameCaptureActive
                                  ? qsTr("直播 / OBS 兼容已让界面软件绘制，小飞机 OSD 只显示在视频上")
                                  : !gpuChosen
                                  ? qsTr("只在“界面绘制”选 GPU 时起作用；软件绘制时小飞机 OSD 只显示在视频上")
                                  : (automatic !== veyra.overlayCompatActive && (veyra.overlayCompatActive || veyra.presentationOverlayRunning()))
                                    ? qsTr("重启后生效")
                                    : veyra.overlayCompatActive
                                      ? qsTr("监控兼容绘制已启用：OSD 只显示在视频上；部分阴影与模糊简化")
                                      : automatic
                                        ? qsTr("启动时检测到小飞机（RTSS）、NVIDIA 信息浮窗或游戏加加就改用软件绘制界面，它们只显示在视频上")
                                        : qsTr("界面始终用显卡绘制；小飞机 OSD 不在 Veyra 里显示；开着 NVIDIA 信息浮窗或游戏加加时可能卡死")
                            VSeg {
                                objectName: "set-overlay-compat"
                                options: [{ id: "auto", label: qsTr("自动") }, { id: "off", label: qsTr("关闭") }]
                                current: veyra.preferences.overlayCompat || "auto"
                                onPicked: id => {
                                    if (veyra.setPreference("overlayCompat", id) && !veyra.obsGameCaptureActive
                                            && overlayCompatRow.gpuChosen
                                            && (id === "auto") !== veyra.overlayCompatActive
                                            && (veyra.overlayCompatActive || veyra.presentationOverlayRunning()))
                                        obsRestart.open()
                                }
                            }
                        }
                        VRow {
                            objectName: "set-vfg-ada-lock"
                            visible: !!veyra.vfgAdaMediumLocked || !!veyra.isAdaGpu
                            label: qsTr("NVIDIA VFG 中档故障锁（RTX 40）")
                            hint: !!veyra.vfgAdaMediumLocked
                                  ? qsTr("已生效：此前检测到 VFG 中档触发 CUDA 显存故障，当前已自动避开中档（保留高档或改用低档）。更新驱动或重启显卡后可清除记录重试。")
                                  : qsTr("当前未锁定。RTX 40 建议优先使用 VFG 高档、高+低或低档，以避开 NVIDIA SDK 中档已知显存故障。")
                            VButton {
                                objectName: "set-vfg-ada-clear-lock"
                                text: qsTr("清除记录")
                                ghost: true
                                enabled: !!veyra.vfgAdaMediumLocked
                                onClicked: if (veyra.clearVfgAdaMediumLock) veyra.clearVfgAdaMediumLock()
                            }
                        }
                        VRow {
                            id: fsr4Win10Row
                            objectName: "set-fsr4-win10-unlock"
                            readonly property var fsr4Cap: (veyra.effectCapabilities || {}).fsr4 || ({})
                            readonly property bool agilityPresent: fsr4Cap.agilityPresent === true
                            visible: fsr4Cap.win10Eligible === true
                            label: qsTr("Windows 10 FSR 4 ML 补帧解锁（实验）")
                            hint: agilityPresent
                                  ? qsTr("已检测到 agility\\D3D12Core.dll（Shader Model 6.6）。开启并重启 Veyra 后，可在 Windows 10 + RX 9000 上尝试启用 FSR 4 ML 补帧；默认关闭。")
                                  : qsTr("未检测到 agility\\D3D12Core.dll（DirectX 12 Agility SDK）。请先将微软签名的 D3D12Core.dll 放入程序目录的 agility 文件夹，再开启并重启 Veyra。")
                            VSwitch {
                                objectName: "set-fsr4-win10-unlock-switch"
                                checked: veyra.preferences.fsr4Win10Unlock === true
                                onToggled: v => {
                                    if (veyra.setPreference("fsr4Win10Unlock", v))
                                        obsRestart.open()
                                }
                            }
                        }
                    }
                    VGroup {
                        objectName: "set-smooth-motion"
                        VRow {
                            label: qsTr("NVIDIA Smooth Motion 开启说明")
                            hint: qsTr("NVIDIA 驱动级 AI 插帧，请勿与软件内补帧同时叠加")
                            VButton {
                                text: smoothHelp.visible ? qsTr("收起") : qsTr("查看")
                                ghost: true
                                onClicked: smoothHelp.visible = !smoothHelp.visible
                            }
                        }
                        Text {
                            id: smoothHelp
                            visible: false
                            Layout.fillWidth: true
                            Layout.leftMargin: 12; Layout.rightMargin: 12; Layout.bottomMargin: 10
                            text: qsTr("只用驱动补帧时：在专业模式的补帧页关闭补帧，再到 NVIDIA App 打开 Smooth Motion（AI 插帧）。") + "\n"
                                  + qsTr("只用软件内补帧（VFG / DLSS / XeSS）时：请到 NVIDIA App 关闭 Smooth Motion，避免双重插帧卡顿。")
                            color: Theme.t2
                            font.family: Theme.fontUi
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                            lineHeight: 1.3
                        }
                    }
                }

                // --- PS5 串流 --------------------------------------------
                ColumnLayout {
                    id: secPs5
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "ps5"
                    VH1 { text: qsTr("PS5 串流") }
                    Text {
                        text: qsTr("主机配对凭据加密保存在用户数据目录。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                    }
                    VGroup {
                        VRow {
                            label: qsTr("已保存主机")
                            hint: (veyra.ps5.host || "").length > 0 ? veyra.ps5.host + (veyra.remotePlayState.length > 0 ? " · " + veyra.remotePlayState : "") : qsTr("还没有配对的主机")
                            VButton { text: qsTr("管理"); onClicked: veyra.openPs5Dialog() }
                        }
                        VRow {
                            label: qsTr("画质")
                            VSelect {
                                objectName: "set-ps5-quality"
                                implicitWidth: 170
                                readonly property var qualities: [{ id: "0", label: "720p · 30 fps" }, { id: "1", label: "720p · 60 fps" }, { id: "2", label: "1080p · 30 fps" }, { id: "3", label: "1080p · 60 fps" }]
                                options: qualities
                                value: qualities[veyra.ps5.quality || 0].label
                                onPicked: id => veyra.ps5Set("quality", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("编码")
                            hint: qsTr("HDR 需要 PS5 实际输出 HDR 且 Windows HDR 开启")
                            VSeg {
                                objectName: "set-ps5-codec"
                                options: [{ id: "0", label: "H.264" }, { id: "1", label: "H.265" }, { id: "2", label: "H.265 HDR" }]
                                current: String(veyra.ps5.codec || 0)
                                onPicked: id => veyra.ps5Set("codec", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("请求码率")
                            hint: qsTr("发给 PS5 的带宽请求，主机不保证达到")
                            VSelect {
                                objectName: "set-ps5-bitrate"
                                implicitWidth: 130
                                readonly property var bitrates: [5, 10, 15, 20, 30, 50, 80, 100].map((m, i) => ({ id: String(i), label: m + " Mbps" }))
                                options: bitrates
                                value: bitrates[veyra.ps5.bitrate || 0].label
                                onPicked: id => veyra.ps5Set("bitrate", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("PSN 账号")
                            hint: qsTr("按指南用索尼官方登录获取 Account ID，再到 PS5 串流窗口填写并配对。切勿向第三方网站提供 NPSSO。")
                            hintBelow: true
                            RowLayout {
                                spacing: 6
                                VButton { objectName: "set-ps5-account-lookup"; text: qsTr("获取 Account ID"); ghost: true; onClicked: veyra.ps5OpenAccountChecker() }
                                VButton { objectName: "set-ps5-pairing"; text: qsTr("配对设置"); ghost: true; onClicked: veyra.openPs5Dialog() }
                            }
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: psNote.implicitHeight + 20
                        radius: 9
                        color: Qt.rgba(0.961, 0.784, 0.294, 0.06)
                        Text {
                            id: psNote
                            anchors.fill: parent
                            anchors.margins: 10
                            text: qsTr("这里和 PS5 串流窗口是同一份设置，下次连接时一起保存到该主机的配对档案。")
                            color: Theme.t2
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.fsSmall
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                ColumnLayout {
                    id: secXbox
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "xbox"
                    readonly property var model: veyra.xbox
                    readonly property var state: model ? model.state : ({})
                    VH1 { text: qsTr("Xbox 串流") }
                    VGroup {
                        VRow {
                            label: qsTr("账号")
                            hint: secXbox.state.signedIn ? qsTr("已登录") : qsTr("未登录")
                            VButton {
                                objectName: "set-xbox-manage"
                                text: qsTr("管理")
                                onClicked: root.requestPage("xbox")
                            }
                        }
                        VRow {
                            label: qsTr("Xbox 主机")
                            hint: secXbox.state.lastLabel || qsTr("请选择 Xbox 主机。")
                        }
                        VRow {
                            label: qsTr("手柄")
                            hint: qsTr("把电脑手柄当作主机上的手柄")
                            VSwitch {
                                objectName: "set-xbox-gamepad"
                                checked: secXbox.state.gamepad !== false
                                onToggled: enabled => secXbox.model?.set("gamepad", enabled)
                            }
                        }
                        XboxResolutionRow { xboxModel: secXbox.model }
                        VRow {
                            label: qsTr("软件视频解码")
                            hint: qsTr("兼容选项：画面出现持续花屏时尝试开启，断开后重新连接生效。可能增加 CPU 占用和延迟；超分和补帧仍使用 GPU。")
                            VSwitch {
                                objectName: "set-xbox-software-decode"
                                checked: secXbox.state.softwareDecode === true
                                onToggled: enabled => secXbox.model?.set("softwareDecode", enabled)
                            }
                        }
                        VRow {
                            label: qsTr("D3D11VA 硬件解码")
                            hint: qsTr("部分 Intel 核显花屏时可尝试。关闭软件解码后重新连接生效。")
                            VSwitch {
                                objectName: "set-xbox-d3d11-decode"
                                enabled: secXbox.state.softwareDecode !== true
                                checked: enabled && secXbox.state.d3d11Decode === true
                                onToggled: checked => secXbox.model?.set("d3d11Decode", checked)
                            }
                        }
                    }
                }

                // --- 快捷键 ----------------------------------------------
                ColumnLayout {
                    id: secKeys
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "keys"
                    VH1 { text: qsTr("快捷键") }
                    Text {
                        text: qsTr("点击右侧按键，再按下新的组合键即可重新绑定；Esc 取消。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                    }
                    Text {
                        objectName: "keys-stream-hint"
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("键鼠交给 PS5 / Xbox 串流时，预设、补帧、超分、NR 和画面对比快捷键只有绑定到 F7–F10 才生效；交给 PC 串流时不生效。需要时请先释放键鼠。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                    }
                    VGroup {
                        Repeater {
                            model: [
                                { id: "playPause", a: qsTr("播放 / 暂停") },
                                { id: "seekBack", a: qsTr("后退 5 秒") },
                                { id: "seekForward", a: qsTr("前进 5 秒") },
                                { id: "prevTrack", a: qsTr("上一集 / 上一个文件") },
                                { id: "nextTrack", a: qsTr("下一集 / 下一个文件") },
                                { id: "volumeUp", a: qsTr("提高音量") },
                                { id: "volumeDown", a: qsTr("降低音量") },
                                { id: "mute", a: qsTr("静音 / 取消静音") },
                                { id: "fullscreen", a: qsTr("全屏"), note: qsTr("F11 / Alt+Enter 也可以") },
                                { id: "lock", a: qsTr("锁定全屏控制条") },
                                { id: "hold", a: qsTr("按住查看原画") },
                                { id: "rotateVideo", a: qsTr("画面顺时针旋转 90°") },
                                { id: "presetNext", a: qsTr("下一个预设") },
                                { id: "presetPrev", a: qsTr("上一个预设") },
                                { id: "fgMultiplierCycle", a: qsTr("切换补帧倍率") },
                                { id: "fgToggle", a: qsTr("补帧开关") },
                                { id: "srToggle", a: qsTr("超分开关") },
                                { id: "nrToggle", a: qsTr("NR 开关") },
                                { id: "compareToggle", a: qsTr("画面对比开关") },
                                { id: "screenshot", a: qsTr("截图") },
                                { id: "record", a: qsTr("开始 / 停止录制") },
                                { id: "replay", a: qsTr("保存即时回放"), note: qsTr("需先在「设置 → 录制与摄像机」开启即时回放") },
                                { id: "toggleGameSub", a: qsTr("游戏字幕增强总开关") },
                                { id: "toggleNpcMode", a: qsTr("切换路人字幕匹配模式") },
                                { id: "fullscreenStats", a: qsTr("显示 / 隐藏全屏帧率") },
                                { id: "playlist", a: qsTr("播放列表") },
                                { id: "toggleMode", a: qsTr("切换极简 / 专业") },
                                { id: "openFile", a: qsTr("打开本地文件") },
                                { id: "openUrl", a: qsTr("打开网络地址") },
                                { id: "exportPage", a: qsTr("进入导出页") },
                                { id: "subtitleToggle", a: qsTr("字幕开关") },
                                { id: "toggleGameSub", a: qsTr("电台/播客字幕") },
                                { id: "subtitleCyclePrimary", a: qsTr("切换主字幕轨") },
                                { id: "subtitleCycleSecondary", a: qsTr("切换副字幕轨") },
                                { id: "subtitleDelayBack", a: qsTr("字幕提前 50 ms") },
                                { id: "subtitleDelayForward", a: qsTr("字幕延后 50 ms") }
                            ]
                            delegate: VRow {
                                id: keyRow
                                required property var modelData
                                label: modelData.a
                                hint: modelData.note || ""
                                Rectangle {
                                    objectName: "key-" + keyRow.modelData.id
                                    readonly property bool capturing: root.capturingKey === keyRow.modelData.id
                                    implicitWidth: Math.max(64, keyText.implicitWidth + 20)
                                    implicitHeight: 26
                                    radius: 7
                                    color: capturing ? Theme.accentSoft : Theme.tint(0.06)
                                    border.width: 1
                                    border.color: capturing ? Theme.accent : Theme.stroke
                                    Text {
                                        id: keyText
                                        anchors.centerIn: parent
                                        text: parent.capturing ? qsTr("按下新按键…") : (veyra.shortcuts[keyRow.modelData.id] || qsTr("未设置"))
                                        color: Theme.t1
                                        font.family: Theme.fontMono
                                        font.pixelSize: Theme.fsSmall
                                    }
                                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                                    TapHandler { onTapped: { root.capturingKey = keyRow.modelData.id; keyCatcher.forceActiveFocus() } }
                                }
                            }
                        }
                        VRow {
                            label: qsTr("恢复默认")
                            VButton { text: qsTr("全部还原"); ghost: true; onClicked: veyra.resetShortcuts() }
                        }
                    }
                    VGroup {
                        Repeater {
                            model: [
                                { a: qsTr("全屏快速调参面板"), k: "Home" },
                                { a: qsTr("切换全屏"), k: qsTr("双击画面 / F11 / Alt+Enter") },
                                { a: qsTr("窗口拖动"), k: qsTr("窗口化下左键按住画面拖动") },
                                { a: qsTr("播放 / 暂停（播放文件时）"), k: qsTr("单击画面") },
                                { a: qsTr("字幕延时 ±1 秒"), k: "Shift+Z / Shift+X" },
                                { a: qsTr("手柄映射侧边面板"), k: "Ctrl+Alt+F1" },
                                { a: qsTr("键鼠映射速查表 / 释放键鼠"), k: "F2 / F1" },
                                { a: qsTr("性能诊断卡顿打点（记录中）"), k: "Ctrl+Alt+M" },
                                { a: qsTr("串流状态浮层"), k: "Ctrl+Alt+Shift+S" },
                            ]
                            delegate: VRow {
                                required property var modelData
                                label: modelData.a
                                hint: qsTr("固定")
                                VTag { text: modelData.k }
                            }
                        }
                    }
                    // Captures the next key combination for the row being rebound.
                    Item {
                        id: keyCatcher
                        focus: false
                        // While capturing, the pressed key is the new binding: the
                        // window's shortcuts (Space, B, Ctrl+E…) must not fire on it.
                        Keys.onShortcutOverride: event => event.accepted = root.capturingKey !== ""
                        Keys.onPressed: event => {
                            if (root.capturingKey === "") return
                            event.accepted = true
                            if (event.key === Qt.Key_Escape) { root.capturingKey = ""; return }
                            const modifierOnly = [Qt.Key_Control, Qt.Key_Shift, Qt.Key_Alt, Qt.Key_Meta].indexOf(event.key) >= 0
                            if (modifierOnly) return
                            const parts = []
                            if (event.modifiers & Qt.MetaModifier) parts.push("Meta")
                            if (event.modifiers & Qt.ControlModifier) parts.push("Ctrl")
                            if (event.modifiers & Qt.AltModifier) parts.push("Alt")
                            if (event.modifiers & Qt.ShiftModifier) parts.push("Shift")
                            const names = { [Qt.Key_Space]: "Space", [Qt.Key_Tab]: "Tab", [Qt.Key_Return]: "Return", [Qt.Key_Enter]: "Enter",
                                            [Qt.Key_Backspace]: "Backspace", [Qt.Key_Delete]: "Del", [Qt.Key_Home]: "Home", [Qt.Key_End]: "End",
                                            [Qt.Key_PageUp]: "PgUp", [Qt.Key_PageDown]: "PgDown", [Qt.Key_Insert]: "Ins",
                                            [Qt.Key_Left]: "Left", [Qt.Key_Right]: "Right", [Qt.Key_Up]: "Up", [Qt.Key_Down]: "Down" }
                            let name = names[event.key]
                            if (!name && event.key >= Qt.Key_F1 && event.key <= Qt.Key_F24) name = "F" + (event.key - Qt.Key_F1 + 1)
                            if (!name && event.key >= 0x21 && event.key < 0x7F) name = String.fromCharCode(event.key)
                            if (!name && event.text && event.text.trim().length === 1 && event.text.charCodeAt(0) >= 0x21) name = event.text.toUpperCase()
                            if (!name) return
                            parts.push(name)
                            if (veyra.setShortcut(root.capturingKey, parts.join("+"))) root.capturingKey = ""
                        }
                    }
                }

                // --- 组件与许可 ------------------------------------------
                ColumnLayout {
                    id: secComp
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "comp"
                    onVisibleChanged: if (visible) veyra.refreshComponentList()
                    VH1 { text: qsTr("组件与许可") }
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("运行组件均为实验运行时，非 NVIDIA 官方合作或认证。详细哈希见 release-runtime-manifest.json。")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        // Reported by the engine's component state rather than a
                        // hand-written list that could drift from the package.
                        Repeater {
                            model: veyra.componentList
                            delegate: VRow {
                                id: componentRow
                                required property var modelData
                                readonly property bool anr: modelData.id === "anr"
                                readonly property bool rife: modelData.id === "rife"
                                readonly property var download: anr ? (veyra.anrDownload || ({})) : rife ? (veyra.rifeDownload || ({})) : ({})
                                readonly property bool downloading: (anr || rife) && !!download.active
                                readonly property var capability: anr ? ((veyra.effectCapabilities || {}).anr || ({}))
                                                                : rife ? ((veyra.effectCapabilities || {}).rife || ({})) : ({})
                                readonly property bool updateAvailable: anr && !!capability.updateAvailable
                                readonly property bool downloadable: (anr || rife) && (!!capability.downloadable || updateAvailable)
                                label: modelData.name
                                hint: downloading ? download.status : rife && capability.hdrBlocked ? capability.reason : modelData.detail
                                value: downloading ? download.percent + "%" : ""
                                VButton {
                                    visible: componentRow.downloading || componentRow.downloadable
                                    text: componentRow.downloading ? qsTr("取消")
                                          : componentRow.updateAvailable ? qsTr("更新组件") : qsTr("下载并启用")
                                    onClicked: {
                                        if (componentRow.anr) {
                                            if (componentRow.downloading) veyra.cancelAnrDownload()
                                            else veyra.downloadAnr()
                                        } else if (componentRow.rife) {
                                            if (componentRow.downloading) veyra.cancelRifeDownload()
                                            else veyra.downloadRife()
                                        }
                                    }
                                }
                                VTag {
                                    visible: !componentRow.downloading && !componentRow.downloadable
                                    text: modelData.experimental ? qsTr("实验") : (modelData.loaded ? qsTr("已加载") : qsTr("未加载"))
                                    kind: modelData.experimental ? "exp" : (modelData.loaded ? "ok" : "")
                                }
                            }
                        }
                    }
                }

                // --- 关于 ------------------------------------------------
                ColumnLayout {
                    id: secAbout
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "about"
                    RowLayout {
                        spacing: 18
                        Image {
                            source: Theme.logoImage
                            sourceSize.width: 88
                            fillMode: Image.PreserveAspectFit
                        }
                        ColumnLayout {
                            spacing: 4
                            VH1 { text: "Veyra" }
                            Text {
                                text: qsTr("版本 ") + veyra.version
                                color: Theme.t2
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.fsBody
                            }
                        }
                    }
                    VGroup {
                        VRow {
                            label: qsTr("下载线路")
                            hint: qsTr("镜像失败时自动改用 GitHub 直连。")
                            VSelect {
                                objectName: "set-update-download-route"
                                options: [
                                    { id: "github", label: qsTr("GitHub 直连") },
                                    { id: "gh-proxy", label: "GH-Proxy · gh-proxy.com" },
                                    { id: "ghfast", label: "GHFast · ghfast.top" }
                                ]
                                value: (options.find(option => option.id === veyra.preferences.updateDownloadRoute) || options[0]).label
                                enabled: !veyra.updates.checking && !root.portableUpdate.downloading
                                onPicked: id => veyra.setPreference("updateDownloadRoute", id)
                            }
                        }
                        VRow {
                            label: qsTr("检查更新")
                            hint: veyra.updates.latestVersion.length > 0
                                  ? qsTr("发现新版本 %1").arg(veyra.updates.latestVersion)
                                  : qsTr("启动时自动检查，有更新时提示")
                            Row {
                                spacing: 6
                                VButton {
                                    text: veyra.updates.checking ? qsTr("检查中…") : qsTr("检查")
                                    enabled: !veyra.updates.checking
                                    onClicked: veyra.updates.check(true)
                                }
                                VButton {
                                    visible: veyra.updates.latestVersion.length > 0
                                    text: qsTr("查看更新")
                                    onClicked: veyra.updates.openRelease()
                                }
                            }
                        }
                        VRow {
                            visible: root.portableUpdate.available || root.portableUpdate.downloading
                                     || root.portableUpdate.installing || root.portableUpdate.ready
                            label: qsTr("软件更新 · %1").arg(root.portableUpdate.targetVersion)
                            hint: root.portableUpdate.available ? root.portableUpdate.sizeText : ""
                            VButton {
                                objectName: "portable-download"
                                primary: true
                                enabled: !root.portableUpdate.restarting
                                text: root.portableUpdate.ready ? qsTr("重启完成更新")
                                      : root.portableUpdate.available ? qsTr("立即更新")
                                      : qsTr("查看更新进度")
                                onClicked: {
                                    root.requestPage("update")
                                    if (root.portableUpdate.available) root.portableUpdate.start()
                                }
                            }
                        }
                        VRow {
                            label: qsTr("反馈问题")
                            hint: qsTr("打开 GitHub Issues，诊断信息已自动复制")
                            VButton { text: qsTr("打开"); onClicked: veyra.openFeedbackPage() }
                        }
                        // 性能诊断: records frame times, system load and the log for a few
                        // minutes, then writes a report and a package (PerfDiagnostics.h).
                        VRow {
                            objectName: "set-perf-diagnostics"
                            readonly property var diag: veyra.perfDiagnostics
                            function clock(seconds) {
                                const s = Math.max(0, Math.floor(seconds))
                                return String(Math.floor(s / 60)).padStart(2, "0") + ":" + String(s % 60).padStart(2, "0")
                            }
                            label: qsTr("性能诊断")
                            hint: !diag ? ""
                                  : diag.state === "recording" ? qsTr("记录中 %1 / %2 · 觉得卡时按 Ctrl+Alt+M 标记").arg(clock(diag.elapsedSeconds)).arg(clock(diag.durationSeconds))
                                  : diag.state === "analyzing" ? qsTr("正在分析…")
                                  : diag.state === "done" ? diag.headline
                                  : diag.state === "failed" ? diag.message
                                  : qsTr("录 3–10 分钟，自动分析卡顿原因并生成报告，反馈时附上")
                            VButton {
                                objectName: "set-perf-diagnostics-open"
                                text: parent.diag && parent.diag.state === "idle" ? qsTr("开始…") : qsTr("查看")
                                onClicked: root.requestPage("perf-diagnostics")
                            }
                        }
                        VRow {
                            label: qsTr("赞助作者")
                            hint: qsTr("Patreon、微信与支付宝")
                            VButton { objectName: "about-sponsor"; text: qsTr("前往"); onClicked: root.section = "sponsor" }
                        }
                        VRow {
                            label: qsTr("交流群")
                            hint: qsTr("群二维码在项目主页 README 里")
                            VButton { text: qsTr("查看"); onClicked: veyra.openProjectPage() }
                        }
                        VRow {
                            label: qsTr("诊断信息")
                            hint: qsTr("复制后附在反馈里")
                            VButton { text: qsTr("复制"); onClicked: veyra.copyDiagnostics() }
                        }
                        VRow {
                            label: qsTr("日志")
                            hint: veyra.logFile
                            VButton { text: qsTr("打开目录"); ghost: true; onClicked: veyra.openLogFolder() }
                        }
                        VRow {
                            label: qsTr("用户数据")
                            hint: veyra.dataDirectory
                            VButton { text: qsTr("打开目录"); ghost: true; onClicked: veyra.openDataFolder() }
                        }
                    }
                    // The diagnostics the engine actually reports, shown verbatim.
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 220
                        radius: 9
                        color: Theme.card2
                        clip: true
                        Flickable {
                            anchors.fill: parent
                            anchors.margins: 10
                            contentHeight: diagText.implicitHeight
                            clip: true
                            ScrollBar.vertical: VScrollBar { }
                            Text {
                                id: diagText
                                width: parent.width
                                text: veyra.diagnosticsReport()
                                color: Theme.t2
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.fsSmall
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }

                // --- 赞助作者 ------------------------------------------------
                SponsorPanel {
                    id: secSponsor
                    objectName: "set-sponsor"
                    Layout.fillWidth: true
                    visible: root.section === "sponsor"
                    onOpenLink: id => veyra.openSponsorLink(id)
                }

                Item { Layout.preferredHeight: 12 }
            }
        }
    }

    VConfirm {
        id: obsRestart
        objectName: "obs-restart-confirm"
        title: qsTr("需要重启软件")
        text: qsTr("设置已保存，重启后生效。现在重启吗？当前播放或串流将停止。")
        acceptText: qsTr("是")
        rejectText: qsTr("否")
        onAccepted: veyra.restartApplication()
    }

    // [data-in] entrance order from pages-b.js PAGES.set.
    VRise { target: navCard; d: 0 }
    VRise { target: bodyCard; d: 1 }
}
