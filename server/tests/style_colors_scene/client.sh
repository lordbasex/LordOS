#!/bin/sh
# client.sh — started by tests/app_scene_headless.sh style_colors_scene once the headless server's socket is there: two
# Linux (Wayland) windows, one framed by the theme (app id org.lordos.SceneSsd) and one that draws its own frame (csd),
# so the accent border is checked on both (GitHub #481).
[ -x build/deco-client ] || { echo "skipped: needs build/deco-client (make build/deco-client)"; exit 0; }
build/deco-client appid org.lordos.SceneSsd "Scene SSD" /dev/null 150 &
exec build/deco-client csd 150
