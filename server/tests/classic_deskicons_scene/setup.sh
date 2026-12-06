#!/bin/sh
# setup.sh HOME — the Desktop folder of tests/app_scene_headless.sh classic_deskicons_scene: a few files, a folder, an
# Arabic name and a dot file (not shown).
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Desktop/Photos" || exit 1
printf 'hello\n' >"$H/Desktop/notes.txt"
printf '%%PDF-1.4\n' >"$H/Desktop/report.pdf"
printf 'x\n' >"$H/Desktop/$(printf '\330\252\331\202\330\261\331\212\330\261.txt')"
printf 'x\n' >"$H/Desktop/budget.csv"
: >"$H/Desktop/.hidden"
