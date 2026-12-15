#!/bin/sh
# wlburst_headless.sh — Android's composer across desktop style switches (QA N-9; tests/wlburst_client.c,
# build/wlburst-client): a headless build/lord-server-test of its own with --test-hooks, on the CPU path, in a private
# runtime folder and home. Never against a live session. The hooks switch Flow -> Classic -> Flow while 8 windows commit
# 120 frames a second each (a new buffer, a frame callback and presentation feedback every time) and read nothing for
# 6 s from each switch on: the client stays connected, libwayland says nothing ("Data too big for buffer", "error in
# client communication" closed Android's composer at one theme switch in five), and every window gets frame callbacks
# after the last switch. That a client that never reads is still closed at the limit is tests/wlstall_headless.sh flood.
# Run from server/ (tests/run_suites.sh does). Exit 77 when something it needs is missing (the theme bundles: npm run
# build), 1 on a failure or if lord-server didn't survive. WLBURST_DEBUG=1 shows lord-server's log; WLBURST_ARGS
# ("switches windows fps ms") replaces the client's numbers; WLBURST_SERVER another lord-server-test.
cd "$(dirname "$0")/.." || exit 1
ROOT=$(cd .. && pwd)
A=$ROOT/themes/classic/theme.bundle.js
B=$ROOT/themes/default/theme.bundle.js
CLIENT=${WLBURST_CLIENT:-build/wlburst-client}
SERVER=${WLBURST_SERVER:-build/lord-server-test}
[ -x "$SERVER" ] && [ -x "$CLIENT" ] && [ -f "$A" ] && [ -f "$B" ] || { echo "needs $SERVER, $CLIENT, $A and $B"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/lbu.XXXXXX") || exit 1
P=''
trap '[ -n "$P" ] && kill $P 2>/dev/null; rm -rf "$D"' EXIT
mkdir -p "$D/home/.config/lordos"
chmod 700 "$D"
echo '{"schema": 9, "desktopChosen": true, "welcomeShown": true, "language": "en"}' >"$D/home/.config/lordos/settings.json"
env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LORD_HEADLESS_DRAW=1 \
    "$SERVER" --headless 1280x800 --theme "$B" --timeout 120 --user "$(id -un)" --test-hooks >"$D/server.log" 2>&1 &
P=$!
i=0 S=''
while [ $i -lt 120 ] && { [ -z "$S" ] || [ ! -S "$D/lordos-test-hooks.sock" ]; }; do
    sleep 0.25
    S=$(ls "$D" 2>/dev/null | grep '^wayland-[0-9]*$' | head -1)
    i=$((i + 1))
done
[ -n "$S" ] && [ -S "$D/lordos-test-hooks.sock" ] || { echo "lord-server made no Wayland or test hooks socket"; tail -20 "$D/server.log"; exit 1; }
sleep 2                                     # the theme is up
ARGS=${WLBURST_ARGS:-2 8 120 6000}
XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY="$S" "$CLIENT" "$A" "$B" $ARGS >"$D/client.out" 2>&1
C=$?
sleep 0.5
LOGS="$D/server.log $D/home/.cache/lordos/compositor.log"
[ -n "$WLBURST_DEBUG" ] && cat $LOGS 2>/dev/null | tail -60
cat "$D/client.out"
[ $C -eq 77 ] && exit 77
R=0
[ $C -eq 0 ] || R=1
SAID=$(cat $LOGS 2>/dev/null | grep "Data too big for buffer\|error in client communication" | head -4)
[ -z "$SAID" ] || { echo "FAIL libwayland closed a client:"; echo "$SAID"; R=1; }
WANT=${ARGS%% *}
N=$(cat $LOGS 2>/dev/null | grep -c "cambiando a tema")
if [ "$N" -ge "$WANT" ]; then echo "ok   $N theme switches made"; else echo "FAIL $N theme switches made, $WANT asked for"; R=1; fi
kill -0 $P 2>/dev/null || { echo "lord-server is gone"; R=1; }
exit $R
