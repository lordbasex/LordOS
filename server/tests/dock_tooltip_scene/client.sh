#!/bin/sh
# client.sh RUNTIME — the real pointer for dock_tooltip_scene's driver.js: dock_other_display_scene's.
exec sh "$(dirname "$0")/../dock_other_display_scene/client.sh" "$1"
