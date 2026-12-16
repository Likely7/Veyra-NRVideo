// SPDX-License-Identifier: GPL-3.0-only
// Passive song presentation. The worker selects cues on the playback audio clock.
pragma ComponentBehavior: Bound
import QtQuick
import "HudLanguage.js" as HudLanguage

Item {
    id: root
    property string locale: "zh-Hans"
    FontLoader {
        id: arabicFont
        source: "fonts/NotoSansArabic.ttf"
    }
    objectName: "radioLyricsOverlay"
    property rect videoRect: Qt.rect(0,0,width,height)
    property var music: null
    property string position: "right"
    property int displayMode: 0
    property int sizePreset: 1
    property real bottomInset: 0
    property rect topObstacle: Qt.rect(0,0,0,0)
    property bool reducedMotion: false
    // Existing display hosts pass this when loading the lyric overlay.
    property real pixelRatio: 1
    property var placement: null
    property rect dialogueObstacle: Qt.rect(0,0,0,0)
    readonly property real footWidth: placement?.width ?? 1920
    readonly property real footHeight: placement?.height ?? 1080
    readonly property real hudScale: Math.max(0,Math.min(videoRect.width/1920,videoRect.height/1080))*(placement?.scale ?? 1)
    readonly property real canvasLeft: videoRect.x+(placement ? placement.x*videoRect.width : (videoRect.width-1920*hudScale)/2)
    readonly property real canvasTop: videoRect.y+(placement ? placement.y*videoRect.height : (videoRect.height-1080*hudScale)/2)
    readonly property bool cinematic: music?.lyricsSource === "mission"
    readonly property bool horizontal: cinematic || position === "bottom"
    readonly property bool sideLyrics: !cinematic && (position === "right" || position === "left")
    readonly property real pastLyricScale: .60
    readonly property real nextLyricScale: .66
    readonly property real sidePanelWidth: 360
    readonly property real sidePanelX: placement ? 18 : position === "left" ? 1920*.015 : 1920*(1-.015)-sidePanelWidth
    readonly property bool hasTrack: !!music && music.visible !== false && String(music.audioId || "").length > 0
    readonly property int currentCueIndex: hasTrack ? Number(music.currentIndex === undefined ? -1 : music.currentIndex) : -1
    readonly property var lyricCues: hasTrack && music.cues ? music.cues : []
    readonly property var currentCue: lyricCues.find(c => Number(c.index) === currentCueIndex) || null
    readonly property string currentText: currentCue ? centerText : ""
    // In a break the window is [last sung, next, following?]. Moving the
    // next row to the center does not start its highlight or reading clock.
    readonly property bool interlude: !cinematic && currentCueIndex < 0 && lyricCues.length >= 2
    readonly property var centerCue: interlude ? lyricCues[1] : currentCue
    readonly property int centerIndex: centerCue ? Number(centerCue.index) : -1
    readonly property string centerText: centerCue ? primary(centerCue.original,centerCue.translation) : ""
    readonly property var edgeCue: currentCueIndex < 0 && sideLyrics && lyricCues.length === 1
        && primary(lyricCues[0].original,lyricCues[0].translation).trim() ? lyricCues[0] : null
    readonly property bool atOutro: !!edgeCue && Number(edgeCue.endSeconds) <= Number(music?.positionSeconds)
    readonly property real targetScrollIndex: edgeCue ? Number(edgeCue.index)+(atOutro ? .5 : -.5) : centerIndex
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
    function chineseCaption(text) { return HudLanguage.isChineseCaption(text, locale) }
    function lyricWeight(text) { return chineseCaption(text) ? Font.Medium : Font.Normal }
    function lyricFont(text) {
        if (chineseCaption(text)) return uiFont
        return HudLanguage.base(locale) === "zh" ? (hasHan(text) ? uiFont : englishFont) : HudLanguage.captionFamily(locale, arabicFont.name)
    }
    function lyricSize(text) { return hasHan(text) ? mainFontPx : englishFontPx }
    function secondarySize(text) { return hasHan(text) ? mainFontPx : englishSecondaryPx }
    readonly property real designBottom: hudScale > 0 ? Math.min(1080,(height-bottomInset-canvasTop)/hudScale) : 0
    readonly property rect lyricsRect: geometry()
    readonly property bool hasLyrics: hasTrack && (centerText.trim().length > 0 || !!edgeCue)
        && lyricsRect.width > 0 && lyricsRect.height >= 64
    readonly property real metadataGap: 10
    readonly property real metadataY: placement ? 12 : lyricsRect.y-metaColumn.height-metadataGap
    readonly property bool metadataVisible: hasTrack && sideLyrics
        && (placement || metadataY+metaColumn.height <= Math.min(1080*.748,designBottom))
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
    readonly property real displayedScrollIndex: reducedMotion ? targetScrollIndex : scrollIndex
    readonly property real sideCueEnd: {
        if (!currentCue) return 0
        const next = lyricCues.find(c => Number(c.index) === currentCueIndex+1)
        const start = Number(currentCue.startSeconds)
        const end = Number(currentCue.endSeconds)
        return next && Number(next.startSeconds) > start ? Math.min(end,Number(next.startSeconds)) : end
    }
    readonly property real sideCueSpan: currentCue ? sideCueEnd-Number(currentCue.startSeconds) : 0
    readonly property real sideCueRemainingMs: {
        if (!currentCue) return 0
        const start=Number(currentCue.startSeconds), at=Number(music?.positionSeconds)
        return Math.max(0,1000*(sideCueEnd-(Number.isFinite(at) ? Math.max(start,at) : start)))
    }
    readonly property int sideScrollDuration: {
        const span=sideCueSpan
        return span > 0 ? Math.round(Math.min(300,span*420)) : 300
    }
    FontMetrics {
        id: lyricMetrics
        font.family: root.lyricFont(root.centerText || "字")
        font.pixelSize: root.lyricSize(root.centerText || "字")
        font.weight: root.lyricWeight(root.centerText || "字")
    }
    FontMetrics {
        id: sourceMetrics
        readonly property string source: root.centerCue ? String(root.centerCue.original || "") : ""
        font.family: root.lyricFont(source)
        font.pixelSize: root.secondarySize(source)
        font.italic: !root.hasHan(source)
        font.weight: root.lyricWeight(source)
    }
    // The lower subtitle band must stay clear of the original dialogue.
    // Fit only the bilingual pair when the selected fonts exceed that band.
    readonly property real bottomPairScale: horizontal
        ? Math.max(0,Math.min(1,(lyricsRect.height-6)/(lyricMetrics.height+sourceMetrics.height+4))) : 1
    readonly property bool bilingualCue: displayMode===2 && !!centerCue
        && sourceMetrics.source.trim().length>0 && String(centerCue.translation || "").trim().length>0
        && sourceMetrics.source!==centerCue.translation
    // Measure the wrapped pair at its real display fonts before reserving any
    // space for the next lyric. This also works with ordinary cue timestamps.
    Text {
        id: sideMainMeasure
        visible:false; width:root.sidePanelWidth-6
        text:root.sideLyrics ? root.centerText : ""; textFormat:Text.PlainText; wrapMode:Text.Wrap
        font:lyricMetrics.font
    }
    Text {
        id: sideSourceMeasure
        visible:false; width:sideMainMeasure.width
        text:root.sideLyrics && root.bilingualCue ? sourceMetrics.source : ""
        textFormat:Text.PlainText; wrapMode:Text.Wrap; font:sourceMetrics.font
    }
    readonly property real sideTextRoom: Math.max(0,lyricsRect.height-10-(bilingualCue ? 4 : 0))
    readonly property bool sidePairFits: sideMainMeasure.implicitHeight
        +(bilingualCue ? sideSourceMeasure.implicitHeight : 0) <= sideTextRoom
    readonly property var sideLineLimits: {
        const main = Math.max(1,sideMainMeasure.lineCount)
        const sub = bilingualCue ? Math.max(1,sideSourceMeasure.lineCount) : 0
        const mainHeight = sideMainMeasure.implicitHeight
        const subHeight = sub ? sideSourceMeasure.implicitHeight : 0
        const room = sideTextRoom
        // Reserve room for both neighbors until the long line starts.
        if (interlude) return [Math.min(main,2),1]
        if (sidePairFits) return [main,Math.max(1,sub)]
        // Exceptional cues still have a bounded layout. In bilingual mode
        // reserve room for both languages, then give the main line priority.
        const mainStep = Math.max(1,mainHeight/main)
        const subStep = sub ? Math.max(1,subHeight/sub) : 0
        const reserve = sub ? Math.min(subHeight,Math.max(subStep,room/3)) : 0
        const a = Math.max(1,Math.min(main,Math.floor((room-reserve)/mainStep)))
        const b = sub ? Math.max(1,Math.min(sub,Math.floor((room-a*mainStep)/subStep))) : 1
        return [a,b]
    }
    readonly property Item sideCenterRow: {
        if (sideLyrics && centerIndex>=0) {
            for (let i=0;i<verticalRows.count;++i) {
                const row=verticalRows.itemAt(i)
                if (row && row.cueNumber===centerIndex) return row
            }
        }
        return null
    }
    readonly property real currentLyricHeight: {
        for (let i=0;i<verticalRows.count;++i) {
            const line=verticalRows.itemAt(i)
            if (line && line.centered) return Math.max(line.textHeight,lyricMetrics.height)
        }
        return lyricMetrics.height
    }
    readonly property real neighborExtent: {
        let height=lyricMetrics.height*nextLyricScale
        for (let i=0;i<verticalRows.count;++i) {
            const line=verticalRows.itemAt(i)
            if (line && Math.abs(line.relativeRow)===1)
                height=Math.max(height,line.textHeight*(line.beforeCenter ? pastLyricScale : nextLyricScale))
        }
        return height
    }
    property real rowHeight: sideLyrics ? 0 : horizontal ? lyricsRect.height
        : Math.min(currentLyricHeight/2+neighborExtent/2+16,
                   Math.max(0,(lyricsRect.height-neighborExtent-8)/2))
    Behavior on rowHeight {
        enabled: !root.sideLyrics && root.animateMoves && !root.reducedMotion
        NumberAnimation { duration:380; easing.type:Easing.InOutCubic }
    }
    Behavior on scrollIndex {
        enabled: root.animateMoves && !root.reducedMotion
        NumberAnimation {
            duration: root.sideLyrics ? root.sideScrollDuration : 380
            easing.type: root.sideLyrics ? Easing.OutCubic : Easing.InOutCubic
        }
    }
    enabled: false
    focus: false
    activeFocusOnTab: false

    function primary(original,translation) {
        const source=String(original || ""), zh=String(translation || "")
        return displayMode === 1 ? source : zh.trim() ? zh : source
    }
    function geometry() {
        if (cinematic) {
            return story.item ? story.item.bounds : Qt.rect(0, 0, 0, 0)
        }
        if (placement) return horizontal ? Qt.rect(0, 0, footWidth, footHeight)
            : Qt.rect(sidePanelX, 96, sidePanelWidth, footHeight-114)
        let r=position === "top" ? Qt.rect(1920*.34,1080*.06,1920*.32,1080*.16)
            : horizontal ? Qt.rect(1920*.22,1080*.872,1920*.56,1080*.078)
            : Qt.rect(sidePanelX,1080*.34,sidePanelWidth,1080*.28)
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
        if (r.height < (position === "top" ? 170 : 64)) r.height=0
        return r
    }
    function contrastGeometry() {
        if (!hasContent) return Qt.rect(0,0,0,0)
        let x=hasLyrics ? lyricsRect.x : metaColumn.x
        let top=hasLyrics ? lyricsRect.y : metadataY
        let right=hasLyrics ? lyricsRect.x+lyricsRect.width : metaColumn.x+metaColumn.width
        let bottom=hasLyrics ? lyricsRect.y+lyricsRect.height : metadataY+metaColumn.height
        if (hasLyrics && sideCenterRow) {
            const radius=sideCenterRow.textHeight/2+4
            const focus=lyricsRect.y+lyricsRect.height/2
            top=Math.max(top,focus-radius-20)
            bottom=Math.min(bottom,focus+radius+8+lyricMetrics.height*.76+14)
        }
        if (metadataVisible) {
            x=Math.min(x,metaColumn.x); top=Math.min(top,metadataY)
            right=Math.max(right,metaColumn.x+metaColumn.width)
            bottom=Math.max(bottom,metadataY+metaColumn.height)
        }
        const leftEdge=position === "left" ? 0 : Math.max(0,x-18)
        const stageWidth=placement ? footWidth : 1920
        const rightEdge=position === "right" ? stageWidth : Math.min(stageWidth,right+18)
        return Qt.rect(leftEdge,Math.max(0,top-18),rightEdge-leftEdge,
            Math.min(placement ? footHeight : 1080,bottom+18)-Math.max(0,top-18))
    }
    function findCue(number) {
        for (let i=0;i<cueModel.count;++i) if (cueModel.get(i).cueNumber === number) return i
        return -1
    }
    function syncCues() {
        const id=hasTrack ? String(music.audioId) : ""
        const rows=centerCue || edgeCue ? lyricCues : []
        const target=targetScrollIndex
        const replace=id!==loadedAudioId || !rows.length || !cueModel.count || target<loadedScrollIndex
            || target-loadedScrollIndex>1
        animateMoves=!replace && !reducedMotion
        if (replace) cueModel.clear()
        // Position rows by cue number, not by a rebuilt Column's accumulated
        // height. Pruning off-screen rows therefore cannot reset the scroll.
        for (let i=cueModel.count-1;i>=0;--i) {
            const n=cueModel.get(i).cueNumber
            if (!rows.some(c => Number(c.index)===n) && (currentCueIndex<0 || Math.abs(n-currentCueIndex)!==2))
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
    onEdgeCueChanged: Qt.callLater(syncCues)
    onPositionChanged: { animateMoves=false; Qt.callLater(function(){root.animateMoves=!root.reducedMotion}) }
    Component.onCompleted: Qt.callLater(syncCues)
    ListModel { id: cueModel; objectName:"lyricsCueModel" }

    // The preview elides after two lines. The scroll uses the original wrapped
    // text, so even the characters replaced by the ellipsis pass through.
    component ReadingBand: Item {
        id: band
        property alias text: head.text
        property alias font: head.font
        property alias textColor: head.color
        property real progress: 0
        height: head.implicitHeight+6
        GameSubCaption.CaptionText {
            id: head
            objectName:"lyricContinuationPreview"
            x:3; y:3; width:band.width-6
            visible:band.progress===0
            textFormat:Text.PlainText; wrapMode:Text.Wrap
            horizontalAlignment: root.position==="right" ? Text.AlignRight : Text.AlignLeft
            maximumLineCount:2; elide:Text.ElideRight
        }
        Item {
            // Start at the line box, not in the padding above it, so the
            // previous line's descenders don't peek out at the final stop.
            y:3; width:band.width; height:band.height-6
            visible:band.progress>0
            clip:true
            GameSubCaption.CaptionText {
                objectName:"lyricContinuationText"
                x:head.x; width:head.width
                y:-Math.max(0,implicitHeight-head.implicitHeight)*band.progress
                text:head.text; font:head.font; color:head.color
                textFormat:head.textFormat; wrapMode:head.wrapMode
                horizontalAlignment:head.horizontalAlignment
            }
        }
    }

    component LyricLine: Item {
        id: line
        required property int cueNumber
        required property string sourceText
        required property string translatedText
        property bool rowHorizontal: false
        readonly property bool current: root.currentCueIndex===cueNumber
        readonly property bool inSideColumn: !rowHorizontal && root.sideLyrics
        readonly property bool centered: root.centerIndex===cueNumber
        // Empty source rows have no visual slot. Still let a departing row
        // outside the new three-line window finish its movement.
        readonly property int relativeRow: {
            const delta=cueNumber-root.centerIndex
            if (Math.abs(delta)<=1 || !root.lyricCues.some(c => Number(c.index)===cueNumber)) return delta
            return Math.sign(delta)
        }
        readonly property bool beforeCenter: root.edgeCue ? root.atOutro : relativeRow<0
        readonly property real wheelPhase: root.edgeCue
            ? root.targetScrollIndex-root.displayedScrollIndex+(beforeCenter ? -.65 : .65)
            : root.centerIndex-root.displayedScrollIndex+relativeRow
        readonly property real wheelAngle: Math.max(-76,Math.min(76,wheelPhase*38))*Math.PI/180
        readonly property real wheelTravel: Math.sin(wheelAngle)/Math.sin(38*Math.PI/180)
        // Keep the arc travel and uniform size changes, without squeezing Chinese glyphs.
        readonly property real wheelCompression: inSideColumn || root.reducedMotion
            || root.chineseCaption(primaryText) || (showOriginal && root.chineseCaption(sourceText))
            ? 1 : Math.cos(wheelAngle)
        readonly property real frontness: Math.max(0,1-Math.abs(wheelPhase))
        readonly property real wheelScale: 1-(1-root.nextLyricScale)*(1-frontness)
            -(root.nextLyricScale-root.pastLyricScale)*Math.min(1,Math.max(0,-wheelPhase))
        readonly property string primaryText: root.primary(sourceText,translatedText)
        readonly property bool showOriginal: (centered || inSideColumn) && root.displayMode===2 && sourceText.trim().length>0
            && translatedText.trim().length>0 && sourceText!==translatedText
        readonly property real fontFit: showOriginal ? root.bottomPairScale : 1
        readonly property bool readingContinuation: !!reading.item && reading.item.availableMs>=2400
        // At the start of a scroll the promoted row may already use taller
        // bilingual lettering. Fit its actual transformed ink, not the old
        // row height, inside the viewport. Fade neighbors at the outer edge
        // without letting the viewport slice through their glyphs.
        readonly property real wheelCenter: viewport.height/2+wheelTravel*height
        readonly property real inkRadius: Math.min(viewport.height/2,(textHeight/2+3)*scale*wheelCompression+.5)
        readonly property real fittedCenter: Math.max(inkRadius,Math.min(viewport.height-inkRadius,wheelCenter))
        readonly property real edgeOpacity: rowHorizontal || centered ? 1
            : Math.max(0,1-Math.abs(wheelCenter-fittedCenter)/Math.max(1,inkRadius*.5))
        readonly property real sideFitScale: Math.min(wheelScale,Math.max(0,viewport.height-2)/(textHeight+8))
        readonly property real sideRadius: (textHeight/2+4)*sideFitScale
        readonly property real sideFocus: viewport.height/2
        readonly property real incomingSideCenter: Math.min(viewport.height-sideRadius,
            sideFocus+56*Math.max(0,Math.min(1,wheelPhase)))
        readonly property real sideCenter: {
            if (!inSideColumn) return 0
            if (centered) return incomingSideCenter
            const active=root.sideCenterRow
            // The radii already include the scaled text and outline. Measure
            // from those edges so smaller neighbors can sit closer.
            if (active) return active.incomingSideCenter+(beforeCenter ? -1 : 1)*(active.sideRadius+8+sideRadius)
            return sideFocus+(beforeCenter ? -56*Math.min(1,Math.abs(wheelPhase)) : 28)
        }
        readonly property real sideVisibleOpacity: {
            if (centered) return current ? .45+.55*frontness : .45
            // Fade a complete row into the edge rather than cutting glyphs.
            const edge = beforeCenter ? sideCenter-sideRadius : viewport.height-sideCenter-sideRadius
            const mask = Math.max(0,Math.min(1,edge/14))
            if (root.edgeCue) return mask*(beforeCenter ? .25 : .45)
            // In reading mode the visible bands have a fixed height. The edge
            // mask above already checks whether the neighbor fits beside them.
            const readingActive=root.sideCenterRow?.readingContinuation
            if (!root.sidePairFits && !readingActive && !root.interlude) return 0
            if (relativeRow===-1) {
                const outgoing=frontness*(.25+.75*Math.max(0,1+2*wheelPhase))
                return mask*Math.max(readingActive ? 0 : .26,outgoing)
            }
            if (relativeRow===1)
                return mask*.45*Math.max(0,Math.min(1,2-wheelPhase))
            return 0
        }
        width: rowHorizontal ? viewport.width*.5 : viewport.width
        height: inSideColumn ? textHeight : root.rowHeight
        x: rowHorizontal ? viewport.width/2+wheelTravel*viewport.width*.375-width/2 : 0
        y: rowHorizontal ? 0 : (inSideColumn ? sideCenter : fittedCenter)-height/2
        opacity: inSideColumn ? sideVisibleOpacity : centered && root.interlude ? .56
            : (1-Math.min(1,Math.abs(wheelPhase))*(wheelPhase<0 ? .74 : .44))
                *Math.max(0,Math.min(1,2-Math.abs(wheelPhase)))*edgeOpacity
        scale: inSideColumn ? sideFitScale : wheelScale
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
        readonly property real textHeight: readingContinuation ? reading.height
            : primaryLine.implicitHeight+(showOriginal ? originalLine.implicitHeight+4 : 0)
        GameSubCaption.CaptionText {
            id: primaryLine
            objectName: line.current ? (line.rowHorizontal ? "currentHorizontalLyric" : "currentVerticalLyric") : "neighborLyric"
            x: line.rowHorizontal ? (parent.width-width)/2 : 3
            y: (line.height-line.textHeight)/2
            width: line.rowHorizontal ? viewport.width*(.25+.25*line.frontness)-12 : parent.width-6
            visible:!line.readingContinuation
            text: line.primaryText; textFormat:Text.PlainText
            font.family:root.lyricFont(text)
            font.pixelSize:Math.max(1,Math.floor(root.lyricSize(text)*line.fontFit))
            font.weight:root.lyricWeight(text)
            color:line.current || root.chineseCaption(text) ? "#FAFAFA" : "#E5E5E5"
            strongOutline:line.current
            horizontalAlignment:line.rowHorizontal || root.position === "top" ? Text.AlignHCenter
                : root.position === "right" ? Text.AlignRight : Text.AlignLeft
            wrapMode:Text.Wrap
            maximumLineCount:line.inSideColumn && line.centered ? root.sideLineLimits[0] : 1
            elide:Text.ElideRight
        }
        GameSubCaption.CaptionText {
            id: originalLine
            objectName:"lyricOriginal"+line.cueNumber
            x:primaryLine.x; y:primaryLine.y+primaryLine.implicitHeight+4; width:primaryLine.width
            visible:line.showOriginal && !line.readingContinuation
            text:line.sourceText; textFormat:Text.PlainText
            font.family:root.lyricFont(text); font.pixelSize:Math.max(1,Math.floor(root.secondarySize(text)*line.fontFit))
            font.italic:!root.hasHan(text)
            font.weight:root.lyricWeight(text); color:root.chineseCaption(text) ? "#FAFAFA" : "#E5E5E5"; strongOutline:line.current
            horizontalAlignment:primaryLine.horizontalAlignment
            wrapMode:Text.Wrap
            maximumLineCount:line.inSideColumn && line.centered ? root.sideLineLimits[1] : 1
            elide:Text.ElideRight
        }
        Loader {
            id: reading
            active:line.inSideColumn && line.current && !root.reducedMotion && root.sideCueSpan>=2.4
                && (sideMainMeasure.lineCount>2 || (line.showOriginal && sideSourceMeasure.lineCount>2))
            visible:line.readingContinuation
            width:line.width
            sourceComponent:Item {
                id: continuation
                objectName:"lyricContinuation"
                implicitHeight:mainBand.height+(line.showOriginal ? sourceBand.height : 0)
                // Capture the time budget once per cue. A fresh recognition
                // snapshot of the same cue must not restart the reading motion.
                property real availableMs:0
                property real progress:0
                readonly property int extraLines: Math.max(0,sideMainMeasure.lineCount-4,
                    line.showOriginal ? sideSourceMeasure.lineCount-4 : 0)
                Component.onCompleted: availableMs=root.sideCueRemainingMs
                SequentialAnimation {
                    running:continuation.availableMs>=2400
                    PauseAnimation {
                        duration:Math.round(continuation.availableMs*(continuation.extraLines>0 ? .28 : .42))
                    }
                    NumberAnimation {
                        target:continuation; property:"progress"; from:0; to:1
                        duration:Math.round(Math.min(continuation.availableMs*.52,420+continuation.extraLines*420))
                        easing.type:continuation.extraLines>0 ? Easing.Linear : Easing.InOutCubic
                    }
                }
                ReadingBand {
                    id:mainBand
                    width:continuation.width
                    text:primaryLine.text; font:primaryLine.font; textColor:primaryLine.color
                    progress:continuation.progress
                }
                ReadingBand {
                    id:sourceBand
                    y:mainBand.height; width:continuation.width
                    visible:line.showOriginal
                    text:originalLine.text; font:originalLine.font; textColor:originalLine.color
                    progress:continuation.progress
                }
            }
        }
    }

    Item {
        id: videoClip
        x:root.videoRect.x; y:root.videoRect.y; width:root.videoRect.width; height:root.videoRect.height; clip:true
        Item {
            id: canvas
            width:1920; height:1080; scale:root.hudScale; transformOrigin:Item.TopLeft
            x:root.canvasLeft-root.videoRect.x; y:root.canvasTop-root.videoRect.y
            Canvas {
                objectName:"lyricsContrastVeil"
                x:root.contrastBounds.x; y:root.contrastBounds.y
                width:root.contrastBounds.width; height:root.contrastBounds.height
                visible:root.hasContent && !root.cinematic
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
                    visible:root.horizontal && !root.cinematic
                    width:viewport.width; height:viewport.height
                    Repeater { model:cueModel; LyricLine { rowHorizontal:true } }
                }
                Loader {
                    id: story
                    active: root.cinematic
                    source: active ? "MissionLyric.qml" : ""
                    onLoaded: {
                        item.song = Qt.binding(() => root.music)
                        item.mode = Qt.binding(() => root.displayMode)
                        item.bottomLimit = Qt.binding(() => root.designBottom)
                        item.obstacles = Qt.binding(() => [root.topObstacle, root.dialogueObstacle].map(
                            r => Qt.rect((r.x - root.canvasLeft) / root.hudScale, (r.y - root.canvasTop) / root.hudScale,
                                         r.width / root.hudScale, r.height / root.hudScale)))
                        item.reducedMotion = Qt.binding(() => root.reducedMotion)
                        item.fallbackFont = Qt.binding(() => root.lyricFont(root.currentText))
                    }
                }
            }
            Column {
                id: metaColumn
                objectName:"songMetadata"
                visible:root.metadataVisible
                x:root.sidePanelX; y:root.metadataY; width:root.sidePanelWidth; spacing:3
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
                            interval:180; repeat:true; running:equalizer.animating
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
                        font.family:root.chineseCaption(text) ? root.uiFont : root.hasHan(text)
                            ? (chineseMedium.status === FontLoader.Ready ? chineseMedium.name : root.uiFont)
                            : (englishMedium.status === FontLoader.Ready ? "Roboto Condensed" : root.englishFont)
                        font.pixelSize:root.mainFontPx*.75; font.weight:Font.Medium
                        color:root.chineseCaption(text) ? "#FAFAFA" : "#E5E5E5"; opacity:.82; style:Text.Outline; styleColor:"#141418"
                        horizontalAlignment:root.position === "left" ? Text.AlignLeft : Text.AlignRight
                        wrapMode:Text.Wrap; maximumLineCount:2; elide:Text.ElideRight
                    }
                }
                Text {
                    objectName:"songArtist"; width:parent.width; text:root.hasTrack ? String(root.music.artist || "") : ""
                    textFormat:Text.PlainText; font.family:root.lyricFont(text); font.pixelSize:root.mainFontPx*.5625; font.weight:root.lyricWeight(text)
                    color:root.chineseCaption(text) ? "#FAFAFA" : "#C4C4C8"; opacity:.65; style:Text.Outline; styleColor:"#141418"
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
