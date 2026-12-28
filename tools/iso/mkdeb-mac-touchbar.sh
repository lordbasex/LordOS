#!/bin/sh
# mkdeb-mac-touchbar.sh — builds lordos-mac-touchbar_<version>_amd64.deb: the keys of the Touch Bar (Escape, F1-F12,
# brightness, keyboard light, player, volume) of the MacBook Pros of 2016-2017 with a T1 chip (docs/MAC-DRIVERS.md).
# Source only: DKMS builds the module on the person's machine, from what is in the package (nothing is downloaded, there
# or here). There is no service: the kernel module does it all.
#   tools/iso/mkdeb-mac-touchbar.sh <output folder>     (from the repository root; needs dpkg-deb, sha256sum)
set -eu
OUTDIR=${1:?usage: mkdeb-mac-touchbar.sh <output folder>}
. drivers/mac/mkdeb-common.sh
P=lordos-mac-touchbar
V=$(mac_version)
SRC=drivers/mac/touchbar
mac_sources "$SRC"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
D=$T/usr/src/$P-$V
mkdir -p "$T/DEBIAN" "$D" "$T/usr/lib/modprobe.d" "$T/usr/lib/udev/rules.d" "$T/usr/share/doc/$P"
cp "$SRC/hid-touchbar-mac.c" "$SRC/Kbuild" "$SRC/build.sh" "$SRC/SOURCES" "$SRC/COPYING" "$D/"
sed "s/@VERSION@/$V/" "$SRC/dkms.conf" > "$D/dkms.conf"
cp "$SRC/$P.modprobe" "$T/usr/lib/modprobe.d/$P.conf"
cp "$SRC/$P.rules" "$T/usr/lib/udev/rules.d/40-$P.rules"
cp "$SRC/copyright" "$T/usr/share/doc/$P/copyright"
find "$T/usr" -type d -exec chmod 755 {} +
find "$T/usr" -type f -exec chmod 644 {} +
chmod 755 "$T" "$D/build.sh"
mac_dkms_scripts "$P" hid-touchbar-mac
cat > "$T/DEBIAN/control" <<C
Package: $P
Version: $V
Architecture: amd64
Maintainer: LordOS <lord.basex@gmail.com>
Section: kernel
Priority: optional
Depends: dkms, linux-headers-amd64, kmod
Description: Touch Bar keys of 2016-2017 MacBook Pros (not tested on a real Mac yet)
 Escape, F1 to F12, brightness, keyboard light, player and volume keys on the
 Touch Bar of the MacBookPro13,2, 13,3, 14,2 and 14,3 (T1 chip), built by DKMS
 for each installed kernel. The Fn key switches between the special keys and
 F1 to F12. Touch ID is not supported.
 On any other computer it does nothing.
 .
 Nobody at LordOS has tried it on one of these Macs yet.
C
dpkg-deb --root-owner-group --build "$T" "$OUTDIR/${P}_${V}_amd64.deb" >/dev/null
echo "$OUTDIR/${P}_${V}_amd64.deb"
