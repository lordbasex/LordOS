#!/bin/bash
# backup_slowdisk_vm.sh TREE LABEL [DELAY_MS] — a real headless session whose backup disk takes DELAY_MS (4000) for every
# read and write (docs/MAIN-THREAD.md, "Backups and a slow disk"). Not part of `make test`: it needs sudo, a loop device and
# device-mapper (dm-delay), so run it in a virtual machine, never on a computer with somebody's disks or backups.
# TREE is a LordOS checkout after `npm run build` and `make -C server build/lord-server-test build/lordos-backup`; two trees
# (before and after a change) can be compared. The disk is a file of its own, mounted in /media/$USER.
#
# It signs in with the disk slow, and then backs up, restores and pulls the disk out from under it (dm "error"), and dead
# (dm suspended). All the while a client asks the session's own thread for its settings (`lordos-backup exclude list`, which
# needs nothing from a disk): the time of the slowest answer is how long the desktop stood still.
# Exit 0: no answer over MAX_MS (300) and no "stall: … call backup." line in the log.
set -u
TREE=$(cd "$1" && pwd) LABEL=$2 DELAY=${3:-4000} MAX_MS=${MAX_MS:-300}
W=${WORKDIR:-/var/tmp/bkslow-$LABEL} DM=bkslow-$LABEL U=$(id -un)
MNT=/media/$U/$DM RT=$W/run H=$W/home LOG=$W/server.log
SRV=$TREE/server/build/lord-server-test CLI=$TREE/server/build/lordos-backup
[ -x "$SRV" ] && [ -x "$CLI" ] || { echo "needs $SRV and $CLI"; exit 77; }
P= A=
stop_server() { [ -n "$P" ] && { kill "$P" 2>/dev/null; for _ in $(seq 50); do kill -0 "$P" 2>/dev/null || break; sleep .1; done; kill -9 "$P" 2>/dev/null; }; P=; }
cleanup() {
    [ -n "$A" ] && kill "$A" 2>/dev/null
    sudo dmsetup --noudevsync resume "$DM" 2>/dev/null
    table error 2>/dev/null                 # whoever still waits for it is let go
    stop_server
    sudo umount -l "$MNT" 2>/dev/null; sleep 1
    sudo dmsetup --noudevsync remove --force "$DM" 2>/dev/null
    [ -n "${LOOP:-}" ] && sudo losetup -d "$LOOP"
    sudo rmdir "$MNT" 2>/dev/null
    rm -rf "$W/disk.img" "$H" "$RT"
}
trap cleanup EXIT
rm -rf "$W"; mkdir -p "$H/.config/lordos" "$H/Documents" "$RT"; chmod 700 "$RT" "$H"
truncate -s 600M "$W/disk.img"
LOOP=$(sudo losetup -f --show "$W/disk.img") || exit 77
N=$(sudo blockdev --getsz "$LOOP")
table() {
    case $1 in fast) t="0 $N linear $LOOP 0" ;; slow) t="0 $N delay $LOOP 0 $DELAY" ;; error) t="0 $N error" ;; esac
    sudo dmsetup --noudevsync suspend --nolockfs --noflush "$DM" 2>/dev/null
    echo "$t" | sudo dmsetup load "$DM" && sudo dmsetup --noudevsync resume "$DM"
}
echo "0 $N linear $LOOP 0" | sudo dmsetup --noudevsync create "$DM" && sudo dmsetup mknodes "$DM" || exit 77
sudo mkfs.ext4 -q "/dev/mapper/$DM" && sudo mkdir -p "$MNT" && sudo mount "/dev/mapper/$DM" "$MNT" && sudo chown "$U" "$MNT" || exit 77
echo '{"schema": 9, "desktopChosen": true, "language": "en", "welcomeShown": true}' >"$H/.config/lordos/settings.json"
printf '{"dest": "%s", "interval": "hourly", "pauseOnBattery": false, "encrypt": false, "exclude": []}\n' "$MNT" >"$H/.config/lordos/backup.json"
for i in $(seq 1500); do echo "file $i" >"$H/Documents/$i.txt"; done

run_env() { env -i PATH=/usr/bin:/bin HOME="$H" XDG_RUNTIME_DIR="$RT" USER="$U" LANG=C.UTF-8 LORD_GPU=0 LORD_HEADLESS_DRAW=1 "$@"; }
bk() { run_env timeout "${T:-60}" "$CLI" "$@" 2>&1; }
ms() { echo $(($(date +%s%N) / 1000000)); }
start_server() {
    rm -f "$RT"/lordos-backup.sock
    (cd "$TREE/server" && exec env -i PATH=/usr/bin:/bin HOME="$H" XDG_RUNTIME_DIR="$RT" USER="$U" LANG=C.UTF-8 LORD_GPU=0 LORD_HEADLESS_DRAW=1 \
        "$SRV" --headless 1280x800 --user "$U" --theme "$TREE/themes/default/theme.bundle.js" --fonts ../assets/fonts --shell ../assets/shell) >>"$LOG" 2>&1 &
    P=$!
}
wait_sock() { for _ in $(seq 600); do [ -S "$RT/lordos-backup.sock" ] && bk exclude list >/dev/null && return 0; sleep .1; done; return 1; }
asker() { while :; do a=$(ms); T=300 bk exclude list >/dev/null; b=$(ms); echo "$(($b - $a)) $a" >>"$W/ask"; sleep .05; done; }
fail=0
# phase NAME SECONDS COMMAND…: the command goes on by itself while the asker measures
phase() {
    local name=$1 s=$2; shift 2
    : >"$W/ask"
    asker & A=$!
    [ $# -gt 0 ] && "$@" >"$W/out" 2>&1
    sleep "$s"
    kill "$A" 2>/dev/null; wait "$A" 2>/dev/null; A=
    # one that hasn't been answered yet counts too
    local a b; a=$(ms); T=300 bk exclude list >/dev/null; b=$(ms); echo "$(($b - $a)) $a" >>"$W/ask"
    local worst n; worst=$(sort -rn "$W/ask" | head -1 | cut -d' ' -f1); n=$(wc -l <"$W/ask")
    [ "$worst" -le "$MAX_MS" ] || fail=1
    printf '%-10s %-34s slowest answer %6s ms of %4s   %s\n' "$LABEL" "$name" "$worst" "$n" "$(T=20 bk status --json | grep -o '"state":"[a-z]*"\|"destAvailable":[a-z]*\|"checking":[a-z]*' | tr '\n' ' ')"
}

# a few backups with the disk as it should be
start_server; wait_sock || { echo "no session"; tail -5 "$LOG"; exit 1; }
sleep 8
for _ in 1 2 3; do bk now --wait >/dev/null || echo "a first backup failed"; sleep 1.1; done
bk list | tail -1
stop_server
: >"$LOG"
# cold: nothing of the disk is in memory
sudo umount "$MNT"; sync; echo 3 | sudo tee /proc/sys/vm/drop_caches >/dev/null
sudo mount "/dev/mapper/$DM" "$MNT"
table slow
t0=$(ms)
start_server; wait_sock; t1=$(ms)
printf '%-10s the session answered %s ms after it started, with the disk slow\n' "$LABEL" $((t1 - t0))
phase "sign-in, the disk not read yet" 12
for _ in $(seq 100); do bk status --json | grep -q '"destAvailable":true' && ! bk status --json | grep -q '"checking":true' && break; sleep 1; done
SNAP=$(T=300 bk list --json | grep -o '20[0-9-]*' | head -1)
echo 3 | sudo tee /proc/sys/vm/drop_caches >/dev/null
phase "a backup" 15 bk now
bk stop >/dev/null
for _ in $(seq 200); do bk status --json | grep -q '"state":"idle"' && break; sleep 1; done
echo 3 | sudo tee /proc/sys/vm/drop_caches >/dev/null
rm -f "$H/Documents/7.txt"
phase "a restore" 15 bk restore "$SNAP" Documents/7.txt
for _ in $(seq 100); do [ -f "$H/Documents/7.txt" ] && break; sleep 1; done
[ -f "$H/Documents/7.txt" ] && echo "$LABEL     the file is back" || { echo "$LABEL     the file did not come back"; fail=1; }
for _ in $(seq 100); do bk status --json | grep -q '"state":"idle"' && break; sleep 1; done
echo 3 | sudo tee /proc/sys/vm/drop_caches >/dev/null
sudo dmsetup --noudevsync suspend --nolockfs --noflush "$DM"
phase "a dead disk (it never answers)" 10 bk now
table error
phase "unplugged" 10
stop_server
echo "-- stalls in the log, over 100 ms"
grep -a "stall: [0-9]\{3,\}" "$LOG" | sed 's/.*stall: //' | cut -c1-120 | head -20
grep -a "watchdog" "$LOG" | cut -c1-160 | head -5
grep -aq "stall: .* call backup\." "$LOG" && fail=1
cp "$LOG" "$W.log"
[ $fail = 0 ] && echo "$LABEL: ok" || echo "$LABEL: the desktop stood still"
exit $fail
