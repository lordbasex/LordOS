#!/bin/sh
# client.sh — started by tests/app_scene_headless.sh fullscreen_linux_headless_scene once the headless server's socket is
# there: a video player's window (build/deco-client fullscreen) that asks for full screen 8 s after it opens, as F11 does.
[ -x build/deco-client ] || { echo "skipped: needs build/deco-client (make build/deco-client)"; exit 0; }
exec build/deco-client fullscreen 150 8
