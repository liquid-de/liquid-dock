// SPDX-License-Identifier: GPL-2.0-or-later
// Left side of the bar: the logo menu, the active app's name in bold, then its menus (File, Edit,
// ...). Like on macOS, once a menu is open, moving the pointer onto another of these buttons
// opens that one instead, and Left/Right in a menu moves to the neighbouring menu.
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kworkspace as Workspace
import org.kde.liquidshell

RowLayout {
    id: menuBar

    required property Item bar

    spacing: 0

    readonly property int logoIndex: -2 // AppMenu.openIndex while the logo menu is open
    readonly property bool logoMenuOpen: appMenu.openIndex === logoIndex

    AppMenu {
        id: appMenu
        serviceName: menuBar.bar.activeMenuService
        objectPath: menuBar.bar.activeMenuPath

        onPointerMovedWhileOpen: (globalPos) => {
            const target = menuBar.buttonAt(globalPos);
            if (target >= 0 && target !== appMenu.openIndex)
                menuBar.openMenu(target);
            else if (target === menuBar.logoIndex && appMenu.openIndex !== menuBar.logoIndex)
                menuBar.openLogoMenu();
        }
        onStepRequested: (step) => {
            // Logo menu, then the app's menus, wrapping around.
            const count = appMenu.menus.length + 1;
            const current = appMenu.openIndex === menuBar.logoIndex ? 0 : appMenu.openIndex + 1;
            const next = (current + step + count) % count;
            if (next === 0)
                menuBar.openLogoMenu();
            else
                menuBar.openMenu(next - 1);
        }
        onListTriggered: (id) => menuBar.runLogoAction(id)
    }

    Workspace.SessionManagement {
        id: session
    }

    // Which button is under a global point: an app menu index, logoIndex, or -1.
    function buttonAt(globalPos) {
        const inside = (item) => {
            const p = item.mapFromGlobal(globalPos.x, globalPos.y);
            return p.x >= 0 && p.x < item.width && p.y >= 0 && p.y < item.height;
        };
        if (inside(logoButton))
            return logoIndex;
        for (let i = 0; i < menuButtons.count; ++i) {
            const button = menuButtons.itemAt(i);
            if (button && inside(button))
                return i;
        }
        return -1;
    }

    function openMenu(index) {
        appMenu.open(index, menuButtons.itemAt(index));
    }

    // The logo menu: About, your favourite apps and all apps by category (right-click an app to
    // add or remove it from Favorites), settings, and the power and session items.
    // The Meta key: open the logo menu, or close it if it's open.
    function toggleLogoMenu() {
        if (appMenu.openIndex === logoIndex) {
            appMenu.close();
        } else {
            openLogoMenu();
        }
    }

    function openLogoMenu() {
        let favorites = Applications.favoriteEntries();
        if (favorites.length === 0) {
            favorites = [{ id: "", text: "Right-click an app to add it here", disabled: true }];
        }
        appMenu.openList([
            { id: "about", text: "About This PC", icon: "help-about" },
            { separator: true },
            { section: true, text: "Favorites" },
            ...favorites,
            { separator: true },
            { text: "Applications", icon: "applications-all", children: Applications.categoryEntries() },
            { separator: true },
            { id: "settings", text: "System Settings…", icon: "preferences-system" },
            { id: "store", text: "App Store…", icon: "plasmadiscover" },
            { separator: true },
            { id: "sleep", text: "Sleep", icon: "system-suspend" },
            { id: "restart", text: "Restart…", icon: "system-reboot" },
            { id: "shutdown", text: "Shut Down…", icon: "system-shutdown" },
            { separator: true },
            { id: "lock", text: "Lock Screen", icon: "system-lock-screen" },
            { id: "logout", text: "Log Out…", icon: "system-log-out" },
        ], logoButton, logoIndex);
    }

    function runLogoAction(id) {
        if (Applications.run(id)) {
            return;
        }
        switch (id) {
        case "about": SystemInfo.openApplication("org.kde.kinfocenter"); break;
        case "settings": SystemInfo.openSettings(); break;
        case "store": SystemInfo.openApplication("org.kde.discover"); break;
        case "sleep": session.suspend(); break;
        case "restart": session.requestReboot(); break;
        case "shutdown": session.requestShutdown(); break;
        case "lock": session.lock(); break;
        case "logout": session.requestLogout(); break;
        }
    }

    BarButton {
        id: logoButton
        Layout.fillHeight: true
        horizontalPadding: 10
        highlighted: appMenu.openIndex === menuBar.logoIndex
        onPressed: appMenu.openIndex === menuBar.logoIndex ? appMenu.close() : menuBar.openLogoMenu()
        Kirigami.Icon {
            anchors.centerIn: parent
            implicitWidth: 16
            implicitHeight: 16
            width: 16
            height: 16
            source: SystemInfo.logo
            isMask: true
            color: menuBar.bar.barColor
        }
    }

    // The app's name; nothing when no window is focused (the desktop).
    BarButton {
        Layout.fillHeight: true
        visible: menuBar.bar.activeAppName !== ""
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: menuBar.bar.activeAppName
            color: menuBar.bar.barColor
            font.bold: true
            font.pixelSize: 13
        }
    }

    Repeater {
        id: menuButtons
        model: appMenu.menus
        delegate: BarButton {
            required property int index
            required property var modelData
            Layout.fillHeight: true
            highlighted: appMenu.openIndex === index
            onPressed: appMenu.openIndex === index ? appMenu.close() : menuBar.openMenu(index)
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: modelData.label
                color: menuBar.bar.barColor
                font.pixelSize: 13
            }
        }
    }
}
