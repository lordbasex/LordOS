#!/bin/sh
# setup.sh HOME — the Desktop folder of tests/app_scene_headless.sh desk_icons_switch_scene: a note and a folder.
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Desktop/Photos" || exit 1
printf 'hello\n' >"$H/Desktop/notes.txt"
