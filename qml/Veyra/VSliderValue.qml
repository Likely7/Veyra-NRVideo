// The number beside a slider. A click turns it into a text field in place
// (field request 2026-10-05: "All sliders for adjusting parameters must be able to click on the numbers to enter directly"):
// Enter or leaving the field applies the typed value through the slider, so the
// range clamp, inputScale and the owner's onMoved are the slider's own; Esc cancels.
import QtQuick

Item {
    id: valueText
    // The VSlider this number belongs to; without one the text is plain.
    property Item slider: null
    property string text: ""
    property color color: Theme.t1
    property int pixelSize: Theme.fsSmall
    property int horizontalAlignment: Text.AlignRight
    readonly property bool editable: slider !== null && slider.editable !== false && slider.enabledControl !== false
    readonly property bool editing: editor.visible
    implicitWidth: label.implicitWidth
    implicitHeight: Math.max(label.implicitHeight, 20)

    function focusInput() {
        if (!editor.visible) return
        input.forceActiveFocus()
        input.selectAll()
    }
    function openEditor() {
        if (!editable) return
        input.text = Number((slider.value * slider.inputScale).toFixed(slider.inputDecimals)).toString()
        editor.visible = true
        if (valueText.Window.window) valueText.Window.window.requestActivate()
        focusInput()
    }
    // Owned Qt.Tool windows (e.g. FullscreenBar) activate asynchronously on Windows;
    // re-focus once activation completes so main & numpad typing always lands in the box (#471).
    Connections {
        target: valueText.Window.window
        enabled: editor.visible
        function onActiveChanged() {
            if (valueText.Window.window && valueText.Window.window.active && editor.visible)
                valueText.focusInput()
        }
    }
    function closeEditor(apply) {
        if (!editor.visible) return
        const heldFocus = input.activeFocus
        editor.visible = false
        // Hiding a TextInput does not clear its focus. The window's shortcut
        // filter still treats that hidden item as typing after Enter/Escape.
        // A focus-loss commit must not steal focus from the next input.
        input.focus = false
        if (heldFocus && valueText.Window.window)
            valueText.Window.window.contentItem.forceActiveFocus()
        if (apply) {
            const raw = input.text.trim().replace(",", ".")
            const typed = Number(raw)
            if (raw.length > 0 && isFinite(typed)) {
                const lo = Math.min(slider.from, slider.to), hi = Math.max(slider.from, slider.to)
                slider.commitValue(Math.max(lo, Math.min(hi, typed / slider.inputScale)))
            }
        }
    }

    Text {
        id: label
        objectName: "vslider-value"
        anchors.fill: parent
        visible: !editor.visible
        text: valueText.text
        color: valueText.color
        font.family: Theme.fontMono
        font.pixelSize: valueText.pixelSize
        horizontalAlignment: valueText.horizontalAlignment
        verticalAlignment: Text.AlignVCenter
        font.underline: valueText.editable && hover.hovered
    }
    HoverHandler { id: hover; enabled: valueText.editable; cursorShape: Qt.IBeamCursor }
    TapHandler {
        enabled: valueText.editable
        gesturePolicy: TapHandler.WithinBounds
        onTapped: valueText.openEditor()
    }
    Rectangle {
        id: editor
        objectName: "vslider-value-editor"
        visible: false
        z: 10
        // At least wide enough for "-250.00"; grows to the left over the slider.
        width: Math.max(valueText.width, 58)
        height: 24
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        radius: 6
        color: Theme.dialog
        border.width: 1
        border.color: Theme.accent
        TextInput {
            id: input
            objectName: "vslider-value-input"
            anchors.fill: parent
            anchors.leftMargin: 6; anchors.rightMargin: 6
            verticalAlignment: TextInput.AlignVCenter
            horizontalAlignment: TextInput.AlignRight
            color: Theme.t1
            font.family: Theme.fontMono
            font.pixelSize: Theme.fsSmall
            selectByMouse: true
            clip: true
            inputMethodHints: Qt.ImhFormattedNumbersOnly
            Keys.onReturnPressed: valueText.closeEditor(true)
            Keys.onEnterPressed: valueText.closeEditor(true)
            Keys.onEscapePressed: valueText.closeEditor(false)
            // Typing must not reach the window's seek / volume shortcuts.
            Keys.onShortcutOverride: event => event.accepted = true
            onActiveFocusChanged: if (!activeFocus && editor.visible && (!valueText.Window.window || valueText.Window.window.active)) valueText.closeEditor(true)
        }
    }
    Loader {
        active: valueText.editing
        sourceComponent: TapHandler {
            parent: valueText.Window.window ? valueText.Window.window.contentItem : valueText
            enabled: valueText.editing
            gesturePolicy: TapHandler.DragThreshold
            onPressedChanged: if (pressed) {
                const p = editor.mapFromItem(parent, point.position.x, point.position.y)
                if (!editor.contains(p)) valueText.closeEditor(true)
            }
        }
    }
}
