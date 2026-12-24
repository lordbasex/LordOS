#!/bin/bash
# filecopy_loop.sh — Files' copy and move jobs (src/fsops.c) on real disks: FAT32 and ext4 loop images and a slow removable
# disk (the kernel's scsi_debug), as root, on a throwaway VM only (it runs losetup, mkfs, mount and modprobe; never on a
# computer with data). Not part of `make test`.
#   cd server && sudo bash tests/filecopy_loop.sh [workdir on an ext4, XFS or btrfs disk, default /var/tmp/fc-loop]
# FSJOB=<binary>: another build of tests/fsjob_cli.c, to run the same checks on older code.
# Checks: a file with holes keeps them on ext4 and reads back the same on FAT32; FAT32's 4 GB limit and the lack of room are
# told before anything is written; a move that runs out of disk, or is cancelled, leaves the original whole and nothing
# behind; on the slow disk a cancel ends within seconds and little of the copy waits in memory.
set -u
W=${1:-/var/tmp/fc-loop}
[ "$(id -u)" = 0 ] || { echo "run as root (on a throwaway VM)"; exit 2; }
for t in mkfs.vfat mkfs.ext4 losetup gcc; do command -v $t >/dev/null || { echo "skipped: needs $t"; exit 0; }; done
P=0 F=0
check() { if eval "$2"; then P=$((P + 1)); echo "PASS $1"; else F=$((F + 1)); echo "FAIL $1"; echo "     $OUT"; fi; }
cleanup() { umount -q "$W"/m/* 2>/dev/null; rmmod scsi_debug 2>/dev/null; rm -rf "$W"; }
cleanup; trap cleanup EXIT
mkdir -p "$W"/{m/fat,m/ext,m/slow,src}
J=${FSJOB:-$W/fsjob}
[ -n "${FSJOB:-}" ] || gcc -D_GNU_SOURCE -O2 -std=c11 -Isrc -o "$J" tests/fsjob_cli.c src/fsops.c -lpthread || exit 2
job() { OUT=$("$J" / "$@" quiet | tail -1); }
num() { sed -n "s/.* $1=\([0-9-]*\).*/\1/p" <<<"$OUT"; }
truncate -s 600M "$W/fat.img"; mkfs.vfat -F 32 "$W/fat.img" >/dev/null; mount -o loop "$W/fat.img" "$W/m/fat"
truncate -s 600M "$W/ext.img"; mkfs.ext4 -q -F "$W/ext.img"; mount -o loop "$W/ext.img" "$W/m/ext"

sparse() { rm -f "$1"; head -c 5M /dev/urandom >"$1"; truncate -s "$2" "$1"; head -c 70001 /dev/urandom | dd of="$1" bs=1 seek=$((7 * 1048576 + 13)) conv=notrunc status=none iflag=fullblock 2>/dev/null; }
sparse "$W/src/huge" 20G
job copy "$W/src/huge" "$W/m/ext/huge"
check "20 GB with 5 MB of data go to a 600 MB ext4 disk" '[[ $OUT == "end done"* ]] && [ "$(num total)" -lt 6000000 ] && [ "$(num bytes)" = "$(num total)" ]'
check "and read back the same" 'cmp -s "$W/src/huge" "$W/m/ext/huge" && [ "$(du -m "$W/m/ext/huge" 2>/dev/null | cut -f1)" -lt 8 ]'
rm -f "$W/m/ext/huge"
job copy "$W/src/huge" "$W/m/fat/huge"
check "FAT32 refuses it by its name and size, at once" '[[ $OUT == *"error=fs.fat32TooLarge name=huge size=21474836480"* ]] && [ "$(num bytes)" = 0 ] && [ ! -e "$W/m/fat/huge" ]'
sparse "$W/src/mid" 900M
job copy "$W/src/mid" "$W/m/fat/mid"
check "900 MB on a 600 MB FAT32 disk: no room, and nothing written" '[[ $OUT == *"error=fs.noRoom need=943718400 free="* ]] && [ "$(num bytes)" = 0 ] && [ ! -e "$W/m/fat/mid" ]'
sparse "$W/src/small" 300M
job copy "$W/src/small" "$W/m/fat/small"
check "300 MB with holes are written whole on FAT32 and read back the same" '[[ $OUT == "end done"* ]] && [ "$(num total)" = 314572800 ] && cmp -s "$W/src/small" "$W/m/fat/small"'
rm -f "$W/m/fat/small"

# a move that finds room when it starts, and none in the middle: something else fills the disk
modprobe scsi_debug removable=1 dev_size_mb=900 delay=30 max_queue=1 num_tgts=1 max_luns=1 opt_blks=1024 2>/dev/null; sleep 1
D=$(ls /sys/bus/pseudo/drivers/scsi_debug/adapter*/host*/target*/*/block 2>/dev/null | tail -1)
if [ -n "$D" ]; then
    mkfs.ext4 -q -F -m 0 -E lazy_itable_init=0,lazy_journal_init=0 "/dev/$D"; mount "/dev/$D" "$W/m/slow"
    head -c 500M /dev/urandom >"$W/src/data"; SUM=$(sha256sum <"$W/src/data")
    ( sleep 3; fallocate -l "$(($(df --output=avail -B1 "$W/m/slow" | tail -1) - 30000000))" "$W/m/slow/other" ) &
    job move "$W/src/data" "$W/m/slow/data"; wait
    check "a move whose disk fills up in the middle: ENOSPC, the original whole, no half copy" '[[ $OUT == "end failed"*ENOSPC* ]] && [ "$(sha256sum <"$W/src/data")" = "$SUM" ] && [ ! -e "$W/m/slow/data" ] && [ "$(num bytes)" -gt 0 ]'
    rm -f "$W/m/slow/other"; sync
    job move "$W/src/data" "$W/m/slow/data" cancel=5000
    echo "     cancelled after 5 s: ended $(num cancel) ms later, at most $(num maxdirty) KB waiting in memory"
    check "a cancelled move on a slow disk: the original whole, no half copy" '[[ $OUT == "end failed"*ECANCELED* ]] && [ "$(sha256sum <"$W/src/data")" = "$SUM" ] && [ ! -e "$W/m/slow/data" ]'
    check "it ended within 3 s of the cancel" '[ "$(num cancel)" -lt 3000 ]'
    check "less than 64 MB of it waited in memory" '[ "$(num maxdirty)" -lt 65536 ]'
    sync
    job move "$W/src/data" "$W/m/slow/data"
    check "and the whole move: the same bytes there, gone here" '[[ $OUT == "end done"* ]] && [ "$(sha256sum <"$W/m/slow/data")" = "$SUM" ] && [ ! -e "$W/src/data" ]'
else echo "skipped: the slow disk needs the kernel's scsi_debug"; fi
echo "filecopy_loop: $P passed, $F failed"
[ $F = 0 ]
