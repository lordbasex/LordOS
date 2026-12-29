#!/bin/sh
# files_deadshare.sh OUT_DIR [theme] [language] [dark|light] — tests/files_deadshare_scene in a headless lord-server that has a
# share of a computer that goes to sleep (tests/stuckfs.c, in namespaces of its own: no root, nothing of this computer is
# mounted, unmounted or read). GitHub #698. From server/, after `npm run build` and `make`. 77: skipped, with why.
cd "$(dirname "$0")/.." || exit 1
OUT=${1:?usage: tests/files_deadshare.sh OUT_DIR [theme] [language] [dark|light]}
shift
command -v dbus-run-session >/dev/null || { echo "skipped: needs dbus-run-session"; exit 77; }
[ -x build/stuckfs ] || { echo "skipped: needs build/stuckfs (make build/stuckfs)"; exit 77; }
S=$(mktemp -d "${TMPDIR:-/var/tmp}/deadshare.XXXXXX") || exit 1
trap 'rm -r "$S"' EXIT
mkdir -p "$S/share/Trips" "$S/home/Documents"
# 24 pictures, a drawing, a film's name and a text: every kind Files draws in its own way
python3 - "$S/share" <<'PY' || { echo "skipped: needs python3"; exit 77; }
import struct, sys, zlib
def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
for i in range(1, 25):
    row = b'\0' + bytes((i * 10, 120, 255 - i * 10)) * 64
    open(f'{sys.argv[1]}/pic-{i}.png', 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 64, 48, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(row * 48)) + chunk(b'IEND', b''))
PY
echo '<svg xmlns="http://www.w3.org/2000/svg" width="64" height="64"><rect width="64" height="64" fill="#38f"/></svg>' >"$S/share/drawing.svg"
printf 'not a film' >"$S/share/film.mp4"
echo hello >"$S/share/notes.txt"
export USER="${USER:-$(id -un)}" SCENE_DISKS=Images
env -u DBUS_SESSION_BUS_ADDRESS -u WAYLAND_DISPLAY -u DISPLAY -u PIPEWIRE_REMOTE XDG_RUNTIME_DIR="$S" \
    SCENE_LOG=1 SCENE_WAIT="${SCENE_WAIT:-240}" SCENE_TIMEOUT="${SCENE_TIMEOUT:-270}" SCENE_END=12 \
    build/stuckfs "$S/share" Images "/media/$USER/asleep" -- dbus-run-session -- sh tests/app_scene_headless.sh files_deadshare_scene "$OUT" "$@"
r=$?
[ $r = 0 ] || exit $r
# the scene signs out with that computer asleep: a process that waits for a FUSE server can't even be killed
log=$(ls -t "$OUT"/files_deadshare_scene-*-server.log | head -1)
grep -aq "session closed" "$log" || { echo "  the session doesn't end: missing"; exit 1; }
! grep -a "main loop has not been back" "$log" || { echo "  the watchdog saw the desktop stop: missing"; exit 1; }
echo "  the session ended with that computer asleep"
