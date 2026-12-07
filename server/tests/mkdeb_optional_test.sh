#!/bin/sh
# mkdeb_optional_test.sh — (0.8.9.6.3) the optional apps' packages (docs/PACKAGES.md "Optional LordOS apps"): lordos from
# tools/iso/mkdeb.sh, lordos-machines from tools/iso/mkdeb-machines.sh and lordos-databases from tools/iso/mkdeb-databases.sh,
# built from this tree into a scratch folder, then
#   - their file sets don't overlap; lordos has none of Machines' or Databases' programs or data, and keeps what LordOS as a
#     Machines guest needs (lordos-guest and its units); the new packages carry no JavaScript and no code manifest, and
#     lord-server --check-code accepts lordos's tree with both packages unpacked into it (they add no code to check);
#   - the control fields: each Depends on the exact lordos and Replaces/Breaks the older ones; lordos Recommends both
#     (an upgrade from a lordos that still had them installs them) and Breaks the older ones;
#   - dpkg itself (unprivileged, in a scratch --root, maintainer scripts left out): upgrading from a lordos that still had
#     Machines and Databases works in one run and in order, and leaves every moved file with one owner; removing either
#     leaves lordos whole; either alone is refused;
#   - lordos-machines' maintainer scripts, run on a fake root with stub commands (never on this system): removal is refused
#     while a lord-vm runs (not on an upgrade); its postrm deletes root's download cache and the udev rule only while it
#     says what LordOS writes, and never touches a home folder's Machines.
# Run from server/ (tests/run_suites.sh does). Exit 77 without dpkg-deb, the built tree or lord-server; 1 on a failure.
cd "$(dirname "$0")/../.." || exit 1
command -v dpkg-deb >/dev/null 2>&1 && command -v dpkg >/dev/null 2>&1 || { echo "needs dpkg-deb and dpkg"; exit 77; }
for b in lord-server lord-vm lord-vmdisplay lord-vmunpack lord-pgpv machines lord-sql lordos-guest-tools.iso; do
    [ -e "server/build/$b" ] || { echo "needs server/build/$b"; exit 77; }
done
[ -f themes/default/theme.bundle.js ] && [ -f code-manifest.json ] || { echo "needs npm run build"; exit 77; }
T=$(mktemp -d "${TMPDIR:-/tmp}/mkdebopt.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
R=0
ok() { echo "ok   $1"; }
bad() { echo "FAIL $1"; R=1; }
check() { what=$1; shift; if "$@"; then ok "$what"; else bad "$what"; fi; }
LV=$(sed -n 's/.*"version": *"\([^"]*\)".*/\1/p' package.json | head -1)
A=$(dpkg --print-architecture)

allow=$(sed -n '/^for h in lord-media/,/; do$/p' tools/iso/mkdeb.sh | grep -o 'lord[a-z0-9-]*:' | tr -d : |
        while read -r b; do [ -x "server/build/$b" ] || printf '%s ' "$b"; done)
ALLOW_MISSING="$allow lordos-guest-win.exe" sh tools/iso/mkdeb.sh "$T/lordos.deb" > "$T/mkdeb.log" 2>&1 || { tail -20 "$T/mkdeb.log"; bad "mkdeb.sh builds lordos"; exit 1; }
MA=$(ALLOW_MISSING=lordos-guest-win.exe sh tools/iso/mkdeb-machines.sh "$T" 2> "$T/mkdeb-machines.log") || { cat "$T/mkdeb-machines.log"; bad "mkdeb-machines.sh builds lordos-machines"; exit 1; }
DB=$(sh tools/iso/mkdeb-databases.sh "$T" 2> "$T/mkdeb-databases.log") || { cat "$T/mkdeb-databases.log"; bad "mkdeb-databases.sh builds lordos-databases"; exit 1; }
ok "three packages built ($(basename "$MA"), $(basename "$DB"))"
check "lordos-machines is named for this version and architecture" test "$(basename "$MA")" = "lordos-machines_${LV}_$A.deb"
check "lordos-databases too" test "$(basename "$DB")" = "lordos-databases_${LV}_$A.deb"

files() { dpkg-deb -c "$1" | awk '{print $6}' | sed 's|^\./|/|; s|/$||' | grep -v '^$' | LC_ALL=C sort; }
files "$T/lordos.deb" > "$T/core.list"
files "$MA" > "$T/ma.list"
files "$DB" > "$T/db.list"
leaves() { grep -v -x -e /usr -e /usr/bin -e /usr/lib -e /usr/lib/lordos -e /usr/lib/lordos/bin -e /usr/lib/lordos/lib -e /usr/lib/lordos/assets \
    -e /usr/lib/lordos/guest -e /usr/lib/lordos/firmware -e /usr/share -e /usr/share/doc -e /usr/lib/systemd -e /usr/lib/tmpfiles.d \
    -e /usr/share/bash-completion -e /usr/share/bash-completion/completions -e /usr/lib/systemd/logind.conf.d "$1"; }
leaves "$T/core.list" > "$T/core.leaves"; leaves "$T/ma.list" > "$T/ma.leaves"; leaves "$T/db.list" > "$T/db.leaves"
check "no file is in lordos and lordos-machines" test -z "$(LC_ALL=C comm -12 "$T/core.leaves" "$T/ma.leaves")"
check "no file is in lordos and lordos-databases" test -z "$(LC_ALL=C comm -12 "$T/core.leaves" "$T/db.leaves")"
check "no file is in both optional packages" test -z "$(LC_ALL=C comm -12 "$T/ma.leaves" "$T/db.leaves")"
for p in /usr/lib/lordos/bin/lord-vm /usr/lib/lordos/bin/lord-vmdisplay /usr/lib/lordos/bin/lord-vmunpack /usr/lib/lordos/bin/lord-pgpv \
         /usr/lib/lordos/bin/machines /usr/bin/machines /usr/bin/lordvm /usr/share/bash-completion/completions/machines \
         /usr/lib/lordos/lib/lord-vm-usb.so /usr/lib/lordos/guest/lordos-guest-tools-$A.iso /usr/lib/lordos/assets/machines/systems.json \
         /usr/lib/lordos/assets/machines/keys/whonix-derivative.asc /usr/lib/systemd/logind.conf.d/lordos-machines.conf /usr/lib/tmpfiles.d/lordos-thp.conf; do
    check "lordos-machines has $p" grep -qx "$p" "$T/ma.list"
    check "lordos has no $p" eval "! grep -qx '$p' '$T/core.list'"
done
if [ "$A" = amd64 ]; then check "lordos-machines has the GVT-g ROM" grep -qx /usr/lib/lordos/firmware/lordos-gvt-gop.rom "$T/ma.list"; fi
check "lordos has no assets/machines" eval "! grep -q '^/usr/lib/lordos/assets/machines' '$T/core.list'"
check "lordos-databases has lord-sql" grep -qx /usr/lib/lordos/bin/lord-sql "$T/db.list"
check "lordos has no lord-sql" eval "! grep -qx /usr/lib/lordos/bin/lord-sql '$T/core.list'"
check "lordos-databases holds only lord-sql and its docs" test -z "$(grep -v -e '^/usr/lib/lordos/bin/lord-sql$' -e '^/usr/share/doc/lordos-databases' "$T/db.leaves")"
check "lordos keeps lordos-guest (LordOS as a Machines guest)" grep -q "^/usr/lib/lordos/guest/lordos-guest-$A\$" "$T/core.list"
check "lordos keeps the guest agent's user unit" grep -qx /usr/lib/systemd/user/lordos-guest.service "$T/core.list"
check "lordos keeps lord-server, which holds Machines' C side" grep -qx /usr/lib/lordos/bin/lord-server "$T/core.list"
check "lordos keeps the Machines texts the command reads" grep -qx /usr/lib/lordos/assets/locales/en/machinescli.json "$T/core.list"
check "no JavaScript and no code manifest in the optional packages" test -z "$(grep -e '\.js$' -e 'code-manifest' "$T/ma.leaves" "$T/db.leaves")"

# lord-server's code check over lordos's tree with both optional packages in it: they add no code to check, and the tree
# still verifies against its own code-manifest.json (docs/SIGNING.md)
mkdir -p "$T/tree"
for d in "$T/lordos.deb" "$MA" "$DB"; do dpkg-deb -x "$d" "$T/tree"; done
check "lord-server --check-code accepts lordos with lordos-machines and lordos-databases unpacked" \
    eval "server/build/lord-server --check-code '$T/tree/usr/lib/lordos' > '$T/check.log' 2>&1"
check "and has no package manifest to read there" test ! -e "$T/tree/usr/lib/lordos/code-manifest.d"

f() { dpkg-deb -f "$1" "$2"; }
for P in "$MA" "$DB"; do
    n=$(f "$P" Package)
    check "$n: Architecture $A" test "$(f "$P" Architecture)" = "$A"
    check "$n: Depends lordos (= $LV) first" eval "f '$P' Depends | grep -q '^lordos (= $LV), '"
    check "$n: Replaces: lordos (<< $LV)" test "$(f "$P" Replaces)" = "lordos (<< $LV)"
    check "$n: Breaks: lordos (<< $LV)" test "$(f "$P" Breaks)" = "lordos (<< $LV)"
    check "lordos Recommends $n" eval "f '$T/lordos.deb' Recommends | tr -d ' ' | tr ',' '\n' | grep -qx '$n'"
    check "lordos Breaks $n (<< $LV)" eval "f '$T/lordos.deb' Breaks | grep -q '$n (<< $LV)'"
done
check "lordos-databases Depends on OpenSSL (lord-sql links it)" eval "f '$DB' Depends | grep -q 'libssl3t64 | libssl3'"
check "lordos-machines Depends on libsystemd0 (lord-vm and lord-vmdisplay link it)" eval "f '$MA' Depends | grep -q libsystemd0"
# what a machine runs on comes with the package (GitHub #308): the native engine's names are vm-enable's own list
case "$A" in amd64) ENG="qemu-system-x86 ovmf qemu-system-modules-opengl qemu-utils passt virtiofsd swtpm virgl-server" ;; *) ENG="qemu-system-arm qemu-efi-aarch64 qemu-system-modules-opengl qemu-utils passt virtiofsd swtpm" ;; esac
for e in $ENG; do
    check "lordos-machines Depends on $e" eval "f '$MA' Depends | tr -d ' ' | tr ',' '\n' | grep -qx '$e'"
    check "$e is a name of vm-enable's list" grep -q "\"$e\"" server/src/vm/vm_admin.c
done
check "the other architecture's emulator stays optional" eval "! f '$MA' Depends | grep -q '$( [ "$A" = amd64 ] && echo qemu-system-arm || echo qemu-system-x86 )'"
check "lordos is still Protected, the optional packages are not" eval "test '$(f "$T/lordos.deb" Protected)' = yes && test '$(f "$MA" Protected)$(f "$DB" Protected)' != yesyes && ! dpkg-deb -I '$MA' control | grep -q '^Protected:' && ! dpkg-deb -I '$DB' control | grep -q '^Protected:'"

# ---- dpkg, unprivileged in a scratch root, without the maintainer scripts (lordos's start services; lordos-machines' would
# act on this system's /var/lib/lordos) ----
strip_scripts() {   # .deb, output .deb[, new version]
    rm -rf "$T/x"; dpkg-deb -R "$1" "$T/x" || exit 1
    rm -f "$T/x/DEBIAN/preinst" "$T/x/DEBIAN/postinst" "$T/x/DEBIAN/prerm" "$T/x/DEBIAN/postrm"
    dpkg-deb --root-owner-group -Zgzip -z1 -b "$T/x" "$2" >/dev/null || exit 1
}
strip_scripts "$T/lordos.deb" "$T/new.deb"
strip_scripts "$MA" "$T/ma.deb"
strip_scripts "$DB" "$T/db.deb"
# an older lordos that still had Machines and Databases (0.8.9.6.2 and before): lordos's files plus theirs, version 0.0.1
rm -rf "$T/x"; dpkg-deb -R "$T/new.deb" "$T/x"
dpkg-deb -x "$MA" "$T/x"; dpkg-deb -x "$DB" "$T/x"
rm -rf "$T/x/usr/share/doc/lordos-machines" "$T/x/usr/share/doc/lordos-databases"
sed -i "s/^Version: .*/Version: 0.0.1/; /^Breaks:/d; /^Recommends:/d" "$T/x/DEBIAN/control"
dpkg-deb --root-owner-group -Zgzip -z1 -b "$T/x" "$T/old.deb" >/dev/null || exit 1
rm -rf "$T/x"

root() { rm -rf "$T/root"; mkdir -p "$T/root/var/lib/dpkg/updates" "$T/root/var/lib/dpkg/info"; : > "$T/root/var/lib/dpkg/status"; }
dp() { dpkg --root="$T/root" --admindir="$T/root/var/lib/dpkg" --force-not-root --force-bad-path --force-depends --log=/dev/null "$@" >> "$T/dpkg.log" 2>&1; }
owner() { dpkg --root="$T/root" --admindir="$T/root/var/lib/dpkg" --force-not-root -S "$1" 2>/dev/null | sed 's/:.*//'; }
owners() {   # every file of each optional package has exactly that package as its owner
    for p in $(grep -v '^/usr/share/doc/' "$T/ma.leaves"); do [ "$(owner "$p")" = lordos-machines ] || { echo "  $p: owned by '$(owner "$p")'"; return 1; }; done
    for p in $(grep -v '^/usr/share/doc/' "$T/db.leaves"); do [ "$(owner "$p")" = lordos-databases ] || { echo "  $p: owned by '$(owner "$p")'"; return 1; }; done
}

root
dp -i "$T/old.deb"
check "dpkg: the older lordos (Machines and Databases inside) installs" dp -s lordos
check "dpkg: lordos, lordos-machines and lordos-databases in one run over it" dp -i "$T/new.deb" "$T/ma.deb" "$T/db.deb"
check "dpkg: every moved file has its new package alone as owner" owners
check "dpkg: lord-vm and lord-sql are there after the upgrade" eval "test -x '$T/root/usr/lib/lordos/bin/lord-vm' && test -x '$T/root/usr/lib/lordos/bin/lord-sql'"

root
dp -i "$T/old.deb"
check "dpkg: lordos-machines alone over the older lordos is refused (Breaks)" eval "! dp -i '$T/ma.deb'"
check "dpkg: lordos first" dp -i "$T/new.deb"
check "dpkg: then lordos-machines and lordos-databases" dp -i "$T/ma.deb" "$T/db.deb"
check "dpkg: one owner per file in that order too" owners

root
dp -i "$T/new.deb"
check "dpkg: a new system: lordos alone, no Machines programs" eval "test ! -e '$T/root/usr/lib/lordos/bin/lord-vm' && test ! -e '$T/root/usr/lib/lordos/bin/lord-sql'"
check "dpkg: installed later (the Store)" dp -i "$T/ma.deb" "$T/db.deb"
check "dpkg: lordos-machines removed" dp -r lordos-machines
check "dpkg: lordos-databases removed" dp -r lordos-databases
check "dpkg: lordos stays whole (lord-server, the desktop, lordos-guest)" eval "test -x '$T/root/usr/lib/lordos/bin/lord-server' && test -f '$T/root/usr/lib/lordos/themes/default/theme.bundle.js' && test -e '$T/root/usr/lib/lordos/guest/lordos-guest'"
check "dpkg: and their files are gone" eval "test ! -e '$T/root/usr/lib/lordos/bin/lord-vm' && test ! -e '$T/root/usr/lib/lordos/assets/machines' && test ! -e '$T/root/usr/bin/machines'"

root
check "dpkg: lordos-machines alone is refused (Depends)" eval "! dpkg --root='$T/root' --admindir='$T/root/var/lib/dpkg' --force-not-root --force-bad-path --log=/dev/null -i '$T/ma.deb' >> '$T/dpkg.log' 2>&1"
check "dpkg: lordos-databases alone is refused (Depends)" eval "! dpkg --root='$T/root' --admindir='$T/root/var/lib/dpkg' --force-not-root --force-bad-path --log=/dev/null -i '$T/db.deb' >> '$T/dpkg.log' 2>&1"

# ---- lordos-machines' maintainer scripts on a fake root, with stub commands: nothing here touches this system ----
mkdir -p "$T/s" "$T/stub" "$T/fake/var/lib/lordos/machines/images" "$T/fake/var/lib/lordos/machines/lists" "$T/fake/etc/udev/rules.d" "$T/fake/home/p/Machines/w.lordvm"
dpkg-deb -e "$MA" "$T/s"
for c in systemctl udevadm systemd-tmpfiles; do printf '#!/bin/sh\necho "%s $*" >> "%s/stub.log"\n' "$c" "$T" > "$T/stub/$c"; chmod 755 "$T/stub/$c"; done
F=$T/fake
for s in prerm postrm postinst; do
    sed -e "s|/var/lib/lordos|$F/var/lib/lordos|g" -e "s|/etc/udev|$F/etc/udev|g" -e "s|/run/systemd/system|$F/run/systemd/system|g" \
        -e "s|/usr/lib/tmpfiles.d|$F/usr/lib/tmpfiles.d|g" "$T/s/$s" > "$T/s/$s.fake"
    check "lordos-machines $s acts only on its fixed paths (no home, no ~)" eval "! grep -q -e '/home' -e 'HOME' -e '~' '$T/s/$s'"
done
check "postrm names ~/Machines nowhere" eval "! grep -q 'Machines/' '$T/s/postrm'"
echo bytes > "$F/var/lib/lordos/machines/images/0123.iso"; echo disk > "$F/home/p/Machines/w.lordvm/disk.qcow2"
printf '%s\n%s\n' "# LordOS Machines (vm-kvm): /dev/kvm is the kvm group's, and keeps the access list Machines gives it." \
    'SUBSYSTEM=="misc", KERNEL=="kvm", TAG-="uaccess"' > "$F/etc/udev/rules.d/71-lordos-kvm.rules"
check "postrm remove: runs" env PATH="$T/stub:$PATH" sh "$T/s/postrm.fake" remove
check "postrm remove: root's download cache is gone" test ! -e "$F/var/lib/lordos/machines"
check "postrm remove: the kvm rule LordOS wrote is gone" test ! -e "$F/etc/udev/rules.d/71-lordos-kvm.rules"
check "postrm remove: the person's machine is untouched" test -f "$F/home/p/Machines/w.lordvm/disk.qcow2"
echo '# the administrator'"'"'s own rule' > "$F/etc/udev/rules.d/71-lordos-kvm.rules"
mkdir -p "$F/var/lib/lordos/machines/images"
check "postrm upgrade: nothing removed" env PATH="$T/stub:$PATH" sh "$T/s/postrm.fake" upgrade "$LV"
check "postrm upgrade: the cache stays" test -d "$F/var/lib/lordos/machines/images"
env PATH="$T/stub:$PATH" sh "$T/s/postrm.fake" purge
check "postrm purge: a rule someone else wrote stays" test -f "$F/etc/udev/rules.d/71-lordos-kvm.rules"
printf '#!/bin/sh\nexit 0\n' > "$T/stub/pgrep"; chmod 755 "$T/stub/pgrep"
check "prerm remove: refused while a lord-vm runs" eval "! env PATH='$T/stub:$PATH' sh '$T/s/prerm.fake' remove 2>/dev/null"
check "prerm upgrade: goes on while a lord-vm runs" env PATH="$T/stub:$PATH" sh "$T/s/prerm.fake" upgrade "$LV"
printf '#!/bin/sh\nexit 1\n' > "$T/stub/pgrep"
check "prerm remove: goes on with no machine running" env PATH="$T/stub:$PATH" sh "$T/s/prerm.fake" remove
check "postinst configure: runs (no systemd here: nothing reloaded)" env PATH="$T/stub:$PATH" sh "$T/s/postinst.fake" configure
check "the stubs were never asked for anything outside the fake root" eval "! grep -q -e '/var/lib/lordos ' -e ' /etc/' '$T/stub.log' 2>/dev/null"

[ $R = 0 ] || tail -30 "$T/dpkg.log"
exit $R
