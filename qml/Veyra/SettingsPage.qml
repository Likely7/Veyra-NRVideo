// Settings, rebuilt from the design (pages-b.js PAGES.set + pages.css.set).
//
// Design: a 220px nav column (Appearance / Startup & Windows / Playback / Audio / Performance / Compatibility /
// PS5 Streaming / Shortcuts / Components & Licensing / About / Sponsored Authors; split 2026-10-05 because one page held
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
    readonly property var sectionColumns: ({ look: secLook, window: secWindow, play: secPlay, record: secRecord, sub: secSub, audio: secAudio, perf: secPerf, compare: secCompare, compat: secCompat, ps5: secPs5, xbox: secXbox, keys: secKeys, comp: secComp, about: secAbout, sponsor: secSponsor })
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
        { id: "look",   label: qsTr("Appearance"), icon: "palette" },
        { id: "window", label: qsTr("Startup & window"), icon: "appwin" },
        { id: "play",   label: qsTr("Playback & Decoding"), icon: "play" },
        { id: "perf",   label: qsTr("Performance & Diagnostics"), icon: "gauge" },
        { id: "compare", label: qsTr("Compare with original"), icon: "split" },
        { id: "compat", label: qsTr("Compatible"), icon: "monitor" },
        { id: "keys",  label: qsTr("Shortcuts"), icon: "zap" },
        { id: "comp",  label: qsTr("Components and licenses"), icon: "box" },
        { id: "about", label: qsTr("About"), icon: "info" },
        // The one entry with a coloured icon, so it can be found.
        { id: "sponsor", label: qsTr("Support the author"), icon: "heart", tint: "#FF6B81" }
    ]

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
            VH2 { text: qsTr("Settings"); Layout.margins: 8 }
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

                // --- Appearance ---
                ColumnLayout {
                    id: secLook
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "look"
                    VH1 { text: qsTr("Appearance") }
                    Text {
                        text: qsTr("The interface can be adjusted at any time without affecting playback or enhancement settings.")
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
                        // classic (default), light (light paper), or sunset (dusk twilight).
                        VRow {
                            label: qsTr("Color scheme")
                            hint: qsTr("Classic: black-grey studio dark (default); Light: low-glare alabaster paper; Dusk: deep indigo with sunset gradient")
                            VSeg {
                                objectName: "set-palette"
                                options: [
                                    { id: "classic", label: qsTr("Classic") },
                                    { id: "light", label: qsTr("Light") },
                                    { id: "dusk", label: qsTr("Dusk") }
                                ]
                                current: (veyra.preferences.palette === "light" || veyra.preferences.palette === "dusk")
                                         ? veyra.preferences.palette : "classic"
                                onPicked: id => veyra.setPreference("palette", id)
                            }
                        }
                        // Each palette has its own startup intro (ClassicIntro / LightIntro / DuskIntro).
                        VRow {
                            label: qsTr("Startup animation")
                            hint: qsTr("Play the matching startup animation on launch; click or press any key to skip")
                            VSwitch {
                                objectName: "set-intro"
                                checked: veyra.preferences.introAnimation !== false
                                onToggled: checked => veyra.setPreference("introAnimation", checked)
                            }
                        }
                        VRow {
                            label: qsTr("Page switcher")
                            hint: qsTr("Hidden normally; drops down when the pointer touches the top of the window")
                            VSeg {
                                objectName: "set-dock"
                                options: [{ id: "auto", label: qsTr("Auto-hide") }, { id: "always", label: qsTr("Always show") }]
                                current: veyra.preferences.dockPinned === true ? "always" : "auto"
                                onPicked: id => veyra.setPreference("dockPinned", id === "always")
                            }
                        }
                        VRow {
                            label: qsTr("Accent color")
                            hint: qsTr("Switches, progress, selected state")
                            // .swatch: two colour dots, the chosen one ringed and 1.12x.
                            Row {
                                objectName: "set-accent"
                                spacing: 10
                                Repeater {
                                    model: [{ id: "orange", c: "#FF8A3D", lightC: "#E56717", tip: qsTr("Orange"), lightTip: qsTr("Amber orange"), duskTip: qsTr("Sunset gradient") },
                                            { id: "white", c: "#F3F3F5", lightC: "#1A1E28", tip: qsTr("White glow"), lightTip: qsTr("Graphite ink"), duskTip: qsTr("White glow") }]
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
                            label: qsTr("Reduce motion")
                            hint: qsTr("Turn off springs and transitions")
                            VSwitch {
                                checked: veyra.reducedMotion
                                onToggled: checked => veyra.reducedMotion = checked
                            }
                        }
                        VRow {
                            label: qsTr("Slider keyboard step")
                            hint: qsTr("Click a slider and use ← → to adjust by this step; Esc or clicking the picture gives the arrow keys back to seeking")
                            VSeg {
                                objectName: "set-slider-step"
                                options: [{ id: "1", label: "1" }, { id: "0.1", label: "0.1" }, { id: "0.01", label: "0.01" }]
                                current: String(veyra.preferences.sliderKeyStep !== undefined ? veyra.preferences.sliderKeyStep : 0.1)
                                onPicked: id => veyra.setPreference("sliderKeyStep", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("Background gradient strength")
                            hint: Theme.dusk ? qsTr("Strength of the sunset sky gradient, dithered against banding")
                                : Theme.light ? qsTr("Soft glow and dithering over the light paper backdrop (prevents banding)")
                                : qsTr("A very light gradient and dither over the deep black (prevents banding)")
                            VSeg {
                                objectName: "set-backdrop"
                                options: [{ id: "0", label: qsTr("None") }, { id: "1", label: qsTr("Light") }, { id: "2", label: qsTr("Medium") }]
                                current: String(veyra.preferences.backdrop !== undefined ? veyra.preferences.backdrop : 1)
                                onPicked: id => veyra.setPreference("backdrop", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("Interface scale")
                            hint: (veyra.preferences.uiScale || 0) !== veyra.uiScaleActive ? qsTr("Takes effect after restart") : qsTr("Auto = follow the Windows display scale")
                            VSeg {
                                objectName: "set-scale"
                                options: [{ id: "0", label: qsTr("Auto") }, { id: "100", label: "100%" }, { id: "125", label: "125%" }, { id: "150", label: "150%" }]
                                current: String(veyra.preferences.uiScale || 0)
                                onPicked: id => veyra.setPreference("uiScale", Number(id))
                            }
                        }
                    }
                }

                // --- Startup and Windows ---
                ColumnLayout {
                    id: secWindow
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "window"
                    VH1 { text: qsTr("Startup & window") }
                    Text {
                        text: qsTr("Page, window and resume behaviour at startup.")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        VRow {
                            label: qsTr("Page shown at startup")
                            hint: qsTr("Home = the page for choosing a source (clicking the logo at the top also returns here)")
                            VSeg {
                                objectName: "set-default-page"
                                options: [
                                    { id: "home", label: qsTr("Home") },
                                    { id: "min", label: qsTr("Minimal mode") },
                                    { id: "pro", label: qsTr("Pro mode") },
                                    { id: "last", label: qsTr("Last") }
                                ]
                                current: veyra.defaultPage
                                onPicked: id => veyra.defaultPage = id
                            }
                        }
                        VRow {
                            label: qsTr("Window size at startup")
                            hint: qsTr("Takes effect at next launch; shrunk and centered if larger than the screen")
                            VSelect {
                                objectName: "set-window-size"
                                readonly property var sizes: [
                                    { id: "1280x800", label: "1280 × 800" },
                                    { id: "1600x1000", label: "1600 × 1000" },
                                    { id: "1920x1200", label: "1920 × 1200" },
                                    { id: "last", label: qsTr("Remember last size") }
                                ]
                                options: sizes
                                value: (sizes.find(o => o.id === (veyra.preferences.windowSize || "1600x1000")) || sizes[1]).label
                                onPicked: id => veyra.setPreference("windowSize", id)
                            }
                        }
                        VRow {
                            visible: root.fullscreenDisplays.length > 1 || !!veyra.preferences.fullscreenDisplay
                            label: qsTr("Fullscreen display")
                            hint: (veyra.preferences.fullscreenDisplay && !root.fullscreenDisplays.some(
                                      screen => screen.id === veyra.preferences.fullscreenDisplay))
                                  ? qsTr("The selected display is disconnected. The current display will be used.") : qsTr("Applies the next time you enter fullscreen.")
                            VSelect {
                                objectName: "set-fullscreen-display"
                                options: [{id: "", label: qsTr("Current display")}].concat(root.fullscreenDisplays)
                                readonly property string selected: veyra.preferences.fullscreenDisplay || ""
                                value: (options.find(o => o.id === selected) || options[0]).label
                                onPicked: id => veyra.setPreference("fullscreenDisplay", id)
                            }
                        }
                        VRow {
                            label: qsTr("Automatically resume on startup")
                            hint: qsTr("Resume the video position or reopen the last capture device and settings")
                            VSwitch {
                                objectName: "set-auto-resume"
                                checked: !!veyra.preferences.autoResume
                                onToggled: v => veyra.setPreference("autoResume", v)
                            }
                        }
                        VRow {
                            label: qsTr("Go fullscreen after resuming")
                            hint: qsTr("Switches to fullscreen when the video appears. Requires automatically resuming the last source.")
                            VSwitch {
                                objectName: "set-start-fullscreen"
                                enabled: !!veyra.preferences.autoResume
                                checked: !!veyra.preferences.startFullscreen
                                onToggled: v => veyra.setPreference("startFullscreen", v)
                            }
                        }
                        VRow {
                            label: qsTr("Start Veyra when signing in to Windows")
                            hint: qsTr("Adds a startup entry for this Windows account. Windows Startup apps settings also control whether it runs.")
                            VSwitch {
                                objectName: "set-launch-at-login"
                                checked: veyra.launchAtLogin
                                onToggled: v => veyra.setLaunchAtLogin(v)
                            }
                        }
                        VRow {
                            label: qsTr("Remember playback position")
                            hint: qsTr("Continue from the last position when the same file is reopened")
                            VSwitch {
                                objectName: "set-resume"
                                checked: veyra.preferences.rememberPosition !== false
                                onToggled: checked => veyra.setPreference("rememberPosition", checked)
                            }
                        }
                    }
                }

                // --- Playback and decoding ---
                ColumnLayout {
                    id: secPlay
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "play"
                    VH1 { text: qsTr("Playback & Decoding") }
                    Text {
                        text: qsTr("Decoding mode, network stream buffering, per-source preset memory, and screenshot folder.")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        VRow {
                            label: qsTr("Decode")
                            hint: (veyra.preferences.decode || "auto") === "hardware"
                                  ? qsTr("Hardware decoding only = use hardware decoding, report an error instead of falling back; applies to the next file opened")
                                  : qsTr("Auto = hardware decoding first, software if it fails; applies to the next file opened")
                            VSeg {
                                objectName: "set-decode"
                                options: [{ id: "auto", label: qsTr("Auto") }, { id: "hardware", label: qsTr("Hardware decoding only") }, { id: "software", label: qsTr("Software") }]
                                current: veyra.preferences.decode || "auto"
                                onPicked: id => veyra.setPreference("decode", id)
                            }
                        }
                        VRow {
                            label: qsTr("HDR output format")
                            hint: qsTr("HDR10 (recommended, works with all FG backends); High-precision float is for fine grading without FG. Both require Windows HDR.")
                            VSeg { options: [{id:"0",label:"HDR10"},{id:"1",label:qsTr("High-Precision Float")}]; current: String(veyra.hdrOutputMode); onPicked: id => veyra.hdrOutputMode = Number(id) }
                        }
                        VRow {
                            label: qsTr("HDR Tone Curve & Dolby Vision")
                            hint: qsTr("View the live tone curve and highlight readout right beside the video for intuitive tuning")
                            VButton {
                                text: qsTr("Open in Pro Mode")
                                ghost: true
                                onClicked: root.requestPage("pro")
                            }
                        }
                        VRow {
                            label: qsTr("Remember Preset per Source Type")
                            hint: qsTr("Remembers the last scenario or preset used per source type (capture card, PS5, Xbox, local video) and restores it when switching sources")
                            VSwitch {
                                objectName: "set-source-preset-memory"
                                checked: veyra.preferences.sourcePresetMemory === true
                                onToggled: checked => veyra.setPreference("sourcePresetMemory", checked)
                            }
                        }
                        VRow {
                            label: qsTr("Auto-enable system HDR in fullscreen")
                            hint: qsTr("Automatically enables Windows HDR only when playing HDR sources (or with RTX Video HDR on) in fullscreen without forced SDR preview, and restores it upon exiting fullscreen or closing")
                            VSwitch {
                                objectName: "set-auto-windows-hdr"
                                checked: veyra.preferences.autoWindowsHdr === true
                                onToggled: checked => veyra.setPreference("autoWindowsHdr", checked)
                            }
                        }
                        VRow {
                            label: qsTr("Automatic deinterlacing")
                            hint: veyra.deinterlaceAvailable ? qsTr("Processes only video marked as interlaced, using the GPU when decoding on hardware. Software decoding uses a compatible filter. Applies when you next open a video.") : qsTr("This package does not include the deinterlacing module")
                            VSwitch { enabled: veyra.deinterlaceAvailable; checked: veyra.preferences.deinterlace !== false; onToggled: checked => veyra.setPreference("deinterlace",checked) }
                        }
                        // Network / server playback (#48). Read when a source opens.
                        VRow {
                            label: qsTr("Network buffer")
                            hint: qsTr("Network addresses, live streams and server videos collect a short buffer before playing. When the server is slower than the video's bitrate, playback pauses to buffer and says why instead of failing to a black screen. Takes effect the next time a network video is opened")
                            VSeg {
                                objectName: "set-network-buffer"
                                options: [{ id: "auto", label: qsTr("Auto") }, { id: "off", label: qsTr("Off", "off") },
                                          { id: "small", label: qsTr("Small") }, { id: "medium", label: qsTr("Medium") }, { id: "large", label: qsTr("Large") }]
                                current: veyra.preferences.networkBuffer || "auto"
                                onPicked: id => veyra.setPreference("networkBuffer", id)
                            }
                        }
                        VRow {
                            label: qsTr("Startup buffer")
                            hint: qsTr("Seconds to collect before playback starts; “Follow buffer level” uses the level chosen above. Takes effect the next time a network video is opened")
                            VSelect {
                                objectName: "set-network-prebuffer"
                                implicitWidth: 170
                                options: [{ id: "-1", label: qsTr("Follow buffer level") }, { id: "0", label: qsTr("Don't wait") },
                                          { id: "3", label: qsTr("%1 s").arg(3) }, { id: "5", label: qsTr("%1 s").arg(5) },
                                          { id: "10", label: qsTr("%1 s").arg(10) }, { id: "20", label: qsTr("%1 s").arg(20) },
                                          { id: "30", label: qsTr("%1 s").arg(30) }]
                                value: (options.find(o => o.id === (veyra.preferences.networkPrebuffer === undefined ? "-1" : String(veyra.preferences.networkPrebuffer))) || options[0]).label
                                onPicked: id => veyra.setPreference("networkPrebuffer", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("Auto-reconnect")
                            hint: qsTr("Reconnect automatically after a network drop: on-demand video resumes where it stopped and live streams reconnect; when off, a drop stops playback. Takes effect the next time a network video is opened")
                            VSwitch {
                                objectName: "set-network-reconnect"
                                checked: veyra.preferences.networkAutoReconnect !== false
                                onToggled: checked => veyra.setPreference("networkAutoReconnect", checked)
                            }
                        }
                        VRow {
                            label: qsTr("Damaged picture handling")
                            hint: (veyra.preferences.networkCorrupt || "conceal") === "keyframe"
                                  ? qsTr("Wait for keyframe = drop damaged pictures and hold the last one until the next clean keyframe; only applies to network video and MPEG-TS")
                                  : qsTr("Keep picture = show the picture the decoder patched up, so motion carries on; only applies to network video and MPEG-TS")
                            VSeg {
                                objectName: "set-network-corrupt"
                                options: [{ id: "conceal", label: qsTr("Keep picture") }, { id: "keyframe", label: qsTr("Wait for keyframe") }]
                                current: veyra.preferences.networkCorrupt || "conceal"
                                onPicked: id => veyra.setPreference("networkCorrupt", id)
                            }
                        }
                        VRow {
                            label: qsTr("HDR screenshot format")
                            hint: veyra.hdrScreenshotMode === "both"
                                  ? qsTr("Save both a tone-mapped PNG (easy to share) and a lossless JPEG XR (full HDR brightness) for HDR frames; SDR frames save as PNG.")
                                  : veyra.hdrScreenshotMode === "hdr"
                                    ? qsTr("Save HDR frames as lossless JPEG XR (.jxr) only; SDR frames still save as PNG.")
                                    : qsTr("Automatically tone-map HDR frames with BT.2390 and save as PNG for easy sharing and viewing; SDR frames still save as PNG.")
                            VSeg {
                                objectName: "set-hdr-screenshot-mode"
                                options: [
                                    { id: "sdr", label: qsTr("Auto SDR") },
                                    { id: "both", label: qsTr("Save both SDR + HDR") },
                                    { id: "hdr", label: qsTr("HDR only") }
                                ]
                                current: veyra.hdrScreenshotMode
                                onPicked: id => veyra.setPreference("hdrScreenshotMode", id)
                            }
                        }
                        VRow {
                            label: qsTr("Screenshot folder")
                            hint: veyra.screenshotDirectory + (veyra.hdrScreenshotMode === "both"
                                  ? qsTr(" (HDR saves both PNG + JPEG XR)")
                                  : veyra.hdrScreenshotMode === "hdr"
                                    ? qsTr(" (SDR saves PNG, HDR saves JPEG XR)")
                                    : qsTr(" (PNG by default; HDR auto-converted to SDR)"))
                            RowLayout {
                                spacing: 6
                                VButton { text: qsTr("Open"); ghost: true; onClicked: veyra.openScreenshotDirectory() }
                                VButton { objectName: "set-shotdir"; text: qsTr("Change…"); onClicked: veyra.chooseScreenshotDirectory() }
                            }
                        }
                    }
                }

                // --- Recording and Camera ---
                ColumnLayout {
                    id: secRecord
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "record"
                    VH1 { text: qsTr("Recording, Replay & Virtual Camera") }
                    Text {
                        text: qsTr("Record enhanced video and audio live, save instant-replay clips, or output to OBS and streaming apps via Virtual Camera.")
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
                            label: qsTr("Allow local recording and screenshot control")
                            hint: qsTr("Applies to this session only. Share the connection details with trusted tools on this computer.")
                            VSwitch {
                                objectName: "set-local-capture-control"
                                checked: !!veyra.localCaptureControlEnabled
                                onToggled: v => veyra.setLocalCaptureControlEnabled(v)
                            }
                        }
                        VRow {
                            visible: !!veyra.localCaptureControlEnabled
                            label: qsTr("Local control connection")
                            VButton {
                                objectName: "copy-local-capture-connection"
                                text: qsTr("Copy connection details")
                                onClicked: veyra.copyLocalCaptureConnection()
                            }
                        }
                        VRow {
                            label: qsTr("Recording folder")
                            hint: veyra.recordingDirectory + qsTr("(MP4, records the processed picture and player audio)")
                            RowLayout {
                                spacing: 6
                                VButton { text: qsTr("Open"); ghost: true; onClicked: veyra.openRecordingDirectory() }
                                VButton { objectName: "set-recdir"; text: qsTr("Change…"); onClicked: veyra.chooseRecordingDirectory() }
                            }
                        }
                        VRow {
                            label: qsTr("Recording bitrate")
                            hint: qsTr("Automatic selects by frame size and rate; Mbps: higher values improve quality and increase file size")
                            VSeg {
                                objectName: "set-recbitrate"
                                options: [{ id: "0", label: qsTr("Auto") }, { id: "8", label: "8" }, { id: "16", label: "16" }, { id: "20", label: "20" }, { id: "40", label: "40" }, { id: "50", label: "50" }, { id: "60", label: "60" }, { id: "80", label: "80" }]
                                current: String(veyra.recordingBitrateMbps)
                                onPicked: id => veyra.setPreference("recordBitrateMbps", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("Recording frame rate")
                            hint: veyra.preferences.recordCfr === true
                                  ? qsTr("CFR records at the selected frame rate. Follow selects a rate at the start and keeps it fixed for the recording segment.")
                                  : qsTr("Follow the display to include generated frames; a limit samples at that rate")
                            VSeg {
                                objectName: "set-recfps"
                                options: [{ id: "0", label: qsTr("Follow") }, { id: "30", label: "30" }, { id: "60", label: "60" }, { id: "120", label: "120" }]
                                current: String(veyra.recordingFpsLimit)
                                onPicked: id => veyra.setPreference("recordFps", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("Recording split")
                            hint: qsTr("Split at the next keyframe after either limit is reached. Enter 0 to disable a limit. Settings apply to the next recording.")
                            RowLayout {
                                DialogHost.VTextField {
                                    objectName: "record-split-seconds"
                                    implicitWidth: 74
                                    text: String(veyra.preferences.recordSplitSeconds || 0)
                                    validator: IntValidator { bottom: 0; top: 86400 }
                                    onEdited: veyra.setPreference("recordSplitSeconds", Number(text))
                                }
                                Text { text: qsTr("s"); color: Theme.t3; font.pixelSize: Theme.fsSmall }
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
                            label: qsTr("Recording codec")
                            hint: qsTr("HDR uses HEVC 10-bit; dimensions above 4096 automatically use HEVC")
                            VSeg {
                                objectName: "set-rechevc"
                                options: [{ id: "0", label: "H.264" }, { id: "1", label: "HEVC" }]
                                current: veyra.recordingHevc ? "1" : "0"
                                onPicked: id => veyra.setPreference("recordHevc", id === "1")
                            }
                        }
                        VRow {
                            label: qsTr("Recording frame rate mode")
                            hint: qsTr("CFR is for video editors. Missing frames repeat the previous picture. Applies to the next recording.")
                            VSeg {
                                objectName: "set-reccfr"
                                options: [{ id: "vfr", label: "VFR" },
                                          { id: "cfr", label: "CFR" }]
                                current: veyra.preferences.recordCfr === true ? "cfr" : "vfr"
                                onPicked: id => veyra.setPreference("recordCfr", id === "cfr")
                            }
                        }
                        VRow {
                            label: qsTr("Two-Pass Quality Encoding")
                            hint: qsTr("Pre-analyzes frames before allocating bitrate for sharper action at the same file size (NVIDIA NVENC only; Quarter uses less GPU)")
                            VSeg {
                                objectName: "set-recmultipass"
                                options: [{ id: "0", label: qsTr("Close") }, { id: "1", label: qsTr("Quarter") }, { id: "2", label: qsTr("Full") }]
                                current: String(veyra.preferences.recordMultipass !== undefined ? veyra.preferences.recordMultipass : 0)
                                onPicked: id => veyra.setPreference("recordMultipass", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("Smart Dark-Scene Bitrate (AQ)")
                            hint: qsTr("Allocates more bitrate to shadows, skies, and smooth gradients to reduce banding/blocking (NVIDIA NVENC only)")
                            VSwitch {
                                objectName: "set-recpsychoaq"
                                checked: veyra.preferences.recordPsychoAq === true
                                onToggled: v => veyra.setPreference("recordPsychoAq", v)
                            }
                        }
                        VRow {
                            label: qsTr("Record audio")
                            hint: qsTr("Records the selected audio input regardless of volume, mute or local monitoring. Select an audio input for capture cards.")
                            VSwitch {
                                objectName: "set-recaudio"
                                checked: veyra.recordingAudio
                                onToggled: v => veyra.setPreference("recordAudio", v)
                            }
                        }
                        // Microphone (#101): mixed into the sound, or a track of its own.
                        VRow {
                            label: qsTr("Record microphone")
                            hint: qsTr("Also record a microphone; mixed into the recorded sound by default, or on a track of its own")
                            VSwitch {
                                objectName: "set-recmic"
                                checked: veyra.recordingMicrophone
                                onToggled: v => { veyra.setPreference("recordMic", v); if (v) veyra.refreshMicrophones() }
                            }
                        }
                        VRow {
                            visible: veyra.recordingMicrophone
                            onVisibleChanged: if (visible) veyra.refreshMicrophones()
                            label: qsTr("Microphone device")
                            hint: qsTr("Allow desktop apps in Windows Settings → Privacy & security → Microphone")
                            VSelect {
                                objectName: "set-recmic-device"
                                implicitWidth: 230
                                options: [{ id: "", label: qsTr("System default microphone") }].concat(veyra.microphoneDevices)
                                value: (options.find(o => o.id === veyra.recordingMicrophoneId)
                                        || { label: qsTr("Chosen device (not connected)") }).label
                                onPicked: id => veyra.setPreference("recordMicDevice", id)
                            }
                        }
                        VRow {
                            visible: veyra.recordingMicrophone
                            label: qsTr("Microphone on its own track")
                            hint: qsTr("Puts the microphone on audio track 2 to adjust it separately when editing; most players only play track 1")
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
                            label: qsTr("Streaming app compatibility")
                            hint: {
                                const c = veyra.virtualCameraState || {}
                                if(c.installing) return qsTr("Installing or removing. Complete the Windows administrator prompt.")
                                if(c.setupError) return c.setupError
                                if(c.systemOutdated) return qsTr("The system components are an older version: OBS and other streaming apps run as administrator will show no picture. Click “Update components”.")
                                return c.systemInstalled ? qsTr("System components installed, including support for streaming apps run as administrator.")
                                                         : qsTr("Registered for the current user. OBS and other streaming apps run as administrator need system components.")
                            }
                            VButton {
                                objectName: "set-virtual-camera-install"
                                primary: !!(veyra.virtualCameraState || {}).systemOutdated
                                text: (veyra.virtualCameraState || {}).systemOutdated ? qsTr("Update components")
                                    : (veyra.virtualCameraState || {}).systemInstalled ? qsTr("Repair components") : qsTr("Install components")
                                enabled: !(veyra.virtualCameraState || {}).installing
                                onClicked: veyra.installVirtualCamera()
                            }
                        }
                        VRow {
                            label: qsTr("Virtual camera")
                            hint: qsTr("Select Veyra Virtual Camera as a video capture device in your streaming app. Outputs the full processed picture without fullscreen.")
                            VSwitch {
                                objectName: "set-virtual-camera-toggle"
                                checked: veyra.virtualCameraEnabled
                                onToggled: enabled => veyra.setVirtualCameraEnabled(enabled)
                            }
                        }
                        VRow {
                            label: qsTr("Camera frame rate")
                            hint: qsTr("Auto: follows the frame rate the streaming app chose for the camera (such as 60 or 120 in OBS); with 3X or 4X frame generation, frames are taken at even times. A fixed value is a cap. SDR video; capture audio separately. Frames generated by the XeSS presentation backend are not included.")
                            VSeg {
                                objectName: "set-virtual-camera-fps"
                                options: [{id: "0", label: qsTr("Auto")}, {id: "30", label: "30"}, {id: "60", label: "60"}, {id: "120", label: "120"}]
                                current: String(veyra.virtualCameraFps)
                                onPicked: id => veyra.setPreference("virtualCameraFps", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("Camera status")
                            hint: {
                                const c = veyra.virtualCameraState || {}
                                if (c.error) return c.error
                                if (!c.active) return qsTr("Off. Enable manually after each app launch.")
                                if (!(c.width > 0)) return qsTr("Enabled, waiting for the processed picture.")
                                const size = qsTr("%1 × %2 · %3 frames published · %4 skipped").arg(c.width).arg(c.height).arg(c.frames).arg(c.dropped)
                                           + (c.consumerFps > 0 ? qsTr(" · streaming app asks for %1 fps").arg(c.consumerFps) : "")
                                return c.processingWidth !== c.width || c.processingHeight !== c.height
                                     ? size + qsTr(" (processing size %1 × %2)").arg(c.processingWidth).arg(c.processingHeight) : size
                            }
                            VButton { objectName: "set-virtual-camera-uninstall"; text: qsTr("Remove camera"); ghost: true; enabled: !(veyra.virtualCameraState || {}).installing; onClicked: veyra.uninstallVirtualCamera() }
                        }
                        // The consumer takes evenly spaced pictures: from a rate that is not a whole
                        // multiple of its own (90 against 60: 3X on a 30 fps game) they cannot be even.
                        VRow {
                            objectName: "set-virtual-camera-rhythm"
                            readonly property var cam: veyra.virtualCameraState || {}
                            readonly property real ratio: cam.presentedFps > 0 && cam.consumerFps > 0
                                ? Math.max(cam.presentedFps, cam.consumerFps) / Math.min(cam.presentedFps, cam.consumerFps) : 1
                            visible: !!cam.active && Math.abs(ratio - Math.round(ratio)) > 0.1
                            label: qsTr("Stream rhythm")
                            hintColor: Theme.warn
                            hint: qsTr("The picture runs at %1 fps, not a whole multiple of the %2 fps the streaming app takes, so the stream alternates between longer and shorter steps. Choose a frame generation multiple that gives a whole multiple, such as 2X or 4X for a 30 fps game streamed at 60.")
                                  .arg(cam.presentedFps).arg(cam.consumerFps)
                        }
                    }
                    // Instant replay (#103): the last few seconds or minutes in memory.
                    VGroup {
                        objectName: "set-replay-group"
                        VRow {
                            label: qsTr("Instant replay")
                            hint: qsTr("Keeps the latest picture and sound in memory; %1 saves them to the recording folder. Uses one more hardware encoder session").arg(veyra.shortcuts.replay || qsTr("Shortcuts"))
                            VSwitch {
                                objectName: "set-replay"
                                checked: veyra.replayEnabled
                                onToggled: v => veyra.setPreference("replayEnabled", v)
                            }
                        }
                        VRow {
                            visible: veyra.replayEnabled
                            label: qsTr("Replay length")
                            hint: {
                                const s = veyra.replayState || {}
                                if (!s.active || !(s.seconds > 0)) return qsTr("Buffering starts when something plays; a higher recording bitrate uses more memory")
                                if (s.memoryLimited) return qsTr("The memory cap only holds %1 s (about %2 MB); a lower recording bitrate keeps more").arg(s.seconds).arg(s.megabytes)
                                return qsTr("%1 s buffered, about %2 MB of memory").arg(s.seconds).arg(s.megabytes)
                            }
                            VSeg {
                                objectName: "set-replay-seconds"
                                options: [{ id: "15", label: qsTr("15 s") }, { id: "30", label: qsTr("30 s") }, { id: "60", label: qsTr("1 min") },
                                          { id: "120", label: qsTr("2 min") }, { id: "300", label: qsTr("5 min") }, { id: "600", label: qsTr("10 min") }]
                                current: String(veyra.replaySeconds)
                                onPicked: id => veyra.setPreference("replaySeconds", Number(id))
                            }
                        }
                    }
                }

                // --- Subtitles and Translation ---
                ColumnLayout {
                    id: secSub
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "sub"
                    VH1 { text: qsTr("Subtitles & Live Translation") }
                    Text {
                        text: qsTr("Configure external/embedded subtitle styling, plus real-time screen OCR and speech translation for console capture and foreign videos.")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        VRow {
                            label: qsTr("Default subtitle size")
                            hint: qsTr("Two-line text won't auto-shrink; more font, outline, and position options are in Subtitle Settings")
                            VSeg {
                                objectName: "set-subsize"
                                readonly property int size: veyra.preferences.subtitleSize || 22
                                options: [{ id: "18", label: qsTr("Small") }, { id: "22", label: qsTr("Medium") }, { id: "28", label: qsTr("Large") }]
                                current: size <= 19 ? "18" : size >= 26 ? "28" : "22"
                                onPicked: id => veyra.setPreference("subtitleSize", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("Subtitle Style & Sync")
                            hint: qsTr("Adjust font, outline, translucent box, and timing offset")
                            VButton {
                                text: qsTr("Subtitle settings…")
                                ghost: true
                                onClicked: veyra.openSubtitleDialog()
                            }
                        }
                        VRow {
                            visible: (veyra.liveTranslation || null) !== null
                            label: qsTr("Live Translation (Speech / Screen OCR)")
                            hint: qsTr("Translates local videos and console capture screens live without switching windows")
                            VButton {
                                objectName: "set-live-translation"
                                primary: true
                                text: qsTr("Live translation settings…")
                                onClicked: root.requestPage("translation")
                            }
                        }
                    }
                    VGroup {
                        VRow {
                            label: qsTr("Radio/podcast subtitles")
                            hint: veyra.gameSubStatus || (veyra.gameSubDatabaseName.length > 0
                                ? qsTr("Ready · %1 (temporarily uses the live translation caption slot while enabled)").arg(veyra.gameSubDatabaseName)
                                : qsTr("Match radio and podcasts using a local audio index"))
                            VSwitch {
                                objectName: "set-gamesub-subtitles"
                                checked: veyra.gameSubEnabled === true
                                onToggled: checked => veyra.gameSubEnabled = checked
                            }
                        }
                        VRow {
                            label: qsTr("Radio/podcast subtitle display")
                            VSelect {
                                objectName: "set-gamesub-display-mode"
                                options: [{ id: "0", label: qsTr("Chinese first") },
                                          { id: "1", label: qsTr("Original only") },
                                          { id: "2", label: qsTr("Bilingual") }]
                                value: (options[veyra.gameSubDisplayMode] || options[0]).label
                                onPicked: id => veyra.gameSubDisplayMode = Number(id)
                            }
                        }
                        VRow {
                            label: qsTr("Radio/podcast subtitle size")
                            VSeg {
                                objectName: "set-gamesub-size"
                                options: [{ id: "0", label: qsTr("Small") }, { id: "1", label: qsTr("Medium") }, { id: "2", label: qsTr("Large") }]
                                current: String(veyra.preferences.gameSubSize ?? 1)
                                onPicked: id => veyra.setPreference("gameSubSize", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("Radio/podcast subtitle position")
                            hint: qsTr("Positions use the game's default subtitle area.")
                            VSeg {
                                objectName: "set-gamesub-position"
                                options: [{ id: "1", label: qsTr("Top") },
                                          { id: "2", label: qsTr("Above game subtitles") },
                                          { id: "0", label: qsTr("Below game subtitles") }]
                                current: String(veyra.preferences.gameSubPosition ?? 0)
                                onPicked: id => veyra.setPreference("gameSubPosition", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("Radio/podcast subtitle timing")
                            hint: veyra.audioSyncMode === 0 && veyra.audioSyncLive
                                ? qsTr("Follows estimated audio compensation (%1 ms). Positive values advance subtitles; negative values delay them.").arg(veyra.audioCompensationMs.toFixed(0))
                                : qsTr("Follows audio playback. Positive values advance subtitles; negative values delay them.")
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
                            label: qsTr("Radio/podcast subtitle library folder")
                            hint: veyra.gameSubDatabaseName.length > 0
                                ? qsTr("Active library: %1 (place an updated database in this folder to override the bundled copy)").arg(veyra.gameSubDatabaseName)
                                : qsTr("Subtitle library file not found; check the GameSub folder")
                            VButton {
                                objectName: "set-gamesub-open-dir"
                                ghost: true
                                text: qsTr("Open folder")
                                onClicked: veyra.openGameSubDirectory()
                            }
                        }
                    }
                }

                // --- Audio ---
                ColumnLayout {
                    id: secAudio
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "audio"
                    VH1 { text: qsTr("Audio") }
                    Text {
                        text: qsTr("Audio sync, volume and output device.")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        VRow {
                            label: qsTr("Audio sync")
                            hint: veyra.audioSyncMode === 0 ? (veyra.audioSyncLive ? qsTr("Estimated compensation ") + veyra.audioCompensationMs.toFixed(0) + " ms" : qsTr("Auto estimate · applies to live capture card / PS5 input"))
                                  : veyra.audioSyncMode === 1 ? qsTr("Manual offset · applies to live input") : qsTr("No compensation")
                            VSeg {
                                options: [{ id: "0", label: qsTr("Auto estimate") }, { id: "1", label: qsTr("Manual") }, { id: "2", label: qsTr("Off", "off") }]
                                current: String(veyra.audioSyncMode)
                                onPicked: id => veyra.audioSyncMode = Number(id)
                            }
                        }
                        VRow {
                            label: qsTr("Audio offset")
                            hint: qsTr("Positive values delay the audio")
                            value: veyra.audioOffsetMs + " ms"
                            VSlider {
                                implicitWidth: 150
                                center: true
                                from: -250; to: 250; value: veyra.audioOffsetMs; enabledControl: veyra.audioSyncMode === 1
                                onMoved: veyra.audioOffsetMs = Math.round(value)
                            }
                        }
                        VRow {
                            label: qsTr("Volume")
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
                            label: qsTr("Output device and downmix")
                            hint: veyra.audioOutputStatus
                            VButton { text: qsTr("Audio settings…"); onClicked: veyra.openAudioDialog() }
                        }
                    }
                }

                // --- Performance and Diagnostics ---
                ColumnLayout {
                    id: secPerf
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "perf"
                    VH1 { text: qsTr("Performance & Diagnostics") }
                    Text {
                        text: qsTr("One-click stutter diagnostics, GPU scheduling priority, present scaling, and fullscreen FPS HUD. Defaults fit most PCs.")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    LiveDiagnosticsPanel {
                        Layout.fillWidth: true
                        active: root.section === "perf"
                    }
                    VGroup {
                        VRow {
                            objectName: "set-perf-diagnostics-primary"
                            readonly property var diag: veyra.perfDiagnostics
                            function clock(seconds) {
                                const s = Math.max(0, Math.floor(seconds))
                                return String(Math.floor(s / 60)).padStart(2, "0") + ":" + String(s % 60).padStart(2, "0")
                            }
                            label: qsTr("One-Click Performance Diagnostics")
                            hint: !diag ? ""
                                  : diag.state === "recording" ? qsTr("Recording %1 / %2 · press Ctrl+Alt+M at a stutter").arg(clock(diag.elapsedSeconds)).arg(clock(diag.durationSeconds))
                                  : diag.state === "analyzing" ? qsTr("Analysing…")
                                  : diag.state === "done" ? diag.headline
                                  : diag.state === "failed" ? diag.message
                                  : qsTr("Record 3–10 min to pinpoint frame drops, stutters, VRAM pressure, or setting conflicts and generate a report. Also opens by clicking the Pro page perf orbs.")
                            VButton {
                                objectName: "set-perf-diagnostics-primary-open"
                                primary: true
                                text: parent.diag && parent.diag.state === "idle" ? qsTr("Start Diagnostics…") : qsTr("View Progress")
                                onClicked: root.requestPage("perf-diagnostics")
                            }
                        }
                        VRow {
                            objectName: "set-perf-compare-original"
                            label: qsTr("Compare with original Veyra")
                            hint: qsTr("Measure the original install and this build on the same picture and see latency, CPU and GPU side by side")
                            VButton {
                                objectName: "set-perf-compare-original-open"
                                text: qsTr("Open…")
                                onClicked: root.section = "compare"
                            }
                        }
                    }
                    VGroup {
                        VRow {
                            label: qsTr("GPU priority")
                            hint: veyra.gpuPriorityStatus + qsTr(". Default: Realtime. Auto uses High in a window and can switch to Realtime once fullscreen presents directly.")
                            VSeg {
                                objectName: "set-gpu-priority"
                                options: [{ id: "auto", label: qsTr("Auto") }, { id: "normal", label: qsTr("Normal") }, { id: "high", label: qsTr("High") }, { id: "realtime", label: qsTr("Realtime") }]
                                current: veyra.gpuPriorityMode
                                onPicked: id => veyra.setPreference("gpuPriority", id)
                            }
                        }
                        VRow {
                            objectName: "set-precise-timer"
                            label: qsTr("Precise system timer (low latency)")
                            hint: qsTr("Off by default. Asks Windows for a 1 ms timer while Veyra runs, so the remaining short waits (demux, encoder, driver and SDK back-offs, interface timers) wake in about 1 ms instead of up to 15.6 ms. Frame pacing already uses precise timers and does not need it. Costs some idle power; turn off on laptops on battery.")
                            VSwitch {
                                checked: veyra.preferences.preciseSystemTimer === true
                                onToggled: checked => veyra.setPreference("preciseSystemTimer", checked)
                            }
                        }
                        VRow {
                            label: qsTr("Display Output Scaling")
                            hint: qsTr("High Quality default (Lanczos-2 AA) keeps fullscreen and window scaling crisp; switch to 'Fast' (bilinear) on mid-range high-refresh setups.")
                            VSeg {
                                objectName: "set-present-scaling"
                                options: [{ id: "high", label: qsTr("High Quality (Default)") }, { id: "fast", label: qsTr("Fast (Lower GPU)") }]
                                current: (veyra.preferences.presentScaling || "high") === "fast" ? "fast" : "high"
                                onPicked: id => veyra.setPreference("presentScaling", id)
                            }
                        }
                        VRow {
                            // G2b (deep-perf 2026-11-30): option, default off.
                            label: qsTr("Process at display size")
                            hint: qsTr("Off by default. When the source is larger than the display and super resolution is off, NR and frame generation run at the display size (a 4K source on a 1440p display is processed at 1440p), saving some GPU; recordings, replays, the virtual camera and screenshots become display-sized too. Takes effect when a video opens or the processing chain is rebuilt")
                            VSwitch {
                                objectName: "set-process-at-display-size"
                                checked: veyra.preferences.processAtDisplaySize === true
                                onToggled: v => veyra.setPreference("processAtDisplaySize", v)
                            }
                        }
                        VRow {
                            label: qsTr("Prewarm enhancement components at startup")
                            hint: !veyra.enhancementPrewarmAvailable
                                  ? qsTr("Prewarming is not available on this GPU")
                                  : qsTr("Off by default. When on, the enabled single NR layer or upscaler is prepared while the home page is idle, so the first open is about 2 s faster; once ready it keeps about 0.8–1.8 GB of video memory until a video opens")
                            VSwitch {
                                objectName: "set-prewarm-enhancement"
                                enabled: veyra.enhancementPrewarmAvailable
                                checked: veyra.preferences.prewarmEnhancement === true
                                onToggled: v => veyra.setPreference("prewarmEnhancement", v)
                            }
                        }
                        VRow {
                            // R5 (deep-perf 2026-11-30): setting, default off.
                            label: qsTr("Prewarm only the NVIDIA core at startup")
                            hint: !veyra.enhancementPrewarmAvailable
                                  ? qsTr("Prewarming is not available on this GPU")
                                  : qsTr("Off by default. While the home page is idle, only the NVIDIA enhancement core is set up (no effects), which can shorten the first open with NR or super resolution. It uses video memory and some driver objects until a video opens. The option above takes precedence when it is on")
                            VSwitch {
                                objectName: "set-prewarm-ngx-core"
                                enabled: veyra.enhancementPrewarmAvailable
                                checked: veyra.preferences.prewarmNgxCore === true
                                onToggled: v => veyra.setPreference("prewarmNgxCore", v)
                            }
                        }
                        VRow {
                            label: qsTr("GPU usage monitor")
                            hint: qsTr("The Pro page's GPU usage counts only this GPU") + (veyra.gpuMonitorName ? qsTr("; current: ") + veyra.gpuMonitorName : "")
                            VSelect {
                                objectName: "set-monitor-gpu"
                                implicitWidth: 230
                                options: veyra.gpuMonitorChoices
                                value: (options.find(o => o.id === (veyra.preferences.monitorGpu || "")) || options[0] || { label: "—" }).label
                                onPicked: id => veyra.setPreference("monitorGpu", id)
                            }
                        }
                        VRow {
                            label: qsTr("Also compute on this GPU")
                            hint: veyra.computeGpuHint
                            VSwitch {
                                objectName: "set-compute-gpu"
                                checked: veyra.preferences.computeOnMonitorGpu === true
                                onToggled: v => veyra.setPreference("computeOnMonitorGpu", v)
                            }
                        }
                        VRow {
                            label: qsTr("Fullscreen frame rate")
                            hint: qsTr("Show submit FPS, display FPS, and true display 1% Low on the video (in Allow tearing or XeSS mode, display FPS and 1% Low show --). Press %1 in fullscreen to toggle.").arg(veyra.shortcuts.fullscreenStats || qsTr("Shortcuts"))
                            VSwitch {
                                objectName: "fullscreen-frame-stats"
                                checked: !!veyra.preferences.fullscreenFrameStats
                                onToggled: v => veyra.setPreference("fullscreenFrameStats", v)
                            }
                        }
                        VRow {
                            label: qsTr("Frame rate position")
                            visible: !!veyra.preferences.fullscreenFrameStats
                            VSelect {
                                objectName: "fullscreen-frame-stats-corner"
                                options: [{id:"0",label:qsTr("Top left")},{id:"1",label:qsTr("Top right")},
                                          {id:"2",label:qsTr("Bottom left")},{id:"3",label:qsTr("Bottom right")}]
                                value: options[veyra.preferences.fullscreenFrameStatsCorner ?? 1].label
                                onPicked: id => veyra.setPreference("fullscreenFrameStatsCorner", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("Fullscreen VRAM growth protection")
                            hint: qsTr("Exit fullscreen if abnormal growth is detected; off by default")
                            VSwitch {
                                objectName: "set-fullscreen-memory-protection"
                                checked: !!veyra.preferences.fullscreenMemoryProtection
                                onToggled: v => veyra.setPreference("fullscreenMemoryProtection", v)
                            }
                        }
                    }
                }

                // --- Compare with original (VersionComparePanel.qml) ---
                VersionComparePanel {
                    id: secCompare
                    Layout.fillWidth: true
                    visible: root.section === "compare"
                    compare: typeof vyCompare !== "undefined" ? vyCompare : null
                }

                // --- Compatible ---
                ColumnLayout {
                    id: secCompat
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "compat"
                    VH1 { text: qsTr("Compatible") }
                    Text {
                        text: qsTr("Interface drawing, OBS and monitoring compatibility require a restart; HDR frame generation compatibility can be switched during playback.")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                    VGroup {
                        VRow {
                            // Interface rendering (veyra/ui/InterfaceRenderer.h, read by main.cpp at start).
                            // Software by default: no swapchain or D3D12 device of its own for
                            // overlays to hook, and no video memory. OBS game capture compatible and
                            // Monitoring software compatible still draw in software when GPU is chosen.
                            readonly property bool gpuChosen: veyra.preferences.uiRenderer === "gpu"
                            label: qsTr("Interface drawing")
                            hint: gpuChosen
                                  ? (!veyra.softwareUiActive
                                     ? qsTr("GPU drawing: smoother animation with shadows and blur; uses video memory and GPU time, and may conflict with RTSS and other monitoring overlays")
                                     : veyra.obsGameCaptureActive
                                       ? qsTr("While live streaming / OBS compatibility is in effect, the interface is always drawn in software")
                                       : veyra.overlayCompatActive
                                         ? qsTr("A monitoring overlay was detected at this start, so the interface is still drawn in software (monitoring overlay compatibility: Auto)")
                                         : qsTr("Takes effect after restart"))
                                  : (veyra.softwareUiActive
                                     ? qsTr("Software drawing: best compatibility, no video memory, no competition with the video for the GPU; some shadows and blur are simplified")
                                     : qsTr("Takes effect after restart"))
                            VSeg {
                                objectName: "set-ui-renderer"
                                options: [{ id: "software", label: qsTr("Software") }, { id: "gpu", label: "GPU" }]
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
                            label: qsTr("HDR frame generation flash compatibility")
                            hint: qsTr("Off by default. Applies to NVIDIA HDR10 frame generation; uses about 32 MiB of extra VRAM at 4K and may increase GPU work. Switching may briefly pause the picture.")
                            VSwitch {
                                objectName: "set-hdr-fg-compatibility"
                                checked: !!veyra.preferences.hdrFgCompatibility
                                onToggled: v => veyra.setPreference("hdrFgCompatibility", v)
                            }
                        }
                        VRow {
                            // O1 (deep-perf 2026-11-30): Live broadcast / OBS compatible, replacing the on/off
                            // "OBS game capture compatible" (its saved value still selects on). In effect when
                            // on, or on automatically while OBS runs: GPU priority at most High (Realtime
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
                            label: qsTr("Live streaming / OBS compatibility")
                            hint: mode === "off"
                                  ? qsTr("No streaming adjustments; with GPU priority at Realtime, OBS compositing and encoding may drop frames")
                                  : veyra.obsCompatActive
                                    ? (veyra.softwareUiActive
                                        ? qsTr("Active. GPU priority is capped at High and the interface uses software rendering. Use Game Capture or the Veyra Virtual Camera in OBS. For Window Capture, choose Windows Graphics Capture, which includes menus and prompts.")
                                        : qsTr("GPU priority is capped at High. Restart Veyra to switch the interface to software rendering."))
                                    : mode === "auto"
                                      ? qsTr("Takes effect while OBS is running: GPU priority at most High, interface drawn in software")
                                      : qsTr("Always in effect: GPU priority at most High, interface drawn in software")
                            VSeg {
                                objectName: "set-obs-compat"
                                options: [{ id: "auto", label: qsTr("Auto") }, { id: "on", label: qsTr("On") }, { id: "off", label: qsTr("Off", "off") }]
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
                            text: qsTr("For streaming, enable Veyra Virtual Camera, add a Video Capture Device in OBS and select Veyra Virtual Camera.")
                        }
                        VRow {
                            // RivaTuner (MSI Afterburner's OSD), NVIDIA's in-game overlay and GamePP: see
                            // main.cpp. Auto draws the interface in software when one runs at start, so
                            // they only hook the video. With interface drawing = software (the default) the interface
                            // is drawn in software anyway, and this choice changes nothing.
                            id: overlayCompatRow
                            readonly property bool automatic: (veyra.preferences.overlayCompat || "auto") === "auto"
                            readonly property bool gpuChosen: veyra.preferences.uiRenderer === "gpu"
                            label: qsTr("Monitoring overlay compatibility")
                            hint: veyra.obsGameCaptureActive
                                  ? qsTr("Live streaming / OBS compatibility draws the interface in software; the RivaTuner OSD only shows on the video")
                                  : !gpuChosen
                                  ? qsTr("Only matters when Interface drawing is set to GPU; with software drawing the RTSS OSD shows on the video only")
                                  : (automatic !== veyra.overlayCompatActive && (veyra.overlayCompatActive || veyra.presentationOverlayRunning()))
                                    ? qsTr("Takes effect after restart")
                                    : veyra.overlayCompatActive
                                      ? qsTr("Monitoring compatibility rendering is enabled: the OSD shows on the video only; some shadows and blur are simplified")
                                      : automatic
                                        ? qsTr("When RivaTuner (RTSS), NVIDIA's in-game overlay or GamePP is running at start, the interface is drawn in software and they show on the video only")
                                        : qsTr("The interface always draws on the GPU; the RTSS OSD is not shown in Veyra; with NVIDIA's in-game overlay or GamePP running, Veyra may freeze")
                            VSeg {
                                objectName: "set-overlay-compat"
                                options: [{ id: "auto", label: qsTr("Auto") }, { id: "off", label: qsTr("Close") }]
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
                            label: qsTr("NVIDIA VFG Medium Fault Lock (RTX 40)")
                            hint: !!veyra.vfgAdaMediumLocked
                                  ? qsTr("Active: VFG Medium previously triggered a CUDA VRAM fault, so Medium is now bypassed automatically (keeping High or switching to Low). Clear the record to retry after updating the driver or restarting the GPU.")
                                  : qsTr("Not currently locked. On RTX 40, prefer VFG High, High+Low, or Low to avoid a known NVIDIA SDK Medium VRAM fault.")
                            VButton {
                                objectName: "set-vfg-ada-clear-lock"
                                text: qsTr("Clear Record")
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
                            label: qsTr("Windows 10 FSR 4 ML Frame Generation Unlock (Experimental)")
                            hint: agilityPresent
                                  ? qsTr("Detected agility\\D3D12Core.dll (Shader Model 6.6). Enable this and restart Veyra to try FSR 4 ML frame generation on Windows 10 + RX 9000; off by default.")
                                  : qsTr("agility\\D3D12Core.dll (DirectX 12 Agility SDK) not found. Place a Microsoft-signed D3D12Core.dll in the agility folder under the app directory, then enable this and restart Veyra.")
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
                            label: qsTr("NVIDIA Smooth Motion Setup Guide")
                            hint: qsTr("Driver-level NVIDIA AI interpolation — do not combine with in-app frame generation")
                            VButton {
                                text: smoothHelp.visible ? qsTr("Collapse") : qsTr("View")
                                ghost: true
                                onClicked: smoothHelp.visible = !smoothHelp.visible
                            }
                        }
                        Text {
                            id: smoothHelp
                            visible: false
                            Layout.fillWidth: true
                            Layout.leftMargin: 12; Layout.rightMargin: 12; Layout.bottomMargin: 10
                            text: qsTr("Using only driver frame generation: turn frame generation off on the Pro mode frame generation tab, then turn on Smooth Motion (AI frame interpolation) in the NVIDIA App.") + "\n"
                                  + qsTr("When using in-app FG (VFG / DLSS / XeSS), disable Smooth Motion in the NVIDIA App to avoid double-interpolation stutter.")
                            color: Theme.t2
                            font.family: Theme.fontUi
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                            lineHeight: 1.3
                        }
                    }
                }

                // --- PS5 streaming -----------------------------------------------
                ColumnLayout {
                    id: secPs5
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "ps5"
                    VH1 { text: qsTr("PS5 streaming") }
                    Text {
                        text: qsTr("Console pairing credentials are encrypted in the user data directory.")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                    }
                    VGroup {
                        VRow {
                            label: qsTr("Saved host")
                            hint: (veyra.ps5.host || "").length > 0 ? veyra.ps5.host + (veyra.remotePlayState.length > 0 ? " · " + veyra.remotePlayState : "") : qsTr("No paired hosts yet")
                            VButton { text: qsTr("Manage"); onClicked: veyra.openPs5Dialog() }
                        }
                        VRow {
                            label: qsTr("Quality")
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
                            label: qsTr("Codec")
                            hint: qsTr("HDR needs the PS5 to actually output HDR and Windows HDR to be on")
                            VSeg {
                                objectName: "set-ps5-codec"
                                options: [{ id: "0", label: "H.264" }, { id: "1", label: "H.265" }, { id: "2", label: "H.265 HDR" }]
                                current: String(veyra.ps5.codec || 0)
                                onPicked: id => veyra.ps5Set("codec", Number(id))
                            }
                        }
                        VRow {
                            label: qsTr("Requested bitrate")
                            hint: qsTr("Bandwidth requested from the PS5; the console does not guarantee it")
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
                            label: qsTr("PSN account")
                            hint: qsTr("Follow the guide to get your Account ID through Sony's own sign-in, then enter it in the PS5 streaming window to pair. Never give your NPSSO to a third-party site.")
                            hintBelow: true
                            RowLayout {
                                spacing: 6
                                VButton { objectName: "set-ps5-account-lookup"; text: qsTr("Get Account ID"); ghost: true; onClicked: veyra.ps5OpenAccountChecker() }
                                VButton { objectName: "set-ps5-pairing"; text: qsTr("Pairing settings"); ghost: true; onClicked: veyra.openPs5Dialog() }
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
                            text: qsTr("These are the same settings as in the PS5 streaming window; they are saved to the host's pairing profile at the next connection.")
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
                    VH1 { text: qsTr("Xbox streaming") }
                    VGroup {
                        VRow {
                            label: qsTr("Account")
                            hint: secXbox.state.signedIn ? qsTr("Signed in") : qsTr("Not signed in")
                            VButton {
                                objectName: "set-xbox-manage"
                                text: qsTr("Manage")
                                onClicked: root.requestPage("xbox")
                            }
                        }
                        VRow {
                            label: qsTr("Xbox console")
                            hint: secXbox.state.lastLabel || qsTr("Select an Xbox console.")
                        }
                        VRow {
                            label: qsTr("Controller")
                            hint: qsTr("Use this PC's controller as a controller on the console")
                            VSwitch {
                                objectName: "set-xbox-gamepad"
                                checked: secXbox.state.gamepad !== false
                                onToggled: enabled => secXbox.model?.set("gamepad", enabled)
                            }
                        }
                        XboxResolutionRow { xboxModel: secXbox.model }
                        VRow {
                            label: qsTr("Software video decoding")
                            hint: qsTr("Compatibility option: try this if picture corruption persists, then disconnect and reconnect. May increase CPU usage and latency; super resolution and frame generation still use the GPU.")
                            VSwitch {
                                objectName: "set-xbox-software-decode"
                                checked: secXbox.state.softwareDecode === true
                                onToggled: enabled => secXbox.model?.set("softwareDecode", enabled)
                            }
                        }
                        VRow {
                            label: qsTr("D3D11VA hardware decoding")
                            hint: qsTr("Try this if video is corrupted on an Intel iGPU. Turn off software decoding and reconnect to apply.")
                            VSwitch {
                                objectName: "set-xbox-d3d11-decode"
                                enabled: secXbox.state.softwareDecode !== true
                                checked: enabled && secXbox.state.d3d11Decode === true
                                onToggled: checked => secXbox.model?.set("d3d11Decode", checked)
                            }
                        }
                    }
                }

                // --- shortcut key ----------------------------------------------
                ColumnLayout {
                    id: secKeys
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "keys"
                    VH1 { text: qsTr("Shortcuts") }
                    Text {
                        text: qsTr("Click the key on the right, then press the new key combination to rebind it; Esc cancels.")
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                    }
                    VGroup {
                        Repeater {
                            model: [
                                { id: "playPause", a: qsTr("Play / pause") },
                                { id: "seekBack", a: qsTr("Seek Back 5 s") },
                                { id: "seekForward", a: qsTr("Seek Forward 5 s") },
                                { id: "prevTrack", a: qsTr("Previous Episode / File") },
                                { id: "nextTrack", a: qsTr("Next Episode / File") },
                                { id: "volumeUp", a: qsTr("Volume Up") },
                                { id: "volumeDown", a: qsTr("Volume Down") },
                                { id: "mute", a: qsTr("Mute / Unmute") },
                                { id: "fullscreen", a: qsTr("Fullscreen"), note: qsTr("F11 / Alt+Enter work too") },
                                { id: "lock", a: qsTr("Lock the fullscreen control bar") },
                                { id: "hold", a: qsTr("Hold to see the original") },
                                { id: "rotateVideo", a: qsTr("Rotate Video 90° Clockwise") },
                                { id: "presetNext", a: qsTr("Next preset") },
                                { id: "presetPrev", a: qsTr("Previous preset") },
                                { id: "fgMultiplierCycle", a: qsTr("Cycle frame generation multiplier") },
                                { id: "fgToggle", a: qsTr("Frame generation on / off") },
                                { id: "srToggle", a: qsTr("Super resolution on / off") },
                                { id: "nrToggle", a: qsTr("NR on / off") },
                                { id: "compareToggle", a: qsTr("Picture compare on / off") },
                                { id: "screenshot", a: qsTr("Screenshot") },
                                { id: "record", a: qsTr("Start / stop recording") },
                                { id: "replay", a: qsTr("Save instant replay"), note: qsTr("Enable Instant Replay in Settings → Recording & Camera first") },
                                { id: "fullscreenStats", a: qsTr("Toggle fullscreen frame rate") },
                                { id: "playlist", a: qsTr("Playlist") },
                                { id: "toggleMode", a: qsTr("Toggle Minimal / Pro") },
                                { id: "openFile", a: qsTr("Open Local File") },
                                { id: "openUrl", a: qsTr("Open Network URL") },
                                { id: "exportPage", a: qsTr("Open Export Page") },
                                { id: "subtitleToggle", a: qsTr("Toggle Subtitles") },
                                { id: "toggleGameSub", a: qsTr("Radio/podcast subtitles") },
                                { id: "subtitleCyclePrimary", a: qsTr("Cycle Primary Subtitle Track") },
                                { id: "subtitleCycleSecondary", a: qsTr("Cycle Secondary Subtitle Track") },
                                { id: "subtitleDelayBack", a: qsTr("Advance Subtitles -50 ms") },
                                { id: "subtitleDelayForward", a: qsTr("Delay Subtitles +50 ms") }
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
                                        text: parent.capturing ? qsTr("Press the new key…") : (veyra.shortcuts[keyRow.modelData.id] || qsTr("Not set"))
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
                            label: qsTr("Reset to default")
                            VButton { text: qsTr("Reset all"); ghost: true; onClicked: veyra.resetShortcuts() }
                        }
                    }
                    VGroup {
                        Repeater {
                            model: [
                                { a: qsTr("Fullscreen Quick-Tune Overlay"), k: "Home" },
                                { a: qsTr("Toggle fullscreen"), k: qsTr("Double-click / F11 / Alt+Enter") },
                                { a: qsTr("Window Drag"), k: qsTr("Hold left-click on video to drag window") },
                                { a: qsTr("Play / pause (when playing a file)"), k: qsTr("Click the picture") },
                                { a: qsTr("Subtitle Delay ±1 s"), k: "Shift+Z / Shift+X" },
                                { a: qsTr("Controller Mapping Side Panel"), k: "Ctrl+Alt+F1" },
                                { a: qsTr("Keymap Cheat Sheet / Release Mouse & Keyboard"), k: "F2 / F1" },
                                { a: qsTr("Mark Stutter During Diagnostics"), k: "Ctrl+Alt+M" },
                                { a: qsTr("Streaming status overlay"), k: "Ctrl+Alt+Shift+S" },
                            ]
                            delegate: VRow {
                                required property var modelData
                                label: modelData.a
                                hint: qsTr("Fixed")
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

                // --- Components and Licensing ------------------------------------------
                ColumnLayout {
                    id: secComp
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.section === "comp"
                    onVisibleChanged: if (visible) veyra.refreshComponentList()
                    VH1 { text: qsTr("Components and licenses") }
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("All runtime components are experimental runtimes, not an official NVIDIA partnership or certification. Detailed hashes in release-runtime-manifest.json.")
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
                                    text: componentRow.downloading ? qsTr("Cancel")
                                          : componentRow.updateAvailable ? qsTr("Update components") : qsTr("Download and enable")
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
                                    text: modelData.experimental ? qsTr("Experimental") : (modelData.loaded ? qsTr("Loaded") : qsTr("Not loaded"))
                                    kind: modelData.experimental ? "exp" : (modelData.loaded ? "ok" : "")
                                }
                            }
                        }
                    }
                }

                // --- about ------------------------------------------------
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
                                objectName: "about-edition"
                                text: "Veyra - CodyKoInABox Edition (experimental)"
                                color: Theme.t2
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.fsBody
                                wrapMode: Text.WordWrap
                                Layout.fillWidth: true
                            }
                            Text {
                                text: qsTr("Version ") + veyra.version
                                color: Theme.t2
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.fsBody
                            }
                        }
                    }
                    ForkNotice { }
                    VGroup {
                        VRow {
                            label: qsTr("Download route")
                            hint: qsTr("Veyra connects directly to GitHub if the mirror fails.")
                            VSelect {
                                objectName: "set-update-download-route"
                                options: [
                                    { id: "github", label: qsTr("GitHub direct") },
                                    { id: "gh-proxy", label: "GH-Proxy · gh-proxy.com" },
                                    { id: "ghfast", label: "GHFast · ghfast.top" }
                                ]
                                value: (options.find(option => option.id === veyra.preferences.updateDownloadRoute) || options[0]).label
                                enabled: !veyra.updates.checking && !root.portableUpdate.downloading
                                onPicked: id => veyra.setPreference("updateDownloadRoute", id)
                            }
                        }
                        VRow {
                            label: qsTr("Check for updates")
                            hint: veyra.updates.latestVersion.length > 0
                                  ? qsTr("New version %1 available").arg(veyra.updates.latestVersion)
                                  : qsTr("Checks on startup; notifies when an update is available")
                            Row {
                                spacing: 6
                                VButton {
                                    text: veyra.updates.checking ? qsTr("Checking…") : qsTr("Check")
                                    enabled: !veyra.updates.checking
                                    onClicked: veyra.updates.check(true)
                                }
                                VButton {
                                    visible: veyra.updates.latestVersion.length > 0
                                    text: qsTr("View update")
                                    onClicked: veyra.updates.openRelease()
                                }
                            }
                        }
                        VRow {
                            visible: root.portableUpdate.available || root.portableUpdate.downloading
                                     || root.portableUpdate.installing || root.portableUpdate.ready
                            label: qsTr("Software update · %1").arg(root.portableUpdate.targetVersion)
                            hint: root.portableUpdate.available ? root.portableUpdate.sizeText : ""
                            VButton {
                                objectName: "portable-download"
                                primary: true
                                enabled: !root.portableUpdate.restarting
                                text: root.portableUpdate.ready ? qsTr("Restart to finish updating")
                                      : root.portableUpdate.available ? qsTr("Update now")
                                      : qsTr("View update progress")
                                onClicked: {
                                    root.requestPage("update")
                                    if (root.portableUpdate.available) root.portableUpdate.start()
                                }
                            }
                        }
                        VRow {
                            label: qsTr("Report a problem")
                            hint: qsTr("Opens GitHub Issues; diagnostics have been copied for you")
                            VButton { text: qsTr("Open"); onClicked: veyra.openFeedbackPage() }
                        }
                        // Performance diagnostics: records frame times, system load and the log for a few
                        // minutes, then writes a report and a package (PerfDiagnostics.h).
                        VRow {
                            objectName: "set-perf-diagnostics"
                            readonly property var diag: veyra.perfDiagnostics
                            function clock(seconds) {
                                const s = Math.max(0, Math.floor(seconds))
                                return String(Math.floor(s / 60)).padStart(2, "0") + ":" + String(s % 60).padStart(2, "0")
                            }
                            label: qsTr("Performance diagnostics")
                            hint: !diag ? ""
                                  : diag.state === "recording" ? qsTr("Recording %1 / %2 · press Ctrl+Alt+M at a stutter").arg(clock(diag.elapsedSeconds)).arg(clock(diag.durationSeconds))
                                  : diag.state === "analyzing" ? qsTr("Analysing…")
                                  : diag.state === "done" ? diag.headline
                                  : diag.state === "failed" ? diag.message
                                  : qsTr("Record 3–10 minutes; finds what causes stutters and writes a report to attach to a bug report")
                            VButton {
                                objectName: "set-perf-diagnostics-open"
                                text: parent.diag && parent.diag.state === "idle" ? qsTr("Start…") : qsTr("View")
                                onClicked: root.requestPage("perf-diagnostics")
                            }
                        }
                        VRow {
                            label: qsTr("Support the author")
                            hint: qsTr("Patreon, WeChat and Alipay")
                            VButton { objectName: "about-sponsor"; text: qsTr("Go"); onClicked: root.section = "sponsor" }
                        }
                        VRow {
                            label: qsTr("Community groups")
                            hint: qsTr("The group QR codes are in the project README")
                            VButton { text: qsTr("View"); onClicked: veyra.openProjectPage() }
                        }
                        VRow {
                            label: qsTr("Diagnostics")
                            hint: qsTr("Copy, then attach to your report")
                            VButton { text: qsTr("Copy"); onClicked: veyra.copyDiagnostics() }
                        }
                        VRow {
                            label: qsTr("Log")
                            hint: veyra.logFile
                            VButton { text: qsTr("Open folder"); ghost: true; onClicked: veyra.openLogFolder() }
                        }
                        VRow {
                            label: qsTr("User data")
                            hint: veyra.dataDirectory
                            VButton { text: qsTr("Open folder"); ghost: true; onClicked: veyra.openDataFolder() }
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

                // ---Sponsored Author------------------------------------------------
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
        title: qsTr("Restart required")
        text: qsTr("Settings saved. Restart to apply them. Restart now? Current playback or streaming will stop.")
        acceptText: qsTr("Yes")
        rejectText: qsTr("No")
        onAccepted: veyra.restartApplication()
    }

    // [data-in] entrance order from pages-b.js PAGES.set.
    VRise { target: navCard; d: 0 }
    VRise { target: bodyCard; d: 1 }
}
