#!/bin/sh
# setup.sh HOME — the window's size, SCENE_WIN (default 1120x720), and the flows to run, SCENE_ONLY (all), for backup_keys_scene's driver.
printf '{ "win": "%s", "only": "%s" }\n' "${SCENE_WIN:-1120x720}" "$SCENE_ONLY" >"$1/scene.json"
# A session keeps 40 pictures at most, and all the flows need more: run them in two parts (SCENE_ONLY=later,dest,exfat,terminal, and the others).
