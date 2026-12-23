#!/bin/sh
# theme_home_headless.sh — the desktop a session starts with is the one chosen in its own home ($HOME), never in the home
# of the account that runs it (main.c chosen_theme): a headless lord-server with a private home, asked for Flow, starts
# Classic when that home's settings.json says so and Flow when it names none, whatever desktop the person running the
# tests uses. It read the account's home before, so every headless test followed the developer's own desktop.
# Run from server/. Exit 77 without build/lord-server or the bundles, 1 on a failure.
cd "$(dirname "$0")/.." || exit 1
for t in default classic; do [ -f "../themes/$t/theme.bundle.js" ] || { echo "needs themes/$t/theme.bundle.js (npm run build)"; exit 77; }; done
[ -x build/lord-server ] || { echo "needs build/lord-server"; exit 77; }
R=0
# one session: $1 the settings.json, $2 the desktop that must be loaded
one() {
    D=$(mktemp -d "${TMPDIR:-/tmp}/lth.XXXXXX") || exit 1
    chmod 700 "$D"; mkdir -p "$D/home/.config/lordos"
    printf '%s\n' "$1" >"$D/home/.config/lordos/settings.json"
    env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
        XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 \
        ./build/lord-server --headless 1024x768 --theme ../themes/default/theme.bundle.js --timeout 60 >"$D/server.log" 2>&1 &
    P=$!
    i=0; got=''
    while [ $i -lt 100 ] && [ -z "$got" ] && kill -0 $P 2>/dev/null; do
        sleep 0.5; i=$((i + 1))
        # (every log file: a helper writing at the same moment can take the line's first letter, and it is filed elsewhere)
        got=$(cat "$D"/home/.cache/lordos/*.log "$D/server.log" 2>/dev/null | sed -n 's#.*s: theme .*/\([a-z]*\)/theme.bundle.js loaded.*#\1#p' | head -1)
    done
    kill $P 2>/dev/null; wait $P 2>/dev/null
    if [ "$got" = "$2" ]; then echo "ok   $1 starts $2"; else echo "FAIL $1 started '${got:-nothing}', not $2"; tail -5 "$D/server.log"; R=1; fi
    rm -rf "$D"
}
one '{"schema": 13, "welcomeShown": true, "desktopChosen": true, "theme": "classic"}' classic
one '{"schema": 13, "welcomeShown": true, "desktopChosen": true, "theme": null}' default
exit $R
