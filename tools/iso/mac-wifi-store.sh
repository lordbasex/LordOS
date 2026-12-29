#!/bin/sh
# mac-wifi-store.sh — puts Broadcom's Wi-Fi driver for some Macs into the live system being built, stored and NOT installed
# (docs/PACKAGES.md, "Broadcom Wi-Fi on Macs"). Those Macs have no Wi-Fi until it is installed, so it has to be on the medium.
#
#   tools/iso/mac-wifi-store.sh <root folder>     # as root, after the packages and lordos are in it, before APT's lists go
#
# In <root>/usr/lib/lordos/mac-wifi (macs.json, the list of those Macs, comes with the lordos package):
#   store/*.deb           Debian's packages, unmodified: broadcom-sta-dkms (non-free), dkms, the compiler, the headers of the
#                         image's own kernel, linux-headers-amd64 (the headers of the kernels to come), and whatever they
#                         need that the image doesn't already have. APT chooses and checks them (Debian's signatures).
#   store/Packages        their control fields, size and SHA-256: the package engine (server/src/pkg/pkg.c) checks each file
#                         against it. Both are inside filesystem.squashfs, so the image's own checksum and signature cover them.
#   LICENSE.broadcom-sta  the package's copyright file, with Broadcom's agreement: it must go with every copy (section 2.3)
# The root action mac-wifi-driver installs them only on a Mac of the list, after its person says yes. install-run keeps the
# store on such a Mac and deletes it from any other computer; build-ova.sh deletes it too. amd64 only.
set -eu
CH=${1:?usage: mac-wifi-store.sh <root folder>}
D=$CH/usr/lib/lordos/mac-wifi
S=$D/store
[ -s "$D/macs.json" ] || { echo "mac-wifi-store.sh: no macs.json in $D (is lordos installed there?)" >&2; exit 1; }
KVER=$(ls "$CH/boot" | sed -n 's/^vmlinuz-//p' | sort -V | tail -1)
rm -rf "$S"
install -d -m 755 "$S" "$S/partial"
chroot "$CH" env DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8 PATH=/usr/sbin:/usr/bin:/sbin:/bin \
    apt-get install -y -q --no-install-recommends --download-only -o Dir::Cache::archives=/usr/lib/lordos/mac-wifi/store -o APT::Sandbox::User=root \
    broadcom-sta-dkms linux-headers-amd64 "linux-headers-$KVER"
rm -rf "$S/partial" "$S/lock"
for need in broadcom-sta-dkms dkms "linux-headers-$KVER" linux-headers-amd64; do
    ls "$S/$need"_*.deb > /dev/null 2>&1 || { echo "mac-wifi-store.sh: $need isn't among the downloaded packages" >&2; exit 1; }
done
: > "$S/Packages"
for f in "$S"/*.deb; do
    n=$(basename "$f")
    { dpkg-deb -f "$f"
      echo "Filename: $n"
      echo "Size: $(stat -c %s "$f")"
      echo "SHA256: $(sha256sum "$f" | cut -d' ' -f1)"
      echo; } >> "$S/Packages"
done
dpkg-deb --fsys-tarfile "$(ls "$S"/broadcom-sta-dkms_*.deb)" | tar -xO ./usr/share/doc/broadcom-sta-dkms/copyright > "$D/LICENSE.broadcom-sta"
grep -q 'SOFTWARE LICENSE AGREEMENT' "$D/LICENSE.broadcom-sta" || { echo "mac-wifi-store.sh: Broadcom's agreement isn't in the package's copyright file" >&2; exit 1; }
chmod 644 "$S"/* "$D/LICENSE.broadcom-sta"
chown -R 0:0 "$S" "$D/LICENSE.broadcom-sta"
echo "Broadcom's Wi-Fi driver for Macs, stored: $(ls "$S"/*.deb | wc -l) packages, $(du -ch "$S"/*.deb | tail -1 | cut -f1), for Linux $KVER"
