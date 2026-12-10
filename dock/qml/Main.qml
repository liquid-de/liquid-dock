// SPDX-License-Identifier: GPL-2.0-or-later
// The dock: pinned apps and running apps from Plasma's task manager, a divider, then
// Downloads and Trash. A layer-shell surface anchored to the bottom edge. The glass behind
// it is drawn by the liquidglass KWin effect.
import QtCore
import QtQuick
import QtQuick.Window
import org.kde.layershell 1.0 as LayerShell
import org.kde.taskmanager as TaskManager
import org.kde.liquiddock

Window {
    id: window

    title: "Liquid Dock"
    width: wantedWidth
    height: wantedHeight
    readonly property int wantedWidth: Math.ceil(content.rowWidth + 2 * content.padding)
    readonly property int wantedHeight: content.headroom + content.iconSize + 2 * content.padding
    // After several quick resizes (icons shrinking to fit as apps appear), KWin can configure the
    // window with an older size. The bindings don't re-run for that, so ask for the right size again.
    onWidthChanged: if (width !== wantedWidth) Qt.callLater(() => { if (width !== wantedWidth) width = Qt.binding(() => wantedWidth); })
    onHeightChanged: if (height !== wantedHeight) Qt.callLater(() => { if (height !== wantedHeight) height = Qt.binding(() => wantedHeight); })
    // Shown once the layer-shell margins are set (see Component.onCompleted).
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint

    // Scope "dock" makes KWin treat this as a Dock window (the liquidglass effect matches it);
    // exclusionZone -1 lets other windows overlap it, so the effect can hide it.
    LayerShell.Window.scope: "dock"
    LayerShell.Window.anchors: LayerShell.Window.AnchorBottom
    LayerShell.Window.layer: LayerShell.Window.LayerTop
    LayerShell.Window.exclusionZone: -1
    // Like Plasma's panels, clicking the dock never takes focus from the active window; otherwise
    // clicking a focused app's icon couldn't tell it was focused (and minimize it).
    LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityNone

    Component.onCompleted: {
        DockBackend.setLayerMargins(window, 0, 0, 0, content.edgeGap);
        visible = true;
    }

    // Clicks in the empty headroom above the glass go to the windows behind the dock, except
    // while the pointer is on the dock (magnified icons reach up into it).
    readonly property rect inputRect: content.hoverStrength > 0 || content.menuOpen
        ? Qt.rect(0, 0, 0, 0)
        : Qt.rect(0, content.headroom, width, height - content.headroom)
    onInputRectChanged: DockBackend.setInputRect(window, inputRect)

    // Pinned apps, kept between runs (~/.config/liquid-dock/liquid-dock.conf).
    Settings {
        id: settings
        category: "Dock"
        property var launchers: [
            "applications:org.kde.scouter.desktop",
            "applications:org.kde.liquidsettings.desktop",
            "applications:org.kde.konsole.desktop",
            "applications:firefox.desktop",
        ]
    }

    // Plasma's task manager model: launchers and windows, grouped per app. A running pinned app
    // takes its launcher's place; unpinned running apps follow the pinned ones.
    TaskManager.TasksModel {
        id: tasksModel
        groupMode: TaskManager.TasksModel.GroupApplications
        groupInline: false
        sortMode: TaskManager.TasksModel.SortManual
        separateLaunchers: false
        launchInPlace: true
        filterByVirtualDesktop: false
        filterByActivity: false
        filterByScreen: false

        Component.onCompleted: launcherList = settings.launchers
        onLauncherListChanged: settings.launchers = launcherList
    }

    // The windows behind a dock icon: the children of a grouped app, or the task itself.
    // Each entry: { row, childRow, title, active, minimized, lastActivated }.
    function windowsOf(row) {
        const roles = TaskManager.AbstractTasksModel;
        const parent = tasksModel.makeModelIndex(row);
        const describe = (childRow) => {
            const index = tasksModel.makeModelIndex(row, childRow);
            const last = tasksModel.data(index, roles.LastActivated);
            return {
                row: row,
                childRow: childRow,
                title: tasksModel.data(index, Qt.DisplayRole) || "",
                active: tasksModel.data(index, roles.IsActive) === true,
                minimized: tasksModel.data(index, roles.IsMinimized) === true,
                lastActivated: last ? new Date(last).getTime() || 0 : 0,
            };
        };
        if (tasksModel.data(parent, roles.IsGroupParent) === true) {
            const result = [];
            const count = tasksModel.rowCount(parent);
            for (let i = 0; i < count; ++i)
                result.push(describe(i));
            return result;
        }
        return tasksModel.data(parent, roles.IsWindow) === true ? [describe(-1)] : [];
    }

    // Clicking an app's icon. If one of its windows is focused, the app is minimized (all its
    // windows, like Plasma's taskbar). Otherwise its windows come forward; launchers launch.
    function activateTask(row) {
        const windows = windowsOf(row);
        if (windows.some(w => w.active)) {
            for (const w of windows) {
                if (!w.minimized)
                    tasksModel.requestToggleMinimized(tasksModel.makeModelIndex(w.row, w.childRow));
            }
            return;
        }
        raiseTask(row);
    }

    // Brings all of an app's windows forward, minimized ones included, with the one used last
    // on top and focused. Plasma's model ignores activating a whole group, so the windows are
    // activated one by one, oldest first. For a launcher this launches the app.
    function raiseTask(row) {
        const windows = windowsOf(row);
        if (windows.length <= 1) {
            tasksModel.requestActivate(tasksModel.makeModelIndex(row));
            return;
        }
        windows.sort((a, b) => a.lastActivated - b.lastActivated);
        for (const w of windows)
            tasksModel.requestActivate(tasksModel.makeModelIndex(w.row, w.childRow));
    }

    Item {
        id: content
        anchors.fill: parent

        readonly property int appCount: tasksModel.count
        readonly property var places: [
            { name: "Downloads", icon: "folder-download",
              url: StandardPaths.writableLocation(StandardPaths.DownloadLocation) },
            { name: "Trash", icon: "user-trash", url: "trash:/" },
        ]
        readonly property int slotCount: appCount + places.length

        // Space between the dock and the screen edge: a layer-shell margin.
        readonly property int edgeGap: 10

        // Magnification and bounce rise above the glass into `headroom` (ShapeInsetTop in kwinrc).
        // These stay the same at any icon size, so the headroom always matches the effect, and a
        // magnified icon is as big as on a full-size dock (as on macOS).
        readonly property int magnifyRoom: 50
        readonly property int bounceHeight: 30
        readonly property int headroom: magnifyRoom + bounceHeight
        // Magnification widens the dock by about this much at most (the cos² bumps of the icons
        // near the pointer add up to magnifyRoom * reach / pitch).
        readonly property real magnifyWidth: magnifyRoom * 2.6 * 64 / (64 + 10)

        // Full-size icons (Liquid Settings → Desktop & Dock → Size, 64 by default), shrunk
        // when they wouldn't fit the screen's width (as on macOS). Padding, gaps and the
        // divider scale with them, so the dock's height follows the icon size.
        // Theme icons fill about 87.5% of their square (WhiteSur's grid, and LiquidGlass pads its
        // icons to match), so with these the visible padding and gaps are about a third of an
        // icon's width, like the macOS 26 dock.
        readonly property real screenWidth: window.screen ? window.screen.width : 1920
        readonly property real unit: DockBackend.iconSize / 64
        readonly property real fit: {
            const full = (slotCount * (64 + 10) + 18 + 2 * 13) * unit;
            const room = screenWidth - 2 * edgeGap - magnifyWidth;
            return Math.max(0.35, Math.min(1, room / full));
        }
        readonly property int iconSize: Math.floor(64 * unit * fit)
        readonly property int padding: Math.round(13 * unit * fit)
        readonly property int gap: Math.round(10 * unit * fit)
        readonly property int dividerWidth: Math.round(18 * unit * fit)

        readonly property real maxScale: 1 + (magnifyRoom - 2) / iconSize
        readonly property real reach: iconSize * 2.6

        readonly property bool menuOpen: DockBackend.menuOpen

        // Row width without magnification, and each icon's centre in that layout. Magnification
        // is computed against these fixed positions so icons don't chase the pointer.
        readonly property real baseRowWidth: slotCount * iconSize + slotCount * gap + dividerWidth
        readonly property real rowWidth: row.width
        function baseCenter(slot) {
            const before = slot < appCount ? slot : slot + 1; // the divider is one extra item
            const dividerOffset = slot < appCount ? 0 : dividerWidth - iconSize;
            return before * (iconSize + gap) + dividerOffset + iconSize / 2;
        }

        property real pointerX: -10000
        property real hoverStrength: 0
        Behavior on hoverStrength {
            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
        }

        // Window x to the unmagnified layout of baseCenter(), and the slot nearest to it
        // (apps only, or any slot including the places). -1 if too far from every icon.
        function toBase(windowX) {
            return windowX - (window.width - baseRowWidth) / 2;
        }
        function nearestSlot(baseX, appsOnly) {
            const count = appsOnly ? appCount : slotCount;
            let best = -1;
            let bestDistance = (iconSize + gap) / 2;
            for (let s = 0; s < count; ++s) {
                const d = Math.abs(baseX - baseCenter(s));
                if (d <= bestDistance || appsOnly && best < 0) {
                    best = s;
                    bestDistance = d;
                }
            }
            return best;
        }

        // Reordering by dragging an app icon: the model is reordered live as the pointer passes
        // other icons, and the new order is saved when the drag ends.
        property int dragRow: -1
        function dragTo(windowX) {
            if (dragRow < 0)
                return;
            pointerX = toBase(windowX);
            const target = nearestSlot(pointerX, true);
            if (target >= 0 && target !== dragRow && tasksModel.move(dragRow, target))
                dragRow = target;
        }

        function magnification(slot) {
            const d = Math.abs(pointerX - baseCenter(slot));
            if (d >= reach)
                return 1;
            const g = Math.cos(d / reach * Math.PI / 2);
            return 1 + (maxScale - 1) * hoverStrength * g * g;
        }

        HoverHandler {
            // Only the glass (plus magnified icons poking above it) counts, not the empty headroom.
            readonly property bool overDock: hovered && !content.menuOpen
                && point.position.y >= content.headroom - content.magnifyRoom * content.hoverStrength
            onPointChanged: {
                if (overDock)
                    content.pointerX = point.position.x - (window.width - content.baseRowWidth) / 2;
            }
            onOverDockChanged: content.hoverStrength = overDock || content.dragRow >= 0 ? 1 : 0
        }

        // Things dragged from Dolphin, the desktop etc.:
        // - app shortcuts (.desktop files) are pinned where they're dropped;
        // - other files: holding one over a running app's icon for a second brings the app
        //   forward, so the file can be dropped into one of its windows, and dropping it on an
        //   app's icon opens it with that app.
        DropArea {
            id: fileDrop
            anchors.fill: parent
            property int slot: -1
            property var launchers: [] // launcher URLs while dragging app shortcuts, else empty

            function isApp(s) {
                return s >= 0 && s < content.appCount;
            }
            // Where a pinned shortcut goes: before the first app icon right of the pointer.
            function insertIndex() {
                let i = 0;
                while (i < content.appCount && content.baseCenter(i) < content.pointerX)
                    ++i;
                return i;
            }
            function update(drag) {
                content.pointerX = content.toBase(drag.x);
                if (launchers.length > 0) {
                    drag.accepted = true;
                    return;
                }
                const s = content.nearestSlot(content.pointerX, false);
                if (s !== slot) {
                    slot = s;
                    springTimer.restart();
                }
                drag.accepted = isApp(slot); // places don't take drops (yet)
            }
            function reset() {
                springTimer.stop();
                slot = -1;
                launchers = [];
                content.hoverStrength = 0;
            }
            function rowOfLauncher(url) {
                for (let r = 0; r < tasksModel.count; ++r) {
                    const u = tasksModel.data(tasksModel.makeModelIndex(r), TaskManager.AbstractTasksModel.LauncherUrlWithoutIcon);
                    if (String(u) === String(url))
                        return r;
                }
                return -1;
            }
            function pin(urls, at) {
                for (const url of urls) {
                    if (tasksModel.launcherPosition(url) >= 0 || !tasksModel.requestAddLauncher(url))
                        continue; // already in the dock
                    const r = rowOfLauncher(url);
                    if (r >= 0) {
                        tasksModel.move(r, r < at ? at - 1 : at);
                        at = (r < at ? at - 1 : at) + 1;
                    }
                }
                tasksModel.syncLaunchers();
            }

            onEntered: (drag) => {
                if (!drag.hasUrls) {
                    drag.accepted = false;
                    return;
                }
                const found = drag.urls.map(u => DockBackend.launcherUrlForDrop(u));
                launchers = found.every(u => String(u) !== "") ? found : [];
                content.hoverStrength = 1; // hover handlers get nothing during a drag
                update(drag);
            }
            onPositionChanged: (drag) => update(drag)
            onExited: reset()
            onDropped: (drop) => {
                const s = slot;
                const shortcuts = launchers;
                const at = insertIndex();
                reset();
                if (shortcuts.length > 0) {
                    pin(shortcuts, at);
                    // Never a move: the source would delete the shortcut.
                    drop.accept(drop.supportedActions & Qt.LinkAction ? Qt.LinkAction : Qt.CopyAction);
                    return;
                }
                if (!isApp(s) || !drop.hasUrls)
                    return;
                const icon = appIcons.itemAt(s);
                if (icon && !icon.running)
                    icon.bounce(2);
                tasksModel.requestOpenUrls(tasksModel.makeModelIndex(s), drop.urls);
                drop.accept(Qt.CopyAction);
            }

            Timer {
                id: springTimer
                interval: 1000
                onTriggered: {
                    const icon = appIcons.itemAt(fileDrop.slot);
                    if (fileDrop.isApp(fileDrop.slot) && icon && icon.running)
                        window.raiseTask(fileDrop.slot);
                }
            }
        }

        Row {
            id: row
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: content.padding
            spacing: content.gap
            // Neighbours slide aside while an icon is dragged. Only then: magnification also
            // moves icons, and that must follow the pointer without lag.
            move: content.dragRow >= 0 ? slide : null
            Transition {
                id: slide
                NumberAnimation { properties: "x"; duration: 160; easing.type: Easing.OutCubic }
            }

            Repeater {
                id: appIcons
                model: tasksModel
                delegate: DockIcon {
                    id: task
                    required property int index
                    required property var model
                    dock: content
                    slot: index
                    iconSource: model.decoration
                    label: model.AppName || model.display || ""
                    running: model.IsLauncher !== true && model.IsStartup !== true
                    demandsAttention: model.IsDemandingAttention === true
                    draggable: true

                    onDragStarted: content.dragRow = index
                    onDragMoved: (sceneX) => content.dragTo(sceneX)
                    onDragFinished: {
                        content.dragRow = -1;
                        tasksModel.syncLaunchers(); // saves the new order of pinned apps
                    }
                    onActivated: {
                        // Launching an app bounces it; clicking a running one focuses or minimizes it.
                        if (!running)
                            bounce(2);
                        window.activateTask(index);
                    }
                    onMenuRequested: (scenePosition) => menu.openFor(task, model, index, scenePosition)

                    // Tell KWin where this app's icon is, so minimizing any of its windows (from
                    // the dock or a title bar) animates into the icon, e.g. with Magic Lamp.
                    // Without it, KWin animates towards the pointer. On Wayland the model takes
                    // the position from this item within the dock's surface, so it has to be
                    // sent again whenever the icon moves in the surface or the surface resizes.
                    // Throttled, since magnification moves icons every frame.
                    function publishGeometry() {
                        if (!running)
                            return;
                        const p = task.mapToGlobal(0, 0);
                        tasksModel.requestPublishDelegateGeometry(tasksModel.makeModelIndex(index),
                                                                  Qt.rect(p.x, p.y, width, height), task);
                    }
                    readonly property var geometryKey: [index, x, width, window.width, running, model.ChildCount]
                    onGeometryKeyChanged: if (!publishTimer.running) publishTimer.start()
                    Component.onCompleted: publishTimer.start()
                    Timer {
                        id: publishTimer
                        interval: 100
                        onTriggered: task.publishGeometry()
                    }
                }
            }

            // Divider between apps and places, with a little extra room each side.
            Item {
                width: content.dividerWidth
                height: content.iconSize
                Rectangle {
                    anchors.centerIn: parent
                    width: 2
                    height: Math.round((content.iconSize + 2 * content.padding) * 0.72)
                    radius: 1
                    color: Qt.rgba(0.55, 0.55, 0.58, 0.55)
                }
            }

            Repeater {
                model: content.places
                delegate: DockIcon {
                    required property int index
                    required property var modelData
                    dock: content
                    slot: content.appCount + index
                    iconSource: modelData.icon
                    label: modelData.name
                    onActivated: {
                        bounce(1);
                        DockBackend.openUrl(modelData.url);
                    }
                }
            }
        }
    }

    // Right-click menu for an app, a mix of the macOS dock menu and Plasma's task manager menu:
    //   the app's windows (active one in bold, minimized ones with a minimize icon)
    //   desktop-file actions (New Private Window, …)
    //   recent files, Forget Recent Files
    //   New Window, Keep in Dock, Edit Application…
    //   Quit
    // Built here, shown by DockBackend as a native QMenu so it looks like every other menu.
    QtObject {
        id: menu

        property int taskIndex: -1
        property var task: null      // the delegate's model object
        property var entries: []
        property var handlers: ({})  // entry id -> function

        function openFor(item, taskModel, index, scenePosition) {
            task = taskModel;
            taskIndex = index;
            rebuild();
            DockBackend.showMenu(item, scenePosition, entries);
        }

        function add(entry, run) {
            if (run) {
                entry.id = String(entries.length);
                handlers[entry.id] = run;
            }
            entry.kind = entry.kind || "action";
            entries.push(entry);
        }

        // A separator between sections, never two in a row or one at the top.
        function addSeparator() {
            if (entries.length > 0 && entries[entries.length - 1].kind !== "separator")
                entries.push({ kind: "separator" });
        }

        function rebuild() {
            entries = [];
            handlers = {};
            const launcherUrl = task.LauncherUrlWithoutIcon;
            const running = task.IsLauncher !== true && task.IsStartup !== true;

            // The app's open windows; picking one brings just that window forward.
            for (const w of window.windowsOf(taskIndex)) {
                add({
                    text: w.title.length > 60 ? w.title.slice(0, 59) + "…" : w.title,
                    bold: w.active,
                    icon: w.minimized ? "window-minimize" : "",
                }, () => tasksModel.requestActivate(tasksModel.makeModelIndex(w.row, w.childRow)));
            }
            addSeparator();

            // Desktop-file actions. Remember whether the app has its own "New Window".
            let hasOwnNewWindow = false;
            for (const entry of DockBackend.jumpListActions(launcherUrl)) {
                if (entry.kind === "separator") {
                    addSeparator();
                    continue;
                }
                if (/new.?window/i.test(entry.actionName) || /^new window$/i.test(entry.text))
                    hasOwnNewWindow = true;
                add({ text: entry.text, icon: entry.icon },
                    () => DockBackend.runJumpListAction(entry.launcherUrl, entry.actionName));
            }

            // Recent files for this app.
            const recent = DockBackend.recentDocuments(launcherUrl);
            if (recent.length > 0)
                addSeparator();
            for (const entry of recent) {
                if (entry.kind === "header") {
                    add({ kind: "header", text: entry.text });
                } else if (entry.kind === "recent") {
                    add({ text: entry.text, icon: entry.icon },
                        () => DockBackend.openRecentDocument(entry.launcherUrl, entry.url, entry.mimeType));
                } else if (entry.kind === "forget") {
                    add({ text: entry.text, icon: entry.icon },
                        () => DockBackend.forgetRecentDocuments(entry.launcherUrl));
                }
            }

            addSeparator();
            if (running && task.CanLaunchNewInstance === true && !hasOwnNewWindow) {
                add({ text: "New Window", icon: "window-new" },
                    () => tasksModel.requestNewInstance(tasksModel.makeModelIndex(taskIndex)));
            }
            const pinned = task.HasLauncher === true;
            add({ text: "Keep in Dock", checkable: true, checked: pinned },
                () => pinned ? tasksModel.requestRemoveLauncher(launcherUrl)
                             : tasksModel.requestAddLauncher(launcherUrl));
            if (DockBackend.canEditApplication(launcherUrl)) {
                add({ text: "Edit Application…", icon: "kmenuedit" },
                    () => DockBackend.editApplication(launcherUrl));
            }
            if (running) {
                addSeparator();
                add({ text: "Quit", icon: "application-exit" },
                    () => tasksModel.requestClose(tasksModel.makeModelIndex(taskIndex)));
            }
            if (entries.length > 0 && entries[entries.length - 1].kind === "separator")
                entries.pop();
        }
    }

    Connections {
        target: DockBackend
        function onMenuTriggered(id) {
            const run = menu.handlers[id];
            if (run)
                run();
        }
    }
}
