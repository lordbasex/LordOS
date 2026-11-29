#!/bin/sh
# Signs the desktop styles catalog (docs/design/THEMES-CATALOG.md): checks it with tools/themes-catalog.mjs --release
# first, then writes <catalog>.sig = base64 of the Ed25519 signature over its exact bytes, made with the LordOS release
# key (the same key as SHA256SUMS.sig and code-manifest.sig; the catalog's "kind" keeps one signature from passing as
# another), and checks it against tools/release/lordos-release.pub.pem. lord-server verifies it in C with the key
# compiled in before Settings → Appearance shows any of it; web/build.mjs and tools/web/deploy.sh check it again before
# lordos.org serves it.
#
#   tools/release/sign-themes-catalog.sh [catalog.json] [private-key.pem]
#
# Run on the maintainer's LordOS machine only. The private key never leaves it. Default catalog:
# web/content/themes/catalog.json; default key: ~/.config/lordos-release/release-ed25519.key.pem (mode 0600). A test
# key can be passed with its public key in CODE_PUB=<public.pem>.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
cat=${1:-$repo/web/content/themes/catalog.json}
key=${2:-$HOME/.config/lordos-release/release-ed25519.key.pem}
pub=${CODE_PUB:-$here/lordos-release.pub.pem}
[ -r "$key" ] || { echo "no private key at $key" >&2; exit 1; }
command -v openssl >/dev/null || { echo "openssl is needed" >&2; exit 1; }
command -v node >/dev/null || { echo "node is needed" >&2; exit 1; }
node "$repo/tools/themes-catalog.mjs" check "$cat" --release
rm -f "$cat.sig"
openssl pkeyutl -sign -rawin -inkey "$key" -in "$cat" | base64 | tr -d '\n' > "$cat.sig"
echo >> "$cat.sig"
tmp=$(mktemp)
trap 'rm -f "$tmp"' EXIT
base64 -d < "$cat.sig" > "$tmp" 2>/dev/null || base64 -D < "$cat.sig" > "$tmp"
openssl pkeyutl -verify -pubin -inkey "$pub" -rawin -in "$cat" -sigfile "$tmp" >/dev/null
seq=$(sed -n 's/^  "sequence": \([0-9]*\),$/\1/p' "$cat")
echo "signed $cat (sequence $seq, $(wc -c < "$cat" | tr -d ' ') bytes), signature verified"
