// SPDX-License-Identifier: GPL-2.0-or-later
// A macOS-style popover under a bar button. Plasma's Dialog places it under the button and closes
// it when it loses focus, but draws nothing itself: the liquidglass KWin effect draws the panel
// as frosted glass with squircle corners (asked for through the window title), over KWin's blur.
// Without the effect, a plain rounded panel stands in.
import QtQuick
import QtQuick.Layouts
import org.kde.plasma.core as PlasmaCore
import org.kde.liquidshell

PlasmaCore.Dialog {
    id: popup

    // The button it opens from.
    property Item anchorItem
    property int contentWidth: 300
    default property alias content: column.data

    // Continuous-curvature (squircle) corners as on macOS: a superellipse arc (exponent 3) about
    // 1.5 times as long as a circular corner with the same look, so the edge eases into the curve
    // instead of turning at a point. Higher exponents look boxier, not rounder.
    readonly property int radius: 26
    readonly property real squircle: 3
    readonly property int gap: 6 // between the bar and the panel
    readonly property int padding: 10

    // Separate glass tiles with no panel behind them, like macOS 26's Control Center: the
    // liquidglass effect draws each visible GlassTile in the content as its own piece of glass,
    // from shapes this popup puts in its window title (shapes=). Without the effect, the panel
    // and the tiles are drawn as usual.
    property bool tilesOnly: false
    readonly property bool tileGlass: tilesOnly && Appearance.glassAvailable
    property string tileShapes: ""

    function collectTiles(item, out) {
        for (const child of item.children) {
            if (!child.visible) {
                continue;
            }
            if (child.isGlassTile === true) {
                out.push(child);
            } else {
                collectTiles(child, out);
            }
        }
    }
    // The tiles' boxes in window coordinates, "x,y,w,h,r/..." (the effect takes up to 8).
    function updateTileShapes() {
        const tiles = [];
        collectTiles(column, tiles);
        const parts = [];
        for (const tile of tiles.slice(0, 8)) {
            tile.effectGlass = tileGlass;
            const p = tile.mapToItem(popup.mainItem, 0, 0);
            parts.push([p.x, p.y, tile.width, tile.height, tile.radius].map(v => Math.round(v * 10) / 10).join(","));
        }
        const spec = parts.join("/");
        if (spec !== tileShapes) {
            tileShapes = spec;
        }
    }
    // Tiles come and go (a player starts, brightness becomes available) and the layout settles
    // after showing, so check a few times a second while open. Only a change touches the title.
    readonly property Timer tileTimer: Timer {
        interval: 200
        repeat: true
        triggeredOnStart: true
        running: popup.visible && popup.tilesOnly
        onTriggered: popup.updateTileShapes()
    }

    // When it last closed, so the click on its own button that closed it doesn't reopen it.
    property double closedAt: 0

    function toggle() {
        if (visible) {
            visible = false;
        } else if (Date.now() - closedAt > 250) {
            visible = true;
        }
    }

    visualParent: anchorItem
    location: PlasmaCore.Types.TopEdge
    type: PlasmaCore.Dialog.PopupMenu
    flags: Qt.WindowStaysOnTopHint
    hideOnWindowDeactivate: true
    backgroundHints: PlasmaCore.Dialog.NoBackground
    onVisibleChanged: {
        if (!visible) {
            closedAt = Date.now();
        } else {
            Appearance.checkGlass();
        }
    }

    // How the liquidglass effect draws us: the dock's own glass material (lens rim, refraction,
    // tint and highlight, as set for the dock), over the frosted backdrop that WindowBlur asks
    // KWin for. text=light: our text is light (Appearance), so the effect darkens the glass
    // wherever the backdrop would wash it out (a white window behind us), and only there.
    // Clearer than the dock, like macOS 26's Control Center: no tint, more frosting and saturation,
    // so the wallpaper's colour carries through, and the darkening for light text only starts over
    // brighter backdrops (contrast=0.45) than the default.
    // Tiles: the same glass, a touch lighter, with circular corners, and no glass at all until the
    // tiles' places are known (rather than a panel for a moment).
    title: !tileGlass
        ? "liquidglass;material=dock;text=light;contrast=0.45;tint=255,255,255,0;saturation=1.35;blur=8;radius=" + radius + ";squircle=" + squircle + ";insettop=" + gap + ";anim=popup"
        : tileShapes !== ""
        ? "liquidglass;material=dock;text=light;contrast=0.6;tint=10,16,30,90;saturation=1.5;blur=8;squircle=2;sidelight=1;shapes=" + tileShapes + ";anim=popup"
        : "Control Center"

    mainItem: Item {
        width: popup.contentWidth
        height: panel.height + popup.gap

        Rectangle {
            id: panel
            y: popup.gap
            width: parent.width
            height: column.implicitHeight + 2 * popup.padding
            radius: popup.radius
            // Only when the glass effect isn't there.
            color: Appearance.glassAvailable ? "transparent" : Appearance.fallbackFill
            border.width: Appearance.glassAvailable ? 0 : 1
            border.color: Appearance.separator

            ColumnLayout {
                id: column
                anchors.fill: parent
                anchors.margins: popup.padding
                spacing: 0
            }
        }

        Keys.onEscapePressed: popup.visible = false
    }

    // Held in a property: a Dialog's children have to be items.
    readonly property WindowBlur blur: WindowBlur {
        window: popup
        // The effect frosts separate tiles itself.
        enabled: !popup.tileGlass
        rect: Qt.rect(0, popup.gap, popup.contentWidth, panel.height)
        radius: popup.radius
        squircle: popup.squircle
    }
}
