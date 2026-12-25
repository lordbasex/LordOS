#!/bin/sh
# pgp_one_key_test.sh — tools/release/pgp-one-key.sh: a keyring is accepted only when it is exactly the expected key, and
# the scripts that trust Raspberry Pi's archive key use it. Throwaway keys, nothing downloaded. Run from server/.
S=../tools/release/pgp-one-key.sh RPI=../tools/release/raspberrypi-archive-keyring.pgp
RPIF=CF8A1AF502A2AA2D763BAE7E82B129927FA3303E
T=$(mktemp -d); export GNUPGHOME="$T/g"; mkdir -m 700 "$GNUPGHOME"
trap 'gpgconf --kill all 2>/dev/null; rm -rf "$T"' EXIT
ok=0; bad=0
yes() { n=$1; shift; if sh "$S" "$@" 2>"$T/err"; then ok=$((ok + 1)); else bad=$((bad + 1)); echo "FAIL $n: refused: $(cat "$T/err")"; fi; }
no() { n=$1; shift; rm -f "$T/out"; if sh "$S" "$@" "$T/out" 2>"$T/err" || [ -e "$T/out" ]; then bad=$((bad + 1)); echo "FAIL $n: accepted"; else ok=$((ok + 1)); fi; }
is() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); else bad=$((bad + 1)); echo "FAIL $1: $2, not $3"; fi; }
fpr() { gpg --batch --with-colons --list-keys "$1" | awk -F: '$1 == "fpr" { print $10; exit }'; }
for k in a b; do gpg --batch --quiet --passphrase '' --quick-gen-key "$k@example.invalid" ed25519 sign never 2>/dev/null; done
A=$(fpr a@example.invalid) B=$(fpr b@example.invalid)
gpg --batch --quiet --passphrase '' --quick-add-key "$A" ed25519 sign never 2>/dev/null       # a subkey isn't another key
gpg --export "$A" > "$T/a.pgp"; gpg --armor --export "$A" > "$T/a.asc"; gpg --export "$B" > "$T/b.pgp"
cat "$T/a.pgp" "$T/b.pgp" > "$T/ab.pgp"; cat "$T/b.pgp" "$T/a.pgp" > "$T/ba.pgp"; gpg --armor --export "$A" "$B" > "$T/ab.asc"
: > "$T/empty"; echo "not a key" > "$T/text"

yes "the key" "$T/a.pgp" "$A" "$T/one"
is "the copy is that key" "$(sha256sum < "$T/one")" "$(sha256sum < "$T/a.pgp")"
yes "armored" "$T/a.asc" "$A" "$T/one"
is "the copy of an armored one is binary" "$(sha256sum < "$T/one")" "$(sha256sum < "$T/a.pgp")"
yes "only a check" "$T/a.pgp" "$A"
no "a second key after it" "$T/ab.pgp" "$A"
no "a second key before it" "$T/ba.pgp" "$A"
no "a second key, armored" "$T/ab.asc" "$A"
no "another key" "$T/b.pgp" "$A"
no "a subkey's fingerprint" "$T/a.pgp" "$(gpg --batch --with-colons --list-keys "$A" | awk -F: '$1 == "fpr" { f = $10 } END { print f }')"
no "an empty file" "$T/empty" "$A"
no "not a keyring" "$T/text" "$A"
no "no file" "$T/none" "$A"
no "half a fingerprint" "$T/a.pgp" "$(echo "$A" | cut -c1-16)"
no "no fingerprint" "$T/a.pgp" ""

yes "the repository's Raspberry Pi key" "$RPI" "$RPIF" "$T/one"
is "it goes in the image as it is" "$(sha256sum < "$T/one")" "$(sha256sum < "$RPI")"
yes "the repository's LordOS archive key" ../packaging/keys/lordos-archive-keyring.gpg 1DDAF390107DF264FA8A09183972CC6DE4DA2336
# the image builder and the repository script: this check, with that fingerprint, and no key downloaded or left unchecked
for f in ../tools/rpi/build-img.sh ../tools/release/apt-repo.sh; do
    is "$f calls it" "$(grep -c 'pgp-one-key.sh" "$RPI_KEY' "$f")" "$([ "$f" = ../tools/rpi/build-img.sh ] && echo 1 || echo 2)"
    is "$f has the fingerprint" "$(grep -c "^RPI_KEY_FPR=.*$RPIF" "$f")" 1
    is "$f has no other way" "$(grep -c 'RPI_KEY_NOCHECK\|RPI_KEY_URL\|show-keys "$RPI' "$f")" 0
done
echo "pgp-one-key: $ok ok, $bad failed"
[ "$bad" = 0 ]
