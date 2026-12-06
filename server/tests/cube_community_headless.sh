#!/bin/sh
# cube_community_headless.sh — the desktop cube is official-only (AGENTS.md "The desktop cube", docs/CUBE.md
# "Security tests"): a community theme in a headless lord-server never reaches lord.cube.*.
#   cubeprobe  (installed unchecked; theme.json lists "cube" in supports) its own lord has no cube; every lord.cube.*
#              call throws; the SDK facade has none of the cube's names; LordOS's switchDesktop, with
#              settings.desktopEffect = 'cube' and two desktops, still switches (lord.cube reached tainted is refused
#              and the SDK falls back to the slide) and never throws into the theme
#   inert      LordOS's default style (no "cube" in its supports) with the cube effect chosen: no cube line in the log
# Exit 77 when something it needs is missing, 1 on a failure. `make -C server test-full` runs it (mk/cubeqa.mk).
cd "$(dirname "$0")/.." || exit 1
ROOT=$(cd .. && pwd)
[ -x build/lord-server ] && [ -f "$ROOT/assets/theme-host.bundle.js" ] && [ -f "$ROOT/themes/default/theme.bundle.js" ] && command -v node >/dev/null ||
    { echo "skipped: needs build/lord-server, npm run build and node"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/lcq.XXXXXX") || exit 1
chmod 700 "$D"
P=
trap 'kill $P 2>/dev/null; rm -rf "$D"' EXIT
R=0
S=$D/cubeprobe
mkdir -p "$S/home/.config/lordos"
chmod 700 "$S"
node tests/community_theme_install.mjs tests/community_themes/cubeprobe "$S/home" --unchecked >/dev/null || { echo "FAIL cubeprobe: not installed"; exit 1; }
printf '{"schema": 9, "desktopChosen": true, "welcomeShown": true, "theme": "cubeprobe", "desktopCount": 2, "desktopEffect": "cube"}\n' \
    >"$S/home/.config/lordos/settings.json"
env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$S" HOME="$S/home" LORD_GPU=0 LANG=en_US.UTF-8 LORD_HEADLESS_DRAW=1 \
    ./build/lord-server --headless 1024x768 --theme "$ROOT/themes/default/theme.bundle.js" --timeout 30 >"$S/server.log" 2>&1 &
P=$!
wait $P
P=
L=$(cat "$S/server.log" "$S/home/.cache/lordos/"*.log 2>/dev/null)
has() { if printf '%s\n' "$L" | grep -q -- "$2"; then echo "ok   $1"; else echo "FAIL $1"; R=1; fi; }
hasnt() { if printf '%s\n' "$L" | grep -q -- "$2"; then echo "FAIL $1"; printf '%s\n' "$L" | grep -- "$2" | head -3; R=1; else echo "ok   $1"; fi; }

has "cubeprobe starts" "community theme cubeprobe started"
has "cubeprobe: its own lord has no cube" "CT own lord.cube undefined"
for c in available open snapshot config; do has "cubeprobe: lord.cube.$c refused" "CT lord.cube.$c refused"; done
has "cubeprobe: globalThis.lord.cube refused" "CT globalThis.lord.cube.state refused"
hasnt "cubeprobe: no cube call was allowed" "CT .* ALLOWED"
has "cubeprobe: the facade has none of the cube's names" "CT facade cube undefined openCube undefined useCube undefined cubeAvailable undefined cubeEffect undefined"
has "cubeprobe: switchDesktop with the cube effect never throws into the theme" "CT switchDesktop returned"
has "cubeprobe: ... and the desktop still switched" "CT switched true"
hasnt "cubeprobe: the cube never opened" "cube: open\|__lordCube.*open"
hasnt "cubeprobe: the theme was not taken off" "taken off\|the theme failed"
# its theme.json listed "cube": LordOS keeps it out of what the theme supports
REC=$(cat "$S/home/.local/share/lordos/themes/cubeprobe/install.json" 2>/dev/null)
if printf '%s' "$REC" | grep -q '"cube"'; then echo "FAIL cubeprobe: install record keeps \"cube\": $REC"; R=1; else echo "ok   cubeprobe: \"cube\" not in its install record"; fi
[ $R = 0 ] || { echo "--- log tail"; printf '%s\n' "$L" | tail -40; }

# inert: LordOS's own default style (it does not list "cube") with the cube effect chosen and two desktops switches with
# the slide; the engine never opens, never keeps a snapshot, never logs a cube line
S=$D/inert
mkdir -p "$S/home/.config/lordos"
chmod 700 "$S"
printf '{"schema": 9, "desktopChosen": true, "welcomeShown": true, "desktopCount": 2, "desktopEffect": "cube"}\n' >"$S/home/.config/lordos/settings.json"
env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$S" HOME="$S/home" LORD_GPU=0 LANG=en_US.UTF-8 LORD_HEADLESS_DRAW=1 \
    ./build/lord-server --headless 1024x768 --theme "$ROOT/themes/default/theme.bundle.js" --timeout 20 >"$S/server.log" 2>&1 &
P=$!
wait $P
P=
L=$(cat "$S/server.log" "$S/home/.cache/lordos/"*.log 2>/dev/null)
hasnt "inert: the default style never reaches the cube" "^cube: \|aquarium: \|lord.cube"
[ $R = 0 ] || { echo "--- log tail"; printf '%s\n' "$L" | tail -20; }
exit $R
