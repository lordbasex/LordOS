#!/bin/sh
# safe_e2e.sh — safes with a real kernel (docs/ENCRYPTED-DISKS.md part A): the real root helper, lord-vault in its sandbox and
# safe/safe.c, driven by build/safe-e2e. AS ROOT, IN A THROWAWAY VIRTUAL MACHINE ONLY: it kills root helpers on purpose, leaves
# keys in the kernel on purpose, and makes users and mounts. Needs e2fsprogs and dmsetup; optional: cryptsetup-bin, bindfs, NFS, strace, the
# software security key (build/softfido, /dev/uhid).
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
ok=0 bad=0
pass() { ok=$((ok + 1)); echo "ok    $1"; }
fail() { bad=$((bad + 1)); echo "FAIL  $1"; [ -z "${2:-}" ] || echo "$2" | sed 's/^/      /' | head -20; }
has() { case $2 in *"$3"*) pass "$1" ;; *) fail "$1 (wanted: $3)" "$2" ;; esac; }
hasnt() { case $2 in *"$3"*) fail "$1 (not wanted: $3)" "$2" ;; *) pass "$1" ;; esac; }
is() { if [ "$2" = "$3" ]; then pass "$1"; else fail "$1: '$2', wanted '$3'"; fi; }
e() { "$B/safe-e2e" "$@" 2>>$ERR; }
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
hasnt "no discard: not approved" "$o" discard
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
D=$(basename "$(ls -d /sys/block/dm-* | head -1)")
NAME=$(cat /sys/block/$D/dm/name)
hasnt "the mapping's name doesn't say the safe's" "$NAME" Papers

echo "== where the key is, open"
o=$(dmsetup table --showkeys "$NAME")
has "one crypt table, by the key's name" "$o" "crypt aes-xts-plain64 :64:logon:lordsafe:"
has "4096-byte sectors, and nothing else asked for" "$o" " 0 1 sector_size:4096"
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
has "opening it again says where it is" "$o" "done {\"mount\":\"$M\""
gone "closed"
is "no folder is left" "$(ls -A /media/$U)" ""
none_left "0 copies of the key in memory" "$KEY"

echo "== opened with each way"
o=$(e $U "open|$S|password|wrong one" "open|$S|recovery|$REC" "close|$S" "open|$S|password|$P" "wait|100")
has "a wrong password" "$o" '1 error {"code":"wrong"}'
has "the recovery key" "$o" "2 done {\"mount\":\"$M\""
has "the password" "$o" "4 done {\"mount\":\"$M\""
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
su $U -c "exec sleep 60 < $M/letter.txt" &
sleep 1
o=$(e $U "wait|800" "close|$S" die)
has "it isn't closed" "$o" '"code":"busy"'; has "who" "$o" '"app":"sleep"'; has "what" "$o" '"file":"letter.txt"'
is "and is whole" "$(cat $M/letter.txt)" 'the letter'
o=$(e $U "info|$S" "closing|$S|1|1|0" "moment|lock" settle die)
has "the screen locks: it stays, and it is told" "$o" '0 left {"path":"'"$S"'","why":"lock","by":[{"app":"sleep","file":"letter.txt"}]}'
e $U "wait|100" >/dev/null
is "sign-out with a file open: it stays open (the approval's limit)" "$(maps)" 1
pkill -x sleep; sleep 0.5
o=$(e $U "wait|800" "moment|sleep" settle die)
has "the computer sleeps: closed" "$o" '0 closed {"path":"'"$S"'","why":"sleep"}'
gone "closed"
# a program with a view of the disks of its own (16.2). Removing the folder takes the mount out of that view too; an open file
# there still holds it
e $U "open|$S|password|$P" die >/dev/null
unshare -m --propagation private sleep 61 &
sleep 1
has "a private view of the disks doesn't hold it" "$(e $U "wait|800" "close|$S" die)" '2 done'
gone "private view"
pkill -x sleep
e $U "open|$S|password|$P" die >/dev/null
unshare -m --propagation private su $U -c "exec sleep 61 < $M/letter.txt" &
sleep 1
o=$(e $U "wait|800" "close|$S" die)
has "but a file open in one does: unmounted, and said to be in use" "$o" '"code":"busy"'
has "and by whom" "$o" '"app":"sleep"'
is "it does stay" "$(maps)" 1
is "with its key" "$(copies "$KEY")" "1 1"
has "and it isn't opened over that" "$(e $U "wait|800" "open|$S|password|$P" die)" '"code":"in-use"'
pkill -x sleep
gone "it goes when that program ends"

echo "== it closes when it isn't used"
if [ -n "${SAFE_E2E_IDLE:-}" ]; then
    has "closed by itself after 5 minutes" "$(e $U "open|$S|password|$P" "closing|$S|1|1|5" "wait|420000" die)" '0 closed {"path":"'"$S"'","why":"idle"}'
    gone "idle"
else echo "      skipped: SAFE_E2E_IDLE=1 waits for it"; fi

echo "== the screen locks in the middle"
o=$(e $U "begin|open|$S|password|$P" "wait|5" "moment|lock" "wait|4000" list die)
has "while the password was tried" "$o" '"code":"cancelled"'; has "and nothing is open" "$o" 'list []'
gone "nothing"

echo "== killed after every step"
for k in 1 2 3 4 5 6 7 8; do
    SAFE_E2E_KILL=$k e $U "open|$S|password|$P" die >/dev/null
    sleep 0.3
    case $k in
    3) is "3: an empty mapping, and no loop device" "$(maps) $(loops)" "1 $LOOPS0"; is "3: and it has no table, so no key" "$(dmsetup table "$NAME" 2>/dev/null | grep -c crypt)" 0; echo "      copies in memory: $(copies "$KEY") (a killed program's own memory isn't cleared by the kernel until it is used again)" ;;
    1 | 2) gone "$k"; echo "      copies in memory: $(copies "$KEY")" ;;
    4) is "4: the mapping and the loop device stay" "$(maps) $(loops)" "1 $((LOOPS0 + 1))"; is "4: and the key: the one bad moment" "$(copies "$KEY")" "1 1" ;;
    8) is "8: open" "$(findmnt -no FSTYPE $M)" ext4 ;;
    *) gone "$k"; none_left "$k: no key" "$KEY" ;;
    esac
    has "$k: it opens afterwards" "$(e $U "open|$S|password|$P" "close|$S")" "done {\"mount\":\"$M\""
    gone "$k: and closes"
done
SAFE_E2E_KILL=9 e $U "open|$S|password|$P" "close|$S" die >/dev/null; sleep 0.3
gone "killed after the unmount"
none_left "0 copies of the key" "$KEY"
o=$(SAFE_E2E_KILL=5 e $U "create|$H/Half.safe|$G|$P")
has "a new one, killed half way, fails" "$o" '"code":"failed"'
if [ -e $H/Half.safe ]; then fail "and its file is still there"; else pass "and its file goes"; fi
gone "half"
if command -v strace >/dev/null; then
    strace -f -ttt -e trace=ioctl -o /tmp/safe-e2e.trace "$B/safe-e2e" $U "open|$S|password|$P" >/dev/null 2>&1
    awk '/DM_TABLE_LOAD/ && !a { a = $2 } /DM_DEV_REMOVE/ && a { printf "      from the table to the promise: %.0f microseconds, traced\n", ($2 - a) * 1e6; exit }' /tmp/safe-e2e.trace
    gone "traced"
fi

echo "== refused"
try() { e $U "open|$1|password|$P"; }
install -o $V -g $V -m 666 $S /home/bruno/Theirs.safe; chmod 755 /home/bruno
ln -s $S $H/Link.safe; mkdir $H/Folder.safe; mkfifo $H/Pipe.safe; chown -h $U: $H/Link.safe $H/Folder.safe $H/Pipe.safe
for f in /home/bruno/Theirs.safe $H/Folder.safe $H/Pipe.safe $H/None.safe /etc/passwd /dev/sda; do o=$(try $f); has "$f" "$o" 'error {"code":'; hasnt "$f, not opened" "$o" done; done
su $U -c "echo hello > $H/Text.safe"; has "a file that is no safe" "$(try $H/Text.safe)" '"code":"not-safe"'
# root by itself, with an attacker's numbers and names: neither lord-vault nor safe.c is asked
I=$(id_of $S) N=$((G - 16777216))
for a in "old~16777216~$N~$I~$H/Link.safe" "old~0~$N~$I~$S" "old~16777217~$N~$I~$S" "old~16777216~$((N + 4096))~$I~$S" "old~16777216~$N~1.2.3~$S" "old~16777216~$N~$(id_of /home/bruno/Theirs.safe)~/home/bruno/Theirs.safe" \
         "new~16777216~1048576~$(id_of /etc/passwd)~/etc/passwd" "old~16777216~$N~$(id_of $H/Pipe.safe)~$H/Pipe.safe" "new~0~$N~$(id_of /dev/sda)~/dev/sda" "old~16777216~$N~$I~/proc/self/fd/3" "new"; do
    has "root refuses $(echo "$a" | cut -c1-70)" "$(e $U "root|$a")" "ERR safe."
done
has "noise for a key: the disk inside isn't there, and nothing is mounted" "$(e $U "root|old~16777216~$N~$I~$S")" "ERR safe.check"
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
has "and root refuses it by itself" "$(e $U "wait|500" "root|old~16777216~50331648~$(id_of $M/Inner.safe)~$M/Inner.safe" die)" "ERR safe.place"
e $U "wait|500" "close|$S" >/dev/null; gone "closed"
mkdir -p /media/$U/tmpfs
mount -t tmpfs tmpfs /media/$U/tmpfs && cp --sparse=always $S /media/$U/tmpfs/T.safe && chown $U: /media/$U/tmpfs /media/$U/tmpfs/T.safe
has "in memory" "$(try /media/$U/tmpfs/T.safe)" '"code":"place"'
has "root, by itself, too" "$(e $U "root|old~16777216~$N~$(id_of /media/$U/tmpfs/T.safe)~/media/$U/tmpfs/T.safe")" "ERR safe.place"
umount /media/$U/tmpfs; rmdir /media/$U/tmpfs
if command -v bindfs >/dev/null; then
    mkdir -p /media/$U/fuse
    if bindfs $H /media/$U/fuse; then
        has "on a FUSE mount" "$(try /media/$U/fuse/Papers.safe)" '"code":"place"'
        has "root, by itself, too" "$(e $U "root|old~16777216~$N~$(id_of /media/$U/fuse/Papers.safe)~/media/$U/fuse/Papers.safe")" "ERR safe.place"
        umount /media/$U/fuse
    fi
    rmdir /media/$U/fuse
else echo "      skipped: bindfs"; fi
if command -v exportfs >/dev/null; then
    exportfs -o rw,insecure,no_subtree_check,no_root_squash 127.0.0.1:$H 2>/dev/null; mkdir -p /media/$U/nfs
    if timeout 40 mount -t nfs 127.0.0.1:$H /media/$U/nfs 2>/dev/null; then
        has "on a network share" "$(try /media/$U/nfs/Papers.safe)" '"code":"place"'
        has "root, by itself, too" "$(e $U "root|old~16777216~$N~$(id_of /media/$U/nfs/Papers.safe)~/media/$U/nfs/Papers.safe")" "ERR safe.place"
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
    has "and ours opens cryptsetup's" "$(try $H/Other.safe)" 'done {"mount"'; gone "theirs"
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
o=$(e $U "add|$S|$Q|password|$P" "info|$S" "add|$S|third one 3|password|nope" "recovery|$S|password|$P")
has "a second password" "$o" '"id":"2","kind":"password"'; has "a wrong proof" "$o" '3 error {"code":"wrong"}'
REC2=$(echo "$o" | sed -n 's/.*"recovery":"\([^"]*\)".*/\1/p')
o=$(e $U "open|$S|recovery|$REC" "open|$S|recovery|$REC2" "close|$S" "remove|$S|0|password|$P" "remove|$S|0|password|$Q" "remove|$S|2|recovery|$REC2" "open|$S|password|$P" "open|$S|password|$Q")
has "the old recovery key stops working" "$o" '1 error {"code":"wrong"}'; has "the new one opens it" "$o" '2 done {"mount"'
has "the one that goes proves nothing" "$o" '4 error {"code":"wrong"}'; has "removed" "$o" '5 done {"ways"'; has "the last one stays" "$o" '6 error {"code":"last-way"}'
has "the removed password" "$o" '7 error {"code":"wrong"}'; has "the other one" "$o" '8 done {"mount"'
gone "ways"
o=$(e $U 'vault|{"op":"create","method":"password","password":"vault pass","targetMs":100,"replace":true}' "create|$H/Kept.safe|$G|$P|keep" "close|$H/Kept.safe" "open|$H/Kept.safe|passwords" "close|$H/Kept.safe" \
    'vault|{"op":"lock"}' "open|$H/Kept.safe|passwords" "info|$H/Kept.safe")
has "kept in Passwords, and opened with it" "$o" '3 done {"mount"'; has "Passwords is locked" "$o" '"code":"vault-locked"'; has "it is known to be kept" "$o" '"kept":true'
gone "kept"

echo "== a security key (the software one)"
modprobe uhid 2>/dev/null
if [ -e /dev/uhid ] && [ -x "$B/softfido" ]; then
    soft() { "$B/softfido" --touches 2 "$@" 2>/dev/null & SOFT=$!; i=0; while [ $i -lt 50 ] && ! grep -qs "LordOS Soft FIDO2" /sys/class/hidraw/hidraw*/device/uevent; do sleep 0.1; i=$((i + 1)); done; sleep 0.5; chmod 666 /dev/hidraw*; }
    unsoft() { kill $SOFT; wait $SOFT 2>/dev/null; sleep 0.3; }
    A=$(printf '11%.0s' $(seq 32)) C=$(printf '22%.0s' $(seq 32))
    soft --seed $A
    o=$(e $U "add-key|$S||password|$Q" "open|$S|key" "wait|50")
    has "added" "$o" '"kind":"key","label":"The blue one"'; has "it asks for a finger" "$o" ' touch '; has "it opens it" "$o" '2 done {"mount"'
    gone "with a key"
    has "a safe with only a key" "$(e $U "create-key|$H/Only.safe|$G" "close|$H/Only.safe" "open|$H/Only.safe|key")" '3 done {"mount"'; gone "only a key"
    unsoft
    soft --seed $C --pin 2468
    o=$(e $U "open|$S|key" "add-key|$S||password|$Q" "add-key|$S|2468|password|$Q" "open|$S|key" "open|$S|key|2468")
    has "a stranger's key" "$o" '1 error {"code":"other-key"}'; has "a key with a PIN asks for it" "$o" '2 error {"code":"pin-needed"}'
    has "with its PIN" "$o" '3 done {"ways"'; has "opening needs it too" "$o" '4 error {"code":"pin-needed"}'; has "and then opens" "$o" '5 done {"mount"'
    gone "with a PIN"
    unsoft
    ( sleep 4; exec "$B/softfido" --touches 2 --seed $A 2>/dev/null ) &
    ( sleep 4.8; chmod 666 /dev/hidraw* ) &
    o=$(e $U "open|$S|key"); has "it waits for one to be plugged in" "$o" ' insert '; has "and goes on" "$o" '1 done {"mount"'
    pkill -x softfido
    gone "plugged in late"
else echo "      skipped: needs /dev/uhid and build/softfido"; fi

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
