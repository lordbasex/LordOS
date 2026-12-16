#!/bin/sh
# emojikbd_headless.sh — the emoji and clipboard panels over an isolated LordOS app take the keyboard (E-1, QA Round 7
# and 8): build/emojikbd-client (a Wayland window with app_id "calendar", as an isolated app reaches the desktop) against a
# headless build/lord-server-test with --test-hooks (src/testhooks.h: the keys go in as a real keyboard's, through wl.c's
# routing), Flow's bundle, on the CPU path, in a private runtime folder and home. The client checks that the app loses
# the keys while the panel shows and gets none of what is typed there, and that the pick reaches it as a real Ctrl+V
# (E-2: Ctrl's key too, for an app that follows it; a Qt-like field with text-input-v3 too); this script checks the shell's side: the panels'
# search fields showed "sol" and "hel", and the Wayland keyboard went to nobody and back. Never against a live session. Run from
# server/ (tests/run_suites.sh does). Exit 77 when something it needs is missing (the theme bundle: npm run build;
# build/lord-server-test, build/emojikbd-client), 1 on a failure or if lord-server died. With EMOJIKBD_DEBUG=1 (or on a
# failure) it shows the theme's keyboard choices and the server's log.
cd "$(dirname "$0")/.." || exit 1
THEME=../themes/default/theme.bundle.js
[ -x build/lord-server-test ] && [ -x build/emojikbd-client ] && [ -f "$THEME" ] || { echo "skipped: needs build/lord-server-test, build/emojikbd-client and $THEME"; exit 77; }
P='' D=''
stop() { [ -n "$P" ] && { kill $P 2>/dev/null; sleep 0.3; kill -9 $P 2>/dev/null; }; [ -n "$D" ] && rm -rf "$D"; P='' D=''; }
trap stop EXIT
D=$(mktemp -d "${TMPDIR:-/tmp}/lek.XXXXXX") || exit 1
mkdir -p "$D/home/.config/lordos"
chmod 700 "$D"
printf '{"schema": 9, "desktopChosen": true, "language": "en", "welcomeShown": true}\n' >"$D/home/.config/lordos/settings.json"
cp "$THEME" "$D/theme.js"
# each keyboard choice of the shell logged, and the text "sol" when a node shows exactly that (the panel's search field:
# nothing else on the desktop says it)
cat >>"$D/theme.js" <<'JS'
;(() => {
  const focus = lord.wayland.focus;
  lord.wayland.focus = (id, t) => { lord.log('EMOJIKBD focus ' + id); return focus(id, t); };
  const setText = lord.setText;
  lord.setText = (id, text) => { if (text === 'sol' || text === 'hel') lord.log('EMOJIKBD field ' + text); return setText(id, text); };
  // the control: a LordOS window (in the shell's own process) with a field of its own, under the client's window; once
  // that closes, the panel must still type into it as before. The field takes the keys whenever its window is in front
  // and logs each character it gets.
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const tok = {};
  const field = (e) => { const ch = e.char || e.text || ''; if (ch) lord.log('EMOJIKBD native ' + JSON.stringify(ch)); return true; };
  sdk.clipboard.set('hello-clip');                     // the clipboard panel's latest item
  const Field = () => {
    if (sdk.useAppFocused() && sdk.textFocusOwner() !== tok) setTimeout(() => sdk.takeTextFocus(tok, field), 0);
    return null;
  };
  sdk.registerBuiltinApp({ id: 'emojikbdnative', name: 'Native field', Component: Field });
  setTimeout(() => { sdk.wm.open('emojikbdnative', { frame: { x: 700, y: 120, w: 420, h: 300 } }); lord.log('EMOJIKBD opened'); }, 300);
})();
JS
env -u WAYLAND_DISPLAY -u DISPLAY -u XAUTHORITY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LORD_HEADLESS_DRAW=1 LANG=en_US.UTF-8 \
    ./build/lord-server-test --headless 1280x800 --theme "$D/theme.js" --timeout 90 --user "$(id -un)" --test-hooks >"$D/server.log" 2>&1 &
P=$!
i=0 S=''
while [ $i -lt 120 ] && [ -z "$S" ]; do
    sleep 0.25
    S=$(ls "$D" 2>/dev/null | grep '^wayland-[0-9]*$' | head -1)
    i=$((i + 1))
done
[ -n "$S" ] || { echo "lord-server made no Wayland socket"; tail -20 "$D/server.log"; exit 1; }
LOG="$D/home/.cache/lordos/shell.log"
i=0                                         # the theme is up and its LordOS window open, under the client's to come
while [ $i -lt 120 ] && ! grep -aq 'EMOJIKBD opened' "$LOG" 2>/dev/null; do sleep 0.25; i=$((i + 1)); done
sleep 1
R=0
XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY="$S" ./build/emojikbd-client
r=$?
[ $r -eq 77 ] && exit 77
[ $r -eq 0 ] || R=1
# (E-2, QA Round 12) a window of a client that takes each selection as it is offered and pastes its own copy, as
# Android's composer does: each emoji pick pastes that emoji, not the clipboard before
XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY="$S" ./build/emojikbd-client android || R=1
# a paste held for a window that never asked for the selection is a second of lag: none of these windows is one
if grep -aq 'a paste waited' "$D/server.log"; then echo "FAIL a paste waited for a window that never asked for the new selection"; R=1
else echo "ok   no paste waited for a window that never asked for the new selection"; fi
sleep 0.3
if grep -aq 'EMOJIKBD field sol' "$LOG" 2>/dev/null; then echo "ok   the panel's search field got \"sol\""
else echo "FAIL the panel's search field never showed \"sol\""; R=1; fi
if grep -aq 'EMOJIKBD native "x"' "$LOG" 2>/dev/null; then echo "ok   control: a letter reaches the LordOS window's field once the client's window is gone"
else echo "FAIL control: the LordOS window's field never got \"x\""; R=1; fi
if grep -a 'EMOJIKBD native' "$LOG" 2>/dev/null | grep -aqv 'native "x"'; then
    echo "ok   control: the panel over a LordOS window types the picked emoji into its field"
else echo "FAIL control: no emoji reached the LordOS window's field"; R=1; fi
if grep -aq 'EMOJIKBD field hel' "$LOG" 2>/dev/null; then echo "ok   the clipboard panel's search field got \"hel\""
else echo "FAIL the clipboard panel's search field never showed \"hel\""; R=1; fi
# nobody, then the window again (the last "focus 0" alone is the client's window going away at its end)
if grep -a 'EMOJIKBD focus' "$LOG" 2>/dev/null | awk '/focus 0$/ { z = 1; next } z { back = 1 } END { exit !back }'; then
    echo "ok   the shell gave the Wayland keyboard to nobody while the panel showed, then back to the window"
else echo "FAIL the shell never took the Wayland keyboard from the window and gave it back"; R=1; fi
if [ -n "$EMOJIKBD_DEBUG" ] || [ $R -ne 0 ]; then
    grep -a 'EMOJIKBD' "$LOG" 2>/dev/null | tail -40
    tail -40 "$D/server.log"
fi
kill -0 $P 2>/dev/null || { echo "lord-server is gone"; tail -20 "$D/server.log"; R=1; }
exit $R
