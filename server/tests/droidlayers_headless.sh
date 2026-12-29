#!/bin/sh
# droidlayers_headless.sh — whose each layer of an Android window is, from Android's composer to what an agent's input is
# judged by (src/wl/droidlayers.c and wl.c's droid_layers_of, which build/droidlayers-test alone doesn't cover): a stand-in
# composer (tests/droidlayers_client.c) against a headless build/lord-server-test of its own, in a private runtime folder
# and home, never a live session. Run from server/ (tests/run_suites.sh does). Exit 77: something it needs is missing.
cd "$(dirname "$0")/.." || exit 1
SERVER=${DROIDLAYERS_SERVER:-build/lord-server-test}
THEME=$(cd .. && pwd)/themes/default/theme.bundle.js
[ -x "$SERVER" ] && [ -x build/droidlayers-client ] && [ -f "$THEME" ] || { echo "skipped: needs $SERVER, build/droidlayers-client and the default theme"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/lordos-droidlayers.XXXXXX") || exit 1
P=''
trap '[ -n "$P" ] && { kill $P 2>/dev/null; wait $P 2>/dev/null; }; rm -rf "$D"' EXIT
chmod 700 "$D"
mkdir -p "$D/home/.config/lordos"
printf '{"schema": 9, "desktopChosen": true, "welcomeShown": true, "language": "en", "theme": "default"}\n' >"$D/home/.config/lordos/settings.json"
env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LORD_HEADLESS_DRAW=1 LANG=en_US.UTF-8 \
    "$SERVER" --headless 1280x800 --theme "$THEME" --timeout 180 --user "$(id -un)" --test-hooks >"$D/server.log" 2>&1 &
P=$!
i=0
while [ $i -lt 240 ] && { [ ! -S "$D/wayland-0" ] || [ ! -S "$D/lordos-test-hooks.sock" ]; }; do sleep 0.25; i=$((i + 1)); done
[ -S "$D/lordos-test-hooks.sock" ] || { echo "FAIL lord-server made no Wayland or test hooks socket"; tail -20 "$D/server.log"; exit 1; }
R=0
for how in old new; do
    XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY=wayland-0 timeout 60 ./build/droidlayers-client $how
    r=$?
    [ $r -eq 77 ] && { echo "skipped: no test hooks or security contexts in $SERVER"; exit 77; }
    [ $r -eq 0 ] || { echo "FAIL the $how composer ended with $r"; R=1; }
done
exit $R
