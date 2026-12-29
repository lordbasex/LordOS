#!/bin/sh
# check-loaders.sh ISO FOLDER: the EFI loaders of a finished amd64 ISO (docs/ISO.md, "64-bit computers with a 32-bit EFI").
# tools/iso/build.sh runs it last; FOLDER is for its temporary files. It fails, and says why, unless
#   - the EFI partition (efi.img) has bootx64.efi, a 64-bit program, and bootia32.efi, a 32-bit one. grub-mkrescue
#     silently leaves out a platform it doesn't find;
#   - Apple's System/Library/CoreServices/boot.efi is that same bootx64.efi, byte for byte, as in every earlier ISO
#     (tools/iso/mkrescue-xorriso.sh puts it back; if GRUB kept its files elsewhere it would find nothing to put back).
set -eu
ISO=$1
W="$2/loaders"
fail() { echo "check-loaders.sh: $1" >&2; exit 1; }
mkdir -p "$W"
rm -f "$W/efi.img" "$W/boot.efi" "$W/bootx64.efi" "$W/bootia32.efi"
xorriso -osirrox on -indev "$ISO" -extract /efi.img "$W/efi.img" -extract /System/Library/CoreServices/boot.efi "$W/boot.efi" > "$W/xorriso.log" 2>&1 ||
    { tail -20 "$W/xorriso.log" >&2; fail "the loaders of $ISO can't be read"; }
for f in bootx64.efi bootia32.efi; do
    mcopy -n -i "$W/efi.img" "::efi/boot/$f" "$W/$f" || fail "$f isn't on the ISO's EFI partition"
done
# a PE program's machine: the 2 bytes 4 past the header the 4 at 60 point to; 8664 is x86-64, 014c is i386
machine() {
    at=$(od -An -tu4 -j60 -N4 "$1" | tr -d ' ')
    [ -n "$at" ] && od -An -tx2 -j$((at + 4)) -N2 "$1" | tr -d ' '
}
[ "$(machine "$W/bootx64.efi")" = 8664 ] || fail "bootx64.efi isn't a 64-bit loader"
[ "$(machine "$W/bootia32.efi")" = 014c ] || fail "bootia32.efi isn't a 32-bit loader"
cmp "$W/boot.efi" "$W/bootx64.efi" >&2 || fail "System/Library/CoreServices/boot.efi isn't bootx64.efi (tools/iso/mkrescue-xorriso.sh)"
rm -f "$W/efi.img" "$W/boot.efi" "$W/bootx64.efi" "$W/bootia32.efi" "$W/xorriso.log"
rmdir "$W"
