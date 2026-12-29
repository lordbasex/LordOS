#!/bin/sh
# mkdeb-mac-camera.sh — builds lordos-mac-camera_<version>_amd64.deb: the FaceTime HD camera of the MacBooks of 2013-2017
# that has a PCIe chip (Broadcom 1570), docs/MAC-DRIVERS.md. Source only: DKMS builds the module on the person's machine,
# from what is in the package (nothing is downloaded, there or here). The camera also needs a file of Apple's, which is
# not here: until its owner puts it in place, nothing is loaded.
#   tools/iso/mkdeb-mac-camera.sh <output folder>     (from the repository root; needs dpkg-deb, patch, sha256sum)
set -eu
OUTDIR=${1:?usage: mkdeb-mac-camera.sh <output folder>}
. drivers/mac/mkdeb-common.sh
P=lordos-mac-camera
V=$(mac_version)
SRC=drivers/mac/camera
mac_sources "$SRC"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
D=$T/usr/src/$P-$V
mkdir -p "$T/DEBIAN" "$D" "$T/usr/lib/udev/rules.d" "$T/usr/share/doc/$P" "$T/usr/share/$P"
cp "$SRC/Kbuild" "$SRC/build.sh" "$SRC/SOURCES" "$SRC/COPYING" "$SRC"/upstream/fthd_*.[ch] "$D/"
for p in "$SRC"/patches/*.patch; do patch -s --fuzz=0 -d "$D" -p1 < "$p"; done
sed "s/@VERSION@/$V/" "$SRC/dkms.conf" > "$D/dkms.conf"
cp "$SRC/$P.rules" "$T/usr/lib/udev/rules.d/79-$P.rules"
cp "$SRC/copyright" "$T/usr/share/doc/$P/copyright"
cp "$SRC/apple/apple-file.sh" "$SRC/apple/apple-files" "$T/usr/share/$P/"
find "$T/usr" -type d -exec chmod 755 {} +
find "$T/usr" -type f -exec chmod 644 {} +
chmod 755 "$T" "$D/build.sh" "$T/usr/share/$P/apple-file.sh"
mac_dkms_scripts "$P" facetimehd-mac
cat > "$T/DEBIAN/control" <<C
Package: $P
Version: $V
Architecture: amd64
Maintainer: LordOS <lord.basex@gmail.com>
Section: kernel
Priority: optional
Depends: dkms, linux-headers-amd64, kmod
Description: FaceTime HD camera of 2013-2017 MacBooks (not tested on a real Mac yet)
 The PCIe camera of the MacBook Air of 2013 to 2017, the MacBook Pro of late
 2013 to 2017 and the 12-inch MacBook (MacBookAir6,1 to 7,2, MacBookPro11,1 to
 14,1, MacBook8,1 to 10,1), from the facetimehd project with corrections of
 ours, built by DKMS for each installed kernel. On any other computer it does
 nothing.
 .
 The camera doesn't work without a firmware file of Apple's, which is not in
 this package and which LordOS doesn't distribute. Until it is in place the
 driver is not loaded. /usr/share/$P/apple-file.sh checks and
 unpacks one that you already have.
 .
 Nobody at LordOS has tried it on one of these Macs yet.
C
dpkg-deb --root-owner-group --build "$T" "$OUTDIR/${P}_${V}_amd64.deb" >/dev/null
echo "$OUTDIR/${P}_${V}_amd64.deb"
