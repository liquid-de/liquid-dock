// SPDX-License-Identifier: GPL-2.0-or-later
// Liquid Shell's top bar: a Plasma panel whose containment draws everything itself, macOS style.
// Left: logo menu, the active app's name and its menus. Right: status icons, Control Center and
// the clock.
import QtQuick
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Window
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.taskmanager as TaskManager
import org.kde.notificationmanager as NotificationManager
import org.kde.liquidshell
import org.kde.layershell 1.0 as LayerShell

ContainmentItem {
    id: root

    // No Plasma panel background: the bar draws its own gradient.
    Plasmoid.backgroundHints: PlasmaCore.Types.NoBackground

    // Colour of the bar's text and icons.
    readonly property color barColor: Appearance.foreground
    readonly property int iconSize: 16

    // Do Not Disturb, shared by the Control Center, the bubbles and Notification Center. As in
    // Plasma's notifications widget: notifications are inhibited until a date (a year ahead
    // when turned on by hand), or while an app asks for it.
    readonly property alias notificationSettings: notificationSettings
    NotificationManager.Settings {
        id: notificationSettings
        live: true
    }
    property double dndCheckedAt: Date.now()
    readonly property bool dndOn: {
        void dndCheckedAt;
        const until = notificationSettings.notificationsInhibitedUntil;
        return (until && !isNaN(until.getTime()) && until.getTime() > Date.now())
            || notificationSettings.notificationsInhibitedByApplication;
    }
    function setDnd(enable) {
        if (enable) {
            const until = new Date();
            until.setFullYear(until.getFullYear() + 1);
            notificationSettings.notificationsInhibitedUntil = until;
        } else {
            notificationSettings.notificationsInhibitedUntil = undefined;
            notificationSettings.revokeApplicationInhibitions();
        }
        notificationSettings.save();
        dndCheckedAt = Date.now();
    }
    Timer {
        // A timed Do Not Disturb ends on its own.
        interval: 60000
        running: true
        repeat: true
        onTriggered: root.dndCheckedAt = Date.now()
    }

    // Widgets the bar adds to itself the first time it runs and keeps out of sight at its right
    // end:
    // - KDE's own Notifications widget. It's the notification server and shows Plasma's
    //   notification popups, which appear next to it (the top right).
    // - Our launcher widget (launcher/), which Plasma activates on Meta and Alt+F1: that opens
    //   the logo menu.
    // - KDE's own Clipboard widget, which runs Klipper, the clipboard manager. Plasma normally
    //   loads it in the system tray, which the bar replaces. Without it, whatever an app copied
    //   is gone once that app quits (on Wayland the app that copied serves every paste), and
    //   there's no clipboard history (Meta+V).
    readonly property string notificationsPlugin: "org.kde.plasma.notifications"
    readonly property string launcherPlugin: "org.kde.liquidshell.launcher"
    readonly property string clipboardPlugin: "org.kde.plasma.clipboard"
    readonly property var hiddenPlugins: [notificationsPlugin, launcherPlugin, clipboardPlugin]
    Item {
        id: hiddenHost
        anchors.right: parent.right
        anchors.top: parent.top
        width: 1
        height: parent.height
        opacity: 0
    }
    function hostApplet(applet) {
        if (!hiddenPlugins.includes(applet.pluginName)) {
            return;
        }
        const item = root.itemFor(applet);
        if (item) {
            item.parent = hiddenHost;
            item.anchors.fill = hiddenHost;
        }
        if (applet.pluginName === launcherPlugin) {
            applet.activated.connect(root.launcherActivated);
        }
    }
    // Meta (the launcher widget was activated): open or close the logo menu. Over a fullscreen
    // window (a game), first take focus away from it, so it drops below the bar and the dock and
    // both can be used; the menu opens once that has happened, since KWin closes open menus when
    // the active window changes.
    property bool menuAfterUnfocus: false
    function launcherActivated() {
        if (!appMenuBar.logoMenuOpen && activeData(TaskManager.AbstractTasksModel.IsFullScreen)) {
            menuAfterUnfocus = true;
            unfocusFallback.restart();
            SystemInfo.unfocusActiveWindow();
        } else {
            appMenuBar.toggleLogoMenu();
        }
    }
    function openMenuAfterUnfocus() {
        if (menuAfterUnfocus) {
            menuAfterUnfocus = false;
            unfocusFallback.stop();
            appMenuBar.toggleLogoMenu();
        }
    }
    Timer {
        // In case the active window never changes (e.g. KWin refused).
        id: unfocusFallback
        interval: 500
        onTriggered: root.openMenuAfterUnfocus()
    }
    onActiveTaskChanged: {
        if (menuAfterUnfocus) {
            // Let KWin finish the focus change before the menu asks for a popup.
            Qt.callLater(openMenuAfterUnfocus);
        }
    }

    Connections {
        target: Plasmoid
        function onAppletAdded(applet, geometry) {
            root.hostApplet(applet);
        }
    }
    Component.onCompleted: {
        const present = [];
        for (const applet of Plasmoid.applets) {
            hostApplet(applet);
            present.push(applet.pluginName);
        }
        for (const plugin of hiddenPlugins) {
            if (!present.includes(plugin)) {
                SystemInfo.addApplet(Plasmoid, plugin);
            }
        }
    }

    // Plasma doesn't update a NoBackground panel's input region when the panel's size changes
    // late (a screen that changed resolution, e.g. around a game): the bar's right end would
    // stop taking clicks. See panelinputregion.h.
    PanelInputRegion {
        window: root.Window.window
    }

    // The task manager model, for the active window (its app name and menus).
    TaskManager.TasksModel {
        id: tasks
        groupMode: TaskManager.TasksModel.GroupDisabled
        filterByScreen: false
        filterByVirtualDesktop: false
        filterByActivity: false
    }
    // Only for its change signal: never pass this to tasks.data(). It's a plain QModelIndex, which
    // goes stale as soon as the model's rows change, and the model crashes on a stale index (e.g.
    // when Plasma re-evaluates all bindings at startup).
    readonly property var activeTask: tasks.activeTask
    // Bumped when task data changes (e.g. a window publishes its menu after it appears), so the
    // bindings below re-read it.
    property int taskRevision: 0
    Connections {
        target: tasks
        function onDataChanged() {
            root.taskRevision++;
        }
        function onRowsInserted() {
            root.taskRevision++;
        }
        function onRowsRemoved() {
            root.taskRevision++;
        }
        function onLayoutChanged() {
            root.taskRevision++;
        }
        function onModelReset() {
            root.taskRevision++;
        }
    }
    function activeData(role) {
        void root.taskRevision;
        // A fresh index from the model each time.
        const index = tasks.activeTask;
        return index.valid ? tasks.data(index, role) : undefined;
    }
    readonly property string activeAppName: activeData(TaskManager.AbstractTasksModel.AppName) || activeData(Qt.DisplayRole) || ""
    readonly property string activeMenuService: activeData(TaskManager.AbstractTasksModel.ApplicationMenuServiceName) || ""
    readonly property string activeMenuPath: activeData(TaskManager.AbstractTasksModel.ApplicationMenuObjectPath) || ""

    // The shadow behind the bar, as on macOS 26: black at about 24 % at the top edge, nearly flat
    // over the bar, then easing out to nothing at about 2.2 times the bar's height (measured from
    // a macOS screenshot over its wallpaper). It reaches below the bar, so it's its own surface
    // on the bottom layer: above the wallpaper, under every window, and it takes no input. The
    // bar itself draws no background.
    Window {
        id: barShadow
        // The bar's own screen (Screen.name is the screen of the window this item is in).
        screen: Qt.application.screens.find(s => s.name === root.Screen.name) ?? null
        visible: screen !== null && root.height > 0
        width: screen ? screen.width : 1
        height: Math.max(1, Math.round(root.height * 2.2))
        color: "transparent"
        flags: Qt.FramelessWindowHint | Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus

        // KWin makes a layer-shell surface's window type from its scope, and an unknown scope is
        // a Normal window, which other windows snap to (to the shadow's bottom edge). A Dock is
        // never a snap target, so windows only snap to the bar itself (the work area's edge).
        LayerShell.Window.scope: "dock"
        LayerShell.Window.layer: LayerShell.Window.LayerBottom
        LayerShell.Window.anchors: LayerShell.Window.AnchorTop | LayerShell.Window.AnchorLeft | LayerShell.Window.AnchorRight
        LayerShell.Window.exclusionZone: -1
        LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityNone

        Rectangle {
            anchors.fill: parent
            // Positions are fractions of 2.2 bar heights: 0.4, 0.7, 1.0, 1.3, 1.6 and 1.9 bars.
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(0, 0, 0, 0.245) }
                GradientStop { position: 0.182; color: Qt.rgba(0, 0, 0, 0.23) }
                GradientStop { position: 0.318; color: Qt.rgba(0, 0, 0, 0.205) }
                GradientStop { position: 0.455; color: Qt.rgba(0, 0, 0, 0.165) }
                GradientStop { position: 0.591; color: Qt.rgba(0, 0, 0, 0.115) }
                GradientStop { position: 0.727; color: Qt.rgba(0, 0, 0, 0.06) }
                GradientStop { position: 0.864; color: Qt.rgba(0, 0, 0, 0.025) }
                GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, 0) }
            }
        }
    }

    Item {
        id: content
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10

        // A soft shadow keeps white text readable on light wallpapers.
        layer.enabled: true
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Qt.rgba(0, 0, 0, 0.45)
            shadowBlur: 0.3
            shadowVerticalOffset: 0.5
            shadowHorizontalOffset: 0
        }

        AppMenuBar {
            id: appMenuBar
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            height: parent.height
            bar: root
        }

        RowLayout {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            height: parent.height
            spacing: 2

            StatusArea {
                Layout.fillHeight: true
                bar: root
            }
            Clock {
                Layout.fillHeight: true
                bar: root
            }
        }
    }
}
