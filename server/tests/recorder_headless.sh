#!/bin/sh
# recorder_headless.sh — the Voice Recorder and its settings window in a headless lord-server, as screenshots, with four
# made-up microphones (tests/recorder_scene/pre.js; none is opened) and an empty home folder. A test tool: not part of
# `make test`, never installed. From server/, after `npm run build` and `make`:
#   [REC_NARROW=1] [REC_MODE=light|dark] tests/recorder_headless.sh OUT_DIR [language] [theme]
cd "$(dirname "$0")/.." || exit 1
OUT=${1:?usage: tests/recorder_headless.sh OUT_DIR [language] [theme]}
LANGID=${2:-en}
THEME=${3:-default}
MODE=${REC_MODE:-dark}
ROOT=$(cd .. && pwd)
[ -x build/lord-server ] && [ -f "$ROOT/themes/$THEME/theme.bundle.js" ] || { echo "needs build/lord-server and themes/$THEME/theme.bundle.js"; exit 77; }
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
T="$ROOT/themes/zrecorder/$THEME"
D=$(mktemp -d "${TMPDIR:-/tmp}/lrec.XXXXXX") || exit 1
P=
cleanup() {
    [ -n "$P" ] && { kill "$P" 2>/dev/null; sleep 1; kill -9 "$P" 2>/dev/null; }
    rm -rf "$D" "$ROOT/themes/zrecorder"
    node "$ROOT/tools/code-manifest.mjs" >/dev/null
}
trap cleanup EXIT
rm -rf "$ROOT/themes/zrecorder"
mkdir -p "$ROOT/themes/zrecorder" "$D/home/.config/lordos"
cp -r "$ROOT/themes/$THEME" "$T"
{ echo "globalThis.REC_NARROW = ${REC_NARROW:-0};"
  cat tests/scene_nodisks.js tests/recorder_scene/pre.js "$ROOT/themes/$THEME/theme.bundle.js" tests/recorder_scene/driver.js; } >"$T/theme.bundle.js"
node tests/perf/manifest.mjs "$ROOT" "themes/zrecorder/$THEME/theme.bundle.js" || exit 1
chmod 700 "$D"
printf '{"schema": 13, "desktopChosen": true, "language": "%s", "mode": "%s"}\n' "$LANGID" "$MODE" >"$D/home/.config/lordos/settings.json"
printf '{ "version": 1, "apps": { "screenshots": { "screen": { "state": "allow", "when": 1 } }, "recorder": { "microphone": { "state": "allow", "when": 1 } } } }\n' >"$D/home/.config/lordos/permisos.json"
env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS -u PULSE_SERVER -u PIPEWIRE_REMOTE \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LANG=en_US.UTF-8 LORD_HEADLESS_DRAW=1 \
    ./build/lord-server --headless 1100x720 --theme "$T/theme.bundle.js" --timeout 60 >"$D/server.log" 2>&1 &
P=$!
for i in $(seq 1 100); do grep -aq 'REC-SCENE done' "$D/home/.cache/lordos/shell.log" 2>/dev/null && break; sleep 0.5; done
grep -ah 'REC-SCENE' "$D/home/.cache/lordos/shell.log" 2>/dev/null | sed 's/.*REC-SCENE/ /'
grep -a 'done' "$D/home/.cache/lordos/shell.log" >/dev/null 2>&1 || tail -5 "$D/server.log"
for f in "$D"/home/shot-*.png; do [ -f "$f" ] && cp "$f" "$OUT/$LANGID-$MODE$([ "${REC_NARROW:-0}" = 1 ] && echo -narrow)-$(basename "$f" .png | sed 's/^shot-//').png"; done
