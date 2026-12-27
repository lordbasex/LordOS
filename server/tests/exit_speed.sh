#!/bin/sh
# exit_speed.sh — a headless lord-server with the default theme, told to end (SIGTERM, as a shutdown does): it exits with 0,
# with the session marked clean on the disk and settings.json readable by its owner only (#638), and says how long closing took. Fails when the JavaScript part takes longer than
# EXIT_JS_MS (20 ms by default) in every one of three runs: giving the whole heap back object by object cost 80 to 200 ms of
# each shutdown (#500, js_exit). Exits with 77 without build/lord-server or the default theme. About 25 s. Run from server/
# (tests/run_suites.sh).
cd "$(dirname "$0")/.." || exit 1
ROOT=$(cd .. && pwd)
[ -x build/lord-server ] && [ -f "$ROOT/themes/default/theme.bundle.js" ] || exit 77
T="$(pwd)/build/exit-speed"                 # kept and used again by the next run: nothing to delete
mkdir -p "$T" && chmod 700 "$T" || exit 1
P=
trap '[ -z "$P" ] || kill $P 2>/dev/null' EXIT
best=
for i in 1 2 3; do
    H="$T/h$i"
    mkdir -p "$H/.config/lordos"
    find "$H" -name compositor.log | while read -r f; do : >"$f"; done      # only this run's lines
    printf '{"schema": 9, "desktopChosen": true, "language": "en"}\n' >"$H/.config/lordos/settings.json"
    chmod 644 "$H/.config/lordos/settings.json"      # as an earlier version left it (#638)
    env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
        XDG_RUNTIME_DIR="$T" HOME="$H" LORD_GPU=0 LANG=en_US.UTF-8 \
        ./build/lord-server --headless 1280x800 --theme "$ROOT/themes/default/theme.bundle.js" --timeout 120 >"$H/log" 2>&1 &
    P=$!
    n=0
    until grep -qs 'sessionSaved' "$H/.config/lordos/settings.json" || [ $n -ge 60 ]; do sleep 0.5; n=$((n + 1)); done
    mode=$(stat -c %a "$H/.config/lordos/settings.json")
    sleep 1
    kill -TERM $P
    wait $P
    rc=$?
    P=
    [ $rc = 0 ] || { echo "FAIL run $i: lord-server ended with $rc"; tail -5 "$H/log"; exit 1; }
    line=$(cat "$H/log" $(find "$H" -name compositor.log) | grep -a 'the session closed in' | tail -1)
    ms=$(printf '%s' "$line" | sed -n 's/.*JavaScript \([0-9]*\)).*/\1/p')
    [ -n "$ms" ] || { echo "FAIL run $i: no \"the session closed in\" line"; exit 1; }
    grep -q '"clean": *true' "$H/.config/lordos/settings.json" || { echo "FAIL run $i: the session is not marked clean on the disk"; exit 1; }
    mode="$mode $(stat -c %a "$H/.config/lordos/settings.json")"
    [ "$mode" = "600 600" ] || { echo "FAIL run $i: settings.json's mode is $mode while in use and at the end, not 600"; exit 1; }
    echo "ok   run $i:${line##*lord-server:}"
    [ -n "$best" ] && [ "$best" -le "$ms" ] || best=$ms
done
[ "$best" -le "${EXIT_JS_MS:-20}" ] || { echo "FAIL the JavaScript part of the exit took $best ms at best"; exit 1; }
