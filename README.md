# Liquid Shell (KDE)

<img width="2025" height="123" alt="image" src="https://github.com/user-attachments/assets/108038d6-71d1-43d6-99c6-8200363f7c23" />

A macOS-style desktop for KDE Plasma 6 on Wayland: a dock with a "liquid glass" look and a
transparent top bar. Three parts:

- **`effect/`: the `liquidglass` KWin effect.** It draws the glass behind the dock: a mostly
  clear squircle slab whose rim refracts the wallpaper, with a thin specular edge. It also slides
  the dock away while a window overlaps it, and brings it back while the pointer is at the bottom
  screen edge or on the dock. With the dock auto-hiding (`DodgeWindows`), maximizing a window
  is a normal maximize that covers the dock; with auto-hide off, it fills the screen above the
  dock instead, keeping the dock in view and the window's corners and shadow (maximize again to
  go back). Wayland apps can't see what's behind them, so this
  part has to live in the compositor.
- **`dock/`: the dock app (`liquid-dock`, C++ and QML).** It uses Plasma's task manager model,
  so it works with real apps:
  - pinned apps, then running apps that aren't pinned, then Downloads and Trash;
  - click to launch (the icon bounces), to bring the app's windows forward, or, if the app is
    focused, to minimize it;
  - drag icons sideways to reorder them; hold a dragged file over a running app's icon to bring
    it forward, or drop the file on an icon to open it with that app; drop an app shortcut
    (a `.desktop` file, e.g. from the desktop) to pin that app where it's dropped;
  - running-app dots, magnification on hover, the app name as a tooltip;
  - when there are too many icons for the screen's width, they get smaller (magnified icons
    keep their full size);
  - minimized windows go into their app's icon (Magic Lamp and similar effects), also when
    minimized from the title bar;
  - a right-click menu: the app's windows, its desktop actions (New Private Window, …), recent
    files with Forget Recent Files, New Window, Keep in Dock, Edit Application… and Quit.
- **`topbar/`: the top bar (a Plasma panel, QML and C++).** The panel's containment is ours, so
  Plasma draws no panel background: the bar is clear, with white text and icons, over a shadow
  like macOS 26's (black at about 24 % at the top edge, easing out to nothing at about twice the
  bar's height, on the wallpaper only: it's a click-through surface under every window), and
  windows still stop below it like under any panel. On it:
  - the distribution's logo menu: About This PC, your favourite apps, an Applications submenu
    with every app by category (right-click an app to add it to or remove it from Favorites;
    they're kept in `~/.config/liquidshellrc`), System Settings…, App Store…, Sleep, Restart…,
    Shut Down…, Lock Screen, Log Out…. The Meta (Windows) key and Alt+F1 open it, as they would Plasma's launcher. A Kickoff or
    other launcher widget in a panel takes those keys instead, so remove it. Over a fullscreen
    window (a game), Meta also unfocuses it, so the bar and the dock show over it until you click
    back into it;
  - the active app's name (none on the desktop) and its menus (File, Edit, …), read over D-Bus like Plasma's Global
    Menu; slide across the bar to switch menus, or use the arrow keys;
  - other apps' tray icons (Discord, Steam, …: StatusNotifierItems), drawn white like ours, with
    their menus in our popups (click; middle-click activates the app). Colour icons, idle apps,
    which button opens the menu, and per-app hiding and order are set in Liquid Settings'
    Tray Icons page (`[Tray]` in `~/.config/liquidshellrc`, followed live);
  - status icons with popups: system updates from cachy-update/arch-update (a dot when some are waiting, with
    Update Now; the bar also checks hourly), Bluetooth, sound (volume, output device) and network (Wi-Fi
    networks or Ethernet);
  - the battery: a symbol whose fill follows the charge, and a popup with the charge, time left,
    power draw and battery health, and the power mode (Power Saver, Balanced, Performance) from
    power-profiles-daemon. Shown by default only on machines with a battery; on others, turning
    it on shows a bolt with just the power mode. Liquid Settings' Tray Icons page turns it and the
    percentage beside it on or off (`ShowBattery`, `ShowBatteryPercentage` in `[Tray]`);
  - TideDrop, when [tidedropd](https://github.com/liquid-de/tidedrop) is installed: a clipboard
    shared with your other devices (including an iPhone), end-to-end encrypted through your own
    server. The droplet's popup has the Sync switch, recent items (click to copy), transfers,
    your devices with Add Device (a QR code) and Remove, and Send Files…; drop files on the
    droplet to send them. Its settings are in Liquid Settings → TideDrop;
  - the Control Center: network, Bluetooth and Do Not Disturb toggles, display brightness,
    volume, and what's playing. Switches that are on and the sliders' fill use the accent colour
    of your colour scheme (System Settings → Colors & Themes), and follow it when it changes;
  - the clock; clicking it opens Notification Center (notification history and a calendar, with
    today's Google Calendar events, or the next ones, when [liquid-widgets](https://github.com/liquid-de/liquid-widgets) is installed);
  - notifications: Plasma's own Notifications widget, which the bar adds to itself and keeps
    hidden. Its popups show at the top right as usual;
  - the clipboard manager: Plasma's own Clipboard widget (Klipper), which the bar also adds to
    itself and keeps hidden, since it normally lives in the system tray the bar replaces. It
    keeps what you copied after the app you copied from closes, and Meta+V shows the clipboard
    history.

  The bar is styled for dark mode only. Its popups are liquid glass with continuous-curvature (squircle) corners, more
  frosted than the dock, and fade and drop in; without the effect they get a plain dark
  background. App menus use your widget style.

Built and tested against KWin 6.8.3 / Qt 6.12.

## Install

```sh
cmake -B build -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
sudo cmake --install build
```

Then load the effect into the running KWin and start the dock:

```sh
qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.loadEffect liquidglass
liquid-dock &
```

To start the dock at login:

```sh
cp /usr/share/applications/org.kde.liquiddock.desktop ~/.config/autostart/
```

The effect is enabled by default once installed and only applies to `liquid-dock`'s window and
windows that ask for glass in their title (the top bar's popups), so it needs no configuration.
After reinstalling it, log out and back in so KWin loads the new version. Only one dock runs per session; launching it again does nothing.

To use the top bar, restart Plasma so it finds the new panel
(`systemctl --user restart plasma-plasmashell`), then right-click the desktop → **Add Panel →
Liquid Shell Top Bar**. Then remove your old top panel. The bar turns on Plasma's app-menu export
(`[Appmenu Style] Style=Widget` in `kdeglobals`) the first time it runs; apps started before
that show their menus after a restart.

**After every KWin update, rebuild and reinstall the effect.** KWin's effect API isn't stable,
and KWin won't load an effect built for another version (the dock then has no glass).

## Remove

```sh
rm ~/.config/autostart/org.kde.liquiddock.desktop
pkill -x liquid-dock
qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect liquidglass
sudo xargs rm < build/install_manifest.txt
```

Pinned apps are kept in `~/.config/liquid-dock/liquid-dock.conf` (`[Dock] launchers=`).
Without that file the dock pins Scouter, Liquid Settings, Konsole and Firefox.
The dock's size is set in Liquid Settings → Desktop & Dock → Size (`[Dock] IconSize=` in
`~/.config/liquidshellrc`, 32–128 px icons, 64 by default); the dock follows it live.

## Try it in a nested session first

```sh
./demo/run.sh
```

This opens a nested KWin in a window, with the effect loaded from `build/` (nothing installed),
a wallpaper and the dock. With `LIQUIDSHELL_PLASMA=1` it also runs a `plasmashell` with only
the top bar, loaded from `build/`. It has its own D-Bus session and config directory
(`demo/state/config`), so apps launched from the dock open inside the demo. App data
(`~/.local/share`) is shared with your session. `DEMO_WIDTH` / `DEMO_HEIGHT` set the screen
size; delete `demo/state/` to reset it.

## Effect settings

Optional, in `~/.config/kwinrc`, group `[Effect-liquidglass]`. Reload with
`qdbus6 org.kde.KWin /KWin reconfigure`.

| Key | Default | Meaning |
|---|---|---|
| `MatchDockClass` | `liquid-dock` | Dock-type (layer-shell) windows whose class contains this get glass |
| `MatchCaption` | *(empty)* | …or windows with exactly this title |
| `MatchClass` | *(empty)* | …or any window whose class contains this |
| `CornerRadius` | 30 | Corner size in px (≤0 = pill); 30 suits the default 64 px icons, scale it with `IconSize` |
| `Squircle` | 2 | Corner superellipse exponent (2 = circular, higher = boxier) |
| `BezelWidth` | 16 | Width of the refracting rim in px |
| `Refraction` | 16 | Max displacement at the rim in px; as large as `BezelWidth`, the rim stretches the backdrop just inside the edge (lines crossing the edge bend), like macOS |
| `Aberration` | 0.05 | Colour fringing in the rim (0 = off) |
| `BlurRadius` | 4 | Frosting (blur of the backdrop) in px |
| `Saturation` | 1.1 | Backdrop saturation |
| `Tint` | `126,136,165,90` | Tint colour, alpha = strength (a cool grey that lifts dark backdrops and calms light ones, like macOS) |
| `Highlight` | 1 | Edge strength: a bright hairline and glow on the top and bottom edges, a dark hairline on the sides (1 = macOS 26 dock) |
| `ShapeInsetTop` | 80 | Top strip of the window that isn't glass (room for magnified and bouncing icons) |
| `ShapeInsetBottom` | 0 | Bottom strip of the window that isn't glass |
| `DodgeWindows` | true | Hide the dock while a normal window overlaps it (off: it still hides behind a fullscreen or maximized window) |
| `DodgeIgnore` | *(empty)* | Window titles that never hide the dock |
| `HideDuration` | 280 | Hide/show animation length in ms |
| `RevealOnEdge` | true | Pointer at the bottom screen edge shows a hidden dock until the pointer leaves it |
| `RevealHideDelay` | 400 | How long after the pointer leaves a revealed dock it hides again, in ms |
| `FillOnMaximize` | true | With `DodgeWindows` off, maximizing a window fills the area above the dock instead (with it on, maximize is always a real one). A window that opens maximized, or at about the filled size (an app reopening after it was closed filled), opens filled |
| `FillGap` | 0 | Space between a filled window and the dock, in px |
| `FillAnimationDuration` | 150 | Length of the fill animation in ms (0 = none) |
| `PopupAnimationDuration` | 200 | Open/close animation of glass popups, in ms |
| `NotificationAnimationDuration` | 420 | Slide animation of glass notification windows, in ms |
| `MatchRoundedCorners` | true | With the Rounded Corners effect (shapecorners) loaded, give KWin's blur behind windows the same corners, so it doesn't show square corners outside them |

`ShapeInsetTop` must match the dock's `headroom` in `dock/qml/Main.qml`.

Other windows can ask for glass with their title, so each can have its own look:
`liquidglass;radius=18;squircle=4;bezel=10;refraction=5;aberration=0.03;blur=1.5;saturation=1.6;highlight=0.4;insettop=6;tint=28,28,30,120;anim=popup`.
Keys left out get popup-style defaults; `anim` is `popup` or `notification`. `material=dock`
starts from the dock's glass as configured above (keys after it still override). `text=light` or
`text=dark` says what colour the window's text is: wherever the backdrop would wash it out (a
white window behind light text), the glass is frosted and darkened (or lightened) just enough,
and left alone elsewhere. `contrast=0..1` moves that limit: the brightest the glass may get
behind light text (default 0.25), or the darkest behind dark text (default 0.80). The top bar's
popups use `liquidglass;material=dock;text=light;...`. `sidelight=0..1`: the side edges are a dark
hairline (0, as on the dock) or lit like the top and bottom (1). `shapes=x,y,w,h,r/x,y,w,h,r/...`
(window-local px, `r` < 0 for fully round, at most 8) makes the glass those boxes instead of the
window, each with its own edge, and leaves the rest of the window clear: the Control Center's
tiles float as separate pieces of glass, with no panel behind them. Anything after the first space
is ignored.
Ask KWin's blur for the same window too (`KWindowEffects::enableBlurBehind`) for a frosted
backdrop: the glass is drawn over it.

## Files

| Path | What |
|---|---|
| `effect/` | The KWin effect (C++ and GLSL), modelled on KWin's blur effect |
| `dock/main.cpp` | App setup, one instance per Wayland display |
| `dock/dockbackend.*` | Desktop actions, recent files, opening URLs, layer-shell margins and input region |
| `dock/qml/Main.qml` | Dock window, task model, layout, magnification, click handling, menu |
| `dock/qml/DockIcon.qml` | One icon: magnification, bounce, running dot, tooltip |
| `topbar/main.qml` | The bar: its shadow, active window, Do Not Disturb, layout |
| `topbar/AppMenuBar.qml` | Logo menu, app name, app menu buttons |
| `topbar/*Button.qml` | Status icons, Control Center and their popups |
| `topbar/Clock.qml` | Clock, Notification Center and calendar |
| `topbar/CalendarEvents.qml` | Google Calendar events under the calendar (needs liquid-widgets' `org.kde.liquidcalendar`) |
| `topbar/NotificationCard.qml` | One notification in Notification Center |
| `topbar/Popup*.qml` | Popup window and its controls (switch, slider, rows) |
| `topbar/GlassTile.qml` | A glass tile (Control Center, notifications); real glass in a tiles-only popup |
| `topbar/plugin/` | C++ for the bar: app menus over D-Bus (`appmenu`), apps and favorites (`applications`), colours and glass check (`appearance`), updates, blur, system actions |
| `topbar/launcher/` | Hidden widget the bar adds to itself so the Meta key opens the logo menu |
| `topbar/icons/` | The bar's symbols |
| `topbar/layout-template/` | The Add Panel entry |
| `demo/` | Nested test session |

## Known limitations

- A Plasma panel on the bottom edge sits under the dock. Move it, or set it to auto-hide.
- Gwenview Importer's desktop file claims Gwenview's windows (`StartupWMClass=gwenview`), so a
  running Gwenview can show up as the importer. The demo works around it with a private copy of
  that file; on your desktop, a copy without the `StartupWMClass` line in
  `~/.local/share/applications/` does the same.
- The dock is on one screen only (the one KWin picks for it).
- The dock resizes its window while magnifying. If that shows jitter, the fix is a fixed-size
  window that tells the effect the glass width another way.
- Glass is skipped while the window is being scaled (open/close animations, overview).
- Dodging is done by the compositor: the dock app isn't told it was hidden.
- Colours are clamped to SDR.
- Top bar: apps that don't export their menus over D-Bus (most GTK, Electron and Firefox on
  Wayland) show only their name. Electron apps (GitHub Desktop, VS Code, ...) export their menu
  only when they run under Xwayland, so run that app with `--ozone-platform=x11`, e.g. for
  GitHub Desktop:

  ```bash
  sed 's|^Exec=/usr/bin/github-desktop|Exec=/usr/bin/github-desktop --ozone-platform=x11|' \
      /usr/share/applications/github-desktop.desktop > ~/.local/share/applications/github-desktop.desktop
  ```

  It has to be started after the top bar (the bar is what makes the menu service run). For a
  sharp window with fractional scaling, set System Settings → Display & Monitor → Legacy
  Applications (X11) to "Apply scaling themselves".
- Top bar: Plasma's network, sound, Bluetooth, brightness, media and notification modules
  aren't stable APIs, so a Plasma update can break a popup. Check after Plasma updates.
