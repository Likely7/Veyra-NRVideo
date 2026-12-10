// SPDX-License-Identifier: GPL-3.0-only
// A data-driven Qt Quick subtitle block. No recognition, polling or video reads.
// Keep the inline CaptionText unbound so RadioLyricsOverlay can instantiate it.
import QtQuick

Item {
    id: root
    objectName: "gameSubCaption"
    property var caption: null // {visible, original, translation, source}
    property bool channelVisible: true
    property int displayMode: 0 // translation first / original / bilingual
    property int sizePreset: 1
    property var placement: null
    readonly property real customScale: placement
        ? Math.max(0, Math.min(videoRect.width/1920, videoRect.height/1080))*placement.scale : 1
    property string position: "belowOfficial"
    property rect videoRect: Qt.rect(0, 0, width, height)
    property real bottomInset: 0
    property var layoutData: null // authoritative C++ projection, when supplied
    property rect topObstacle: Qt.rect(0, 0, 0, 0)
    // Match the font selected for the previous Windows subtitle edition.
    property string uiFont: "Microsoft YaHei UI"
    focus: false
    activeFocusOnTab: false
    enabled: false

    // Text.Outline alone has no width setting. Extend it in four directions
    // under the foreground, using the same glyphs, wrap and elision.
    component CaptionText: Text {
        id: face
        property bool strongOutline: true
        property string outlineText: text
        readonly property real outlineOffset: Math.min(1.25, font.pixelSize / 40)
        style: Text.Outline
        styleColor: "black"
        Repeater {
            model: face.strongOutline && face.visible && face.text.length ? 4 : 0
            delegate: Text {
                required property int index
                z: -1
                opacity: 0.6
                x: (index === 0 ? -1 : index === 1 ? 1 : 0) * face.outlineOffset
                y: (index === 2 ? -1 : index === 3 ? 1 : 0) * face.outlineOffset
                width: face.width
                height: face.height
                text: face.outlineText
                textFormat: face.textFormat
                font: face.font
                color: face.styleColor
                style: Text.Outline
                styleColor: face.styleColor
                horizontalAlignment: face.horizontalAlignment
                verticalAlignment: face.verticalAlignment
                wrapMode: face.wrapMode
                maximumLineCount: face.maximumLineCount
                elide: face.elide
            }
        }
    }

    readonly property string original: caption ? String(caption.original || "") : ""
    readonly property string translation: caption ? String(caption.translation || "") : ""
    readonly property string primary: displayMode === 1 ? original : translation.trim() ? translation : original
    readonly property string secondary: displayMode === 2 && translation.trim() && original.trim() && original !== translation ? original : ""
    readonly property string prefix: caption && caption.source === "radio" ? "电台："
        : caption && caption.source === "podcast" ? "播客："
        : caption && caption.source === "npc" ? "路人：" : ""
    readonly property rect baseBand: {
        if (placement) {
            return Qt.rect(videoRect.x + placement.x*videoRect.width, videoRect.y + placement.y*videoRect.height,
                           placement.width*customScale, placement.height*customScale)
        }
        if (layoutData != null) return layoutData.captionRect || Qt.rect(0, 0, 0, 0)
        const r = videoRect, top = r.y + r.height * .08
        const limit = Math.min(r.y + r.height, height - bottomInset)
        if (position === "top") return Qt.rect(r.x + r.width * .1, top, r.width * .8, Math.max(0, Math.min(limit, top+r.height*.28, r.y+r.height*.748)-top))
        if (position === "aboveOfficial") {
            const bottom = Math.min(limit, r.y + r.height * .748)
            return Qt.rect(r.x+r.width*.1, Math.max(top, bottom-r.height*.28), r.width*.8, Math.max(0, bottom-Math.max(top,bottom-r.height*.28)))
        }
        const bottom = Math.min(limit, r.y+r.height*.95)
        const start = Math.max(top, bottom-r.height*.28, r.y+r.height*.872)
        return Qt.rect(r.x+r.width*.1,start,r.width*.8,Math.max(0,bottom-start))
    }
    // Apply avoidance after either projection path, including authoritative C++
    // geometry. Never expand an empty/hidden native subtitle band.
    readonly property rect band: {
        const b = baseBand, o = topObstacle
        if (placement || position !== "top" || b.width <= 0 || b.height <= 0 || o.width <= 0 || o.height <= 0
            || b.y >= o.y+o.height || b.y+b.height <= o.y || b.x >= o.x+o.width || b.x+b.width <= o.x) return b
        const gap = 16, start = Math.max(b.x, o.x+o.width+gap), remaining = b.x+b.width-start
        if (remaining >= Math.min(320, videoRect.width*.45)) return Qt.rect(start,b.y,remaining,b.height)
        const below = Math.max(b.y, o.y+o.height+gap)
        return Qt.rect(b.x,below,b.width,Math.max(0,b.y+b.height-below))
    }
    // Preserve readable Chinese before the optional source line in a narrow band.
    FontMetrics { id: metrics; font.family: root.uiFont; font.pixelSize: 100 }
    readonly property real lineRatio: metrics.height/100
    readonly property bool showSecondary: secondary.length > 0 && (placement !== null || band.height >= 9+12*1.8*lineRatio)
    readonly property int primaryLines: placement ? 2 : band.height >= 6+(showSecondary ? 3 : 0)+(2+(showSecondary ? .8 : 0))*12*lineRatio ? 2 : 1
    readonly property real fontPx: {
        if (placement) return Math.max(1, Math.round(27*customScale))
        const desired = layoutData != null ? Number(layoutData.fontPx || 0)
            : [24,27,32][Math.max(0,Math.min(2,sizePreset))] * Math.min(videoRect.width/1920,videoRect.height/1080)
        const fit = (band.height-6-(showSecondary ? 3 : 0))/((primaryLines+(showSecondary ? .8 : 0))*lineRatio)
        return Math.max(12,Math.min(desired,fit))
    }
    readonly property bool captionVisible: channelVisible && !!caption && caption.visible !== false && primary.trim().length > 0
        && band.width > 0 && (placement ? band.height > 0
            : band.height >= 6+12*lineRatio && (layoutData == null || layoutData.fontPx > 0))
    function escaped(s) {
        return String(s).replace(/&/g,"&amp;").replace(/</g,"&lt;").replace(/>/g,"&gt;")
            .replace(/\r?\n/g,"<br/>")
    }
    Item {
        objectName: "gameSubBand"
        x: root.band.x; y: root.band.y
        width: root.band.width; height: root.band.height
        visible: root.captionVisible
        clip: true
        Column {
            objectName: "gameSubTextBlock"
            width: parent.width
            y: root.placement ? 4*root.customScale
                : root.position === "top" ? 2 : Math.max(0,parent.height-height-2)
            spacing: 3*root.customScale
            CaptionText {
                objectName: "gameSubPrimaryLine"
                width: parent.width
                textFormat: Text.StyledText
                text: (root.prefix ? '<font color="'+(root.caption.source === "npc" ? '#F7E6A5' : '#F38DBD')+'">'+root.escaped(root.prefix)+'</font>' : '') + root.escaped(root.primary)
                // Keep the colored source label on the foreground only.
                outlineText: root.escaped(root.prefix + root.primary)
                color: "#FAFAFA"
                font.family: root.uiFont; font.pixelSize: root.fontPx
                font.weight: Font.Normal
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap; maximumLineCount: root.primaryLines; elide: Text.ElideRight
            }
            CaptionText {
                objectName: "gameSubOriginalLine"
                width: parent.width
                visible: root.showSecondary
                text: root.secondary
                textFormat: Text.PlainText
                color: "#E5E5E5"
                font.family: root.uiFont; font.pixelSize: root.fontPx*.80
                font.weight: Font.Normal
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap; maximumLineCount: 1; elide: Text.ElideRight
            }
        }
    }
}
