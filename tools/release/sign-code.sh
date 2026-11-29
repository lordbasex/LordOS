#!/bin/sh
# Signs the verified-system-code manifests (docs/SIGNING.md, "Verified system code" and "Package manifests"):
# regenerates code-manifest.json and code-manifest.d/<package>.json from the built bundles
# (tools/code-manifest.mjs) and writes next to each one its .sig = base64 of the Ed25519 signature over its exact
# bytes, then checks every signature against tools/release/lordos-release.pub.pem. All of them are signed with the
# same release key: code-manifest.json (lordos) and, since 0.8.9.6.3, code-manifest.d/lordos-themes.json (the
# lordos-themes package: Classic, Workspaces and Luna).
#
#   npm run build && tools/release/sign-code.sh [root] [private-key.pem]
#
# Run on the maintainer's LordOS machine, after `npm run build` and before the tree travels to the build
# VMs: the bundles are architecture-independent, so one signature serves the amd64 and arm64 .debs,
# the ISO and the Raspberry Pi image. The private key never leaves this machine. Default key:
# ~/.config/lordos-release/release-ed25519.key.pem (mode 0600). A different key (a throwaway one for
# a test build made with `make -C server CODE_PUBKEY=<hex>`, or server/tests/sign_code_test.sh) can be passed with
# its public key in CODE_PUB=<public.pem>. THEMES_SERIAL=N signs lordos-themes as <version>+t<N> (a rebuild between
# releases: tools/release/sign-themes.sh does only that one).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
root=${1:-$repo}
key=${2:-$HOME/.config/lordos-release/release-ed25519.key.pem}
pub=${CODE_PUB:-$here/lordos-release.pub.pem}
[ -r "$key" ] || { echo "no private key at $key" >&2; exit 1; }
command -v openssl >/dev/null || { echo "openssl is needed" >&2; exit 1; }
command -v node >/dev/null || { echo "node is needed" >&2; exit 1; }
node "$repo/tools/code-manifest.mjs" --root "$root"
cd "$root"

# sign_one <manifest> <signature>: sign, then verify with the public key
sign_one() {
    rm -f "$2"
    openssl pkeyutl -sign -rawin -inkey "$key" -in "$1" | base64 | tr -d '\n' > "$2"
    echo >> "$2"
    base64 -d < "$2" > "$2.bin" 2>/dev/null || base64 -D < "$2" > "$2.bin"
    openssl pkeyutl -verify -pubin -inkey "$pub" -rawin -in "$1" -sigfile "$2.bin" >/dev/null || { rm -f "$2" "$2.bin"; echo "$2 does not verify with $pub" >&2; exit 1; }
    rm -f "$2.bin"
    echo "signed $1 ($(grep -c '"path"' "$1") files) in $root, signature verified"
}
sign_one code-manifest.json code-manifest.sig
# only the packages of the table compiled into lord-server (server/src/sec/codesig.c, PACKAGES in code-manifest.mjs):
# never whatever else lies in the folder
for p in lordos-themes; do
    [ -f "code-manifest.d/$p.json" ] || { echo "no code-manifest.d/$p.json: npm run build first" >&2; exit 1; }
    sign_one "code-manifest.d/$p.json" "code-manifest.d/$p.sig"
done
