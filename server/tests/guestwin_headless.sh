#!/bin/sh
# guestwin_headless.sh — apps mode's guest side (server/src/ui/js_guestwin.c, sdk/guestwin.js, tools/guest/lordos-guest.c)
# against a headless lord-server on the CPU path, in a private runtime folder and home, with LORD_GUESTWIN=1 (outside a
# Machines guest the endpoint isn't made). build/guestwin-client talks to the endpoint directly, then plays the host's
# end of org.lordos.agent for lordos-guest (--port a Unix socket). Run from server/ (tests/run_suites.sh does). Exit 77
# when something it needs is missing, 1 on a failure. Then the clipboard of a LordOS guest (tools 8): host → lordos-guest
# → lord-server's clipboard → a new lordos-guest → host, with a pseudo-terminal as the port (LORD_GUESTWIN_PORT). Not tested here: a peer of another uid being refused (needs root).
# The direct part then runs again over each of the other official desktops, and over Workspaces with its display tiled
# (its own frame, title bar and placing: the content must land on the same pixels in all of them, 0.8.10.3).
cd "$(dirname "$0")/.." || exit 1
THEME=../themes/default/theme.bundle.js
[ -x build/lord-server ] && [ -x build/guestwin-client ] && [ -x build/lordos-guest ] && [ -f "$THEME" ] || { echo "needs build/lord-server, build/guestwin-client, build/lordos-guest and $THEME"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/lgw.XXXXXX") || exit 1
# what failed, and where, once more at the end: run_suites.sh prints a failure's last 30 lines, and this test runs over six
# desktops. failed PART TEXT; client PART COMMAND...: the client's output, and its failures kept with the part's name
failed() { echo "FAIL: $2"; echo "FAIL: [$1] $2" >>"$D/failed"; R=1; }
client() {
    part=$1; shift
    "$@" >"$D/client.out" 2>&1; r=$?
    cat "$D/client.out"
    [ $r = 0 ] && return
    R=1
    { echo "[$part] exit $r"; grep -v '^ok\|^  \|^guestwin-client: .* 0 failed' "$D/client.out"; } >>"$D/failed"
}
G=''; P=''
trap 'kill $P $G 2>/dev/null; rm -rf "$D"' EXIT
chmod 700 "$D"
# a session of its own: $1 its folder, $2 the desktop its home chose, $3 more of its settings
start() {
    mkdir -p "$1/home/.config/lordos"; chmod 700 "$1"
    # the welcome tour already shown: its Help window would be one more window in the lists checked
    printf '{"schema": 13, "welcomeShown": true, "desktopChosen": true, "theme": "%s"%s}\n' "$2" "$3" >"$1/home/.config/lordos/settings.json"
    env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
        XDG_RUNTIME_DIR="$1" HOME="$1/home" LORD_GPU=0 LORD_GUESTWIN=1 LORD_GUESTWIN_PORT="$1/port" \
        ./build/lord-server --headless 1024x768 --theme "$THEME" --timeout 90 >"$1/server.log" 2>&1 &
    P=$!
}
start "$D" default ''
R=0
echo "== directly"
client "directly, default" ./build/guestwin-client --direct "$D/lordos-guestwin.sock"
[ -S "$D/lordos-guestwin.sock" ] && [ "$(stat -c %a "$D/lordos-guestwin.sock")" = 600 ] && echo "ok: the socket is 0600" || failed "directly, default" "the socket isn't 0600"
echo "== through lordos-guest"
( sleep 0.5; exec env XDG_RUNTIME_DIR="$D" HOME="$D/home" DISPLAY=:999 WAYLAND_DISPLAY=lordos-test-none XDG_CURRENT_DESKTOP=test ./build/lordos-guest --port "$D/agent.sock" ) >"$D/guest.log" 2>&1 &
G=$!
client "through lordos-guest" ./build/guestwin-client --host "$D/agent.sock"
kill $G 2>/dev/null; wait $G 2>/dev/null; G=''
echo "== the clipboard of a LordOS guest (lordos-guest on a pseudo-terminal as the port)"
client "the clipboard" env XDG_RUNTIME_DIR="$D" HOME="$D/home" ./build/guestwin-client --clip ./build/lordos-guest "$D/port"
if grep -qi "TypeError\|ReferenceError\|exception" "$D/server.log"; then failed "the first session" "a JS error in the session"; grep -i -A3 "TypeError\|ReferenceError\|exception" "$D/server.log" | head -20 | tee -a "$D/failed"; else echo "ok: no JS error in the session (apps mode on and off)"; fi
kill -0 $P 2>/dev/null || { failed "the first session" "lord-server is gone"; tail -30 "$D/server.log"; }
[ $R = 0 ] || { echo "-- server log"; grep -i "guestwin\|error\|exception" "$D/server.log" | tail -20; }
kill $P 2>/dev/null; wait $P 2>/dev/null; P=''
# $1 a name for this run, $2 the desktop, $3 more settings
other() {
    [ -f "../themes/$2/theme.bundle.js" ] || { echo "skipped: $1 (needs themes/$2/theme.bundle.js)"; return; }
    echo "== directly, $1"
    start "$D/$1" "$2" "$3"
    client "directly, $1" ./build/guestwin-client --direct "$D/$1/lordos-guestwin.sock"
    cat "$D/$1/server.log" "$D/$1/home/.cache/lordos/shell.log" 2>/dev/null >"$D/$1/all.log"
    # which desktop started is a line of the log ("js: theme .../<id>/theme.bundle.js loaded"), looked for in every log file:
    # a helper process writing at the same moment can take that line's first letter, and it is then filed in compositor.log
    if cat "$D/$1/server.log" "$D/$1"/home/.cache/lordos/*.log 2>/dev/null | grep -q "themes/$2/theme.bundle.js loaded"; then echo "ok: it was $2"
    else
        failed "directly, $1" "the session's logs don't say it started $2"
        { ls -la "$D/$1/home/.cache/lordos/"; cat "$D/$1/server.log" "$D/$1"/home/.cache/lordos/*.log | grep "theme" | cut -c1-200; } 2>&1 | tee -a "$D/failed"
    fi
    if grep -i "TypeError\|ReferenceError\|exception" "$D/$1/all.log" | head -5 | tee "$D/js" | grep .; then failed "directly, $1" "a JS error in the session"; cat "$D/js" >>"$D/failed"; fi
    kill $P 2>/dev/null; wait $P 2>/dev/null; P=''
}
other classic classic ''
other workspaces workspaces ''
other workspaces-tiled workspaces ', "workspaces": {"v": 1, "activities": [{"setup": true, "layouts": {"LORD-1": {"layout": "single"}}}]}'
other luna luna ''
other cube cube ''
[ $R = 0 ] || { echo "== what failed"; cat "$D/failed"; }
exit $R
