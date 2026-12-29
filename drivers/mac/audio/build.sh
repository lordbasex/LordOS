#!/bin/sh
# build.sh <kernel release> <kernel build folder> — builds snd-hda-codec-cs8409-mac.ko in the current folder (DKMS's
# copy of /usr/src/lordos-mac-audio-<version>). docs/MAC-DRIVERS.md.
# The driver uses structures that only the kernel's own source has. It is built only for a kernel whose structures are
# known to be those of kernel-<series>/: otherwise it would load and crash (snd_hda_macbookpro issue 193).
#   6.12: the kernel's checksums (Module.symvers) of every private function used equal ours, any 6.12 release
#   7.3:  the exact releases in verified-kernels
# Reads and writes only this folder and never the network.
set -eu
KVER=${1:?usage: build.sh <kernel release> <kernel build folder>}
KDIR=${2:?usage: build.sh <kernel release> <kernel build folder>}
no() { echo "lordos-mac-audio: not built for $KVER: $*" >&2; exit 1; }
case "$KVER" in
    6.12.*) S=6.12 ;;
    7.3.*)  S=7.3 ;;
    *) no "only Debian's 6.12 and 7.3 kernels are known" ;;
esac
cp "kernel-$S"/*.h .
if grep -q '^CONFIG_MODVERSIONS=y' "$KDIR/.config"; then
    rm -rf abi; mkdir abi
    cp abi-*.c "kernel-$S"/*.h abi/
    echo 'obj-m := abi-generic.o abi-jack.o abi-parser.o' > abi/Kbuild
    make -C "$KDIR" M="$PWD/abi" abi-generic.o abi-jack.o abi-parser.o || no "its sound headers don't fit ours"
    cat abi/.abi-*.o.cmd | sed -n 's/^#SYMVER \([^ ]*\) \(0x[0-9a-f]*\)$/\1 \2/p' > abi/ours
    want=$(cat abi-*.c | grep -c '^EXPORT_SYMBOL_GPL(')
    [ "$(wc -l < abi/ours)" = "$want" ] || no "the checksums could not be computed"
    while read -r sym crc; do
        k=$(awk -v s="$sym" '$2 == s { print $1 }' "$KDIR/Module.symvers")
        [ "$k" = "$crc" ] || no "its private sound interface changed ($sym: $k, ours $crc)"
    done < abi/ours
    echo "lordos-mac-audio: the $want private sound functions of $KVER match kernel-$S"
else
    grep -qxF "$KVER" verified-kernels || no "this release has not been checked (verified-kernels)"
fi
make -C "$KDIR" M="$PWD" modules
[ -f snd-hda-codec-cs8409-mac.ko ] || no "the build made no module"
