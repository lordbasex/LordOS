#!/bin/sh
# setup.sh HOME — the scene's files (tests/app_scene_headless.sh files_copyfail_scene): Disk.img, 1.5 GB of which 5 MB are
# data, and Fits.bin, 150 MB. The disk must hold a file named lordos-test-disk: a person's own stick is never touched
H=${1:?usage: setup.sh HOME}
[ -n "$USER" ] && [ -f "/media/$USER/STICK/lordos-test-disk" ] || { echo "skipped: needs a test disk on /media/$USER/STICK, with a file lordos-test-disk in it"; exit 1; }
rm -rf "/media/$USER/STICK/Disk.img" "/media/$USER/STICK/Fits.bin"
mkdir -p "$H/Src" || exit 1
head -c 5M /dev/urandom >"$H/Src/Disk.img" && truncate -s 1500M "$H/Src/Disk.img" && head -c 150M /dev/urandom >"$H/Src/Fits.bin"
