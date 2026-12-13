import QtQuick
import QtTest
import Veyra

Item {
    id: root
    width: 960; height: 600

    ClassicIntro {
        id: classicIntro
        anchors.fill: parent
        visible: false
        skipText: "skip"
    }
    LightIntro {
        id: lightIntro
        anchors.fill: parent
        visible: false
        skipText: "skip"
    }
    SignalSpy { id: classicRevealSpy; target: classicIntro; signalName: "revealHome" }
    SignalSpy { id: classicDoneSpy; target: classicIntro; signalName: "finished" }
    SignalSpy { id: lightRevealSpy; target: lightIntro; signalName: "revealHome" }
    SignalSpy { id: lightDoneSpy; target: lightIntro; signalName: "finished" }

    TestCase {
        name: "UiRefreshPalettesAndIntros"
        when: windowShown
        function cleanup() {
            Theme.paletteName = "classic"
            Theme.accentName = "orange"
            Theme.backdropLevel = 1
            classicIntro.visible = false
            lightIntro.visible = false
        }
        function test_default_palette_is_classic() {
            compare(Theme.paletteName, "classic")
            compare(Theme.classic, true)
            compare(Theme.light, false)
            compare(Theme.dusk, false)
            compare(Theme.logoImage, "logo.png")
            compare(Theme.backdropImage, "backdrop.png")
        }
        function test_light_palette_tokens_and_contrast() {
            Theme.paletteName = "light"
            compare(Theme.light, true)
            compare(Theme.classic, false)
            compare(Theme.dusk, false)
            compare(Theme.logoImage, "logo-light.png")
            compare(Theme.backdropImage, "backdrop-light.png")
            verify(Theme.card.r > 0.95 && Theme.card.g > 0.95 && Theme.card.b > 0.95)
            verify(Theme.t1.r < 0.2 && Theme.t1.g < 0.2 && Theme.t1.b < 0.2)
            verify(Theme.accentInk.r > 0.95)
            // White accent becomes dark graphite ink in light palette (never white-on-white).
            Theme.accentName = "white"
            verify(Theme.accent.r < 0.2 && Theme.accent.g < 0.2 && Theme.accent.b < 0.25)
            verify(Theme.accentInk.r > 0.95)
        }
        function test_classic_intro_timing_and_skip() {
            classicRevealSpy.clear()
            classicDoneSpy.clear()
            compare(classicIntro.total, 1520)
            compare(classicIntro.followMusic, undefined)
            classicIntro.visible = true
            classicIntro.ms = 0
            classicIntro.dismissing = false
            classicIntro.opacity = 1
            classicIntro.start()
            verify(classicIntro.running)
            classicIntro.skip()
            tryCompare(classicRevealSpy, "count", 1, 500)
            tryCompare(classicDoneSpy, "count", 1, 500)
        }
        function test_light_intro_timing_and_skip() {
            lightRevealSpy.clear()
            lightDoneSpy.clear()
            compare(lightIntro.total, 1480)
            compare(lightIntro.followMusic, undefined)
            lightIntro.visible = true
            lightIntro.ms = 0
            lightIntro.dismissing = false
            lightIntro.opacity = 1
            lightIntro.start()
            verify(lightIntro.running)
            lightIntro.skip()
            tryCompare(lightRevealSpy, "count", 1, 500)
            tryCompare(lightDoneSpy, "count", 1, 500)
        }
    }
}
