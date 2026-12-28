#!/bin/sh
# build.sh <kernel release> <kernel build folder> — builds hci-bcm-mac.ko in the current folder (DKMS's copy of
# /usr/src/lordos-mac-bluetooth-<version>). docs/MAC-DRIVERS.md. dkms-build.sh runs it and takes care of a failure.
# Unlike the sound driver it uses no private structure of the kernel: only what the headers package declares, and three
# functions of btbcm (hci-bcm-mac.c declares them; the same in both series). So it needs no check of each kernel.
# Reads and writes only this folder and never the network.
set -eu
KVER=${1:?usage: build.sh <kernel release> <kernel build folder>}
KDIR=${2:?usage: build.sh <kernel release> <kernel build folder>}
case "$KVER" in
6.12.*|7.3.*) ;;
*) echo "lordos-mac-bluetooth: nobody has checked it with the kernel $KVER" >&2; exit 1 ;;
esac
make -C "$KDIR" M="$PWD" modules
