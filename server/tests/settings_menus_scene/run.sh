#!/bin/sh
# MOCK-UP pictures: run.sh BUNDLE OUT dark|light PREFIX [ONLY] [LANG]; in a private home, no desktop, no device.
cd "$(dirname "$0")/../.." || exit 1
B=$1; OUT=$2; MODE=$3; PRE=$4; ONLY=$5; L=${6:-es}; ROOT=$(cd .. && pwd)
mkdir -p "$OUT"
D=$(mktemp -d "${TMPDIR:?}/s.XXXXXX") || exit 1; chmod 700 "$D"
T="$ROOT/themes/zscene/default"; mkdir -p "$ROOT/themes/zscene" "$D/home/.config/lordos"
[ -d "$T" ] || cp -r "$ROOT/themes/default" "$T"
{ printf 'globalThis.MENU_MONO = %s;\n' "${MONO:-0}"; printf 'globalThis.MENU_ONLY = "%s";\n' "$ONLY"; printf 'globalThis.SCENE_DISKS = [""];\n'; cat tests/scene_nodisks.js tests/settings_menus_scene/pre.js "$B" tests/settings_menus_scene/driver.js; } >"$T/theme.bundle.js"
node tests/perf/manifest.mjs "$ROOT" themes/zscene/default/theme.bundle.js || exit 1
mkdir -p "$D/home/.local/share/icons/menus" && cp "$ROOT"/assets/symbols/*.svg "$D/home/.local/share/icons/menus/"
printf '{"schema": 13, "desktopChosen": true, "welcomeShown": true, "language": "%s", "mode": "%s", "dockAutohide": true, "dock": {"autohide": true}}\n' "$L" "$MODE" >"$D/home/.config/lordos/settings.json"
printf '{ "version": 1, "apps": { "screenshots": { "screen": { "state": "allow", "when": 1 } } } }\n' >"$D/home/.config/lordos/permisos.json"
env -u DBUS_SESSION_BUS_ADDRESS -u WAYLAND_DISPLAY -u DISPLAY -u PIPEWIRE_REMOTE -u PIPEWIRE_RUNTIME_DIR -u PULSE_SERVER -u LORD_SESSIOND -u LORDOS_SESSIOND \
  XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LANG=es_AR.UTF-8 LORD_HEADLESS_DRAW=1 \
  dbus-run-session -- sh -c 'echo $$ >"$0/pid"; exec ./build/lord-server --headless 1400x1280 --theme "$1" --timeout 240' "$D" "$T/theme.bundle.js" >"$D/server.log" 2>&1 &
W=$!
for i in $(seq 1 440); do grep -aq 'APP-SCENE done' "$D/home/.cache/lordos/shell.log" 2>/dev/null && break; kill -0 $W 2>/dev/null || break; sleep 0.5; done
kill "$(cat "$D/pid")" 2>/dev/null; wait $W 2>/dev/null
grep -ah 'APP-SCENE' "$D/home/.cache/lordos/shell.log" | sed 's/.*APP-SCENE //' | tee "$D/scene.txt"
grep -aihE 'TypeError|ReferenceError|exception|not verified' "$D/home/.cache/lordos/shell.log" "$D/server.log" | head -5
grep '^shot' "$D/scene.txt" | while read -r _ n name x y w h _; do convert "$D/home/shot-$n.png" -crop "$((w))x$((h))+$x+$y" +repage -strip "$OUT/$PRE$name-$MODE.png"; done
echo "$D"
