#!/bin/sh
# make-fixtures.sh — the recorded test repository of store/tests (no network). Generates a throwaway test key (never
# committed), a small F-Droid-format repository (index-v2.json, entry.json, APK stand-ins) and its signed entry.jar,
# plus jars that must be refused. Run from anywhere: store/tests/fixtures/gen/make-fixtures.sh
# Needs openssl and python3.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
fx=$(dirname "$here")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
repo="$fx/testrepo"
rm -rf "$repo" "$fx/jars"
mkdir -p "$repo" "$fx/jars"

key() {   # $1 name, $2 bits
    openssl req -x509 -newkey "rsa:$2" -nodes -keyout "$work/$1.key" -out "$work/$1.pem" -days 3650 \
        -subj "/OU=LordOS Bridge tests/CN=$1" -sha256 2>/dev/null
    openssl x509 -in "$work/$1.pem" -outform DER | sha256sum | cut -d' ' -f1
}
fp=$(key test 2048)
other=$(key other 3072)
printf '%s\n' "$fp" > "$fx/fingerprint.txt"
printf '%s\n' "$other" > "$fx/other-fingerprint.txt"

# APK stand-ins (random bytes: the store checks size and SHA-256, it never opens them)
head -c 40000 /dev/urandom > "$repo/org.example.hello_2.apk"
head -c 41000 /dev/urandom > "$repo/org.example.hello_3.apk"
head -c 30000 /dev/urandom > "$repo/org.example.armgame_7.apk"
head -c 20000 /dev/urandom > "$repo/org.example.x86app_1.apk"
head -c 1000 /dev/urandom > "$repo/org.example.toonew_1.apk"
head -c 5000 /dev/urandom > "$repo/com.aurora.store_60.apk"
mkdir -p "$repo/icons" "$repo/org.example.hello/en-US/phoneScreenshots" "$repo/org.example.hello/es/phoneScreenshots"
python3 -I -c 'import sys,zlib,struct
def png(w,h,rgb):
    raw=b"".join(b"\0"+bytes(rgb)*w for _ in range(h))
    ch=lambda t,d: struct.pack(">I",len(d))+t+d+struct.pack(">I",zlib.crc32(t+d)&0xffffffff)
    return b"\x89PNG\r\n\x1a\n"+ch(b"IHDR",struct.pack(">IIBBBBB",w,h,8,2,0,0,0))+ch(b"IDAT",zlib.compress(raw))+ch(b"IEND",b"")
r=sys.argv[1]
open(r+"/icons/repo.png","wb").write(png(48,48,(40,120,200)))
open(r+"/org.example.hello/en-US/icon.png","wb").write(png(48,48,(30,160,90)))
open(r+"/org.example.hello/en-US/phoneScreenshots/1.png","wb").write(png(90,160,(220,220,220)))
open(r+"/org.example.hello/es/phoneScreenshots/1.png","wb").write(png(90,160,(200,230,200)))
open(r+"/org.example.hello/es/phoneScreenshots/2.png","wb").write(png(90,160,(200,200,230)))
' "$repo"
# a tampered APK: the index names other bytes than the ones served
python3 -I "$here/make-index.py" "$repo" > "$repo/index-v2.json"
head -c 20000 /dev/urandom > "$repo/org.example.x86app_1.apk"

ts=1796000000000
python3 -I "$here/make-entry.py" "$repo/index-v2.json" "$ts" > "$work/entry.json"
python3 -I "$here/make-entry.py" "$repo/index-v2.json" $((ts - 86400000)) > "$work/entry-old.json"

# jar <out> <entry.json> <signer> <mode>: mode = good | attrs | sha1 | badmf | badsf | extra
jar() {
    d="$work/jar-$(basename "$1")"
    rm -rf "$d"; mkdir -p "$d/META-INF"
    cp "$2" "$d/entry.json"
    python3 -I "$here/make-manifest.py" "$d" "$4"
    md=sha256; noattr=-noattr
    [ "$4" = attrs ] && noattr=
    [ "$4" = sha1 ] && md=sha1
    openssl cms -sign -binary $noattr -nosmimecap -outform DER -md "$md" -in "$d/META-INF/TEST.SF" \
        -signer "$work/$3.pem" -inkey "$work/$3.key" -out "$d/META-INF/TEST.RSA"
    python3 -I "$here/make-zip.py" "$d" "$1" "$4"
}
jar "$repo/entry.jar" "$work/entry.json" test good
jar "$fx/jars/attrs.jar" "$work/entry.json" test attrs
jar "$fx/jars/older.jar" "$work/entry-old.json" test good
jar "$fx/jars/otherkey.jar" "$work/entry.json" other good
jar "$fx/jars/sha1.jar" "$work/entry.json" test sha1
jar "$fx/jars/badmf.jar" "$work/entry.json" test badmf
jar "$fx/jars/badsf.jar" "$work/entry.json" test badsf
jar "$fx/jars/extra.jar" "$work/entry.json" test extra
cp "$repo/entry.jar" "$fx/jars/good.jar"
echo "fixtures written; key fingerprint $fp"
