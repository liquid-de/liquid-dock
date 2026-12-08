// SPDX-License-Identifier: GPL-2.0-or-later
// The battery: a symbol whose fill follows the charge (and the percentage beside it, if asked
// for), and a popup with the charge, time left, power draw and health, and the power mode
// (Power Saver, Balanced, Performance) from power-profiles-daemon. Without a battery (a desktop)
// it's a bolt with just the power mode. Shown by default only with a battery; Liquid Settings'
// Tray Icons page turns it and the percentage on or off ([Tray] in liquidshellrc).
import QtQuick
import QtQuick.Layouts
import org.kde.liquidshell

BarButton {
    id: batteryButton

    required property Item bar

    visible: power.show && (power.hasBattery || power.profilesAvailable)
    highlighted: popup.visible
    onClicked: popup.toggle()

    PowerSource {
        id: power
    }

    // "2:05"
    function duration(seconds) {
        const minutes = Math.round(seconds / 60);
        return Math.floor(minutes / 60) + ":" + String(minutes % 60).padStart(2, "0");
    }
    function profileName(profile) {
        return profile === "power-saver" ? "Power Saver" : profile === "performance" ? "Performance" : "Balanced";
    }
    readonly property string percentText: Math.round(power.percentage) + "%"

    RowLayout {
        anchors.verticalCenter: parent.verticalCenter
        spacing: 5

        Text {
            visible: power.hasBattery && power.showPercentage
            text: batteryButton.percentText
            color: batteryButton.bar.barColor
            font.pixelSize: 13
            font.features: { "tnum": 1 }
        }
        BatteryIcon {
            visible: power.hasBattery
            percentage: power.percentage
            pluggedIn: power.pluggedIn
            tint: batteryButton.bar.barColor
        }
        BarIcon {
            visible: !power.hasBattery
            name: "bolt"
            tint: batteryButton.bar.barColor
        }
    }

    Popup {
        id: popup
        anchorItem: batteryButton
        contentWidth: 300

        PopupHeader {
            text: power.hasBattery ? "Battery" : "Power Mode"
            subtitle: !power.hasBattery ? ""
                : power.charging ? batteryButton.percentText + " · Charging"
                    + (power.timeToFull > 0 ? " · " + batteryButton.duration(power.timeToFull) + " until full" : "")
                : power.fullyCharged ? batteryButton.percentText + " · Fully charged"
                : power.pluggedIn ? batteryButton.percentText + " · Not charging"
                : batteryButton.percentText
                    + (power.timeToEmpty > 0 ? " · " + batteryButton.duration(power.timeToEmpty) + " remaining" : "")
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            Layout.bottomMargin: 4
            visible: power.hasBattery
            text: {
                const parts = [power.pluggedIn ? "Power source: Power Adapter" : "Power source: Battery"];
                if (power.energyRate > 0.05) {
                    parts.push((power.pluggedIn ? "Charging at " : "Using ") + power.energyRate.toFixed(1) + " W");
                }
                if (power.capacity > 0) {
                    parts.push("Battery health " + Math.round(Math.min(100, power.capacity)) + "%");
                }
                return parts.join("\n");
            }
            color: Appearance.tertiary
            font.pixelSize: 11
            lineHeight: 1.2
        }

        PopupSeparator {
            visible: power.hasBattery && power.profilesAvailable
        }
        PopupSection {
            text: "Power Mode"
            visible: power.hasBattery && power.profilesAvailable
        }
        Repeater {
            model: power.profiles
            delegate: PopupRow {
                required property string modelData
                showBadge: false
                text: batteryButton.profileName(modelData)
                subtitle: modelData === "power-saver" ? "Longer battery life, lower performance"
                    : modelData === "performance" ? (power.performanceDegraded !== ""
                        ? "Held back: " + power.performanceDegraded.replace(/-/g, " ")
                        : "Faster, uses more power")
                    : "Performance and power use balanced"
                checked: power.activeProfile === modelData
                onClicked: power.setActiveProfile(modelData)
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 30
            Layout.rightMargin: 8
            Layout.bottomMargin: 4
            visible: !power.profilesAvailable
            text: "Power modes need power-profiles-daemon"
            color: Appearance.secondary
            font.pixelSize: 12
            wrapMode: Text.WordWrap
        }

        PopupSeparator {}
        PopupButton {
            text: power.hasBattery ? "Battery Settings…" : "Power Settings…"
            onClicked: {
                popup.visible = false;
                SystemInfo.openSettings("kcm_powerdevilprofilesconfig");
            }
        }
    }
}
