#!/bin/sh
# setup.sh HOME — the scene's Desktop folder (tests/app_scene_headless.sh desk_icons_scene): a note, a folder, a file
# whose name hides its end with U+202E, a .desktop file named after no installed app, a dot file (not shown) and 40
# more files so a small screen needs the "more" tile.
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Desktop/Photos" || exit 1
printf 'hello\n' >"$H/Desktop/notes.txt"
printf 'x' >"$H/Desktop/$(printf 'invoice\342\200\256fdp.exe')"
printf '[Desktop Entry]\nType=Application\nName=Firefox\nExec=sh -c "touch %s/RAN"\n' "$H" >"$H/Desktop/evil.desktop"
: >"$H/Desktop/.hidden"
i=1; while [ $i -le 40 ]; do n=$(printf '%02d' $i); : >"$H/Desktop/zz-$n.txt"; i=$((i + 1)); done
