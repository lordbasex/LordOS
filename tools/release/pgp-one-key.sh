#!/bin/sh
# pgp-one-key.sh — a keyring is the one key it should be, and nothing else.
#
#   sh tools/release/pgp-one-key.sh <keyring> <fingerprint> [out]
#
# apt trusts every key in a Signed-By file, so checking that the expected key is there isn't enough: the primary keys of
# <keyring> (armored or binary) must be exactly <fingerprint> (40 hex digits), one key. <out> gets that key alone, binary,
# as gpg reads it: what gpg doesn't show as a key never gets there. 0 when it is so; 1, saying why, when not (no <out>).
set -eu
[ $# -ge 2 ] && [ $# -le 3 ] || { echo "usage: pgp-one-key.sh <keyring> <fingerprint> [out]" >&2; exit 2; }
IN=$1 WANT=$2 OUT=${3:-}
[ -z "$OUT" ] || rm -f "$OUT"
no() { echo "pgp-one-key.sh: $IN: $*" >&2; exit 1; }
case $WANT in *[!0-9A-F]*) no "the fingerprint asked for isn't 40 upper-case hex digits" ;; esac
[ ${#WANT} = 40 ] || no "the fingerprint asked for isn't 40 upper-case hex digits"
command -v gpg >/dev/null 2>&1 || no "gpg is missing"
[ -s "$IN" ] || no "missing or empty"
H=$(mktemp -d); trap 'gpgconf --homedir "$H" --kill all 2>/dev/null || true; rm -rf "$H"' EXIT
g() { gpg --homedir "$H" --batch --quiet "$@" 2>/dev/null; }
# the fingerprint after each primary key's record; a subkey's is another record's
primaries() { awk -F: '$1 == "pub" || $1 == "sec" { p = 1; next } $1 == "sub" || $1 == "ssb" { p = 0; next } $1 == "fpr" && p { print $10; p = 0 }'; }
HAVE=$(g --with-colons --show-keys "$IN" | primaries | tr '\n' ' ')
[ "$HAVE" = "$WANT " ] || no "its keys are: ${HAVE:-none }(expected only $WANT)"
[ -n "$OUT" ] || exit 0
g --import "$IN" || no "gpg can't import it"
g --export "$WANT" > "$H/one" && [ -s "$H/one" ] || no "gpg can't export its key"
cp "$H/one" "$OUT"
