// Home page, rebuilt from the design (pages-a.js PAGES.home + pages.css.home).
//
// The design is: a large logo, a two-line greeting, a 4-up grid of source cards
// (164x124 each), a "continue last capture" row, and a row of recent chips.
// The logo in the dock returns here; there is no other home affordance.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects

VPage {
    id: root
    signal requestPage(string page)
    signal requestOnboarding()
    signal requestGuide()
    readonly property Item onboardingEntry: guideEntry
    readonly property alias sourceViewport: homeScroll
    readonly property bool compact: height < 500
    function captureCard() {
        for (let i = 0; i < sourceCards.count; ++i) {
            const slot = sourceCards.itemAt(i)
            if (slot && slot.modelData.act === "capture") return slot.card
        }
        return null
    }
    // The coffee line under the title: Main opens Settings → Sponsored Authors.
    signal requestSponsor()
    // Main.qml keeps the home logo / wordmark hidden while the startup intro flies a
    // copy of it in, and aims that copy at these items.
    property bool introHold: false
    readonly property Item wordmarkItem: wordmark
    readonly property Item classicLogoItem: logoImg
    readonly property Item classicTitleItem: classicTitle

    Flickable {
        id: homeScroll
        objectName: "source-card-scroll"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: guideRow.top
        anchors.bottomMargin: 8
        contentWidth: width
        contentHeight: Math.max(height, homeContent.implicitHeight + 24)
        flickableDirection: Flickable.VerticalFlick
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: VScrollBar { }
    }

    ColumnLayout {
        id: homeContent
        parent: homeScroll.contentItem
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(root.compact ? 8 : 12, Math.round((homeScroll.height - height) / 2))
        spacing: root.compact ? 8 : 24

        // .home .mark: 128px wide, drop-shadow(0 0 20px rgba(255,255,255,.35)) and the
        // 4.5s "breathe" loop: at 50% the glow is 30px at .55 and the mark scales 1.02.
        // MultiEffect blur is 0..1 of blurMax (32px): 20px = .625, 30px = .94.
        // The layer is padded 40px on every side so the glow has room (a layer on the
        // bare image clips the shadow to the image's own bounds). Negative margins
        // keep the layout the same as a plain 128px image.
        Item {
            id: mark
            visible: !Theme.dusk
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: -40
            Layout.bottomMargin: -40
            implicitWidth: logoImg.implicitWidth + 80
            implicitHeight: logoImg.implicitHeight + 80
            property real breath: 0
            scale: 1 + 0.02 * breath
            // Only while the home page shows on GPU UI; in software UI mode keep the
            // idle home page completely static (0 presents/s) so CPU stays at 0%.
            SequentialAnimation on breath {
                running: !Theme.reduced && mark.visible && !root.introHold && !(typeof vySoftwareUi !== "undefined" && vySoftwareUi)
                loops: Animation.Infinite
                NumberAnimation { to: 1; duration: Theme.d(2250); easing.type: Easing.InOutSine }
                NumberAnimation { to: 0; duration: Theme.d(2250); easing.type: Easing.InOutSine }
            }
            Image {
                id: logoImg
                objectName: "home-logo"
                anchors.centerIn: parent
                source: Theme.logoImage
                sourceSize.width: root.compact ? 42 : 128
                fillMode: Image.PreserveAspectFit
                opacity: root.introHold ? 0 : 1
            }
            // A sibling MultiEffect, not layer.effect: Qt recreates a layer's effect item on
            // a screen DPI change while it walks the parent's children, and the walk then touched
            // the deleted item (crash moving the window to a 200 % monitor, field 2026-10-01).
            MultiEffect {
                source: logoImg
                anchors.fill: logoImg
                visible: !root.introHold && !Theme.light
                shadowEnabled: true
                shadowColor: Theme.dusk ? "#F396CE" : "#FFFFFF"
                shadowHorizontalOffset: 0
                shadowVerticalOffset: 0
                blurMax: 64
                shadowBlur: 0.625 + 0.3125 * mark.breath
                shadowOpacity: (Theme.dusk ? 0.22 : 0.35) + 0.2 * mark.breath
            }
        }

        // sunset: the user's wordmark (tools/qt_probe/make-wordmark-dusk.py) in place of the gamepad
        // and the title, a baked glow breathing behind it (the software scene graph draws no
        // MultiEffect). 0.24 of the page height, 130..210 px, so short windows keep the cards.
        Item {
            id: duskMark
            visible: Theme.dusk
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: wordmark.width
            implicitHeight: wordmark.height
            property real breath: 0
            // Only while it shows on GPU UI; keep software UI idle at 0 presents/s.
            SequentialAnimation on breath {
                running: !Theme.reduced && duskMark.visible && !root.introHold && !(typeof vySoftwareUi !== "undefined" && vySoftwareUi)
                loops: Animation.Infinite
                NumberAnimation { to: 1; duration: Theme.d(2250); easing.type: Easing.InOutSine }
                NumberAnimation { to: 0; duration: Theme.d(2250); easing.type: Easing.InOutSine }
            }
            Image {
                // wordmark-dusk-glow.png is the wordmark's box grown by 186/1164 of its width.
                readonly property real pad: wordmark.width * 186 / 1164
                x: -pad
                y: -pad
                width: wordmark.width + 2 * pad
                height: wordmark.height + 2 * pad
                source: "wordmark-dusk-glow.png"
                opacity: root.introHold ? 0 : 0.16 + 0.14 * duskMark.breath
            }
            Image {
                id: wordmark
                objectName: "home-wordmark"
                height: Math.round(root.compact ? Math.min(90, root.height * 0.15)
                                               : Math.max(130, Math.min(210, root.height * 0.24)))
                width: Math.round(height * 1164 / 969)
                source: "wordmark-dusk.png"
                sourceSize: Qt.size(width, height)
                opacity: root.introHold ? 0 : 1
            }
        }

        // .hello: .h1 plus a muted line. The line asks for a coffee; the whole of it
        // opens the sponsor section of settings.
        ColumnLayout {
            id: hello
            Layout.alignment: Qt.AlignHCenter
            spacing: 6
            Text {
                id: classicTitle
                objectName: "home-title"
                Layout.alignment: Qt.AlignHCenter
                visible: !Theme.dusk                    // the dusk wordmark says it
                opacity: root.introHold ? 0 : 1
                text: "Veyra NR Video"
                color: Theme.t1
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsH1
                font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
            }
            Text {
                objectName: "home-edition"
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: 560
                visible: !root.introHold
                text: "Veyra - CodyKoInABox Edition (experimental)"
                color: Theme.t2
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsBody
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }

            ForkNotice { fill: false; alignCenter: true }
            Item {
                id: sponsorLine
                objectName: "home-sponsor"
                Layout.alignment: Qt.AlignHCenter
                opacity: root.introHold ? 0 : 1
                Behavior on opacity { NumberAnimation { duration: Theme.d(260) } }
                implicitWidth: sponsorRow.implicitWidth
                implicitHeight: sponsorRow.implicitHeight
                Row {
                    id: sponsorRow
                    spacing: 5
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("This software is free and open source. If it helps you, you can →")
                        color: sponsorHover.hovered ? Theme.t1 : Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                    }
                    VIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "coffee"
                        size: 14
                        color: Theme.accent
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Buy the author a coffee")
                        color: Theme.accent
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        font.weight: Font.Medium
                        font.underline: sponsorHover.hovered
                    }
                }
                HoverHandler { id: sponsorHover; cursorShape: Qt.PointingHandCursor }
                TapHandler {
                    onTapped: {
                        veyra.logUi("ui-sponsor", "home link")
                        root.requestSponsor()
                    }
                }
            }
        }

        VButton {
            objectName: "home-playlist"
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Playlist · Import folder"); iconName: "list"
            onClicked: veyra.showPlaylist()
        }

        // .srcgrid: 164px cards, gap 12. Six cards since PC and Xbox streaming (1044 wide,
        // fits a 1280 window); a narrower window wraps them onto a second row.
        Flow {
            id: srcGrid
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(1044, root.width - 48)
            spacing: root.compact ? 8 : 12
            readonly property int cardWidth: root.compact
                ? Math.max(1, Math.min(164, Math.floor((Layout.preferredWidth - 5 * spacing) / 6))) : 164
            readonly property int cardHeight: root.compact ? 80 : 124
            // Capture subtitles name the last device. Remote Play always names
            // both supported transports, including before a console is saved.
            // Only the subtitle follows the live state. The cards themselves are a fixed
            // list: when the whole array was one binding, every Xbox / PC state change
            // (polling after sign-in) destroyed and rebuilt all six cards, and a click
            // landing during the rebuild was lost (field report 2026-10-02).
            function cardSub(act) {
                switch (act) {
                case "file": return qsTr("MP4 · MKV · images")
                case "capture": return veyra.hasCaptureSession ? veyra.captureSessionSummary.split(" · ")[0] : qsTr("HDMI capture device")
                case "ps5": return qsTr("PSN Remote / LAN")
                case "moonlight": return veyra.moonlight && veyra.moonlight.state.lastLabel ? veyra.moonlight.state.lastLabel : qsTr("Sunshine host")
                case "xbox": return veyra.xbox && veyra.xbox.state.lastLabel ? veyra.xbox.state.lastLabel : qsTr("Account sign-in · experimental")
                default: return qsTr("Window or display")
                }
            }
            Repeater {
                id: sourceCards
                model: [
                    { glyph: "video", title: qsTr("Capture card"), act: "capture" },
                    { glyph: "monitor", title: qsTr("Screen capture"), act: "screen" }
                ]
                // The layout owns the slot's position, so the card inside it is free to
                // move its own y for the hover lift (a y set on a layout child is
                // overwritten); the entrance rise goes on the slot.
                delegate: Item {
                    id: slot
                    required property var modelData
                    required property int index
                    readonly property alias card: srcCard
                    implicitWidth: srcGrid.cardWidth
                    implicitHeight: srcGrid.cardHeight
                    VRise { page: root; target: slot; d: 2 + slot.index }
                  Rectangle {
                    id: srcCard
                    objectName: "home-source-" + modelData.act
                    readonly property var modelData: slot.modelData
                    // .srccard: 164x124, radius 14, content pinned top and bottom.
                    width: slot.width
                    height: slot.height
                    radius: Theme.rCard
                    color: cardHover.hovered ? Theme.card2 : Theme.card
                    border.width: 1
                    border.color: activeFocus ? Theme.accent : cardHover.hovered ? Theme.stroke2 : Theme.stroke
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: sourceTitle.text
                    Accessible.description: sourceSubtitle.text
                    Accessible.onPressAction: activate()
                    function activationKey(key) {
                        return key === Qt.Key_Return || key === Qt.Key_Enter || key === Qt.Key_Space
                    }
                    Keys.onShortcutOverride: event => {
                        if (activationKey(event.key)) event.accepted = true
                    }
                    Keys.onPressed: event => {
                        if (!activationKey(event.key)) return
                        event.accepted = true
                        if (!event.isAutoRepeat) activate()
                    }
                    onActiveFocusChanged: {
                        if (!activeFocus) return
                        const top = mapToItem(homeScroll.contentItem, 0, 0).y
                        const bottom = top + height
                        const offset = bottom > homeScroll.contentY + homeScroll.height
                            ? bottom - homeScroll.height : Math.min(top, homeScroll.contentY)
                        homeScroll.contentY = Math.max(0, Math.min(offset, homeScroll.contentHeight - homeScroll.height))
                    }
                    function activate() {
                        veyra.logUi("ui-source", "home card act=" + modelData.act)
                        switch (modelData.act) {
                        case "file": veyra.openFileDialog(); break
                        case "capture": veyra.openCaptureDialog(); break
                        case "ps5": veyra.openPs5Dialog(); break
                        case "moonlight": veyra.openMoonlightDialog(); break
                        case "xbox": veyra.openXboxDialog(); break
                        case "screen": veyra.openScreenCaptureDialog(); break
                        }
                    }
                    // .srccard:hover { transform: translateY(-4px) }
                    y: cardHover.hovered ? -4 : 0
                    Behavior on y { NumberAnimation { duration: Theme.d(500); easing.bezierCurve: Theme.spring } }
                    scale: cardTap.pressed ? 0.97 : 1.0
                    Behavior on scale { NumberAnimation { duration: Theme.d(500); easing.bezierCurve: Theme.spring } }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: root.compact ? 8 : 14
                        spacing: 0
                        Rectangle {
                            // .srccard .ico: 34x34, radius 10, translucent plate.
                            implicitWidth: 34
                            implicitHeight: 34
                            radius: 10
                            color: Theme.tint(0.06)
                            VIcon {
                                anchors.centerIn: parent
                                name: modelData.glyph
                            }
                        }
                        Item { Layout.fillHeight: true }
                        ColumnLayout {
                            spacing: 3
                            Text {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                elide: Text.ElideRight
                                id: sourceTitle
                                text: modelData.title
                                color: Theme.t1
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.fsBody
                                font.weight: Font.Medium
                            }
                            Text {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                elide: Text.ElideRight
                                id: sourceSubtitle
                                text: srcGrid.cardSub(modelData.act)
                                color: Theme.t3
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.fsSmall
                            }
                        }
                    }
                    // PS5 controller control is switched on for the capture card.
                    VTag {
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.margins: 12
                        visible: modelData.act === "capture" && veyra.ps5Control.enabled === true
                        text: qsTr("PS5 pad")
                        kind: "acc"
                    }
                    HoverHandler { id: cardHover; cursorShape: Qt.PointingHandCursor }
                    ToolTip.visible: cardHover.hovered && (sourceTitle.truncated || sourceSubtitle.truncated)
                    ToolTip.text: sourceTitle.text + " · " + sourceSubtitle.text
                    TapHandler {
                        id: cardTap
                        onTapped: srcCard.activate()
                    }
                  }
                }
            }
        }

        VButton {
            objectName: "home-network"
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Open media URL…")
            iconName: "cast"
            onClicked: veyra.openNetworkDialog()
        }

        // .resume: 692 wide, an accent-tinted gradient plate, shown only when a
        // capture session was actually used before. Nothing invented: the text is
        // the recorded session, and the row is absent when there is none.
        Rectangle {
            id: resume
            objectName: "home-resume"
            Layout.alignment: Qt.AlignHCenter
            // The last source actually used: capture card, PS5 or screen capture.
            readonly property var last: veyra.lastSource
            visible: last.kind !== undefined
            implicitWidth: srcGrid.width
            implicitHeight: 54
            radius: 14
            border.width: 1
            border.color: Theme.stroke
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: Theme.accentSoft }
                GradientStop { position: 1.0; color: Theme.tint(0.03) }
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 10
                spacing: 14
                Rectangle {
                    implicitWidth: 34; implicitHeight: 34; radius: 10
                    color: Theme.accentSoft
                    VIcon {
                        anchors.centerIn: parent
                        name: resume.last.kind === "screen" ? "monitor" : resume.last.kind === "capture" ? "video" : "gamepad"
                        color: Theme.accent
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        text: qsTr("Continue last")
                        color: Theme.t1
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.fsBody
                        font.weight: Font.DemiBold; font.variableAxes: Theme.axesDemiBold
                    }
                    Text {
                        Layout.fillWidth: true
                        text: resume.last.summary || ""
                        color: Theme.t2
                        font.family: Theme.fontUi
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }
                VButton {
                    text: qsTr("Start")
                    iconName: "play"
                    primary: true
                    onClicked: veyra.resumeLastSource()
                }
            }
        }

        // .recent: 692 wide, left-aligned, wrapping; "recent" in --v-t3 then 28px chips
        // with a film/image icon. Present only when there are recent files; a chip
        // whose file is gone is dimmed and does nothing (clicking it cannot open it).
        // Custom: a "clear" action sits at the right edge of this block, so it lines up
        // with continues last's "Start" button above it, and it wears the same primary button.
        // Anchored Item rather than a layout: the chips' own width is what a layout
        // would use for its implicit size, and the long file names then widened the
        // whole column and pushed the button out of line.
        // It confirms first, because the list is a convenience the user may still want.
        Item {
            id: recentBlock
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: srcGrid.width
            implicitHeight: recent.height
            Layout.preferredHeight: implicitHeight
            visible: veyra.recentFiles.length > 0
            Flow {
                id: recent
                anchors.left: parent.left
                anchors.right: clearRecent.left
                anchors.rightMargin: 12
                anchors.top: parent.top
                spacing: 8
                Text {
                    height: 28
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Recent")
                    color: Theme.t3
                    font.family: Theme.fontUi
                    font.pixelSize: 12
                }
                Repeater {
                    model: veyra.recentFiles
                    delegate: Rectangle {
                        id: chip
                        required property var modelData
                        readonly property bool isImage: !modelData.network && /\.(png|jpe?g|bmp|webp|tiff?)$/i.test(modelData.path)
                    width: Math.min(recent.width, chipRow.implicitWidth + 22)
                    height: 28
                    radius: 99
                    opacity: modelData.exists ? 1 : 0.45
                    color: chipHover.hovered && modelData.exists ? Theme.tint(0.08) : Theme.tint(0.04)
                    border.width: 1
                    border.color: Theme.stroke
                    RowLayout {
                        id: chipRow
                        anchors.fill: parent
                        anchors.leftMargin: 11
                        anchors.rightMargin: 11
                        spacing: 7
                        VIcon {
                            name: chip.isImage ? "image" : "film"
                            size: 14
                            color: chipText.color
                        }
                        Text {
                            id: chipText
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            elide: Text.ElideMiddle
                            text: modelData.label
                            color: chipHover.hovered && modelData.exists ? Theme.t1 : Theme.t2
                            font.family: Theme.fontUi
                            font.pixelSize: 12
                        }
                    }
                    ToolTip.visible: chipHover.hovered && (!modelData.exists || chipText.truncated)
                    ToolTip.text: modelData.exists ? modelData.label : qsTr("The file no longer exists")
                    HoverHandler { id: chipHover; cursorShape: modelData.exists ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    TapHandler { onTapped: if (modelData.exists) veyra.openPath(modelData.path) }
                }
            }
            }
            VButton {
                id: clearRecent
                objectName: "home-clear-recent"
                // Same right inset as the resume card's own row (10), so this button's
                // right edge lands exactly on start's.
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.top: parent.top
                text: qsTr("Clear")
                iconName: "trash"
                primary: true
                tip: qsTr("Only clears this list; no file is deleted.")
                onClicked: clearRecentConfirm.open()
            }
        }
    }

    Row {
        id: guideRow
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 16
        spacing: 4
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("First time here?")
            color: Theme.t2
            font.family: Theme.fontUi
            font.pixelSize: Theme.fsBody
        }
        VButton {
            id: guideEntry
            objectName: "home-onboarding"
            text: qsTr("Open the quick tour")
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: text
            border.width: activeFocus ? 2 : 1
            border.color: activeFocus ? Theme.accent : Theme.stroke2
            onClicked: {
                forceActiveFocus()
                root.requestOnboarding()
            }
        }
        VButton {
            objectName: "home-guide"
            ghost: true
            text: qsTr("Picture & Capture Quick Guide")
            onClicked: root.requestGuide()
        }
    }

    // [data-in] entrance order from pages-a.js (the source cards rise from their delegate, --d 2-5).
    VRise { target: mark; d: 0 }
    VRise { target: hello; d: 1 }
    VRise { target: resume; d: 6 }
    VRise { target: recent; d: 7 }

    // Custom: clearing the home page's recent list. It only drops the history (the
    // files stay on disk), so the question says so, and the accept button repeats
    // the action word from the button that opened it.
    VConfirm {
        id: clearRecentConfirm
        objectName: "home-clear-recent-confirm"
        glyph: "film"
        title: qsTr("Clear recent playback history?")
        text: qsTr("Only clears this list; no file is deleted.")
        acceptText: qsTr("Clear")
        rejectText: qsTr("Cancel")
        onAccepted: veyra.clearRecentFiles()
    }
}
