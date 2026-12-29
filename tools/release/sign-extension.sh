#!/bin/sh
# Signs LordOS's own browser extension, assets/browser/passwords, for Chromium and Google Chrome (docs/SIGNING.md "The browser
# extension"): once for each new content, not at each build. The signature stays in the repository,
# assets/browser/passwords.sig.json, and is checked with the public half ("key" in the extension's manifest.json) here and at every
# build (tools/passwords-extension.mjs).
#
#   tools/release/sign-extension.sh KEY.pem
#
# KEY.pem is the extension's private key, on the maintainer's machine only. It is read by node's own crypto and nothing of it is
# printed or kept. It says first what it is going to sign and waits for "yes"; -y as a second argument goes on without asking (tests).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 1 ] || { echo "usage: tools/release/sign-extension.sh KEY.pem" >&2; exit 2; }
[ -r "$1" ] || { echo "no private key at $1" >&2; exit 1; }
command -v node >/dev/null || { echo "node is needed" >&2; exit 1; }
tool="$here/../passwords-extension.mjs"
node "$tool" describe
if [ "${2:-}" != -y ]; then
    printf 'Sign this? (yes) '
    read -r a
    [ "$a" = yes ] || { echo "not signed" >&2; exit 1; }
fi
exec node "$tool" sign "$1"
