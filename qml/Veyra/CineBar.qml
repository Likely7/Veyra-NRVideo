// Unified slim floating playback island shared by Fullscreen and Minimal (极简) modes.
//
// Two-tier layout when seekable (64px tall, radius 18):
//   * Top tier (20px): full-island precision seek rail with hover ghost preview,
//                      spring-expanding track, glowing thumb, and thumbnail peek card;
//   * Bottom tier (36px): clean three-zone bar — transport+volume | title/spec | preset+tools+more+fullscreen.
// Single-tier capsule when non-seekable (48px tall, radius 24, capture/live streams).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects

Rectangle {
    id: bar
    signal requestPage(string page)
    signal requestDialog(string key)
    signal requestFullscreen()
    signal requestLock()
    // Windowed 极简: dragging empty space moves the main window smoothly.
    signal requestMove()
    signal requestHide()
    signal requestPlaylist()
    property bool controllerPanelAvailable: false
    property bool controllerPanelOpen: false
    signal requestControllerPanel()

    property bool fullscreen: false
    property bool hasTimeline: veyra.timelineSeekable
    readonly property bool canZapChannel: typeof veyra !== "undefined" && veyra
        && veyra.sourceKind === "url"
        && veyra.playlist && veyra.playlist.count > 1 && veyra.playlist.currentIndex >= 0
    // Set by FullscreenBar so upward menus stay within the floating window headroom.
    property real menuBottomLimit: -1
    readonly property bool menuOpen: presetMenu.visible || onlineQualityMenu.visible || ccMenu.visible || audioMenu.visible
                                  || loadMenu.visible || moreMenu.visible || playbackRate.menuOpen
    readonly property var onlineState: veyra.onlineStreamState || ({})
    readonly property bool hovered: barHover.hovered
    readonly property bool compact: width < 680
    readonly property bool narrowWorkspace: width < 520
    // Live capture (capture card, PS5 / PC / Xbox streams, screen): frame generation
    // and SR at hand next to the preset pill. They need room: hidden on narrow bars
    // (the hotkeys still work), and the multiplier folds into one chip (tap = next
    // multiplier) until the segments fit or when the backend offers more than four.
    // The controller and end-stream buttons and a fourth segment each ask for their own
    // width, so the source title keeps some room.
    readonly property bool liveSource: veyra.hasSource === true && veyra.isCapture === true
    readonly property var fgChoices: veyra.fgMultiplierChoices || []
    readonly property int liveExtraRoom: (controllerPanelAvailable ? 36 : 0) + (stopStream.visible ? 32 : 0)
    readonly property bool liveEnhanceShown: liveSource && width >= 560 + liveExtraRoom
    readonly property bool fgSegmentsShown: liveEnhanceShown && width >= 660 + liveExtraRoom + (fgChoices.length > 3 ? 28 : 0)
                                            && fgChoices.length > 0 && fgChoices.length <= 4
    readonly property bool seekPreviewOpen: hasTimeline && seekMouse.enabled && (seekMouse.containsMouse || seekArea.scrubbing)
    readonly property bool editing: volumeSlider.editing || volumeValue.editing
    readonly property bool interacting: seekArea.scrubbing || volumeSlider.pressed || editing
    property real lastNonZeroVolume: 1.0
    function finishEditing() { volumeSlider.closeEditor(true); volumeValue.closeEditor(true) }
    function focusEditor() {
        if (volumeValue.editing) volumeValue.focusInput()
        else if (volumeSlider.editing) volumeSlider.focusEditor()
    }
    function toggleMute() {
        if (veyra.muted) {
            veyra.muted = false
            if (veyra.volume <= 0.005) veyra.volume = Math.max(0.1, lastNonZeroVolume)
            return
        }
        if (veyra.volume > 0.005) {
            lastNonZeroVolume = veyra.volume
            veyra.volume = 0
        } else {
            veyra.volume = Math.max(0.1, lastNonZeroVolume)
        }
    }

    HoverHandler { id: barHover }
    DragHandler {
        objectName: "cine-move"
        target: null
        enabled: !bar.fullscreen && !bar.interacting
        grabPermissions: PointerHandler.CanTakeOverFromHandlersOfDifferentType | PointerHandler.ApprovesTakeOverByAnything
        onActiveChanged: if (active) bar.requestMove()
    }

    implicitHeight: hasTimeline ? 64 : 48
    radius: hasTimeline ? 18 : 24
    antialiasing: true
    color: Theme.barBg
    border.width: 1
    border.color: Theme.barBorder

    // Subtle top-edge glass sheen
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: bar.radius
        anchors.rightMargin: bar.radius
        anchors.topMargin: 1
        height: 1
        color: Theme.light ? Qt.rgba(1, 1, 1, 0.72) : Qt.rgba(1, 1, 1, 0.09)
    }

    // Compact icon button tailored for the floating bar
    component BarIconBtn: Item {
        id: cbtn
        property string glyph: ""
        property string tip: ""
        property bool active: false
        property bool warn: false
        property real iconSize: 15
        signal tapped()
        implicitWidth: 28
        implicitHeight: 28
        Rectangle {
            anchors.fill: parent
            radius: 14
            color: cHover.hovered ? Theme.tint(Theme.light ? 0.08 : 0.10) : "transparent"
            Behavior on color { ColorAnimation { duration: Theme.d(140) } }
        }
        VIcon {
            anchors.centerIn: parent
            name: cbtn.glyph
            size: cbtn.iconSize
            color: cbtn.warn ? Theme.warn
                 : cbtn.active ? Theme.accent
                 : cHover.hovered ? Theme.t1
                 : (Theme.light ? "#3B4354" : Theme.t2)
        }
        scale: cTap.pressed ? 0.86 : 1.0
        Behavior on scale { NumberAnimation { duration: Theme.d(360); easing.bezierCurve: Theme.spring } }
        HoverHandler { id: cHover; cursorShape: Qt.PointingHandCursor }
        ToolTip.visible: cHover.hovered && cbtn.tip.length > 0 && !bar.menuOpen
        ToolTip.text: cbtn.tip
        ToolTip.delay: 350
        TapHandler { id: cTap; gesturePolicy: TapHandler.WithinBounds; onTapped: cbtn.tapped() }
    }

    // Compact text capsule (FG / SR / multiplier). Mouse only, like BarIconBtn: a
    // TapHandler takes no keyboard focus, so the enhancement hotkeys keep working.
    component BarChip: Item {
        id: chip
        property string text: ""
        property bool on: false
        property bool dim: false
        property string tip: ""
        signal tapped()
        implicitWidth: chipText.implicitWidth + 16
        implicitHeight: 26
        Rectangle {
            anchors.fill: parent
            radius: 13
            color: chip.on ? Theme.accentSoft
                 : chipHover.hovered ? Theme.tint(Theme.light ? 0.10 : 0.11) : Theme.tint(Theme.light ? 0.05 : 0.06)
            border.width: 1
            border.color: chip.on ? Theme.accent : Theme.stroke2
            Behavior on color { ColorAnimation { duration: Theme.d(140) } }
        }
        Text {
            id: chipText
            anchors.centerIn: parent
            text: chip.text
            opacity: chip.dim ? 0.45 : 1
            color: chip.on ? Theme.accent : Theme.t1
            font.family: Theme.fontUi
            font.pixelSize: 11
            font.weight: Font.DemiBold
        }
        scale: chipTap.pressed ? 0.94 : 1.0
        Behavior on scale { NumberAnimation { duration: Theme.d(360); easing.bezierCurve: Theme.spring } }
        HoverHandler { id: chipHover; cursorShape: Qt.PointingHandCursor }
        ToolTip.visible: chipHover.hovered && chip.tip.length > 0 && !bar.menuOpen
        ToolTip.text: chip.tip
        ToolTip.delay: 350
        TapHandler { id: chipTap; gesturePolicy: TapHandler.WithinBounds; onTapped: chip.tapped() }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        anchors.topMargin: bar.hasTimeline ? 5 : 4
        anchors.bottomMargin: bar.hasTimeline ? 5 : 4
        spacing: bar.hasTimeline ? 2 : 0

        // =====================================================================
        // Tier 1: Full-island precision seek rail (shared identically by
        //         Fullscreen and Minimal whenever the source is seekable)
        // =====================================================================
        RowLayout {
            id: seekRow
            z: 2
            visible: bar.hasTimeline
            Layout.fillWidth: true
            Layout.preferredHeight: 20
            spacing: 10

            Text {
                text: veyra.positionText
                color: Theme.t2
                font.family: Theme.fontMono
                font.pixelSize: 10
                font.weight: Font.Medium
                font.variableAxes: Theme.axesMedium
            }

            Item {
                id: seekArea
                objectName: "cine-seek"
                Layout.fillWidth: true
                implicitHeight: 18
                property bool scrubbing: false
                property real scrubFrac: 0
                readonly property real frac: scrubbing ? scrubFrac : Math.max(0, Math.min(1, shownProgress))
                property real shownProgress: 0
                Component.onCompleted: shownProgress = veyra.progress
                Connections {
                    target: bar
                    function onVisibleChanged() { if (bar.visible) seekArea.shownProgress = veyra.progress }
                }
                property real lastSeekTarget: -1
                Timer {
                    interval: 500; repeat: true; running: bar.visible && bar.hasTimeline
                    onTriggered: seekArea.shownProgress = veyra.progress
                }
                readonly property real hoverFrac: scrubbing ? scrubFrac
                                                  : seekMouse.containsMouse && seekArea.width > 0
                                                    ? Math.max(0, Math.min(1, seekMouse.mouseX / seekArea.width))
                                                    : frac
                property int thumbnailBucket: -1
                function fractionAt(x) {
                    return seekArea.width > 0 ? Math.max(0, Math.min(1, x / seekArea.width)) : 0
                }
                Timer {
                    id: scrubSeek
                    interval: 250
                    onTriggered: {
                        if (!seekArea.scrubbing) return
                        const target = veyra.timelineSeconds(seekArea.scrubFrac)
                        seekArea.lastSeekTarget = target
                        veyra.seekTo(target)
                    }
                }
                Timer {
                    id: thumbnailDelay
                    interval: 120
                    onTriggered: if (!veyra.liveTimeshift.enabled) seekArea.thumbnailBucket = Math.floor(seekArea.hoverFrac * veyra.duration / 2)
                }

                // Track rail (3px resting -> 6px hovered/scrubbing)
                Rectangle {
                    id: rail
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: (seekMouse.containsMouse || seekArea.scrubbing) ? 6 : 3
                    radius: height / 2
                    color: Theme.tint(Theme.light ? 0.14 : 0.16)
                    Behavior on height { NumberAnimation { duration: Theme.d(260); easing.bezierCurve: Theme.spring } }

                    // Subtle ghost hover segment previewing target position
                    Rectangle {
                        visible: seekMouse.containsMouse && !seekArea.scrubbing && seekArea.hoverFrac > seekArea.frac
                        x: parent.width * seekArea.frac
                        width: Math.max(0, parent.width * (seekArea.hoverFrac - seekArea.frac))
                        height: parent.height
                        radius: parent.radius
                        color: Theme.tint(Theme.light ? 0.14 : 0.18)
                    }

                    // Active playback fill
                    Rectangle {
                        width: parent.width * seekArea.frac
                        height: parent.height
                        radius: parent.radius
                        color: Theme.seekFill
                        visible: !Theme.accentGradient
                    }
                    VAccentFill {
                        width: parent.width * seekArea.frac
                        height: parent.height
                        radius: parent.radius
                        farEnd: true
                        span: parent.width
                        visible: Theme.accentGradient
                    }
                }

                // Precision circular thumb (scales 0 -> 1 smoothly on hover/drag)
                Rectangle {
                    width: 12; height: 12; radius: 6
                    color: Theme.seekThumb
                    border.width: Theme.light ? 2 : 0
                    border.color: Theme.seekThumbBorder
                    x: seekArea.frac * seekArea.width - width / 2
                    anchors.verticalCenter: parent.verticalCenter
                    scale: seekMouse.containsMouse || seekArea.scrubbing ? 1 : 0
                    Behavior on scale { NumberAnimation { duration: Theme.d(360); easing.bezierCurve: Theme.spring } }
                }

                // Hover thumbnail / timestamp peek popover
                Rectangle {
                    visible: opacity > 0.01
                    width: veyra.liveTimeshift.available ? 86 : 148
                    height: veyra.liveTimeshift.available ? 26 : 104
                    radius: 10
                    color: "#0A0A0D"
                    border.width: 1
                    border.color: Qt.rgba(1, 1, 1, 0.14)
                    clip: true
                    x: Math.max(0, Math.min(parent.width - width,
                                            seekArea.hoverFrac * seekArea.width - width / 2))
                    y: -height - 16
                    opacity: seekMouse.containsMouse || seekArea.scrubbing ? 1 : 0
                    scale: seekMouse.containsMouse || seekArea.scrubbing ? 1 : 0.88
                    transformOrigin: Item.Bottom
                    Behavior on opacity { NumberAnimation { duration: Theme.d(140) } }
                    Behavior on scale { NumberAnimation { duration: Theme.d(360); easing.bezierCurve: Theme.spring } }

                    Image {
                        id: previewFrame
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        height: 81
                        asynchronous: true
                        cache: true
                        fillMode: Image.PreserveAspectFit
                        source: !veyra.liveTimeshift.enabled &&
                                (seekMouse.containsMouse || seekArea.scrubbing) && seekArea.thumbnailBucket >= 0
                                ? "image://veyra-thumb/" + veyra.thumbnailGeneration + "/" + (seekArea.thumbnailBucket * 2000)
                                : ""
                    }
                    Text {
                        anchors.centerIn: previewFrame
                        visible: !veyra.liveTimeshift.available && (previewFrame.status === Image.Loading || previewFrame.status === Image.Error)
                        text: previewFrame.status === Image.Loading ? qsTr("加载中") : qsTr("预览不可用")
                        color: Qt.rgba(1, 1, 1, 0.5)
                        font.family: Theme.fontUi
                        font.pixelSize: 11
                    }
                    Text {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 23
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: veyra.liveTimeshift.enabled
                              ? "−" + veyra.formatTime(veyra.liveTimeshift.end - veyra.timelineSeconds(seekArea.hoverFrac))
                              : veyra.formatTime(veyra.timelineSeconds(seekArea.hoverFrac))
                        color: "#F3F3F5"
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        font.variableAxes: Theme.axesMedium
                        Rectangle { anchors.fill: parent; z: -1; color: "#121216" }
                    }
                }

                MouseArea {
                    id: seekMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    enabled: veyra.timelineSeekable
                    onEnabledChanged: if (!enabled && seekArea.scrubbing) {
                        scrubSeek.stop()
                        seekArea.scrubbing = false
                    }
                    cursorShape: Qt.PointingHandCursor
                    onEntered: thumbnailDelay.restart()
                    onExited: {
                        thumbnailDelay.stop()
                        seekArea.thumbnailBucket = -1
                    }
                    onPressed: mouse => {
                        seekArea.lastSeekTarget = -1
                        seekArea.scrubFrac = seekArea.fractionAt(mouse.x)
                        seekArea.scrubbing = true
                    }
                    onPositionChanged: mouse => {
                        if (seekArea.scrubbing) {
                            seekArea.scrubFrac = seekArea.fractionAt(mouse.x)
                            scrubSeek.restart()
                        }
                        thumbnailDelay.restart()
                    }
                    onReleased: mouse => {
                        const target = veyra.timelineSeconds(seekArea.fractionAt(mouse.x))
                        scrubSeek.stop()
                        seekArea.shownProgress = seekArea.fractionAt(mouse.x)
                        seekArea.scrubbing = false
                        veyra.logUi("ui-seek", "targetSeconds=" + target.toFixed(3))
                        if (Math.abs(target - seekArea.lastSeekTarget) > 0.5) {
                            seekArea.lastSeekTarget = target
                            veyra.seekTo(target)
                        }
                    }
                    onCanceled: {
                        scrubSeek.stop()
                        seekArea.scrubbing = false
                    }
                }
            }

            Text {
                text: veyra.durationText
                visible: !veyra.liveTimeshift.available
                color: Theme.t3
                font.family: Theme.fontMono
                font.pixelSize: 10
            }

            Rectangle {
                objectName: "cine-return-live"
                visible: veyra.liveTimeshift.available
                implicitWidth: liveReturnLabel.implicitWidth + 14
                implicitHeight: 20
                radius: 10
                color: liveRetHover.hovered ? Theme.accent : Theme.accentSoft
                Text {
                    id: liveReturnLabel
                    anchors.centerIn: parent
                    text: qsTr("回到直播")
                    color: liveRetHover.hovered ? Theme.accentInk : Theme.accent
                    font.family: Theme.fontUi
                    font.pixelSize: 10
                    font.weight: Font.Medium
                }
                HoverHandler { id: liveRetHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: veyra.returnToLive() }
            }
        }

        // =====================================================================
        // Tier 2: Slim 3-zone control strip (Transport | Title | Preset & Tools)
        // =====================================================================
        RowLayout {
            id: controlsRow
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: bar.compact ? 6 : 10

            // --- Left zone: Prev/Play/Next, ±10s, Volume (never widens seek rail) ---
            RowLayout {
                Layout.alignment: Qt.AlignVCenter
                spacing: 3

                BarIconBtn {
                    objectName: "cine-prev"
                    visible: ((bar.hasTimeline && !veyra.liveTimeshift.available) || bar.canZapChannel) && !bar.narrowWorkspace
                    implicitWidth: 24; implicitHeight: 24; iconSize: 13
                    glyph: "skipback"
                    tip: bar.canZapChannel ? qsTr("上一频道") : qsTr("上一集")
                    onTapped: veyra.playAdjacentTrack(-1)
                }

                // Primary 32px circular play/pause button
                Item {
                    objectName: "cine-play"
                    implicitWidth: 32
                    implicitHeight: 32
                    Rectangle {
                        anchors.fill: parent
                        radius: 16
                        color: Theme.barPlayBg
                    }
                    VIcon {
                        anchors.centerIn: parent
                        name: (veyra.running && !veyra.paused) ? "pausefill" : "playfill"
                        size: 14
                        filled: true
                        color: Theme.barPlayFg
                    }
                    scale: playTap.pressed ? 0.88 : (playHover.hovered ? 1.06 : 1.0)
                    Behavior on scale { NumberAnimation { duration: Theme.d(400); easing.bezierCurve: Theme.spring } }
                    HoverHandler { id: playHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { id: playTap; gesturePolicy: TapHandler.WithinBounds; onTapped: veyra.togglePlayPause() }
                }

                BarIconBtn {
                    objectName: "cine-next"
                    visible: ((bar.hasTimeline && !veyra.liveTimeshift.available) || bar.canZapChannel) && !bar.narrowWorkspace
                    implicitWidth: 24; implicitHeight: 24; iconSize: 13
                    glyph: "skipfwd"
                    tip: bar.canZapChannel ? qsTr("下一频道") : qsTr("下一集")
                    onTapped: veyra.playAdjacentTrack(1)
                }

                BarIconBtn {
                    visible: bar.hasTimeline && !bar.compact && !bar.narrowWorkspace
                    glyph: "back10"
                    tip: qsTr("后退 10 秒")
                    onTapped: veyra.seekBy(-10)
                }
                // Live console streams use the existing transport slot for disconnect.
                Ps5StreamStopButton {
                    id: stopStream
                    backend: veyra
                    implicitWidth: 28; implicitHeight: 28; radius: 14
                    onRequestStop: bar.requestDialog("ps5-stop")
                }
                BarIconBtn {
                    visible: !stopStream.visible && bar.hasTimeline && !bar.compact && !bar.narrowWorkspace
                    glyph: "fwd10"
                    tip: qsTr("前进 10 秒")
                    onTapped: veyra.seekBy(10)
                }

                Rectangle {
                    visible: !bar.narrowWorkspace
                    implicitWidth: 1
                    implicitHeight: 14
                    Layout.leftMargin: 2
                    Layout.rightMargin: 2
                    color: Theme.tint(0.12)
                }

                // Volume mute button + compact slider with floating percentage readout
                Item {
                    id: volWrap
                    visible: !bar.narrowWorkspace
                    implicitWidth: volRow.implicitWidth
                    implicitHeight: 30
                    HoverHandler { id: volWrapHover }

                    // Floating volume % badge appears cleanly above slider only when inline value is hidden
                    Rectangle {
                        readonly property bool showPct: !volumeValue.visible && (volWrapHover.hovered || volumeSlider.pressed) && !bar.menuOpen && !volumeSlider.editing
                        anchors.horizontalCenter: volRow.horizontalCenter
                        y: -height - 8
                        width: volPctText.implicitWidth + 12
                        height: 20
                        radius: 6
                        color: Theme.popover
                        border.width: 1
                        border.color: Theme.stroke2
                        opacity: showPct ? 1 : 0
                        visible: opacity > 0.01
                        Behavior on opacity { NumberAnimation { duration: Theme.d(130) } }
                        Text {
                            id: volPctText
                            anchors.centerIn: parent
                            text: Math.round(veyra.volume * 100) + "%"
                            color: Theme.t1
                            font.family: Theme.fontMono
                            font.pixelSize: 10
                        }
                    }

                    RowLayout {
                        id: volRow
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        BarIconBtn {
                            glyph: (veyra.muted || veyra.volume <= 0.005) ? "volx" : "vol"
                            tip: (veyra.muted || veyra.volume <= 0.005) ? qsTr("取消静音") : qsTr("静音")
                            active: veyra.muted || veyra.volume <= 0.005
                            onTapped: bar.toggleMute()
                        }
                        VSlider {
                            id: volumeSlider
                            objectName: "cine-volume"
                            Layout.preferredWidth: bar.compact ? 48 : 60
                            Layout.preferredHeight: 28
                            from: 0; to: veyra.maximumVolume; value: veyra.volume; inputScale: 100
                            defaultValue: 1
                            valueFromModel: true
                            fullKnobHitArea: true
                            onMoved: moved => {
                                if (moved > 0.005) bar.lastNonZeroVolume = moved
                                veyra.volume = moved
                            }
                        }
                        VSliderValue {
                            id: volumeValue
                            objectName: "cine-volume-value"
                            visible: bar.width >= 500
                            Layout.preferredWidth: 34
                            Layout.alignment: Qt.AlignVCenter
                            slider: volumeSlider
                            text: Math.round(veyra.volume * 100) + "%"
                            color: Theme.t2
                            pixelSize: 10
                        }
                    }
                }
            }

            // --- Center zone: Breathable title + subtle spec summary (no empty black box!) ---
            RowLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.alignment: Qt.AlignVCenter
                spacing: 8

                // Optional mini artwork: ONLY takes space if embedded artwork actually loaded.
                Item {
                    id: coverSlot
                    visible: bar.width >= 560 && coverArt.status === Image.Ready
                    implicitWidth: 22
                    implicitHeight: 22
                    Image {
                        id: coverArt
                        objectName: "cine-cover"
                        anchors.fill: parent
                        visible: false
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        cache: false
                        source: veyra.hasSource && !veyra.isCapture ? "image://veyra-thumb/cover/" + veyra.thumbnailGeneration : ""
                    }
                    MultiEffect {
                        source: coverArt
                        anchors.fill: coverArt
                        visible: coverSlot.visible
                        maskEnabled: true
                        maskSource: coverMask
                    }
                    Rectangle { id: coverMask; anchors.fill: coverArt; radius: 6; visible: false; layer.enabled: true }
                }

                RowLayout {
                    visible: bar.width >= 520
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 6
                    Text {
                        id: titleText
                        objectName: "cine-title"
                        // Takes what is left and elides; never runs under the right zone.
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.maximumWidth: Math.ceil(implicitWidth)
                        text: veyra.sourceName.length > 0 ? veyra.sourceName : qsTr("未打开")
                        color: Theme.t1
                        font.family: Theme.fontUi
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        font.variableAxes: Theme.axesDemiBold
                        elide: Text.ElideRight
                    }
                    Text {
                        id: specText
                        visible: bar.width >= 760 && veyra.sourceSummary.length > 0
                        Layout.maximumWidth: 160
                        text: "·  " + veyra.sourceSummary
                        color: Theme.t3
                        font.family: Theme.fontUi
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                    Item { Layout.fillWidth: true }
                }
            }

            // --- Right zone: Slim Preset Pill, CC, Audio, Rate, Controller, More, Fullscreen ---
            RowLayout {
                Layout.fillWidth: false
                Layout.alignment: Qt.AlignVCenter | Qt.AlignRight
                spacing: 3

                // Live capture: FG on/off, multiplier, SR on/off. The actions are the
                // hotkeys' (availability checks, notices); a multiplier pick never
                // switches frame generation on (pickFgMultiplier).
                RowLayout {
                    id: liveEnhance
                    objectName: "cine-live-enhance"
                    visible: bar.liveEnhanceShown
                    spacing: 3
                    BarChip {
                        objectName: "cine-fg"
                        text: "FG"
                        on: veyra.fgEnabled === true
                        tip: qsTr("补帧") + " · " + (on ? qsTr("已开启") : qsTr("已关闭"))
                        onTapped: veyra.toggleFgHotkey()
                    }
                    Rectangle {
                        id: fgSegments
                        objectName: "cine-fg-segments"
                        visible: bar.fgSegmentsShown
                        implicitWidth: segRow.implicitWidth + 4
                        implicitHeight: 26
                        radius: 13
                        color: Theme.tint(Theme.light ? 0.05 : 0.06)
                        border.width: 1
                        border.color: Theme.stroke2
                        Row {
                            id: segRow
                            anchors.centerIn: parent
                            spacing: 0
                            Repeater {
                                model: bar.fgSegmentsShown ? bar.fgChoices : []
                                delegate: Item {
                                    id: seg
                                    required property var modelData
                                    readonly property int rate: parseInt(modelData.id)
                                    readonly property bool current: veyra.fgEnabled === true && rate === Number(veyra.fgMultiplier)
                                    objectName: "cine-fg-x" + modelData.id
                                    width: segText.implicitWidth + 12
                                    height: 22
                                    Rectangle {
                                        anchors.fill: parent
                                        radius: 11
                                        color: seg.current ? Theme.accentSoft : segHover.hovered ? Theme.tint(Theme.light ? 0.08 : 0.10) : "transparent"
                                    }
                                    Text {
                                        id: segText
                                        anchors.centerIn: parent
                                        text: seg.modelData.label
                                        opacity: veyra.fgEnabled === true ? 1 : 0.45
                                        color: seg.current ? Theme.accent : Theme.t1
                                        font.family: Theme.fontMono
                                        font.pixelSize: 11
                                        font.weight: Font.Medium
                                    }
                                    HoverHandler { id: segHover; cursorShape: Qt.PointingHandCursor }
                                    ToolTip.visible: segHover.hovered && !bar.menuOpen
                                    ToolTip.text: veyra.fgEnabled === true ? qsTr("补帧 %1X").arg(seg.rate) : qsTr("补帧未开启")
                                    ToolTip.delay: 350
                                    TapHandler { gesturePolicy: TapHandler.WithinBounds; onTapped: veyra.pickFgMultiplier(seg.rate) }
                                }
                            }
                        }
                    }
                    BarChip {
                        objectName: "cine-fg-multiplier"
                        visible: !bar.fgSegmentsShown && bar.fgChoices.length > 0
                        text: (veyra.fgEnabled === true ? Number(veyra.fgMultiplier) : "–") + "X"
                        dim: veyra.fgEnabled !== true
                        tip: veyra.fgEnabled === true ? qsTr("补帧 %1X").arg(Number(veyra.fgMultiplier)) : qsTr("补帧未开启")
                        onTapped: veyra.cycleFgMultiplier()
                    }
                    BarChip {
                        objectName: "cine-sr"
                        text: "SR"
                        on: veyra.srEnabled === true
                        tip: qsTr("超分") + " · " + (on ? qsTr("已开启") : qsTr("已关闭"))
                        onTapped: veyra.toggleSrHotkey()
                    }
                    Rectangle {
                        implicitWidth: 1
                        implicitHeight: 14
                        Layout.leftMargin: 2
                        Layout.rightMargin: 2
                        color: Theme.tint(0.12)
                    }
                }

                // Slim 26px online quality/HDR selector when playing Bilibili / YouTube / Twitch
                Rectangle {
                    id: onlineQualityPill
                    objectName: "cine-online-quality"
                    visible: bar.width >= 480 && !!(bar.onlineState && bar.onlineState.active
                        && bar.onlineState.qualities && bar.onlineState.qualities.length > 0)
                    implicitWidth: onlineQualityRow.implicitWidth + 14
                    implicitHeight: 26
                    radius: 13
                    color: onlineQualityHover.hovered ? Theme.tint(Theme.light ? 0.10 : 0.11) : Theme.tint(Theme.light ? 0.05 : 0.06)
                    border.width: 1
                    border.color: Theme.accent
                    RowLayout {
                        id: onlineQualityRow
                        anchors.centerIn: parent
                        spacing: 4
                        Text {
                            Layout.maximumWidth: 80
                            text: (bar.onlineState && (bar.onlineState.qualityBadge || bar.onlineState.qualityLabel)) || qsTr("清晰度")
                            elide: Text.ElideRight
                            color: Theme.t1
                            font.family: Theme.fontUi
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                        VIcon { name: "down"; size: 11; color: Theme.t2 }
                    }
                    HoverHandler { id: onlineQualityHover; cursorShape: Qt.PointingHandCursor }
                    ToolTip.visible: onlineQualityHover.hovered && !bar.menuOpen
                    ToolTip.text: qsTr("切换在线清晰度 / HDR")
                    TapHandler { gesturePolicy: TapHandler.WithinBounds; onTapped: onlineQualityMenu.openAt(onlineQualityPill, "up") }
                }

                // Online danmaku / live chat quick toggle
                BarIconBtn {
                    objectName: "cine-danmaku-toggle"
                    visible: !!(bar.onlineState && bar.onlineState.active && bar.onlineState.hasDanmaku)
                    glyph: "type"
                    tip: veyra.danmakuEnabled ? qsTr("弹幕 / 实时聊天：开（点击关闭）") : qsTr("弹幕 / 实时聊天：关（点击开启）")
                    active: veyra.danmakuEnabled === true
                    onTapped: veyra.danmakuEnabled = !veyra.danmakuEnabled
                }

                // Slim 26px preset capsule with live engine state dot
                Rectangle {
                    id: presetPill
                    objectName: "cine-preset"
                    visible: bar.width >= 430
                    implicitWidth: presetRow.implicitWidth + 16
                    implicitHeight: 26
                    radius: 13
                    color: presetHover.hovered ? Theme.tint(Theme.light ? 0.10 : 0.11) : Theme.tint(Theme.light ? 0.05 : 0.06)
                    border.width: 1
                    border.color: Theme.stroke2
                    scale: presetTap.pressed ? 0.95 : 1.0
                    Behavior on scale { NumberAnimation { duration: Theme.d(360); easing.bezierCurve: Theme.spring } }
                    RowLayout {
                        id: presetRow
                        anchors.centerIn: parent
                        spacing: 6
                        Rectangle {
                            width: 6; height: 6; radius: 3
                            color: veyra.failed ? Theme.err : veyra.captureRecovering ? Theme.warn : Theme.ok
                        }
                        Text {
                            id: presetLabel
                            Layout.maximumWidth: bar.compact ? 56 : 84
                            text: veyra.currentPresetName.length > 0 ? veyra.currentPresetName : qsTr("预设")
                            elide: Text.ElideRight
                            color: Theme.t1
                            font.family: Theme.fontUi
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                    }
                    HoverHandler { id: presetHover; cursorShape: Qt.PointingHandCursor }
                    ToolTip.visible: presetHover.hovered && !bar.menuOpen
                    ToolTip.text: presetLabel.truncated ? veyra.currentPresetName : qsTr("切换画质预设")
                    TapHandler { id: presetTap; gesturePolicy: TapHandler.WithinBounds; onTapped: presetMenu.openAt(presetPill, "up") }
                }

                BarIconBtn {
                    glyph: "cc"
                    tip: qsTr("字幕")
                    active: veyra.subtitlePrimary >= 0 || veyra.gameSubEnabled === true
                    onTapped: ccMenu.openAt(this, "up")
                }

                BarIconBtn {
                    objectName: "cine-audio-tracks"
                    glyph: audioMenu.captureSource ? "vol" : "music"
                    tip: audioMenu.buttonLabel
                    warn: audioMenu.monitorOff
                    onTapped: audioMenu.openAt(this, "up")
                }

                PlaybackRateButton {
                    id: playbackRate
                    objectName: "cine-playback-rate"
                    implicitHeight: 26
                    menuBottomLimit: bar.menuBottomLimit
                }

                ControllerPanelButton {
                    objectName: "controller-panel-capsule"
                    visible: bar.controllerPanelAvailable
                    icon: true
                    iconName: "gamepad"
                    ghost: !bar.controllerPanelOpen
                    tip: qsTr("手柄映射")
                    onClicked: bar.requestControllerPanel()
                }

                // Overflow menu aggregating secondary tools cleanly (eliminates bar clutter)
                BarIconBtn {
                    id: moreBtn
                    objectName: "cine-more"
                    glyph: "more"
                    tip: qsTr("更多操作")
                    active: moreMenu.visible || loadMenu.visible
                    onTapped: moreMenu.openAt(moreBtn, "up")
                }

                BarIconBtn {
                    objectName: "cine-fullscreen"
                    glyph: "max"
                    tip: bar.fullscreen ? qsTr("退出全屏") : qsTr("全屏")
                    onTapped: bar.requestFullscreen()
                }
            }
        }
    }

    // =========================================================================
    // Upward Menus (Preset, Subtitles, More Tools, Load Source, Audio)
    // =========================================================================
    VMenu {
        id: presetMenu
        aboveLimit: bar.menuBottomLimit
        title: qsTr("预设")
        readonly property var mk: p => ({ label: p.name, note: p.note, checked: p.name === veyra.currentPresetName,
                                          tag: p.nodeMode ? qsTr("节点") : "", preset: p.index })
        readonly property var scenarios: (veyra.scenarioPresets || []).map(s => ({ label: s.label, note: s.note, tag: qsTr("方案"), scenario: s.id }))
        items: (scenarios.length > 0 ? [{ head: qsTr("推荐场景方案") }].concat(scenarios) : [])
            .concat([{ head: qsTr("列表预设") }]).concat(veyra.presets.filter(p => !p.nodeMode).map(mk))
            .concat([{ head: qsTr("节点预设") }]).concat(veyra.presets.filter(p => p.nodeMode).map(mk))
            .concat([{ sep: true }, { label: qsTr("去专业模式管理预设…"), icon: "sliders", act: "pro" }])
        onPicked: (i, o) => {
            if (o.act === "pro") bar.requestPage("pro")
            else if (o.scenario) veyra.applyScenarioPreset(o.scenario)
            else veyra.applyPresetIndex(o.preset)
        }
    }

    VMenu {
        id: onlineQualityMenu
        objectName: "cine-online-quality-menu"
        aboveLimit: bar.menuBottomLimit
        title: qsTr("在线清晰度")
        items: ((bar.onlineState && bar.onlineState.qualities) || []).map(q => ({
            label: q.label || q.badge || "",
            note: [q.videoCodec, q.audioCodec].filter(Boolean).join(" · "),
            tag: q.dolbyVision ? "DoVi" : (q.hdr ? "HDR" : ""),
            checked: q.selected === true,
            qIndex: q.index
        }))
        onPicked: (i, o) => {
            if (o.qIndex !== undefined && typeof veyra.selectOnlineQuality === "function")
                veyra.selectOnlineQuality(o.qIndex)
        }
    }

    VMenu {
        id: ccMenu
        aboveLimit: bar.menuBottomLimit
        title: qsTr("字幕")
        items: (veyra.isCapture ? [] : [{ label: qsTr("关闭", "off"), checked: veyra.subtitlePrimary < 0, track: -1 }]
            .concat(veyra.subtitleTracks.map(t => ({ label: t.label, note: t.note, track: t.index,
                                                     disabled: !t.usable, checked: t.index === veyra.subtitlePrimary })))
            .concat([{ label: qsTr("加载外部字幕…"), icon: "import", act: "load" },
                     { sep: true }]))
            .concat(bar.onlineState && bar.onlineState.active && bar.onlineState.hasDanmaku
                ? [{ label: qsTr("弹幕 / 实时聊天"), checked: veyra.danmakuEnabled === true, act: "danmaku" }]
                : [])
            .concat([{ label: qsTr("游戏字幕增强"), note: veyra.gameSubStatus || veyra.gameSubDatabaseName,
                         checked: veyra.gameSubEnabled === true, act: "gamesub" },
                     { label: qsTr("字幕设置…"), note: qsTr("字体、字号、描边、位置、延时"), icon: "type", act: "dlg" },
                     { label: qsTr("实时翻译设置…"), note: qsTr("语音 / 画面文字实时翻译"), icon: "type", act: "translation" }])
        onPicked: (i, o) => {
            if (o.act === "load") veyra.loadSubtitleDialog()
            else if (o.act === "danmaku") veyra.danmakuEnabled = !veyra.danmakuEnabled
            else if (o.act === "gamesub") veyra.gameSubEnabled = !veyra.gameSubEnabled
            else if (o.act === "dlg") bar.requestDialog("subtitle")
            else if (o.act === "translation") bar.requestDialog("translation")
            else if (o.track !== undefined) veyra.subtitlePrimary = o.track
        }
    }

    VMenu {
        id: moreMenu
        objectName: "cine-more-menu"
        aboveLimit: bar.menuBottomLimit
        title: qsTr("更多操作")
        items: {
            const list = [
                { label: qsTr("载入片源…"), icon: "folder", act: "load" },
                { label: qsTr("播放列表"), icon: "list", act: "playlist" },
                { label: qsTr("旋转画面 90°"), note: veyra.previewRotation ? (veyra.previewRotation + "°") : "", icon: "rotatecw", act: "rotate" },
                { sep: true },
                { label: qsTr("专业调节（画质 / 补帧 / 色彩）"), icon: "sliders", act: "pro" }
            ]
            if ((veyra.liveTranslation || null) !== null)
                list.push({ label: qsTr("实时翻译（画面文字 / 语音）"), icon: "type", checked: veyra.liveTranslation.enabled === true, act: "translation" })
            list.push({ label: qsTr("游戏字幕增强"), note: veyra.gameSubDatabaseName, icon: "type", checked: veyra.gameSubEnabled === true, act: "gamesub" })
            list.push({ label: qsTr("设置"), icon: "settings", act: "set" })
            list.push({ sep: true })
            if (bar.fullscreen)
                list.push({ label: qsTr("锁定全屏"), note: "Ctrl+L", icon: "lock", act: "lock" })
            list.push({ label: qsTr("隐藏播放条"), note: qsTr("顶部胶囊可重新打开"), icon: "eyeoff", act: "hide" })
            return list
        }
        onPicked: (i, o) => {
            switch (o.act) {
            case "load": Qt.callLater(() => loadMenu.openAt(moreBtn, "up")); break
            case "playlist": bar.requestPlaylist(); break
            case "rotate": veyra.previewRotation = (veyra.previewRotation + 90) % 360; break
            case "pro": bar.requestPage("pro"); break
            case "translation": bar.requestDialog("translation"); break
            case "gamesub": veyra.gameSubEnabled = !veyra.gameSubEnabled; break
            case "set": bar.requestPage("set"); break
            case "lock": bar.requestLock(); break
            case "hide": bar.requestHide(); break
            }
        }
    }

    VMenu {
        id: loadMenu
        objectName: "cine-load-menu"
        aboveLimit: bar.menuBottomLimit
        title: qsTr("载入片源")
        items: [
            { label: qsTr("打开视频"), note: qsTr("MP4 · MKV · 图片"), icon: "folder", act: "file" },
            { label: qsTr("播放地址…"), note: "HTTP · HTTPS · RTSP", icon: "cast", act: "network" },
            { label: qsTr("采集卡"), note: qsTr("HDMI 采集设备"), icon: "video", act: "capture" },
            { label: qsTr("PS5 串流"), note: qsTr("局域网串流"), icon: "gamepad", act: "ps5" },
            { label: qsTr("PC 串流"), note: qsTr("Sunshine 主机"), icon: "cast", act: "moonlight" },
            { label: qsTr("Xbox 串流"), note: qsTr("账号登录 · 实验"), icon: "gamepad", act: "xbox" },
            { label: qsTr("屏幕捕获"), note: qsTr("窗口或显示器"), icon: "monitor", act: "screen" }
        ]
        onPicked: (i, o) => {
            switch (o.act) {
            case "file": veyra.openFileDialog(); break
            case "network": veyra.openNetworkDialog(); break
            case "capture": veyra.openCaptureDialog(); break
            case "ps5": veyra.openPs5Dialog(); break
            case "moonlight": veyra.openMoonlightDialog(); break
            case "xbox": veyra.openXboxDialog(); break
            case "screen": veyra.openScreenCaptureDialog(); break
            }
        }
    }

    PlayerAudioMenu {
        id: audioMenu
        objectName: "cine-audio-menu"
        backend: veyra
        aboveLimit: bar.menuBottomLimit
        onSettingsRequested: bar.requestDialog("audio")
    }
}
