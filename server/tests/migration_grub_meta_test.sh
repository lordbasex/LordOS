#!/bin/sh
# migration_grub_meta_test.sh — packaging/migrations/014-0.8.10-grub-meta.sh's decisions on made-up systems
# (LORDOS_MIGRATION_ROOT: files read there, nothing written or run). Run from server/: sh tests/migration_grub_meta_test.sh
M=../packaging/migrations/014-0.8.10-grub-meta.sh
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
ok=0; bad=0
check() { if printf '%s' "$2" | grep -q -- "$3"; then ok=$((ok + 1)); else bad=$((bad + 1)); echo "FAIL $1: got: $2"; fi; }
run() { LORDOS_MIGRATION_ROOT=$1 LORDOS_MIGRATION_DISK=${2:-} sh -eu "$M" 2>&1; echo "rc=$?"; }
[ "$(dpkg --print-architecture 2>/dev/null)" = amd64 ] || { echo "skipped: needs amd64"; exit 0; }

# no GRUB
mkdir -p "$T/none/boot"
check "no grub.cfg" "$(run "$T/none")" "doesn't boot with GRUB"
# UEFI, a disk LordOS had alone: removable path only
R="$T/uefi-full"; mkdir -p "$R/boot/grub" "$R/sys/firmware/efi" "$R/boot/efi/EFI/BOOT"; touch "$R/boot/grub/grub.cfg"
printf 'xxGRUBxx' > "$R/boot/efi/EFI/BOOT/BOOTX64.EFI"
o=$(run "$R"); check "uefi full: package" "$o" "would ask for grub-efi-amd64"
check "uefi full: removable kept up to date" "$o" "force_efi_extra_removable boolean true"
check "uefi full: NVRAM untouched" "$o" "update_nvram boolean false"
check "uefi full: never fails" "$o" "rc=0"
# UEFI beside Windows: EFI/LordOS, never the removable path (it may be Windows')
R="$T/uefi-shared"; mkdir -p "$R/boot/grub" "$R/sys/firmware/efi" "$R/boot/efi/EFI/LordOS" "$R/boot/efi/EFI/Microsoft/Boot" "$R/boot/efi/EFI/BOOT"
touch "$R/boot/grub/grub.cfg" "$R/boot/efi/EFI/LordOS/grubx64.efi"; printf 'MSFT' > "$R/boot/efi/EFI/BOOT/BOOTX64.EFI"
o=$(run "$R"); check "uefi shared: package" "$o" "would ask for grub-efi-amd64"
check "uefi shared: no removable path" "$o" "force_efi_extra_removable boolean false"
# UEFI, an EFI partition with nothing of LordOS's
R="$T/uefi-other"; mkdir -p "$R/boot/grub" "$R/sys/firmware/efi" "$R/boot/efi/EFI/debian"; touch "$R/boot/grub/grub.cfg"
check "uefi: no LordOS GRUB" "$(run "$R")" "no LordOS GRUB on the EFI partition"
# Legacy BIOS: GRUB in the first sector, a by-id name
R="$T/bios"; mkdir -p "$R/boot/grub/i386-pc" "$R/dev/disk/by-id"; touch "$R/boot/grub/grub.cfg" "$R/boot/grub/i386-pc/core.img"
{ printf 'xxxGRUB '; head -c 504 /dev/zero; } > "$R/dev/sda"
ln -s ../../sda "$R/dev/disk/by-id/ata-WDC_TEST_123"; ln -s ../../sda1 "$R/dev/disk/by-id/ata-WDC_TEST_123-part1"
ln -s ../../sda "$R/dev/disk/by-id/wwn-0x5000"
o=$(run "$R" sda); check "bios: package" "$o" "would ask for grub-pc"
check "bios: by-id install device" "$o" "install_devices multiselect /dev/disk/by-id/ata-WDC_TEST_123$"
# Legacy BIOS whose first sector isn't GRUB's (another boot manager)
head -c 512 /dev/zero > "$R/dev/sda"
check "bios: not GRUB's first sector" "$(run "$R" sda)" "isn't GRUB's"
# Legacy BIOS without core.img
R="$T/bios2"; mkdir -p "$R/boot/grub"; touch "$R/boot/grub/grub.cfg"
check "bios: no core.img" "$(run "$R" sda)" "no /boot/grub/i386-pc/core.img"
# Legacy BIOS, a disk with no by-id name
R="$T/bios3"; mkdir -p "$R/boot/grub/i386-pc" "$R/dev/disk/by-id"; touch "$R/boot/grub/grub.cfg" "$R/boot/grub/i386-pc/core.img"
{ printf 'GRUB'; head -c 508 /dev/zero; } > "$R/dev/vda"
check "bios: no by-id name" "$(run "$R" vda)" "no usable /dev/disk/by-id name"
echo "migration-grub-meta-test: $ok ok, $bad failed"
[ $bad = 0 ]
