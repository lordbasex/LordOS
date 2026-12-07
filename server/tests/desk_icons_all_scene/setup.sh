#!/bin/sh
# setup.sh HOME — the Desktop folder of tests/app_scene_headless.sh desk_icons_all_scene (run it with every theme): a
# note, a Markdown file, a folder, a file with an Arabic name and a .desktop named after no installed app (never run).
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Desktop/Photos" || exit 1
printf 'hello\n' >"$H/Desktop/notes.txt"
printf '# todo\n' >"$H/Desktop/todo.md"
printf 'x' >"$H/Desktop/$(printf '\330\252\331\202\330\261\331\212\330\261').txt"
printf '[Desktop Entry]\nType=Application\nName=Firefox\nExec=sh -c "touch %s/RAN"\n' "$H" >"$H/Desktop/evil.desktop"
