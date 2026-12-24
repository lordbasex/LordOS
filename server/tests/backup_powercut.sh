#!/bin/sh
# backup_powercut.sh — the power goes in the middle of a backup, and of a restore (src/backup/engine.c; docs/SYSTEM.md, Backups). It is
# run from outside a THROWAWAY VIRTUAL MACHINE whose disks have no write cache (cache=none), and cuts it off with no warning:
#
#   VM="ssh root@vm" CUT="ssh host qm stop 999" START="ssh host qm start 999" tests/backup_powercut.sh DISK FOLDER [times]
#     DISK in the machine, by its /dev/disk/by-id name (sda and sdb can change places when it starts), is ERASED: the backups go there
#     FOLDER in the machine: this script, safe-e2e and lord-vault
#
# After each cut: every backup in the list holds only whole files, the next backup goes on from what was left and has the same bytes as the
# home folder, and no restored file has its name, size and date without its bytes.
set -u
U=eva H=/home/eva D=/media/eva/Backup
F="a-sparse Papers.safe m-dense small"
e() { "$(dirname "$0")/safe-e2e" $U "backup-to|$D" "$@" 2>>/tmp/powercut.err; }
mach() { echo "$D/LordOS-Backups/$(hostname)-$U"; }
case ${1:-} in
--ready)            # in the machine: the files and the disk
    id $U >/dev/null 2>&1 || useradd -m -s /bin/sh $U
    mkdir -p "$D" /run/lordos; su $U -c "mkdir -p $H/.config/lordos $H/Docs"
    umount "$D" 2>/dev/null; wipefs -qa "$2" || exit 1; mkfs.ext4 -qF "$2"; mount "$2" "$D"; chown $U:$U "$D"
    python3 - $H <<'P'
import os,sys
h=sys.argv[1]
def f(n,size,parts):
    with open(f'{h}/{n}','wb') as o:
        for at,k in parts: o.seek(at); o.write(os.urandom(k))
        o.truncate(size)
M=1<<20
f('a-sparse',1024*M,[(i*50*M,8*M) for i in range(20)]+[(1023*M,M)])
f('Papers.safe',2048*M,[(0,65536)]+[(i*100*M+16*M,15*M) for i in range(20)])
f('m-dense',300*M,[(i*M,M) for i in range(300)]); f('small',5000,[(0,5000)]); f('zz-long',1500*M,[(i*M,M) for i in range(1500)])
P
    chown -R $U:$U $H; : > $H/sums; sync; echo ready ;;
--go)               # changes everything, writes down what the files are, and backs up until the power goes
    mountpoint -q "$D" || mount "$2" "$D" || exit 1; mkdir -p /run/lordos
    for f in $F zz-long; do dd if=/dev/urandom of=$H/$f bs=4096 count=1 conv=notrunc status=none; done
    for f in $F; do echo "$f $(sha256sum < $H/$f | cut -c1-64)"; done >> $H/sums; sync
    echo going; e backup ;;
--restore)          # the last backup, over files that are gone
    mountpoint -q "$D" || mount "$2" "$D" || exit 1; mkdir -p /run/lordos
    for f in $F zz-long; do unlink $H/$f; done; sync
    echo going; e "restore|$(ls "$(mach)" | grep '^2' | tail -1)||1" ;;
--check)            # after it: $3 is what was being done
    mount "$2" "$D" || exit 1; mkdir -p /run/lordos; bad=0
    for s in $(ls "$(mach)" | grep '^2'); do for f in $F; do
        grep -q "^$f $(sha256sum < "$(mach)/$s/$f" | cut -c1-64)\$" $H/sums || { echo "BAD: $s/$f isn't any whole version"; bad=1; }
    done; done
    L=$(mach)/$(ls "$(mach)" | grep '^2' | tail -1)
    if [ "$3" = restore ]; then
        for f in $F zz-long; do
            [ -e $H/$f ] && [ "$(stat -c '%s %Y' $H/$f)" = "$(stat -c '%s %Y' "$L/$f")" ] && ! cmp -s $H/$f "$L/$f" && { echo "BAD: restored $f looks whole and isn't"; bad=1; }
        done
        o=$(e "restore|$(basename "$L")||1"); L2=$L
    else o=$(e backup); L2=$(mach)/$(ls "$(mach)" | grep '^2' | tail -1); fi
    for f in $F zz-long; do cmp $H/$f "$L2/$f" || { echo "BAD: $f after going on"; bad=1; }; done
    [ -z "$(ls -A $H "$(mach)" | grep -E 'bkpart|inprogress|resume')" ] || { echo "BAD: leftovers"; bad=1; }
    echo "checked $bad: $(ls "$(mach)" | grep -c '^2') backups; $(echo "$o" | grep -E '^(backup|restored)')"; sync ;;
/dev/*)
    n=0; bad=0
    up() { until $VM true 2>/dev/null; do perl -e 'select undef,undef,undef,1'; done; }
    up; $VM sh "$2/backup_powercut.sh" --ready "$1" || exit 1
    $VM "sh $2/backup_powercut.sh --go $1"                    # one whole
    for i in $(seq "${3:-10}"); do for what in go restore; do
        ms=$(( (i * 7919 + n * 104729) % 9000 + 300 ))
        # (the cut kills the connection too)
        $VM "sh $2/backup_powercut.sh --$what $1" 2>/dev/null | { read -r x; perl -e "select undef,undef,undef,$ms/1000"; $CUT >/dev/null 2>&1; cat >/dev/null; }
        $START >/dev/null 2>&1; up
        o=$($VM "sh $2/backup_powercut.sh --check $1 $what"); n=$((n + 1))
        echo "cut $n, $ms ms into a $what: $o"
        case $o in *"checked 0"*) ;; *) bad=$((bad + 1)) ;; esac
    done; done
    echo "backup-powercut: $n cuts, $bad bad"; [ $bad = 0 ] ;;
*) sed -n 2,10p "$0"; exit 2 ;;
esac
