#!/bin/sh
# android_received_headless.sh — "Show in Files" for files Android apps share with LordOS (sdk/androidreceived.js), in a
# headless lord-server: a file already in ~/Android/Received is never announced; one that lands there later (written as
# lord-droid does: a hidden temporary renamed) is told once, by its name, with Show in Files; the temporary never is.
# And lord-droid's state moving to shared=off limit (its sweep failed closed) is told (sdk/androidsys.js).
cd "$(dirname "$0")/.." || exit 1
THEME=../themes/default/theme.bundle.js
[ -x build/lord-server ] && [ -f "$THEME" ] || { echo "skipped: needs build/lord-server and npm run build"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/lar.XXXXXX") || exit 1
trap 'rm -rf "$D"' EXIT
mkdir -p "$D/home/.config/lordos" "$D/home/Android/Received"
chmod 700 "$D"
echo old >"$D/home/Android/Received/old.txt"
printf '{"schema": 9, "desktopChosen": true, "welcomeShown": true, "language": "en"}\n' >"$D/home/.config/lordos/settings.json"
# outside the repository: a development build runs a theme there unchecked
{ cat "$THEME"; cat <<'EOF'
;(() => {
  const st = globalThis.lord.setText;
  globalThis.lord.setText = (n, t, ...a) => { if (/Received|From Android|^Show in Files$|Android folder/.test(String(t))) console.log('RECV text ' + t); return st.call(globalThis.lord, n, t, ...a); };
  // lord-droid's state as lord.android.state() reads it: running, and after a moment its sweep failed closed
  const t0 = Date.now();
  globalThis.lord.android.state = () => ({ installed: true, images: true, running: true, frozen: false, memoryMiB: 1, tasks: 1,
    shared: Date.now() - t0 > 7000 ? 'off limit' : 'on' });
})();
EOF
} >"$D/theme.js"
( sleep 10; echo new >"$D/home/Android/Received/.tmp-1"; mv "$D/home/Android/Received/.tmp-1" "$D/home/Android/Received/photo.jpg" ) &
env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LANG=en_US.UTF-8 LORD_HEADLESS_DRAW=1 \
    ./build/lord-server --headless 1024x768 --theme "$D/theme.js" --timeout 20 >"$D/server.log" 2>&1
wait
L=$(cat "$D/server.log" "$D/home/.cache/lordos/"*.log 2>/dev/null)
R=0
has() { if printf '%s\n' "$L" | grep -q -- "$2"; then echo "ok   $1"; else echo "FAIL $1"; R=1; fi; }
hasnt() { if printf '%s\n' "$L" | grep -q -- "$2"; then echo "FAIL $1"; R=1; else echo "ok   $1"; fi; }
has "a new file is told by its name" "RECV text photo.jpg is in Android → Received."
has "under From Android" "RECV text From Android"
has "with Show in Files" "RECV text Show in Files"
hasnt "a file there before is never told" "RECV text old.txt"
hasnt "the hidden temporary never is" "RECV text .tmp-1"
has "a sweep that failed closed is told" "RECV text Android folder not shared"
has "… with its reason" "RECV text The Android folder has too many files"
exit $R
