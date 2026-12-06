#!/bin/sh
# fskbd_headless.sh — the keyboard with a Linux window full screen on one of several displays (0.8.10, full screen in its
# own desktop; src/wl/fsfocus.h): build/fskbd-client against a headless build/lord-server-test with --test-hooks
# (src/testhooks.h: "displays 3" splits the screen into three displays; the pointer, the buttons and the keys), Flow's
# bundle with a hook that opens the Calculator on the third display, on the CPU path, in a private runtime folder and
# home; then build/fskbd-x11, the same with X11 windows under Xwayland, where Xwayland and libxcb are installed. The maintainer's report on ws229: a video full screen on one monitor kept the keys after a click into a terminal
# on another one. Never against a live session. Run from server/ (tests/run_suites.sh does). Exit 77 when something it
# needs is missing (the theme bundle: npm run build; build/lord-server-test, build/fskbd-client), 1 on a failure or if
# lord-server died. On a failure (or with FSKBD_DEBUG=1) it shows the theme's keyboard choices and the server's log.
cd "$(dirname "$0")/.." || exit 1
THEME=../themes/default/theme.bundle.js
[ -x build/lord-server-test ] && [ -x build/fskbd-client ] && [ -f "$THEME" ] || { echo "skipped: needs build/lord-server-test, build/fskbd-client and $THEME"; exit 77; }
W=3840 H=800
P='' D=''
stop() { [ -n "$P" ] && { kill $P 2>/dev/null; sleep 0.3; kill -9 $P 2>/dev/null; }; [ -n "$D" ] && rm -rf "$D"; P='' D=''; }
trap stop EXIT
D=$(mktemp -d "${TMPDIR:-/tmp}/lfk.XXXXXX") || exit 1
mkdir -p "$D/home/.config/lordos"
chmod 700 "$D"
printf '{"schema": 9, "desktopChosen": true, "language": "en", "welcomeShown": true}\n' >"$D/home/.config/lordos/settings.json"
cp "$THEME" "$D/theme.js"
# the Calculator on the third display once there are three (the hooks' "displays 3"), and each keyboard choice logged
cat >>"$D/theme.js" <<JS
;(() => {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const focus = lord.wayland.focus;
  lord.wayland.focus = (id, t) => { lord.log('FSKBD focus ' + id); return focus(id, t); };
  let opened = false;
  const tick = () => {
    if (!opened && (lord.screen.displays || []).length === 3) {
      opened = true;
      sdk.wm.open('calculator', { frame: { x: $((W * 2 / 3 + 300)), y: 200, w: 360, h: 440 } });
      return;
    }
    if (!opened) setTimeout(tick, 100);
  };
  setTimeout(tick, 100);
})();
JS
env -u WAYLAND_DISPLAY -u DISPLAY -u XAUTHORITY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LORD_HEADLESS_DRAW=1 LANG=en_US.UTF-8 \
    ./build/lord-server-test --headless ${W}x$H --theme "$D/theme.js" --timeout 150 --user "$(id -un)" --test-hooks >"$D/server.log" 2>&1 &
P=$!
i=0 S=''
while [ $i -lt 120 ] && [ -z "$S" ]; do
    sleep 0.25
    S=$(ls "$D" 2>/dev/null | grep '^wayland-[0-9]*$' | head -1)
    i=$((i + 1))
done
[ -n "$S" ] || { echo "lord-server made no Wayland socket"; tail -20 "$D/server.log"; exit 1; }
sleep 2.5                                   # the theme is up
R=0
XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY="$S" FSKBD_W=$W FSKBD_H=$H FSKBD_LORD_X=$((W * 2 / 3 + 480)) FSKBD_LORD_Y=420 \
    ./build/fskbd-client
r=$?
[ $r -eq 77 ] && exit 77
[ $r -eq 0 ] || R=1
# the same with X11 apps (an X11 Chromium, an xterm), where Xwayland and libxcb are installed
if [ -x build/fskbd-x11 ] && command -v Xwayland >/dev/null 2>&1; then
    X=$(cat "$D/server.log" "$D/home/.cache/lordos/compositor.log" 2>/dev/null | sed -n 's/.*xwayland: DISPLAY=\(:[0-9]*\).*/\1/p' | head -1)
    if [ -n "$X" ]; then
        env -u WAYLAND_DISPLAY XDG_RUNTIME_DIR="$D" DISPLAY="$X" XAUTHORITY="$D/lord-xauth.${X#:}" FSKBD_W=$W FSKBD_H=$H ./build/fskbd-x11 || R=1
    else echo "X11 part skipped: lord-server opened no X socket"; fi
else echo "X11 part skipped: needs build/fskbd-x11 (libxcb1-dev) and Xwayland"; fi
if [ -n "$FSKBD_DEBUG" ] || [ $R -ne 0 ]; then
    grep -a 'FSKBD' "$D/home/.cache/lordos/shell.log" 2>/dev/null | tail -60
    tail -40 "$D/server.log"
fi
kill -0 $P 2>/dev/null || { echo "lord-server is gone"; tail -20 "$D/server.log"; R=1; }
exit $R
