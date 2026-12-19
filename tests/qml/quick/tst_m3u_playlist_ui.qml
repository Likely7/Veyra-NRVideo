import QtQuick
import QtQuick.Window
import QtTest
import Veyra

Item {
    Window {
        id: ownerWindow
        visible: true
        width: 820; height: 640

        Item {
            id: root
            width: 820; height: 640
            property var playlistComponent: null
            property var playlistWindow: null
            property int importFileCalls: 0
            property var importedUrls: []
            property var refreshedSources: []
            property var removedSources: []

            ListModel {
                id: playlist
                property bool busy: false
                property int sortMode: 0
                property int currentIndex: 0
                property bool autoAdvance: true
                property int repeatMode: 0
                property string status: ""
                property var groups: ["4K 超清", "体育"]
                property string activeGroup: ""
                property var m3uSources: [{ id: "url:abc", label: "iptv.m3u8", isRemote: true, count: 3 }]
                signal error(string text)
                function indexOfPath(path) {
                    for (let i = 0; i < count; ++i) if (get(i).entryPath === path) return i
                    return -1
                }
                function pathAt(i) { return (i >= 0 && i < count) ? get(i).entryPath : "" }
                function groupCount(g) {
                    if (!g || g.length === 0) return count
                    let n = 0
                    for (let i = 0; i < count; ++i) if (get(i).entryGroup === g) ++n
                    return n
                }
                function play(i) { currentIndex = i }
                function remove(i) { if (i >= 0 && i < count) removeRow(i) }
                function clear() { ListModel.clear() }
                function previous() { return false }
                function next() { return false }
                function sortBy(m) { sortMode = m }
                function move(a, b) {}
            }

            Item {
                id: dialogHost
                anchors.fill: parent
                property string dialog: ""
                property real motionScale: 1
                function close() { dialog = "" }
            }

            NetworkSourceDialog {
                id: networkDialog
                dialogHost: dialogHost
                instantTransition: true
            }

            TestCase {
                name: "M3uPlaylistUi"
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
                    playlist.append({
                        entryName: "CCTV-4K 超高清",
                        entryPath: "http://tv.example/cctv4k.m3u8",
                        entrySize: "",
                        entryModified: "",
                        entryNetwork: true,
                        entryCurrent: true,
                        entryState: "playing",
                        entryGroup: "4K 超清",
                        entrySubtitle: "4K 超清 · http://tv.example"
                    })
                    playlist.append({
                        entryName: "广东体育",
                        entryPath: "http://tv.example/sports.ts",
                        entrySize: "",
                        entryModified: "",
                        entryNetwork: true,
                        entryCurrent: false,
                        entryState: "",
                        entryGroup: "体育",
                        entrySubtitle: "体育 · http://tv.example"
                    })
                    playlist.append({
                        entryName: "CCTV-16 4K",
                        entryPath: "http://tv.example/cctv16.ts",
                        entrySize: "",
                        entryModified: "",
                        entryNetwork: true,
                        entryCurrent: false,
                        entryState: "",
                        entryGroup: "4K 超清",
                        entrySubtitle: "4K 超清 · http://tv.example"
                    })

                    root.playlistComponent = Qt.createComponent("../qml/Veyra/PlaylistWindow.qml")
                    compare(root.playlistComponent.status, Component.Ready, root.playlistComponent.errorString())
                    root.playlistWindow = root.playlistComponent.createObject(root, {
                        owner: ownerWindow,
                        playlist: playlist,
                        hasRecentFiles: false
                    })
                    verify(root.playlistWindow !== null)
                    root.playlistWindow.importM3uFile.connect(() => { ++root.importFileCalls })
                    root.playlistWindow.importM3uUrl.connect(u => { root.importedUrls = root.importedUrls.concat([u]) })
                    root.playlistWindow.refreshM3uSource.connect(id => { root.refreshedSources = root.refreshedSources.concat([id]) })
                    root.playlistWindow.removeM3uSource.connect(id => { root.removedSources = root.removedSources.concat([id]) })
                }

                function cleanupTestCase() {
                    if (root.playlistWindow) { root.playlistWindow.destroy(); root.playlistWindow = null }
                    root.playlistComponent = null
                    ownerWindow.hide()
                }

                function init() {
                    root.importFileCalls = 0
                    root.importedUrls = []
                    root.refreshedSources = []
                    root.removedSources = []
                    playlist.activeGroup = ""
                    root.playlistWindow.searchQuery = ""
                    root.playlistWindow.m3uUrlBarOpen = false
                    root.playlistWindow.m3uUrlDraft = ""
                    root.playlistWindow.m3uBusy = false
                    dialogHost.dialog = ""
                }

                function test_group_bar_and_search_filtering() {
                    root.playlistWindow.open()
                    tryCompare(root.playlistWindow, "visible", true)
                    const groupBar = findObject(root.playlistWindow, "playlist-group-bar")
                    verify(groupBar && groupBar.visible)
                    const listView = findObject(root.playlistWindow, "playlist-list")
                    verify(listView !== null)
                    tryVerify(() => listView.itemAtIndex(0) !== null && listView.itemAtIndex(1) !== null && listView.itemAtIndex(2) !== null)
                    const row0 = listView.itemAtIndex(0)
                    const row1 = listView.itemAtIndex(1)
                    const row2 = listView.itemAtIndex(2)
                    verify(row0 && row1 && row2)
                    verify(row0.visible && row1.visible && row2.visible)

                    // Filter by activeGroup = "体育"
                    playlist.activeGroup = "体育"
                    tryCompare(row0, "visible", false)
                    compare(row1.visible, true)
                    compare(row2.visible, false)

                    // Clear group filter and search by group text "4K"
                    playlist.activeGroup = ""
                    root.playlistWindow.searchQuery = "4k"
                    tryCompare(row0, "visible", true)
                    compare(row1.visible, false)
                    compare(row2.visible, true)
                    root.playlistWindow.hide()
                }

                function test_m3u_menu_and_url_bar_submit() {
                    root.playlistWindow.open()
                    tryCompare(root.playlistWindow, "active", true)
                    const m3uBtn = findObject(root.playlistWindow, "playlist-import-m3u")
                    const m3uMenu = findObject(root.playlistWindow, "playlist-m3u-menu")
                    verify(m3uBtn && m3uMenu)
                    compare(m3uMenu.items.length, 6) // file, url, sep, head, refresh, remove

                    // Trigger URL bar via menu signal
                    m3uMenu.picked(1, m3uMenu.items[1])
                    tryCompare(root.playlistWindow, "m3uUrlBarOpen", true)
                    // The menu focuses the editor on the next event loop turn. Send
                    // Escape only when the playlist will actually receive the key.
                    const urlInput = findObject(root.playlistWindow, "playlist-m3u-url-input")
                    verify(urlInput)
                    tryCompare(urlInput, "editorFocused", true)
                    verify(testWindowKeys.focused(root.playlistWindow))

                    // Escape closes the URL bar without hiding the playlist window
                    verify(testWindowKeys.press(Qt.Key_Escape))
                    tryCompare(root.playlistWindow, "m3uUrlBarOpen", false)
                    verify(root.playlistWindow.visible)

                    // Open URL bar, enter URL, submit via button
                    root.playlistWindow.m3uUrlBarOpen = true
                    root.playlistWindow.m3uUrlDraft = "  https://iptv.example.com/list.m3u8  "
                    const submitBtn = findObject(root.playlistWindow, "playlist-m3u-url-submit")
                    verify(submitBtn && submitBtn.enabled)
                    submitBtn.clicked()
                    compare(root.importedUrls.length, 1)
                    compare(root.importedUrls[0], "https://iptv.example.com/list.m3u8")
                    compare(root.playlistWindow.m3uUrlBarOpen, false)

                    // Trigger file import, refresh and remove via menu
                    m3uMenu.picked(0, m3uMenu.items[0])
                    compare(root.importFileCalls, 1)
                    m3uMenu.picked(4, m3uMenu.items[4])
                    compare(root.refreshedSources, ["url:abc"])
                    m3uMenu.picked(5, m3uMenu.items[5])
                    compare(root.removedSources, ["url:abc"])
                    root.playlistWindow.hide()
                }

                function test_network_dialog_m3u_button() {
                    const before = veyra.m3uFileDialogs
                    dialogHost.dialog = "network"
                    const btn = findChild(networkDialog, "network-import-m3u")
                    verify(btn !== null)
                    btn.clicked()
                    compare(dialogHost.dialog, "")
                    compare(veyra.m3uFileDialogs, before + 1)
                }
            }
        }
    }
}
