#!/bin/sh
# mkdeb_themes_test.sh — the two packages of 0.8.9.6.3's split (docs/SIGNING.md "Package manifests"): lordos from
# tools/iso/mkdeb.sh and lordos-themes from tools/iso/mkdeb-themes.sh, built from this tree, then
#   - their file sets don't overlap, lordos-themes holds only Classic, Workspaces, Luna and its own manifest, lordos
#     keeps Flow and the login screen and no code-manifest.d;
#   - the control fields: lordos-themes Depends on the exact lordos and Replaces/Breaks the older ones, lordos
#     Recommends lordos-themes and Breaks the older ones;
#   - dpkg itself (unprivileged, in a scratch --root, maintainer scripts left out): upgrading from a lordos that still had
#     the themes works in both unpack orders and leaves every file with one owner; removing lordos-themes leaves Flow;
#     lordos-themes alone is refused.
# Run from server/ (tests/run_suites.sh does). Exit 77 without dpkg-deb, the built tree or lord-server; 1 on a failure.
cd "$(dirname "$0")/../.." || exit 1
command -v dpkg-deb >/dev/null 2>&1 && command -v dpkg >/dev/null 2>&1 || { echo "needs dpkg-deb and dpkg"; exit 77; }
[ -x server/build/lord-server ] || { echo "needs server/build/lord-server"; exit 77; }
[ -f themes/default/theme.bundle.js ] && [ -f code-manifest.d/lordos-themes.json ] || { echo "needs npm run build"; exit 77; }
T=$(mktemp -d "${TMPDIR:-/tmp}/mkdebthemes.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
R=0
ok() { echo "ok   $1"; }
bad() { echo "FAIL $1"; R=1; }
check() { what=$1; shift; if "$@"; then ok "$what"; else bad "$what"; fi; }
LV=$(sed -n 's/.*"version": *"\([^"]*\)".*/\1/p' package.json | head -1)
IDS=$(grep -v '^#' tools/iso/lordos-themes.ids)
IDS=$(for id in $IDS; do [ -f "themes/$id/theme.json" ] && echo "$id"; done)   # as mkdeb-themes.sh: the themes this tree has

# the helpers this machine didn't build are left out of lordos on purpose: this test is about the themes
allow=$(sed -n '/^for h in lord-media/,/; do$/p' tools/iso/mkdeb.sh | grep -o 'lord[a-z0-9-]*:' | tr -d : |
        while read -r b; do [ -x "server/build/$b" ] || printf '%s ' "$b"; done)
ALLOW_MISSING="$allow" sh tools/iso/mkdeb.sh "$T/lordos.deb" > "$T/mkdeb.log" 2>&1 || { tail -20 "$T/mkdeb.log"; bad "mkdeb.sh builds lordos"; exit 1; }
TH=$(sh tools/iso/mkdeb-themes.sh "$T" 2> "$T/mkdeb-themes.log") || { cat "$T/mkdeb-themes.log"; bad "mkdeb-themes.sh builds lordos-themes"; exit 1; }
ok "both packages built ($(basename "$TH"))"

files() { dpkg-deb -c "$1" | awk '{print $6}' | sed 's|^\./|/|' | grep -v '/$' | LC_ALL=C sort; }
files "$T/lordos.deb" > "$T/core.list"
files "$TH" > "$T/themes.list"
check "no file is in both packages" test -z "$(LC_ALL=C comm -12 "$T/core.list" "$T/themes.list")"
outside=$(while read -r p; do
    case "$p" in
        /usr/share/doc/lordos-themes/*|/usr/lib/lordos/code-manifest.d/lordos-themes.json|/usr/lib/lordos/code-manifest.d/lordos-themes.sig) continue ;;
    esac
    mine=0
    for id in $IDS; do case "$p" in "/usr/lib/lordos/themes/$id/"*) mine=1 ;; esac; done
    [ $mine = 1 ] || echo "$p"
done < "$T/themes.list")
check "lordos-themes holds only its themes, its manifest and its docs" test -z "$outside"
for id in $IDS; do
    check "lordos-themes has $id" grep -qx "/usr/lib/lordos/themes/$id/theme.bundle.js" "$T/themes.list"
    check "lordos has no $id" eval "! grep -q '^/usr/lib/lordos/themes/$id/' '$T/core.list'"
done
for id in default greeter; do check "lordos keeps $id" grep -qx "/usr/lib/lordos/themes/$id/theme.bundle.js" "$T/core.list"; done
check "lordos has no code-manifest.d" eval "! grep -q '^/usr/lib/lordos/code-manifest.d' '$T/core.list'"
check "lordos has code-manifest.json" grep -qx /usr/lib/lordos/code-manifest.json "$T/core.list"

f() { dpkg-deb -f "$1" "$2"; }
check "lordos-themes: Architecture all" test "$(f "$TH" Architecture)" = all
check "lordos-themes: Depends: lordos (= $LV)" test "$(f "$TH" Depends)" = "lordos (= $LV)"
check "lordos-themes: Replaces: lordos (<< $LV)" test "$(f "$TH" Replaces)" = "lordos (<< $LV)"
check "lordos-themes: Breaks: lordos (<< $LV)" test "$(f "$TH" Breaks)" = "lordos (<< $LV)"
check "lordos: Recommends lordos-themes" eval "f '$T/lordos.deb' Recommends | grep -q '\\(^\\|, \\)lordos-themes,'"
check "lordos: Breaks lordos-themes (<< $LV)" eval "f '$T/lordos.deb' Breaks | grep -q 'lordos-themes (<< $LV)'"
check "lordos-themes: its manifest is the tree's" eval "dpkg-deb --fsys-tarfile '$TH' | tar -xO ./usr/lib/lordos/code-manifest.d/lordos-themes.json | cmp -s - code-manifest.d/lordos-themes.json"

# ---- dpkg, unprivileged in a scratch root: the packages' files without their maintainer scripts ----
# lordos as built, minus its scripts (they start services); an older lordos that still had the themes (0.8.9.6.2 and
# before): the same files plus the themes, version 0.0.1
dpkg-deb -R "$T/lordos.deb" "$T/new" || exit 1
rm -f "$T/new/DEBIAN/preinst" "$T/new/DEBIAN/postinst" "$T/new/DEBIAN/prerm" "$T/new/DEBIAN/postrm"
dpkg-deb --root-owner-group -Zgzip -z1 -b "$T/new" "$T/new.deb" >/dev/null || exit 1
dpkg-deb -x "$TH" "$T/new"
rm -rf "$T/new/usr/lib/lordos/code-manifest.d" "$T/new/usr/share/doc/lordos-themes"
sed -i "s/^Version: .*/Version: 0.0.1/; /^Breaks:/d; /^Recommends:/d" "$T/new/DEBIAN/control"
dpkg-deb --root-owner-group -Zgzip -z1 -b "$T/new" "$T/old.deb" >/dev/null || exit 1
rm -rf "$T/new"

root() {    # a fresh dpkg database in $T/root
    rm -rf "$T/root"
    mkdir -p "$T/root/var/lib/dpkg/updates" "$T/root/var/lib/dpkg/info"
    : > "$T/root/var/lib/dpkg/status"
}
dp() { dpkg --root="$T/root" --admindir="$T/root/var/lib/dpkg" --force-not-root --force-bad-path --force-depends --log=/dev/null "$@" >> "$T/dpkg.log" 2>&1; }
owners() {   # every file of lordos-themes has exactly that one owner
    for p in $(grep '^/usr/lib/lordos/themes/' "$T/themes.list"); do
        o=$(dpkg --root="$T/root" --admindir="$T/root/var/lib/dpkg" --force-not-root -S "$p" 2>/dev/null | sed 's/:.*//')
        [ "$o" = lordos-themes ] || { echo "  $p: owned by '$o'"; return 1; }
    done
}

root
dp -i "$T/old.deb"
check "dpkg: the older lordos (themes inside) installs" dp -s lordos
check "dpkg: lordos and lordos-themes in one run over it" dp -i "$T/new.deb" "$TH"
check "dpkg: every theme file belongs to lordos-themes alone" owners
check "dpkg: lordos lists none of them" eval "! dpkg --root='$T/root' --admindir='$T/root/var/lib/dpkg' --force-not-root -L lordos | grep -q '/themes/\\(classic\\|luna\\|workspaces\\)/'"

# one at a time: lordos-themes can't go first (its Breaks keeps the older lordos's files as they are; apt and the
# Store's engine put lordos first, server/src/pkg/resolve.c), lordos then lordos-themes works
root
dp -i "$T/old.deb"
check "dpkg: lordos-themes alone over the older lordos is refused (Breaks)" eval "! dp -i '$TH'"
check "dpkg: and the older lordos still owns its themes" eval "dpkg --root='$T/root' --admindir='$T/root/var/lib/dpkg' --force-not-root -S /usr/lib/lordos/themes/classic/theme.bundle.js | grep -q '^lordos:'"
check "dpkg: lordos first" dp -i "$T/new.deb"
check "dpkg: Flow is there, the older lordos's Classic is gone with it" eval "test -f '$T/root/usr/lib/lordos/themes/default/theme.bundle.js' && test ! -e '$T/root/usr/lib/lordos/themes/classic/theme.bundle.js'"
check "dpkg: then lordos-themes" dp -i "$TH"
check "dpkg: one owner per file in that order too" owners

root
dp -i "$T/new.deb"
dp -i "$TH"
check "dpkg: lordos-themes removed" dp -r lordos-themes
check "dpkg: lordos stays with Flow and the login screen" eval "test -f '$T/root/usr/lib/lordos/themes/default/theme.bundle.js' && test -f '$T/root/usr/lib/lordos/themes/greeter/theme.bundle.js' && test ! -e '$T/root/usr/lib/lordos/themes/classic'"

root
check "dpkg: lordos-themes alone is refused (Depends)" eval "! dpkg --root='$T/root' --admindir='$T/root/var/lib/dpkg' --force-not-root --force-bad-path --log=/dev/null -i '$TH' >> '$T/dpkg.log' 2>&1"

[ $R = 0 ] || tail -30 "$T/dpkg.log"
exit $R
