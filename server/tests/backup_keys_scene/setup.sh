#!/bin/sh
# setup.sh HOME — the window's size, SCENE_WIN (default 1120x720), for backup_keys_scene's driver.
printf '{ "win": "%s" }\n' "${SCENE_WIN:-1120x720}" >"$1/scene.json"
