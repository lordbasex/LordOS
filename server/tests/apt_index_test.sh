#!/bin/sh
# apt_index_test.sh — what an architecture's index of the APT repository lists (tools/release/apt-index.py, #674):
# an "all" package that needs an exact lordos published for amd64 only isn't in arm64's index, and a finished index
# with a package nobody could install stops the publication. Ends with a real, offline "apt-repo.sh build" of a small
# repository signed with a throwaway key (skipped without gpg, apt-ftparchive and dpkg-deb). Run from server/.
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
X="$ROOT/tools/release/apt-index.py"
T=$(mktemp -d "${TMPDIR:-/tmp}/lord-apt-index.XXXXXX")
trap 'gpgconf --homedir "$T/gpg" --kill all 2>/dev/null || true; rm -r "$T"' EXIT
fail() { echo "FAILED: $1" >&2; [ ! -f "$T/out" ] || cat "$T/out" >&2; exit 1; }
p() { printf 'Package: %s\nVersion: %s\nArchitecture: %s\n%sFilename: x\n\n' "$1" "$2" "$3" "${4:+$4
}"; }

# the versions compared as dpkg does
if command -v dpkg >/dev/null 2>&1; then
    python3 -I - "$X" <<'P' || fail "versions"
import itertools, subprocess, sys
src = open(sys.argv[1]).read().rsplit("\nmain()", 1)[0]
m = {}
exec(compile(src, "apt-index", "exec"), m)
V = ["0.8.9.6.3", "0.8.10", "0.8.10.1", "0.8.10.4", "0.8.10.4+t1", "0.8.10.5~safe5", "1:0.1", "2.41-12+deb13u1", "2.41-12", "1.0~rc1-1", "1.0-1", "1.0a", "1.0+b", "1.0.0", "1.0"]
for a, b in itertools.product(V, V):
    c = m["vercmp"](a, b)
    for op, want in (("lt", c < 0), ("eq", c == 0), ("gt", c > 0)):
        if (subprocess.run(["dpkg", "--compare-versions", a, op, b]).returncode == 0) != want:
            sys.exit(f"{a} {op} {b}: {c}")
P
fi

# the repository of the report: 0.8.10.1 for both, 0.8.10.4 for amd64 only
both() { p lordos 0.8.10.1 "$1" 'Depends: libc6 (>= 2.41), lordos-hwdata (>= 1)'; p lordos-hwdata 2 all; p lordos-themes 0.8.10.1 all 'Depends: lordos (= 0.8.10.1)'
    p lordos-themes 0.8.10.4 all 'Depends: lordos (= 0.8.10.4)'; p tools-data 1 all 'Depends: tools (= 1-1)'
    p extra-data 1 all 'Depends: lordos-themes (= 0.8.10.4)'; p python3-x 1 all 'Depends: python3 (>= 3.13), python3 (<< 3.14) | foo'; }
{ both amd64; p lordos 0.8.10.4 amd64 'Depends: libc6 (>= 2.41)'; p tools 1-1 amd64; } > "$T/amd64"
both arm64 > "$T/arm64"
cp "$T/amd64" "$T/amd64.was"; cp "$T/arm64" "$T/arm64.was"
! python3 -I "$X" check arm64 "$T/arm64" "$T/amd64" > "$T/out" 2>&1 || fail "the published arm64 index passed the check"
grep -q "lordos-themes 0.8.10.4 can't be installed: it needs lordos (= 0.8.10.4)" "$T/out" || fail "the check doesn't name it"
python3 -I "$X" filter amd64 "$T/amd64" "$T/arm64.was" > "$T/out" || fail "filter amd64"
[ ! -s "$T/out" ] && cmp -s "$T/amd64" "$T/amd64.was" || fail "amd64's index has everything and changed"
python3 -I "$X" filter arm64 "$T/arm64" "$T/amd64.was" > "$T/out" || fail "filter arm64"
for w in 'lordos-themes 0.8.10.4 (it needs lordos (= 0.8.10.4)' 'tools-data 1 (it needs tools (= 1-1)' 'extra-data 1 (it needs lordos-themes (= 0.8.10.4)'; do
    grep -qF "left out of the arm64 index: $w" "$T/out" || fail "not said: $w"
done
[ "$(wc -l < "$T/out")" = 3 ] || fail "more was left out"
[ "$(grep -c '^Package:' "$T/arm64")" = 4 ] && grep -q '^Version: 0.8.10.1$' "$T/arm64" && grep -q '^Package: python3-x$' "$T/arm64" || fail "arm64's index"
python3 -I "$X" check arm64 "$T/arm64" "$T/amd64" > "$T/out" 2>&1 || fail "the corrected index"
# a package of one architecture is never left out in silence: the check stops
{ cat "$T/arm64"; p lordos-machines 0.8.10.4 arm64 'Depends: lordos (= 0.8.10.4)'; } > "$T/bad"
python3 -I "$X" filter arm64 "$T/bad" > "$T/out" && [ ! -s "$T/out" ] || fail "an arm64 package was left out"
! python3 -I "$X" check arm64 "$T/bad" > "$T/out" 2>&1 || fail "lordos-machines without its lordos passed"

for c in gpg apt-ftparchive dpkg-deb xz; do
    command -v $c >/dev/null 2>&1 || { echo "ok (the build skipped: needs $c)"; exit 0; }
done
deb() { mkdir -p "$T/pkg/DEBIAN"; printf 'Package: %s\nVersion: %s\nArchitecture: %s\nMaintainer: t <t@example.org>\n%sDescription: t\n' "$1" "$2" "$3" "${4:+$4
}" > "$T/pkg/DEBIAN/control"; dpkg-deb --root-owner-group -b "$T/pkg" "$T/debs/$1_$2_$3.deb" >/dev/null; }
mkdir -m 700 "$T/gpg"; mkdir "$T/debs" "$T/home"
gpg --homedir "$T/gpg" --batch --quiet --passphrase '' --quick-generate-key 'test <t@example.org>' ed25519 sign never 2>/dev/null || fail "test key"
gpg --homedir "$T/gpg" --batch --export > "$T/pub.gpg"
deb lordos 1.0 amd64; deb lordos 1.0 arm64; deb lordos 1.1 amd64
deb lordos-extra 1.0 all 'Depends: lordos (= 1.0)'; deb lordos-extra 1.1 all 'Depends: lordos (= 1.1)'
build() { HOME="$T/home" LORDOS_AWS_PROFILE=none LORDOS_S3_BUCKET=none LORDOS_CF_DISTRIBUTION=none LORDOS_APT_OFFLINE=1 \
    LORDOS_APT_TEST_KEYRING="$T/pub.gpg" LORDOS_APT_GNUPGHOME="$T/gpg" LORDOS_APT_DIR="$T/work" "$ROOT/tools/release/apt-repo.sh" build staging "$@" > "$T/out" 2>&1; }
build "$T"/debs/*.deb || fail "build"
grep -qF 'left out of the arm64 index: lordos-extra 1.1' "$T/out" || fail "the build doesn't say what it left out"
extras() { awk '/^Package:/ { p = $2 } /^Version:/ { v = $2 } /^$/ { if (p == "lordos-extra") print v }' "$1" | sort | xargs; }
I=$(find "$T/work" -path '*binary-arm64/Packages'); J=$(find "$T/work" -path '*binary-amd64/Packages')
[ "$(extras "$I")" = 1.0 ] || fail "arm64's built index"
[ "$(extras "$J")" = "1.0 1.1" ] || fail "amd64's built index"
gzip -dc "$I.gz" | cmp -s - "$I" && xz -dc "$I.xz" | cmp -s - "$I" || fail "the compressed indexes aren't the corrected one"
# published for arm64 later: the package appears by itself
deb lordos 1.1 arm64
build "$T/debs/lordos_1.1_arm64.deb" || fail "the second build"
[ "$(extras "$I")" = "1.0 1.1" ] || fail "it didn't come back with arm64's lordos"
# and one that nobody could install stops the build before anything is signed
deb lordos-tool 1.2 arm64 'Depends: lordos (= 1.2)'
! build "$T/debs/lordos-tool_1.2_arm64.deb" || fail "a package nobody can install was built"
grep -q "nothing was signed" "$T/out" && [ -z "$(find "$T/work" -name InRelease)" ] || fail "the refused build left a signed index"
echo ok
