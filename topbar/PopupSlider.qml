// SPDX-License-Identifier: GPL-2.0-or-later
// A macOS 26 Control Center style slider: a thin dark track filled with the system accent colour,
// a white pill knob taller than the track, and symbols before and after it. Clicking the symbol emits
// symbolClicked (e.g. to mute).
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import org.kde.liquidshell

T.Slider {
    id: slider

    property string symbol
    // A second symbol after the track (the loud end), as macOS has.
    property string endSymbol
    signal symbolClicked()

    Layout.fillWidth: true
    implicitWidth: 260
    implicitHeight: 24
    from: 0
    to: 1

    // The symbol sits left of the track, as on macOS, not inside it.
    leftPadding: symbol !== "" ? 24 : 0
    rightPadding: endSymbol !== "" ? 24 : 0
    readonly property real knobWidth: Math.round(height * 1.7)
    // Filled length of the track (to the knob's right end), in track coordinates.
    readonly property real fillWidth: knobWidth + visualPosition * (availableWidth - knobWidth)

    background: Item {
        width: slider.width
        height: slider.height

        BarIcon {
            anchors.verticalCenter: parent.verticalCenter
            x: 0
            visible: slider.symbol !== ""
            name: slider.symbol
            width: 16
            height: 16
            sourceSize: Qt.size(16 * Screen.devicePixelRatio, 16 * Screen.devicePixelRatio)
            tint: Appearance.secondary

            MouseArea {
                anchors.fill: parent
                anchors.margins: -3
                onClicked: slider.symbolClicked()
            }
        }

        BarIcon {
            anchors.verticalCenter: parent.verticalCenter
            anchors.right: parent.right
            visible: slider.endSymbol !== ""
            name: slider.endSymbol
            width: 16
            height: 16
            sourceSize: Qt.size(16 * Screen.devicePixelRatio, 16 * Screen.devicePixelRatio)
            tint: Appearance.secondary
        }

        Rectangle {
            id: track
            x: slider.leftPadding
            width: slider.availableWidth
            height: Math.round(slider.height * 0.5)
            anchors.verticalCenter: parent.verticalCenter
            radius: height / 2
            color: Qt.rgba(0, 0, 0, 0.22)

            Rectangle {
                width: slider.fillWidth
                height: parent.height
                radius: height / 2
                color: Appearance.accent
            }
        }
    }

    handle: Rectangle {
        x: slider.leftPadding + slider.fillWidth - width
        y: 0
        width: slider.knobWidth
        height: slider.height
        radius: height / 2
        color: Appearance.foreground
        border.width: 0.5
        border.color: Qt.rgba(0, 0, 0, 0.18)
    }
}
