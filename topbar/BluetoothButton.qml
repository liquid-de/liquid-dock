// SPDX-License-Identifier: GPL-2.0-or-later
// The Bluetooth icon and its popup: an on/off switch and the paired devices, which connect or
// disconnect on click. Hidden when there's no Bluetooth adapter.
import QtQuick
import QtQuick.Layouts
import org.kde.bluezqt as BluezQt
import org.kde.liquidshell

BarButton {
    id: bt

    required property Item bar

    readonly property var manager: BluezQt.Manager
    readonly property bool on: manager.bluetoothOperational
    property int connectedCount: 0
    property int pairedCount: 0

    visible: manager.adapters.length > 0
    highlighted: popup.visible
    onClicked: popup.toggle()

    function setOn(enable) {
        manager.bluetoothBlocked = !enable;
        for (const adapter of manager.adapters) {
            adapter.powered = enable;
        }
    }

    BarIcon {
        anchors.centerIn: parent
        name: !bt.on ? "bluetooth-off" : bt.connectedCount > 0 ? "bluetooth-connected" : "bluetooth"
        tint: bt.bar.barColor
        opacity: bt.on ? 1 : 0.6
    }

    BluezQt.DevicesModel {
        id: devicesModel
    }
    // Counts connected devices, for the icon.
    Connections {
        target: devicesModel
        function onDataChanged() { bt.recount(); }
        function onRowsInserted() { bt.recount(); }
        function onRowsRemoved() { bt.recount(); }
        function onModelReset() { bt.recount(); }
    }
    Component.onCompleted: recount()
    function recount() {
        let connected = 0;
        let paired = 0;
        for (const device of manager.devices) {
            if (device.connected) {
                connected++;
            }
            if (device.paired) {
                paired++;
            }
        }
        connectedCount = connected;
        pairedCount = paired;
    }

    Popup {
        id: popup
        anchorItem: bt
        contentWidth: 300

        PopupHeader {
            text: "Bluetooth"
            subtitle: !bt.on ? "Off" : bt.connectedCount === 1 ? "1 device connected"
                : bt.connectedCount > 1 ? bt.connectedCount + " devices connected" : "On"
            switchVisible: true
            checked: bt.on
            onToggled: checked => bt.setOn(checked)
        }

        PopupSection {
            text: "My Devices"
            visible: bt.on && bt.pairedCount > 0
        }
        Text {
            Layout.leftMargin: 30
            Layout.topMargin: 2
            Layout.bottomMargin: 4
            visible: bt.on && bt.pairedCount === 0
            text: "No paired devices"
            color: Appearance.secondary
            font.pixelSize: 12
        }
        Repeater {
            model: bt.on ? devicesModel : null
            delegate: PopupRow {
                required property var model
                property bool working: false

                visible: model.Paired
                text: model.Name
                subtitle: working ? (model.Connected ? "Disconnecting…" : "Connecting…") : (model.Connected ? "Connected" : "")
                iconName: model.Icon || "preferences-system-bluetooth"
                active: model.Connected
                busy: working
                onClicked: {
                    working = true;
                    const call = model.Connected ? model.Device.disconnectFromDevice() : model.Device.connectToDevice();
                    call.finished.connect(() => working = false);
                }
            }
        }

        PopupSeparator {}
        PopupButton {
            text: "Bluetooth Settings…"
            onClicked: {
                popup.visible = false;
                SystemInfo.openSettings("bluetooth");
            }
        }
    }
}
