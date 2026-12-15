#!/bin/sh
# droidact_headless.sh — Android's composer as LordOS sees it (tests/droidact_client.c, build/droidact-client), against a
# headless build/lord-server-test of its own (--test-hooks, LORD_HEADLESS_DRAW=1, the CPU path) in a private runtime folder
# and home, never against a live session. Run from server/ (tests/run_suites.sh does). Exit 77 when something it needs is
# missing, 1 on a failure. DROIDACT_DEBUG=1 shows the logs.
#
# 1. TS-1 (QA Round 10: 12 theme switches of 12 with Android windows open ended with an Android window in front and the
#    keyboard instead of Settings). Four Android-like windows that ask LordOS to raise them each time they get the keyboard
#    or are configured to another size, as Android's composer does when Android's focus moves to their task; Settings
#    opened over them; Flow -> Classic through the SDK's themes.use (tests/theme_switch_scene.mjs stack), whose new
#    context also raises every Android window 7 s in, as the composer's granted raise does. In Classic, Settings must
#    stay in front with the keyboard for 24 s, and no Android window may be given the keyboard on the way (that keyboard
#    enter is what made the composer ask for the raise, with a serial that granted it).
# 2. CI-1 (QA Round 10: the first clicks on an Android window that had just opened after a cold start did nothing for 2 to
#    10 s while keys worked). A window over the pointer parked before it maps; three clicks at 0.3, 1 and 2 s after its
#    first buffer, the first two with no motion at all: each press and release must reach the app.
cd "$(dirname "$0")/.." || exit 1
SERVER=${DROIDACT_SERVER:-build/lord-server-test}
[ -x "$SERVER" ] && [ -x build/droidact-client ] || { echo "skipped: needs $SERVER and build/droidact-client"; exit 77; }
FLOW=$(cd .. && pwd)/themes/default/theme.bundle.js
[ -f "$FLOW" ] || { echo "skipped: needs the default theme (npm run build)"; exit 77; }
command -v node >/dev/null 2>&1 || { echo "skipped: needs node with esbuild (npm install)"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/lordos-droidact.XXXXXX") || exit 1
chmod 700 "$D"
P='' C=''
trap '[ -n "$C" ] && kill $C 2>/dev/null; [ -n "$P" ] && { kill $P 2>/dev/null; wait $P 2>/dev/null; }; rm -rf "$D"' EXIT
node tests/theme_switch_scene.mjs "$D/themes" stack >"$D/scene.log" 2>&1 || { echo "skipped: the scene needs node with esbuild (npm install)"; cat "$D/scene.log"; exit 77; }

start() {   # $1: the session's folder; $2 seconds; $3 the theme bundle
    mkdir -p "$1/home/.config/lordos"
    chmod 700 "$1"
    printf '{"schema": 9, "desktopChosen": true, "welcomeShown": true, "language": "en", "theme": "default"}\n' >"$1/home/.config/lordos/settings.json"
    env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
        XDG_RUNTIME_DIR="$1" HOME="$1/home" LORD_GPU=0 LORD_HEADLESS_DRAW=1 LANG=en_US.UTF-8 \
        "$SERVER" --headless 1280x800 --theme "$3" --timeout "$2" --user "$(id -un)" --test-hooks >"$1/server.log" 2>&1 &
    P=$!
    i=0
    while [ $i -lt 160 ] && { [ ! -S "$1/wayland-0" ] || [ ! -S "$1/lordos-test-hooks.sock" ]; }; do sleep 0.25; i=$((i + 1)); done
    [ -S "$1/wayland-0" ] && [ -S "$1/lordos-test-hooks.sock" ] || { echo "FAIL lord-server made no Wayland or test hooks socket"; tail -20 "$1/server.log"; exit 1; }
}
stop() { [ -n "$P" ] && { kill $P 2>/dev/null; wait $P 2>/dev/null; }; P=''; }
shell_log() { cat "$1/home/.cache/lordos/shell.log" 2>/dev/null; }
R=0

# ---- 1. TS-1 ----
S=$D/stack
start "$S" 200 "$D/themes/default/theme.bundle.js"
XDG_RUNTIME_DIR="$S" WAYLAND_DISPLAY=wayland-0 ./build/droidact-client stack 4 170 >"$S/client.out" 2>&1 &
C=$!
i=0
while [ $i -lt 1200 ] && ! shell_log "$S" | grep -q "SCENE stack switch"; do sleep 0.1; i=$((i + 1)); done
SEEN=$(wc -l <"$S/client.out")          # what the client printed before the switch (the new theme takes seconds to load)
i=0
while [ $i -lt 1500 ] && ! shell_log "$S" | grep -q "SCENE stack done"; do sleep 0.1; i=$((i + 1)); done
L=$(shell_log "$S")
[ -n "$DROIDACT_DEBUG" ] && { printf '%s\n' "$L" | grep SCENE; cat "$S/client.out"; tail -30 "$S/server.log"; }
if printf '%s\n' "$L" | grep -q "SCENE stack before focused=settings front=settings droid=4"; then echo "ok   before the switch: Settings in front with the keyboard over four Android windows"
else echo "FAIL before the switch: $(printf '%s\n' "$L" | grep 'SCENE stack before')"; R=1; fi
if printf '%s\n' "$L" | grep -q "SCENE stack switch true"; then echo "ok   Flow -> Classic through themes.use"
else echo "FAIL the switch was not made: $(printf '%s\n' "$L" | grep 'SCENE stack switch')"; R=1; fi
AFTER=$(printf '%s\n' "$L" | grep "SCENE stack after")
N=$(printf '%s\n' "$AFTER" | grep -c "focused=settings front=settings droid=4")
if [ "$N" -eq 8 ]; then echo "ok   after the switch: Settings kept the front and the keyboard at every look (2 to 24 s)"
else echo "FAIL after the switch, $N of 8 looks had Settings in front with the keyboard:"; printf '%s\n' "$AFTER"; R=1; fi
LATE=$(tail -n +$((SEEN + 1)) "$S/client.out")
E=$(printf '%s\n' "$LATE" | grep -c "^enter ")
if [ "$E" -eq 0 ]; then echo "ok   no Android window was given the keyboard on the way ($(printf '%s\n' "$LATE" | grep -c '^activate ') raises asked for after the switch)"
else echo "FAIL $E Android windows were given the keyboard after the switch:"; printf '%s\n' "$LATE" | head -20; R=1; fi
if [ "$(grep -c '^activate ' "$S/client.out")" -ge 4 ]; then echo "ok   the client asks for raises as Android's composer does ($(grep -c '^activate ' "$S/client.out") in all)"
else echo "FAIL the client asked for no raise: the test proves nothing"; R=1; fi
if kill -0 $C 2>/dev/null; then echo "ok   the Android-like client is still connected"; else echo "FAIL the client ended: $(tail -2 "$S/client.out")"; R=1; fi
if ! kill -0 $P 2>/dev/null; then echo "FAIL lord-server is gone"; R=1; fi
kill $C 2>/dev/null; wait $C 2>/dev/null; C=''
stop

# ---- 2. CI-1 ----
K=$D/click
start "$K" 90 "$FLOW"
sleep 4                                 # the desktop is up (Flow's start on the CPU path)
XDG_RUNTIME_DIR="$K" WAYLAND_DISPLAY=wayland-0 ./build/droidact-client click >"$K/client.out" 2>&1
CR=$?
[ -n "$DROIDACT_DEBUG" ] && cat "$K/client.out"
if [ $CR -eq 77 ]; then echo "skipped: the click part needs lord-server-test --test-hooks"
elif [ $CR -ne 0 ]; then echo "FAIL the click client ended with $CR: $(tail -3 "$K/client.out")"; R=1
else
    PR=$(grep -c " pressed$" "$K/client.out") RE=$(grep -c " released$" "$K/client.out")
    if [ "$PR" -eq 3 ] && [ "$RE" -eq 3 ]; then echo "ok   the first three clicks on a window that just opened all reach it (the first one 0.3 s after its first buffer, with no motion)"
    else echo "FAIL $PR presses and $RE releases of 3 reached the window:"; cat "$K/client.out"; R=1; fi
fi
stop
exit $R
