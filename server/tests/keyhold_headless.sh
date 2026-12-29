#!/bin/sh
# keyhold_headless.sh — an arrow held down in a Linux window (GitHub #484): build/keyhold-client against a headless
# build/lord-server-test with --test-hooks (src/testhooks.h "own": evdev events of this computer's own keyboard), Flow's
# bundle, on the CPU path, in a private runtime folder and home. Never against a live session. Run from server/
# (tests/run_suites.sh does). KEYHOLD_THEME=<id> for another theme. Exit 77 when something it needs is missing (the theme
# bundle: npm run build; build/lord-server-test, build/keyhold-client), 1 on a failure or if lord-server died.
cd "$(dirname "$0")/.." || exit 1
THEME=../themes/${KEYHOLD_THEME:-default}/theme.bundle.js
[ -x build/lord-server-test ] && [ -x build/keyhold-client ] && [ -f "$THEME" ] || { echo "skipped: needs build/lord-server-test, build/keyhold-client and $THEME"; exit 77; }
P='' D=''
stop() { [ -n "$P" ] && { kill $P 2>/dev/null; sleep 0.3; kill -9 $P 2>/dev/null; }; [ -n "$D" ] && rm -rf "$D"; P='' D=''; }
trap stop EXIT
D=$(mktemp -d "${TMPDIR:-/tmp}/lkh.XXXXXX") || exit 1
mkdir -p "$D/home/.config/lordos"
chmod 700 "$D"
printf '{"schema": 9, "desktopChosen": true, "language": "en", "welcomeShown": true}\n' >"$D/home/.config/lordos/settings.json"
env -u WAYLAND_DISPLAY -u DISPLAY -u XAUTHORITY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS -u PIPEWIRE_REMOTE \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LORD_HEADLESS_DRAW=1 LANG=en_US.UTF-8 \
    ./build/lord-server-test --headless 1366x768 --theme "$THEME" --timeout 150 --user "$(id -un)" --test-hooks >"$D/server.log" 2>&1 &
P=$!
i=0 S=''
while [ $i -lt 160 ] && [ -z "$S" ]; do
    sleep 0.25
    S=$(ls "$D" 2>/dev/null | grep '^wayland-[0-9]*$' | head -1)
    i=$((i + 1))
done
[ -n "$S" ] || { echo "lord-server made no Wayland socket"; tail -20 "$D/server.log"; exit 1; }
sleep 2.5                                   # the theme is up
R=0
XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY="$S" KEYHOLD_W=1366 KEYHOLD_H=768 ./build/keyhold-client
r=$?
[ $r -eq 77 ] && exit 77
[ $r -eq 0 ] || R=1
kill -0 $P 2>/dev/null || { echo "lord-server is gone"; R=1; }
[ $R -eq 0 ] || tail -20 "$D/server.log"
exit $R
