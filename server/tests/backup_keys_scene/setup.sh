#!/bin/sh
# setup.sh HOME — the window's size, SCENE_WIN (default 1120x720), and the flows to run, SCENE_ONLY (all), for backup_keys_scene's driver.
printf '{ "win": "%s", "only": "%s" }\n' "${SCENE_WIN:-1120x720}" "$SCENE_ONLY" >"$1/scene.json"
