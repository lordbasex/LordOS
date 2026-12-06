# 0.8.10: GRUB's firmware package for systems installed before it (approved by the maintainer 2026-12-06;
# server/src/pkg/grubmeta.h). LordOS's disk installer copied the live system, which has GRUB's binaries for both
# firmwares (grub-pc-bin, grub-efi-amd64-bin) but neither grub-pc nor grub-efi-amd64, so a Debian security update of
# GRUB replaced /usr/lib/grub and never the boot loader on the disk. This finds, without guessing, which firmware the
# system boots with and where its boot loader is, writes the debconf answers that keep the installer's choices, and
# names the package in /var/lib/lordos/grub-meta.want; LordOS's next update installs it (server/src/pkg/pkg.c
# pkg_act_upgrade; packages are never installed from inside a package's postinst, which holds dpkg's lock). Never both
# packages (they conflict):
#   - UEFI (/sys/firmware/efi): grub-efi-amd64 (grub-efi-arm64), only when the EFI partition is mounted at /boot/efi
#     and holds LordOS's GRUB (EFI/LordOS/grubx64.efi or the removable EFI/BOOT/BOOTX64.EFI being GRUB); the removable
#     path is kept up to date only when EFI/BOOT is GRUB and no other system has a folder there; NVRAM is never touched
#   - Legacy BIOS (x86-64): grub-pc, only when /boot/grub/i386-pc/core.img exists, the disk holding /boot (or /) is one
#     whole disk whose first sector is GRUB's boot code, and that disk has a /dev/disk/by-id name
# Anything else (a system that doesn't boot with GRUB, a package already there, LVM/RAID/several disks, a disk without
# a stable name, an unknown EFI layout): nothing is changed and the reason is printed (dpkg's output, the update's log).
# Running it again changes nothing. It never fails the package's configuration: every step is optional.
# LORDOS_MIGRATION_ROOT (tests only): files are read there and nothing is written or run except the decision, printed.
R=${LORDOS_MIGRATION_ROOT:-}
say() { echo "LordOS: migration 014 (GRUB package): $*"; }
installed() { [ -z "$R" ] && dpkg-query -W -f '${Status}' "$1" 2>/dev/null | grep -q 'install ok installed'; }
arch=$(dpkg --print-architecture 2>/dev/null || echo unknown)
case $arch in amd64) efipkg=grub-efi-amd64; efiname=grubx64.efi; removable=BOOTX64.EFI ;;
              arm64) efipkg=grub-efi-arm64; efiname=grubaa64.efi; removable=BOOTAA64.EFI ;;
              *) say "nothing to do on $arch"; exit 0 ;; esac
for p in grub-pc grub-efi-amd64 grub-efi-arm64 grub-efi-ia32; do
    if installed "$p"; then say "$p is already installed"; exit 0; fi
done
if [ ! -e "$R/boot/grub/grub.cfg" ]; then say "this system doesn't boot with GRUB (no /boot/grub/grub.cfg): nothing changed"; exit 0; fi

seed=""
if [ -d "$R/sys/firmware/efi" ]; then
    pkg=$efipkg
    installed "${efipkg}-bin" || [ -n "$R" ] || { say "${efipkg}-bin isn't installed: nothing changed"; exit 0; }
    if [ -z "$R" ] && ! mountpoint -q /boot/efi 2>/dev/null; then say "no EFI partition at /boot/efi: nothing changed"; exit 0; fi
    E="$R/boot/efi/EFI"
    ours=0; rem=0; others=0
    [ -f "$E/LordOS/$efiname" ] || [ -f "$E/lordos/$efiname" ] && ours=1
    if [ -f "$E/BOOT/$removable" ] && grep -aq 'GRUB' "$E/BOOT/$removable" 2>/dev/null; then rem=1; fi
    for d in "$E"/*; do
        [ -d "$d" ] || continue
        case ${d##*/} in BOOT|boot|Boot|LordOS|lordos) ;; *) others=1 ;; esac
    done
    if [ $ours = 0 ] && [ $rem = 0 ]; then say "no LordOS GRUB on the EFI partition: nothing changed"; exit 0; fi
    # the removable path is LordOS's to refresh only when nothing else lives on that EFI partition
    force=false
    [ $rem = 1 ] && [ $others = 0 ] && force=true
    seed="$pkg grub2/update_nvram boolean false
$pkg grub2/force_efi_extra_removable boolean $force"
else
    [ "$arch" = amd64 ] || { say "no UEFI and not x86-64: nothing changed"; exit 0; }
    pkg=grub-pc
    installed grub-pc-bin || [ -n "$R" ] || { say "grub-pc-bin isn't installed: nothing changed"; exit 0; }
    [ -f "$R/boot/grub/i386-pc/core.img" ] || { say "no /boot/grub/i386-pc/core.img (GRUB isn't installed for BIOS): nothing changed"; exit 0; }
    if [ -n "$R" ]; then disk=${LORDOS_MIGRATION_DISK:-}
    else
        src=$(findmnt -n -o SOURCE --target /boot 2>/dev/null | head -1)
        [ -n "$src" ] || src=$(findmnt -n -o SOURCE / 2>/dev/null | head -1)
        case $src in /dev/*) ;; *) say "/boot isn't on a device ($src): nothing changed"; exit 0 ;; esac
        [ "$(lsblk -n -d -o TYPE "$src" 2>/dev/null)" = part ] || { say "/boot isn't on a plain partition ($src; LVM, RAID or encryption): nothing changed"; exit 0; }
        disk=$(lsblk -n -d -o PKNAME "$src" 2>/dev/null | head -1)
    fi
    case $disk in ''|*/*|*' '*) say "the disk holding /boot wasn't found: nothing changed"; exit 0 ;; esac
    [ -b "$R/dev/$disk" ] || [ -n "$R" ] || { say "/dev/$disk isn't a block device: nothing changed"; exit 0; }
    if ! dd if="$R/dev/$disk" bs=512 count=1 2>/dev/null | grep -aq 'GRUB'; then
        say "the first sector of /dev/$disk isn't GRUB's: nothing changed"; exit 0
    fi
    id=""
    for pre in ata- nvme- scsi- virtio- usb- mmc- ''; do
        for l in "$R"/dev/disk/by-id/"$pre"*; do
            [ -L "$l" ] || continue
            n=${l##*/}
            case $n in *-part*) continue ;; esac
            [ "$(readlink -f "$l")" = "$R/dev/$disk" ] || [ "$(basename "$(readlink "$l")")" = "$disk" ] || continue
            [ -z "$id" ] || [ ${#n} -lt ${#id} ] && id=$n
        done
        [ -n "$id" ] && break
    done
    case $id in ''|*[!A-Za-z0-9._:-]*) say "/dev/$disk has no usable /dev/disk/by-id name: nothing changed"; exit 0 ;; esac
    seed="grub-pc grub-pc/install_devices multiselect /dev/disk/by-id/$id
grub-pc grub-pc/install_devices_empty boolean false"
fi

if [ -n "$R" ]; then say "would ask for $pkg"; printf '%s\n' "$seed"; exit 0; fi
if ! printf '%s\n' "$seed" | debconf-set-selections 2>/dev/null; then say "debconf answers not written (debconf busy?): nothing changed"; exit 0; fi
mkdir -p /var/lib/lordos
umask 022
if printf '%s\n' "$pkg" > /var/lib/lordos/grub-meta.want.new && mv -f /var/lib/lordos/grub-meta.want.new /var/lib/lordos/grub-meta.want; then
    say "$pkg will be installed by the next update"
else
    rm -f /var/lib/lordos/grub-meta.want.new
    say "could not write /var/lib/lordos/grub-meta.want: nothing changed"
fi
exit 0
