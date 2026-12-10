// SPDX-License-Identifier: GPL-2.0-or-later
// The Control Center: quick toggles for the network, Bluetooth and Do Not Disturb,
// display brightness and volume sliders, and the media that's playing, in tiles as on macOS.
import QtQuick
import QtQuick.Layouts
import org.kde.bluezqt as BluezQt
import org.kde.plasma.networkmanagement as PlasmaNM
import org.kde.plasma.private.brightnesscontrolplugin as Brightness
import org.kde.plasma.private.mpris as Mpris
import org.kde.plasma.private.volume
import org.kde.liquidshell

BarButton {
    id: cc

    required property Item bar

    highlighted: popup.visible
    onClicked: popup.toggle()

    BarIcon {
        anchors.centerIn: parent
        name: "controlcenter"
        tint: cc.bar.barColor
    }

    // --- Backends -------------------------------------------------------------------------------

    PlasmaNM.ConnectionIcon {
        id: connectionIcon
    }
    PlasmaNM.EnabledConnections {
        id: enabledConnections
    }
    PlasmaNM.AvailableDevices {
        id: networkDevices
    }
    PlasmaNM.Handler {
        id: networkHandler
    }
    readonly property bool hasWifi: networkDevices.wirelessDeviceAvailable
    readonly property bool networkConnected: !connectionIcon.connectionIcon.includes("disconnected")
        && !connectionIcon.connectionIcon.startsWith("network-offline")
        && !connectionIcon.connectionIcon.startsWith("network-unavailable")

    readonly property var btManager: BluezQt.Manager
    readonly property bool btOn: btManager.bluetoothOperational

    Brightness.ScreenBrightnessControl {
        id: screenBrightness
        // No brightness on-screen display while our own slider is showing.
        isSilent: popup.visible
    }

    SinkModel {
        id: sinks
    }
    readonly property var sink: PreferredDevice.sink

    Mpris.Mpris2Model {
        id: mpris
    }
    readonly property var player: mpris.currentPlayer

    // --- Pieces ---------------------------------------------------------------------------------

    // A rounded tile.
    component Tile: Rectangle {
        Layout.fillWidth: true
        radius: 18
        color: Appearance.tile
        border.width: 1
        border.color: Appearance.separator
    }

    // A round toggle with a title and a status line, for the network and Bluetooth tile.
    component Toggle: MouseArea {
        id: toggle
        property string symbol
        property string title
        property string status
        property bool on: false

        Layout.fillWidth: true
        implicitHeight: 40
        hoverEnabled: true

        RowLayout {
            anchors.fill: parent
            spacing: 8
            Rectangle {
                implicitWidth: 30
                implicitHeight: 30
                radius: 15
                color: toggle.on ? Appearance.accent : (toggle.containsMouse ? Qt.tint(Appearance.control, Appearance.hover) : Appearance.control)
                BarIcon {
                    anchors.centerIn: parent
                    name: toggle.symbol
                    tint: toggle.on ? "white" : Appearance.foreground
                    width: 16
                    height: 16
                    sourceSize: Qt.size(16 * Screen.devicePixelRatio, 16 * Screen.devicePixelRatio)
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                Text {
                    Layout.fillWidth: true
                    text: toggle.title
                    color: Appearance.foreground
                    font.pixelSize: 12
                    font.bold: true
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    text: toggle.status
                    color: Appearance.secondary
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }
        }
    }

    // A small square tile with one toggle and its name.
    component SmallToggle: MouseArea {
        id: small
        property string symbol
        property string title
        property bool on: false

        Layout.fillWidth: true
        Layout.fillHeight: true
        hoverEnabled: true

        Rectangle {
            anchors.fill: parent
            radius: 18
            color: small.containsMouse ? Qt.tint(Appearance.tile, Appearance.hover) : Appearance.tile
            border.width: 1
            border.color: Appearance.separator
        }
        RowLayout {
            anchors.fill: parent
            anchors.margins: 8
            spacing: 8
            Rectangle {
                implicitWidth: 30
                implicitHeight: 30
                radius: 15
                color: small.on ? Appearance.accent : Appearance.control
                BarIcon {
                    anchors.centerIn: parent
                    name: small.symbol
                    tint: small.on ? "white" : Appearance.foreground
                    width: 16
                    height: 16
                    sourceSize: Qt.size(16 * Screen.devicePixelRatio, 16 * Screen.devicePixelRatio)
                }
            }
            Text {
                Layout.fillWidth: true
                text: small.title
                color: Appearance.foreground
                font.pixelSize: 12
                font.bold: true
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }
    }

    component Heading: Text {
        Layout.fillWidth: true
        color: Appearance.foreground
        font.pixelSize: 12
        font.bold: true
        elide: Text.ElideRight
    }

    component MediaButton: MouseArea {
        id: media
        property string symbol
        implicitWidth: 26
        implicitHeight: 26
        hoverEnabled: true
        opacity: enabled ? 1 : 0.35
        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: Appearance.hover
            visible: media.containsMouse
        }
        BarIcon {
            anchors.centerIn: parent
            name: media.symbol
            width: 16
            height: 16
            sourceSize: Qt.size(16 * Screen.devicePixelRatio, 16 * Screen.devicePixelRatio)
        }
    }

    // --- The panel ------------------------------------------------------------------------------

    Popup {
        id: popup
        anchorItem: cc
        contentWidth: 330
        onVisibleChanged: cc.bar.dndCheckedAt = Date.now()

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 10
            rowSpacing: 10
            uniformCellWidths: true

            // Network and Bluetooth.
            Tile {
                Layout.rowSpan: 2
                Layout.fillHeight: true
                implicitHeight: tileColumn.implicitHeight + 20

                ColumnLayout {
                    id: tileColumn
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 4

                    Toggle {
                        symbol: cc.hasWifi ? (enabledConnections.wirelessEnabled ? "wifi-3" : "wifi-off") : "ethernet"
                        title: cc.hasWifi ? "Wi-Fi" : "Network"
                        status: cc.hasWifi && !enabledConnections.wirelessEnabled ? "Off"
                            : cc.networkConnected ? "Connected" : "Not Connected"
                        on: cc.hasWifi ? enabledConnections.wirelessEnabled : cc.networkConnected
                        onClicked: {
                            if (cc.hasWifi) {
                                networkHandler.enableWireless(!enabledConnections.wirelessEnabled);
                            } else {
                                popup.visible = false;
                                SystemInfo.openSettings("network");
                            }
                        }
                    }
                    Toggle {
                        visible: cc.btManager.adapters.length > 0
                        symbol: cc.btOn ? "bluetooth" : "bluetooth-off"
                        title: "Bluetooth"
                        status: cc.btOn ? "On" : "Off"
                        on: cc.btOn
                        onClicked: {
                            const enable = !cc.btOn;
                            cc.btManager.bluetoothBlocked = !enable;
                            for (const adapter of cc.btManager.adapters) {
                                adapter.powered = enable;
                            }
                        }
                    }
                }
            }

            SmallToggle {
                Layout.rowSpan: 2
                implicitHeight: 46
                symbol: "moon"
                title: "Do Not Disturb"
                on: cc.bar.dndOn
                onClicked: cc.bar.setDnd(!cc.bar.dndOn)
            }
            // Display brightness: one slider per display that can be dimmed.
            Tile {
                Layout.columnSpan: 2
                visible: screenBrightness.isBrightnessAvailable
                implicitHeight: displayColumn.implicitHeight + 20

                ColumnLayout {
                    id: displayColumn
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 6

                    Heading {
                        text: "Display"
                    }
                    Repeater {
                        model: screenBrightness.displays
                        delegate: ColumnLayout {
                            required property string displayName
                            required property string label
                            required property int brightness
                            required property int maxBrightness

                            Layout.fillWidth: true
                            spacing: 3
                            Text {
                                visible: screenBrightness.displays.rowCount() > 1
                                text: label
                                color: Appearance.secondary
                                font.pixelSize: 11
                            }
                            PopupSlider {
                                symbol: "sun"
                                value: pressed ? value : brightness / Math.max(1, maxBrightness)
                                onMoved: screenBrightness.setBrightness(displayName, Math.round(value * maxBrightness))
                            }
                        }
                    }
                }
            }

            // Volume.
            Tile {
                Layout.columnSpan: 2
                implicitHeight: soundColumn.implicitHeight + 20

                ColumnLayout {
                    id: soundColumn
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 6

                    Heading {
                        text: "Sound"
                    }
                    PopupSlider {
                        readonly property real level: cc.sink ? cc.sink.volume / PulseAudio.NormalVolume : 0
                        symbol: !cc.sink || cc.sink.muted || level <= 0 ? "speaker-muted" : "speaker-1"
                        enabled: !!cc.sink
                        value: pressed ? value : (cc.sink && !cc.sink.muted ? Math.min(1, level) : 0)
                        onMoved: {
                            cc.sink.volume = Math.round(value * PulseAudio.NormalVolume);
                            cc.sink.muted = value <= 0;
                        }
                        onSymbolClicked: {
                            if (cc.sink) {
                                cc.sink.muted = !cc.sink.muted;
                            }
                        }
                    }
                }
            }

            // Now Playing.
            Tile {
                Layout.columnSpan: 2
                visible: !!cc.player
                implicitHeight: 64

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 10

                    Rectangle {
                        implicitWidth: 44
                        implicitHeight: 44
                        radius: 8
                        color: Appearance.hover
                        clip: true
                        BarIcon {
                            anchors.centerIn: parent
                            name: "music"
                            visible: art.status !== Image.Ready
                            opacity: 0.6
                        }
                        Image {
                            id: art
                            anchors.fill: parent
                            source: cc.player ? cc.player.artUrl : ""
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            sourceSize: Qt.size(88, 88)
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Text {
                            Layout.fillWidth: true
                            text: cc.player ? (cc.player.track || cc.player.identity) : ""
                            color: Appearance.foreground
                            font.pixelSize: 12
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: cc.player ? (cc.player.artist || cc.player.identity) : ""
                            color: Appearance.secondary
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                    }
                    MediaButton {
                        symbol: "previous"
                        enabled: !!cc.player && cc.player.canGoPrevious
                        onClicked: cc.player.Previous()
                    }
                    MediaButton {
                        symbol: cc.player && cc.player.playbackStatus === Mpris.PlaybackStatus.Playing ? "pause" : "play"
                        enabled: !!cc.player && (cc.player.canPlay || cc.player.canPause)
                        onClicked: cc.player.PlayPause()
                    }
                    MediaButton {
                        symbol: "next"
                        enabled: !!cc.player && cc.player.canGoNext
                        onClicked: cc.player.Next()
                    }
                }
            }
        }
    }
}
