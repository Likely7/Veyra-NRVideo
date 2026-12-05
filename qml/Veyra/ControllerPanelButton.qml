import QtQuick

VButton {
    id: button
    activeFocusOnTab: enabled && visible
    Accessible.role: Accessible.Button
    Accessible.name: text || tip
}
