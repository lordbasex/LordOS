#!/bin/sh
# safe_e2e.sh — safes with a real kernel (docs/ENCRYPTED-DISKS.md part A): the real root helper, lord-vault in its sandbox and
# safe/safe.c, driven by build/safe-e2e. AS ROOT, IN A THROWAWAY VIRTUAL MACHINE ONLY: it kills root helpers on purpose, leaves
# keys in the kernel on purpose, and makes users and mounts. Needs e2fsprogs and dmsetup; optional: cryptsetup-bin, bindfs, NFS, strace, the
# software security key (build/softfido, /dev/uhid). With LordOS installed and running: its people sign in, as a person does, for lord-sessiond closes the
# safes of whoever has no session. Nothing else that uses safes can run there meanwhile.
#
#   sudo sh tests/safe_e2e.sh --yes-this-is-a-throwaway-vm [folder with safe-e2e, lord-vault, softfido, luks2-test]
#   SAFE_E2E_DISK=/dev/sdb  an empty disk to try FAT32, exFAT, btrfs, xfs and NTFS on     SAFE_E2E_IDLE=1  also wait 5 minutes
set -u
[ "$(id -u)" = 0 ] && [ "${1:-}" = --yes-this-is-a-throwaway-vm ] || { sed -n 2,9p "$0"; exit 2; }
B=${2:-$(cd "$(dirname "$0")/../build" && pwd)}
U=ana V=bruno
H=/home/ana S=/home/ana/Papers.safe M=/media/ana/Papers
P='correct horse battery' Q='a second one 22' G=1073741824
ERR=/tmp/safe-e2e.err
T=$(cd "$(dirname "$0")" && pwd)
. "$T/e2e_session.sh"
ok=0 bad=0
pass() { ok=$((ok + 1)); echo "ok    $1"; }
fail() { bad=$((bad + 1)); echo "FAIL  $1"; [ -z "${2:-}" ] || echo "$2" | sed 's/^/      /' | head -20; }
has() { case $2 in *"$3"*) pass "$1" ;; *) fail "$1 (wanted: $3)" "$2" ;; esac; }
hasnt() { case $2 in *"$3"*) fail "$1 (not wanted: $3)" "$2" ;; *) pass "$1" ;; esac; }
is() { if [ "$2" = "$3" ]; then pass "$1"; else fail "$1: '$2', wanted '$3'"; fi; }
e() { "$B/safe-e2e" "$@" 2>>$ERR; }
live() { ls -d /sys/block/dm-*/slaves/loop* 2>/dev/null | wc -l; }                                # with a disk below, and so with a key
maps() { dmsetup info -c --noheadings -o uuid 2>/dev/null | grep -c '^LORDSAFE-'; }          # (one without a table isn't in /sys)
loops() { ls -d /sys/block/loop*/loop 2>/dev/null | wc -l; }
copies() { "$B/safe-e2e" count "$1"; }
# memory that was freed is only cleared when it is handed out again (16.11): the same, giving the computer something to do
none_left() { i=0; while c=$(copies "$2"); [ "$c" != "0 0" ] && [ $i -lt 6 ]; do i=$((i + 1)); dd if=/dev/zero of=/dev/shm/safe-e2e bs=1M count=$((200 * i)) 2>/dev/null; unlink /dev/shm/safe-e2e; done; is "$1$([ $i = 0 ] || echo " (freed memory, used again: $i)")" "$c" "0 0"; }
gone() { i=0; while [ $i -lt 50 ] && { [ "$(maps)" != 0 ] || [ "$(loops)" != "$LOOPS0" ]; }; do sleep 0.1; i=$((i + 1)); done; is "$1: no mapping and no loop device" "$(maps) $(loops)" "0 $LOOPS0"; }
id_of() { stat -c '%Hd.%Ld.%i' "$1"; }

command -v dmsetup >/dev/null || { echo "safe-e2e: needs dmsetup"; exit 2; }
for u in $U $V; do id $u >/dev/null 2>&1 || useradd -m -s /bin/sh $u; done
[ -e $S ] && { echo "safe-e2e: $S is there: this machine was used already; take a new one"; exit 2; }
: > $ERR
mkdir -p /run/lordos
LOOPS0=$(loops)
is "nothing of a safe before" "$(maps)" 0
[ "$(maps)" = 0 ] && [ -z "$(pgrep -x safe-e2e)" ] || { echo "safe-e2e: something here has a safe open already: what comes next would count it as its own"; exit 2; }
for u in $U $V; do if sign_in $u; then pass "$u signed in"; else fail "$u couldn't sign in"; exit 1; fi; done

echo "== made, used, closed"
o=$(e $U "create|$S|$G|$P" list "info|$S" die)
has "made and open" "$o" "\"mount\":\"$M\""
has "with a recovery key" "$o" '"recovery":"'
REC=$(echo "$o" | sed -n 's/.*"recovery":"\([^"]*\)".*/\1/p')
KEY=$("$B/luks2-test" open $S password "$P" | sed 's/.* key //')
is "the volume key, for the checks" "${#KEY}" 128
is "its folder is a mount" "$(findmnt -no FSTYPE $M)" ext4
o=$(findmnt -no OPTIONS $M)
has "nosuid" "$o" nosuid; has "nodev" "$o" nodev; has "errors=remount-ro" "$o" errors=remount-ro
hasnt "space isn't given back all the time" "$o" discard
is "the folder over it: root's, and that person's group's" "$(stat -c '%U:%G %a' /media/$U)" "root:$U 750"
is "its top folder is its owner's alone" "$(stat -c '%U:%G %a' $M)" "$U:$U 700"
if su $V -c "ls $M" >/dev/null 2>&1; then fail "another person can look inside"; else pass "another person can't look inside"; fi
if su $V -c "cat $S" >/dev/null 2>&1; then fail "another person can read the file"; else pass "another person can't read the file"; fi
su $U -c "echo 'the letter' > $M/letter.txt && sync"
is "written" "$(cat $M/letter.txt)" 'the letter'
L=$(basename "$(ls -d /sys/block/dm-*/slaves/loop* | head -1)")
is "the loop device starts at the data" "$(cat /sys/block/$L/loop/offset)" 16777216
is "direct I/O" "$(cat /sys/block/$L/loop/dio)" 1
is "it frees itself" "$(cat /sys/block/$L/loop/autoclear)" 1
hasnt "blkid sees no LUKS header through it" "$(blkid -p /dev/$L 2>&1)" crypto_LUKS
D=$(basename "$(dirname "$(dirname "$(grep -l "^LORDSAFE-" /sys/block/dm-*/dm/uuid | head -1)")")")
NAME=$(cat /sys/block/$D/dm/name)
hasnt "the mapping's name doesn't say the safe's" "$NAME" Papers

echo "== where the key is, open"
o=$(dmsetup table --showkeys "$NAME")
# one that grows has one more under it, and that one says nothing of a key (disk/safe_grow.c)
IN=$(dmsetup info -c --noheadings -o name,uuid --separator ' ' | sed -n 's/ LORDSAFEIN-.*//p')
[ -z "$IN" ] || is "under it, the file and what it doesn't have yet" "$(dmsetup table --showkeys "$IN" | cut -d' ' -f3 | tr '\n' ' ')" "linear error "
has "one crypt table, by the key's name" "$o" "crypt aes-xts-plain64 :64:logon:lordsafe:"
has "4096-byte sectors, and nothing else asked for" "$o" " 0 2 allow_discards sector_size:4096"
hasnt "no key in the table" "$o" "$(echo "$KEY" | cut -c1-32)"
is "none of ours in /proc/keys" "$(grep -c lordsafe /proc/keys)" 0
is "one copy of each half in all the memory: the cipher's" "$(copies "$KEY")" "1 1"
o=$(for p in /proc/[0-9]*; do [ "$(readlink "$p/exe")" = "$B/safe-e2e" ] && continue; tr '\0' '\n' < "$p/cmdline"; tr '\0' '\n' < "$p/environ"; done 2>/dev/null
    cat $ERR /var/log/lordos/*.log 2>/dev/null; journalctl -b --no-pager 2>/dev/null)
hasnt "no key in a command line, an environment or a log" "$o" "$(echo "$KEY" | cut -c1-32)"
hasnt "nor the recovery key" "$o" "$REC"
hasnt "nor the names of what is inside" "$o" letter.txt

echo "== lord-server died: another session finds it, and closes it"
o=$(e $U "wait|1500" list "open|$S|password|$P" "close|$S")
has "listed" "$o" "list [{\"path\":\"$S\",\"mount\":\"$M\",\"readOnly\":false}]"
has "opening it again says where it is" "$o" "done {\"path\":\"$S\",\"mount\":\"$M\""
gone "closed"
is "no folder is left" "$(ls -A /media/$U)" ""
none_left "0 copies of the key in memory" "$KEY"

echo "== opened with each way"
o=$(e $U "open|$S|password|wrong one" "open|$S|recovery|$REC" "close|$S" "open|$S|password|$P" "wait|100")
has "a wrong password" "$o" '1 error {"code":"wrong"}'
has "the recovery key" "$o" "2 done {\"path\":\"$S\",\"mount\":\"$M\""
has "the password" "$o" "4 done {\"path\":\"$S\",\"mount\":\"$M\""
gone "the end of a session closes it"
e $U "open|$S|password|$P" die >/dev/null
is "what was written is there" "$(cat $M/letter.txt)" 'the letter'
e $U "close|$S" >/dev/null
gone "closed"

echo "== moved while it is open, and another safe put at its path"
e $U "open|$S|password|$P" die >/dev/null
su $U -c "mv $S /home/$U/Aside.safe"
o=$(e $U "create|$S|$G|another one" "closing|$S|0|0|0" "list" "moment|sleep" settle list die)
has "another one is made there" "$o" "closing 1"; has "both are listed, each where it is" "$o" '/home/'$U'/Aside.safe","mount"'
has "the first closes on sleep: the choices of the other are not its own" "$o" '0 closed {"path":"/home/'$U'/Aside.safe","why":"sleep"}'
is "and the other stays, as was chosen for it" "$(maps)" 1
has "eject closes the one at that path" "$(e $U "wait|800" "close|$S" die)" 'done'
gone "both closed"
is "each has its own" "$(id_of $S | grep -c .) $(e $U "open|/home/$U/Aside.safe|password|$P" "close|/home/$U/Aside.safe" die | grep -c done)" "1 2"
su $U -c "mv /home/$U/Aside.safe $S"

echo "== in use"
e $U "open|$S|password|$P" die >/dev/null
hold reader $M/letter.txt
o=$(e $U "wait|800" "close|$S" die)
has "it isn't closed" "$o" '"code":"busy"'; has "who" "$o" '"app":"sleep"'; has "what" "$o" '"file":"letter.txt"'
is "and is whole" "$(cat $M/letter.txt)" 'the letter'
o=$(e $U "info|$S" "closing|$S|1|1|0" "moment|lock" settle die)
has "the screen locks: it stays, and it is told" "$o" '0 left {"path":"'"$S"'","why":"lock","by":[{"app":"sleep","file":"letter.txt"}]}'
e $U "wait|100" >/dev/null
is "lord-server's own sign-out with a file open can only leave it" "$(live)" 1
has "and lord-sessiond, had it died, too" "$("$B/safe-e2e" end $U plain)" 'left 1'
is "whole" "$(cat $M/letter.txt)" 'the letter'
stop reader
o=$(e $U "wait|800" "moment|sleep" settle die)
has "the computer sleeps: closed" "$o" '0 closed {"path":"'"$S"'","why":"sleep"}'
gone "closed"
# a program with a view of the disks of its own (16.2). Removing the folder takes the mount out of that view too; an open file
# there still holds it
e $U "open|$S|password|$P" die >/dev/null
bg view unshare -m --propagation private sleep 600; sleep 1
has "a private view of the disks doesn't hold it" "$(e $U "wait|800" "close|$S" die)" '2 done'
gone "private view"
stop view
e $U "open|$S|password|$P" die >/dev/null
hold reader $M/letter.txt private
o=$(e $U "wait|800" "close|$S" die)
has "but a file open in one does: unmounted, and said to be in use" "$o" '"code":"busy"'
has "and by whom" "$o" '"app":"sleep"'
is "it does stay" "$(maps)" 1
is "with its key" "$(copies "$KEY")" "1 1"
has "and it isn't opened over that" "$(e $U "wait|800" "open|$S|password|$P" die)" '"code":"in-use"'
stop reader
gone "it goes when that program ends"

echo "== it closes when it isn't used"
if [ -n "${SAFE_E2E_IDLE:-}" ]; then
    has "closed by itself after 5 minutes" "$(e $U "open|$S|password|$P" "closing|$S|1|1|5" "wait|420000" die)" '0 closed {"path":"'"$S"'","why":"idle"}'
    gone "idle"
else echo "      skipped: SAFE_E2E_IDLE=1 waits for it"; fi

echo "== somebody with no session"
# as when lord-server and what waited for it are killed: nobody looks after it, so lord-sessiond closes it, a minute after it sees it
W=carla WS=/home/carla/Alone.safe
id $W >/dev/null 2>&1 || useradd -m -s /bin/sh $W
is "no session of theirs" "$(session_of $W)" ""
e $U "open|$S|password|$P" die >/dev/null
o=$(e $W "create|$WS|$G|$P" die); T0=$(date +%s); has "one is made and left open" "$o" '"mount":"/media/carla/Alone"'
WK=$("$B/luks2-test" open $WS password "$P" | sed 's/.* key //')
su $W -c "echo hers > /media/carla/Alone/note; sync"
sleep 30; is "after 30 seconds it is still open" "$(live)" 2
for i in $(seq 80); do [ "$(findmnt -rno TARGET | grep -c '^/media/carla/')" = 0 ] && break; sleep 1; done; t=$(($(date +%s) - T0))
[ "$t" -ge 55 ] && [ "$t" -le 75 ] && pass "lord-sessiond closed it, after $t seconds" || fail "closed after $t seconds, wanted about 60"
for i in $(seq 50); do [ "$(live)" -le 1 ] && break; sleep 0.1; done            # (the folder goes first, and then the disk under it)
is "and only that one: who has a session keeps theirs" "$(live) $(findmnt -no FSTYPE $M)" "1 ext4"
none_left "none of its key" "$WK"
has "it opens again" "$(e $W "open|$WS|password|$P" die)" done; is "whole" "$(cat /media/carla/Alone/note)" hers
has "and closes" "$(e $W "wait|300" "close|$WS" die)" done
e $U "wait|800" "close|$S" die >/dev/null; gone "nobody's"

echo "== the screen locks in the middle"
# until root has the key it is cancelled; from there it opens and the lock closes it (safe.c). A computer that stops for a moment gives
# the second, right as well: tried again, to see the first
for i in 1 2 3 4 5; do
    o=$(e $U "begin|open|$S|password|$P" "wait|5" "moment|lock" "wait|4000" list die)
    case $o in *'list []'*) ;; *) break ;; esac
    case $o in *'"why":"lock"'*) echo "      it was open already, and the lock closed it: once more" ;; *) break ;; esac
done
has "while the password was tried" "$o" '"code":"cancelled"'; has "and nothing is open" "$o" 'list []'
gone "nothing"

echo "== killed after every step"
for k in 1 2 3 4 5 6 7 8 9; do
    SAFE_E2E_KILL=$k e $U "open|$S|password|$P" die >/dev/null
    sleep 0.3
    case $k in
    3 | 4) is "$k: an empty mapping, and no loop device" "$(maps) $(loops)" "1 $LOOPS0"; is "$k: and no cipher in it, so no key" "$(dmsetup table "$NAME" 2>/dev/null | grep -c crypt) $(dmsetup table --inactive "$NAME" 2>/dev/null | grep -c crypt)" "0 0"; echo "      copies in memory: $(copies "$KEY") (a killed program's own memory isn't cleared by the kernel until it is used again)" ;;
    1 | 2) gone "$k"; echo "      copies in memory: $(copies "$KEY")" ;;
    9) is "9: open" "$(findmnt -no FSTYPE $M)" ext4 ;;
    *) gone "$k"; none_left "$k: no key" "$KEY" ;;
    esac
    has "$k: it opens afterwards" "$(e $U "open|$S|password|$P" "close|$S")" "done {\"path\":\"$S\",\"mount\":\"$M\""
    gone "$k: and closes"
done
SAFE_E2E_KILL=19 e $U "open|$S|password|$P" "close|$S" die >/dev/null; sleep 0.3
gone "killed after the unmount"
none_left "0 copies of the key" "$KEY"
o=$(SAFE_E2E_KILL=8 e $U "create|$H/Half.safe|$G|$P")
has "a new one, killed half way, fails" "$o" '"code":"failed"'
if [ -e $H/Half.safe ]; then fail "and its file is still there"; else pass "and its file goes"; fi
gone "half"
if command -v strace >/dev/null; then
    strace -f -ttt -e trace=ioctl -o /tmp/safe-e2e.trace "$B/safe-e2e" $U "open|$S|password|$P" >/dev/null 2>&1
    is "the removal is promised before the cipher's table" "$(awk '/DM_TABLE_LOAD/ { n++ } /DM_DEV_REMOVE/ && n % 2 { p = p " " n } END { print n p }' /tmp/safe-e2e.trace)" "$([ -z "$IN" ] && echo "2 1" || echo "4 1 3")"
    gone "traced"
fi

echo "== the space of what was deleted goes back to the disk"
e $U "open|$S|password|$P" die >/dev/null
su $U -c "head -c 300M /dev/urandom > $M/big && sync"; B1=$(du -m $S | cut -f1); su $U -c "rm $M/big"
e $U "wait|800" "close|$S" die >/dev/null; gone "given back"
B2=$(du -m $S | cut -f1)
[ $((B1 - B2)) -ge 290 ] && pass "from $B1 to $B2 MB" || fail "from $B1 to $B2 MB"

echo "== closed for certain: only lord-sessiond, once the session has ended"
sign_out() { "$B/safe-e2e" end $U certain 2>>$ERR; }
# how many there are once the kernel has freed the last one, which it does by itself after a sign-out with a file open: at most 70 ms in 110 times, with that program
# still there. The I/O errors that it logs when the program lets go are ext4 closing its journal with the key gone, after everything was saved: no loss of data
# (docs/ENCRYPTED-DISKS.md 17.8)
loops_soon() { for i in $(seq 200); do [ "$(loops)" = "$LOOPS0" ] && break; sleep 0.01; done; loops; }
e $U "open|$S|password|$P" die >/dev/null
su $U -c "head -c 8M /dev/urandom > $M/random; sync"; echo 3 > /proc/sys/vm/drop_caches
cat > /tmp/holder.py <<'EOF'
import sys, time, os
f = open(sys.argv[1] + '/random', 'rb'); f.read(4096)
w = open(sys.argv[1] + '/last', 'w'); w.write('written, and never synced'); w.flush()
while not os.path.exists('/tmp/holder.go'): time.sleep(.1)
def tryit(g):
    try: g(); return 'ok'
    except OSError as e: return e.strerror
def rd(): f.seek(4 << 20); f.read(65536)
def wr(): w.write('x' * 9000); w.flush(); os.fsync(w.fileno())
open('/tmp/holder.said', 'w').write(tryit(rd) + '|' + tryit(wr))
time.sleep(600)
EOF
[ -e /tmp/holder.go ] && unlink /tmp/holder.go; chmod 1777 /tmp
su $U -c "echo \$\$ > /tmp/e2e-holder.pid; exec python3 -I /tmp/holder.py $M" & sleep 1.5
is "a program has two files open; every mapping is one with its key" "$(maps) $(live) $(copies "$KEY")" "1 1 1 1"
T0=$(date +%s%N); o=$(sign_out); T1=$(date +%s%N)
is "closed" "$o" "left 0"; echo "      in $(((T1 - T0) / 1000000)) ms"
is "no key's mapping, no loop device, no folder" "$(live) $(loops_soon) $(findmnt -rno TARGET | grep -c "^/media/$U/")" "0 $LOOPS0 0"
none_left "no key in all the memory, with that program running" "$KEY"
is "it runs" "$(runs holder && echo yes)" yes
touch /tmp/holder.go; sleep 1.5
is "and what it does with those files fails" "$(cat /tmp/holder.said 2>/dev/null)" "Input/output error|Input/output error"
o=$(e $U "wait|800" list "open|$S|password|$P" die)
has "the person comes back: it isn't listed as open" "$o" 'list []'; has "and it opens, with that program still there" "$o" "done {\"path\":\"$S\",\"mount\":\"$M\""
is "what was written and not synced is there" "$(cat $M/last)" "written, and never synced"
is "two mappings, one with a key" "$(maps) $(live)" "2 1"
has "it closes as always" "$(e $U "wait|800" "close|$S" die)" '2 done'
is "the other one waits for its program" "$(maps) $(live)" "1 0"
stop holder
gone "and goes with it"; unlink /tmp/holder.go; unlink /tmp/holder.said
for k in 20 21 22; do
    e $U "open|$S|password|$P" die >/dev/null
    hold reader $M/letter.txt
    SAFE_E2E_KILL=$k sign_out >/dev/null
    case $k in 20) is "20, killed before the swap: open as it was" "$(live) $(cat $M/letter.txt)" "1 the letter" ;; *) is "$k, killed after it: no key" "$(live)" 0; none_left "$k: none" "$KEY" ;; esac
    is "$k: the next look finishes it" "$(sign_out) $(live) $(findmnt -rno TARGET | grep -c "^/media/$U/")" "left 0 0 0"
    stop reader; gone "$k"
done
e $U "open|$S|password|$P" die >/dev/null
hold reader $M/letter.txt private
is "held by a program with a view of the disks of its own" "$(sign_out) $(live)" "left 0 0"
none_left "none of the key" "$KEY"; stop reader; gone "private view, certain"
# the safe's folder is the person's: they can mount something over it, and a program of theirs answers for that. Stopped, it never does
if command -v bindfs >/dev/null; then
    e $U "open|$S|password|$P" die >/dev/null
    mkdir -p $H/over; chown $U: $H/over; echo user_allow_other >> /etc/fuse.conf       # the worst case: root too is sent to that program
    su $U -c "echo \$\$ > /tmp/e2e-over.pid; exec bindfs -f -o nonempty $H/over $M" & sleep 1; kill -STOP "$(num over)"
    ms() { T0=$(date +%s%N); "$@" > /tmp/ms.out 2>/dev/null; echo $((($(date +%s%N) - T0) / 1000000)); }
    t=$(ms timeout 40 "$B/safe-e2e" $U "wait|300" "close|$S" die)
    has "covered: ⏏ says it is in use" "$(cat /tmp/ms.out)" '"code":"busy"'; [ "$t" -lt 6000 ] && pass "and root doesn't wait for that program: $t ms" || fail "root waited: $t ms"
    is "both are still there" "$(findmnt -rno FSTYPE $M | tr '\n' ' ')" "ext4 fuse "
    t=$(ms timeout 40 "$B/safe-e2e" end $U plain); is "lord-sessiond, plainly: the same" "$(cat /tmp/ms.out)" "left 1"; [ "$t" -lt 6000 ] && pass "$t ms" || fail "$t ms"
    t=$(ms timeout 40 "$B/safe-e2e" end $U certain); is "a sign-out: closed" "$(cat /tmp/ms.out) $(live) $(findmnt -rno TARGET | grep -c "^/media/$U/")" "left 0 0 0"; [ "$t" -lt 9000 ] && pass "$t ms" || fail "$t ms"
    none_left "covered: no key" "$KEY"
    stop over KILL; gone "covered"
else echo "      skipped: bindfs"; fi
is "nothing open: nothing to do" "$(sign_out)" "left 0"
is "whole after all of it" "$(e $U "open|$S|password|$P" die >/dev/null; cat $M/letter.txt)" "the letter"
is "another person's sign-out doesn't touch it" "$("$B/safe-e2e" end $V certain) $(live)" "left 0 1"
is "nothing inside is damaged" "$(e $U "wait|800" "close|$S" die >/dev/null; e $U "open|$S|password|$P" "close|$S" | grep -c '"mount"')" 1

echo "== the disk below fills"
if [ -n "${SAFE_E2E_DISK:-}" ]; then for FS in ext4 btrfs; do
    mkfs.$FS $([ $FS = ext4 ] && echo -qF || echo -qf) "$SAFE_E2E_DISK"
    mkdir -p /media/$U/host; mount "$SAFE_E2E_DISK" /media/$U/host; mkdir /media/$U/host/d; chown $U: /media/$U/host/d
    F=/media/$U/host/d/Full.safe MF=/media/$U/Full
    free() { df --output=avail -B1M /media/$U/host | tail -1 | tr -d ' '; }
    leave() { [ -e /media/$U/host/fill ] && unlink /media/$U/host/fill; sync; fallocate -l $(($(free) - $1))M /media/$U/host/fill; sync; }
    room() { unlink /media/$U/host/fill; sync; }
    has "$FS: made" "$(e $U "create|$F|3221225472|$P" die)" '"mount"'
    is "$FS: there is room: root doesn't freeze it, whoever says so" "$(e $U "wait|500" "rootact|safe-freeze|$(id_of $F)" die | grep -c 'OK room')" 1
    # until lord-server has said that it waits
    waited() { for i in $(seq 80); do grep -q '0 waiting' /tmp/full.out && return; sleep 0.1; done; }
    probe() { P1=$MF/probe.$$.$1; (su $U -c "touch $P1" >/dev/null 2>&1 &) ; sleep 1; [ -e "$P1" ] && echo writes || echo waits; }
    leave 400
    : > /tmp/full.out; bg lsv "$B/safe-e2e" $U "wait|45000" "waits|$MF/x" die > /tmp/full.out 2>>$ERR ; waited
    has "$FS: told" "$(cat /tmp/full.out)" "0 waiting {\"path\":\"$F\""
    is "$FS: who writes waits" "$(probe 1)" waits
    has "$FS: another person can't thaw it" "$(e $V "rootact|safe-thaw|$(id_of $F)" die; probe 2)" waits
    is "$FS: reading goes on" "$(ls $MF | grep -c lost+found)" 1
    room; sleep 3
    has "$FS: room again: it goes on by itself" "$(cat /tmp/full.out)" "0 goes {\"path\":\"$F\""
    is "$FS: and what waited was done" "$([ -e $MF/probe.$$.1 ] && [ -e $MF/probe.$$.2 ] && echo done)" done
    stop lsv KILL; sleep 1
    # at full speed, from room enough to no room: no error, and every byte
    leave 1500; E0=$(dmesg | grep -c "I/O error, dev dm-\|EXT4-fs error")
    : > /tmp/full.out; bg lsv "$B/safe-e2e" $U "wait|60000" die > /tmp/full.out 2>>$ERR ; sleep 2
    su $U -c "head -c 1400M /dev/urandom | tee $MF/fast | sha256sum > $H/fast.sum; echo \$? > $H/fast.rc" & W=$!
    for i in $(seq 40); do sleep 1; grep -q "0 waiting" /tmp/full.out && break; done; sleep 3
    has "$FS: at full speed: it waits" "$(cat /tmp/full.out)" "0 waiting"; echo "      left on the disk: $(free) MB"
    [ "$(free)" -gt 0 ] && pass "$FS: before the disk was full" || fail "$FS: the disk was full"
    room; wait $W
    is "$FS: every byte" "$(su $U -c "sha256sum < $MF/fast")" "$(cat $H/fast.sum)"
    is "$FS: and no error" "$(($(dmesg | grep -c "I/O error, dev dm-\|EXT4-fs error") - E0))" 0
    unlink $MF/fast; stop lsv KILL; sleep 1
    # who keeps it frozen is killed; everything is killed; only lord-server is
    leave 400
    : > /tmp/full.out; bg lsv "$B/safe-e2e" $U "wait|25000" die > /tmp/full.out 2>>$ERR ; waited
    helper=$(pgrep -P "$(num lsv)" -x lord-admin)
    # the helper's child that stays: both are called lord-admin
    keeper() { pgrep -P "$helper" -x lord-admin; }
    K1=$(keeper); is "$FS: it has a keeper" "$([ -n "$K1" ] && probe 3)" waits
    kill -9 "$K1"; sleep 2
    is "$FS: its keeper killed: lord-server has it thawed" "$([ -e $MF/probe.$$.3 ] && echo done)" done
    sleep 5; is "$FS: and frozen again, for the disk is still full" "$(probe 4)" waits
    # nobody is left to thaw it but lord-sessiond, which looks every 5 seconds
    K2=$(keeper); T0=$(date +%s%N); LOOKED=$(journalctl -u lordos -b --no-pager | grep -c "left waiting for room by a process that died"); kill -9 "$(num lsv)" $helper "$K2"
    (su $U -c "touch $MF/probe.$$.5" >/dev/null 2>&1 &); for i in $(seq 200); do [ -e $MF/probe.$$.5 ] && break; sleep 0.1; done; t=$((($(date +%s%N) - T0) / 1000000)); sleep 0.5
    is "$FS: all of them killed at once: lord-sessiond has it thawed, and what waited is done" "$([ -e $MF/probe.$$.5 ] && echo done) $(($(journalctl -u lordos -b --no-pager | grep -c "left waiting for room by a process that died") - LOOKED))" "done 1"
    [ "$t" -lt 8000 ] && pass "$FS: in $t ms" || fail "$FS: in $t ms"
    : > /tmp/full.out; bg lsv "$B/safe-e2e" $U "wait|25000" die > /tmp/full.out 2>>$ERR ; waited
    is "$FS: a new session, frozen" "$(probe 6)" waits
    stop lsv KILL; sleep 2
    is "$FS: only lord-server killed: thawed by its keeper" "$([ -e $MF/probe.$$.6 ] && echo done) $(cat /run/lordos/safe-room-* | wc -c)" "done 0"
    # the desktop's own thread
    o=$(e $U "wait|3000" "waits|$MF/x" "write|$MF/mine|4096" "wait|1000" die)
    has "$FS: the desktop keeps from writing there" "$o" "waits 1"
    ms=$(echo "$o" | sed -n 's/^wrote \([0-9]*\) 0$/\1/p'); [ -n "$ms" ] && [ "$ms" -lt 4000 ] && pass "$FS: and if it does, it isn't stuck for good: $ms ms" || fail "$FS: the desktop was stuck" "$o"
    # going to sleep, closing, signing out, with it frozen
    : > /tmp/full.out; bg lsv "$B/safe-e2e" $U "info|$F" "closing|$F|0|0|0" "wait|12000" "moment|sleep" settle "wait|2500" die > /tmp/full.out 2>>$ERR ; waited; o=$(probe 7); for i in $(seq 200); do grep -q "moment sleep" /tmp/full.out && break; sleep 0.1; done; sleep 1.5
    is "$FS: going to sleep: it goes on first" "$o $([ -e $MF/probe.$$.7 ] && echo done)" "waits done"
    sleep 2.5; is "$FS: it was to stay open" "$(live)" 1
    e $U "info|$F" "closing|$F|1|0|0" "wait|2500" "moment|sleep" settle die >/dev/null
    is "$FS: and closes, with nothing using it" "$(live) $(copies "$KEY")" "0 0 0"
    e $U "open|$F|password|$P" "wait|2500" "close|$F" die > /tmp/full.out
    has "$FS: ⏏ while it waits" "$(cat /tmp/full.out)" '2 done'; is "$FS: closed" "$(live) $(maps)" "0 0"
    e $U "open|$F|password|$P" "wait|2500" die > /tmp/full.out; sleep 1
    leave 400                                                   # (closing gave space back)
    : > /tmp/full.out; bg lsv "$B/safe-e2e" $U "wait|12000" "close|$F" "wait|3000" > /tmp/full.out 2>>$ERR ; waited; is "$FS: in use and waiting" "$(probe 8)" waits
    hold reader $MF/mine
    for i in $(seq 200); do grep -q '^[0-9]* close' /tmp/full.out && break; sleep 0.1; done; T0=$(date +%s%N)
    for i in $(seq 200); do grep -q '"code":"busy"' /tmp/full.out && break; sleep 0.1; done
    has "$FS: ⏏ with a file open: said to be in use" "$(cat /tmp/full.out)" '"code":"busy"'; echo "      in $((($(date +%s%N) - T0) / 1000000)) ms"
    for i in $(seq 200); do runs lsv || break; sleep 0.1; done
    is "$FS: sign-out, in use and with a full disk" "$(sign_out) $(live)" "left 0 0"
    is "$FS: and its loop device goes, with the file still open" "$(loops_soon) $(runs reader && echo open)" "$LOOPS0 open"
    stop reader; sleep 1; room
    has "$FS: whole" "$(e $U "open|$F|password|$P" "close|$F")" 'done {"path"'
    gone "$FS"; for i in $(seq 50); do umount /media/$U/host 2>/dev/null && break; sleep 0.2; done; rmdir /media/$U/host
done
else echo "      skipped: SAFE_E2E_DISK=/dev/…, an empty disk of 4 GB"; fi

echo "== refused"
try() { e $U "open|$1|password|$P"; }
install -o $V -g $V -m 666 $S /home/bruno/Theirs.safe; chmod 755 /home/bruno
ln -s $S $H/Link.safe; mkdir $H/Folder.safe; mkfifo $H/Pipe.safe; chown -h $U: $H/Link.safe $H/Folder.safe $H/Pipe.safe
for f in /home/bruno/Theirs.safe $H/Folder.safe $H/Pipe.safe $H/None.safe /etc/passwd /dev/sda; do o=$(try $f); has "$f" "$o" 'error {"code":'; hasnt "$f, not opened" "$o" done; done
su $U -c "echo hello > $H/Text.safe"; has "a file that is no safe" "$(try $H/Text.safe)" '"code":"not-safe"'
# root by itself, with an attacker's numbers and names: neither lord-vault nor safe.c is asked
I=$(id_of $S) N=$(($(stat -c %s $S) - 16777216))
# each for its own reason: an argument that isn't understood is refused as "numbers", and would hide the others
for a in "place old~16777216~$N~0~$I~$H/Link.safe" "numbers old~0~$N~0~$I~$S" "numbers old~16777217~$N~0~$I~$S" "numbers old~16777216~$((N + 4096))~0~$I~$S" "numbers old~16777216~$N~$((N - 4096))~$I~$S" \
         "numbers old~16777216~$N~$((N + 1))~$I~$S" "changed old~16777216~$N~0~1.2.3~$S" "place old~16777216~$N~0~$(id_of /home/bruno/Theirs.safe)~/home/bruno/Theirs.safe" \
         "place new~16777216~1048576~0~$(id_of /etc/passwd)~/etc/passwd" "place old~16777216~$N~0~$(id_of $H/Pipe.safe)~$H/Pipe.safe" "place new~16777216~$N~0~$(id_of /dev/null)~/dev/null" \
         "numbers old~16777216~$N~$I~$S" "numbers new" " old~16777216~$N~0~$I~/proc/self/fd/3"; do
    has "root refuses $(echo "$a" | cut -c1-70)" "$(e $U "root|${a#* }")" "ERR safe.${a%% *}"
done
has "noise for a key: the disk inside isn't there, and nothing is mounted" "$(e $U "root|old~16777216~$N~0~$I~$S")" "ERR safe.check"
gone "noise"
is "and the file is as it was" "$("$B/luks2-test" open $S password "$P" | sed 's/.* key //')" "$KEY"
has "nothing to close" "$(e $U "rootclose|$I")" "ERR safe.missing"
e $U "open|$S|password|$P" die >/dev/null
is "still whole" "$(cat $M/letter.txt)" 'the letter'
has "another person can't close it" "$(e $V "rootclose|$I" die)" "ERR safe.missing"
is "it is still open" "$(maps)" 1
has "a safe inside a safe" "$(e $U "wait|500" "create|$M/Inner.safe|$G|$P" die)" '"code":"place"'
su $U -c "truncate -s 64M $M/Inner.safe && '$B/luks2-test' create $M/Inner.safe 4096 password '$P' 32768 2 1" >/dev/null 2>&1
has "one that was put there" "$(e $U "wait|500" "open|$M/Inner.safe|password|$P" die)" '"code":"place"'
has "and root refuses it by itself" "$(e $U "wait|500" "root|old~16777216~50331648~0~$(id_of $M/Inner.safe)~$M/Inner.safe" die)" "ERR safe.place"
e $U "wait|500" "close|$S" >/dev/null; gone "closed"
mkdir -p /media/$U/tmpfs
mount -t tmpfs tmpfs /media/$U/tmpfs && cp --sparse=always $S /media/$U/tmpfs/T.safe && chown $U: /media/$U/tmpfs /media/$U/tmpfs/T.safe
has "in memory" "$(try /media/$U/tmpfs/T.safe)" '"code":"place"'
has "root, by itself, too" "$(e $U "root|old~16777216~$N~0~$(id_of /media/$U/tmpfs/T.safe)~/media/$U/tmpfs/T.safe")" "ERR safe.place"
umount /media/$U/tmpfs; rmdir /media/$U/tmpfs
if command -v bindfs >/dev/null; then
    mkdir -p /media/$U/fuse
    if bindfs $H /media/$U/fuse; then
        has "on a FUSE mount" "$(try /media/$U/fuse/Papers.safe)" '"code":"place"'
        has "root, by itself, too" "$(e $U "root|old~16777216~$N~0~$(id_of /media/$U/fuse/Papers.safe)~/media/$U/fuse/Papers.safe")" "ERR safe.place"
        umount /media/$U/fuse
    fi
    rmdir /media/$U/fuse
else echo "      skipped: bindfs"; fi
if command -v exportfs >/dev/null; then
    exportfs -o rw,insecure,no_subtree_check,no_root_squash 127.0.0.1:$H 2>/dev/null; mkdir -p /media/$U/nfs
    if timeout 40 mount -t nfs 127.0.0.1:$H /media/$U/nfs 2>/dev/null; then
        has "on a network share" "$(try /media/$U/nfs/Papers.safe)" '"code":"place"'
        has "root, by itself, too" "$(e $U "root|old~16777216~$N~0~$(id_of /media/$U/nfs/Papers.safe)~/media/$U/nfs/Papers.safe")" "ERR safe.place"
        umount /media/$U/nfs
    else echo "      skipped: NFS didn't mount here"; fi
    rmdir /media/$U/nfs; exportfs -u 127.0.0.1:$H 2>/dev/null
else echo "      skipped: NFS"; fi
cp --sparse=always $S $H/Broken.safe; chown $U: $H/Broken.safe
dd if=/dev/urandom of=$H/Broken.safe bs=1M seek=16 count=64 conv=notrunc 2>/dev/null
has "a broken disk inside isn't mounted" "$(try $H/Broken.safe)" '"code":"check"'; gone "broken"
o=$(e $U "create|$H/Huge.safe|900000000000000|$P" "create|$H/Small.safe|1000000|$P" "create|$S|$G|$P")
is "no room; too small" "$(echo "$o" | grep -c '"code":"space"')" 2; has "there already" "$o" '"code":"exists"'
is "their files were not left" "$(ls $H/Huge.safe $H/Small.safe 2>/dev/null)" ""
set --
for i in 1 2 3 4 5 6 7 8 9; do cp --sparse=always $S $H/n$i.safe; chown $U: $H/n$i.safe; set -- "$@" "open|$H/n$i.safe|password|$P"; done
o=$(e $U "$@")
is "eight open" "$(echo "$o" | grep -c '"mount":"/media')" 8; has "the ninth" "$o" '"code":"too-many"'
gone "all of them closed at the end"

echo "== other systems, other disks"
if command -v cryptsetup >/dev/null; then
    mkdir -p /mnt/safe-e2e
    printf %s "$P" | cryptsetup open --type luks2 $S safe-by-hand --key-file - && mount /dev/mapper/safe-by-hand /mnt/safe-e2e
    is "cryptsetup opens ours" "$(cat /mnt/safe-e2e/letter.txt)" 'the letter'
    umount /mnt/safe-e2e; cryptsetup close safe-by-hand
    truncate -s 1G $H/Other.safe
    printf %s "$P" | cryptsetup luksFormat --batch-mode --type luks2 --cipher aes-xts-plain64 --key-size 512 --pbkdf argon2id --pbkdf-memory 262144 --pbkdf-force-iterations 4 --sector-size 4096 $H/Other.safe --key-file -
    printf %s "$P" | cryptsetup open $H/Other.safe safe-by-hand --key-file - && mkfs.ext4 -q /dev/mapper/safe-by-hand && cryptsetup close safe-by-hand; chown $U: $H/Other.safe
    has "and ours opens cryptsetup's" "$(try $H/Other.safe)" 'done {"path"'; gone "theirs"
else echo "      skipped: cryptsetup"; fi
if [ -b "${SAFE_E2E_DISK:-/none}" ]; then
    for fs in vfat exfat btrfs xfs ntfs; do
        command -v mkfs.$fs >/dev/null || { echo "      skipped: mkfs.$fs"; continue; }
        t=$fs o_=uid=$(id -u $U),gid=$(id -g $U)
        case $fs in
        ntfs) mkfs.ntfs -Q -F "$SAFE_E2E_DISK" >/dev/null 2>&1; t=ntfs3 ;;
        btrfs | xfs) mkfs.$fs -f "$SAFE_E2E_DISK" >/dev/null 2>&1; o_=rw ;;
        *) mkfs.$fs "$SAFE_E2E_DISK" >/dev/null 2>&1 ;;
        esac
        mkdir -p /media/$U/Stick
        mount -t $t -o $o_ "$SAFE_E2E_DISK" /media/$U/Stick || { echo "      skipped: $fs doesn't mount"; continue; }
        chown $U: /media/$U/Stick 2>/dev/null
        F="/media/$U/Stick/On $fs.safe"
        has "made on $fs" "$(e $U "create|$F|$G|$P" die)" 'done {"recovery"'
        su $U -c "dd if=/dev/urandom bs=1M count=100 2>/dev/null | tee '/media/$U/On $fs/big' | sha256sum" > /tmp/safe-e2e.sum
        e $U "wait|800" "close|$F" >/dev/null; gone "$fs"
        e $U "open|$F|password|$P" die >/dev/null
        is "read back on $fs" "$(sha256sum < "/media/$U/On $fs/big")" "$(cat /tmp/safe-e2e.sum)"
        e $U "wait|800" "close|$F" >/dev/null; gone "$fs"
        umount /media/$U/Stick
    done
    rmdir /media/$U/Stick
else echo "      skipped: SAFE_E2E_DISK"; fi

echo "== the ways to open"
head -c 16M $S > /root/before.head                               # what an old copy has: only its header is needed
o=$(e $U "add|$S|$Q|password|$P" "info|$S" "add|$S|third one 3|password|nope" "recovery|$S|password|$P")
has "a second password" "$o" '"id":"2","kind":"password"'; has "a wrong proof" "$o" '3 error {"code":"wrong"}'
REC2=$(echo "$o" | sed -n 's/.*"recovery":"\([^"]*\)".*/\1/p')
o=$(e $U "open|$S|recovery|$REC" "open|$S|recovery|$REC2" "close|$S" "remove|$S|0|password|$P" "remove|$S|0|password|$Q" "remove|$S|2|recovery|$REC2" "open|$S|password|$P" "open|$S|password|$Q")
has "the old recovery key stops working" "$o" '1 error {"code":"wrong"}'; has "the new one opens it" "$o" '2 done {"path"'
has "the one that goes proves nothing" "$o" '4 error {"code":"wrong"}'; has "removed" "$o" '5 done {"ways"'; has "the last one stays" "$o" '6 error {"code":"last-way"}'
has "the removed password" "$o" '7 error {"code":"wrong"}'; has "the other one" "$o" '8 done {"path"'
# removing a way isn't a new lock (section 7): the sheet says so
truncate -s $G /root/before.head
is "the password that was removed doesn't open it" "$("$B/luks2-test" open $S password "$P" 2>&1 | grep -c "$KEY")" 0
is "but a header from before still gives the same volume key" "$("$B/luks2-test" open /root/before.head password "$P" | sed 's/.* key //')" "$KEY"
is "which is the one that opens it today" "$("$B/luks2-test" open $S password "$Q" | sed 's/.* key //')" "$KEY"
unlink /root/before.head
gone "ways"
o=$(e $U 'vault|{"op":"create","method":"password","password":"vault pass","targetMs":100,"replace":true}' "create|$H/Kept.safe|$G|$P|keep" "close|$H/Kept.safe" "open|$H/Kept.safe|passwords" "close|$H/Kept.safe" \
    'vault|{"op":"lock"}' "open|$H/Kept.safe|passwords" "info|$H/Kept.safe")
has "kept in Passwords, and opened with it" "$o" '3 done {"path"'; has "Passwords is locked" "$o" '"code":"vault-locked"'; has "it is known to be kept" "$o" '"kept":true'
gone "kept"

echo "== a security key (the software one)"
modprobe uhid 2>/dev/null
if [ -e /dev/uhid ] && [ -x "$B/softfido" ]; then
    soft() { "$B/softfido" --touches 2 "$@" 2>/dev/null & SOFT=$!; i=0; while [ $i -lt 50 ] && ! grep -qs "LordOS Soft FIDO2" /sys/class/hidraw/hidraw*/device/uevent; do sleep 0.1; i=$((i + 1)); done; sleep 0.5; chmod 666 /dev/hidraw*; }
    unsoft() { kill $SOFT; wait $SOFT 2>/dev/null; sleep 0.3; }
    A=$(printf '11%.0s' $(seq 32)) C=$(printf '22%.0s' $(seq 32))
    soft --seed $A
    o=$(e $U "add-key|$S||password|$Q" "open|$S|key" "wait|50")
    has "added" "$o" '"kind":"key","label":"The blue one"'; has "it asks for a finger" "$o" ' touch '; has "it opens it" "$o" '2 done {"path"'
    gone "with a key"
    has "a safe with only a key" "$(e $U "create-key|$H/Only.safe|$G" "close|$H/Only.safe" "open|$H/Only.safe|key")" '3 done {"path"'; gone "only a key"
    unsoft
    soft --seed $C --pin 2468
    o=$(e $U "open|$S|key" "add-key|$S||password|$Q" "add-key|$S|2468|password|$Q" "open|$S|key" "open|$S|key|2468")
    has "a stranger's key" "$o" '1 error {"code":"other-key"}'; has "a key with a PIN asks for it" "$o" '2 error {"code":"pin-needed"}'
    has "with its PIN" "$o" '3 done {"ways"'; has "opening needs it too" "$o" '4 error {"code":"pin-needed"}'; has "and then opens" "$o" '5 done {"path"'
    gone "with a PIN"
    unsoft
    ( sleep 4; exec "$B/softfido" --touches 2 --seed $A 2>/dev/null ) & SOFT=$!
    ( sleep 4.8; chmod 666 /dev/hidraw* ) &
    o=$(e $U "open|$S|key"); has "it waits for one to be plugged in" "$o" ' insert '; has "and goes on" "$o" '1 done {"path"'
    unsoft
    gone "plugged in late"
else echo "      skipped: needs /dev/uhid and build/softfido"; fi

echo "== the sessions themselves: signing out, lord-server killed, lord-sessiond restarted"
# $S has only $Q by now ("the ways to open"). A program of theirs in the place of their session's socket, all the while: nobody of root's asks it anything
KEY2=$("$B/luks2-test" open $S password "$Q" | sed 's/.* key //')
cat > /tmp/inplace.py <<'EOF'
import os, socket, sys, time
p = f'/run/user/{os.getuid()}/lordos/remote.sock'
if os.path.lexists(p): os.unlink(p)
s = socket.socket(socket.AF_UNIX); s.bind(p); s.listen(5); got = open('/tmp/inplace.said', 'ab', 0)
while True:
    c, _ = s.accept()
    while d := c.recv(65536): got.write(d)
EOF
: > /tmp/inplace.said; chmod 666 /tmp/inplace.said
inplace() { stop inplace; su $U -c 'echo $$ > /tmp/e2e-inplace.pid; exec python3 -I /tmp/inplace.py' & sleep 1; }
opened() { e $U "open|$S|password|$Q" die >/dev/null; live; }
closed_in() { T0=$(date +%s%N); for i in $(seq $(($1 * 10))); do [ "$(live)" = 0 ] && break; sleep 0.1; done; t=$((($(date +%s%N) - T0) / 1000000)); [ "$(live)" = 0 ]; }
is "open" "$(opened)" 1; hold reader $M/letter.txt; inplace
P0=$(session_of $U); kill -TERM "$P0"
closed_in 15 && pass "signed out with a file open: closed, in $t ms" || fail "signed out: not closed after $t ms"
none_left "none of its key, with that program running" "$KEY2"; is "it runs" "$(runs reader && echo yes)" yes; stop reader; gone "signed out"
sign_in $U && pass "signed in again, with somebody else at the socket" || fail "couldn't sign in again"
P1=$(session_of $U); [ -n "$P1" ] && [ "$P1" != "$P0" ] && pass "in a new session" || fail "no new session: '$P1'"
is "it was told nothing: neither the password nor anything else" "$(wc -c < /tmp/inplace.said)" 0; stop inplace
is "open again" "$(opened)" 1
systemctl restart lordos; for i in $(seq 100); do systemctl is-active -q lordos && break; sleep 0.1; done; sleep 70
is "lord-sessiond restarted, 70 seconds later: the session is theirs, and the safe open" "$(session_of $U) $(live)" "$P1 1"
sign_in $U; is "and signing in goes back to it" "$(session_of $U) $(live)" "$P1 1"
kill -9 "$P1"; sleep 3; sign_in $U
P2=$(session_of $U); sleep 20; is "lord-server killed, and back in 3 seconds: still open" "$([ -n "$P2" ] && [ "$P2" != "$P1" ] && echo new) $(live)" "new 1"
kill -9 "$P2"; closed_in 30 && [ $t -gt 10000 ] && pass "killed, and nobody back: closed after $t ms" || fail "killed: $(live) after $t ms"
none_left "none of its key" "$KEY2"; gone "killed"
sign_in $U; is "whole" "$(opened; cat $M/letter.txt; e $U "wait|800" "close|$S" die | grep -c '2 done')" "1
the letter
1"

echo "== at the end"
hasnt "no password in what lord-server and its helper wrote" "$(cat $ERR)" "$P"
hasnt "nor in the helper's log" "$(cat /var/log/lordos/admin.log 2>/dev/null)" "$P"
hasnt "no name of a file inside" "$(cat $ERR /var/log/lordos/admin.log 2>/dev/null)" letter.txt
is "none of ours in the kernel's keyrings" "$(grep -c lordsafe /proc/keys)" 0
none_left "0 copies of the key in memory" "$KEY"
gone "everything"
is "the kernel said nothing bad" "$(dmesg | grep -cE 'BUG:|WARNING:|Oops')" 0
echo "safe-e2e: $ok ok, $bad failed"
[ $bad = 0 ]
