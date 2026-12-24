#!/bin/sh
# backup_safes_e2e.sh — Backups and real safes with a real kernel (docs/ENCRYPTED-DISKS.md section 9): the session's own backup thread,
# lord-vault and the root helper, driven by build/safe-e2e. AS ROOT, IN A THROWAWAY VIRTUAL MACHINE ONLY: it makes a user and mounts,
# and ERASES the disk it is given (by its /dev/disk/by-id name: sda and sdb can change places). Needs e2fsprogs, btrfs-progs, xfsprogs, exfatprogs, dmsetup.
#
#   sudo sh tests/backup_safes_e2e.sh --yes-this-is-a-throwaway-vm DISK [folder with safe-e2e, lord-vault, backup-safes-test]
set -u
[ "$(id -u)" = 0 ] && [ "${1:-}" = --yes-this-is-a-throwaway-vm ] && [ -b "${2:-}" ] || { sed -n 2,7p "$0"; exit 2; }
DISK=$2 B=${3:-$(cd "$(dirname "$0")/../build" && pwd)}
U=eva H=/home/eva D=/media/eva/Backup P='correct horse battery'
S=$H/Papers.safe M=/media/eva/Papers MACH=$D/LordOS-Backups/$(hostname)-$U
ok=0 bad=0
pass() { ok=$((ok + 1)); echo "ok    $1"; }
fail() { bad=$((bad + 1)); echo "FAIL  $1"; [ -z "${2:-}" ] || echo "$2" | sed 's/^/      /' | head -20; }
has() { case $2 in *"$3"*) pass "$1" ;; *) fail "$1 (wanted: $3)" "$2" ;; esac; }
is() { if [ "$2" = "$3" ]; then pass "$1"; else fail "$1: '$2', wanted '$3'"; fi; }
under() { if [ "$2" -le "$3" ]; then pass "$1: $2 MB"; else fail "$1: $2 MB, wanted at most $3"; fi; }
e() { "$B/safe-e2e" $U "backup-to|$D" "$@" 2>>/tmp/backup-safes-e2e.err; }
last() { ls "$MACH" | grep '^2' | tail -1; }
mb() { du -sm "$1" | cut -f1; }
used() { sync -f "$D"; df -m --output=used "$D" | tail -1 | tr -d ' '; }
ino() { stat -c %i "$1" 2>/dev/null; }
put() { head -c "$1" /dev/urandom > "$M/$2" && chown $U "$M/$2"; }

id $U >/dev/null 2>&1 || useradd -m -s /bin/sh $U
# with a session, as a person has: lord-sessiond closes the safes of whoever has none
T=$(cd "$(dirname "$0")" && pwd)
. "$T/e2e_session.sh"
if sign_in $U; then pass "$U signed in"; else fail "$U couldn't sign in"; exit 1; fi
mkdir -p /run/lordos "$D"
su $U -c "mkdir -p $H/.config/lordos"
format() {
    umount "$D" 2>/dev/null
    wipefs -qa "$DISK" || { echo "backup-safes-e2e: $DISK is in use"; exit 2; }
    case $1 in ext4) mkfs.ext4 -qF "$DISK" ;; btrfs) mkfs.btrfs -qf "$DISK" ;; xfs) mkfs.xfs -qf "$DISK" ;; exfat) mkfs.exfat -q "$DISK" >/dev/null ;; esac
    if [ $1 = exfat ]; then mount -o uid=$U,gid=$U "$DISK" "$D"; else mount "$DISK" "$D" && chown $U:$U "$D"; fi
}

echo "== a safe of 2 GB with 300 MB, closed"
[ -e $S ] && { echo "backup-safes-e2e: $S is there: this machine was used already; take a new one"; exit 2; }
format ext4
o=$(e "create|$S|2147483648|$P" die); has "made" "$o" '"mount":"'$M'"'
[ $bad = 0 ] || { cat /tmp/backup-safes-e2e.err; exit 1; }
put 300M films; put 1M letter; SUM=$(sha256sum < $M/letter)
o=$(e "close|$S" backup)
has "backed up" "$o" "backup 1 "; has "nothing was open" "$o" "[]"
A=$(last); cp "$MACH/$A/Papers.safe" /tmp/first 2>/dev/null; cmp $S "$MACH/$A/Papers.safe" && pass "the same bytes" || fail "the same bytes"
under "the safe, of 2048 MB, holds" "$(mb $S)" 480
under "and its copy takes" "$(mb "$MACH/$A/Papers.safe")" "$(($(mb $S) + 1))"

echo "== open: not copied, and it says since when"
o=$(e "open|$S|password|$P" "wait|1500" die); put 10M more; sync
o=$(e backup die)
has "it says so" "$o" '[{"name":"Papers","copied":'
C=$(echo "$o" | sed -n 's/.*"copied":\([0-9]*\).*/\1/p' | tail -1)
is "since the copy was made" "$([ "$C" -gt $(($(date +%s) - 600)) ] && [ "$C" -le "$(date +%s)" ] && echo yes)" yes
is "that copy is in the new backup" "$(ino "$MACH/$(last)/Papers.safe")" "$(ino "$MACH/$A/Papers.safe")"
[ "$(last)" != "$A" ] && pass "which is another one" || fail "no new backup"

echo "== moved while it is open: still known, by its device and inode"
su $U -c "mv $S $H/Moved.safe"
o=$(e backup die); has "by its new name, never copied under it" "$o" '[{"name":"Moved","copied":0}]'
[ -e "$MACH/$(last)/Moved.safe" ] && fail "it was copied" || pass "not copied"
su $U -c "mv $H/Moved.safe $S"
o=$(e "close|$S" backup); has "closed, it is copied" "$o" "[]"
cmp $S "$MACH/$(last)/Papers.safe" && pass "the same bytes" || fail "the same bytes"
A=$(last)

echo "== opened in the middle of its copy"
o=$(e "open|$S|password|$P" "wait|500" die); put 200M big; o=$(e "close|$S")
n=0; for ms in 0 200 400 600 800 1000 1300 1600 2000 2500; do
    echo 3 > /proc/sys/vm/drop_caches
    o=$(e "begin|open|$S|password|$P" "wait|$ms" backup "wait|2500" die)
    now=$(ino "$MACH/$(last)/Papers.safe")
    case $o in
    *'"name":"Papers"'*) [ "$now" = "$(ino "$MACH/$A/Papers.safe")" ] || fail "said open, and copied (after $ms ms)"; n=$((n + 1)) ;;
    *) e "close|$S" >/dev/null; "$B/luks2-test" open "$MACH/$(last)/Papers.safe" password "$P" >/dev/null || fail "copied, and it doesn't open"; A=$(last) ;;
    esac
    e "close|$S" >/dev/null
    o=$(e "open|$S|password|$P" "wait|300" die); put 1M "more$ms"; e "close|$S" >/dev/null
done
[ $n -gt 3 ] && pass "opened at 10 different moments: $n times it counted as open, never a mix" || fail "only $n of 10 were seen open"

echo "== restored: the same bytes, and it opens"
e backup >/dev/null; A=$(last)
o=$(e "open|$S|password|$P" "wait|500" die); echo changed > $M/after; sync
o=$(e "restore|$A|Papers.safe|1" die)
has "over an open one: next to it, though it was asked to replace it" "$o" "restored 1 1 0 0"
is "the open one is still there" "$(cat $M/after)" changed
R="$H/Papers (restored).safe"
cmp "$R" "$MACH/$A/Papers.safe" && pass "the same bytes as in the backup" || fail "the same bytes"
under "with its holes" "$(mb "$R")" "$(($(mb "$MACH/$A/Papers.safe") + 1))"
e "close|$S" >/dev/null
o=$(e "open|$R|password|$P" die); has "it opens" "$o" '"mount":"/media/eva/Papers (restored)"'
is "with what it had" "$(sha256sum < "/media/eva/Papers (restored)/letter")" "$SUM"
[ -e "/media/eva/Papers (restored)/after" ] && fail "and what came later" || pass "and not what came later"
e "close|$R" >/dev/null
o=$(e "restore|$A|Papers.safe|1"); has "over a closed one: replaced" "$o" "restored 1 0 1 0"
o=$(e "open|$S|password|$P" die); has "it opens" "$o" '"mount":"'$M'"'; is "as it was" "$(ls $M | grep -c after)" 0
e "close|$S" >/dev/null
unlink "$R"

echo "== what a change of 10 MB takes, by the disk of the backups"
for fs in ext4 btrfs xfs exfat; do
    format $fs || { fail "no $fs"; continue; }
    e backup >/dev/null; U1=$(used)
    e "open|$S|password|$P" "wait|300" die >/dev/null; put 10M ten; e "close|$S" >/dev/null
    o=$(e backup); U2=$(used); w=$(echo "$o" | awk '/^backup 1/ { printf "%.1f", $4 / 1048576 }')
    cmp $S "$MACH/$(last)/Papers.safe" && pass "$fs: the same bytes" || fail "$fs: the same bytes"
    echo "      $fs: first $U1 MB used; after 10 MB changed inside: $((U2 - U1)) MB more, $w MB written"
    case $fs in btrfs | xfs) under "$fs: only what changed" "$((U2 - U1))" 40 ;; esac
    e "open|$S|password|$P" "wait|300" die >/dev/null; su $U -c "rm $M/ten"; e "close|$S" >/dev/null
    case $fs in btrfs | xfs)
        mkdir -p "$D/t" /tmp/t && chown $U "$D/t"
        o=$(BACKUP_TEST_DIR=/tmp/t BACKUP_TEST_OTHER="$D/t" BACKUP_TEST_SHARE=1 "$B/backup-safes-test" 2>&1); has "$fs: the engine's own tests on it" "$o" " 0 failures" ;;
    esac
done
is "the kernel said nothing bad" "$(dmesg | grep -cE 'BUG:|WARNING:|Oops|corrupt')" 0
echo "backup-safes-e2e: $ok ok, $bad failed"
[ $bad = 0 ]
