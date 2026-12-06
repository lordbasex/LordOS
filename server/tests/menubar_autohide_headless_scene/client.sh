#!/bin/sh
# client.sh — started by tests/app_scene_headless.sh menubar_autohide_headless_scene once the headless server's socket is
# there: one Wayland window that draws its own frame (build/deco-client csd), like a browser with its tabs at the top.
[ -x build/deco-client ] || { echo "skipped: needs build/deco-client (make build/deco-client)"; exit 0; }
exec build/deco-client csd 150
