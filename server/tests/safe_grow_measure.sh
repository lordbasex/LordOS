#!/bin/sh
# safe_grow_measure.sh — what a growing safe costs who writes in it: for how long it waits, and how much free space is left at the end of its file (docs/ENCRYPTED-DISKS.md 18.9).
# AS ROOT, IN A THROWAWAY VIRTUAL MACHINE ONLY.   sudo sh safe_grow_measure.sh --yes-this-is-a-throwaway-vm FOLDER PLACE MB [slow]
#   PLACE: a folder of the user ana's on the disk that is measured.  MB: how much is written.  Prints one line for each way of writing
set -u
[ "$(id -u)" = 0 ] && [ "${1:-}" = --yes-this-is-a-throwaway-vm ] || { sed -n 2,5p "$0"; exit 2; }
B=$2 W=$3 MB=$4 U=ana P='correct horse battery' ERR=/tmp/safe-measure.err S="$3/Measure.safe" M=/media/ana/Measure
mkdir -p /run/lordos
say() { printf '%-26s %6s MB  %5s MB/s  %-9s file %6s MB, inside %6s MB, free end %5s MB   %s\n' "$@"; }
one() { # NAME COMMAND MB
    n=$((${n:-0} + 1)); [ $n -le "${ONLY:-9}" ] || return 0                       # ONLY=n: the first n ways
    : > /tmp/m.out; [ -e "$S" ] && unlink "$S"; [ -e /tmp/m.stop ] && unlink /tmp/m.stop; : > $ERR
    "$B/safe-e2e" $U "create|$S|$((${MAXG:-12} * 1073741824))|$P" "until|/tmp/m.stop" "close|$S" "settle" "wait|400" >/tmp/m.out 2>>$ERR & SP=$!
    i=0; while ! grep -q '1 done\|1 error' /tmp/m.out && [ $i -lt 1800 ]; do sleep 0.1; i=$((i + 1)); done
    grep -q '1 done' /tmp/m.out || { echo "$1: $(tail -1 /tmp/m.out)"; kill -9 $SP; return; }
    [ -z "${CAP:-}" ] || { q=/sys/class/bdi/$(mountpoint -d $M); echo 1 > $q/strict_limit; echo "$CAP" > $q/max_bytes; }
    [ -z "${DIRECT:-}" ] || losetup --direct-io=on "$(losetup -nO NAME -j "$S" | head -1)" || echo "no direct I/O"
    t0=$(date +%s%N); su $U -s /bin/sh -c "$2" 2>/tmp/m.err; r=$?; sync -f $M; ms=$((($(date +%s%N) - t0) / 1000000))
    sleep 1; used=$(df -m --output=used $M | tail -1 | tr -d ' ') left=$(df -m --output=avail $M | tail -1 | tr -d ' ')
    : > /tmp/m.stop; wait $SP 2>/dev/null
    [ $r = 0 ] || { echo "$1: FAILED with $left MB free: $(tail -1 /tmp/m.err)"; [ ! -e "$S" ] || unlink "$S"; exit 1; }
    say "$1" "$3" $(($3 * 1000 / (ms + 1))) whole $(($(stat -c %s "$S") / 1048576)) "$used" "$left" "$(grep -o 'grew.*' $ERR | tail -1)"
}
# WRITER=1: only the one that says how long it waits. PLAIN=1: the same file straight on the disk, without a safe. CAP=bytes: the kernel lets only so much of the safe's wait to be written.
# DIRECT=1: its loop device doesn't go through the cache
if [ -n "${WRITER:-}" ]; then
    [ -z "${PLAIN:-}" ] || { python3 "$B/safe_grow_writer.py" "$W/plain" "$MB"; unlink "$W/plain"; exit 0; }
    one "one large file" "python3 $B/safe_grow_writer.py $M/a $MB > /tmp/m.writer" "$MB"; cat /tmp/m.writer
    unlink "$S"; exit 0
fi
one "one large file" "head -c $((MB * 1048576)) /dev/zero > $M/a" $MB
one "the same, a copy (cp)" "head -c $((MB * 1048576)) /dev/zero | dd of=$M/a bs=128k 2>/dev/null" $MB
one "in bursts, 100 MB a second" "i=0; while [ \$i -lt $((MB / 100)) ]; do head -c 104857600 /dev/zero > $M/a\$i || exit 1; sleep 1; i=\$((i + 1)); done" $MB
one "many small files" "i=0; while [ \$i -lt $((MB * 2)) ]; do head -c 40000 /dev/zero > $M/a\$i || exit 1; i=\$((i + 1)); done" $((MB * 2 * 40000 / 1048576))
unlink "$S"
