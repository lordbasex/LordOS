#!/bin/sh
# dkms-build.sh <module> <kernel release> <kernel build folder> — what DKMS runs for every lordos-mac-* package
# (docs/MAC-DRIVERS.md). It runs the package's build.sh. When that fails or refuses the kernel, it builds an empty module
# with the same name (stub.c) and ends well: Debian's kernel package runs DKMS when it is installed, and one module that
# doesn't build leaves the kernel half installed and stops the person's updates.
set -u
MOD=${1:?usage: dkms-build.sh <module> <kernel release> <kernel build folder>} KVER=${2:?} KDIR=${3:?}
rm -f "$MOD.ko"
if ./build.sh "$KVER" "$KDIR" && [ -f "$MOD.ko" ]; then exit 0; fi
echo "$MOD: the driver is not for $KVER; an empty module takes its place, everything else works as before"
rm -rf stub; mkdir stub && cp stub.c "stub/$MOD.c" && echo "obj-m := $MOD.o" > stub/Kbuild || exit 1
make -C "$KDIR" M="$PWD/stub" modules || exit 1
cp "stub/$MOD.ko" "$MOD.ko"
