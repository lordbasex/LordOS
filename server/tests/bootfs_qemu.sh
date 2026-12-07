#!/bin/bash
# bootfs_qemu.sh — does GRUB, as the installer writes it, boot with /boot on ext4, xfs and btrfs (plain btrfs, no
# subvolumes), on Legacy BIOS (i386-pc in a bios_grub partition, SeaBIOS) and UEFI (x86_64-efi on an ESP, OVMF)?
# For each pair it makes a GPT image on a loop device (bios_grub, ESP, /boot of that file system), runs the
# real grub-install, and boots the image in QEMU with a grub.cfg on /boot that prints a marker on the serial
# line: the marker means GRUB read its modules and its config from that file system. Needs root, grub-pc-bin,
# grub-efi-amd64-bin, qemu-system-x86_64, SeaBIOS, OVMF and the mkfs tools (MKFS_ROOT=<dir with usr/sbin> to use
# an unpacked xfsprogs/btrfs-progs). Only loop devices on images in a new folder under $IMGDIR. Not in `make test`.
#
#   sudo sh -c 'cd server && bash tests/bootfs_qemu.sh'
set -u
cd "$(dirname "$0")/.." || exit 1
IMGDIR=${IMGDIR:-/var/tmp/lordos-install/img}
OVMF=${OVMF:-/usr/share/ovmf/OVMF.fd}
for t in qemu-system-x86_64 grub-install sgdisk mkfs.vfat; do command -v $t >/dev/null || { echo "skipped: needs $t"; exit 0; }; done
[ -f "$OVMF" ] || { echo "skipped: needs OVMF"; exit 0; }
if [ -n "${MKFS_ROOT:-}" ]; then export PATH="$MKFS_ROOT/usr/sbin:$MKFS_ROOT/usr/bin:$PATH" LD_LIBRARY_PATH="$MKFS_ROOT/usr/lib/x86_64-linux-gnu"; fi
mkdir -p "$IMGDIR"
W=$(mktemp -d "$IMGDIR/bootfs.XXXXXX") || exit 1
IMG=$W/disk.img LOOP='' MNT=$W/mnt
mkdir -p "$MNT"
pass=0 fail=0
detach() { [ -n "$LOOP" ] && { umount -R "$MNT" 2>/dev/null; losetup -d "$LOOP"; LOOP=''; udevadm settle --timeout=5; }; }
trap 'detach; rm -rf "$W"' EXIT

one() {     # one <fs> <bios|uefi>
    local fs=$1 fw=$2
    command -v mkfs.$fs >/dev/null || { echo "  skipped $fs: no mkfs.$fs"; return; }
    rm -f "$IMG"; truncate -s 2G "$IMG"
    sgdisk -o -n 1:2048:4095 -t 1:ef02 -n 2:4096:+200M -t 2:ef00 -n 3:0:+1G -t 3:8300 "$IMG" >/dev/null
    LOOP=$(losetup --find --show -P "$IMG"); udevadm settle --timeout=5
    mkfs.vfat -F 32 "${LOOP}p2" >/dev/null
    case $fs in
        ext4)  mkfs.ext4 -F -q -L boot "${LOOP}p3" ;;
        xfs)   mkfs.xfs -f -q -L boot "${LOOP}p3" ;;
        btrfs) mkfs.btrfs -f -q -L boot "${LOOP}p3" >/dev/null ;;
    esac
    mount "${LOOP}p3" "$MNT"; mkdir -p "$MNT/boot" "$MNT/efi"
    mount "${LOOP}p2" "$MNT/efi"
    local r
    if [ "$fw" = bios ]; then grub-install --target=i386-pc --boot-directory="$MNT/boot" "$LOOP" >/dev/null 2>&1; r=$?
    else grub-install --target=x86_64-efi --efi-directory="$MNT/efi" --boot-directory="$MNT/boot" --removable --no-nvram >/dev/null 2>&1; r=$?; fi
    # what grub-mkconfig asks first about /boot: grub-probe must name its file system
    local probed; probed=$(grub-probe --target=fs "$MNT/boot" 2>/dev/null)
    [ "$probed" = "$fs" ] || [ "$fs" = ext4 -a "$probed" = ext2 ] && { pass=$((pass + 1)); echo "  ok      grub-probe sees /boot as $probed"; } \
        || { fail=$((fail + 1)); echo "  FAILED  grub-probe on $fs: [$probed]"; }
    printf 'serial --unit=0 --speed=115200\nterminal_output serial console\necho LORDOS-BOOT-OK-%s-%s\nsleep 1\nhalt\n' "$fs" "$fw" >"$MNT/boot/grub/grub.cfg"
    sync; detach
    [ $r = 0 ] || { fail=$((fail + 1)); echo "  FAILED  $fs/$fw: grub-install"; return; }
    local fwopt=() out=$W/serial.txt
    [ "$fw" = uefi ] && fwopt=(-bios "$OVMF")
    rm -f "$out"
    timeout 90 qemu-system-x86_64 -m 256 -display none -no-reboot -serial file:"$out" "${fwopt[@]}" \
        -drive file="$IMG",format=raw,if=virtio >/dev/null 2>&1
    if grep -q "LORDOS-BOOT-OK-$fs-$fw" "$out" 2>/dev/null; then pass=$((pass + 1)); echo "  ok      /boot on $fs boots through $fw"
    else fail=$((fail + 1)); echo "  FAILED  /boot on $fs through $fw: $(tr -cd '[:print:]\n' <"$out" 2>/dev/null | tail -2 | tr '\n' ' ')"; fi
}
for fs in ext4 xfs btrfs; do for fw in bios uefi; do one $fs $fw; done; done
echo "== $pass passed, $fail failed"
[ "$fail" = 0 ]
