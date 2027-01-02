import QtQuick
import QtTest
import Veyra

// Sound of a captured browser window: the rows ask for nothing while the switch is
// off, and a delay that is not needed is told as a normal state.
Item {
    width: 520; height: 400
    BrowserSoundRows { id: rows; width: parent.width }

    TestCase {
        name: "BrowserSound"
        when: windowShown

        function cleanup() {
            veyra.setPreference("browserSoundDelay", false)
            veyra.setPreference("browserSoundOffsetMs", 0)
            veyra.browserSound = { state: "idle" }
        }
        function hint() { rows.refresh(); return findChild(rows, "browser-sound-state").hint }

        function test_off_by_default_and_silent() {
            const control = findChild(rows, "browser-sound-switch")
            verify(control !== null)
            compare(control.checked, false)
            compare(findChild(rows, "browser-sound-state").visible, false)
            const reads = veyra.browserSoundReads
            wait(700)
            compare(veyra.browserSoundReads, reads, "no polling while off")
            control.toggled(true)
            compare(veyra.preferences.browserSoundDelay, true)
            tryVerify(() => veyra.browserSoundReads > reads, 1500)
            verify(findChild(rows, "browser-sound-state").visible)
        }

        function test_states() {
            veyra.setPreference("browserSoundDelay", true)
            const before = hint()
            veyra.browserSound = { state: "measuring" }
            verify(hint() !== before)
            veyra.browserSound = { state: "ready", needed: false, delayMs: 0, soundMs: 0, pictureMs: 38 }
            const enough = hint()
            verify(enough.indexOf("38") >= 0 && enough.indexOf("不需要延后声音") >= 0, enough)
            veyra.browserSound = { state: "ready", needed: true, delayMs: 322, soundMs: 412, pictureMs: 413 }
            const late = hint()
            verify(late.indexOf("412") >= 0 && late.indexOf("413") >= 0, late)
        }

        function test_offset() {
            veyra.setPreference("browserSoundDelay", true)
            const slider = findChild(rows, "browser-sound-offset")
            verify(slider !== null && slider.from === -500 && slider.to === 500)
            slider.moved(-150)
            compare(veyra.preferences.browserSoundOffsetMs, -150)
            compare(slider.value, -150)
        }

        // While dragged the value is continuous: a long number would push the slider aside.
        function test_offset_dragged() {
            veyra.setPreference("browserSoundDelay", true)
            const slider = findChild(rows, "browser-sound-offset")
            tryVerify(() => slider.width > 100 && slider.mapToItem(rows, 0, 0).x > 200)
            const place = () => slider.mapToItem(rows, 0, 0).x + " " + slider.width
            const y = slider.height / 2, before = place(), at = ms => slider.trackWidth * (ms + 500) / 1000
            mousePress(slider, at(0), y)
            for (let ms = 0; ms > -500; ms -= 23.3) {
                mouseMove(slider, at(ms), y)
                const shown = slider.displayedValue
                let row = slider.parent
                while (row && row.value === undefined) row = row.parent
                verify(/^ *-?\d{1,3} ms$/.test(row.value), row.value)
                compare(Math.abs(parseInt(row.value) % 10), 0)
                verify(Math.abs(parseInt(row.value) - shown) <= 5)
                waitForRendering(rows, 50)
                compare(place(), before, "the slider stays where it is at " + row.value)
            }
            tryVerify(() => veyra.preferences.browserSoundOffsetMs < 0)
            compare(Math.abs(veyra.preferences.browserSoundOffsetMs % 10), 0)
            mouseRelease(slider, at(-490), y)
            compare(veyra.preferences.browserSoundOffsetMs, -490)
        }
    }
}
