// SPDX-License-Identifier: GPL-2.0-or-later
// Status icons on the right: other apps' tray icons, updates, TideDrop, Bluetooth, audio, network,
// battery and the Control Center.
import QtQuick
import QtQuick.Layouts
import org.kde.liquidshell

RowLayout {
    id: status

    required property Item bar

    spacing: 0

    // Other apps' tray icons, left of ours as on macOS.
    TrayItems {
        id: trayItems
    }
    Repeater {
        model: trayItems
        delegate: TrayButton {
            Layout.fillHeight: true
            bar: status.bar
            items: trayItems
        }
    }
    UpdatesButton {
        Layout.fillHeight: true
        bar: status.bar
    }
    TideDropButton {
        Layout.fillHeight: true
        bar: status.bar
    }
    BluetoothButton {
        Layout.fillHeight: true
        bar: status.bar
    }
    SoundButton {
        Layout.fillHeight: true
        bar: status.bar
    }
    NetworkButton {
        Layout.fillHeight: true
        bar: status.bar
    }
    BatteryButton {
        Layout.fillHeight: true
        bar: status.bar
    }
    ControlCenterButton {
        Layout.fillHeight: true
        bar: status.bar
    }
}
