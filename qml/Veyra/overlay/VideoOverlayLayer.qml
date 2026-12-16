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
    property string uiLocale: ""
    property string subtitleLocale: gameSubCaption?.locale || "zh-Hans"
    // The host translates its own chrome; standalone displays can use the subtitle locale.
    readonly property string labelLocale: uiLocale ? "" : (gameSubCaption?.locale || "")
    property var gameSubMusic: null
    property bool radioEnabled: true
    property bool npcEnabled: true
    property bool musicEnabled: true
    property bool policeEnabled: true
    property string musicPosition: "right"
    property int musicSize: 1
    property real pixelRatio: Screen.devicePixelRatio
    property int gameSubDisplayMode: 0
    property int policeLanguageMode: gameSubDisplayMode
    property int policeRadioSize: 1
    property int radioDisplayMode: gameSubDisplayMode
    property int npcDisplayMode: gameSubDisplayMode
    property int musicDisplayMode: gameSubDisplayMode
    readonly property int dialogueLanguageMode: entertainmentCaption?.source === "npc" ? npcDisplayMode : radioDisplayMode
    property int gameSubSize: 1
    property string gameSubPosition: "belowOfficial"
    // An already saved lower preset stays saved so a later return to single
    // language can restore it. Never draw bilingual dialogue in that band.
    readonly property bool dialogueMovesAbove: gameSubPosition === "belowOfficial"
        && dialogueLanguageMode === 2 && (radioEnabled || npcEnabled)
    readonly property string dialoguePosition: dialogueMovesAbove ? "aboveOfficial" : gameSubPosition
    property var layoutData: null
    property var customLayout: null
    // Maximum occupied areas, including padding, at the 1920×1080 reference size.
    readonly property var hudFootprints: ({
        dialogue: [840, 128], npc: [840, 128], lyrics: [396, 420],
        policeStatus: [300, 568], policeRadio: [620, 324]
    })
    readonly property var bottomLyricsFootprint: [840, 96]
    readonly property var placements: normalizedPlacements(customLayout)
    property var policeCaption: null
    property var policeCaptions: null
    property var policeStatus: null
    property string policePosition: "topLeft"
    property string policeStatusPosition: policePosition
    property string policeRadioPosition: policePosition
    property bool showPoliceStatus: true
    property bool showPoliceCaption: true
    property bool showSourceText: false
    property real topInset: 0
    property real bottomInset: 0
    property bool reducedMotion: false
    default property alias hudItems: hudHost.data
    readonly property alias radio: radio
    readonly property alias police: police
    function clamp(n, lo, hi) { return Math.min(hi, Math.max(lo, n)) }
    function normalizedPlacements(config) {
        if (!config || config.version !== 1 || !config.modules) return {}
        const result = {}
        for (const name of Object.keys(hudFootprints)) {
            const p = config.modules[name]
            if (!p || !Number.isFinite(p.x) || !Number.isFinite(p.y) || !Number.isFinite(p.scale)) continue
            const s = clamp(p.scale, .5, 2)
            // Classify the intended lyrics anchor before clamping it to the video.
            const position = name !== "lyrics" ? ""
                : p.y >= .60 && p.x >= .10 && p.x <= .65 ? "bottom"
                : p.x + hudFootprints.lyrics[0]*s/3840 >= .5 ? "right" : "left"
            const [w, h] = position === "bottom" ? bottomLyricsFootprint : hudFootprints[name]
            const width = name === "dialogue" || name === "npc"
                ? clamp(5*Math.round((Number.isFinite(p.width) ? p.width : 1)*20), 50,
                        Math.min(150, 5*Math.floor(192000/(w*s*5))))/100
                : 1
            const x = clamp(p.x, 0, Math.max(0, 1 - w*width*s/1920))
            const y = clamp(p.y, 0, Math.max(0, 1 - h*s/1080))
            result[name] = {x, y, scale: s, position, width: w*width, height: h,
                rightSide: x + w*s/3840 >= .5, lowerHalf: y + h*s/2160 >= .5}
        }
        return result
    }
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
    function isLyricCaption(c) {
        return c.source === "music" || c.channel === "music"
    }
    readonly property bool hasRadioCaption: channelCaptions.some(c => c.visible !== false
        && (c.source === "radio" || c.source === "podcast" || isLyricCaption(c))
        && (String(c.original || "").trim().length > 0 || String(c.translation || "").trim().length > 0))
    readonly property var entertainmentCaption: {
        // A lyric in the caption stream can outlive the song snapshot.
        // Never draw it in the dialogue band, even during that interval.
        const channels = channelCaptions.filter(c => c.visible !== false && c.source !== "police" && !isLyricCaption(c)
            && (String(c.original || "").trim().length > 0 || String(c.translation || "").trim().length > 0)
            && (c.source === "npc" ? npcEnabled && !(hasRadioCaption || hasSong) : radioEnabled))
        if (channels.length === 0) return null
        if (channels.length === 1) return channels[0]
        // Preserve simultaneous dialogue lines without changing the song view.
        return {visible:true, source:channels.every(c => c.source === channels[0].source) ? channels[0].source : "",
            original:channels.map(c => String(c.original || "")).join("\n"),
            translation:channels.map(c => String(c.translation || c.original || "")).join("\n")}
    }
    readonly property var policeChannels: !policeEnabled ? [] : channelCaptions.filter(c => c.visible !== false && c.source === "police")
    function policeInput(c) {
        const original = String(c.original || ""), translation = String(c.translation || "")
        const primary = policeLanguageMode === 1 ? original : translation.trim() ? translation : original
        return {visible:primary.trim().length>0,provisional:c.provisional === true,text:primary,
            identity:c.presentationId || c.audioId || "",audioId:c.audioId || "",speakerRole:c.speakerRole || "",
            sourceText:original,updatedAt:c.updatedAt,
            showEnglish:policeLanguageMode === 2 && !!original.trim() && !!translation.trim() && original !== translation}
    }
    readonly property var policeInputs: !policeEnabled ? [] : policeCaptions !== null ? policeCaptions
        : policeCaption !== null ? [policeCaption] : policeChannels.map(c => policeInput(c))
    readonly property bool radioSharesLyricsPosition: {
        if (!radio.captionVisible || !music.hasLyrics) return false
        if (!music.cinematic && (radio.caption?.source === "npc"
            || (music.position !== "top" && music.position !== "bottom"))) return false
        const speech = radio.band, lyrics = music.lyricsBounds
        return speech.x < lyrics.x+lyrics.width && lyrics.x < speech.x+speech.width
            && speech.y < lyrics.y+lyrics.height && lyrics.y < speech.y+speech.height
    }
    readonly property bool hasContent: radio.captionVisible || (!radioSharesLyricsPosition && music.hasContent) || police.hasContent || hudHost.children.length > 0
    focus: false
    activeFocusOnTab: false
    enabled: false

    GameSubCaption {
        locale: root.subtitleLocale
        labelLocale: root.labelLocale
        id: radio
        anchors.fill: parent
        videoRect: root.videoRect
        caption: root.entertainmentCaption
        placement: (caption?.source === "npc" ? root.placements.npc : root.placements.dialogue) || null
        displayMode: root.dialogueLanguageMode
        sizePreset: root.gameSubSize
        position: root.dialoguePosition
        bottomInset: root.bottomInset
        // The bridge projected the saved (lower) preset. Use the shared
        // above-subtitle geometry for the effective position instead.
        layoutData: root.dialogueMovesAbove && root.layoutData?.captionRect?.height > 0
            ? null : root.layoutData
        topObstacle: police.statusBounds
    }
    RadioLyricsOverlay {
        locale: root.subtitleLocale
        id: music
        anchors.fill: parent
        videoRect: root.videoRect
        visible: !root.radioSharesLyricsPosition
        music: root.musicEnabled ? root.gameSubMusic : null
        placement: cinematic ? null : root.placements.lyrics || null
        dialogueObstacle: cinematic && radio.captionVisible ? radio.band : Qt.rect(0,0,0,0)
        position: placement ? placement.position : root.musicPosition
        displayMode: root.musicDisplayMode
        sizePreset: placement ? 1 : root.musicSize
        bottomInset: root.bottomInset
        topObstacle: police.statusBounds
        reducedMotion: root.reducedMotion
    }
    PoliceChannelOverlay {
        locale: root.subtitleLocale
        uiLocale: root.uiLocale
        labelLocale: root.labelLocale
        id: police
        objectName: "policeOverlay"
        anchors.fill: parent
        videoRect: root.videoRect
        currentTimeSec: root.currentTimeSec
        caption: root.policeInputs.length ? root.policeInputs[0] : null
        captions: root.policeInputs
        status: root.policeEnabled ? root.policeStatus : null
        pixelRatio: root.pixelRatio
        showStatus: root.policeEnabled && root.showPoliceStatus
        showCaption: root.policeEnabled && root.showPoliceCaption
        position: root.policePosition
        statusPosition: root.policeStatusPosition
        radioPosition: root.policeRadioPosition
        statusPlacement: root.placements.policeStatus || null
        radioPlacement: root.placements.policeRadio || null
        radioSizePreset: root.policeRadioSize
        showSourceText: root.showSourceText
        gameSubActive: radio.captionVisible && !radio.placement
        gameSubPosition: root.dialoguePosition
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
