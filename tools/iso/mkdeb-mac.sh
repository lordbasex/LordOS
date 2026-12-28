#!/bin/sh
# mkdeb-mac.sh — builds lordos-mac_<version>_amd64.deb: installs every lordos-mac-* driver package (docs/MAC-DRIVERS.md).
# Each of them does nothing on a computer that isn't in its list. No files of its own.
#   tools/iso/mkdeb-mac.sh <output folder>     (from the repository root; needs dpkg-deb)
set -eu
OUTDIR=${1:?usage: mkdeb-mac.sh <output folder>}
. drivers/mac/mkdeb-common.sh
P=lordos-mac
V=$(mac_version)
DEPS=
for s in tools/iso/mkdeb-mac-*.sh; do n=$(basename "$s" .sh); DEPS="${DEPS:+$DEPS, }lordos-${n#mkdeb-} (= $V)"; done
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/DEBIAN" "$T/usr/share/doc/$P"
cat > "$T/usr/share/doc/$P/copyright" <<C
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/

Files: *
Copyright: 2026 iPERFEX and the LordOS contributors
License: MIT
$(sed -n '5,$p' LICENSE | sed 's/^$/./; s/^/ /')
C
find "$T/usr" -type d -exec chmod 755 {} +
chmod 755 "$T"; chmod 644 "$T/usr/share/doc/$P/copyright"
cat > "$T/DEBIAN/control" <<C
Package: $P
Version: $V
Architecture: amd64
Maintainer: LordOS <lord.basex@gmail.com>
Section: kernel
Priority: optional
Depends: $DEPS
Description: drivers for Intel Macs that Debian doesn't have (not tested on a real Mac yet)
 Installs the lordos-mac-* packages. Each one is only for the Macs in its own
 list and does nothing on any other computer.
C
dpkg-deb --root-owner-group --build "$T" "$OUTDIR/${P}_${V}_amd64.deb" >/dev/null
echo "$OUTDIR/${P}_${V}_amd64.deb"
