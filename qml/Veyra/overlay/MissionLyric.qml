// SPDX-License-Identifier: GPL-3.0-only
// One timed lyric on the 1920 x 1080 video canvas. Loaded only for story music.
pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: root
    objectName: "missionLyric"
    property var song: null
    property int mode: 0
    property real bottomLimit: 1080
    property var obstacles: []
    property bool reducedMotion: false
    property string fallbackFont: "sans-serif"
    enabled: false
    focus: false
    activeFocusOnTab: false

    // The alternate edits share the typography of their parent song.
    readonly property string take: String(song?.audioId || "").replace(/^mission:/, "")
    readonly property string key: take === "8d3d71c4" ? "04" : take.replace(/^([0-9]{2})[a-z]$/, "$1")
    readonly property var cue: song?.cues?.find(c => c.index === song.currentIndex) || null
    readonly property string sourceText: String(cue?.original || "").trim()
    readonly property string translation: mode === 1 ? "" : String(cue?.translation || "").trim()
    readonly property bool bilingual: mode === 2 && !!translation && !!sourceText && translation !== sourceText
    readonly property bool han: /[\u3400-\u9fff\uf900-\ufaff]/.test(translation)
    readonly property bool vertical: key === "03" && han
    readonly property bool condensed: design.face === "cond"
    readonly property var design: profile(key)
    readonly property string original: condensed ? sourceText.toUpperCase() : sourceText
    readonly property string mainText: vertical ? Array.from(translation.replace(/　/g, "")).join("\n")
                                               : translation || original
    readonly property real pitch: vertical ? (mainText.split("\n").length - 1)*41 : 0

    // Positions are text centres in the approved small-type layouts. Convert
    // the authored ASS sizes to Qt pixels using the metrics of each font.
    function style(x, y, anchor, face, tint, silver, space, tracking, cn, en, step) {
        return {x, y, anchor, face, tint, silver, space, tracking, step,
                primary: Math.round(cn * (face === "cond" ? .6906077 : .6958942)),
                source: Math.round(en * (face === "cond" ? .7412898 : .6958942))}
    }
    function profile(id) {
        switch (id) {
        case "01": return style(1780,950,6,"italic","#F9DDA4","#E2E0D8",3.41,.19,46,33,36)
        case "02": return style(960,748,5,"italic","#FFE8C8","#F6D8C5",5.09,.32,48,33,38)
        case "03": return style(1749,183,6,"italic","#F5DAB6","#EFDDD0",3.71,.23,46,33,46)
        case "04": return style(126,150,4,"italic","#FFD2CC","#FBECDD",3.02,.25,46,33,36)
        case "05": case "06": case "07": case "08": case "09": case "10": case "11": {
            const right = id === "05" || id === "07" || id === "11"
            const y = {"06":152, "07":748, "09":147}[id] || 950
            return style(right ? 1784 : 126,y,right ? 6 : 4,"roman","#FFE7BB","#F4ECDD",2.44,.33,45,32,36)
        }
        case "12": return style(960,950,5,"cond","#FFE7B3","#FFF0ED",2.44,2.53,48,34,37)
        case "13": return style(126,950,4,"cond","#F2D7F0","#F6EADF",1.61,1.61,47,33,37)
        case "14": return style(960,950,5,"roman","#F9D6CD","#E2D6D9",4.52,.67,46,32,36)
        case "15": return style(122,127,4,"cond","#FFB688","#F6E7D7",1.44,1.33,46,33,36)
        case "16": return style(122,130,4,"cond","#FFDD8F","#FFF3D5",1.84,1.61,46,33,36)
        case "17": return style(128,124,4,"italic","#C8F6EE","#F2F9FF",3.36,.32,46,33,36)
        default: return style(960,726,5,"roman","#FFE7BB","#F4ECDD",2.44,.33,45,32,36)
        }
    }

    FontLoader {
        id: chinese
        source: root.condensed ? "fonts/NotoSansCJKsc-Bold.otf" : "fonts/NotoSerifCJKsc-Medium.otf"
    }
    FontLoader {
        id: latin
        source: root.condensed ? "fonts/BarlowCondensed-SemiBold.ttf"
            : root.design.face === "italic" ? "fonts/Garamond-Italic.ttf" : "fonts/Garamond-Roman.ttf"
    }

    readonly property int alignment: design.anchor === 4 ? Text.AlignLeft
        : design.anchor === 5 ? Text.AlignHCenter : Text.AlignRight
    readonly property real firstCentre: Math.max(21, (main.implicitHeight - pitch)/2 + 3)
    readonly property real secondCentre: firstCentre + pitch + (vertical ? design.step
        : Math.max(design.step, (main.implicitHeight + sub.implicitHeight)/2 - 2))
    readonly property real textWidth: Math.max(64, main.implicitWidth, bilingual ? sub.implicitWidth : 0) + 12
    readonly property real textHeight: Math.max(64, Math.ceil(bilingual ? secondCentre + sub.implicitHeight/2 + 5
        : firstCentre + (main.implicitHeight + pitch)/2 + 5))
    readonly property real fit: Math.min(1, 1660 / textWidth, 680 / textHeight)
    readonly property rect bounds: place()
    width: bounds.width
    height: bounds.height
    visible: !!mainText
    function place() {
        const w = textWidth*fit, h = textHeight*fit
        const anchor = design.x + (vertical ? 16 : 0)
        const x = design.anchor === 4 ? anchor-6 : design.anchor === 6 ? anchor-w+6 : anchor-w/2
        const y = design.y - firstCentre*fit
        const above = 1080*.748
        const below = 1080*.86
        // Line boxes can be taller than the glyphs in the reference layout.
        // Keep their full padding on the same side of the native dialogue.
        const low = Math.max(below, 950-firstCentre*fit)
        const preferred = design.y >= below ? low : y
        const candidates = [preferred, above-h, low, 96]
        for (const top of candidates) {
            if (top < 48 || top+h > bottomLimit || (top < below && top+h > above)) continue
            if (!obstacles.some(r => r.width > 0 && r.height > 0 && x < r.x+r.width
                                 && x+w > r.x && top < r.y+r.height && top+h > r.y))
                return Qt.rect(x,top,w,h)
        }
        return Qt.rect(0,0,0,0)
    }

    Item {
        width: root.textWidth
        height: root.textHeight
        transformOrigin: Item.TopLeft
        scale: root.fit
        GameSubCaption.CaptionText {
            id: main
            objectName: "missionLyricPrimary"
            x: root.vertical ? parent.width - 22 - width/2 : 6
            width: root.vertical ? implicitWidth : parent.width-12
            y: root.firstCentre + root.pitch/2 - implicitHeight/2
            text: root.mainText
            color: root.design.tint
            styleColor: "#cf100d0d"
            strongOutline: false
            textFormat: Text.PlainText
            horizontalAlignment: root.vertical ? Text.AlignHCenter : root.alignment
            lineHeightMode: root.vertical ? Text.FixedHeight : Text.ProportionalHeight
            lineHeight: root.vertical ? 41 : 1
            font.family: root.han ? chinese.name || root.fallbackFont
                : root.translation ? root.fallbackFont : latin.name || root.fallbackFont
            font.pixelSize: root.design.primary
            font.letterSpacing: root.han ? root.design.space : root.design.tracking
            font.weight: root.han ? (root.condensed ? Font.Bold : Font.Medium)
                : root.condensed ? Font.DemiBold : Font.Normal
            font.italic: !root.translation && root.design.face === "italic"
        }
        GameSubCaption.CaptionText {
            id: sub
            objectName: "missionLyricOriginal"
            x: 6
            width: parent.width-12
            y: root.secondCentre - implicitHeight/2
            visible: root.bilingual
            text: root.bilingual ? root.original : ""
            textFormat: Text.PlainText
            horizontalAlignment: root.alignment
            color: root.design.silver
            styleColor: "#cf100d0d"
            strongOutline: false
            font.family: latin.name || root.fallbackFont
            font.pixelSize: root.design.source
            font.letterSpacing: root.design.tracking
            font.weight: root.condensed ? Font.DemiBold : Font.Normal
            font.italic: root.design.face === "italic"
        }
    }
    // Keep adjacent lines continuous. Only fade when entering from a blank.
    opacity: mainText ? 1 : 0
    Behavior on opacity {
        enabled: !root.reducedMotion && root.visible
        NumberAnimation { duration: 150 }
    }
}
