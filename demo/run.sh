#!/usr/bin/env bash
# Start the Liquid Dock demo in a nested KWin (a window on your desktop).
#
# Everything is isolated from your real session:
#  - its own D-Bus session bus, so apps launched from the dock open inside the demo
#    instead of reusing an instance already running on your desktop;
#  - its own config directory (demo/state/config), so KWin settings and the apps'
#    settings don't touch yours;
#  - the liquidglass effect is loaded from build/ without installing it.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(dirname "$here")"

if [[ ! -f "$root/build/plugins/kwin/effects/plugins/liquidglass.so" || ! -x "$root/build/bin/liquid-dock" ]]; then
    echo "Build first: cmake -B build && cmake --build build" >&2
    exit 1
fi

export XDG_CONFIG_HOME="$here/state/config"
# And its own state directory: the activity manager the demo's Plasma starts on its own bus
# makes a new activity and saves it as current in $XDG_STATE_HOME. In the real one, your session's
# activity manager would then find no current activity at the next login, and Plasma would have
# no desktop (wallpaper changes do nothing).
export XDG_STATE_HOME="$here/state/state"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_STATE_HOME"
cp "$here/kwinrc" "$XDG_CONFIG_HOME/kwinrc"

# Desktop-file fixes for the task manager's app matching, visible only inside the demo.
# Gwenview Importer declares StartupWMClass=gwenview, which makes Gwenview's own windows
# match the importer instead of Gwenview. A copy without that line takes priority.
share="$here/state/share"
mkdir -p "$share/applications"
importer=/usr/share/applications/org.kde.gwenview_importer.desktop
if [[ -f "$importer" ]]; then
    grep -v '^StartupWMClass=' "$importer" > "$share/applications/org.kde.gwenview_importer.desktop"
fi
export XDG_DATA_DIRS="$share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"

# Only KWin should see the build directory; session.sh restores the original value for apps.
export LIQUIDDOCK_ORIG_QT_PLUGIN_PATH="${QT_PLUGIN_PATH-}"
plugin_path="$root/build/plugins:${QT_PLUGIN_PATH:-/usr/lib/qt6/plugins}"

exec dbus-run-session -- env QT_PLUGIN_PATH="$plugin_path" \
    kwin_wayland --socket liquid-dock-demo --no-lockscreen --xwayland \
    --width "${DEMO_WIDTH:-1400}" --height "${DEMO_HEIGHT:-900}" \
    "$here/session.sh"
