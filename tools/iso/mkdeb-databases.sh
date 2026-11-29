#!/bin/sh
# mkdeb-databases.sh — builds lordos-databases_<version>_<arch>.deb: lord-sql, the Databases app's sandboxed MySQL and
# MariaDB client, apart from lordos (0.8.9.6.3, approved by the maintainer on 2026-11-29: Machines and Databases are
# optional LordOS apps; docs/PACKAGES.md "Optional LordOS apps", docs/RELEASING.md "Optional LordOS apps").
#
#   tools/iso/mkdeb-databases.sh <output folder>    (from the repository root, after make -C server; needs dpkg-deb)
#   DEB_ARCH=arm64 …                                 another architecture's server/build (tools/rpi/build-img.sh)
#
# Prints only the path of the package on standard output. Contents, the file tools/iso/mkdeb.sh installed for Databases
# until 0.8.9.6.2, nothing else:
#   /usr/lib/lordos/bin/lord-sql      one connection per process, in its sandbox (docs/DATABASES.md; it links OpenSSL)
#   /usr/share/doc/lordos-databases/  copyright, changelog
#
# The Databases app (apps/databases) is in every desktop's bundle, verified with lordos's code-manifest.json: this
# package carries no JavaScript, so it has no code manifest of its own. lord-server starts only the lord-sql next to it
# (sql/sqlc.c, the same checks as before). Without it the app offers this package from the Store (sdk/optionalapps.js).
# Coupling: Depends lordos (= <version>) (lord-sql and lord-server speak a protocol of the same tree), Replaces and
# Breaks lordos (<< <version>); lordos Recommends it (a system that had Databases keeps it) and Breaks older ones.
# Removing it keeps the person's favorites (~/.config/lordos/databases) and their passwords in the keyring.
set -eu
OUTDIR=${1:?usage: mkdeb-databases.sh <output folder>}
[ -f package.json ] && [ -d server ] || { echo "mkdeb-databases.sh: run from the repository root" >&2; exit 1; }
[ -d "$OUTDIR" ] || { echo "no such folder: $OUTDIR" >&2; exit 1; }
command -v dpkg-deb >/dev/null || { echo "missing dpkg-deb" >&2; exit 1; }
VERSION=$(sed -n 's/.*"version": *"\([^"]*\)".*/\1/p' package.json | head -1)
ARCH=${DEB_ARCH:-$(dpkg --print-architecture)}
[ -x server/build/lord-sql ] || { echo "missing server/build/lord-sql (make -C server, with libssl-dev)" >&2; exit 1; }
STRIP=strip
if [ "$ARCH" = arm64 ] && [ "$(dpkg --print-architecture)" != arm64 ]; then
    STRIP=aarch64-linux-gnu-strip
    command -v "$STRIP" > /dev/null || { echo "missing $STRIP (binutils-aarch64-linux-gnu)" >&2; exit 1; }
fi

EPOCH=${SOURCE_DATE_EPOCH:-$(git log -1 --format=%ct 2>/dev/null || date +%s)}
RFC=$(LC_ALL=C date -u -R -d "@$EPOCH" 2>/dev/null || LC_ALL=C date -u -j -r "$EPOCH" '+%a, %d %b %Y %H:%M:%S +0000')
STAMP=$(TZ=UTC date -u -d "@$EPOCH" +%Y%m%d%H%M.%S 2>/dev/null || TZ=UTC date -u -j -r "$EPOCH" +%Y%m%d%H%M.%S)

PKG=$(mktemp -d)
trap 'rm -rf "$PKG"' EXIT
L="$PKG/usr/lib/lordos"
D="$PKG/usr/share/doc/lordos-databases"
install -d "$L/bin" "$D" "$PKG/DEBIAN"
install -m 755 server/build/lord-sql "$L/bin/lord-sql"
"$STRIP" --strip-unneeded "$L/bin/lord-sql" 2>/dev/null || true

cat > "$D/copyright" <<'C'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: LordOS
Source: https://github.com/lordbasex/LordOS

Files: *
Copyright: 2026 iPERFEX and the LordOS contributors
License: Expat
 Permission is hereby granted, free of charge, to any person obtaining a copy
 of this software and associated documentation files (the "Software"), to deal
 in the Software without restriction, including without limitation the rights
 to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 copies of the Software, and to permit persons to whom the Software is
 furnished to do so, subject to the following conditions:
 .
 The above copyright notice and this permission notice shall be included in all
 copies or substantial portions of the Software.
 .
 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 SOFTWARE.
C
printf 'lordos-databases (%s) trixie; urgency=medium\n\n  * Databases for LordOS %s, built by tools/iso/mkdeb-databases.sh.\n\n -- LordOS <lord.basex@gmail.com>  %s\n' \
    "$VERSION" "$VERSION" "$RFC" | gzip -9n > "$D/changelog.gz"
find "$PKG/usr" -type d -exec chmod 755 {} +
find "$PKG/usr/share" -type f -exec chmod 644 {} +
(cd "$PKG" && find usr -type f | LC_ALL=C sort | xargs md5sum) > "$PKG/DEBIAN/md5sums"
SIZE=$(du -sk "$PKG/usr" | awk '{print $1}')
cat > "$PKG/DEBIAN/control" <<C
Package: lordos-databases
Version: $VERSION
Architecture: $ARCH
Maintainer: LordOS <lord.basex@gmail.com>
Installed-Size: $SIZE
Depends: lordos (= $VERSION), libc6 (>= 2.38), libssl3t64 | libssl3
Replaces: lordos (<< $VERSION)
Breaks: lordos (<< $VERSION)
Section: database
Priority: optional
Homepage: https://github.com/lordbasex/LordOS
Description: Databases for LordOS: a MySQL and MariaDB client
 lord-sql, the program behind LordOS's Databases app: each connection to a
 MySQL or MariaDB server runs in its own sandboxed process, with TLS and the
 server's authentication handled there. The app is part of the LordOS desktop;
 without this package it offers it from the Store. Removing it keeps the
 favorites and their passwords.
C
chmod 644 "$PKG/DEBIAN/control" "$PKG/DEBIAN/md5sums"
chmod 755 "$PKG" "$PKG/DEBIAN"
find "$PKG" -exec env TZ=UTC touch -h -t "$STAMP" {} +
OUT="$OUTDIR/lordos-databases_${VERSION}_$ARCH.deb"
SOURCE_DATE_EPOCH=$EPOCH dpkg-deb --root-owner-group -Zxz --build "$PKG" "$OUT" >/dev/null
echo "$OUT"
