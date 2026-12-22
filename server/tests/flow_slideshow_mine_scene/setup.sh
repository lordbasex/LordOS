#!/bin/sh
# setup.sh HOME — Flow's slideshow of Your pictures (tests/app_scene_headless.sh flow_slideshow_mine_scene, GitHub #478):
# two of the person's own pictures where the wallpaper-image action keeps its copies, named as it names them (16 hex
# digits). Two of LordOS's own wallpapers stand in for them (so they differ at a glance); nothing of the person's is read.
H=${1:?usage: setup.sh HOME}
W="$H/.local/share/lordos/wallpapers"
A=$(cd "$(dirname "$0")/../../.." && pwd)/assets/wallpapers
mkdir -p "$W" || exit 1
cp "$A/cosmos/$(ls "$A/cosmos" | grep -m1 '\.jpg$')" "$W/00000000000000a1.jpg" || exit 1
cp "$A/signature/$(ls "$A/signature" | grep -m1 '\.jpg$')" "$W/00000000000000b2.jpg" || exit 1
cp "$W/00000000000000a1.jpg" "$W/00000000000000a1.thumb.jpg"
cp "$W/00000000000000b2.jpg" "$W/00000000000000b2.thumb.jpg"
