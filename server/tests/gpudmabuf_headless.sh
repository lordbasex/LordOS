#!/bin/sh
# gpudmabuf_headless.sh — a GPU app's buffers on the CPU path (GitHub #398): build/gpudmabuf-client (tests/gpudmabuf_client.c)
# sends ABGR8888 buffers made with GBM on a render node, as Chromium and Brave do, to a headless build/lord-server-test
# (headless: the CPU path, what a session in the background that a remote viewer watches composes with). Before the
# fix the first one ended in the protocol error "could not import" (Chromium died and wouldn't start); now each buffer
# is read back on the render node (gpu/dmaread.c) and released, and the display shows its colour (test hooks' "frame
# output": each half its colour, the upper one above). LORD_CPU_DMAREAD=0 turns the reader off: then the old refusal must
# come back (the test sees it fail).
# Never against a live session. Run from server/ (tests/run_suites.sh does). Exit 77 when something it needs is missing
# (build/lord-server-test, the client, the theme bundle, a render node with GBM, python3), 1 on a failure.
cd "$(dirname "$0")/.." || exit 1
THEME=../themes/default/theme.bundle.js
[ -x build/lord-server-test ] && [ -x build/gpudmabuf-client ] && [ -f "$THEME" ] || { echo "needs build/lord-server-test, build/gpudmabuf-client and $THEME"; exit 77; }
command -v python3 >/dev/null 2>&1 || { echo "skipped: needs python3"; exit 77; }
NODE=$(ls /dev/dri/renderD* 2>/dev/null | sort -V | head -1)
[ -n "$NODE" ] && [ -r "$NODE" ] && [ -w "$NODE" ] || { echo "skipped: needs a render node"; exit 77; }
P='' D='' C=''
stop() {
    exec 3>&- 2>/dev/null
    [ -n "$C" ] && kill $C 2>/dev/null
    [ -n "$P" ] && { kill $P 2>/dev/null; sleep 0.3; kill -9 $P 2>/dev/null; }
    [ -n "$D" ] && rm -rf "$D"
    P='' D='' C=''
}
trap stop EXIT
# one run: $1 = extra environment for lord-server ("" or LORD_CPU_DMAREAD=0), $2 = argb for ARGB8888 buffers; sets R (0 shown, 1 failed, 77 skipped)
run() {
    D=$(mktemp -d "${TMPDIR:-/tmp}/lgd.XXXXXX") || exit 1
    mkdir -p "$D/home/.config/lordos"
    chmod 700 "$D"
    printf '{"schema": 9, "desktopChosen": true, "language": "en", "welcomeShown": true}\n' >"$D/home/.config/lordos/settings.json"
    env -u WAYLAND_DISPLAY -u DISPLAY -u XAUTHORITY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
        XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_HEADLESS_DRAW=1 LANG=en_US.UTF-8 $1 \
        ./build/lord-server-test --headless 1280x800 --theme "$THEME" --timeout 60 --test-hooks >"$D/server.log" 2>&1 &
    P=$!
    i=0 S=''
    while [ $i -lt 120 ] && [ -z "$S" ]; do
        sleep 0.25
        S=$(ls "$D" 2>/dev/null | grep '^wayland-[0-9]*$' | head -1)
        i=$((i + 1))
    done
    [ -n "$S" ] || { echo "lord-server made no Wayland socket"; tail -20 "$D/server.log"; R=1; return; }
    sleep 2.5                                   # the theme is up
    mkfifo "$D/in"
    XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY="$S" ./build/gpudmabuf-client "$NODE" $2 <"$D/in" >"$D/client.out" 2>&1 &
    C=$!
    exec 3>"$D/in"
    i=0
    while [ $i -lt 60 ] && kill -0 $C 2>/dev/null && ! grep -q '^SHOWN' "$D/client.out"; do sleep 0.25; i=$((i + 1)); done
    cat "$D/client.out"
    if ! grep -q '^SHOWN' "$D/client.out"; then
        wait $C; R=$?
        [ $R -eq 77 ] || R=1
        return
    fi
    sleep 0.5                                   # one more frame painted
    WANT=$(sed -n 's/^SHOWN //p' "$D/client.out")
    python3 - "$D" $WANT <<'EOF'
import os, socket, sys
d, top, bottom = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3], 16)
s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
s.connect(os.path.join(d, 'lordos-test-hooks.sock'))
s.settimeout(10)
s.send(b'frame output')
r = s.recv(64).decode()
if r != 'ok': print('hook frame output:', r); sys.exit(1)
data = open(os.path.join(d, 'lordos-test-frame-output.ppm'), 'rb').read()
parts = data.split(b'\n', 3)
w, h = (int(v) for v in parts[1].split())
px = parts[3]
def rows(c):
    rgb = bytes(((c >> 16) & 255, (c >> 8) & 255, c & 255))
    ys = [i // 3 // w for i in range(0, w * h * 3, 3) if px[i:i + 3] == rgb]
    return len(ys), (min(ys) if ys else -1), (max(ys) if ys else -1)
nt, t0, t1 = rows(top)
nb, b0, b1 = rows(bottom)
print(f'upper half #{top:06x}: {nt} pixels, rows {t0}-{t1}; lower half #{bottom:06x}: {nb} pixels, rows {b0}-{b1} (each half is 420 x 150 = 63000)')
ok = nt >= 63000 * 9 // 10 and nb >= 63000 * 9 // 10 and t1 < b0 and b0 - t1 == 1
sys.exit(0 if ok else 1)
EOF
    R=$?
    exec 3>&-
    wait $C || R=1
    C=''
    kill -0 $P 2>/dev/null || { echo "lord-server died"; tail -20 "$D/server.log"; R=1; }
}
run ""
case $R in
    0) echo "ok   a GPU app's ABGR8888 buffers on the CPU path: shown and released, frame after frame" ;;
    77) exit 77 ;;
    *) echo "FAIL a GPU app's buffers on the CPU path"; tail -20 "$D/server.log"; exit 1 ;;
esac
stop
run "" argb
case $R in
    0) echo "ok   its ARGB8888 buffers, in the driver's own layout: shown as drawn, not scrambled" ;;
    77) echo "     (ARGB8888: GBM can't make or map one here)" ;;
    *) echo "FAIL a GPU app's ARGB8888 buffers on the CPU path"; tail -20 "$D/server.log"; exit 1 ;;
esac
stop
run "LORD_CPU_DMAREAD=0"
case $R in
    0) echo "FAIL with the reader off the buffers were still shown: the test doesn't reach the reader"; exit 1 ;;
    *) echo "ok   with the reader off (LORD_CPU_DMAREAD=0) the old refusal comes back: the test reaches the reader" ;;
esac
exit 0
