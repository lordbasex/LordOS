#!/bin/sh
# setup.sh HOME — tests/app_scene_headless.sh android_store_scene: the private home of the Store's Android section scene.
# Parley and Stuck are Android apps the Store installed (its launcher entry as lord-droid-wm writes it, with a checked PNG); the
# catalog's pictures (made-up icons and screenshots, original test art from android_ux_scene/icons) sit where
# lord-server's store cache would keep the verified files. Nothing real is installed or fetched.
H=${1:?usage: setup.sh HOME}
here=$(cd "$(dirname "$0")" && pwd)
icons="$here/../android_ux_scene/icons"
mkdir -p "$H/.local/share/applications" "$H/.local/share/lordos/android/icons" "$H/.local/share/lordos/android/store/cache" || exit 1
cp "$icons"/*.png "$H/.local/share/lordos/android/icons/" || exit 1
cp "$icons"/*.png "$H/.local/share/lordos/android/store/cache/" || exit 1
entry() {   # package name
    cat >"$H/.local/share/applications/waydroid.$1.desktop" <<EOD
[Desktop Entry]
Type=Application
Version=1.5
Name=$2
Comment=Android app ($1)
Exec=true
Icon=$H/.local/share/lordos/android/icons/$1.png
Categories=X-LordOS-Android;
StartupWMClass=waydroid.$1
X-LordOS-Android=$1
EOD
}
entry org.example.parley Parley
# Stuck: installed by the Store, but Android refuses to remove it (pre.js answers android.removeFailed)
entry org.example.stuck Stuck
