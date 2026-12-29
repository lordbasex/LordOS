#!/bin/sh
# mkdeb-mac-audio.sh — builds lordos-mac-audio_<version>_amd64.deb: sound for the Macs of 2016-2019 without a T2 chip
# whose sound chip is a Cirrus Logic CS8409 (docs/MAC-DRIVERS.md). Source only: DKMS builds the module on the person's
# machine, from what is in the package (nothing is downloaded, there or here). The module is one of its own: Debian's
# snd-hda-codec-cs8409, which Dell laptops use, stays as it is.
#   tools/iso/mkdeb-mac-audio.sh <output folder>     (from the repository root; needs dpkg-deb, patch, sha256sum)
set -eu
OUTDIR=${1:?usage: mkdeb-mac-audio.sh <output folder>}
. drivers/mac/mkdeb-common.sh
P=lordos-mac-audio
V=$(mac_version)
SRC=drivers/mac/audio
mac_sources "$SRC"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
D=$T/usr/src/$P-$V
mkdir -p "$T/DEBIAN" "$D" "$T/usr/lib/udev/rules.d" "$T/usr/share/doc/$P"
cp "$SRC"/cs8409-mac.[ch] "$SRC"/abi-*.c "$SRC/Kbuild" "$SRC/build.sh" "$SRC/verified-kernels" "$SRC/SOURCES" "$SRC/COPYING" "$SRC"/upstream/*.h "$D/"
cp -r "$SRC/kernel-6.12" "$SRC/kernel-7.3" "$D/"
patch -s -d "$D" -p1 < "$SRC/patches/0001-lordos-mac-module.patch"
sed "s/@VERSION@/$V/" "$SRC/dkms.conf" > "$D/dkms.conf"
cp "$SRC/$P.rules" "$T/usr/lib/udev/rules.d/79-$P.rules"
cp "$SRC/copyright" "$T/usr/share/doc/$P/copyright"
find "$T/usr" -type d -exec chmod 755 {} +
find "$T/usr" -type f -exec chmod 644 {} +
chmod 755 "$T" "$D/build.sh"
mac_dkms_scripts "$P" snd-hda-codec-cs8409-mac
cat > "$T/DEBIAN/control" <<C
Package: $P
Version: $V
Architecture: amd64
Maintainer: LordOS <lord.basex@gmail.com>
Section: kernel
Priority: optional
Depends: dkms, linux-headers-amd64, kmod
Description: sound for 2016-2019 Macs with a CS8409 chip (not tested on a real Mac yet)
 Speakers, headphones and microphone of the MacBook Pro of 2016 and 2017 and
 of the iMac of 2017 and 2019 (MacBookPro13,1 to 14,3, iMac18,1 to 19,2), from
 the snd_hda_macbookpro project, built by DKMS for each installed kernel.
 On any other computer it does nothing. Debian's own driver is not replaced.
 .
 Nobody at LordOS has tried it on one of these Macs yet.
C
dpkg-deb --root-owner-group --build "$T" "$OUTDIR/${P}_${V}_amd64.deb" >/dev/null
echo "$OUTDIR/${P}_${V}_amd64.deb"
