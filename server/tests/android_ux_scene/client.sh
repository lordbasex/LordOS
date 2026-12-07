#!/bin/sh
# client.sh RUNTIME — started by tests/app_scene_headless.sh android_ux_scene once the Wayland socket is there: an
# "Android app" window as Android's composer names it (app id waydroid.org.example.melody, title "Waydroid"), mapped when
# driver.js writes ~/android-map (while the loading window waits for it).
[ -x build/deco-client ] || { echo "skipped: needs build/deco-client (make build/deco-client)"; exit 0; }
H="$1/home"
exec build/deco-client appid waydroid.org.example.melody Waydroid "$H/android-map" 120
