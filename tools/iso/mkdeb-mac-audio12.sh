#!/bin/sh
# mkdeb-mac-audio12.sh — builds lordos-mac-audio12_<version>_amd64.deb: sound for the 12-inch MacBooks (MacBook8,1, 9,1
# and 10,1, Cirrus Logic CS4208; speakers on the 8,1 only), docs/MAC-DRIVERS.md. Source only: DKMS builds the module on the person's machine, from
# what is in the package (nothing is downloaded, there or here). The module is one of its own: Debian's driver for that
# chip, which other Macs use, stays as it is. With it goes the desktop's part: outputs, first volume, high-pass and limiter.
#   tools/iso/mkdeb-mac-audio12.sh <output folder>     (from the repository root; needs dpkg-deb, sha256sum)
set -eu
OUTDIR=${1:?usage: mkdeb-mac-audio12.sh <output folder>}
. drivers/mac/mkdeb-common.sh
P=lordos-mac-audio12
V=$(mac_version)
SRC=drivers/mac/audio12
mac_sources "$SRC"
mac_sources drivers/mac/audio	# the kernel's private headers are shared with lordos-mac-audio
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
D=$T/usr/src/$P-$V
S=$T/usr/share
mkdir -p "$T/DEBIAN" "$D/upstream" "$T/usr/lib/udev/rules.d" "$S/doc/$P" "$S/$P" "$S/wireplumber/wireplumber.conf.d" \
    "$S/wireplumber/scripts/lordos" "$S/alsa-card-profile/mixer/profile-sets" "$S/alsa-card-profile/mixer/paths"
cp "$SRC"/cs4208-mac.[ch] "$SRC"/abi-*.c "$SRC/Kbuild" "$SRC/build.sh" "$SRC/SOURCES" "$SRC/COPYING" "$D/"
cp "$SRC"/upstream/*.patch "$D/upstream/"
cp -r drivers/mac/audio/kernel-6.12 drivers/mac/audio/kernel-7.3 drivers/mac/audio/verified-kernels "$D/"
sed "s/@VERSION@/$V/" "$SRC/dkms.conf" > "$D/dkms.conf"
cp "$SRC/70-$P.rules" "$T/usr/lib/udev/rules.d/"
cp "$SRC/desktop/$P.conf" "$S/wireplumber/wireplumber.conf.d/"
cp "$SRC/desktop/mac-audio12.lua" "$S/wireplumber/scripts/lordos/"
cp "$SRC/desktop/speakers.conf" "$S/$P/"
cp "$SRC/desktop/lordos-macbook12.conf" "$S/alsa-card-profile/mixer/profile-sets/"
cp "$SRC/desktop/lordos-macbook12-speaker.conf" "$S/alsa-card-profile/mixer/paths/"
cp "$SRC/copyright" "$S/doc/$P/copyright"
find "$T/usr" -type d -exec chmod 755 {} +
find "$T/usr" -type f -exec chmod 644 {} +
chmod 755 "$T" "$D/build.sh"
mac_dkms_scripts "$P" snd-hda-codec-cs4208-mac
cat > "$T/DEBIAN/control" <<C
Package: $P
Version: $V
Architecture: amd64
Maintainer: LordOS <lord.basex@gmail.com>
Section: kernel
Priority: optional
Depends: dkms, linux-headers-amd64, kmod, udev
Recommends: wireplumber (>= 0.5.8), pipewire (>= 1.4), libspa-0.2-modules (>= 1.4)
Description: sound for the 12-inch MacBooks (not tested on a real Mac yet)
 Speakers, headphones and internal microphone of MacBook8,1; headphones and
 internal microphone of MacBook9,1 and MacBook10,1, whose speakers stay off in
 this version (Cirrus Logic CS4208). DKMS builds it for each installed kernel.
 The MacBook8,1's speakers never get more than half of full scale, and start
 low. No other computer's sound changes. Debian's own driver is not replaced.
 .
 Nobody at LordOS has tried it on one of these Macs yet. For the MacBook8,1 it
 builds on Shih-Yuan Lee's kernel patch, which two owners report working. The
 other two have different amplifiers, and nobody has published how they behave.
 A headset's microphone doesn't work.
C
dpkg-deb --root-owner-group --build "$T" "$OUTDIR/${P}_${V}_amd64.deb" >/dev/null
echo "$OUTDIR/${P}_${V}_amd64.deb"
