// SPDX-License-Identifier: GPL-3.0-only
import QtQuick

QtObject {
    property bool xbox: false
    readonly property var names: [
        xbox ? "A" : "×", xbox ? "B" : "○", xbox ? "X" : "□", xbox ? "Y" : "△",
        qsTr("D-pad left"), qsTr("D-pad right"), qsTr("D-pad up"), qsTr("D-pad down"),
        xbox ? "LB" : "L1", xbox ? "RB" : "R1", xbox ? "LS" : "L3", xbox ? "RS" : "R3",
        xbox ? "Menu" : qsTr("Options button"), xbox ? "View" : qsTr("Create button"),
        qsTr("Touchpad click"), xbox ? "Xbox" : "PS", xbox ? "LT" : "L2", xbox ? "RT" : "R2",
        qsTr("Left stick up"), qsTr("Left stick down"), qsTr("Left stick left"), qsTr("Left stick right"),
        qsTr("Right stick up"), qsTr("Right stick down"), qsTr("Right stick left"), qsTr("Right stick right"),
        qsTr("Walk slowly"), qsTr("Menu stick"), qsTr("Swipe up"), qsTr("Swipe down"),
        qsTr("Swipe left"), qsTr("Swipe right"), xbox ? "LS + RS" : "L3 + R3",
        qsTr("Half throttle / brake"), qsTr("Push both sticks inward")
    ]

    function groups(driving) {
        return [
            { title: qsTr("Movement"), actions: driving ? [18, 19, 26, 10] : [18, 19, 20, 21, 26, 10] },
            { title: qsTr("Camera"), actions: [22, 23, 24, 25] },
            { title: qsTr("Combat"), actions: driving ? [8, 9, 11, 32, 34] : [17, 16, 8, 9, 11, 32, 34] },
            { title: qsTr("Interaction"), actions: [0, 1, 2, 3] },
            { title: qsTr("Menus"), actions: xbox ? [4, 5, 6, 7, 12, 13, 15, 27] : [4, 5, 6, 7, 12, 13, 14, 15, 27, 28, 29, 30, 31] },
            { title: qsTr("Driving"), actions: driving ? [17, 16, 20, 21, 33] : [] }
        ]
    }

    function binding(input, driving, action, slot = 0) {
        const keys = slot === 0 ? (driving ? input?.drivingBindings : input?.bindings)
            : (driving ? input?.drivingAlternateBindings : input?.alternateBindings)
        return keys?.[action] ?? "—"
    }

    function actionNote(input, driving, action) {
        return (driving ? input?.drivingActionNotes : input?.actionNotes)?.[action] ?? ""
    }

    function pressed(live, action) {
        if (!live) return false
        if (action === 32) return pressed(live, 10) && pressed(live, 11)
        if (action === 34) return live.leftX >= .99 && live.rightX <= -.99
            && Math.abs(live.leftY) < .01 && Math.abs(live.rightY) < .01
        if (action < 0 || action >= 26) return false
        if (action < 16) return (Number(live.buttons || 0) & (1 << action)) !== 0
        if (action === 16 || action === 17) return Number(action === 16 ? live.l2 : live.r2) > 0
        const axes = [live.leftY, live.leftX, live.rightY, live.rightX]
        return Number(axes[Math.floor((action - 18) / 2)] || 0) * (action % 2 === 0 ? -1 : 1) > 0.3
    }

    function toggles(input, action, driving) {
        if (!input?.bindings || (driving && action === 16)) return false
        return [1, 10, 16, 27].includes(action) && (input.toggleAction?.(action) ?? false)
    }
}
