#!/bin/sh
# adb_wrapper_test.sh — packaging/android-bin/adb and packaging/profile.d/lordos-android.sh (docs/ANDROID-ADB.md): Debian's
# adb is run untouched while debugging Android is off and for any command that names another device or server; while it is
# on, a private server and a connection first; no forwarded ports; the folder first in PATH, once. A fake adb prints
# what it was given. Run from server/ by tests/run_suites.sh.
set -u
R=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d "${TMPDIR:-/tmp}/lord-adbw.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
fails=0 n=0
check() { n=$((n + 1)); if [ "$2" = "$3" ]; then :; else echo "FAIL $1: got [$2], want [$3]"; fails=$((fails + 1)); fi; }
A=$R/packaging/android-bin/adb
cat > "$T/real" <<'X'
#!/bin/sh
echo "$*|${ADB_SERVER_SOCKET:-}|${ADB_MDNS:-}" >> "$LOG"
[ "$3" = get-state ] && cat "$STATE" 2>/dev/null
exit 0
X
chmod 755 "$T/real"
mkdir -m 700 "$T/run"
export LORDOS_ADB_REAL="$T/real" LORDOS_ADB_SOCK="$T/adb.sock" LORDOS_ADB_RUN="$T/run" LOG="$T/log" STATE="$T/state"
unset ADB_SERVER_SOCKET ANDROID_ADB_SERVER_ADDRESS ANDROID_ADB_SERVER_PORT ANDROID_SERIAL
run() { : > "$LOG"; "$A" "$@" 2>"$T/err"; rc=$?; }
P="localfilesystem:$T/run/lordos-adb/server" S="localfilesystem:$T/adb.sock"

run devices
check "off: Debian's adb as it is" "$(cat "$LOG")" "devices||"
check "off: no folder is made" "$(ls "$T/run")" ""
python3 -c 'import socket,sys; socket.socket(socket.AF_UNIX).bind(sys.argv[1])' "$T/adb.sock" || { echo "adb-wrapper-test: skipped: needs python3"; exit 0; }
run devices
check "on: a private server, connected first" "$(cat "$LOG")" "-s $S get-state|$P|0
disconnect $S|$P|0
connect $S|$P|0
devices|$P|0"
check "its folder is private" "$(stat -c %a "$T/run/lordos-adb")" 700
echo device > "$STATE"
run install "a b.apk"
check "connected already: not again" "$(cat "$LOG")" "-s $S get-state|$P|0
install a b.apk|$P|0"
run kill-server
check "kill-server connects nothing" "$(cat "$LOG")" "kill-server|$P|0"
for o in -d -e "-s x" "-sx" "-H h" "-P 1" "-L tcp:1" "-t 3"; do run $o shell; check "on, $o: untouched" "$(cat "$LOG")" "$o shell||"; done
run shell cmd -s x
check "an option of the command isn't adb's" "$(tail -1 "$LOG")" "shell cmd -s x|$P|0"
export ANDROID_SERIAL=phone; run shell; check "ANDROID_SERIAL: untouched" "$(cat "$LOG")" "shell||"; unset ANDROID_SERIAL
run forward tcp:1 tcp:2
check "forward is refused, nothing run" "$rc:$(cat "$LOG")" "1:"
run forward --list
check "forward --list isn't" "$(tail -1 "$LOG")" "forward --list|$P|0"
run reverse tcp:1 tcp:2
check "reverse of a port is refused" "$rc:$(cat "$LOG")" "1:"
run reverse --no-rebind tcp:1 tcp:2
check "with an option too" "$rc:$(cat "$LOG")" "1:"
run reverse localabstract:x tcp:2
check "reverse of a unix socket isn't" "$(tail -1 "$LOG")" "reverse localabstract:x tcp:2|$P|0"
rm -rf "$T/run/lordos-adb"; ln -s "$T" "$T/run/lordos-adb"
run devices
check "a link instead of the folder: refused" "$rc:$(cat "$LOG")" "1:"
rm "$T/run/lordos-adb"
LORDOS_ADB_REAL="$T/none" "$A" devices 2>"$T/err"
check "adb not installed" "$?:$(grep -c 'not installed' "$T/err")" "127:1"
sed "s#/usr/lib/lordos/android-bin#$T/bin#g" "$R/packaging/profile.d/lordos-android.sh" > "$T/p.sh"
check "no folder: PATH as it was" "$(PATH=/usr/bin:/bin sh -c ". $T/p.sh; echo \$PATH")" "/usr/bin:/bin"
mkdir "$T/bin"
check "first in PATH, once" "$(PATH=/usr/bin:/bin sh -c ". $T/p.sh; . $T/p.sh; echo \$PATH")" "$T/bin:/usr/bin:/bin"
echo "adb-wrapper-test: $n checks, $fails failed"
[ $fails = 0 ]
