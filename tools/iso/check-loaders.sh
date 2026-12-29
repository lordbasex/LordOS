#!/bin/sh
# check-loaders.sh ISO FOLDER: the EFI loaders of a finished amd64 ISO (docs/ISO.md, "64-bit computers with a 32-bit EFI").
# tools/iso/build.sh runs it last; FOLDER is for its temporary files. It fails, and says why, unless
#   - the EFI partition (efi.img) has bootx64.efi, a 64-bit program, and bootia32.efi, a 32-bit one. grub-mkrescue
#     silently leaves out a platform it doesn't find;
#   - Apple's System/Library/CoreServices/boot.efi is that same bootx64.efi, byte for byte, as in every earlier ISO
#     (tools/iso/mkrescue-xorriso.sh puts it back; if GRUB kept its files elsewhere it would find nothing to put back);
#   - the menu starts Linux with efi=noruntime on a 32-bit EFI and only there: every "linux" line ends in $efi32, which is
#     set once, inside the test for that firmware, and is empty before it (docs/ISO.md, "Starts that stop").
set -eu
ISO=$1
W="$2/loaders"
fail() { echo "check-loaders.sh: $1" >&2; exit 1; }
mkdir -p "$W"
rm -f "$W/efi.img" "$W/boot.efi" "$W/bootx64.efi" "$W/bootia32.efi" "$W/grub.cfg"
xorriso -osirrox on -indev "$ISO" -extract /efi.img "$W/efi.img" -extract /System/Library/CoreServices/boot.efi "$W/boot.efi" -extract /boot/grub/grub.cfg "$W/grub.cfg" > "$W/xorriso.log" 2>&1 ||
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
grep -q '^ *linux ' "$W/grub.cfg" || fail "the menu starts nothing"
! grep '^ *linux ' "$W/grub.cfg" | grep -vq ' \$efi32$' || fail "an entry of the menu doesn't end in \$efi32"
[ "$(grep -v '^#' "$W/grub.cfg" | grep -v '^ *linux ' | grep -A1 efi32)" = 'set efi32=
if [ "$grub_platform" = efi -a "$grub_cpu" = i386 ]; then
    set efi32=efi=noruntime
fi' ] || fail "the menu doesn't set \$efi32 as it should"
rm -f "$W/efi.img" "$W/boot.efi" "$W/bootx64.efi" "$W/bootia32.efi" "$W/grub.cfg" "$W/xorriso.log"
rmdir "$W"
