#!/bin/sh
# client.sh — started by tests/app_scene_headless.sh window_corners_scene once the headless server's socket is there:
# one Wayland window that draws its own frame (build/deco-client csd), as Chrome with its tabs in the title bar does.
[ -x build/deco-client ] || { echo "skipped: needs build/deco-client (make build/deco-client)"; exit 0; }
exec build/deco-client csd 150
