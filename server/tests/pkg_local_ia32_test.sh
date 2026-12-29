#!/bin/sh
# pkg_local_ia32_test.sh — a .deb file opened by the person (pkg-install-file, src/pkg/pkg.c) that conflicts with
# grub-efi-ia32: refused before dpkg on a computer with a 32-bit EFI, given to dpkg on any other. The engine's real action
# (build/pkg-test local) runs as root of a private user and mount namespace, over an empty /var/lib, /var/cache and /etc/apt,
# a made-up firmware size and a dpkg that only writes down how it was called: nothing of this machine is read or changed.
# Needs dpkg-deb and unshare with user namespaces (tests/run_suites.sh skips it without them). Run from server/.
set -u
BIN=$(pwd)/build/pkg-test
[ -x "$BIN" ] || { echo "FAIL: build/pkg-test is missing"; exit 1; }
T=$(mktemp -d "${TMPDIR:-/tmp}/lord-pkglocal.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
fails=0
fail() { echo "FAIL $*"; fails=$((fails + 1)); }
mk() {                                  # NAME FIELDS
	mkdir -p "$T/src/$1/DEBIAN" "$T/home"
	printf 'Package: %s\nVersion: 1\nArchitecture: all\nMaintainer: t <t@t>\nDescription: t\n%b' "$1" "$2" > "$T/src/$1/DEBIAN/control"
	dpkg-deb -Zgzip --root-owner-group -b "$T/src/$1" "$T/home/$1.deb" > /dev/null || fail "dpkg-deb $1"
}
mk other-grub 'Conflicts: grub-efi-ia32\nReplaces: grub-efi-ia32\n'
mk grub-pc ''                           # only the installed package says they conflict
mk plain ''
cat > "$T/status" <<'S'
Package: grub-efi-ia32
Status: install ok installed
Version: 2.12-9
Architecture: amd64
Conflicts: elilo, grub-efi-amd64, grub-pc
Replaces: grub, grub-efi-amd64, grub-pc
Description: g

S
printf '#!/bin/sh\necho "$*" >> "%s/dpkg.log"\n' "$T" > "$T/dpkg"
chmod 755 "$T/dpkg"
cat > "$T/in" <<'I'
set -eu
mount -t tmpfs none /var/lib; mount -t tmpfs none /var/cache; mount -t tmpfs none /etc/apt; mount -t tmpfs none /sys/firmware
mkdir -p /var/lib/dpkg/info /var/lib/dpkg/updates /sys/firmware/efi
cp "$T/status" /var/lib/dpkg/status
echo "$1" > /sys/firmware/efi/fw_platform_size
mount --bind "$T/dpkg" /usr/bin/dpkg
LORD_PKG_NS=1 exec "$BIN" local "$T/home" "$T/home/$2.deb"
I
export T BIN
run() {                                 # SIZE FILE: the action's lines in out, dpkg's calls in dpkg.log
	rm -f "$T/dpkg.log"
	: > "$T/dpkg.log"
	unshare -rm sh "$T/in" "$1" "$2" > "$T/out" 2>&1 || fail "$1 $2 didn't run: $(cat "$T/out")"
}
refused() { grep -q '^ERR pkg.conflictInstalled .*other=grub-efi-ia32' "$T/out" && ! grep -q -- '--install' "$T/dpkg.log"; }
taken() { grep -q '^OK pkg.done' "$T/out" && grep -q -- '--install' "$T/dpkg.log"; }
for f in other-grub grub-pc; do
	run 32 "$f"; case $(uname -m) in x86_64) refused ;; *) taken ;; esac || fail "32-bit EFI, $f: $(cat "$T/out" "$T/dpkg.log")"
	run 64 "$f"; taken || fail "64-bit EFI, $f: $(cat "$T/out" "$T/dpkg.log")"
done
run 32 plain; taken || fail "32-bit EFI, a file that doesn't conflict: $(cat "$T/out" "$T/dpkg.log")"
[ $fails -eq 0 ] && echo "pkg-local-ia32-test: ok"
exit $((fails > 0))
