#!/bin/sh
# client.sh RUNTIME — started by tests/app_scene_headless.sh mac_wifi_scene: presses the mouse where driver.js asks, with
# build/lord-server-test's hooks (SCENE_SERVER=build/lord-server-test SCENE_ARGS=--test-hooks); without them it does nothing
# and driver.js leaves those steps out.
[ -S "$1/lordos-test-hooks.sock" ] || exit 0
exec python3 -I tests/mac_wifi_scene/press.py "$1"
