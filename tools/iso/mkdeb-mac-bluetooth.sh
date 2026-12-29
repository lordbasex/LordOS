#!/bin/sh
# mkdeb-mac-bluetooth.sh — builds lordos-mac-bluetooth_<version>_amd64.deb: Bluetooth for the four Macs whose Broadcom
# chip is on a serial port and that the kernel's driver often fails to start (docs/MAC-DRIVERS.md). Source only: DKMS
# builds the module on the person's machine, from what is in the package (nothing is downloaded, there or here). The
# module is one of its own: Debian's hci_uart stays as it is.
#   tools/iso/mkdeb-mac-bluetooth.sh <output folder>     (from the repository root; needs dpkg-deb, sha256sum)
set -eu
OUTDIR=${1:?usage: mkdeb-mac-bluetooth.sh <output folder>}
. drivers/mac/mkdeb-common.sh
P=lordos-mac-bluetooth
V=$(mac_version)
SRC=drivers/mac/bluetooth
mac_sources "$SRC"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
D=$T/usr/src/$P-$V
mkdir -p "$T/DEBIAN" "$D" "$T/usr/lib/udev/rules.d" "$T/usr/share/doc/$P"
cp "$SRC/hci-bcm-mac.c" "$SRC/Kbuild" "$SRC/build.sh" "$SRC/SOURCES" "$SRC/COPYING" "$D/"
sed "s/@VERSION@/$V/" "$SRC/dkms.conf" > "$D/dkms.conf"
cp "$SRC/79-$P.rules" "$T/usr/lib/udev/rules.d/"
cp "$SRC/copyright" "$T/usr/share/doc/$P/copyright"
find "$T/usr" -type d -exec chmod 755 {} +
find "$T/usr" -type f -exec chmod 644 {} +
chmod 755 "$T" "$D/build.sh"
mac_dkms_scripts "$P" hci-bcm-mac
cat > "$T/DEBIAN/control" <<C
Package: $P
Version: $V
Architecture: amd64
Maintainer: LordOS <lord.basex@gmail.com>
Section: kernel
Priority: optional
Depends: dkms, linux-headers-amd64, kmod
Description: Bluetooth for four Macs of 2016-2017 (not tested on a real Mac yet)
 For the MacBook of 2016 and 2017 and the MacBook Pro of 2016 and 2017 with
 two ports (MacBook9,1, MacBook10,1, MacBookPro13,1 and MacBookPro14,1), whose
 Bluetooth is missing after many starts. DKMS builds it for each installed
 kernel. On any other computer it does nothing. Debian's own driver is not
 replaced.
 .
 Nobody at LordOS has tried it on one of these Macs yet.
C
dpkg-deb --root-owner-group --build "$T" "$OUTDIR/${P}_${V}_amd64.deb" >/dev/null
echo "$OUTDIR/${P}_${V}_amd64.deb"
