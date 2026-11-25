#!/bin/sh
# setup.sh HOME — Lord Flow's desktop icons scene (tests/app_scene_headless.sh desk_icons_flow_scene): a few files and a
# folder in the Desktop folder, one with an Arabic name, and two desktop widgets (one at each top corner, so the icons
# meet one in left to right and the other in right to left).
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Desktop/Photos" "$H/Desktop/Projects" || exit 1
printf 'hello\n' >"$H/Desktop/notes.txt"
printf 'x\n' >"$H/Desktop/report.pdf"
printf 'x\n' >"$H/Desktop/budget.ods"
printf 'x\n' >"$H/Desktop/$(printf '\330\252\331\202\330\261\331\212\330\261').txt"
i=1; while [ $i -le 6 ]; do : >"$H/Desktop/draft-$i.md"; i=$((i + 1)); done
