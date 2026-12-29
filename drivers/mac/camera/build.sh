#!/bin/sh
# build.sh <kernel release> <kernel build folder> — builds facetimehd-mac.ko in the current folder (DKMS's copy of
# /usr/src/lordos-mac-camera-<version>). docs/MAC-DRIVERS.md. Reads and writes only this folder and never the network.
# The driver uses only what the kernel offers to every module (V4L2, videobuf2, PCI), so nothing else has to be checked:
# a kernel that changed some of it makes the build fail, and dkms-build.sh takes it from there.
set -eu
KVER=${1:?usage: build.sh <kernel release> <kernel build folder>}
KDIR=${2:?usage: build.sh <kernel release> <kernel build folder>}
make -C "$KDIR" M="$PWD" modules
[ -f facetimehd-mac.ko ] || { echo "lordos-mac-camera: no module for $KVER" >&2; exit 1; }
