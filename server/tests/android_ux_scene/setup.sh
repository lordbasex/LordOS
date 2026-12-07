#!/bin/sh
# setup.sh HOME — tests/app_scene_headless.sh android_ux_scene: made-up Android apps in the private home, as LordOS-bridge's
# lord-droid-wm leaves them (one waydroid.<package>.desktop each, Categories=X-LordOS-Android, a checked PNG in
# ~/.local/share/lordos/android/icons/). The pictures are original test art (icons/), not any app's logo.
H=${1:?usage: setup.sh HOME}
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$H/.local/share/applications" "$H/.local/share/lordos/android/icons" || exit 1
cp "$here"/icons/*.png "$H/.local/share/lordos/android/icons/" || exit 1
entry() {   # package name icon
    cat >"$H/.local/share/applications/waydroid.$1.desktop" <<EOD
[Desktop Entry]
Type=Application
Version=1.5
Name=$2
Exec=true
Icon=$H/.local/share/lordos/android/icons/$3.png
Categories=X-LordOS-Android;
StartupWMClass=waydroid.$1
X-LordOS-Android=$1
EOD
}
entry org.example.melody Melody music
entry org.example.clipper Clipper video
entry org.example.parley Parley chat
entry org.example.waypoint Waypoint maps
entry org.example.jotter Jotter notes
entry org.example.catalog Catalog store
