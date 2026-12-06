#!/bin/sh
# setup.sh HOME — tests/app_scene_headless.sh settings_region_follow_scene (QA 228): the person's LANG as the installer
# leaves it, es_AR in ~/.config/locale.conf, and no region chosen in Settings.
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/.config" && printf 'LANG=es_AR.UTF-8\n' >"$H/.config/locale.conf"
