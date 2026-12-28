#!/bin/sh
# build.sh <kernel release> <kernel build folder> — builds hid-touchbar-mac.ko in the current folder (DKMS's copy of
# /usr/src/lordos-mac-touchbar-<version>). docs/MAC-DRIVERS.md. The driver uses only interfaces every kernel offers to
# modules, so there is nothing to compare first. Reads and writes only this folder and never the network.
set -eu
KVER=${1:?usage: build.sh <kernel release> <kernel build folder>}
KDIR=${2:?usage: build.sh <kernel release> <kernel build folder>}
make -C "$KDIR" M="$PWD" modules
[ -f hid-touchbar-mac.ko ] || { echo "lordos-mac-touchbar: not built for $KVER: the build made no module" >&2; exit 1; }
