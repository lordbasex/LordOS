#!/bin/sh
# make-apks.sh — the APK fixtures of the --apk reader (store/fdroid/apk.c): small APKs built by make-apks.py with
# throwaway certificates (keys never kept), and store/tests/fixtures/apks/expected.txt naming what each must give.
# Separate from make-fixtures.sh on purpose: that one makes a new repository key, which fdroid_fuzz.c pins.
# Needs openssl and python3. Run from anywhere: store/tests/fixtures/gen/make-apks.sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
fx=$(dirname "$here")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
rm -rf "$fx/apks"
mkdir -p "$fx/apks"
cert() {   # $1 name, $2 key spec (rsa:2048 or ec)
    if [ "$2" = ec ]; then
        openssl ecparam -name prime256v1 -genkey -noout -out "$work/$1.key" 2>/dev/null
        openssl req -x509 -new -key "$work/$1.key" -out "$work/$1.pem" -days 3650 -subj "/CN=$1/OU=LordOS Bridge APK tests" -sha256 2>/dev/null
    else
        openssl req -x509 -newkey "$2" -nodes -keyout "$work/$1.key" -out "$work/$1.pem" -days 3650 \
            -subj "/CN=$1/OU=LordOS Bridge APK tests" -sha256 2>/dev/null
    fi
    openssl x509 -in "$work/$1.pem" -outform DER -out "$work/$1.der"
}
cert a rsa:2048
cert b rsa:2048
cert c ec
cert d rsa:2048
cert e rsa:1024
# v1 signature blocks: a detached PKCS#7 over a stand-in .SF (the reader only takes the signer's certificate)
printf 'Signature-Version: 1.0\r\nCreated-By: LordOS Bridge tests\r\n\r\n' > "$work/CERT.SF"
for k in a b d; do
    openssl cms -sign -binary -noattr -nosmimecap -outform DER -md sha256 -in "$work/CERT.SF" \
        -signer "$work/$k.pem" -inkey "$work/$k.key" -out "$work/$k.p7"
done
python3 -I "$here/make-apks.py" "$fx/apks" "$work"
echo "APK fixtures written to $fx/apks"
