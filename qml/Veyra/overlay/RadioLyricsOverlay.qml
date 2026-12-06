// SPDX-License-Identifier: GPL-3.0-only
// Passive song presentation. The worker selects cues on the playback audio clock.
pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: root
    objectName: "radioLyricsOverlay"
    property rect videoRect: Qt.rect(0,0,width,height)
    property var music: null
    property string position: "right"
    property int displayMode: 0
    property int sizePreset: 1
    property real bottomInset: 0
    property rect topObstacle: Qt.rect(0,0,0,0)
    property bool reducedMotion: false
    readonly property real hudScale: Math.max(0,Math.min(videoRect.width/1920,videoRect.height/1080))
    readonly property real canvasLeft: videoRect.x+(videoRect.width-1920*hudScale)/2
    readonly property real canvasTop: videoRect.y+(videoRect.height-1080*hudScale)/2
    readonly property bool horizontal: position === "bottom"
    readonly property bool sideLyrics: position === "right" || position === "left"
    readonly property bool hasTrack: !!music && music.visible !== false && String(music.audioId || "").length > 0
    readonly property int currentCueIndex: hasTrack ? Number(music.currentIndex === undefined ? -1 : music.currentIndex) : -1
    readonly property var lyricCues: hasTrack && music.cues ? music.cues : []
    readonly property var currentCue: lyricCues.find(c => Number(c.index) === currentCueIndex) || null
    readonly property string currentText: currentCue ? primary(currentCue.original,currentCue.translation) : ""
    // In a gap the worker sends at most two neighbors and no current cue.
    readonly property var contextCues: currentCueIndex < 0 && sideLyrics
        ? lyricCues.filter(c => primary(c.original,c.translation).trim().length > 0) : []
    readonly property bool hasContext: contextCues.length > 0
    readonly property int pastContextIndex: {
        const first = contextCues[0]
        return first && (contextCues.length > 1 || Number(first.endSeconds) <= Number(music?.positionSeconds))
            ? Number(first.index) : -1
    }
    readonly property real targetScrollIndex: currentCueIndex >= 0 ? currentCueIndex
        : !contextCues.length ? -1 : pastContextIndex >= 0 ? pastContextIndex+.5 : Number(contextCues[0].index)-.5
    readonly property real mainFontPx: [26,30,34][Math.max(0,Math.min(2,sizePreset))]
    readonly property real englishFontPx: [22,25,28][Math.max(0,Math.min(2,sizePreset))]
    readonly property real englishSecondaryPx: [17,20,23][Math.max(0,Math.min(2,sizePreset))]
    FontLoader { id: chineseRegular; source: "fonts/SourceHanSansSC-Regular.otf" }
    FontLoader { id: englishRegular; source: "fonts/RobotoCondensed-Regular.ttf" }
    FontLoader { id: englishItalic; source: "fonts/RobotoCondensed-Italic.ttf" }
    FontLoader { id: chineseMedium; source: "fonts/SourceHanSansSC-Medium.otf" }
    FontLoader { id: englishMedium; source: "fonts/RobotoCondensed-Medium.ttf" }
    readonly property string uiFont: chineseRegular.status === FontLoader.Ready ? chineseRegular.name : "Microsoft YaHei UI"
    readonly property string englishFont: englishRegular.status === FontLoader.Ready ? "Roboto Condensed" : "sans-serif"
    function hasHan(text) {
        return /[\u3400-\u9fff\uf900-\ufaff\u{20000}-\u{323af}]/u.test(text)
    }
    function lyricFont(text) { return hasHan(text) ? uiFont : englishFont }
    function lyricSize(text) { return hasHan(text) ? mainFontPx : englishFontPx }
    function secondarySize(text) { return hasHan(text) ? mainFontPx : englishSecondaryPx }
    readonly property real designBottom: hudScale > 0 ? Math.min(1080,(height-bottomInset-canvasTop)/hudScale) : 0
    readonly property rect lyricsRect: geometry()
    readonly property bool hasLyrics: hasTrack && (currentText.trim().length > 0 || hasContext)
        && lyricsRect.width > 0 && lyricsRect.height >= 64
    readonly property real metadataGap: 10
    readonly property real metadataY: lyricsRect.y-metaColumn.height-metadataGap
    readonly property bool metadataVisible: hasTrack && sideLyrics
        && metadataY+metaColumn.height <= Math.min(1080*.748,designBottom)
    readonly property bool hasContent: hudScale > 0 && (hasLyrics || metadataVisible)
    readonly property rect lyricsBounds: Qt.rect(canvasLeft+lyricsRect.x*hudScale,canvasTop+lyricsRect.y*hudScale,
                                               lyricsRect.width*hudScale,lyricsRect.height*hudScale)
    readonly property rect metadataBounds: metadataVisible ? Qt.rect(canvasLeft+metaColumn.x*hudScale,
        canvasTop+metadataY*hudScale,metaColumn.width*hudScale,metaColumn.height*hudScale) : Qt.rect(0,0,0,0)
    readonly property rect contrastBounds: contrastGeometry()
    property string loadedAudioId: ""
    property real loadedScrollIndex: -1
    property bool animateMoves: false
    property real scrollIndex: -1
    FontMetrics {
        id: lyricMetrics
        font.family: root.lyricFont(root.currentText || "字")
        font.pixelSize: root.lyricSize(root.currentText || "字")
        font.weight: Font.Normal
    }
    FontMetrics {
        id: sourceMetrics
        readonly property string source: root.currentCue ? String(root.currentCue.original || "") : ""
        font.family: root.lyricFont(source)
        font.pixelSize: root.secondarySize(source)
        font.italic: !root.hasHan(source)
        font.weight: Font.Normal
    }
    // The lower subtitle band must stay clear of the original dialogue.
    // Fit only the bilingual pair when the selected fonts exceed that band.
    readonly property real bottomPairScale: horizontal
        ? Math.max(0,Math.min(1,(lyricsRect.height-6)/(lyricMetrics.height+sourceMetrics.height+4))) : 1
    readonly property int currentLineLimit: position === "top" || horizontal
        || lyricsRect.height < 2*(lyricMetrics.height+sourceMetrics.height)+lyricMetrics.height*1.64+28 ? 1 : 2
    readonly property real currentLyricHeight: {
        for (let i=0;i<verticalRows.count;++i) {
            const line=verticalRows.itemAt(i)
            if (line && line.current) return line.textHeight
        }
        return lyricMetrics.height
    }
    readonly property int neighborLineLimit: position !== "top" && !horizontal
        && lyricsRect.height >= currentLyricHeight+2*lyricMetrics.height*1.64+24 ? 2 : 1
    readonly property real neighborExtent: {
        let height=lyricMetrics.height*.86
        for (let i=0;i<verticalRows.count;++i) {
            const line=verticalRows.itemAt(i)
            if (line && (hasContext || Math.abs(line.cueNumber-currentCueIndex)===1))
                height=Math.max(height,line.textHeight*(line.beforeCenter ? .78 : .86))
        }
        return height
    }
    readonly property real tallestLyric: {
        let height=0
        for (let i=0;i<verticalRows.count;++i) {
            const line=verticalRows.itemAt(i)
            if (line && (hasContext || Math.abs(line.cueNumber-currentCueIndex)<=1)) height=Math.max(height,line.textHeight)
        }
        return height
    }
    property real rowHeight: horizontal ? lyricsRect.height
        : Math.min(Math.max(tallestLyric,lyricMetrics.height)+16,
                   Math.max(0,(lyricsRect.height-neighborExtent-8)/2))
    Behavior on rowHeight {
        enabled: root.animateMoves && !root.reducedMotion
        NumberAnimation { duration:380; easing.type:Easing.InOutCubic }
    }
    Behavior on scrollIndex {
        enabled: root.animateMoves && !root.reducedMotion
        NumberAnimation { duration: 380; easing.type: Easing.InOutCubic }
    }
    enabled: false
    focus: false
    activeFocusOnTab: false

    function primary(original,translation) {
        const source=String(original || ""), zh=String(translation || "")
        return displayMode === 1 ? source : zh.trim() ? zh : source
    }
    function geometry() {
        let r=position === "top" ? Qt.rect(1920*.34,1080*.06,1920*.32,1080*.16)
            : horizontal ? Qt.rect(1920*.22,1080*.872,1920*.56,1080*.078)
            : Qt.rect(position === "left" ? 1920*.015 : 1920*.765,1080*.34,1920*.22,1080*.28)
        if (hudScale <= 0) return Qt.rect(0,0,0,0)
        const o=Qt.rect((topObstacle.x-canvasLeft)/hudScale,(topObstacle.y-canvasTop)/hudScale,
                        topObstacle.width/hudScale,topObstacle.height/hudScale)
        const contentTop=position === "left" ? r.y-metaColumn.height-metadataGap : r.y
        const overlap=o.width>0 && o.height>0 && r.x<o.x+o.width && r.x+r.width>o.x && contentTop<o.y+o.height && r.y+r.height>o.y
        if (overlap && position === "left") r.y=Math.max(r.y,o.y+o.height+24+metaColumn.height+metadataGap)
        if (overlap && position === "top") {
            const start=Math.max(r.x,o.x+o.width+16), remaining=1920*.72-start
            if (remaining >= 400) { r.x=start; r.width=Math.min(r.width,remaining) }
            else r.y=Math.max(r.y,o.y+o.height+16)
        }
        const bottom=horizontal ? Math.min(1080*.95,designBottom) : Math.min(1080*.748,designBottom)
        r.height=Math.max(0,Math.min(r.height,bottom-r.y))
        if (!horizontal && r.height < 170) r.height=0
        if (horizontal && r.height < 64) r.height=0
        return r
    }
    function contrastGeometry() {
        if (!hasContent) return Qt.rect(0,0,0,0)
        let x=hasLyrics ? lyricsRect.x : metaColumn.x
        let top=hasLyrics ? lyricsRect.y : metadataY
        let right=hasLyrics ? lyricsRect.x+lyricsRect.width : metaColumn.x+metaColumn.width
        let bottom=hasLyrics ? lyricsRect.y+lyricsRect.height : metadataY+metaColumn.height
        if (metadataVisible) {
            x=Math.min(x,metaColumn.x); top=Math.min(top,metadataY)
            right=Math.max(right,metaColumn.x+metaColumn.width)
            bottom=Math.max(bottom,metadataY+metaColumn.height)
        }
        const leftEdge=position === "left" ? 0 : Math.max(0,x-18)
        const rightEdge=position === "right" ? 1920 : Math.min(1920,right+18)
        return Qt.rect(leftEdge,Math.max(0,top-18),rightEdge-leftEdge,
            Math.min(1080,bottom+18)-Math.max(0,top-18))
    }
    function findCue(number) {
        for (let i=0;i<cueModel.count;++i) if (cueModel.get(i).cueNumber === number) return i
        return -1
    }
    function syncCues() {
        const id=hasTrack ? String(music.audioId) : ""
        const rows=currentCueIndex<0 ? contextCues : lyricCues
        const target=targetScrollIndex
        const replace=id!==loadedAudioId || !rows.length || !cueModel.count || target<loadedScrollIndex
            || target-loadedScrollIndex>1
        animateMoves=!replace && !reducedMotion
        if (replace) cueModel.clear()
        // Position rows by cue number, not by a rebuilt Column's accumulated
        // height. Pruning off-screen rows therefore cannot reset the scroll.
        for (let i=cueModel.count-1;i>=0;--i) {
            const n=cueModel.get(i).cueNumber
            if (currentCueIndex<0 ? !rows.some(c => Number(c.index)===n) : Math.abs(n-currentCueIndex)>2)
                cueModel.remove(i)
        }
        for (const cue of rows) {
            const data={cueNumber:Number(cue.index),sourceText:String(cue.original || ""),translatedText:String(cue.translation || "")}
            const at=findCue(data.cueNumber)
            if (at<0) cueModel.append(data)
            else if (cueModel.get(at).sourceText!==data.sourceText || cueModel.get(at).translatedText!==data.translatedText) cueModel.set(at,data)
        }
        scrollIndex=target
        loadedAudioId=id; loadedScrollIndex=target
    }
    onMusicChanged: Qt.callLater(syncCues)
    onContextCuesChanged: Qt.callLater(syncCues)
    onPositionChanged: { animateMoves=false; Qt.callLater(function(){root.animateMoves=!root.reducedMotion}) }
    Component.onCompleted: Qt.callLater(syncCues)
    ListModel { id: cueModel; objectName:"lyricsCueModel" }

    component LyricLine: Item {
        id: line
        required property int cueNumber
        required property string sourceText
        required property string translatedText
        property bool rowHorizontal: false
        readonly property bool current: root.currentCueIndex===cueNumber
        readonly property bool beforeCenter: root.hasContext ? cueNumber===root.pastContextIndex : cueNumber<root.currentCueIndex
        readonly property real wheelPhase: root.hasContext
            ? root.targetScrollIndex-root.scrollIndex+(beforeCenter ? -.65 : .65)
            : cueNumber-root.scrollIndex
        readonly property real wheelAngle: Math.max(-76,Math.min(76,wheelPhase*38))*Math.PI/180
        readonly property real wheelTravel: Math.sin(wheelAngle)/Math.sin(38*Math.PI/180)
        readonly property real wheelCompression: root.reducedMotion ? 1 : Math.cos(wheelAngle)
        readonly property real frontness: Math.max(0,1-Math.abs(wheelPhase))
        readonly property bool softened: visible && rowHorizontal===root.horizontal && !current
            && (root.hasContext || Math.abs(root.currentCueIndex-cueNumber)===1)
        readonly property real softResolution: beforeCenter ? .58 : .72
        readonly property string primaryText: root.primary(sourceText,translatedText)
        readonly property bool showOriginal: current && root.displayMode===2 && sourceText.trim().length>0
            && translatedText.trim().length>0 && sourceText!==translatedText
        readonly property real fontFit: showOriginal ? root.bottomPairScale : 1
        // At the start of a scroll the promoted row may already use taller
        // bilingual lettering. Fit its actual transformed ink, not the old
        // row height, inside the viewport. Fade neighbors at the outer edge
        // without letting the viewport slice through their glyphs.
        readonly property real wheelCenter: viewport.height/2+wheelTravel*height
        readonly property real inkRadius: Math.min(viewport.height/2,(textHeight/2+3)*scale*wheelCompression+.5)
        readonly property real fittedCenter: Math.max(inkRadius,Math.min(viewport.height-inkRadius,wheelCenter))
        readonly property real edgeOpacity: rowHorizontal || current ? 1
            : Math.max(0,1-Math.abs(wheelCenter-fittedCenter)/Math.max(1,inkRadius*.5))
        width: rowHorizontal ? viewport.width*.5 : viewport.width
        height: root.rowHeight
        x: rowHorizontal ? viewport.width/2+wheelTravel*viewport.width*.375-width/2 : 0
        y: rowHorizontal ? 0 : fittedCenter-height/2
        opacity: (1-Math.min(1,Math.abs(wheelPhase))*(wheelPhase<0 ? .74 : .44))
            *Math.max(0,Math.min(1,2-Math.abs(wheelPhase)))*(root.hasContext ? .75 : 1)*edgeOpacity
        scale: 1-.14*Math.min(1,Math.abs(wheelPhase))-.08*Math.min(1,Math.max(0,-wheelPhase))
        transformOrigin: root.position === "right" ? Item.Right : root.position === "left" ? Item.Left : Item.Center
        objectName: (rowHorizontal ? "horizontalLyric" : "verticalLyric")+cueNumber
        // Orthographic cylinder projection: sin moves each line along the arc,
        // cos foreshortens its glyphs. All changes share the one scroll clock;
        // separate easing here would make the type wobble behind its position.
        transform: Scale {
            origin.x:line.width/2; origin.y:line.height/2
            xScale:line.rowHorizontal ? line.wheelCompression : 1
            yScale:line.rowHorizontal ? 1 : line.wheelCompression
        }
        readonly property real textHeight: primaryLine.implicitHeight+(showOriginal ? originalLine.implicitHeight+4 : 0)
        Text {
            id: primaryLine
            objectName: line.current ? (line.rowHorizontal ? "currentHorizontalLyric" : "currentVerticalLyric") : "neighborLyric"
            x: line.rowHorizontal ? (parent.width-width)/2 : 3
            y: (line.height-line.textHeight)/2
            width: line.rowHorizontal ? viewport.width*(.25+.25*line.frontness)-12 : parent.width-6
            text: line.primaryText; textFormat:Text.PlainText
            font.family:root.lyricFont(text)
            font.pixelSize:Math.max(1,Math.floor(root.lyricSize(text)*line.fontFit))
            font.weight:Font.Normal
            color:line.current ? "#FAFAFA" : "#E5E5E5"
            style:Text.Outline; styleColor:"#141418"
            horizontalAlignment:line.rowHorizontal || root.position === "top" ? Text.AlignHCenter
                : root.position === "right" ? Text.AlignRight : Text.AlignLeft
            wrapMode:Text.Wrap; maximumLineCount:line.current ? root.currentLineLimit : root.neighborLineLimit
            elide:Text.ElideRight
            // A small, smoothly upsampled text layer softens neighbors on both
            // the default software renderer and GPU, without shader effects.
            // Only the two visible neighbors allocate a layer; current stays sharp.
            layer.enabled:line.softened
            layer.smooth:true
            layer.sourceRect:Qt.rect(-3,-3,width+6,height+6)
            layer.textureSize:Qt.size(Math.max(1,Math.ceil((width+6)*line.softResolution)),
                                      Math.max(1,Math.ceil((height+6)*line.softResolution)))
        }
        Text {
            id: originalLine
            objectName:"lyricOriginal"+line.cueNumber
            x:primaryLine.x; y:primaryLine.y+primaryLine.implicitHeight+4; width:primaryLine.width
            visible:line.showOriginal
            text:line.sourceText; textFormat:Text.PlainText
            font.family:root.lyricFont(text); font.pixelSize:Math.max(1,Math.floor(root.secondarySize(text)*line.fontFit))
            font.italic:!root.hasHan(text)
            font.weight:Font.Normal; color:"#E5E5E5"; style:Text.Outline; styleColor:"#141418"
            horizontalAlignment:primaryLine.horizontalAlignment
            wrapMode:Text.Wrap; maximumLineCount:root.currentLineLimit; elide:Text.ElideRight
        }
    }

    Item {
        id: videoClip
        x:root.videoRect.x; y:root.videoRect.y; width:root.videoRect.width; height:root.videoRect.height; clip:true
        Item {
            id: canvas
            width:1920; height:1080; scale:root.hudScale; transformOrigin:Item.TopLeft
            x:(videoClip.width-width*scale)/2; y:(videoClip.height-height*scale)/2
            Canvas {
                objectName:"lyricsContrastVeil"
                x:root.contrastBounds.x; y:root.contrastBounds.y
                width:root.contrastBounds.width; height:root.contrastBounds.height
                visible:root.hasContent
                property string alignment:root.position
                onWidthChanged:requestPaint()
                onHeightChanged:requestPaint()
                onAlignmentChanged:requestPaint()
                onVisibleChanged:if (visible) requestPaint()
                // Paint only this local alpha veil, never the game/video image.
                // Feather both axes so daylight cannot reveal a rectangular edge.
                onPaint: {
                    if (width<=0 || height<=0) return
                    const ctx=getContext("2d")
                    ctx.reset()
                    const side=alignment === "left" || alignment === "right"
                    const gradient=ctx.createLinearGradient(0,0,side ? width : 0,side ? 0 : height)
                    gradient.addColorStop(0,alignment === "left" ? "rgba(0,0,0,0.24)" : "rgba(0,0,0,0)")
                    gradient.addColorStop(.35,side ? alignment === "left" ? "rgba(0,0,0,0.13)" : "rgba(0,0,0,0.05)" : "rgba(0,0,0,0.18)")
                    gradient.addColorStop(.65,side ? alignment === "left" ? "rgba(0,0,0,0.05)" : "rgba(0,0,0,0.13)" : "rgba(0,0,0,0.18)")
                    gradient.addColorStop(1,alignment === "right" ? "rgba(0,0,0,0.24)" : "rgba(0,0,0,0)")
                    ctx.fillStyle=gradient; ctx.fillRect(0,0,width,height)
                    ctx.globalCompositeOperation="destination-in"
                    const feather=ctx.createLinearGradient(0,0,side ? 0 : width,side ? height : 0)
                    const edge=Math.min(.2,24/(side ? height : width))
                    feather.addColorStop(0,"transparent"); feather.addColorStop(edge,"white")
                    feather.addColorStop(1-edge,"white"); feather.addColorStop(1,"transparent")
                    ctx.fillStyle=feather; ctx.fillRect(0,0,width,height)
                }
            }
            Item {
                id: viewport
                objectName:"lyricsViewport"
                x:root.lyricsRect.x; y:root.lyricsRect.y; width:root.lyricsRect.width; height:root.lyricsRect.height
                visible:root.hasLyrics; clip:true
                Item {
                    id: verticalFlow
                    objectName: "verticalLyricsFlow"
                    visible:!root.horizontal
                    width:viewport.width; height:viewport.height
                    Repeater { id: verticalRows; model:cueModel; LyricLine {} }
                }
                Item {
                    id: horizontalFlow
                    objectName: "horizontalLyricsFlow"
                    visible:root.horizontal
                    width:viewport.width; height:viewport.height
                    Repeater { model:cueModel; LyricLine { rowHorizontal:true } }
                }
            }
            Column {
                id: metaColumn
                objectName:"songMetadata"
                visible:root.metadataVisible
                x:root.position === "left" ? 1920*.015 : 1920*.765; y:root.metadataY; width:1920*.22; spacing:3
                Item {
                    id: songHeader
                    width:parent.width; height:Math.max(equalizer.height,songTitle.implicitHeight)
                    readonly property real contentWidth: equalizer.width+12+songTitle.width
                    Item {
                        id: equalizer
                        objectName:"songEqualizer"
                        width:21; height:root.mainFontPx*.5
                        x:root.position === "right" ? parent.width-songHeader.contentWidth : songTitle.width+12
                        y:Math.max(0,songTitle.baselineOffset-height*.9)
                        readonly property bool animating: visible && root.hasTrack && !root.reducedMotion
                        property int phase:0
                        readonly property var levels:[.25,.6,1,.7,.35,.8,.45,.95,.55,.3,.75,.5]
                        Timer {
                            objectName:"songEqualizerTimer"
                            interval:140; repeat:true; running:equalizer.animating
                            onTriggered:equalizer.phase=(equalizer.phase+1)%equalizer.levels.length
                        }
                        Repeater {
                            model:4
                            Rectangle {
                                required property int index
                                objectName:"songEqualizerBar"+index
                                x:index*6; y:equalizer.height-height; width:3
                                height:equalizer.height*equalizer.levels[(equalizer.phase+index*3)%equalizer.levels.length]
                                color:"#C4C4C8"; opacity:.7
                                border.width:.75; border.color:"#99141418"
                                Behavior on height {
                                    enabled:equalizer.animating
                                    NumberAnimation { duration:140; easing.type:Easing.InOutSine }
                                }
                            }
                        }
                    }
                    Text {
                        id: songTitle
                        objectName:"songTitle"
                        x:root.position === "left" ? 0 : equalizer.x+equalizer.width+12
                        width:Math.min(implicitWidth,parent.width-equalizer.width-12)
                        text:root.hasTrack ? String(root.music.title || "") : ""
                        textFormat:Text.PlainText
                        font.family:root.hasHan(text)
                            ? (chineseMedium.status === FontLoader.Ready ? chineseMedium.name : root.uiFont)
                            : (englishMedium.status === FontLoader.Ready ? "Roboto Condensed" : root.englishFont)
                        font.pixelSize:root.mainFontPx*.75; font.weight:Font.Medium
                        color:"#E5E5E5"; opacity:.82; style:Text.Outline; styleColor:"#141418"
                        horizontalAlignment:root.position === "left" ? Text.AlignLeft : Text.AlignRight
                        wrapMode:Text.Wrap; maximumLineCount:2; elide:Text.ElideRight
                    }
                }
                Text {
                    objectName:"songArtist"; width:parent.width; text:root.hasTrack ? String(root.music.artist || "") : ""
                    textFormat:Text.PlainText; font.family:root.lyricFont(text); font.pixelSize:root.mainFontPx*.5625; font.weight:Font.Normal
                    color:"#C4C4C8"; opacity:.65; style:Text.Outline; styleColor:"#141418"
                    horizontalAlignment:root.position === "left" ? Text.AlignLeft : Text.AlignRight
                    wrapMode:Text.Wrap; maximumLineCount:2; elide:Text.ElideRight
                }
                Item {
                    width:parent.width; height:12
                    Rectangle {
                        objectName:"songMetadataDivider"
                        x:root.position === "right" ? parent.width-width : 0
                        y:6; width:96; height:1; color:"#2EFFFFFF"
                    }
                }
            }
        }
    }
}
