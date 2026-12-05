import QtQuick
import QtTest
import Veyra

Item {
    width: 400; height: 240
    VBackdrop { id: backdrop; anchors.fill: parent; softwareRendering: true }
    TestCase {
        name: "SoftwareBackdrop"
        when: windowShown
        function cleanup() {
            Theme.paletteName = "classic"
            Theme.backdropLevel = 1
        }
        function test_opaque_background_data() {
            return [
                {tag:"classic-flat", palette:"classic", level:0, light:false},
                {tag:"classic-gradient", palette:"classic", level:1, light:false},
                {tag:"classic-strong", palette:"classic", level:2, light:false},
                {tag:"light-flat", palette:"light", level:0, light:true},
                {tag:"light-gradient", palette:"light", level:1, light:true},
                {tag:"light-strong", palette:"light", level:2, light:true}
            ]
        }
        function test_opaque_background(data) {
            Theme.paletteName = data.palette
            Theme.backdropLevel = data.level
            waitForRendering(backdrop)
            const shot = grabImage(backdrop)
            compare(shot.alpha(200, 120), 255)
            if (data.light) {
                verify(shot.red(200, 120) > 210 && shot.green(200, 120) > 210 && shot.blue(200, 120) > 210,
                       "Light backdrop must stay bright alabaster paper")
            } else {
                verify(shot.red(200, 120) < 80 && shot.green(200, 120) < 80 && shot.blue(200, 120) < 80,
                       "Dark backdrop must stay dark")
            }
        }
    }
}
