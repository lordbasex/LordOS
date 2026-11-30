#!/bin/sh
# sign_code_test.sh — tools/release/sign-code.sh and sign-themes.sh with a throwaway Ed25519 key made here (never the
# release key; docs/SIGNING.md "Package manifests"): sign-code.sh signs code-manifest.json and
# code-manifest.d/lordos-themes.json and each signature verifies; sign-themes.sh signs a newer lordos-themes as +t<N>
# only, leaves the release's code-manifest.json and its signature untouched, and refuses a tree whose core changed or
# a missing serial. Run from server/ (tests/run_suites.sh does). Exit 77 without openssl or node.
cd "$(dirname "$0")/../.." || exit 1
command -v openssl >/dev/null 2>&1 && command -v node >/dev/null 2>&1 || { echo "needs openssl and node"; exit 77; }
T=$(mktemp -d "${TMPDIR:-/tmp}/signcode.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
R=0
ok() { echo "ok   $1"; }
bad() { echo "FAIL $1"; R=1; }
check() { what=$1; shift; if "$@" >> "$T/log" 2>&1; then ok "$what"; else bad "$what"; fi; }
openssl genpkey -algorithm ed25519 -out "$T/test.key.pem" 2>/dev/null && openssl pkey -in "$T/test.key.pem" -pubout -out "$T/test.pub.pem" 2>/dev/null ||
    { echo "skipped: this openssl makes no Ed25519 keys"; exit 77; }
W=$T/tree
for id in default greeter classic luna workspaces; do
    mkdir -p "$W/themes/$id"
    printf '{}\n' > "$W/themes/$id/theme.json"
    printf '// %s\n' "$id" > "$W/themes/$id/theme.bundle.js"
done
mkdir -p "$W/assets"
printf '// host\n' > "$W/assets/app-host.bundle.js"
verify() {   # $1: manifest, $2: signature
    base64 -d < "$2" > "$T/sig.bin" 2>/dev/null || return 1
    openssl pkeyutl -verify -pubin -inkey "$T/test.pub.pem" -rawin -in "$1" -sigfile "$T/sig.bin" >/dev/null 2>&1
}
export CODE_PUB="$T/test.pub.pem"

check "sign-code.sh signs with the test key" sh tools/release/sign-code.sh "$W" "$T/test.key.pem"
check "code-manifest.sig verifies" verify "$W/code-manifest.json" "$W/code-manifest.sig"
check "code-manifest.d/lordos-themes.sig verifies" verify "$W/code-manifest.d/lordos-themes.json" "$W/code-manifest.d/lordos-themes.sig"
check "code-manifest.json lists no theme of the package" eval "! grep -q 'themes/\\(classic\\|luna\\|workspaces\\)/' '$W/code-manifest.json'"
check "the package manifest lists its three themes" test "$(grep -c '"path": "themes/' "$W/code-manifest.d/lordos-themes.json")" = 3
check "a signature checks the right manifest only" eval "! verify '$W/code-manifest.json' '$W/code-manifest.d/lordos-themes.sig'"
core=$(sha256sum "$W/code-manifest.json" "$W/code-manifest.sig")

# a newer Classic between releases
printf '// classic, newer\n' > "$W/themes/classic/theme.bundle.js"
check "sign-themes.sh refuses without THEMES_SERIAL" eval "! sh tools/release/sign-themes.sh '$W' '$T/test.key.pem'"
check "sign-themes.sh signs +t1" env THEMES_SERIAL=1 sh tools/release/sign-themes.sh "$W" "$T/test.key.pem"
check "the package manifest is +t1" grep -q '"version": ".*+t1",' "$W/code-manifest.d/lordos-themes.json"
check "its signature verifies" verify "$W/code-manifest.d/lordos-themes.json" "$W/code-manifest.d/lordos-themes.sig"
check "code-manifest.json and its signature are the release's" test "$(sha256sum "$W/code-manifest.json" "$W/code-manifest.sig")" = "$core"
check "npm run build's manifest step keeps +t1 (and the signature)" eval "node tools/code-manifest.mjs --root '$W' && grep -q '+t1' '$W/code-manifest.d/lordos-themes.json' && test -f '$W/code-manifest.d/lordos-themes.sig'"

# Flow changed too: that is a release, not a themes update
printf '// default, changed\n' > "$W/themes/default/theme.bundle.js"
check "sign-themes.sh refuses a tree whose core changed" eval "! env THEMES_SERIAL=2 sh tools/release/sign-themes.sh '$W' '$T/test.key.pem'"

[ $R = 0 ] || tail -20 "$T/log"
exit $R
