#!/bin/sh
# droidclip_headless.sh — the host side of the Android clipboard rule (src/wl/wl.c, hook X29; docs/ANDROID.md): a
# headless build/lord-server-test runs the default theme; build/droidclip-client opens an ordinary connection and a
# second one in the "lordos.android" security context and checks that lord-server takes a set_selection from the
# Android connection only while its window has the keyboard, while an ordinary client's is taken without focus.
# Run from server/. Exit 77 when something it needs is missing, 1 on a failure.
cd "$(dirname "$0")/.." || exit 1
THEME=../themes/default/theme.bundle.js
[ -x build/lord-server-test ] && [ -x build/droidclip-client ] && [ -f "$THEME" ] || { echo "skipped: needs build/lord-server-test, build/droidclip-client and $THEME"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/ldc.XXXXXX") || exit 1
chmod 700 "$D"
mkdir -p "$D/home/.config/lordos"
P=''
trap '[ -n "$P" ] && { kill $P 2>/dev/null; sleep 0.3; kill -9 $P 2>/dev/null; }; rm -rf "$D"' EXIT
printf '{"schema": 9, "desktopChosen": true, "language": "en", "welcomeShown": true}\n' >"$D/home/.config/lordos/settings.json"
env -u WAYLAND_DISPLAY -u DISPLAY -u XAUTHORITY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LANG=en_US.UTF-8 \
    ./build/lord-server-test --headless 1280x800 --theme "$THEME" --timeout 120 --user "$(id -un)" --test-hooks >"$D/server.log" 2>&1 &
P=$!
i=0 S=''
while [ $i -lt 120 ] && [ -z "$S" ]; do
    sleep 0.25
    S=$(ls "$D" 2>/dev/null | grep '^wayland-[0-9]*$' | head -1)
    i=$((i + 1))
done
[ -n "$S" ] || { echo "lord-server made no Wayland socket"; tail -20 "$D/server.log"; exit 1; }
XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY="$S" timeout 60 ./build/droidclip-client >"$D/out" 2>&1
r=$?
cat "$D/out"
kill -0 $P 2>/dev/null || { echo "FAIL: lord-server died"; tail -20 "$D/server.log"; exit 1; }

# The X11 side (src/wl/xwm.c, hook X30): an X11 app's clipboard that carries x-kde-passwordManagerHint is secret and
# never offered to Android; a plain one is. Needs Xwayland and the xcb owner (skipped otherwise). The owner sets the
# CLIPBOARD first, then the observer maps a focused Android window and checks what it was offered.
if [ "$r" -eq 0 ] && [ -x build/droidclip-x11own ] && command -v Xwayland >/dev/null 2>&1; then
    X=$(cat "$D/server.log" "$D/home/.cache/lordos/compositor.log" 2>/dev/null | sed -n 's/.*xwayland: DISPLAY=\(:[0-9]*\).*/\1/p' | head -1)
    if [ -n "$X" ]; then
        for mode in plain secret; do   # the positive control (plain reaches Android) first, so a failed import can't pass as "nothing"
            [ "$mode" = secret ] && arg=secret || arg=''
            env -u WAYLAND_DISPLAY XDG_RUNTIME_DIR="$D" DISPLAY="$X" XAUTHORITY="$D/lord-xauth.${X#:}" \
                ./build/droidclip-x11own $arg >"$D/own-$mode" 2>&1 &
            OW=$!
            own_ok=''
            j=0; while [ $j -lt 40 ] && [ -z "$own_ok" ]; do sleep 0.1; grep -q owned "$D/own-$mode" 2>/dev/null && own_ok=1; j=$((j + 1)); done
            if [ -z "$own_ok" ]; then echo "X11 $mode part skipped: the xcb owner did not take the CLIPBOARD"; cat "$D/own-$mode"; kill $OW 2>/dev/null; continue; fi
            XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY="$S" timeout 30 ./build/droidclip-client x11$mode >"$D/out-$mode" 2>&1
            [ $? -eq 0 ] || r=1
            cat "$D/out-$mode"
            kill $OW 2>/dev/null; wait $OW 2>/dev/null
        done
    else echo "X11 part skipped: lord-server opened no X socket"; fi
else [ "$r" -eq 0 ] && echo "X11 part skipped: needs build/droidclip-x11own (libxcb) and Xwayland"; fi
kill -0 $P 2>/dev/null || { echo "FAIL: lord-server died"; tail -20 "$D/server.log"; exit 1; }
exit $r
