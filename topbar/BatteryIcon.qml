// SPDX-License-Identifier: GPL-2.0-or-later
// The battery symbol, drawn like icons/battery-*.svg but with a fill that follows the charge.
// Plugged in, the fill dims under a bolt; low and on battery, it turns red.
import QtQuick
import org.kde.liquidshell

Item {
    id: icon

    property real percentage: 100
    property bool pluggedIn: false
    property color tint: Appearance.foreground
    readonly property bool low: !pluggedIn && percentage <= 10

    implicitWidth: 18
    implicitHeight: 18
    width: 18
    height: 18

    // Outline: the SVGs' 13×8 rect at (1.5, 5) with a 1.6 stroke, as an inside border.
    Rectangle {
        x: 0.7
        y: 4.2
        width: 14.6
        height: 9.6
        radius: 2.8
        color: "transparent"
        border.width: 1.6
        border.color: icon.tint
    }
    // The terminal.
    Rectangle {
        x: 15.5
        y: 7.2
        width: 1.6
        height: 3.6
        radius: 0.8
        color: icon.tint
    }
    Rectangle {
        x: 3.2
        y: 6.7
        // At least a sliver, so an almost empty battery still shows something.
        width: Math.max(1.2, 9.6 * Math.min(100, Math.max(0, icon.percentage)) / 100)
        height: 4.6
        radius: 0.8
        color: icon.low ? "#ff453a" : icon.tint
        opacity: icon.pluggedIn ? 0.35 : 1
    }
    BarIcon {
        anchors.fill: parent
        visible: icon.pluggedIn
        name: "battery-bolt"
        tint: icon.tint
    }
}
