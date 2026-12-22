#!/bin/sh
# client.sh — started by tests/app_scene_headless.sh dock_click_scene once the headless server's socket is there: one
# Linux window (build/deco-client office: app id libreoffice-writer, a real Wayland client) for Minimize on click (#427).
# The second window deco-client can open (a header bar, after MENU_AT seconds) never comes: 999 is past its 120 s.
[ -x build/deco-client ] || { echo "skipped: needs build/deco-client (make build/deco-client)"; exit 0; }
exec build/deco-client office 120 999
