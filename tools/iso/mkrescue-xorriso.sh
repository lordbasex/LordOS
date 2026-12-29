#!/bin/sh
# mkrescue-xorriso.sh: what tools/iso/build.sh gives grub-mkrescue as its xorriso on amd64 (--xorriso=). grub-mkrescue
# has the ISO's boot files ready in a temporary folder when it calls it, and with the 32-bit EFI GRUB beside the 64-bit
# one it writes Apple's System/Library/CoreServices/boot.efi as a "fat" file of both. Until then that file was the
# 64-bit loader alone, which every Mac with a 64-bit EFI has been starting: it stays that, byte for byte, so nothing
# changes for them. The Macs with a 32-bit EFI start EFI/BOOT/BOOTIA32.EFI (docs/ISO.md, "64-bit computers with a
# 32-bit EFI"). Everything else goes to the real xorriso as it came.
set -eu
for a in "$@"; do
    case "$a" in /*) ;; *) continue ;; esac
    fat="$a/System/Library/CoreServices/boot.efi"
    if [ -f "$fat" ]; then
        x64=$(find "$a" -maxdepth 3 -ipath "$a/efi/boot/bootx64.efi" -type f)
        [ -n "$x64" ] || { echo "mkrescue-xorriso.sh: no bootx64.efi beside boot.efi" >&2; exit 1; }
        cp -f "$x64" "$fat"
    fi
done
exec "${XORRISO:-xorriso}" "$@"
