// SPDX-License-Identifier: GPL-3.0-only
// HUD layout and artwork by Jeonlegend97, from the Korean v1.1 patch assembled by SongGrylls.
// LocalizationPlus adapts the display inputs, translation and placement for current Veyra.
// A data-driven Qt Quick subtitle block. No recognition, polling or video reads.
import QtQuick
import "HudLanguage.js" as HudLanguage

Item {
    id: root
    objectName: "gameSubCaption"
    property string locale: "zh-Hans"
    property string labelLocale: ""
    readonly property bool rtl: HudLanguage.isRtl(locale)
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
    // Handoff §12 (GTA6 subtitle look): Spoqa Han Sans Neo Medium bundled in fonts/
    // (OFL), never the user's system copy. Falls back to the previous face on failure.
    FontLoader { id: arabicFont; source: "fonts/NotoSansArabic.ttf" }
    FontLoader { id: spoqaMedium; source: "fonts/SpoqaHanSansNeo-Medium.ttf" }
    FontLoader { id: spoqaRegular; source: "fonts/SpoqaHanSansNeo-Regular.ttf" }
    FontLoader { id: suitMedium; source: "fonts/SUIT-Medium.ttf" }
    FontLoader { id: suitRegular; source: "fonts/SUIT-Regular.ttf" }
    FontLoader { id: chineseRegular; source: "fonts/SourceHanSansSC-Regular.otf" }
    FontLoader { id: chineseMedium; source: "fonts/SourceHanSansSC-Medium.otf" }
    readonly property bool npc: caption?.source === "npc"
    readonly property string chineseFont: Qt.platform.os === "windows" || chineseRegular.status !== FontLoader.Ready
        ? "Microsoft YaHei UI" : chineseRegular.name
    readonly property string chineseDialogueFont: chineseMedium.status === FontLoader.Ready
        ? chineseMedium.name : chineseFont
    readonly property bool koreanPrimary: !rtl && HudLanguage.hasHangul(primary) && suitMedium.status === FontLoader.Ready
    readonly property bool koreanSecondary: !rtl && HudLanguage.hasHangul(secondary) && suitRegular.status === FontLoader.Ready
    readonly property bool chinesePrimary: HudLanguage.isChineseCaption(primary, locale)
    readonly property bool chineseSecondary: HudLanguage.isChineseCaption(secondary, locale)
    property string uiFont: chinesePrimary ? chineseDialogueFont
        : rtl ? HudLanguage.captionFamily(locale, arabicFont.name)
        : koreanPrimary ? suitMedium.name : npc ? chineseFont
        : spoqaMedium.status === FontLoader.Ready ? spoqaMedium.name : "Malgun Gothic"
    // Use the normal Latin apostrophe and punctuation advances in the source line.
    readonly property string uiFontRegular: chineseSecondary ? chineseDialogueFont
        : koreanSecondary ? suitRegular.name : !rtl && npc ? Qt.application.font.family
        : spoqaRegular.status === FontLoader.Ready ? spoqaRegular.name : uiFont
    readonly property int mediumWeight: koreanPrimary || spoqaMedium.status === FontLoader.Ready ? Font.Medium : Font.Bold
    readonly property int primaryWeight: chinesePrimary ? Font.Medium
        : rtl || (npc && !koreanPrimary) ? Font.Normal : mediumWeight
    // Chinese keeps its native advances on each line, even in a bilingual pair.
    readonly property real stretch: rtl || npc || chinesePrimary ? 1 : 0.93
    readonly property real tracking: rtl || npc || chinesePrimary ? 0 : 0.02
    readonly property real sourceStretch: rtl || npc || chineseSecondary ? 1 : 0.93
    readonly property real sourceTracking: rtl || npc || chineseSecondary ? 0 : 0.02
    // Shadow #000 @0.60 blur 3: the UI is drawn by the software scenegraph, where
    // MultiEffect does not run, so it is built from offset black copies
    // (inner ring r1.5 + outer ring r3 ≈ gaussian falloff). [dx, dy, opacity]
    readonly property var shadowTaps: {
        if (npc) return [] // Original NPC treatment: a crisp outline without a soft shadow.
        const taps = []
        for (let i = 0; i < 8; ++i) {
            const a = i*Math.PI/4
            taps.push([1.5*Math.cos(a), 1.5*Math.sin(a), 0.27])
            taps.push([3*Math.cos(a+Math.PI/8), 3*Math.sin(a+Math.PI/8), 0.08])
        }
        return taps
    }
    // Only the source label is tinted; NPC keeps its original pale yellow.
    readonly property color prefixInk: npc ? "#F7E6A5" : "#F38DBD"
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
                lineHeightMode: face.lineHeightMode
                lineHeight: face.lineHeight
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
    readonly property string standaloneLabel: labelLocale && caption
        ? HudLanguage.text(labelLocale, String(caption.source || "")) : ""
    readonly property string prefix: standaloneLabel
        ? standaloneLabel + (HudLanguage.base(labelLocale) === "zh" ? "：" : ": ")
        : caption && caption.source === "radio" ? qsTr("电台：")
        : caption && caption.source === "podcast" ? qsTr("播客：")
        : caption && caption.source === "npc" ? qsTr("路人：") : ""
    readonly property string isolatedPrimary: rtl ? "\u2068" + primary + "\u2069" : primary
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
    FontMetrics { id: metrics; font.family: root.uiFont; font.weight: root.primaryWeight; font.pixelSize: 100 }
    readonly property real lineRatio: metrics.height/100
    readonly property bool showSecondary: secondary.length > 0 && (placement !== null || band.height >= 9+12*1.8*lineRatio)
    readonly property int primaryLines: placement ? 2 : band.height >= 6+(showSecondary ? 3 : 0)+(2+(showSecondary ? .8 : 0))*12*lineRatio ? 2 : 1
    readonly property real fontPx: {
        if (placement) return Math.max(1, Math.round(27*customScale))
        // Older hosts project 27 px for medium. Use the video size for both
        // projected and relocated captions so switching languages keeps the same scale.
        const desired = [20,24,32][Math.max(0,Math.min(2,sizePreset))]
            * Math.min(videoRect.width/1920,videoRect.height/1080)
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
        // Handoff §12: outline #000 + shadow #000 @0.60 blur 3, width 93%, tracking +2%.
        Column {
            objectName: "gameSubTextBlock"
            width: parent.width
            y: root.placement ? 4*root.customScale : root.position === "top" ? 2 : Math.max(0,parent.height-height-2)
            spacing: (root.npc ? 3 : 2)*root.customScale
            Item {
                width: parent.width
                height: root.rtl ? Math.ceil(Math.max(primaryLine.contentHeight,
                    primaryLine.baselineOffset + Math.max(0, primaryLine.lineCount-1)*primaryLine.lineHeight
                    + primaryLine.font.pixelSize*.38) - primaryLine.rtlLeading)
                    : primaryLine.height
                Item {
                    id: primaryScaled
                    // Lay the line out at width/0.93, then compress it back to the band.
                    width: parent.width/root.stretch
                    height: parent.height
                    x: (parent.width-width)/2
                    transform: Scale { origin.x: primaryScaled.width/2; xScale: root.stretch }
                    Repeater {
                        model: root.shadowTaps
                        delegate: Text {
                            required property var modelData
                            x: modelData[0]/root.stretch; y: primaryLine.y + modelData[1]; opacity: modelData[2]
                            width: primaryLine.width
                            text: primaryLine.plainText
                            textFormat: Text.PlainText
                            color: "#000000"
                            font: primaryLine.font
                            horizontalAlignment: primaryLine.horizontalAlignment
                            lineHeightMode: primaryLine.lineHeightMode; lineHeight: primaryLine.lineHeight
                            wrapMode: primaryLine.wrapMode; maximumLineCount: primaryLine.maximumLineCount; elide: primaryLine.elide
                        }
                    }
                    CaptionText {
                        id: primaryLine
                        // At 24 px and above the black copies already supply the outline.
                        // Outlining the fill again thickens the visible Chinese strokes.
                        style: root.chinesePrimary && strongOutline && font.pixelSize >= 24 ? Text.Normal : Text.Outline
                        objectName: "gameSubPrimaryLine"
                        // Reserve the drawn baselines, not the extra leading of an RTL fallback face.
                        readonly property real rtlLeading: root.rtl ? Math.max(0, baselineOffset - font.pixelSize) : 0
                        readonly property string plainText: root.prefix + root.isolatedPrimary
                        y: -rtlLeading
                        width: parent.width
                        textFormat: root.rtl ? Text.PlainText : Text.StyledText
                        // Prefix and line share size/weight; only "prefix:" is tinted.
                        text: root.rtl ? plainText : (root.prefix ? '<font color="'+root.prefixInk+'">'+root.escaped(root.prefix)+'</font>' : '') + root.escaped(root.primary)
                        outlineText: root.rtl ? plainText : root.escaped(plainText)
                        color: root.npc || root.chinesePrimary ? "#FAFAFA" : "#F5F5F5"
                        font.family: root.uiFont; font.pixelSize: root.fontPx
                        font.weight: root.primaryWeight
                        font.letterSpacing: root.fontPx*root.tracking
                        horizontalAlignment: Text.AlignHCenter
                        lineHeightMode: root.rtl ? Text.FixedHeight : Text.ProportionalHeight
                        lineHeight: root.rtl ? root.fontPx * 1.45 : 1
                        wrapMode: Text.Wrap; maximumLineCount: root.primaryLines; elide: Text.ElideRight
                    }
                }
            }
            Item {
                width: parent.width
                height: originalLine.height
                visible: root.showSecondary
                Item {
                    id: originalScaled
                    width: parent.width/root.sourceStretch
                    height: parent.height
                    x: (parent.width-width)/2
                    transform: Scale { origin.x: originalScaled.width/2; xScale: root.sourceStretch }
                    Repeater {
                        model: root.shadowTaps
                        delegate: Text {
                            required property var modelData
                            x: modelData[0]/root.sourceStretch; y: modelData[1]; opacity: modelData[2]
                            width: originalLine.width
                            text: originalLine.text
                            textFormat: Text.PlainText
                            color: "#000000"
                            font: originalLine.font
                            horizontalAlignment: originalLine.horizontalAlignment
                            wrapMode: originalLine.wrapMode; maximumLineCount: 1; elide: originalLine.elide
                        }
                    }
                    CaptionText {
                        id: originalLine
                        objectName: "gameSubOriginalLine"
                        width: parent.width
                        text: root.secondary
                        textFormat: Text.PlainText
                        color: root.chineseSecondary ? "#FAFAFA" : root.npc ? "#E5E5E5" : "#FFFFFF"
                        font.family: root.rtl && !root.chineseSecondary ? Qt.application.font.family : root.uiFontRegular; font.pixelSize: root.fontPx*.80
                        font.weight: root.chineseSecondary ? Font.Medium : Font.Normal
                        font.letterSpacing: root.fontPx*.80*root.sourceTracking
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap; maximumLineCount: 1; elide: Text.ElideRight
                    }
                }
            }
        }
    }
}
