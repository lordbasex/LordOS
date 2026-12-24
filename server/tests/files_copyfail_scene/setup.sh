#!/bin/sh
# setup.sh HOME — the scene's files (tests/app_scene_headless.sh files_copyfail_scene): Disk.img, 1.5 GB of which 5 MB are
# data, and Fits.bin, 150 MB
H=${1:?usage: setup.sh HOME}
[ -d "/media/$USER/STICK" ] && [ -w "/media/$USER/STICK" ] || { echo "skipped: needs a disk mounted on /media/$USER/STICK"; exit 1; }
rm -rf "/media/$USER/STICK/Disk.img" "/media/$USER/STICK/Fits.bin"
mkdir -p "$H/Src" || exit 1
head -c 5M /dev/urandom >"$H/Src/Disk.img" && truncate -s 1500M "$H/Src/Disk.img" && head -c 150M /dev/urandom >"$H/Src/Fits.bin"
