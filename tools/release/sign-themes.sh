#!/bin/sh
# Signs a newer lordos-themes between releases (docs/RELEASING.md, "lordos-themes between releases"): the same tree as
# the release, with newer themes/<id>/ of Classic, Workspaces or Luna (tools/themes-sync.mjs --from <clone>) and
# npm run build, as lordos-themes <lordos version>+t<N>. Only code-manifest.d/lordos-themes.json is written and
# signed; code-manifest.json and its signature must stay exactly the release's, or the script stops (a rebuild that
# changes Flow, the login screen, the app host or a system app is a LordOS release, not a themes update).
#
#   THEMES_SERIAL=<N> tools/release/sign-themes.sh [root] [private-key.pem]       (N: 1..99, higher than the last)
#
# Run on the maintainer's LordOS machine; the private key never leaves it (default
# ~/.config/lordos-release/release-ed25519.key.pem; CODE_PUB=<public.pem> with a throwaway key for a test). Then
# tools/iso/mkdeb-themes.sh <folder> with REQUIRE_SIGNED_CODE=1, and tools/release/apt-repo.sh build live <the .deb>.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
root=${1:-$repo}
key=${2:-$HOME/.config/lordos-release/release-ed25519.key.pem}
pub=${CODE_PUB:-$here/lordos-release.pub.pem}
case "${THEMES_SERIAL:-}" in
    [1-9]|[1-9][0-9]) ;;
    *) echo "THEMES_SERIAL must be a number from 1 to 99 (the +t<N> of this rebuild)" >&2; exit 1 ;;
esac
[ -r "$key" ] || { echo "no private key at $key" >&2; exit 1; }
command -v openssl >/dev/null || { echo "openssl is needed" >&2; exit 1; }
command -v node >/dev/null || { echo "node is needed" >&2; exit 1; }
cd "$root"
[ -f code-manifest.json ] && [ -f code-manifest.sig ] || { echo "no signed code-manifest.json in $root: this is for a tree signed as a release" >&2; exit 1; }
sum() { sha256sum "$1" 2>/dev/null | cut -c1-64 || shasum -a 256 "$1" | cut -c1-64; }
before=$(sum code-manifest.json)
sigbefore=$(sum code-manifest.sig)
THEMES_SERIAL=$THEMES_SERIAL node "$repo/tools/code-manifest.mjs" --root "$root"
if [ "$(sum code-manifest.json)" != "$before" ] || [ ! -f code-manifest.sig ] || [ "$(sum code-manifest.sig)" != "$sigbefore" ]; then
    echo "code-manifest.json changed: this tree is not the release's (only themes/<id> of lordos-themes may change); sign it as a release with sign-code.sh" >&2
    exit 1
fi
m=code-manifest.d/lordos-themes.json
s=code-manifest.d/lordos-themes.sig
grep -q "^  \"version\": \".*+t$THEMES_SERIAL\",\$" "$m" || { echo "$m does not carry +t$THEMES_SERIAL" >&2; exit 1; }
rm -f "$s"
openssl pkeyutl -sign -rawin -inkey "$key" -in "$m" | base64 | tr -d '\n' > "$s"
echo >> "$s"
base64 -d < "$s" > "$s.bin" 2>/dev/null || base64 -D < "$s" > "$s.bin"
openssl pkeyutl -verify -pubin -inkey "$pub" -rawin -in "$m" -sigfile "$s.bin" >/dev/null || { rm -f "$s" "$s.bin"; echo "$s does not verify with $pub" >&2; exit 1; }
rm -f "$s.bin"
echo "signed $m ($(sed -n 's/^  "version": "\(.*\)",$/\1/p' "$m"), $(grep -c '"path"' "$m") files) in $root, signature verified"
