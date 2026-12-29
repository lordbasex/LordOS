#!/bin/sh
# mic_source_headless.sh — which microphone a recording really opens (lord.media.cameraRecord's, audioRecord's `source`,
# lord.sound.meter's app), from the call to the sound server: a headless build/lord-server-test with
# tests/mic_source_scene/theme.js, a pretend sound server (build/pulse-fake: two microphones and an output's monitor that
# don't exist) and a camera with nobody behind it. What the scene says it wants is compared with what the server was asked
# for, so a monitor, an unplugged name, an app without the permission or an agent that got a stream shows up here. No
# microphone, camera or sound setting of the computer is touched: PULSE_SERVER and XDG_RUNTIME_DIR are the test's own.
# Run from server/ (tests/run_suites.sh does). Exit 77 when something it needs is missing.
cd "$(dirname "$0")/.." || exit 1
[ -x build/lord-server-test ] && [ -x build/pulse-fake ] && [ -x build/lord-media ] || { echo "needs build/lord-server-test, build/pulse-fake and build/lord-media"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/lmic.XXXXXX") || exit 1
P='' F=''
stop() { [ -n "$P" ] && { kill "$P" 2>/dev/null; sleep 0.3; kill -9 "$P" 2>/dev/null; }; [ -n "$F" ] && kill "$F" 2>/dev/null; exec 3>&-; rm -rf "$D"; }
trap stop EXIT
chmod 700 "$D"
mkdir -p "$D/home/.config/lordos"
cp tests/mic_source_scene/theme.js "$D/theme.js"
echo '{"schema": 14, "desktopChosen": true, "language": "en", "welcomeShown": true}' >"$D/home/.config/lordos/settings.json"
echo '{ "version": 1, "apps": { "camera": { "camera": { "state": "allow", "when": 1 }, "microphone": { "state": "allow", "when": 1 } }, "recorder": { "microphone": { "state": "allow", "when": 1 } }, "photos": { "microphone": { "state": "deny", "when": 1 } } } }' >"$D/home/.config/lordos/permisos.json"
mkfifo "$D/orders" || exit 1
./build/pulse-fake "$D/pulse" <"$D/orders" >"$D/asked" 2>&1 &
F=$!
exec 3>"$D/orders"                          # held open: its end would end the pretend server
env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS -u PULSE_RUNTIME_PATH -u PIPEWIRE_REMOTE -u PIPEWIRE_RUNTIME_DIR \
    PULSE_SERVER="unix:$D/pulse" XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LANG=en_US.UTF-8 \
    ./build/lord-server-test --headless 640x480 --theme "$D/theme.js" --timeout 60 --user "$(id -un)" --test-hooks >"$D/server.log" 2>&1 &
P=$!
LOG="$D/home/.cache/lordos/shell.log"
i=0
while [ $i -lt 120 ] && ! grep -aq 'MICSRC done' "$LOG" 2>/dev/null; do sleep 0.5; i=$((i + 1)); done
R=0
grep -a 'MICSRC' "$LOG" 2>/dev/null | sed 's/.*MICSRC //' | grep -a '^ok\|^FAIL'
grep -aq 'MICSRC done' "$LOG" 2>/dev/null || { echo "FAIL the scene didn't end"; tail -20 "$D/server.log"; R=1; }
grep -aq 'MICSRC FAIL' "$LOG" 2>/dev/null && R=1
grep -a 'MICSRC want' "$LOG" 2>/dev/null | sed 's/.*MICSRC want //' >"$D/want"
sed -n 's/^record [0-9]* \([^ ]*\).*/\1/p' "$D/asked" >"$D/got"
if [ -s "$D/want" ] && cmp -s "$D/want" "$D/got"; then echo "ok the sound server was asked for exactly those microphones, in that order ($(wc -l <"$D/got"))"
else echo "FAIL what the sound server was asked for:"; paste "$D/want" "$D/got"; cat "$D/asked"; R=1; fi
# the last stream is the level that was on when the microphone was forbidden: the restriction itself must have ended it
L=$(sed -n 's/^record \([0-9]*\) .*/\1/p' "$D/asked" | tail -1)
if [ -n "$L" ] && grep -qx "close $L" "$D/asked"; then echo "ok the level that was on ended with the restriction"
else echo "FAIL the level that was on kept listening after the restriction"; R=1; fi
[ -n "$MICSRC_DEBUG" ] && { cat "$D/asked"; tail -40 "$D/server.log"; }
exit $R
