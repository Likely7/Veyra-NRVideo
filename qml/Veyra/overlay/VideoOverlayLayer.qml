// SPDX-License-Identifier: GPL-3.0-only
// Common Qt Quick display surface for subtitles and passive game HUDs.
pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: root
    objectName: "videoOverlayLayer"
    property rect videoRect: Qt.rect(0,0,width,height)
    property real currentTimeSec: 0
    property var gameSubCaption: null
    property var gameSubMusic: null
    property bool radioEnabled: true
    property bool npcEnabled: true
    property bool musicEnabled: true
    property bool policeEnabled: true
    property string musicPosition: "right"
    property int musicSize: 1
    property int gameSubDisplayMode: 0
    property int gameSubSize: 1
    property string gameSubPosition: "belowOfficial"
    property var layoutData: null
    property var policeCaption: null
    property var policeCaptions: null
    property var policeStatus: null
    property string policePosition: "topLeft"
    property bool showPoliceStatus: true
    property bool showPoliceCaption: true
    property bool showSourceText: false
    property real topInset: 0
    property real bottomInset: 0
    property bool reducedMotion: false
    default property alias hudItems: hudHost.data
    readonly property alias radio: radio
    readonly property alias police: police
    readonly property var channelCaptions: {
        if (gameSubCaption == null || gameSubCaption.visible === false) return []
        return gameSubCaption.channels && gameSubCaption.channels.length > 0
            ? gameSubCaption.channels : [gameSubCaption]
    }
    // Radio speech may play over a song. Preserve both timelines; only the
    // display position decides whether the radio temporarily covers lyrics.
    // NPC is hidden while either is active; police remains independent.
    readonly property bool hasSong: !!gameSubMusic && gameSubMusic.visible !== false
        && String(gameSubMusic.audioId || "").length > 0
    readonly property bool hasRadioCaption: channelCaptions.some(c => c.visible !== false
        && (c.source === "radio" || c.source === "podcast" || c.source === "music")
        && (String(c.original || "").trim().length > 0 || String(c.translation || "").trim().length > 0))
    readonly property var entertainmentCaption: {
        const channels = channelCaptions.filter(c => c.visible !== false && c.source !== "police" && c.source !== "music"
            && (String(c.original || "").trim().length > 0 || String(c.translation || "").trim().length > 0)
            && (c.source === "npc" ? npcEnabled && !(hasRadioCaption || hasSong) : radioEnabled))
        // Caption and song snapshots can arrive separately. A legacy lyric
        // fallback is only shown by itself, never merged into dialogue.
        if (channels.length === 0) return musicEnabled && !hasSong
            ? channelCaptions.find(c => c.visible !== false && c.source === "music"
                && (String(c.original || "").trim().length > 0 || String(c.translation || "").trim().length > 0)) || null
            : null
        if (channels.length === 1) return channels[0]
        // Preserve simultaneous dialogue lines without changing the song view.
        return {visible:true, source:channels.every(c => c.source === channels[0].source) ? channels[0].source : "",
            original:channels.map(c => String(c.original || "")).join("\n"),
            translation:channels.map(c => String(c.translation || c.original || "")).join("\n")}
    }
    readonly property var policeChannels: !policeEnabled ? [] : channelCaptions.filter(c => c.visible !== false && c.source === "police")
    function policeInput(c) {
        const primary = gameSubDisplayMode === 1 ? String(c.original || "")
            : String(c.translation || "").trim() ? String(c.translation) : String(c.original || "")
        return {visible:primary.trim().length>0,provisional:c.provisional === true,text:primary,
            identity:c.presentationId || c.audioId || "",audioId:c.audioId || "",speakerRole:c.speakerRole || "",
            sourceText:c.original || "",updatedAt:c.updatedAt,
            showEnglish:gameSubDisplayMode === 2 && !!String(c.original || "").trim()
                && !!String(c.translation || "").trim() && c.original !== c.translation}
    }
    readonly property var policeInputs: !policeEnabled ? [] : policeCaptions !== null ? policeCaptions
        : policeCaption !== null ? [policeCaption] : policeChannels.map(c => policeInput(c))
    readonly property bool radioSharesLyricsPosition: radio.captionVisible
        && ((musicPosition === "bottom" && gameSubPosition === "belowOfficial")
            || (musicPosition === "top" && gameSubPosition === "top"))
    readonly property bool hasContent: radio.captionVisible || (!radioSharesLyricsPosition && music.hasContent) || police.hasContent || hudHost.children.length > 0
    focus: false
    activeFocusOnTab: false
    enabled: false

    GameSubCaption {
        id: radio
        anchors.fill: parent
        videoRect: root.videoRect
        caption: root.entertainmentCaption
        displayMode: root.gameSubDisplayMode
        sizePreset: root.gameSubSize
        position: root.gameSubPosition
        bottomInset: root.bottomInset
        layoutData: root.layoutData
        topObstacle: police.statusBounds
    }
    RadioLyricsOverlay {
        id: music
        anchors.fill: parent
        videoRect: root.videoRect
        visible: !root.radioSharesLyricsPosition
        music: root.musicEnabled ? root.gameSubMusic : null
        position: root.musicPosition
        displayMode: root.gameSubDisplayMode
        sizePreset: root.musicSize
        bottomInset: root.bottomInset
        topObstacle: police.statusBounds
        reducedMotion: root.reducedMotion
    }
    PoliceChannelOverlay {
        id: police
        objectName: "policeOverlay"
        anchors.fill: parent
        videoRect: root.videoRect
        currentTimeSec: root.currentTimeSec
        caption: root.policeInputs.length ? root.policeInputs[0] : null
        captions: root.policeInputs
        status: root.policeEnabled ? root.policeStatus : null
        showStatus: root.policeEnabled && root.showPoliceStatus
        showCaption: root.policeEnabled && root.showPoliceCaption
        position: root.policePosition
        showSourceText: root.showSourceText
        gameSubActive: radio.captionVisible
        gameSubPosition: root.gameSubPosition
        topInset: root.topInset
        bottomInset: root.bottomInset
        reducedMotion: root.reducedMotion
    }
    Item {
        id: hudHost
        objectName: "additionalHudItems"
        x: root.videoRect.x; y: root.videoRect.y
        width: root.videoRect.width; height: root.videoRect.height
        clip: true
    }
}
