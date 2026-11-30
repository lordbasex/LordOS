#!/bin/sh
# setup.sh HOME — the scene's backup (tests/app_scene_headless.sh backup_multirestore_scene, QA ws188): Backups set to a
# folder BK inside the home, by hand, with one snapshot whose qa/r holds carpeta/dentro.txt and archivo-1.txt …
# archivo-3.txt; the home's qa/r has only archivo-3.txt. The snapshot sits where backup.c looks for it:
# BK/LordOS-Backups/<host>-<user>/<id>, the user being the session's (the scene runs with SUDO_USER=scene).
H=${1:?usage: setup.sh HOME}
HOSTN=$(hostname | cut -c1-63 | tr -c 'A-Za-z0-9-\n' '_')
S="$H/BK/LordOS-Backups/$HOSTN-${SUDO_USER:-scene}/2026-11-29-222031"
mkdir -p "$S/qa/r/carpeta" "$H/qa/r" "$H/.config/lordos" || exit 1
for f in carpeta/dentro.txt archivo-1.txt archivo-2.txt archivo-3.txt; do echo "$f" >"$S/qa/r/$f"; done
echo archivo-3.txt >"$H/qa/r/archivo-3.txt"
printf '{"dest": "%s/BK", "interval": "manual", "pauseOnBattery": false}\n' "$H" >"$H/.config/lordos/backup.json"
