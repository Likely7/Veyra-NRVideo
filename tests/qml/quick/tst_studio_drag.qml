import QtQuick
import QtTest
import Veyra

// NR tuning studio drags (2026-12-01 field report): the depth EQ faders scrolled
// the page instead of moving, and the neural sliders let go after one live
// update. Both controls sit in a vertical Flickable, and every live preview
// replaces the values they display.
Item {
    id: root
    width: 780; height: 420

    property var eqValues: ({shallow: 1.0, mid: 1.0})
    property var eqLive: []
    property var eqCommits: []
    function storeBand(key, value) {
        const next = Object.assign({}, eqValues)
        next[key] = value
        eqValues = next
    }
    Flickable {
        id: eqPage
        width: 380; height: 300
        contentWidth: width; contentHeight: 900
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        NrDepthEq {
            id: eq
            x: 10; y: 10; width: 360; height: 228
            bands: [{key: "shallow", title: "S", sub: "", ids: [1]}, {key: "mid", title: "M", sub: "", ids: [2]}]
            values: root.eqValues
            // Like the studio: each live preview writes the value back.
            onBandLiveChanged: (key, value) => { root.eqLive = root.eqLive.concat([value]); root.storeBand(key, value) }
            onBandCommitted: (key, value) => { root.eqCommits = root.eqCommits.concat([{key: key, value: value}]); root.storeBand(key, value) }
        }
    }

    property var amounts: ({a: 1.0, b: 1.0})
    property int liveMoves: 0
    Flickable {
        id: rowPage
        x: 400; width: 380; height: 300
        contentWidth: width; contentHeight: 900
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            x: 20; y: 40; spacing: 24
            Repeater {
                model: [{key: "a", min: 0.5, max: 1.5}, {key: "b", min: 0.5, max: 1.5}]
                delegate: VSlider {
                    required property var modelData
                    objectName: "row-" + modelData.key
                    width: 220
                    from: modelData.min; to: modelData.max
                    value: root.amounts[modelData.key]
                    liveInterval: 30
                    onMoved: v => {
                        root.liveMoves++
                        const next = Object.assign({}, root.amounts)
                        next[modelData.key] = v
                        root.amounts = next
                    }
                }
            }
        }
    }

    TestCase {
        name: "StudioDrag"
        when: windowShown
        function init() {
            root.eqValues = {shallow: 1.0, mid: 1.0}
            root.eqLive = []; root.eqCommits = []
            root.amounts = {a: 1.0, b: 1.0}
            root.liveMoves = 0
            eqPage.contentY = 0; rowPage.contentY = 0
            wait(20)
        }
        function test_depth_eq_vertical_drag_moves_fader_not_page() {
            const fader = findChild(eq, "nr-depth-eq-fader-shallow")
            verify(fader !== null)
            const x = fader.width / 2
            const topY = fader.height * 0.14, botY = fader.height * 0.86
            const startY = fader.height * 0.5
            mousePress(fader, x, startY)
            // 80 px up in small steps, slow enough for several live previews.
            for (let i = 1; i <= 16; ++i) { mouseMove(fader, x + (i % 2), startY - i * 5); wait(25) }
            const endY = startY - 80
            mouseRelease(fader, x + 0, endY)
            compare(eqPage.contentY, 0, "the page must not scroll under a fader drag")
            verify(root.eqLive.length >= 2, "live previews while dragging: " + root.eqLive.length)
            compare(root.eqCommits.length, 1)
            compare(root.eqCommits[0].key, "shallow")
            const expected = Math.round((0.5 + Math.max(0, Math.min(1, (botY - endY) / (botY - topY)))) * 100) / 100
            fuzzyCompare(root.eqCommits[0].value, expected, 0.011)
            fuzzyCompare(root.eqValues.shallow, expected, 0.011)
            compare(root.eqValues.mid, 1.0)
        }
        function test_depth_eq_value_refresh_keeps_layout() {
            // A refreshed value moves the fader without a pending draft.
            root.eqValues = {shallow: 1.25, mid: 0.75}
            wait(20)
            const fader = findChild(eq, "nr-depth-eq-fader-mid")
            verify(fader !== null)
            fuzzyCompare(eq.bandVal({key: "mid"}), 0.75, 1e-6)
            fuzzyCompare(eq.bandVal({key: "shallow"}), 1.25, 1e-6)
            compare(findChild(eq, "nr-depth-eq-fader-mid"), fader, "a value refresh must not rebuild the faders")
        }
        function test_slider_drag_survives_live_refresh_and_vertical_drift() {
            const slider = findChild(rowPage, "row-a")
            verify(slider !== null)
            const y = slider.height / 2
            const startX = slider.trackWidth * 0.5
            mousePress(slider, startX, y)
            // 100 px right with a 2 px/step downward drift, the way a hand moves.
            for (let i = 1; i <= 10; ++i) { mouseMove(slider, startX + i * 10, y + i * 2); wait(35) }
            const endX = startX + 100
            mouseRelease(slider, endX, y + 20)
            compare(rowPage.contentY, 0, "the page must not take over a slider drag")
            verify(root.liveMoves >= 3, "live moves while dragging: " + root.liveMoves)
            const expected = 0.5 + Math.max(0, Math.min(1, endX / slider.trackWidth))
            fuzzyCompare(root.amounts.a, expected, 0.02)
            compare(root.amounts.b, 1.0)
        }
        function test_vertical_drag_off_controls_still_scrolls_page() {
            // Empty page area: an ordinary drag still scrolls.
            mouseDrag(rowPage, 300, 260, 0, -120, Qt.LeftButton, Qt.NoModifier, 10)
            verify(rowPage.contentY > 0, "contentY=" + rowPage.contentY)
        }
    }
}
