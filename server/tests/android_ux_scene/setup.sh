#!/bin/sh
# setup.sh HOME — tests/app_scene_headless.sh android_ux_scene: made-up Android apps in the private home, as LordOS-bridge's
# lord-droid-wm leaves them (one waydroid.<package>.desktop each, Categories=X-LordOS-Android, a checked PNG in
# ~/.local/share/lordos/android/icons/<package>.png, 256 x 256 8-bit RGBA as LordOSIconExport makes them). The pictures are
# original test art (icons/), not any app's logo. org.example.broken's icon passes the structural check (256 x 256 RGBA,
# IHDR, IDAT, IEND) but its IDAT isn't zlib: lord-media's re-encode fails and the app must show the generic icon.
H=${1:?usage: setup.sh HOME}
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$H/.local/share/applications" "$H/.local/share/lordos/android/icons" || exit 1
cp "$here"/icons/*.png "$H/.local/share/lordos/android/icons/" || exit 1
entry() {   # package name
    cat >"$H/.local/share/applications/waydroid.$1.desktop" <<EOD
[Desktop Entry]
Type=Application
Version=1.5
Name=$2
Exec=true
Icon=$H/.local/share/lordos/android/icons/$1.png
Categories=X-LordOS-Android;
StartupWMClass=waydroid.$1
X-LordOS-Android=$1
EOD
}
entry org.example.melody Melody
entry org.example.clipper Clipper
entry org.example.parley Parley
entry org.example.waypoint Waypoint
entry org.example.jotter Jotter
entry org.example.catalog Catalog
entry org.example.broken Broken
