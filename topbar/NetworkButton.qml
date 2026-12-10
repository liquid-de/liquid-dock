// SPDX-License-Identifier: GPL-2.0-or-later
// The network icon (Wi-Fi strength or Ethernet) and its popup: a Wi-Fi switch, the active
// connections and the networks in range, as on macOS. Uses Plasma's NetworkManager backend.
import QtQuick
import QtQuick.Layouts
import org.kde.plasma.networkmanagement as PlasmaNM
import org.kde.liquidshell

BarButton {
    id: net

    required property Item bar

    highlighted: popup.visible
    onClicked: popup.toggle()

    PlasmaNM.ConnectionIcon {
        id: connectionIcon
    }
    PlasmaNM.EnabledConnections {
        id: enabledConnections
    }
    PlasmaNM.AvailableDevices {
        id: devices
    }
    PlasmaNM.Handler {
        id: handler
    }
    PlasmaNM.NetworkModel {
        id: networkModel
    }
    PlasmaNM.AppletProxyModel {
        id: connections
        sourceModel: networkModel
    }

    // Plasma's icon name (e.g. "network-wireless-connected-75") turned into one of our symbols.
    function symbolFor(iconName) {
        if (iconName.startsWith("network-wired") && !iconName.includes("disconnected")) {
            return "ethernet";
        }
        if (iconName.startsWith("network-wireless") && !iconName.includes("disconnected") && !iconName.includes("off")) {
            const match = iconName.match(/(\d+)/);
            const strength = match ? Number(match[1]) : 100;
            return strength >= 70 ? "wifi-3" : strength >= 40 ? "wifi-2" : strength >= 15 ? "wifi-1" : "wifi-0";
        }
        return devices.wirelessDeviceAvailable ? "wifi-off" : "ethernet";
    }
    function symbolForSignal(signal) {
        return signal >= 70 ? "wifi-3" : signal >= 40 ? "wifi-2" : signal >= 15 ? "wifi-1" : "wifi-0";
    }
    readonly property string symbol: symbolFor(connectionIcon.connectionIcon)
    readonly property bool offline: connectionIcon.connectionIcon.includes("disconnected")
        || connectionIcon.connectionIcon.startsWith("network-offline")
        || connectionIcon.connectionIcon.startsWith("network-unavailable")

    BarIcon {
        anchors.centerIn: parent
        name: net.symbol
        tint: net.bar.barColor
        opacity: net.offline && net.symbol === "ethernet" ? 0.4 : (connectionIcon.connecting ? 0.6 : 1)
    }

    Popup {
        id: popup
        anchorItem: net
        contentWidth: 300

        PopupHeader {
            text: devices.wirelessDeviceAvailable ? "Wi-Fi" : "Network"
            subtitle: devices.wirelessDeviceAvailable && !enabledConnections.wirelessEnabled ? "Off"
                : connectionIcon.connecting ? "Connecting…" : net.offline ? "Not connected" : "Connected"
            switchVisible: devices.wirelessDeviceAvailable
            checked: enabledConnections.wirelessEnabled
            onToggled: checked => handler.enableWireless(checked)
        }

        // Active connections first, then the rest: the proxy model already sorts that way.
        Repeater {
            model: connections
            delegate: PopupRow {
                required property var model
                required property int index
                readonly property bool wireless: model.Type === PlasmaNM.Enums.Wireless
                readonly property bool activated: model.ConnectionState === PlasmaNM.Enums.Activated
                readonly property bool activating: model.ConnectionState === PlasmaNM.Enums.Activating

                visible: !wireless || enabledConnections.wirelessEnabled
                text: model.ItemUniqueName
                subtitle: activated ? "Connected" : activating ? "Connecting…" : (model.Uuid ? "" : (wireless ? "" : "Not connected"))
                symbol: wireless ? net.symbolForSignal(model.Signal) : (model.Type === PlasmaNM.Enums.Wired ? "ethernet" : "")
                iconName: model.ConnectionIcon
                active: activated
                busy: activating
                secure: wireless && model.SecurityType !== PlasmaNM.Enums.NoneSecurity
                onClicked: {
                    if (activated || activating) {
                        handler.deactivateConnection(model.ConnectionPath, model.DevicePath);
                    } else if (model.Uuid) {
                        handler.activateConnection(model.ConnectionPath, model.DevicePath, model.SpecificPath);
                    } else {
                        // A new network: NetworkManager asks Plasma's agent for the password.
                        handler.addAndActivateConnection(model.DevicePath, model.SpecificPath);
                    }
                }
            }
        }

        PopupSeparator {}
        PopupButton {
            text: devices.wirelessDeviceAvailable ? "Wi-Fi Settings…" : "Network Settings…"
            onClicked: {
                popup.visible = false;
                SystemInfo.openSettings(devices.wirelessDeviceAvailable ? "wifi" : "network");
            }
        }
    }

    Component.onCompleted: {
        if (devices.wirelessDeviceAvailable) {
            handler.requestScan();
        }
    }
}
