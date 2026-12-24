#!/bin/sh
# safe_grow_moments.sh — a lock, a sleep, a sign-out and an eject while who writes in a safe waits for it to grow (docs/ENCRYPTED-DISKS.md 18.9). On a slow disk, where
# those waits are long. AS ROOT, IN A THROWAWAY VIRTUAL MACHINE ONLY.   sudo sh safe_grow_moments.sh --yes-this-is-a-throwaway-vm FOLDER PLACE
#   PLACE: a folder of the user ana's on that disk
set -u
[ "$(id -u)" = 0 ] && [ "${1:-}" = --yes-this-is-a-throwaway-vm ] || { sed -n 2,5p "$0"; exit 2; }
B=$2 W=$3 U=ana P='correct horse battery' ERR=/tmp/safe-moments.err S="$3/Moments.safe" M=/media/ana/Moments ok=0 bad=0
pass() { ok=$((ok + 1)); echo "ok    $1"; }
fail() { bad=$((bad + 1)); echo "FAIL  $1"; }
keys() { dmsetup table 2>/dev/null | grep -c '^lordos-safe-.* crypt '; }
maps() { dmsetup info -c --noheadings -o uuid 2>/dev/null | grep -c '^LORDSAFE'; }
now() { date +%s%3N; }
mkdir -p /run/lordos; : > $ERR
# a new one for each time: its file stays as long as it got, and then it has nothing to grow for
fresh() {
    [ -e "$S" ] && unlink "$S"
    "$B/safe-e2e" $U "create|$S|3221225472|$P" "wait|500" die >/dev/null 2>>$ERR
    su $U -s /bin/sh -c "head -c 20M /dev/urandom > $M/kept; sync $M/kept; sha256sum < $M/kept > ~/kept.sum"
    "$B/safe-e2e" $U "wait|300" "close|$S" "settle" >/dev/null 2>>$ERR
}
frozen() { [ -s "/run/lordos/safe-room-$(dmsetup ls 2>/dev/null | awk '/^lordos-safe-/ {print $1; exit}')" ]; }
for what in "moment|lock" "moment|sleep" "close|$S" out; do for gone in no yes; do
    # gone: whether the program ends at that same moment, or goes on writing
    name="${what%%|/*} (the program $([ $gone = yes ] && echo ends || echo "goes on"))"
    fresh
    [ -e /tmp/m.go ] && unlink /tmp/m.go
    # it closes when the screen locks and when the computer sleeps
    case $what in out) set -- ;; *) set -- "$what" "settle" ;; esac
    "$B/safe-e2e" $U "open|$S|password|$P" "closing|$S|1|1|0" "until|/tmp/m.go" "$@" "wait|200" list > /tmp/m.out 2>>$ERR & SP=$!
    i=0; while ! mountpoint -q $M && [ $i -lt 600 ]; do sleep 0.1; i=$((i + 1)); done; sleep 1
    su $U -s /bin/sh -c "exec head -c 1500M /dev/zero > $M/w" 2>/dev/null & DP=$!
    i=0; while ! frozen && [ $i -lt 1500 ]; do sleep 0.02; i=$((i + 1)); done
    [ $i -lt 1500 ] && fell="while it waited" || fell="NOT while it waited"
    t0=$(now); : > /tmp/m.go
    [ $gone = no ] || kill -9 $(ps -o pid= --ppid $DP) $DP 2>/dev/null
    if [ "$what" = out ]; then kill -9 $SP; wait $SP 2>/dev/null; "$B/safe-e2e" end $U certain >/dev/null 2>>$ERR; else wait $SP; fi
    t=$(($(now) - t0)); left=$(maps)
    # signed out for certain: the key is gone, whatever still holds a file
    [ "$what" != out ] || left=$(keys)
    kill -9 $(ps -o pid= --ppid $DP) $DP 2>/dev/null; wait $DP 2>/dev/null
    echo "      $name, $fell: $t ms, $([ "$left" = 0 ] && echo closed || echo "stays open"); $(grep -o '"code":"[a-z-]*"\|[0-9]* left\|[0-9]* closed' /tmp/m.out | tail -2 | tr '\n' ' ')"
    [ "$fell" = "while it waited" ] || fail "$name: it had to fall while it waited"
    if [ "$what" = out ] && [ "$left" != 0 ]; then fail "$name: a sign-out closes it, whoever is writing"; else pass "$name: said what it is"; fi
    if [ "$left" != 0 ]; then "$B/safe-e2e" $U "wait|300" "close|$S" "settle" "wait|200" >/dev/null 2>>$ERR; fi
    i=0; while [ "$(maps)" != 0 ] && [ $i -lt 300 ]; do sleep 0.1; i=$((i + 1)); done
    [ "$(maps)" = 0 ] && pass "$name: and then it closes" || fail "$name: and then it closes"
    "$B/safe-e2e" $U "open|$S|password|$P" die >/dev/null 2>>$ERR
    [ "$(sha256sum < $M/kept)" = "$(cat /home/$U/kept.sum)" ] && pass "$name: what was saved is whole" || fail "$name: what was saved is whole"
    su $U -s /bin/sh -c "[ ! -e $M/w ] || unlink $M/w"
    "$B/safe-e2e" $U "wait|300" "close|$S" "settle" "wait|200" >/dev/null 2>>$ERR
done; done
unlink "$S"
echo "safe-grow-moments: $ok checks passed, $bad failed"
[ $bad = 0 ]
