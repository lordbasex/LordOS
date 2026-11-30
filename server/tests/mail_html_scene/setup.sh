#!/bin/sh
# setup.sh HOME — tests/app_scene_headless.sh mail_html_scene: the sanitized trees of tests/mail_html/*.html (made by
# build/mail-test --html-dump, the same sanitizer lord-maild runs) into HOME/mailhtml/, plus "big": a long newsletter
# (made by tests/mail_html/big.mjs) for the time it takes to open.
H=${1:?usage: setup.sh HOME}
cd "$(dirname "$0")/.." || exit 1
mkdir -p "$H/mailhtml" || exit 1
[ -x ../build/mail-test ] || { echo "skipped: needs build/mail-test"; exit 1; }
for f in mail_html/*.html; do ../build/mail-test --html-dump "$f" >"$H/mailhtml/$(basename "$f" .html).json" || exit 1; done
node mail_html/big.mjs >"$H/mailhtml/big.html" && ../build/mail-test --html-dump "$H/mailhtml/big.html" >"$H/mailhtml/big.json" || exit 1
