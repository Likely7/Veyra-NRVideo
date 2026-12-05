import QtQuick
import QtQuick.Window
import QtTest

Item {
    Window {
        id: ownerWindow
        visible: true
        width: 800; height: 650
    Item {
    id: root
    width: 800; height: 650
    property var playlistComponent: null
    property var playlistWindow: null
    property int ownerEscapes: 0
    property int ambiguousEscapes: 0
    property int ownerToggles: 0
    property int ambiguousToggles: 0
    property string toggleShortcut: "Ctrl+P"
    property var savedSizes: []

    ListModel {
        id: playlist
        property bool busy: false
        property int sortMode: 0
        property int currentIndex: -1
        property int removed: 0
        property int played: 0
        property bool playing: false
        property bool autoAdvance: false
        signal error(string text)
        function indexOfPath(path) { return path === "selected.mp4" ? 0 : -1 }
        function remove(row) { ++removed }
        function play(row) { ++played }
    }
    // Same ownership as Main.qml: the main window handles Escape, except
    // while the independent playlist owns focus.
    Shortcut {
        sequence: "Escape"
        onActivated: ++root.ownerEscapes
        onActivatedAmbiguously: ++root.ambiguousEscapes
    }
    Shortcut {
        sequence: root.toggleShortcut
        autoRepeat: false
        enabled: root.toggleShortcut.length > 0
        onActivated: { ++root.ownerToggles; root.playlistWindow.toggle() }
        onActivatedAmbiguously: ++root.ambiguousToggles
    }
    TestCase {
        name: "PlaylistShortcutOwnership"
        when: windowShown
        function findObject(obj, name) {
            if (!obj) return null
            if (obj.objectName === name) return obj
            if (obj.data) {
                for (let i = 0; i < obj.data.length; ++i) {
                    const hit = findObject(obj.data[i], name)
                    if (hit) return hit
                }
            }
            if (obj.children) {
                for (let i = 0; i < obj.children.length; ++i) {
                    const hit = findObject(obj.children[i], name)
                    if (hit) return hit
                }
            }
            return null
        }
        function initTestCase() {
            // The production test runner resolves all QML from its staging tree.
            root.playlistComponent = Qt.createComponent("../qml/Veyra/PlaylistWindow.qml")
            compare(root.playlistComponent.status, Component.Ready, root.playlistComponent.errorString())
            root.playlistWindow = root.playlistComponent.createObject(root, {
                owner: ownerWindow,
                playlist: playlist, selectedPath: "selected.mp4",
                hasRecentFiles: false
            })
            verify(root.playlistWindow !== null)
            root.playlistWindow.pinnedToggled.connect(function(on) { root.playlistWindow.pinned = on })
            root.playlistWindow.sizeSaved.connect(function(w, h) {
                root.savedSizes.push({ w: w, h: h })
                root.playlistWindow.savedWidth = w
                root.playlistWindow.savedHeight = h
            })
        }
        function cleanupTestCase() {
            root.playlistWindow.destroy(); root.playlistWindow = null
            root.playlistComponent = null
            ownerWindow.hide()
        }
        function init() {
            verify(root.Window.window !== null)
            compare(root.playlistWindow.owner, ownerWindow)
            root.playlistWindow.hide()
            root.playlistWindow.pinned = false
            root.toggleShortcut = "Ctrl+P"
            root.playlistWindow.toggleShortcut = "Ctrl+P"
            root.playlistWindow.width = 500
            root.playlistWindow.height = 600
            root.playlistWindow.savedWidth = 500
            root.playlistWindow.savedHeight = 600
            root.savedSizes = []
            ownerWindow.requestActivate()
            tryCompare(ownerWindow, "active", true)
            tryVerify(function() { return testWindowKeys.focused(ownerWindow) })
            root.ownerEscapes = 0; root.ambiguousEscapes = 0
            root.ownerToggles = 0; root.ambiguousToggles = 0
            playlist.removed = 0; playlist.played = 0
        }
        function test_hidden_playlist_does_not_steal_keys() {
            verify(testWindowKeys.press(Qt.Key_Escape))
            tryCompare(root, "ownerEscapes", 1)
            compare(root.ambiguousEscapes, 0)
            verify(testWindowKeys.press(Qt.Key_Delete))
            verify(testWindowKeys.press(Qt.Key_Return))
            compare(playlist.removed, 0)
            compare(playlist.played, 0)
        }
        function test_visible_inactive_playlist_does_not_steal_keys() {
            root.playlistWindow.open()
            tryCompare(root.playlistWindow, "active", true)
            tryVerify(function() { return testWindowKeys.focused(root.playlistWindow) })
            ownerWindow.requestActivate()
            tryCompare(ownerWindow, "active", true)
            tryVerify(function() { return testWindowKeys.focused(ownerWindow) })
            verify(root.playlistWindow.visible)
            verify(testWindowKeys.press(Qt.Key_Escape))
            tryCompare(root, "ownerEscapes", 1)
            compare(root.ambiguousEscapes, 0)
            verify(root.playlistWindow.visible)
            verify(testWindowKeys.press(Qt.Key_Delete))
            verify(testWindowKeys.press(Qt.Key_Return))
            compare(playlist.removed, 0)
            compare(playlist.played, 0)
        }
        function test_active_playlist_keeps_its_keys() {
            root.playlistWindow.open()
            tryCompare(root.playlistWindow, "active", true)
            tryVerify(function() { return testWindowKeys.focused(root.playlistWindow) })
            verify(testWindowKeys.press(Qt.Key_Delete))
            verify(testWindowKeys.press(Qt.Key_Return))
            tryCompare(playlist, "removed", 1)
            tryCompare(playlist, "played", 1)
            verify(testWindowKeys.press(Qt.Key_Escape))
            tryCompare(root.playlistWindow, "visible", false)
            compare(root.ownerEscapes, 0)
            compare(root.ambiguousEscapes, 0)
        }
        function test_toggle_shortcut_closes_active_playlist_and_reopens() {
            compare(root.playlistWindow.toggleShortcut, "Ctrl+P")
            const toggleShortcut = findObject(root.playlistWindow, "playlist-toggle-shortcut")
            verify(toggleShortcut !== null)
            compare(toggleShortcut.autoRepeat, false)
            // Exercise real focused-window Shortcut dispatch for both owner and playlist
            // (literal Ctrl+P with ControlModifier is additionally covered in PlaylistWindowTests.cpp).
            root.toggleShortcut = "F6"
            root.playlistWindow.toggleShortcut = "F6"
            verify(testWindowKeys.press(Qt.Key_F6))
            tryCompare(root.playlistWindow, "visible", true)
            tryCompare(root.playlistWindow, "active", true)
            tryVerify(function() { return testWindowKeys.focused(root.playlistWindow) })
            compare(root.ownerToggles, 1)
            verify(testWindowKeys.press(Qt.Key_F6))
            tryCompare(root.playlistWindow, "visible", false)
            compare(root.ownerToggles, 1)
            compare(root.ambiguousToggles, 0)
            ownerWindow.requestActivate()
            tryCompare(ownerWindow, "active", true)
            tryVerify(function() { return testWindowKeys.focused(ownerWindow) })
            verify(testWindowKeys.press(Qt.Key_F6))
            tryCompare(root.playlistWindow, "visible", true)
            compare(root.ownerToggles, 2)
            compare(root.ambiguousToggles, 0)
        }
        function test_pinned_toggles_stays_on_top_while_remaining_visible() {
            root.playlistWindow.open()
            tryCompare(root.playlistWindow, "active", true)
            tryVerify(function() { return testWindowKeys.focused(root.playlistWindow) })
            compare(root.playlistWindow.pinned, false)
            compare(root.playlistWindow.flags & Qt.WindowStaysOnTopHint, 0)
            root.playlistWindow.pinnedToggled(true)
            compare(root.playlistWindow.pinned, true)
            verify((root.playlistWindow.flags & Qt.WindowStaysOnTopHint) !== 0)
            wait(50)
            verify(root.playlistWindow.visible)
            root.playlistWindow.pinnedToggled(false)
            compare(root.playlistWindow.pinned, false)
            compare(root.playlistWindow.flags & Qt.WindowStaysOnTopHint, 0)
            wait(50)
            verify(root.playlistWindow.visible)
            // Updating pinned while hidden must not pop the window open.
            root.playlistWindow.hide()
            tryCompare(root.playlistWindow, "visible", false)
            root.playlistWindow.pinned = true
            wait(50)
            compare(root.playlistWindow.visible, false)
        }
        function test_resize_flushes_immediately_on_hide_and_close() {
            root.playlistWindow.open()
            tryCompare(root.playlistWindow, "active", true)
            tryCompare(root.playlistWindow, "positioned", true)
            root.savedSizes = []
            root.playlistWindow.width = 640
            root.playlistWindow.height = 510
            compare(root.savedSizes.length, 0)
            root.playlistWindow.hide()
            compare(root.playlistWindow.visible, false)
            compare(root.savedSizes.length, 1)
            compare(root.savedSizes[0].w, 640)
            compare(root.savedSizes[0].h, 510)
            wait(450)
            compare(root.savedSizes.length, 1)
            root.playlistWindow.open()
            tryCompare(root.playlistWindow, "visible", true)
            compare(root.playlistWindow.width, 640)
            compare(root.playlistWindow.height, 510)
            root.savedSizes = []
            root.playlistWindow.width = 710
            root.playlistWindow.height = 530
            compare(root.savedSizes.length, 0)
            root.playlistWindow.close()
            tryCompare(root.playlistWindow, "visible", false)
            compare(root.savedSizes.length, 1)
            compare(root.savedSizes[0].w, 710)
            compare(root.savedSizes[0].h, 530)
            wait(450)
            compare(root.savedSizes.length, 1)
            const reopened = root.playlistComponent.createObject(root, {
                owner: ownerWindow,
                playlist: playlist,
                hasRecentFiles: false,
                savedWidth: root.savedSizes[0].w,
                savedHeight: root.savedSizes[0].h
            })
            verify(reopened !== null)
            compare(reopened.width, 710)
            compare(reopened.height, 530)
            reopened.destroy()
        }
    }
    }
    }
}
