#!/bin/sh
# setup.sh HOME — the scene's folders (tests/app_scene_headless.sh files_conflict_headless_scene, #263): Src and Dest
# both hold notes.txt and a Pics folder with 1.png; Src's own Pics has 2.png too.
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Src/Pics" "$H/Dest/Pics" || exit 1
echo new >"$H/Src/notes.txt"; echo old >"$H/Dest/notes.txt"
echo new >"$H/Src/Pics/1.png"; echo new >"$H/Src/Pics/2.png"; echo old >"$H/Dest/Pics/1.png"
