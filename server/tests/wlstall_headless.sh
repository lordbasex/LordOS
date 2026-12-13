#!/bin/sh
# wlstall_headless.sh [flood] — a busy client across a lord-server that is stopped for 2 s, four times
# (tests/wlstall_client.c, build/wlstall-client): a headless lord-server of its own on the CPU path, in a private runtime
# folder and home, is the only process that gets SIGSTOP and SIGCONT. Never against a live session.
#   (nothing)  8 windows at 120 frames a second that read nothing for 300 ms after each stop: the client stays
#              connected and libwayland says nothing (with its default buffer of 4096 bytes per client it was closed at
#              the first stop: "Data too big for buffer", "error in client communication");
#   flood      16 windows at 1000 frames a second that read nothing for a second: more than lord-server keeps for a
#              client (WL_CLIENT_BUFFER_MAX in src/wl/wl.c). That client must be closed, at that size, and lord-server
#              goes on.
# Run from server/ (tests/run_suites.sh does). Exit 77 when something it needs is missing (the theme bundle: npm run
# build), 1 on a failure or if lord-server didn't survive. WLSTALL_DEBUG=1 shows lord-server's log; WLSTALL_ARGS
# ("windows fps ms") replaces the client's numbers.
cd "$(dirname "$0")/.." || exit 1
THEME=../themes/default/theme.bundle.js
CLIENT=${WLSTALL_CLIENT:-build/wlstall-client}
SERVER=${WLSTALL_SERVER:-build/lord-server}
[ -x "$SERVER" ] && [ -x "$CLIENT" ] && [ -f "$THEME" ] || { echo "needs $SERVER, $CLIENT and $THEME"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/lst.XXXXXX") || exit 1
P=''
trap '[ -n "$P" ] && { kill -CONT $P 2>/dev/null; kill $P 2>/dev/null; }; rm -rf "$D"' EXIT
mkdir -p "$D/home/.config/lordos"
chmod 700 "$D"
echo '{"schema": 9, "desktopChosen": true, "welcomeShown": true, "language": "en"}' >"$D/home/.config/lordos/settings.json"
env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LORD_HEADLESS_DRAW=1 \
    "$SERVER" --headless 1280x800 --theme "$THEME" --timeout 60 >"$D/server.log" 2>&1 &
P=$!
i=0 S=''
while [ $i -lt 120 ] && [ -z "$S" ]; do
    sleep 0.25
    S=$(ls "$D" 2>/dev/null | grep '^wayland-[0-9]*$' | head -1)
    i=$((i + 1))
done
[ -n "$S" ] || { echo "lord-server made no Wayland socket"; tail -20 "$D/server.log"; exit 1; }
sleep 2                                     # the theme is up
MODE=${1:-steady}
case $MODE in flood) ARGS=${WLSTALL_ARGS:-16 1000 1000} ;; steady) ARGS=${WLSTALL_ARGS:-8 120 300} ;; *) echo "usage: $0 [flood]"; exit 1 ;; esac
XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY="$S" "$CLIENT" $P $ARGS >"$D/client.out" 2>&1
C=$?
kill -CONT $P 2>/dev/null
sleep 0.5
LOGS="$D/server.log $D/home/.cache/lordos/compositor.log"
[ -n "$WLSTALL_DEBUG" ] && tail -40 $LOGS 2>/dev/null
# libwayland's own words for a client it closed because its events did not fit
SAID=$(grep -h "Data too big for buffer\|error in client communication" $LOGS 2>/dev/null | head -4)
R=0
if [ "$MODE" = flood ]; then
    # the client is closed (its own checks fail: that is the point), at lord-server's limit and not at libwayland's 4096
    LIMIT=$(sed -n 's/^#define WL_CLIENT_BUFFER_MAX (\([0-9]*\) \* 1024)$/\1/p' src/wl/wl.c)
    [ -n "$LIMIT" ] || { echo "no WL_CLIENT_BUFFER_MAX in src/wl/wl.c"; R=1; LIMIT=0; }
    if [ $C -eq 1 ] && echo "$SAID" | grep -q "> $((LIMIT * 1024)))"; then echo "ok   a client that reads nothing is closed at $LIMIT KiB of events"
    else echo "FAIL a client that reads nothing should be closed at $LIMIT KiB of events (client exit $C)"; cat "$D/client.out"; echo "$SAID"; R=1; fi
else
    cat "$D/client.out"
    [ $C -eq 0 ] || R=1
    [ -z "$SAID" ] || { echo "FAIL libwayland closed a client:"; echo "$SAID"; R=1; }
fi
kill -0 $P 2>/dev/null || { echo "lord-server is gone"; R=1; }
exit $R
