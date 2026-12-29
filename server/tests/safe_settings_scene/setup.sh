#!/bin/sh
# setup.sh HOME — the scene's home (tests/app_scene_headless.sh safe_settings_scene): safes_scene's, with the window's glyphs
H=${1:?usage: setup.sh HOME}
tests/safes_scene/setup.sh "$H" || exit 1
mkdir -p "$H/.local/share/icons/safes" && cp ../assets/safes/symbols/*.svg "$H/.local/share/icons/safes/"
[ "${SAFE_CALLS:-}" = next ] && : > "$H/.scene-next"
[ "${SAFE_CALLS:-}" = keys ] && : > "$H/.scene-next" && : > "$H/.scene-keys"
exit 0
