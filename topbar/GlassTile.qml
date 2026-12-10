// SPDX-License-Identifier: GPL-2.0-or-later
// A tile of lighter glass inside a popup, as in macOS 26's Control Center: a slightly brighter
// body, a hairline rim all round, brightest along the top and bottom edges (like the dock's
// glass edge), and round corners: up to half its height, as macOS 26's are nearly pills. Content
// goes inside it.
// In a tilesOnly Popup the liquidglass effect draws each tile as real glass (see Popup.qml), and
// the tile only draws itself when that effect isn't there.
import QtQuick
import org.kde.liquidshell

Item {
    id: tile

    property real radius: Math.min(height / 2, 34)
    property bool hovered: false
    // Set by a tilesOnly Popup while the effect draws this tile.
    property bool effectGlass: false
    readonly property bool isGlassTile: true

    // Body: a little light, more at the top, more again under the pointer. Over effect glass only
    // the hover shows.
    Rectangle {
        anchors.fill: parent
        radius: tile.radius
        visible: !tile.effectGlass || tile.hovered
        opacity: tile.effectGlass ? 0.5 : 1
        gradient: Gradient {
            GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, tile.hovered ? 0.22 : 0.15) }
            GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, tile.hovered ? 0.15 : 0.08) }
        }
    }

    // Rim: faint all round...
    Rectangle {
        anchors.fill: parent
        visible: !tile.effectGlass
        radius: tile.radius
        color: "transparent"
        border.width: 1
        border.color: Qt.rgba(1, 1, 1, 0.18)
    }

    // ...and lit along the top and bottom edges: the same outline, brighter, shown only in a
    // strip at the top and one at the bottom, so it fades out down the corners' sides.
    component LitEdge: Item {
        property bool atBottom: false
        anchors.left: parent.left
        anchors.right: parent.right
        height: Math.min(tile.radius, tile.height / 2)
        clip: true
        Rectangle {
            y: parent.atBottom ? parent.height - tile.height : 0
            width: tile.width
            height: tile.height
            radius: tile.radius
            color: "transparent"
            border.width: 1
            border.color: Qt.rgba(1, 1, 1, 0.42)
        }
    }
    LitEdge {
        anchors.top: parent.top
        visible: !tile.effectGlass
    }
    LitEdge {
        anchors.bottom: parent.bottom
        atBottom: true
        visible: !tile.effectGlass
    }
}
