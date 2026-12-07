#!/bin/sh
# hitregion_headless.sh — the UI's hit test follows a window's input region (src/ui/paint.c hit(), src/wl/wl.c
# node_surface_takes): build/hitregion-client (tests/hitregion_client.c) maps a large transparent window with a small
# input region over another of its windows, against a headless build/lord-server-test with --test-hooks on the CPU path
# (the hooks move the pointer and press the buttons), in a private runtime folder and home: once with the window drawing
# its own frame (the default), once with the theme's (xdg-decoration server side). Never against a live session.
# Run from server/ (tests/run_suites.sh does). Exit 77 when something it needs is missing (the theme bundle: npm run
# build; build/lord-server-test), 1 on a failure or if lord-server died. HITREGION_DEBUG=1 shows the logs.
cd "$(dirname "$0")/.." || exit 1
THEME=../themes/default/theme.bundle.js
[ -x build/lord-server-test ] && [ -x build/hitregion-client ] && [ -f "$THEME" ] || { echo "needs build/lord-server-test, build/hitregion-client and $THEME"; exit 77; }
P='' D=''
stop() { [ -n "$P" ] && { kill $P 2>/dev/null; sleep 0.3; kill -9 $P 2>/dev/null; }; [ -n "$D" ] && rm -rf "$D"; P='' D=''; }
trap stop EXIT

start() {
    D=$(mktemp -d "${TMPDIR:-/tmp}/lhr.XXXXXX") || exit 1
    mkdir -p "$D/home/.config/lordos"
    chmod 700 "$D"
    echo '{"schema": 9, "desktopChosen": true, "language": "en", "welcomeShown": true}' >"$D/home/.config/lordos/settings.json"
    env -u WAYLAND_DISPLAY -u DISPLAY -u XAUTHORITY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
        XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LORD_HEADLESS_DRAW=1 LANG=en_US.UTF-8 \
        ./build/lord-server-test --headless 1280x800 --theme "$THEME" --timeout 90 --user "$(id -un)" --test-hooks >"$D/server.log" 2>&1 &
    P=$!
    i=0 S=''
    while [ $i -lt 120 ] && [ -z "$S" ]; do
        sleep 0.25
        S=$(ls "$D" 2>/dev/null | grep '^wayland-[0-9]*$' | head -1)
        i=$((i + 1))
    done
    [ -n "$S" ] || { echo "lord-server made no Wayland socket"; tail -20 "$D/server.log"; exit 1; }
    sleep 2.5                               # the theme is up
}
alive() {
    sleep 0.5
    [ -n "$HITREGION_DEBUG" ] && { tail -60 "$D/server.log"; tail -40 "$D/home/.cache/lordos/shell.log" 2>/dev/null; }
    kill -0 $P 2>/dev/null && return 0
    echo "lord-server is gone"; tail -20 "$D/server.log"; return 1
}

R=0
for mode in csd ssd; do
    echo "== $mode"
    start
    XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY="$S" ./build/hitregion-client $mode
    r=$?
    [ $r -eq 77 ] && exit 77
    [ $r -eq 0 ] || R=1
    alive || R=1
    stop
done
exit $R
