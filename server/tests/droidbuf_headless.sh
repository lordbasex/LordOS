#!/bin/sh
# droidbuf_headless.sh — an Android layer that can't be shown never ends the composer's connection (src/wl/droidbuf.h,
# docs/ANDROID-GPU.md): build/droidbuf-client sends one dma-buf as Android's composer does on the graphics card to a headless
# build/lord-server-test off the GPU. A 16-bit game's or a video's (RG16, 9997, NV12) stays empty and the connection lives;
# the 32-bit formats Android is told of are refused as anyone's (the start's watch then falls back to the processor); an
# ordinary app gets the refusal for all of them. Run from server/. Exit 77 when something it needs is missing, 1 on a failure.
cd "$(dirname "$0")/.." || exit 1
THEME=../themes/default/theme.bundle.js
[ -x build/lord-server-test ] && [ -x build/droidbuf-client ] && [ -f "$THEME" ] || { echo "skipped: needs build/lord-server-test, build/droidbuf-client and $THEME"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/ldb.XXXXXX") || exit 1
chmod 700 "$D"
mkdir -p "$D/home/.config/lordos"
P=''
trap '[ -n "$P" ] && { kill $P 2>/dev/null; sleep 0.3; kill -9 $P 2>/dev/null; }; rm -rf "$D"' EXIT
printf '{"schema": 9, "desktopChosen": true, "language": "en", "welcomeShown": true}\n' >"$D/home/.config/lordos/settings.json"
env -u WAYLAND_DISPLAY -u DISPLAY -u XAUTHORITY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LANG=en_US.UTF-8 \
    ./build/lord-server-test --headless 1280x800 --theme "$THEME" --timeout 60 >"$D/server.log" 2>&1 &
P=$!
i=0 S=''
while [ $i -lt 120 ] && [ -z "$S" ]; do
    sleep 0.25
    S=$(ls "$D" 2>/dev/null | grep '^wayland-[0-9]*$' | head -1)
    i=$((i + 1))
done
[ -n "$S" ] || { echo "lord-server made no Wayland socket"; tail -20 "$D/server.log"; exit 1; }
bad=0
want() {  # who, format, exit status
    XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY="$S" timeout 20 ./build/droidbuf-client "$1" "$2" >"$D/out" 2>&1
    r=$?
    if [ $r -eq "$3" ]; then echo "ok: $(tail -1 "$D/out")"; else echo "FAIL: $1 $2: exit $r, not $3"; cat "$D/out"; bad=1; fi
}
want android RG16 0
want android 9997 0
want android NV12 0
want android AB24 3
want plain RG16 3
want plain 9997 3
kill -0 $P 2>/dev/null || { echo "FAIL: lord-server died"; bad=1; }
T=$(find "$D" -name '*.log' -exec cat {} + | grep -c "an Android layer in format")
[ "$T" = 3 ] || { echo "FAIL: each format is told once in the log, not $T times"; bad=1; }
[ "$(find "$D" -name '*.log' -exec cat {} + | grep -c "Android's buffer refused without the GPU.*(0 on the card")" = 1 ] || { echo "FAIL: the refusal is logged once, and not counted against the card"; bad=1; }
exit $bad
