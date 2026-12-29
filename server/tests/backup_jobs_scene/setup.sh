#!/bin/sh
# setup.sh HOME — what backup_jobs_scene's driver shows: SCENE_SET (states, sheets or flows; default states) and the
# window's size, SCENE_WIN (default 1120x720).
printf '{ "set": "%s", "win": "%s" }\n' "${SCENE_SET:-states}" "${SCENE_WIN:-1120x720}" >"$1/scene.json"
