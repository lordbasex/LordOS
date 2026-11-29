#!/bin/sh
# client.sh — started by tests/app_scene_headless.sh linux_window_menu_scene once the headless server's socket is there:
# an office suite's window with the theme's frame and its own menu bar (build/deco-client office: app id
# libreoffice-writer, as LibreOffice), and at 40 s a window with its own title bar (a GNOME header bar) that asks for the
# window menu at a point of its bar (xdg_toplevel.show_window_menu).
[ -x build/deco-client ] || { echo "skipped: needs build/deco-client (make build/deco-client)"; exit 0; }
exec build/deco-client office 150 40
