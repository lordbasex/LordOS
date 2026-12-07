#!/bin/sh
# text_node_leak_headless.sh — a text React takes out by itself goes from lord-server too (runtime/index.js removeHost).
# React 19 never calls detachDeletedInstance for a text instance: one taken out alone from a parent that stays was only
# detached, and lord-server kept it for the whole session. A headless lord-server on the CPU path runs the scene of
# tests/text_node_leak_scene.mjs (a lone text, a count, a list of strings, a portal's texts in a layer, CYCLES times;
# then TCYCLES transitions cut by a click, whose thrown-away renders' nodes must be destroyed at the next commit) and
# lord.stats().nodes, its own count of live nodes, must be the same after the cycles as before. The runtime without
# the fix must leak, so the test shows the bug it guards against. Run from server/ (tests/run_suites.sh does). Exit 77
# without build/lord-server or node and esbuild (npm install), 1 on a failure.
cd "$(dirname "$0")/.." || exit 1
[ -x build/lord-server ] || { echo "needs build/lord-server"; exit 77; }
command -v node >/dev/null 2>&1 || { echo "needs node"; exit 77; }
CYCLES=${CYCLES:-500}
TCYCLES=${TCYCLES:-100}
export CYCLES TCYCLES
D=$(mktemp -d "${TMPDIR:-/tmp}/lleak.XXXXXX") || exit 1
P=
trap 'kill $P 2>/dev/null; rm -rf "$D"' EXIT
chmod 700 "$D"
node tests/text_node_leak_scene.mjs "$D/themes" >"$D/scene.log" 2>&1 || { cat "$D/scene.log"; echo "needs esbuild (npm install)"; exit 77; }
R=0
for kind in fixed unfixed; do
    H="$D/home-$kind"
    mkdir -p "$H/.config/lordos"
    printf '{"schema": 9, "desktopChosen": true, "welcomeShown": true, "language": "en"}\n' >"$H/.config/lordos/settings.json"
    env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
        XDG_RUNTIME_DIR="$D" HOME="$H" LORD_GPU=0 LANG=en_US.UTF-8 LORD_HEADLESS_DRAW=1 \
        ./build/lord-server --headless 800x600 --theme "$D/themes/$kind/theme.bundle.js" --timeout 120 >"$D/server-$kind.log" 2>&1 &
    P=$!
    LOG="$H/.cache/lordos/shell.log"
    i=0
    while [ $i -lt 220 ] && kill -0 $P 2>/dev/null && ! grep -q "LEAK done" "$LOG" 2>/dev/null; do sleep 0.5; i=$((i + 1)); done
    kill $P 2>/dev/null
    wait $P 2>/dev/null
    P=
    line=$(grep -h "LEAK nodes" "$LOG" 2>/dev/null | sed 's/.*LEAK nodes //')
    [ -n "$line" ] || { echo "FAIL $kind: the scene did not finish"; tail -20 "$LOG" "$D/server-$kind.log" 2>/dev/null; R=1; continue; }
    before=$(echo "$line" | sed 's/.*before=\([0-9]*\).*/\1/')
    after=$(echo "$line" | sed 's/.*after=\([0-9]*\).*/\1/')
    if [ "$kind" = fixed ]; then
        unplaced=$(echo "$line" | sed 's/.*unplaced=\([0-9-]*\).*/\1/')
        if [ "$after" -eq "$before" ]; then echo "ok   lord-server's live nodes: $before before $CYCLES add/remove cycles of texts and $TCYCLES cut transitions, $after after"
        else echo "FAIL lord-server's live nodes: $before before the cycles, $after after"; R=1; fi
        # nothing is shown if React never threw a render away: the transitions must have been cut
        if [ "$unplaced" -gt 0 ]; then echo "ok   $unplaced nodes of renders React threw away were destroyed"
        else echo "FAIL no transition was cut ($unplaced nodes of thrown-away renders): the scene no longer tests that"; R=1; fi
    else
        if [ "$after" -ge $((before + CYCLES)) ]; then echo "ok   the runtime as it was leaks: $before nodes before, $after after (the bug this guards against)"
        else echo "FAIL the runtime without the fix did not leak ($before then $after): the scene no longer shows the bug"; R=1; fi
    fi
    if grep -q -e "crashed:" -e "recovery screen" "$LOG" "$D/server-$kind.log" 2>/dev/null; then echo "FAIL $kind: a crash or the recovery screen"; R=1; fi
done
exit $R
