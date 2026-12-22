#!/bin/sh
# setup.sh HOME — tests/app_scene_headless.sh desk_places_scene: an empty Trash and a Desktop folder with one note.
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Desktop" "$H/.local/share/Trash/files" "$H/.local/share/Trash/info" || exit 1
printf 'hello\n' >"$H/Desktop/notes.txt"
