// SPDX-License-Identifier: GPL-3.0-only
// Installed as GameSub/ui/Hud.qml. No Veyra objects, Theme or private imports.
import QtQuick

Item {
    id: root
    readonly property int hudApiVersion: 1
    property var hudState: ({})
    readonly property bool hasContent: layer.hasContent
    readonly property var state: hudState || ({})
    function languageMode(override) {
        return override === 0 || override === 1 || override === 2 ? override : Number(state.displayMode || 0)
    }
    enabled: false
    focus: false
    activeFocusOnTab: false

    VideoOverlayLayer {
        id: layer
        anchors.fill: parent
        videoRect: root.state.layout ? root.state.layout.videoRect : Qt.rect(0,0,width,height)
        layoutData: root.state.layout || null
        customLayout: root.state.customLayout || null
        pixelRatio: root.state.pixelRatio || root.Screen.devicePixelRatio
        currentTimeSec: Number(root.state.timeSeconds || 0)
        uiLocale: root.state.uiLocale || ""
        gameSubCaption: root.state.active === false ? null : root.state.caption || null
        gameSubMusic: root.state.active === false ? null : root.state.music || null
        radioEnabled: root.state.radioEnabled !== false
        npcEnabled: root.state.npcEnabled !== false
        musicEnabled: root.state.musicEnabled !== false
        policeEnabled: root.state.policeEnabled !== false
        musicPosition: root.state.musicPosition || "right"
        musicSize: Number(root.state.musicSize === undefined ? 1 : root.state.musicSize)
        gameSubDisplayMode: root.languageMode()
        policeLanguageMode: root.languageMode(root.state.policeLanguageMode)
        policeRadioSize: Number(root.state.policeRadioSize ?? 1)
        radioDisplayMode: root.languageMode(root.state.radioDisplayMode)
        npcDisplayMode: root.languageMode(root.state.npcDisplayMode)
        musicDisplayMode: root.languageMode(root.state.musicDisplayMode)
        gameSubSize: Number(root.state.size === undefined ? 1 : root.state.size)
        gameSubPosition: root.state.position || "belowOfficial"
        bottomInset: Number(root.state.bottomInset || 0)
        reducedMotion: root.state.reducedMotion === true
        policeStatus: root.state.active === false ? null : root.state.policeStatus || null
        showPoliceStatus: Number(root.state.policeDisplayMode ?? 1) !== 0
        policePosition: root.state.policePosition || "topLeft"
        policeStatusPosition: root.state.policeStatusPosition || policePosition
        policeRadioPosition: root.state.policeRadioPosition || policePosition
    }
}
