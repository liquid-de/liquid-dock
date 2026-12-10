// SPDX-License-Identifier: GPL-2.0-or-later
// One of the bar's own symbols (icons/*.svg), in the text colour by default. The files are white;
// any other tint is applied with a colour effect, and the tint's alpha as the icon's opacity (the
// effect would turn a see-through tint black).
import QtQuick
import QtQuick.Effects
import org.kde.liquidshell

Image {
    id: icon

    property string name
    property color tint: Appearance.foreground

    source: name ? Qt.resolvedUrl("icons/" + name + ".svg") : ""
    sourceSize: Qt.size(18 * Screen.devicePixelRatio, 18 * Screen.devicePixelRatio)
    width: 18
    height: 18
    smooth: true
    opacity: tint.a

    readonly property color solidTint: Qt.rgba(tint.r, tint.g, tint.b, 1)
    layer.enabled: !Qt.colorEqual(solidTint, "white")
    layer.effect: MultiEffect {
        brightness: -1
        colorization: 1
        colorizationColor: icon.solidTint
    }
}
