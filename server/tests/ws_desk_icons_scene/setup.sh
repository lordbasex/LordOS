#!/bin/sh
# setup.sh HOME — the Desktop folder of tests/app_scene_headless.sh ws_desk_icons_scene: a few files, a folder and a
# file with an Arabic name.
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Desktop/Photos" || exit 1
printf 'hello\n' >"$H/Desktop/notes.txt"
printf 'x' >"$H/Desktop/budget.ods"
printf '# todo\n' >"$H/Desktop/todo.md"
printf 'x' >"$H/Desktop/$(printf '\330\252\331\202\330\261\331\212\330\261').txt"
