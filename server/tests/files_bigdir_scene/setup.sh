#!/bin/sh
# setup.sh HOME — the scene's folders (tests/app_scene_headless.sh files_bigdir_scene): Big with BIGDIR_N (100 000)
# empty files and a folder, Exact with 5000 files (whole: Files used to take a list of exactly 5000 for a cut one), and a Trash with
# 5001 items (lord.fs.trashList lists 5000 a trash and says the list is cut).
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Big/a-folder" "$H/Exact" "$H/.local/share/Trash/files" "$H/.local/share/Trash/info" || exit 1
N=${BIGDIR_N:-100000}
(cd "$H/Big" && seq -f 'f%06g.txt' 0 $((N - 1)) | xargs touch) || exit 1
echo "$N" >"$H/bign"
(cd "$H/Exact" && seq -f 'e%04g.txt' 0 4999 | xargs touch) || exit 1
(cd "$H/.local/share/Trash/files" && seq -f 't%04g.txt' 0 5000 | xargs touch) || exit 1
