#!/bin/sh
# wltiming_headless.sh — build/wltiming-client (tests/wltiming_client.c) against a headless lord-server on the CPU path,
# in a private runtime folder and home (docs/WAYLAND.md, "Frame timing"):
#   globals   wp_fifo_manager_v1, wp_commit_timing_manager_v1, wp_tearing_control_manager_v1, wp_content_type_manager_v1
#   fifo      Mesa's FIFO present for 3 s, once the window is open: about the display's rate (75 a second here at most; 45
#             at least, but for the refreshes missed while lord-server's main thread had no processor), no update shown in the
#             same refresh as the one before, none left waiting; the same without fifo must share refreshes (the check works)
#   timing    targets 17–400 ms ahead: none presented before its target, none more than two refreshes after it, but for
#             the time lord-server's main thread had no processor (the kernel's count: tests/wltiming_client.c)
#   canfail   both with build/lord-server-test's main loop blocked for 50 ms, every two frames and at each target, asleep and
#             then busy: fewer than 45 a second, and every one of those frames late, must be found. Where lord-server had no
#             processor for 200 ms of the 2 s, or 10 ms of the 50, what isn't found is "skipped: this computer has no
#             processor to spare", with the number; skipped without build/lord-server-test
#   errors    each protocol error the four protocols define
#   destroy   a surface destroyed with updates held; nomap: a surface never on screen never stalls; hints: no error
#   vkcube    if vkcube and Mesa's lavapipe are installed: vkcube in FIFO mode binds fifo and commit timing, runs at about
#             the display's rate (WAYLAND_DEBUG kept in the log); skipped otherwise. A stall is lord-server's only when
#             vkcube had sent the frame in time and lord-server had a processor
# On a failure it prints what lord-server logged: its main thread's runs over 15 ms, with the JavaScript they were in.
# Run from server/ (tests/run_suites.sh does). Exit 77 when something it needs is missing (the theme bundle: npm run
# build; THEME=… names another), 1 on a failure or if lord-server didn't survive.
cd "$(dirname "$0")/.." || exit 1
THEME=${THEME:-../themes/default/theme.bundle.js}
[ -x build/lord-server ] && [ -x build/wltiming-client ] && [ -f "$THEME" ] || { echo "needs build/lord-server, build/wltiming-client and $THEME"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/lwt.XXXXXX") || exit 1
trap 'kill $P 2>/dev/null; [ -n "$KEEP" ] || rm -rf "$D"' EXIT
chmod 700 "$D"
cp "$THEME" "$D/theme.js"                   # outside the repository: a development build runs a theme there unchecked
P=''
# serve NAME BINARY [ARG…]: a server of its own in $D/NAME, its socket in S and its process in P
serve() {
    N="$D/$1"; B=$2
    shift 2
    mkdir -p "$N/home/.config/lordos"
    chmod 700 "$N"
    printf '{"schema": 9, "desktopChosen": true, "welcomeShown": true, "language": "en"}\n' >"$N/home/.config/lordos/settings.json"
    env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
        XDG_RUNTIME_DIR="$N" HOME="$N/home" LORD_GPU=0 LANG=en_US.UTF-8 LORD_HEADLESS_DRAW=1 LORD_STALL_MS=15 \
        "$B" --headless 1280x800 --theme "$D/theme.js" --timeout 180 "$@" >"$N/server.log" 2>&1 &
    P=$!
    i=0 S=''
    while [ $i -lt 120 ] && [ -z "$S" ]; do
        sleep 0.25
        S=$(ls "$N" 2>/dev/null | grep '^wayland-[0-9]*$' | head -1)
        i=$((i + 1))
    done
    [ -n "$S" ] || { echo "lord-server made no Wayland socket"; said; exit 1; }
    sleep 2                                 # the theme is up
}
# what this server logged, for a failure (its log goes to its home once it is up)
said() { echo "lord-server's log:"; cat "$N/server.log" "$N/home/.cache/lordos/compositor.log" 2>/dev/null | cut -c1-300 | tail -40; }
R=0
fail() { echo "FAIL $*"; R=1; }
want() { [ -z "$WLT_ONLY" ] || printf ',%s,' "$WLT_ONLY" | grep -q ",$1,"; }
client() { XDG_RUNTIME_DIR="$N" WAYLAND_DISPLAY="$S" ./build/wltiming-client "$@"; }

serve main ./build/lord-server
if want globals; then client globals || fail "globals"; fi
if want fifo; then
    out=$(client fifo 3) || fail "fifo: the client"
    echo "$out"
    rate=$(echo "$out" | sed -n 's/.*= \([0-9]*\)\.[0-9] per second.*/\1/p')
    own=$(echo "$out" | sed -n 's/.* per second, \([0-9]*\)\.[0-9] without the .*/\1/p')
    [ -n "$rate" ] && [ -n "$own" ] && [ "$own" -ge 45 ] && [ "$rate" -le 75 ] || fail "fifo: $rate commits a second, $own with the processor"
    off=$(client fifo 2 off) || fail "fifo off: the client"
    echo "$off"
    shared=$(echo "$off" | sed -n 's/.*; \([0-9]*\) presented in the same refresh.*/\1/p')
    [ -n "$shared" ] && [ "$shared" -gt 0 ] || fail "fifo off: no update shared a refresh (the check can't fail)"
fi
if want timing; then client timing || fail "timing"; fi
if want errors; then
    for k in fifo-twice timer-twice tearing-twice ctype-twice timestamp-twice bad-nsec fifo-destroyed timer-destroyed; do
        client errors $k || fail "errors $k"
    done
fi
if want destroy; then client destroy || fail "destroy"; fi
if want nomap; then client nomap || fail "nomap"; fi
if want hints; then client hints || fail "hints"; fi
if want vkcube; then
    if command -v vkcube >/dev/null 2>&1 && ls /usr/share/vulkan/icd.d/lvp_icd*.json >/dev/null 2>&1; then
        icd=$(ls /usr/share/vulkan/icd.d/lvp_icd*.json | grep -v i686 | head -1)
        XDG_RUNTIME_DIR="$N" WAYLAND_DISPLAY="$S" ./build/wltiming-client watch "$D/cpu.txt" &      # (not client: W is it)
        W=$!
        XDG_RUNTIME_DIR="$N" WAYLAND_DISPLAY="$S" VK_ICD_FILENAMES="$icd" WAYLAND_DEBUG=1 \
            timeout 4 vkcube --wsi wayland --present_mode 2 >"$D/vkcube.out" 2>"$D/vkcube.log"
        binds=$(grep -c 'wl_registry#[0-9]*\.bind([0-9]*, "wp_\(fifo_manager\|commit_timing_manager\)_v1"' "$D/vkcube.log")
        barriers=$(grep -c 'wp_fifo_v1#[0-9]*\.wait_barrier()' "$D/vkcube.log")
        stamps=$(grep -c 'wp_commit_timer_v1#[0-9]*\.set_timestamp(' "$D/vkcube.log")
        kill $W 2>/dev/null
        wait $W 2>/dev/null
        # the frames shown, how many a second and the stalls (WAYLAND_DEBUG, the presentation feedback's times)
        stat=$(./build/wltiming-client vkcube "$D/vkcube.log" "$D/cpu.txt") || fail "vkcube: its log"
        set -- $stat
        echo "vkcube (FIFO, lavapipe): binds $binds of fifo/commit-timing, $barriers wait_barrier, $stamps set_timestamp; $1 frames presented, $2 a second, $3 stalls of lord-server"
        [ "$binds" -ge 2 ] || fail "vkcube: did not bind fifo and commit timing"
        [ "$barriers" -ge 10 ] || fail "vkcube: no FIFO barriers"
        [ "${2:-0}" -ge 45 ] && [ "$2" -le 75 ] || fail "vkcube: $2 frames a second"
        [ "${3:-99}" -le 2 ] || fail "vkcube: $3 stalls"
        [ -n "$WLT_VKLOG" ] && cp "$D/vkcube.log" "$WLT_VKLOG"
    else echo "vkcube: skipped: needs vkcube and Mesa's lavapipe (mesa-vulkan-drivers)"; fi
fi
kill -0 $P 2>/dev/null || fail "lord-server died"
[ $R = 0 ] || said
if want canfail; then
    if [ -x build/lord-server-test ]; then
        kill $P 2>/dev/null
        wait $P 2>/dev/null
        serve canfail ./build/lord-server-test --test-hooks
        for k in sleep spin; do
            out=$(client fifo 2 $k) || fail "fifo $k: the client"
            echo "$out"
            own=$(echo "$out" | sed -n 's/.* per second, \([0-9]*\)\.[0-9] without the .*/\1/p')
            none=$(echo "$out" | sed -n 's/.* without the \([0-9]*\) ms of .*/\1/p')
            if [ -n "$own" ] && [ "$own" -ge 45 ] && [ "${none:-0}" -ge 200 ]; then
                echo "skipped: this computer has no processor to spare: lord-server had none for $none ms of 2 s, so $own a second can't be judged"
            else [ -n "$own" ] && [ "$own" -lt 45 ]; fi || { fail "fifo $k: the check can't fail"; said; }
            client timing $k || { fail "timing $k: the check can't fail"; said; }
        done
    else echo "canfail: skipped: needs build/lord-server-test"; fi
fi
[ $R = 0 ] && echo "wltiming: ok"
exit $R
