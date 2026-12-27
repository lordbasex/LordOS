#!/bin/sh
# setup.sh HOME — the scene's folders (tests/app_scene_headless.sh files_keyscroll_scene): Many with 400 files (past the 300
# where Files draws only the rows near the visible part) and Tree with an unfolded folder's worth of rows.
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Many" "$H/Tree/Soft" "$H/Tree/Work" || exit 1
for i in $(seq -w 1 400); do echo "$i" >"$H/Many/f$i.txt"; done
for i in $(seq -w 1 60); do echo "$i" >"$H/Tree/Soft/s$i.txt"; done
echo z >"$H/Tree/zeta.txt"
