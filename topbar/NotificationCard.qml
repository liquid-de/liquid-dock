// SPDX-License-Identifier: GPL-2.0-or-later
// One notification, macOS style: the app's icon, the title and text, when it came, an image if it
// has one, and its action buttons. Used for the bubbles and in Notification Center. A close
// button appears while the pointer is over it.
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kquickcontrolsaddons as KQuickAddons
import org.kde.liquidshell

MouseArea {
    id: card

    property string summary
    property string body
    property string applicationName
    property string applicationIconName
    property string iconName
    property var image
    property date created
    property var actionNames: []
    property var actionLabels: []
    property bool closable: true
    // Draw our own panel (Notification Center) or leave it to the bubble window.
    property bool framed: true

    signal closeClicked()
    signal actionClicked(string name)

    readonly property bool hasImage: image !== undefined && image !== null && image.width !== undefined && image.width > 0
    readonly property bool hovered: containsMouse || closeArea.containsMouse
    readonly property var actions: {
        const list = [];
        for (let i = 0; i < actionNames.length; i++) {
            if (actionNames[i] !== "default") {
                list.push({ name: actionNames[i], label: actionLabels[i] || actionNames[i] });
            }
        }
        return list;
    }

    implicitWidth: 344
    implicitHeight: layout.implicitHeight + 24
    hoverEnabled: true
    cursorShape: Qt.PointingHandCursor

    function ago(date) {
        const seconds = (Date.now() - date.getTime()) / 1000;
        if (isNaN(seconds) || seconds < 60) {
            return "now";
        }
        if (seconds < 3600) {
            return Math.floor(seconds / 60) + "m ago";
        }
        if (seconds < 86400) {
            return Math.floor(seconds / 3600) + "h ago";
        }
        return date.toLocaleDateString(Qt.locale(), Locale.ShortFormat);
    }

    GlassTile {
        anchors.fill: parent
        visible: card.framed
        radius: 16
        hovered: card.containsMouse
    }

    RowLayout {
        id: layout
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 12
        spacing: 10

        Kirigami.Icon {
            Layout.alignment: Qt.AlignTop
            implicitWidth: 34
            implicitHeight: 34
            source: card.applicationIconName || card.iconName || "preferences-desktop-notification"
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Text {
                    Layout.fillWidth: true
                    text: card.summary || card.applicationName
                    color: Appearance.foreground
                    font.pixelSize: 13
                    font.bold: true
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
                Text {
                    text: card.ago(card.created)
                    color: Appearance.secondary
                    font.pixelSize: 11
                }
            }
            Text {
                Layout.fillWidth: true
                visible: text !== ""
                text: card.body
                color: Appearance.foreground
                font.pixelSize: 13
                wrapMode: Text.Wrap
                maximumLineCount: 4
                elide: Text.ElideRight
                textFormat: Text.StyledText
                linkColor: "#64aaff"
                onLinkActivated: link => Qt.openUrlExternally(link)
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                visible: card.actions.length > 0
                spacing: 6
                Repeater {
                    model: card.actions
                    delegate: MouseArea {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: 24
                        hoverEnabled: true
                        onClicked: card.actionClicked(modelData.name)
                        Rectangle {
                            anchors.fill: parent
                            radius: 7
                            color: parent.containsMouse ? Qt.tint(Appearance.control, Appearance.hover) : Appearance.control
                        }
                        Text {
                            anchors.centerIn: parent
                            width: parent.width - 12
                            horizontalAlignment: Text.AlignHCenter
                            text: modelData.label
                            color: Appearance.foreground
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }

        KQuickAddons.QImageItem {
            Layout.alignment: Qt.AlignTop
            visible: card.hasImage
            implicitWidth: 40
            implicitHeight: 40
            image: card.hasImage ? card.image : undefined
            fillMode: KQuickAddons.QImageItem.PreserveAspectCrop
        }
    }

    // Close button, top left, while hovered.
    MouseArea {
        id: closeArea
        x: 2
        y: 2
        width: 20
        height: 20
        visible: card.closable && card.hovered
        hoverEnabled: true
        onClicked: card.closeClicked()
        Rectangle {
            anchors.fill: parent
            radius: 10
            color: closeArea.containsMouse ? "#5a5a5e" : "#404044"
            border.width: 0.5
            border.color: Appearance.separator
        }
        Text {
            anchors.centerIn: parent
            text: "✕"
            color: Appearance.foreground
            font.pixelSize: 10
            font.bold: true
        }
    }
}
