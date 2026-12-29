#!/bin/sh
# backup_powerlog.sh — the power goes at every moment of an encrypted backup of the new kind (docs/BACKUP-KEYS.md), on ext4, Btrfs and exFAT: see
# backup_powerlog_test.c. It makes a small virtual machine with this computer's kernel (KVM, no network, nothing of this computer but the programs it needs),
# whose disks are files in WORK; no root is needed.
#
#   tests/backup_powerlog.sh WORK [seed] [fs ...]        WORK: an empty folder with 3 GB. BTRFS: the folder with mkfs.btrfs, when it isn't installed
set -eu
W=${1:?a folder}; SEED=${2:-1}; [ $# -gt 2 ] && shift 2 || set -- ext4 btrfs exfat
cd "$(dirname "$0")/.."
mkdir -p "$W/root"; R=$W/root; K=$(uname -r)
make -s build/backup-powerlog-test
PATH=$PATH:/usr/sbin:/sbin:${BTRFS:-}
mkdir -p "$R/bin" "$R/mod" "$R/w" "$R/proc" "$R/sys" "$R/dev" "$R/tmp" "$R/etc" "$R/run"
for p in sh find sort tr xargs sha256sum cp mkdir head seq dd chmod cat grep cut mv ln touch truncate stat wc du awk mktemp dirname $(for x; do echo "mkfs.$x"; [ "$x" != exfat ] || echo fsck.exfat; done) dmsetup busybox build/backup-powerlog-test; do
    b=$(command -v "$p") || { echo "skipped: needs $p"; exit 0; }
    cp -L "$b" "$R/bin/$(basename "$p")"
    ldd "$b" 2>/dev/null | grep -oE '/[^ ]+' | while read -r l; do mkdir -p "$R$(dirname "$l")"; cp -Ln "$l" "$R$l"; done
done
ln -sf busybox "$R/bin/rm"           # (what this computer has under that name may be a script)
for m in $(for x in virtio_pci virtio_blk brd dm-log-writes dm-snapshot ext4 btrfs exfat; do modprobe -S "$K" --show-depends "$x" 2>/dev/null; done | awk '$1=="insmod" && !s[$2]++ {print $2}'); do
    n=$(basename "$m"); case $m in *.xz) xz -dc "$m" > "$R/mod/${n%.xz}"; n=${n%.xz} ;; *) cp "$m" "$R/mod/$n" ;; esac; echo "$n"
done > "$R/mod/list"
cat > "$R/init" <<'I'
#!/bin/sh
export DM_DISABLE_UDEV=1 PATH=/bin TMPDIR=/tmp HOME=/tmp
busybox mount -t proc p /proc; busybox mount -t sysfs s /sys; busybox mount -t devtmpfs d /dev
while read -r m; do case $m in brd.ko) busybox insmod /mod/$m rd_nr=2 rd_size=409600 ;; *) busybox insmod /mod/$m ;; esac; done < /mod/list
fs=$(grep -o 'fs=[a-z0-9]*' /proc/cmdline | cut -c4-); seed=$(grep -o 'seed=[0-9]*' /proc/cmdline | cut -c6-)
go() {
    mkdir -p /w/disk
    n=$(busybox blockdev --getsz /dev/vda)
    echo "0 $n log-writes /dev/vda /dev/vdb" | dmsetup create log || return 2
    case $fs in ext4) mkfs.ext4 -qF /dev/mapper/log ;; btrfs) mkfs.btrfs -qf /dev/mapper/log >/dev/null ;; exfat) mkfs.exfat /dev/mapper/log >/dev/null ;; esac || return 2
    busybox sync; dmsetup message log 0 mark mkfs
    busybox mount -t $fs /dev/mapper/log /w/disk || return 2
    backup-powerlog-test make || return 2
    busybox umount /w/disk; dmsetup remove log || return 2
    backup-powerlog-test cuts /dev/vdb /dev/ram0 /dev/ram1 $fs $seed
}
go; echo "exit $?"
busybox poweroff -f
I
chmod 755 "$R/init"
(cd "$R" && find . | busybox cpio -o -H newc 2>/dev/null | gzip -1) > "$W/initrd"
bad=0
for fs; do
    rm -f "$W/disk" "$W/log"; truncate -s 400M "$W/disk"; truncate -s 2G "$W/log"
    timeout 3000 qemu-system-x86_64 -enable-kvm -cpu host -smp 2 -m 3000 -nographic -no-reboot -nic none -kernel "/boot/vmlinuz-$K" -initrd "$W/initrd" \
        -append "console=ttyS0 quiet panic=-1 fs=$fs seed=$SEED" -drive "file=$W/disk,if=virtio,format=raw,cache=unsafe" -drive "file=$W/log,if=virtio,format=raw,cache=unsafe" > "$W/$fs.txt" 2>&1 </dev/null || true
    grep -aE 'FAIL|powerlog|exit|No space|panic' "$W/$fs.txt" | tail -40
    grep -aq '^exit 0' "$W/$fs.txt" || bad=1
done
rm -f "$W/disk" "$W/log"
exit $bad
