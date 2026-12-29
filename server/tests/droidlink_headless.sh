#!/bin/sh
# droidlink_headless.sh — Android's Settings → "Connected devices" opens LordOS's Bluetooth page (src/droid/droidlink.h,
# docs/ANDROID-BLUETOOTH.md part 1), against a headless build/lord-server-test (--test-hooks) in a private runtime folder and
# home. build/droidact-client link asks as Android's composer does: with no click, from another app's window, for another
# window than the clicked one, with an old click, with a fresh one, and twice with the same. Only the fresh one opens the
# page, once; Android always hears the same "none". An ordinary program that asks for the same app id gets an ordinary token
# and opens nothing. Run from server/. Exit 77 when something it needs is missing, 1 on a failure.
cd "$(dirname "$0")/.." || exit 1
SERVER=build/lord-server-test
THEME=../themes/default/theme.bundle.js
[ -x "$SERVER" ] && [ -x build/droidact-client ] && [ -f "$THEME" ] || { echo "skipped: needs $SERVER, build/droidact-client and $THEME"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/ldl.XXXXXX") || exit 1
chmod 700 "$D"
P=''
trap '[ -n "$P" ] && { kill $P 2>/dev/null; wait $P 2>/dev/null; }; rm -rf "$D"' EXIT
mkdir -p "$D/home/.config/lordos"
printf '{"schema": 9, "desktopChosen": true, "welcomeShown": true, "language": "en", "theme": "default"}\n' >"$D/home/.config/lordos/settings.json"
# outside the repository: a development build runs a theme there unchecked
{ cat "$THEME"; cat <<'EOF'
;(() => {
  const st = globalThis.lord.setText;
  globalThis.lord.setText = (n, t, ...a) => { if (/^Bluetooth$/.test(String(t))) console.log('LINK page ' + t); return st.call(globalThis.lord, n, t, ...a); };
})();
EOF
} >"$D/theme.js"
env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LORD_HEADLESS_DRAW=1 LANG=en_US.UTF-8 \
    "$SERVER" --headless 1280x800 --theme "$D/theme.js" --timeout 180 --user "$(id -un)" --test-hooks >"$D/server.log" 2>&1 &
P=$!
i=0
while [ $i -lt 160 ] && { [ ! -S "$D/wayland-0" ] || [ ! -S "$D/lordos-test-hooks.sock" ]; }; do sleep 0.25; i=$((i + 1)); done
[ -S "$D/wayland-0" ] && [ -S "$D/lordos-test-hooks.sock" ] || { echo "FAIL lord-server made no Wayland or test hooks socket"; tail -20 "$D/server.log"; exit 1; }
sleep 2
R=0
logs() { cat "$D/server.log" "$D/home/.cache/lordos/"*.log 2>/dev/null; }
ok() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: \"$2\", not \"$3\""; R=1; fi; }
says() { logs | grep -o "android: Bluetooth settings: .*" | sed 's/.*settings: //' | sort | uniq -c | sed 's/^ *//' | tr '\n' ';'; }
XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY=wayland-0 timeout 80 ./build/droidact-client link plain >"$D/plain.out" 2>&1
ok "an ordinary program: its clicks were made" $? 0
ok "an ordinary program: ordinary tokens" "$(grep -c '^ask .* token$' "$D/plain.out")" 7
ok "… and nothing opens" "$(says)$(logs | grep -c 'LINK page')" 0
XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY=wayland-0 timeout 80 ./build/droidact-client link >"$D/android.out" 2>&1
ok "Android: its clicks were made" $? 0
ok "Android always hears none" "$(grep -c '^ask .* none$' "$D/android.out")/$(grep -c '^ask ' "$D/android.out")" 7/7
ok "each refusal, and one opening" "$(says)" "2 no click of the person there just before;2 not Settings' window;1 opened;1 the window has no keyboard;"
# once in Settings' list and once as the open page's title (on any other page: only the list)
sleep 2
[ "$(logs | grep -c 'LINK page')" -ge 2 ] && echo "ok   Settings shows its Bluetooth page" || { echo "FAIL Settings' Bluetooth page isn't there"; R=1; }
kill -0 $P 2>/dev/null || { echo "FAIL lord-server died"; R=1; }
[ $R = 0 ] || { cat "$D/plain.out" "$D/android.out"; logs | tail -30; }
exit $R
