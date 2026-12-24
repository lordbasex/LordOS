#!/bin/sh
# safe_rescue_e2e.sh — the files of a damaged safe, copied out without mounting it (docs/ENCRYPTED-DISKS.md 6.3), with a real kernel and images made to do harm.
# AS ROOT, IN A THROWAWAY VIRTUAL MACHINE ONLY: it kills root helpers and sessions on purpose.   sudo sh safe_rescue_e2e.sh --yes-this-is-a-throwaway-vm FOLDER
#   FOLDER: safe-e2e, lord-vault and rescue-probe. Needs cryptsetup, debugfs, mkfs.ext4 and python3
set -u
[ "$(id -u)" = 0 ] && [ "${1:-}" = --yes-this-is-a-throwaway-vm ] || { sed -n 2,4p "$0"; exit 2; }
B=$2 U=ana P='correct horse battery' ERR=/tmp/safe-rescue.err T=/root/rescue H=/home/ana S=/home/ana/Hurt.safe ok=0 bad=0
pass() { ok=$((ok + 1)); echo "ok    $1"; }
fail() { bad=$((bad + 1)); echo "FAIL  $1"; [ -z "${2:-}" ] || echo "$2" | sed 's/^/      /' | head -12; }
is() { if [ "$2" = "$3" ]; then pass "$1"; else fail "$1: '$2', wanted '$3'"; fi; }
has() { case $2 in *"$3"*) pass "$1" ;; *) fail "$1 (wanted: $3)" "$2" ;; esac; }
e() { "$B/safe-e2e" "$@" 2>>$ERR; }
maps() { dmsetup info -c --noheadings -o uuid 2>/dev/null | grep -c '^LORDSAFE'; }
gone() { i=0; while [ $i -lt 100 ] && [ "$(maps) $(losetup -a | grep -c '\.safe')" != "0 0" ]; do sleep 0.1; i=$((i + 1)); done; is "$1: no mapping, no loop device" "$(maps) $(losetup -a | grep -c '\.safe')" "0 0"; }
id $U >/dev/null 2>&1 || useradd -m -s /bin/sh $U
mkdir -p /run/lordos $T/src/docs/deep $T/src/lost; : > $ERR; su $U -c 'mkdir -p ~/.config/lordos'
for i in 1 2 3 4 5; do head -c 300000 /dev/urandom > $T/src/f$i; head -c 50000 /dev/urandom > $T/src/docs/d$i; head -c 9000 /dev/urandom > $T/src/lost/l$i; done
[ -e $S ] && unlink $S
# its file has to be as long as the largest image
"$B/safe-e2e" $U "create|$S|3221225472|$P" "wait|600000" >/dev/null 2>>$ERR & SP=$!
i=0; while ! mountpoint -q /media/$U/Hurt && [ $i -lt 300 ]; do sleep 0.1; i=$((i + 1)); done; sleep 1
su $U -s /bin/sh -c 'head -c 1100M /dev/zero > /media/ana/Hurt/z; sync /media/ana/Hurt/z; unlink /media/ana/Hurt/z'; kill -9 $SP; wait $SP 2>/dev/null
e $U "wait|300" "close|$S" settle "wait|300" >/dev/null; gone "made"; echo "      $(($(stat -c %s $S) / 1048576)) MB long"
# image NAME [debugfs command...]: a file system in $T/i, with one folder destroyed so that e2fsck -p gives it up
image() {
    [ -e $T/i ] && unlink $T/i; truncate -s ${SIZE:-100M} $T/i; mkfs.ext4 -q -F -b 4096 -O ^metadata_csum -d ${FROM:-$T/src} $T/i
    for c in "$@" "clri /lost"; do debugfs -w -R "$c" $T/i >/dev/null 2>&1; done
}
swap() { python3 -I -c 'import sys
p, a, b = sys.argv[1], sys.argv[2].encode(), sys.argv[3].encode()
assert len(a) == len(b); d = open(p, "rb").read(); assert a in d; open(p, "wb").write(d.replace(a, b))' $T/i "$1" "$2"; }
shut_() { udevadm settle; for k in 1 2 3 4 5 6 7 8 9 10; do cryptsetup close hurt 2>/dev/null && return; sleep 0.3; done; fail "the test's own mapping is busy"; }
# into the safe, by another program that knows its password; and opened once, so that the check gives it up
into() { printf %s "$P" | cryptsetup open --key-file - $S hurt && dd if=$T/i of=/dev/mapper/hurt bs=1M conv=fsync 2>/dev/null; shut_; o=$(e $U "open|$S|password|$P" die); has "$1: it isn't opened" "$o" '"code":"check"'; gone "$1"; }
R=$H/Rescued
# rescued NAME: copied out, and nothing else anywhere: no file of the person's outside, no link, device or odd permission, and the safe byte for byte the same
rescued() {
    [ -e $R ] && rm -r $R; sync; touch $T/stamp; sleep 0.1; was=$(sha256sum < $S); mounts=$(dmesg | grep 'EXT4-fs (dm-' | tail -1)
    o=$(e $U "rescue|$S|$R|password|$P" "wait|100" list die); d=$(echo "$o" | grep ' done \| error ')
    echo "      $1: $(echo "$d" | cut -c1-170)"
    gone "$1"
    is "$1: the safe is byte for byte the same" "$(sha256sum < $S)" "$was"
    is "$1: the kernel's ext4 never saw it" "$(dmesg | grep 'EXT4-fs (dm-' | tail -1)" "$mounts"
    out=$(find / -xdev \( -path /proc -o -path /dev -o -path $H/.config -o -path /sys -o -path /run -o -path /tmp -o -path $R -o -path $T -o -path $S -o -path $H/.local -o -path $H/.cache -o -path /var/log -o -path /var/lib/systemd -o -path /root/resc.out \) -prune -o -newer $T/stamp ! -path $H ! -path /etc -print 2>/dev/null | head -5)
    is "$1: nothing was made or changed outside its folder" "$out" ""
    [ -e $R ] || return 0
    is "$1: only plain files and folders" "$(find $R ! -type f ! -type d | wc -l)" 0
    is "$1: the person's, with plain permissions" "$(find $R \( ! -user $U -o ! -group "$(id -gn $U)" -o \( -type f ! -perm 600 \) -o \( -type d ! -perm 700 \) \) | wc -l)" 0
}
whole() { (cd $T/src; find . -type f | while read -r f; do cmp -s "$f" "$R/$f" && echo x; done | wc -l); }

echo "== damaged, and nothing else"
image; into plain; rescued plain
is "what could be read is whole" "$(whole)" 10; has "how it went" "$d" '"how":"all"'; has "how many" "$d" '"files":10'
o=$(e $U "rescue|$S|$R|password|$P" die); has "never over a folder that is there" "$o" '"code":"exists"'
o=$(e $U "rescue|$S|$H/Other|password|wrong" die); has "a wrong password" "$o" '"code":"wrong"'; [ -e $H/Other ] && fail "and no folder is left" || pass "and no folder is left"
for to in /etc/x /root/x /tmp/../etc/x $H/.config/autostart/x $H/no/such/x; do o=$(e $U "rescue|$S|$to|password|$P" die); has "not into $to" "$o" '"code":"place"'; done
for w in "rescue~16777216~4096~0~1.1.1~$S" "rescue~16777216~4096~0~1.1.1~$S~$H/x~/etc"; do o=$(e $U "root|$w" die); has "root refuses a half-made request" "$o" "ERR safe."; done

echo "== what runs, while it runs"
mkdir -p $T/big/lost; head -c 700M /dev/zero > $T/big/zeros; head -c 1000 /dev/urandom > $T/big/lost/x; SIZE=1000M FROM=$T/big image; into large
[ -e $R ] && rm -r $R
"$B/safe-e2e" $U "rescue|$S|$R|password|$P" >/tmp/r.out 2>>$ERR & SP=$!
i=0; while ! p=$(pidof debugfs) && [ $i -lt 200 ]; do sleep 0.05; i=$((i + 1)); done; sleep 0.3; s=$(cat /proc/$p/status); fds=$(ls -l /proc/$p/fd | awk 'NR > 1 {print $9, $11}' | tr '\n' ';')
is "as the person, in the group disk only" "$(echo "$s" | awk '/^Uid|^Gid|^Groups/ {print $2, $3, $4, $5}' | tr '\n' ' ' | tr -s ' ')" "$(id -u $U) $(id -u $U) $(id -u $U) $(id -u $U) $(getent group disk | cut -d: -f3 | awk '{print $1, $1, $1, $1, $1}') "
is "no power of root's, none to get, and a filter" "$(echo "$s" | awk '/^CapInh|^CapPrm|^CapEff|^CapBnd|^CapAmb|^NoNewPrivs|^Seccomp:/ {print $2}' | tr '\n' ' ')" "0000000000000000 0000000000000000 0000000000000000 0000000000000000 0000000000000000 1 2 "
echo "      its descriptors: $fds"
is "the person's own programs can't look into it" "$(su $U -s /bin/sh -c "cat /proc/$p/mem 2>&1 >/dev/null | grep -c denied")" 1
is "the mapping can't be written" "$(cat /sys/block/dm-*/ro | sort -u | tr '\n' ' ')" "1 "
o=$(e $U "rootact|safe-grow|$(stat -c '%Hd.%Ld.%i' $S)" die); has "nor made larger" "$o" "ERR safe."
wait $SP 2>/dev/null; gone "large"; has "a file of 700 MB" "$(grep done /tmp/r.out)" '"files":1'

echo "== stopped in the middle"
for m in cancel "moment|sleep" "moment|lock" out kill; do
    [ -e $R ] && rm -r $R
    e $U "closing|$S|1|1|0" >/dev/null
    t0=$(date +%s%3N)
    case $m in out) "$B/safe-e2e" $U "begin|rescue|$S|$R|password|$P" "wait|1500" >/tmp/m.out 2>>$ERR ;;
        kill) "$B/safe-e2e" $U "begin|rescue|$S|$R|password|$P" "wait|60000" >/tmp/m.out 2>>$ERR & SP=$!; sleep 2.5; kill -9 $SP; wait $SP 2>/dev/null ;;
        *) "$B/safe-e2e" $U "begin|rescue|$S|$R|password|$P" "wait|1500" "$m" "wait|4000" >/tmp/m.out 2>>$ERR ;; esac
    i=0; while [ "$(maps)" != 0 ] && [ $i -lt 100 ]; do sleep 0.1; i=$((i + 1)); done
    is "$m: nothing of it is left" "$(maps) $(pidof debugfs)" "0 "
    # Cancel takes what it made with it. Any other end leaves it, and it is told at the next sign-in, until the person says what to do
    told=$(e $U rescued "wait|300" die | grep '^rescued')
    case $m in cancel) is "$m: what had come out is gone too" "$(ls -d $R 2>/dev/null) $told" " rescued []"; has "$m: and that is what is said" "$(cat /tmp/m.out)" '"code":"cancelled"' ;;
        *) is "$m: what had come out is there" "$(ls $R | grep -v lost+found | tr '\n' ' ')" "zeros "; is "$m: and it is the person's, with plain permissions" "$(stat -c '%U %G %a' $R/zeros)" "$U $(id -gn $U) 600"; has "$m: and the next session tells it" "$told" '"path":"'$R'"' ;; esac
    echo "      $m: $(($(date +%s%3N) - t0)) ms with its start; $(tail -1 /tmp/m.out | cut -c1-120); $(du -sm $R 2>/dev/null | cut -f1) MB had come out"
done

echo "== hostile"
mkdir -p $T/evil/abcdefgh $T/evil/lost; head -c 5000 /dev/urandom > $T/evil/ZZZZZZZZZZ; head -c 5000 /dev/urandom > $T/evil/abcdefgh/YYYYYYYYYYYYY; head -c 100 /dev/urandom > $T/evil/lost/x; head -c 5000 /dev/urandom > $T/evil/good
FROM=$T/evil image; swap ZZZZZZZZZZ ../../ESCA; swap YYYYYYYYYYYYY ../../../ESCB; into "names with ../"; rescued "names with ../"; [ -e $R/good ] && pass "and the good one came out" || fail "and the good one came out"
FROM=$T/evil image; swap ZZZZZZZZZZ /etc/ESCAP; swap YYYYYYYYYYYYY /home/ana/ESC; into "absolute names"; rescued "absolute names"
mkdir -p $H/outside; echo mine > $H/outside/file; chown -R $U: $H/outside
ln -sfn $H/outside $T/evil/AAAAAAAA; mkdir -p $T/evil/BBBBBBBB; head -c 3000 /dev/urandom > $T/evil/BBBBBBBB/file; ln -sfn $H/outside/file $T/evil/CCCCCCCC; head -c 3000 /dev/urandom > $T/evil/DDDDDDDD
FROM=$T/evil image; swap BBBBBBBB AAAAAAAA; swap DDDDDDDD CCCCCCCC; into "a link outside, and a folder and a file with its name"; rescued "a link outside, and a folder and a file with its name"; is "what the links point to is as it was" "$(cat $H/outside/file)" mine
unlink $T/evil/AAAAAAAA; unlink $T/evil/CCCCCCCC; mkdir -p $T/evil/EEEEEEEE; head -c 3000 /dev/urandom > $T/evil/EEEEEEEE/in; head -c 3000 /dev/urandom > $T/evil/FFFFFFFF
FROM=$T/evil image; swap FFFFFFFF EEEEEEEE; into "a file and a folder with the same name"; rescued "a file and a folder with the same name"
image "mknod disk b 8 0" "mknod mem c 1 1" "mknod pipe p" "set_inode_field /f1 mode 0106755" "set_inode_field /f1 uid 0" "set_inode_field /f2 mode 0100000" "set_inode_field /docs mode 0043777" "set_inode_field /docs uid 0"
into "devices, setuid and root's"; rescued "devices, setuid and root's"; is "and they are all there" "$(whole)" 10
image "ln <2> /docs/again" "ln /docs /docs/deep/up" "ln <2> /docs/deep/top"; into "folders that go round"; t0=$(date +%s); rescued "folders that go round"; echo "      it ended in $(($(date +%s) - t0)) s, with $(find $R 2>/dev/null | wc -l) things and $(du -sm $R 2>/dev/null | cut -f1) MB"
image "set_inode_field /f1 size 9000000000000" "set_inode_field /f2 size 18446744073709551615" "set_inode_field /f3 size 5000000000"; into "sizes that lie"; t0=$(date +%s); rescued "sizes that lie"; echo "      it ended in $(($(date +%s) - t0)) s, with $(du -sm $R 2>/dev/null | cut -f1) MB"
is "and the rest came out" "$([ "$(whole)" -ge 7 ] && echo yes)" yes
[ -e $R ] && rm -r $R

echo "== the person says what to do with it"
mkdir -p $H/outside/deep; echo mine > $H/outside/file; chown -R $U: $H/outside
image; into again; e $U "rescue|$S|$R|password|$P" "wait|100" die >/dev/null; su $U -s /bin/sh -c "ln -s $H/outside $R/link; mkdir -p $R/x; ln -s ../../outside/file $R/x/l"
o=$(e $U "drop|$R" "wait|100" rescued die); has "deleted, with all that is in it" "$o" "rescued []"; is "and nothing that a link in it points to" "$([ -e $R ] && echo there) $(cat $H/outside/file)" " mine"
o=$(e $U "drop|$H/outside" "wait|100" die); has "a folder that isn't one of those isn't deleted" "$o" '"code":"missing"'; is "it is there" "$(cat $H/outside/file)" mine

echo "== shared on the network, by whatever name"
mkdir -p $H/shared/in; ln -sfn $H/shared/in $H/looks-private; chown -hR $U: $H/shared $H/looks-private
if [ ! -x /usr/sbin/smbd ]; then
    # root's answer, from the test's own helper: safe-e2e says it as fileshare-status does
    printf '#!/bin/sh\n' > /usr/sbin/smbd; chmod 755 /usr/sbin/smbd
    # (root says it only to an administrator)
    o=$(e $U "rescue|$S|$R|password|$P" "wait|100" die); has "who isn't an administrator can't be told" "$o" '"code":"share-unknown"'
    usermod -aG sudo $U
    export SAFE_E2E_SHARES="$H/shared"
    for to in $H/shared/Out $H/shared/in/Out $H/looks-private/Out; do o=$(e $U "rescue|$S|$to|password|$P" "wait|100" die); has "not into ${to#$H/}" "$o" '"code":"shared"'; [ -e $to ] && fail "and no folder" ; done
    o=$(e $U "rescue|$S|$R|password|$P" "wait|100" die); has "into one that isn't, yes" "$o" ' done '; [ -e $R ] && rm -r $R
    export SAFE_E2E_SHARES=unknown
    o=$(e $U "rescue|$S|$R|password|$P" "wait|100" die); has "when it can't be known it isn't done" "$o" '"code":"share-unknown"'; [ -e $R ] && fail "and no folder" || pass "and no folder"
    o=$(e $U "rescue-unknown|$S|$R|password|$P" "wait|100" die); has "unless the person said yes" "$o" ' done '; [ -e $R ] && rm -r $R
    unset SAFE_E2E_SHARES; gpasswd -d $U sudo >/dev/null; unlink /usr/sbin/smbd
fi
rm -r $H/shared; unlink $H/looks-private

echo "== a debugfs that somebody took over"
mount --bind "$B/rescue-probe" /usr/sbin/debugfs
# what it is to do is the first byte of the image: ext4 has nothing there
probe() { printf "$1" | dd of=$T/i conv=notrunc bs=1 2>/dev/null; into "$2"; [ -e $R ] && rm -r $R; }
umount /usr/sbin/debugfs; image; mount --bind "$B/rescue-probe" /usr/sbin/debugfs
probe T "tries everything"; m0=$(stat -c '%a %Y %s' $H/outside/file); e $U "rescue|$S|$R|password|$P" "wait|100" die >/dev/null
is "tries everything: not one was done" "$(grep DONE $R/report | tr '\n' ';')" ""; is "and it tried" "$(grep -c refused $R/report)" 24; is "the person's file is as it was" "$(stat -c '%a %Y %s' $H/outside/file)" "$m0"; is "nothing outside" "$(ls -d $H/escaped* 2>/dev/null)" ""; gone "tries everything"
probe W "closes its output and writes for ever"; t0=$(date +%s); o=$(e $U "rescue|$S|$R|password|$P" "wait|100" die); has "closes its output and writes for ever: the limit stops it" "$o" '"how":"much"'; echo "      after $(($(date +%s) - t0)) s and $(du -sm $R | cut -f1) MB"; is "it is gone" "$(pidof rescue-probe debugfs)" ""; gone "writes for ever"
probe S "closes its output and stays"
o=$(e $U "begin|rescue|$S|$R|password|$P" "wait|2000" cancel "wait|3000" die); is "closes its output and stays: Cancel ends it" "$(pidof rescue-probe debugfs) $(maps)" " 0"
"$B/safe-e2e" $U "begin|rescue|$S|$R|password|$P" "wait|60000" >/dev/null 2>>$ERR & SP=$!; sleep 3
p=$(pidof debugfs rescue-probe | cut -d' ' -f1); [ -n "$p" ] && pass "it stays there" || fail "it stays there"; h=$(ps -o ppid= -p "$p" | tr -d ' '); kill -9 $h; sleep 0.5
is "root's own helper killed: it dies with it" "$(pidof debugfs rescue-probe)" ""; kill -9 $SP; wait $SP 2>/dev/null; gone "helper killed"
umount /usr/sbin/debugfs; rm -r $H/outside; [ -e $R ] && rm -r $R

echo "== a full destination"
[ -e $T/small ] && unlink $T/small; truncate -s 20M $T/small; mkfs.ext4 -q -F $T/small; mkdir -p /media/$U/small; chmod 755 /media/$U; mount -o loop $T/small /media/$U/small; chown $U: /media/$U/small
FROM=$T/big SIZE=1000M image; into full; o=$(e $U "rescue|$S|/media/$U/small/Out|password|$P" "wait|100" die); echo "      $(echo "$o" | grep ' done \| error ' | cut -c1-170)"; has "it says that it is full" "$o" space; gone "full"
rm -r /media/$U/small/Out 2>/dev/null; umount /media/$U/small

echo "== the ones that a check doesn't give up"
image; debugfs -w -R "clri <2>" $T/i >/dev/null 2>&1; into "without its top folder"; o=$(e $U "rescue|$S|$R|password|$P" "wait|100" die); has "nothing can be read: said" "$o" '"code":"norescue"'; [ -e $R ] && fail "and no empty folder is left" || pass "and no empty folder is left"; gone "without its top folder"
truncate -s 100M $T/i; mkfs.ext4 -q -F -b 4096 -d $T/src $T/i; printf %s "$P" | cryptsetup open --key-file - $S hurt && dd if=$T/i of=/dev/mapper/hurt bs=1M conv=fsync 2>/dev/null; shut_
o=$(e $U "rescue|$S|$R|password|$P" "wait|100" die); has "a good safe isn't rescued" "$o" '"code":"failed"'; [ -e $R ] && fail "and no folder" || pass "and no folder"; gone "a good one"
unlink $S; [ -e $T/i ] && unlink $T/i
echo "safe-rescue-e2e: $ok checks passed, $bad failed"
[ $bad = 0 ]
