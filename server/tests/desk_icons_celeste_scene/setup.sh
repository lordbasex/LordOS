#!/bin/sh
# setup.sh HOME — the Desktop folder of desk_icons_celeste_scene (tests/app_scene_headless.sh, run with the celeste
# theme): a note, a folder and a PDF. The driver adds more files later to fill the grid up to the hover edges.
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Desktop/Photos" || exit 1
printf 'hello\n' >"$H/Desktop/notes.txt"
printf '%%PDF-1.4\n' >"$H/Desktop/report.pdf"
