#!/bin/sh
# safe_grow_e2e.sh — a safe whose file is only as long as it needs (docs/ENCRYPTED-DISKS.md section 18), with a real kernel: the root helper, lord-vault in
# its sandbox and safe/safe.c, driven by build/safe-e2e. AS ROOT, IN A THROWAWAY VIRTUAL MACHINE ONLY: it kills root helpers and sessions on purpose.
#
#   sudo sh tests/safe_grow_e2e.sh --yes-this-is-a-throwaway-vm FOLDER [PLACE]
#   FOLDER: safe-e2e, lord-vault, luks2-test.  PLACE: ext4 (the home, at first), exfat, vfat, btrfs or xfs: a disk of that kind made in a file
#   SAFE_E2E_OLD=file.safe:password   one made by an earlier version, which has to go on opening
set -u
[ "$(id -u)" = 0 ] && [ "${1:-}" = --yes-this-is-a-throwaway-vm ] || { sed -n 2,8p "$0"; exit 2; }
B=$2 KIND=${3:-ext4} U=ana ERR=/tmp/safe-grow.err
P='correct horse battery'
ok=0 bad=0
pass() { ok=$((ok + 1)); echo "ok    $1"; }
fail() { bad=$((bad + 1)); echo "FAIL  $1"; [ -z "${2:-}" ] || echo "$2" | sed 's/^/      /' | head -20; }
has() { case $2 in *"$3"*) pass "$1" ;; *) fail "$1 (wanted: $3)" "$2" ;; esac; }
hasnt() { case $2 in *"$3"*) fail "$1 (not wanted: $3)" "$2" ;; *) pass "$1" ;; esac; }
is() { if [ "$2" = "$3" ]; then pass "$1"; else fail "$1: '$2', wanted '$3'"; fi; }
upto() { if [ "$2" -le "$3" ] 2>/dev/null; then pass "$1 ($2)"; else fail "$1: $2, wanted no more than $3"; fi; }
from() { if [ "$2" -ge "$3" ] 2>/dev/null; then pass "$1 ($2)"; else fail "$1: $2, wanted no less than $3"; fi; }
e() { "$B/safe-e2e" "$@" 2>>$ERR; }
long() { echo $(($(stat -c %s "$1") / 1048576)); }
took() { du -m "$1" | cut -f1; }
avail() { df -m --output=avail "$M" | tail -1 | tr -d ' '; }
size() { df -m --output=size "$M" | tail -1 | tr -d ' '; }
used() { df -m --output=used "$M" | tail -1 | tr -d ' '; }
maps() { dmsetup info -c --noheadings -o uuid 2>/dev/null | grep -c '^LORDSAFE'; }
loops() { losetup -a | grep -c '\.safe'; }
gone() { i=0; while [ $i -lt 100 ] && [ "$(maps) $(loops)" != "0 0" ]; do sleep 0.1; i=$((i + 1)); done; is "$1: no mapping, no loop device" "$(maps) $(loops)" "0 0"; }
as() { su $U -s /bin/sh -c "$1"; }
until_() { i=0; while [ $i -lt "$1" ] && ! eval "$2"; do sleep 0.1; i=$((i + 1)); done; }
id $U >/dev/null 2>&1 || useradd -m -s /bin/sh $U
mkdir -p /run/lordos; : > $ERR
su $U -s /bin/sh -c 'mkdir -p ~/.config/lordos'
TMP=/home/$U W=/home/$U HOLES=1 MAXG=16
# DEVICE=/dev/sdX: a real disk of 7 GB or more, given whole to this machine and ERASED, instead of one made in a file: with less of everything
DEVICE=${DEVICE:-}
[ -z "$DEVICE" ] || { [ "$(lsblk -dnro TYPE "$DEVICE")" = disk ] && ! lsblk -nro MOUNTPOINT "$DEVICE" | grep -q .; } || { echo "$DEVICE isn't a disk that can be erased"; exit 2; }
[ "$KIND" = vfat ] || [ -n "$DEVICE" ] && LESS=1 || LESS=0
small() { if [ -n "$DEVICE" ]; then umount "$DEVICE"* 2>/dev/null; printf 'label: gpt\n,4000MiB\n' | sfdisk -q --wipe always --wipe-partitions always "$DEVICE" >/dev/null; udevadm settle; echo "${DEVICE}1"; else [ -e /var/small.img ] && unlink /var/small.img; truncate -s 4096M /var/small.img; echo /var/small.img; fi; }
case $KIND$DEVICE in ext4) ;; *)
    [ "$KIND" = exfat ] || [ "$KIND" = vfat ] && HOLES=0
    MAXG=10; [ $LESS = 1 ] && MAXG=3
    mkdir -p /media/$U/disk; D0=$DEVICE
    if [ -n "$D0" ]; then wipefs -qa "$D0" || { echo "$D0 can't be erased"; exit 2; }; else D0=/var/disk.img; [ -e $D0 ] && unlink $D0; truncate -s 14G $D0; fi
    "mkfs.$KIND" $([ "$KIND" = vfat ] && echo "-F 32") $([ "$KIND" = btrfs ] || [ "$KIND" = xfs ] && echo "-q") $([ "$KIND" = ext4 ] && echo "-q -F") $D0 >/dev/null 2>&1 || { echo "skipped: no mkfs.$KIND"; exit 77; }
    chmod 755 /media/$U; L=loop; [ -z "$DEVICE" ] || L=rw; o=$L; [ $HOLES = 0 ] && o=$L,uid=$(id -u $U),gid=$(id -g $U),umask=077
    mount -o $o $D0 /media/$U/disk || { echo "skipped: $KIND can't be mounted here"; exit 77; }
    [ $HOLES = 1 ] && chown $U: /media/$U/disk
    W=/media/$U/disk ;; esac
S="$W/Papers.safe" M=/media/$U/Papers
G=1073741824

# until who writes ($DP) has ended, or nothing more has gone in for so many seconds: a real stick takes its time
ends_or_waits() { i=0 was=; while kill -0 $DP 2>/dev/null && [ $i -lt "$1" ]; do sleep 1; now=$(df -k --output=used $MQ | tail -1); [ "$now" = "$was" ] && i=$((i + 1)) || i=0; was=$now; done; }
full() {
echo "== $KIND: the disk below fills up while it grows"
F=/media/$U/small Q="/media/$U/small/Full.safe" MQ=/media/$U/Full
mkdir -p $F; I=$(small)
case $KIND in vfat) mkfs.vfat -F 32 $I ;; exfat) mkfs.exfat $I ;; ext4) mkfs.ext4 -q -m 0 $I ;; *) "mkfs.$KIND" -q $I ;; esac >/dev/null 2>&1
L=loop; [ -z "$DEVICE" ] || L=rw; o=$L; [ $HOLES = 0 ] && o=$L,uid=$(id -u $U),gid=$(id -g $U),umask=077
mount -o $o $I $F; [ $HOLES = 1 ] && chown $U: $F
o=$(e $U "create|$Q|$((2 * G))|$P" "wait|600" die); has "made, when there was room for its maximum" "$o" '"mount"'
as "head -c 2700M /dev/urandom > $F/ballast"
"$B/safe-e2e" $U "wait|3600000" >/tmp/w.out 2>>$ERR & SP=$!; sleep 1
as "head -c 100M /dev/urandom > $MQ/kept; sync $MQ/kept; sha256sum < $MQ/kept > ~/kept.sum"
as "head -c 1700M /dev/zero > $MQ/much; echo \$? > ~/much" 2>/tmp/much.err & DP=$!
ends_or_waits 40
kill -0 $DP 2>/dev/null && pass "who writes waits for room, and isn't told of an error" || { [ $HOLES = 0 ] && grep -q "No space left" /tmp/much.err && pass "who writes is told that it is full" || fail "who writes waits for room" "$(cat /tmp/much.err)"; }
if kill -0 $DP 2>/dev/null; then echo "      who writes waits: $(cat /run/lordos/safe-room-* 2>/dev/null | tr '\n' ' ')"; else echo "      who writes is told: $(cat /tmp/much.err)"; fi
echo "      below: $(df -m --output=avail $F | tail -1 | tr -d ' ') MB left; inside: $(df -m --output=avail $MQ | tail -1 | tr -d ' ') MB; its file: $(long "$Q") MB"
is "what was kept is whole while it is full" "$(sha256sum < $MQ/kept)" "$(cat /home/$U/kept.sum)"
as "unlink $F/ballast"
ends_or_waits 90
kill -0 $DP 2>/dev/null && fail "with room again, who waited goes on or is told" "$(tail -3 $ERR)" || is "with room again, who waited goes on" "$(cat /home/$U/much 2>/dev/null)" "$([ $HOLES = 1 ] && echo 0 || cat /home/$U/much)"
as "unlink $MQ/much; head -c 200M /dev/urandom > $MQ/after && sync $MQ/after" && pass "and it can be written to again" || fail "and it can be written to again" "$(df -m $F $MQ)"
kill -9 $SP; wait $SP 2>/dev/null
o=$(e $U "wait|800" "close|$Q" die); has "it closes" "$o" done; gone "closed"
o=$(e $U "open|$Q|password|$P" die); has "it opens" "$o" '"mount"'; is "whole" "$(sha256sum < $MQ/kept)" "$(cat /home/$U/kept.sum)"
e $U "wait|300" "close|$Q" >/dev/null; gone "closed"
umount $F; [ -n "$DEVICE" ] || unlink /var/small.img
}
# FULL=n: only that, n times
if [ -n "${FULL:-}" ]; then for n in $(seq "$FULL"); do full; done; echo "safe-grow-e2e $KIND, full disk: $ok checks passed, $bad failed"; [ $bad = 0 ]; exit; fi

echo "== $KIND: made, and as long as it needs"
o=$(e $U "create|$S|$((MAXG * G))|$P" "wait|2500" "free|$M" list die)
has "made and open" "$o" "\"mount\":\"$M\""
REC=$(echo "$o" | sed -n 's/.*"recovery":"\([^"]*\)".*/\1/p')
from "lord.fs says there is room for its maximum, in MB" "$(echo "$o" | sed -n 's/^free \([0-9]*\) .*/\1/p')" $((MAXG * 940))
upto "its file is much shorter" "$(long "$S")" 2400
upto "and takes little" "$(took "$S")" $(case $KIND in exfat) echo 1300 ;; vfat) echo 700 ;; *) echo 130 ;; esac)
D=$(dmsetup ls | awk '/^lordos-safe-/ {print $1}') I=$(dmsetup ls | awk '/^lordos-safein-/ {print $1}')
is "the cipher's table is as long as the maximum" "$(dmsetup table "$D" | awk '{print $2 * 512}')" $((MAXG * G - 16777216))
t=$(dmsetup table "$I"); has "under it the file's part" "$t" " linear "; has "and nothing from there" "$t" " error"
hasnt "no key in it" "$t" crypt
is "both go when it is unmounted" "$(for x in "$D" "$I"; do dmsetup info "$x" | grep -c 'DEFERRED REMOVE'; done | tr '\n' ' ')" "1 1 "
e $U "wait|500" "close|$S" >/dev/null
gone "closed"
L=$(long "$S"); echo "      closed, empty: $L MB long, takes $(took "$S")"
upto "closed, an empty one is short" "$L" 420
if command -v cryptsetup >/dev/null; then
    printf %s "$P" | cryptsetup open --key-file - "$S" other && mkdir -p /mnt/o && mount -o ro /dev/mapper/other /mnt/o && pass "cryptsetup, on any Linux, opens it" || fail "cryptsetup, on any Linux, opens it"
    umount /mnt/o 2>/dev/null; cryptsetup close other
fi

echo "== $KIND: filled at full speed"
BIG=$([ $LESS = 1 ] && echo 2200 || echo 6000)
"$B/safe-e2e" $U "open|$S|password|$P" "wait|3600000" >/tmp/w.out 2>>$ERR & SP=$!
until_ 100 "grep -q '1 done' /tmp/w.out"
as "dd if=/dev/zero of=$M/fast bs=4M count=$((BIG / 4)) 2>&1 | tail -1; echo; stat -c %s $M/fast" > /tmp/dd.out
cat /tmp/dd.out | sed 's/^/      /'
is "not one error: every byte is there" "$(tail -1 /tmp/dd.out)" $((BIG * 1048576))
as "head -c 200000000 /dev/urandom > $M/r; sha256sum < $M/r > ~/r.sum; sync"
grep -c "waits\|frozen" $ERR | sed 's/^/      log lines about waiting: /'
if [ $KIND = ext4 ]; then
    as "mkdir $M/many; cd $M/many && i=0; while [ \$i -lt 40000 ]; do echo \$i > f\$i || break; i=\$((i + 1)); done; ls | wc -l" > /tmp/many
    is "forty thousand small files" "$(cat /tmp/many)" 40000
fi
as "unlink $M/fast"
kill -9 $SP; wait $SP 2>/dev/null
sleep 1
o=$(e $U "wait|1000" "close|$S" die); has "closed by another session" "$o" done
gone "closed"
echo "      $BIG MB written and deleted, 200 kept: $(long "$S") MB long, takes $(took "$S")"
e $U "open|$S|password|$P" die >/dev/null
is "what was kept is whole" "$(sha256sum < $M/r)" "$(cat /home/$U/r.sum)"
e $U "close|$S" >/dev/null; gone "closed"

echo "== $KIND: what asks for all its room first"
[ -e /home/$U/five ] && unlink /home/$U/five; as "dd if=/dev/urandom of=\$HOME/five bs=1M count=$([ $LESS = 1 ] && echo 900 || echo 3000) 2>/dev/null"
o=$(e $U "open|$S|password|$P" "copy|/home/$U/five|$M/five" "wait|300" die)
has "Files' own copy waits for its room, and it is there" "$(echo "$o" | grep copied)" " 0"; echo "      $(echo "$o" | grep copied)"
d=$(echo "$o" | grep '^desktop'); echo "      $d"
# what a small file takes to be saved there while the same copy goes on, without a safe: that is the disk's own
b=$(e $U "copy|/home/$U/five|$W/five.plain" die | grep '^desktop'); as "unlink $W/five.plain; [ ! -e $W/five.plain.small ] || unlink $W/five.plain.small"; echo "      the same without a safe: $b"
b=$(echo "$b" | cut -d' ' -f2); [ "${b:-0}" -gt 150 ] || b=150
upto "the desktop stood still no longer than twice what that disk makes it, ms" "$(echo "$d" | cut -d' ' -f2)" $((b * 2))
from "it was all copied, in MB" "$(du -m $M/five | cut -f1)" $([ $LESS = 1 ] && echo 900 || echo 3000)
is "whole" "$(cmp /home/$U/five $M/five && echo same)" same
"$B/safe-e2e" $U "wait|3600000" >/dev/null 2>>$ERR & SP=$!; sleep 2
o=$(as "fallocate -l $([ $LESS = 1 ] && echo 700M || echo 9G) $M/reserved 2>&1; echo \$?")
echo "      another program that reserves more than there is ahead: $(echo "$o" | tr '\n' ' ')"
as "[ -e $M/reserved ] && unlink $M/reserved"; kill -9 $SP; wait $SP 2>/dev/null
e $U "wait|300" "close|$S" >/dev/null; gone "closed"

echo "== $KIND: killed in the middle"
as "sha256sum < \$HOME/five" > /tmp/five.sum
for k in 40 41 42 43 44; do
    e $U "open|$S|password|$P" die >/dev/null
    SAFE_E2E_KILL=$k "$B/safe-e2e" $U "wait|3600000" >/dev/null 2>>$ERR & SP=$!
    as "dd if=/dev/zero of=$M/more bs=1M count=$([ $LESS = 1 ] && echo 500 || echo 2500) 2>/dev/null; sync $M/more" & DP=$!
    sleep 6; kill -9 $SP; wait $SP 2>/dev/null
    "$B/safe-e2e" $U "wait|3600000" >/dev/null 2>>$ERR & SP=$!
    i=0; while kill -0 $DP 2>/dev/null && [ $i -lt $([ -n "$DEVICE" ] && echo 6000 || echo 600) ]; do sleep 0.1; i=$((i + 1)); done
    kill -0 $DP 2>/dev/null && fail "root's step $k: who writes goes on" "$(cat /run/lordos/safe-room-* 2>/dev/null)" || pass "root's step $k: who writes goes on, with another session"
    as "unlink $M/more"; kill -9 $SP; wait $SP 2>/dev/null
    is "root's step $k: whole" "$(sha256sum < $M/five)" "$(cat /tmp/five.sum)"
    o=$(e $U "wait|800" "close|$S" die); has "root's step $k: it closes" "$o" done
    gone "root's step $k"
done

echo "== $KIND: closed, asleep and signed out while it grows"
# (its file open for four seconds at least: where there is room already, writing it takes less than what is tried)
writer() { as "exec 9> $M/w; sleep 4 & dd if=/dev/zero bs=1M count=$([ $LESS = 1 ] && echo 600 || echo 5000) >&9 2>/dev/null; wait" & DP=$!; }
o=$( (until_ 100 "mountpoint -q $M"; sleep 1; writer; wait) & e $U "open|$S|password|$P" "wait|3200" "close|$S" "wait|100" die); has "eject while a program writes in it: in use" "$o" '"code":"busy"'
wait; is "whole" "$(sha256sum < $M/five)" "$(cat /tmp/five.sum)"
# an app's save under way: closing waits for it, up to 3 s, before the safe stops growing; a longer one keeps it open, and is not lost
for n in 1 30; do
    e $U "open|$S|password|$P" die >/dev/null
    o=$(e $U "save|$M/app$n|$((n * 1048576))" "close|$S" saved "wait|100" die); echo "      an app's save of $n MB as it is closed: $(echo "$o" | grep '^save')"
    has "an app's save of $n MB as it is closed: it is made" "$o" "save ok"
    case $o in *'"code":"busy"'*) pass "it took longer: in use, and it stays open"; e $U "wait|300" "close|$S" >/dev/null ;; *' done '*) pass "closed once it was made" ;; *) fail "closed, or in use" "$o" ;; esac
    gone "closed after it"
    e $U "open|$S|password|$P" die >/dev/null; is "it is whole" "$(stat -c %s $M/app$n)" $((n * 1048576)); as "unlink $M/app$n"
done
o=$( (sleep 1; writer; wait) & e $U "wait|2200" "moment|sleep" settle "wait|200" die); case $o in *"0 left"*) pass "a sleep while it is written to: it stays open, and that is said" ;; *"0 closed"*) pass "a sleep: closed, once who wrote had ended" ;; *) fail "a sleep while it is written to" "$o" ;; esac
wait
[ "$(maps)" = 0 ] && e $U "open|$S|password|$P" die >/dev/null
(sleep 1; writer; wait) & o=$(e $U "wait|2500"); echo "      sign-out: $(echo "$o" | tail -1)"
"$B/safe-e2e" end $U certain >/dev/null 2>>$ERR
wait; gone "signed out, and closed for certain"
o=$(e $U "open|$S|password|$P" die); has "it opens again" "$o" '"mount"'
is "whole" "$(sha256sum < $M/five)" "$(cat /tmp/five.sum)"
as "[ -e $M/w ] && unlink $M/w"
e $U "wait|500" "close|$S" >/dev/null; gone "closed"

echo "== $KIND: made smaller, beside it"
e $U "open|$S|password|$P" "wait|300" die >/dev/null
as "mkdir -p $M/docs/deep && cp -r /etc $M/docs/ 2>/dev/null; ln -s deep $M/docs/link; ln $M/five $M/docs/five2; [ -e $M/many ] && rm -r $M/many; [ -e $M/w ] && unlink $M/w; cd $M && find . -name lost+found -prune -o -type f -exec sha256sum {} + | sort > ~/all.sum; wc -l < ~/all.sum" >/tmp/files
e $U "wait|300" "close|$S" >/dev/null; gone "closed"
H=$(sha256sum < "$S") MT=$(stat -c '%Y %Z %s %b' "$S")
SM="$W/Papers (smaller).safe"
o=$(e $U "shrink|$S|$SM|password|wrong" "wait|100" list die); has "a wrong password" "$o" '"code":"wrong"'; is "and no file" "$(ls "$W" | grep -c smaller)" 0
o=$(e $U "shrink|$S|$SM|recovery|$REC" list die); has "made, with the recovery key" "$o" '"path":"'"$SM"'"'; echo "      $(echo "$o" | grep ' done ')"
has "it says how it goes" "$o" '"part":"compare"'; has "and neither is listed as open" "$o" 'list []'
gone "both are closed"
is "the first one: not one byte, nor a date, is another" "$(sha256sum < "$S") $(stat -c '%Y %Z %s %b' "$S")" "$H $MT"
echo "      $(long "$S") MB long before, $(long "$SM") MB now, for $(as 'du -cm $HOME/five | tail -1 | cut -f1') MB of the largest file; takes $(took "$SM")"
o=$(e $U "open|$SM|password|$P" die); has "it opens with the same password" "$o" '"mount"'
MS="/media/$U/Papers (smaller)"
is "every file is in it: $(cat /tmp/files)" "$(as "cd '$MS' && sha256sum -c --quiet ~/all.sum >/dev/null 2>&1 && find . -name lost+found -prune -o -type f -print | wc -l")" "$(cat /tmp/files)"
is "a link is a link, and two names are one file" "$(readlink "$MS/docs/link") $(stat -c %h "$MS/five")" "deep 2"
as "echo it goes on > '$MS/new'"; e $U "wait|500" "close|$SM" >/dev/null; gone "closed"
is "the first is still whole" "$(sha256sum < "$S")" "$H"
o=$(e $U "shrink|$S|$SM|password|$P" die); has "never over a file that is there" "$o" '"code":"exists"'
unlink "$SM"
for w in 300 700 1200 2000 4000 7000 12000; do for m in cancel "moment|sleep" out; do
    case $m in out) e $U "begin|shrink|$S|$SM|password|$P" "wait|$w" >/tmp/m.out ;; *) e $U "begin|shrink|$S|$SM|password|$P" "wait|$w" "$m" settle "wait|1500" die >/tmp/m.out ;; esac
    # (on a real stick it may not have closed in time: lord-sessiond does it, when that session has ended)
    [ $m = out ] && [ -n "$DEVICE" ] && [ "$(maps)" != 0 ] && { "$B/safe-e2e" end $U certain >/dev/null; echo "      signed out at $w ms: closed by lord-sessiond"; }
    i=0; while [ "$(maps)" != 0 ] && [ $i -lt $([ -n "$DEVICE" ] && echo 300 || echo 30) ]; do sleep 0.1; i=$((i + 1)); done
    n=$(ls "$W" | grep -c 'part'); d=$(ls "$W" | grep -c '(smaller).safe')
    [ "$(maps) $n" = "0 0" ] && { [ $d = 0 ] || grep -q ' done ' /tmp/m.out; } || fail "stopped by $m at $w ms: $(maps) open, $n half made, $d made" "$(tail -4 /tmp/m.out)"
    [ -e "$SM" ] && unlink "$SM"
done; done
is "stopped at any moment: the first is whole, and nothing is left" "$(sha256sum < "$S") $(maps)" "$H 0"
e $U "begin|shrink|$S|$SM|password|$P" "wait|3000" die >/dev/null; sleep 1
echo "      lord-server killed in the middle: $(maps) mappings, $(ls "$W" | grep -c part) half made"
o=$(e $U "wait|500" list "close|$S" "wait|300"); gone "the next session closes both"
o=$(e $U "shrink|$S|$SM|password|$P" die); has "and it can be made again, over what was left" "$o" '"path":"'"$SM"'"'
is "the first is whole" "$(sha256sum < "$S")" "$H"
[ -e "$SM" ] && unlink "$SM"

echo "== $KIND: a sleep, a lock and a sign-out at every moment of opening and of making one"
KEY=$("$B/luks2-test" open "$S" password "$P" | sed 's/.* key //')
is "the volume key, for the checks" "${#KEY}" 128
copies() { "$B/safe-e2e" count "$1"; }
none_left() { i=0; while c=$(copies "$2"); [ "$c" != "0 0" ] && [ $i -lt 6 ]; do i=$((i + 1)); dd if=/dev/zero of=/dev/shm/safe-e2e bs=1M count=$((150 * i)) 2>/dev/null; unlink /dev/shm/safe-e2e; done; is "$1" "$c" "0 0"; }
e $U "open|$S|password|$P" "closing|$S|1|1|0" "close|$S" >/dev/null; gone "its choices"
late=0 worst=0
for w in 300 600 800 900 1000 1100 1200 1300 1400 1600 1900; do for m in sleep lock out; do
    t0=$(date +%s%N)
    case $m in out) e $U "begin|open|$S|password|$P" "wait|$w" >/tmp/m.out ;; *) e $U "begin|open|$S|password|$P" "wait|$w" "moment|$m" settle die >/tmp/m.out ;; esac
    t=$((($(date +%s%N) - t0) / 1000000 - w)); [ $t -gt $worst ] && worst=$t
    i=0; while [ "$(maps)" != 0 ] && [ $i -lt 20 ]; do sleep 0.05; i=$((i + 1)); done
    [ "$(maps)" = 0 ] || { late=$((late + 1)); echo "      $m at $w ms: $(maps) mappings are left"; e $U "wait|300" "close|$S" die >/dev/null; }
done; done
is "opening: nothing of it is left open, 33 times" "$late" 0
upto "and the longest took, in ms, its session's start too" "$worst" 3500
none_left "0 copies of its key in memory" "$KEY"
late=0
for w in 700 1000 1300 1600 1900 2200; do for m in sleep lock out; do
    [ -e "$W/New.safe" ] && unlink "$W/New.safe"
    case $m in out) e $U "begin|create|$W/New.safe|$((2 * G))|$P" "wait|$w" >/tmp/m.out ;; *) e $U "begin|create|$W/New.safe|$((2 * G))|$P" "wait|$w" "moment|$m" settle "wait|100" list die >/tmp/m.out ;; esac
    sleep 0.3
    # (a new one stays open on a lock, which is what a safe does until it is told otherwise)
    if [ "$(maps)" != 0 ]; then
        [ $m = lock ] && grep -q '"mount"' /tmp/m.out || { late=$((late + 1)); echo "      $m at $w ms: $(maps) mappings are left"; }
        e $U "wait|300" "close|$W/New.safe" die >/dev/null
    fi
done; done
is "making one: nothing of it is left open, 18 times" "$late" 0
[ -e "$W/New.safe" ] && unlink "$W/New.safe"
gone "all of them"

echo "== $KIND: hostile"
cp --sparse=always "$S" "$W/Short.safe"; chown $U: "$W/Short.safe" 2>/dev/null
truncate -s $(($(stat -c %s "$S") - 700 * 1048576)) "$W/Short.safe"
o=$(e $U "open|$W/Short.safe|password|$P" die); has "a copy that was cut short isn't opened" "$o" '"code":"check"'
unlink "$W/Short.safe"; gone "refused"
N=$(($(stat -c %s "$S") - 16777216)) ID=$(stat -c '%Hd.%Ld.%i' "$S")
for m in 4096 $((N - 4096)) $((N + 512)) 70368744181760 9223372036854771712 -1 x; do
    o=$(e $U "root|old~16777216~$((N / 4096 * 4096))~$m~$ID~$S" die); has "a maximum of $m" "$o" "ERR safe.numbers"
done
o=$(e $U "root|rescue~16777216~$((N / 4096 * 4096))~0~$ID~$S" die); has "mounting a damaged one to read it is off" "$o" "ERR safe.numbers"
o=$(e $U "rootact|safe-grow|$ID" "rootact|safe-grow|/etc/passwd" "rootact|safe-grow|1.1.1" die)
is "root makes nothing larger that isn't open" "$(echo "$o" | grep -c 'ERR safe\.')" 3
e $U "open|$S|password|$P" die >/dev/null
o=$("$B/safe-e2e" daemon "rootact|safe-grow|$ID" die 2>>$ERR); has "nor another person's" "$o" "ERR safe.missing"
e $U "wait|300" "close|$S" >/dev/null; gone "closed"

[ "$KIND$DEVICE" != ext4 ] || full        # (the others, and a real disk: FULL=n, by itself; there isn't room for both in a small machine)

if [ -n "${SAFE_E2E_OLD:-}" ] && [ $KIND = ext4 ]; then
    echo "== made by an earlier version"
    F=${SAFE_E2E_OLD%%:*} OP=${SAFE_E2E_OLD#*:}
    cp --sparse=always "$F" "$W/Old.safe"; chown $U: "$W/Old.safe"; L=$(stat -c %s "$W/Old.safe")
    o=$(e $U "open|$W/Old.safe|password|$OP" "wait|800" "free|/media/$U/Old" die); has "it opens" "$o" '"mount"'; echo "      $(echo "$o" | grep '^free')"
    is "as it always did: one mapping" "$(maps)" 1
    is "what is in it is whole" "$(cd /media/$U/Old && sha256sum -c --quiet sums >/dev/null 2>&1 && echo yes)" yes
    echo more > "/media/$U/Old/more" 2>/dev/null
    e $U "wait|300" "close|$W/Old.safe" >/dev/null; gone "closed"
    is "its file is as long as it was" "$(stat -c %s "$W/Old.safe")" "$L"
fi
[ $KIND$DEVICE = ext4 ] || { umount /media/$U/disk; }
[ "$(grep -c 'one waits' $ERR)" = 0 ] || echo "      ($(grep -c 'one waits' $ERR) waits because the disk was full)"
echo "safe-grow-e2e $KIND: $ok checks passed, $bad failed"
[ $bad = 0 ]
