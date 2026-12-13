#!/bin/sh
# make-vapks.sh — the APK fixtures of --apk-verify (store/fdroid/apk.c apk_verify): small APKs whose v2 / v3 / v3.1
# signatures, content digests and proof-of-rotation links are made for real by make-vapks.py with throwaway openssl keys
# (never kept), store/tests/fixtures/vapks/expected.txt naming the exact output (or the refusal) of each, and
# digests.txt, content digest vectors across chunk boundaries. Separate from make-apks.sh (whose filler signatures every
# one of these tests must see refused) so neither re-keys the other. Needs openssl and python3.
# Run from anywhere: store/tests/fixtures/gen/make-vapks.sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
fx=$(dirname "$here")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
rm -rf "$fx/vapks"
mkdir -p "$fx/vapks"
cert() {   # $1 name, $2 key spec (rsa:2048 or ec)
    if [ "$2" = ec ]; then
        openssl ecparam -name prime256v1 -genkey -noout -out "$work/$1.key" 2>/dev/null
        openssl req -x509 -new -key "$work/$1.key" -out "$work/$1.pem" -days 3650 -subj "/CN=$1/OU=LordOS Bridge verify tests" -sha256 2>/dev/null
    else
        openssl req -x509 -newkey "$2" -nodes -keyout "$work/$1.key" -out "$work/$1.pem" -days 3650 \
            -subj "/CN=$1/OU=LordOS Bridge verify tests" -sha256 2>/dev/null
    fi
    openssl x509 -in "$work/$1.pem" -outform DER -out "$work/$1.der"
    openssl x509 -in "$work/$1.pem" -pubkey -noout | openssl pkey -pubin -outform DER -out "$work/$1.spki"
}
cert a rsa:2048
cert b rsa:4096
cert c ec
cert d rsa:2048
cert e rsa:1024
printf 'Signature-Version: 1.0\r\nCreated-By: LordOS Bridge tests\r\n\r\n' > "$work/CERT.SF"
openssl cms -sign -binary -noattr -nosmimecap -outform DER -md sha256 -in "$work/CERT.SF" \
    -signer "$work/a.pem" -inkey "$work/a.key" -out "$work/a.p7"
python3 -I "$here/make-vapks.py" "$fx/vapks" "$work"
echo "verify fixtures written to $fx/vapks"
