#!/bin/sh
# luks2_cryptsetup.sh — LordOS's LUKS2 headers against Debian's cryptsetup, both ways: it opens and
# changes ours, and we open and change its. Files only: no root, no loop device, no dm-crypt (as root
# it is the same). Run from server/ after `make build/luks2-test`; exits 77 when cryptsetup is missing.
# CRYPTSETUP=<program> takes another one.
cd "$(dirname "$0")/.." || exit 1
PATH=$PATH:/usr/sbin:/sbin
CS=${CRYPTSETUP:-cryptsetup}
command -v "$CS" >/dev/null 2>&1 || { echo "luks2-cryptsetup: skipped: needs cryptsetup"; exit 77; }
OUR=build/luks2-test
[ -x $OUR ] || { echo "luks2-cryptsetup: build/luks2-test is missing"; exit 1; }
T=$(mktemp -d "${TMPDIR:-/tmp}/lord-luks2.XXXXXX") || exit 1
trap 'rm -r "$T"' EXIT
trap 'exit 130' INT TERM
n=0 bad=0
ok() { n=$((n + 1)); if [ "$1" -ne 0 ]; then bad=$((bad + 1)); echo "FAIL: $2"; sed 's/^/    | /' "$T/log" | tail -n 8; fi; }
yes_() { what=$1; shift; "$@" >"$T/log" 2>&1; ok $? "$what"; }
no_() { what=$1; shift; if "$@" >"$T/log" 2>&1; then ok 1 "$what (it should have failed)"; else ok 0 "$what"; fi; }
# has WHAT TEXT OUTPUT
has() { printf '%s\n' "$3" >"$T/log"; case $3 in *"$2"*) ok 0 "$1" ;; *) ok 1 "$1: no \"$2\"" ;; esac; }
# cs ARGS...: cryptsetup without its lock folder (which needs root) and without questions
cs() { "$CS" --disable-locks -q "$@"; }
pass() { printf %s "$1" >"$T/pass"; }                    # a key file: no newline at the end
theirs() { pass "$2"; cs open --test-passphrase --key-file "$T/pass" "$1"; }          # FILE PASSWORD
their_key() { pass "$2"; cs luksDump --dump-volume-key --key-file "$T/pass" "$1" | sed -n '/^MK dump:/,$p' | sed 's/^MK dump://' | tr -d ' \t\n'; }
our_key() { $OUR open "$@" 2>&1 | sed -n 's/.* key //p'; }
file() { truncate -s "${2:-40M}" "$1"; }
REC=ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH
HM=0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20
HM64=AQIDBAUGBwgJCgsMDQ4PEBESExQVFhcYGRobHB0eHyA=       # the same in base64: what systemd gives cryptsetup

# ---- ours, read by cryptsetup ----
for sect in 512 4096; do for lanes in 1 4; do
    F=$T/ours-$sect-$lanes; file "$F"
    yes_ "create (sector $sect, $lanes lanes)" $OUR create "$F" $sect password 'contraseña ñ' 65541 3 $lanes
    yes_ "isLuks" cs isLuks --type luks2 "$F"
    yes_ "cryptsetup opens ours ($sect, $lanes)" theirs "$F" 'contraseña ñ'
    no_ "cryptsetup with another password" theirs "$F" 'contraseña n'
    k=$(our_key "$F" password 'contraseña ñ')
    [ ${#k} = 128 ] && [ "$k" = "$(their_key "$F" 'contraseña ñ')" ]; ok $? "the same volume key"
done; done
F=$T/ours-512-1
yes_ "add a recovery key" $OUR add "$F" password 'contraseña ñ' recovery $REC 0 0 0
yes_ "add a security key" $OUR add "$F" password 'contraseña ñ' fido2 $HM 0 0 0
yes_ "add a password" $OUR add "$F" recovery $REC password second 19456 2 2
for p in 'contraseña ñ' $REC $HM64 second; do yes_ "cryptsetup opens with $p" theirs "$F" "$p"; done
d=$(cs luksDump "$F" 2>&1)
for w in 'systemd-recovery' 'systemd-fido2' 'aes-xts-plain64' 'sector: 512 [bytes]' '3: luks2'; do has "luksDump" "$w" "$d"; done
j=$(cs luksDump --dump-json-metadata "$F" 2>&1)
has "the token's JSON" '"fido2-rp":"io.systemd.cryptsetup"' "$(printf %s "$j" | tr -d ' \n\t')"
yes_ "remove slot 0" $OUR remove "$F" 0
no_ "cryptsetup with the removed password" theirs "$F" 'contraseña ñ'
yes_ "cryptsetup after removing" theirs "$F" second
# cryptsetup changes ours
pass second; printf %s third >"$T/new"
yes_ "cryptsetup adds a slot to ours" cs luksAddKey --key-file "$T/pass" --pbkdf argon2id --pbkdf-memory 32768 --pbkdf-force-iterations 4 "$F" "$T/new"
yes_ "we open what it added" $OUR open "$F" password third
yes_ "cryptsetup removes our slot" cs luksKillSlot --key-file "$T/pass" "$F" 1
no_ "the slot it removed" $OUR open "$F" recovery $REC
yes_ "ours after its changes" $OUR open "$F" fido2 $HM
# a broken copy: each side repairs what the other wrote
printf X | dd of="$F" bs=1 seek=5000 conv=notrunc 2>/dev/null
yes_ "cryptsetup reads ours by the second copy" theirs "$F" second
printf X | dd of="$F" bs=1 seek=5000 conv=notrunc 2>/dev/null
yes_ "we repair it" $OUR repair "$F"
printf X | dd of="$F" bs=1 seek=21384 conv=notrunc 2>/dev/null
yes_ "and then the first copy is enough for cryptsetup" theirs "$F" second

# a safe whose file grows: its maximum is a token cryptsetup leaves alone, and a longer file opens with all of it
F=$T/growing; file "$F"
yes_ "create one that grows" $OUR create-growing "$F" 4096 one 107374182400
yes_ "cryptsetup opens it" theirs "$F" one
file "$F" 90M
has "longer: all of it" "max 107374182400 length 77594624" "$($OUR max "$F" 2>&1)"
yes_ "cryptsetup opens it longer" theirs "$F" one
pass one; printf %s two >"$T/new"
yes_ "cryptsetup adds a slot" cs luksAddKey --key-file "$T/pass" --pbkdf argon2id --pbkdf-memory 32768 --pbkdf-force-iterations 4 "$F" "$T/new"
yes_ "and removes ours" cs luksKillSlot --key-file "$T/new" "$F" 0
has "its maximum is still there" "max 107374182400" "$($OUR max "$F" 2>&1)"
yes_ "we open what it left" $OUR open "$F" password two
# the same ways for a smaller copy
F2=$T/twin; file "$F2"
yes_ "the same header in another file" $OUR twin "$F" "$F2" 53687091200
yes_ "cryptsetup opens it with the same password" theirs "$F2" two
k=$(our_key "$F" password two); [ ${#k} = 128 ] && [ "$k" = "$(their_key "$F2" two)" ]; ok $? "and it is the same volume key"
has "with its own maximum" "max 53687091200" "$($OUR max "$F2" 2>&1)"

# ---- cryptsetup's, read by us ----
mk() { f=$1 p=$2; shift 2; pass "$p"; cs luksFormat --type luks2 --key-file "$T/pass" "$@" "$f"; }
i=0
while read -r args; do
    i=$((i + 1)); F=$T/theirs-$i; file "$F" 48M
    # shellcheck disable=SC2086
    yes_ "luksFormat $args" mk "$F" "clave $i" $args
    yes_ "we open: $args" $OUR open "$F" password "clave $i"
    no_ "we open with another password: $args" $OUR open "$F" password "clave"
    k=$(our_key "$F" password "clave $i")
    [ ${#k} = 128 ] && [ "$k" = "$(their_key "$F" "clave $i")" ]; ok $? "the same volume key: $args"
    yes_ "we add to its: $args" $OUR add "$F" password "clave $i" fido2 $HM 0 0 0
    yes_ "cryptsetup opens what we added: $args" theirs "$F" $HM64
    yes_ "and what it had: $args" theirs "$F" "clave $i"
    yes_ "we remove its slot: $args" $OUR remove "$F" 0
    no_ "cryptsetup with it: $args" theirs "$F" "clave $i"
    yes_ "cryptsetup, still a good header: $args" cs luksDump "$F"
done <<LIST
--pbkdf argon2id
--pbkdf argon2id --pbkdf-memory 65537 --pbkdf-parallel 3 --pbkdf-force-iterations 5 --sector-size 4096
--pbkdf pbkdf2 --hash sha256 --iter-time 200
--pbkdf pbkdf2 --hash sha512 --iter-time 200 --sector-size 512
--pbkdf-memory 32768 --pbkdf-force-iterations 4 --luks2-metadata-size 64k --luks2-keyslots-size 2m
--pbkdf-memory 32768 --pbkdf-force-iterations 4 --label backup --subsystem test --offset 65536
LIST

# outside the profile: said so, never "wrong password"
i=0
while IFS='|' read -r want args; do
    i=$((i + 1)); F=$T/other-$i; file "$F" 48M
    # shellcheck disable=SC2086
    if mk "$F" clave --pbkdf-memory 32768 --pbkdf-force-iterations 4 $args >"$T/log" 2>&1; then
        has "$args" "error unsupported$want" "$($OUR open "$F" password clave 2>&1)"
    else echo "  (cryptsetup here can't make: $args)"; fi
done <<LIST
 cipher|--cipher serpent-xts-plain64
 key-size|--cipher aes-cbc-essiv:sha256 --key-size 256
 key-size|--key-size 256
|--pbkdf argon2i
LIST
F=$T/luks1; file "$F"; pass clave
if cs luksFormat --type luks1 --iter-time 100 --key-file "$T/pass" "$F" >"$T/log" 2>&1; then
    has "luks1" "error unsupported luks1" "$($OUR open "$F" password clave 2>&1)"
fi
# a slot of another key (unbound), and a slot only used when named (priority "ignore")
F=$T/theirs-5; pass 'x'
yes_ "priority" cs config --priority ignore --key-slot 1 "$F"
no_ "we don't take away the last slot that is used by default" $OUR remove "$F" 1

echo "luks2-cryptsetup: $n checks, $bad failures ($("$CS" --version))"
[ $bad = 0 ]
