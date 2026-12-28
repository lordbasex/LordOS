#!/bin/sh
# cloud_crypt_integration.sh — encrypted folders (docs/design/CLOUD-ENCRYPTION.md, #265) through lord-server's cloud code
# (build/cloud-harness, the same src/cloud) against a local WebDAV server that rclone itself serves on loopback. Needs
# fuse3 and python3; runs as a normal user in a throwaway home, never touches ~/Cloud or the user's rclone files.
#
#   sh tests/cloud_crypt_integration.sh <build dir> <rclone binary>
#
# Checks: a folder with ordinary files refused, a weak passphrase refused, the key made by lord-server, no account before
# the recovery kit, the kit 0600 with the key and rclone's command, cloud.add of kind crypt refused, the encrypted folder
# mounted with names and contents encrypted on the server, no key in rclone.conf, no links, the folder read back by a
# plain rclone with only the kit (both the made key's command and an existing folder's rclone.conf section), turning the
# account off and on takes its encrypted folder along, removing the account asks about it and removes both (nothing
# deleted on the server), and the existing folder opened again with the passphrase and salt from the kit.
set -u
B=${1:?build dir}
RC=${2:?rclone binary}
case $B in /*) ;; *) B=$(pwd)/$B ;; esac
case $RC in /*) ;; *) RC=$(pwd)/$RC ;; esac
[ -x "$B/cloud-harness" ] || { echo "no $B/cloud-harness (make build/cloud-harness)"; exit 2; }
[ -x "$RC" ] || { echo "skipped: needs rclone at $RC"; exit 0; }
command -v fusermount3 >/dev/null 2>&1 || { echo "skipped: needs fusermount3"; exit 0; }
command -v python3 >/dev/null 2>&1 || { echo "skipped: needs python3"; exit 0; }
T=$(mktemp -d "${TMPDIR:-/tmp}/cloud-crypt.XXXXXX") || exit 1
H=$T/home R=$T/run S=$T/srv
mkdir -p "$H" "$R" "$S/Docs"
chmod 700 "$R"
pass=0 fail=0
ok()  { pass=$((pass + 1)); printf '  ok    %s\n' "$1"; }
bad() { fail=$((fail + 1)); printf '  FAIL  %s%s\n' "$1" "${2:+: $2}"; }
check() { n=$1; shift; if "$@"; then ok "$n"; else bad "$n" "$(printf '%s' "${r:-}" | cut -c1-300)"; fi; }
has() { case $1 in *"$2"*) return 0 ;; esac; return 1; }

cleanup() {
    exec 3>&- 2>/dev/null
    [ -n "${HP:-}" ] && kill "$HP" 2>/dev/null          # rclone rcd ends with it (PR_SET_PDEATHSIG)
    [ -n "${DAV:-}" ] && kill "$DAV" 2>/dev/null
    sleep 0.5
    for m in "$H"/Cloud/* "$T"/homeB/Cloud/*; do [ -d "$m" ] && fusermount3 -u -z "$m" 2>/dev/null; done
    [ -n "${KEEP:-}" ] && echo "kept $T" || rm -rf "$T"
}
trap cleanup EXIT INT TERM

echo "plain words" >"$S/Docs/plain.txt"
PORT=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
"$RC" serve webdav "$S" --addr "127.0.0.1:$PORT" --user dav --pass davpass --dir-cache-time 1s --config /dev/null >"$T/dav.log" 2>&1 &
DAV=$!
sleep 1

mkfifo "$T/in" "$T/out"
ASSETS=$(cd "$(dirname "$0")/../../assets" 2>/dev/null && pwd)
env -i HOME="$H" XDG_RUNTIME_DIR="$R" PATH=/usr/bin:/bin LORDOS_CLOUD_RCLONE="$RC" LORDOS_ASSETS="$ASSETS" "$B/cloud-harness" <"$T/in" >"$T/out" 2>>"$T/harness.log" &
HP=$!
exec 3>"$T/in" 4<"$T/out"
cmd() { echo "$*" >&3; while IFS= read -r L <&4; do case $L in '{"opened"'*) continue ;; esac; break; done; printf '%s' "$L"; }
idof() { printf '%s' "$1" | sed -n 's/.*"id":"\([a-z0-9]*\)".*/\1/p'; }

echo "== Cloud encrypted folders ($(uname -m), $("$RC" version 2>/dev/null | head -1))"
r=$(cmd providers)
check "providers: rclone started and asked" has "$r" '"kind":"crypt"'
r=$(cmd add webdav Work "{\"url\":\"http://127.0.0.1:$PORT\",\"user\":\"dav\",\"pass\":\"davpass\"}")
ID=$(idof "$r")
check "the account: $ID" test -n "$ID"
r=$(cmd wait '"mounted":true' 30)
check "mounted" has "$r" '"ok"'

r=$(cmd add crypt Sneaky "{\"remote\":\"$ID:Docs\",\"password\":\"x\"}")
check "cloud.add of an encrypted folder is refused (only New Encrypted Folder makes one)" has "$r" 'cloud.badKind'
r=$(cmd cryptdraft "$ID" Docs {})
check "a folder with ordinary files: cloud.cryptNotEmpty" has "$r" 'cloud.cryptNotEmpty'
r=$(cmd cryptdraft "$ID" ../up {})
check "a folder outside the account: cloud.badPath" has "$r" 'cloud.badPath'
r=$(cmd cryptdraft "$ID" Encrypted '{"passphrase":"too short"}')
check "a new folder with a short passphrase: cloud.cryptWeak" has "$r" 'cloud.cryptWeak'
r=$(cmd cryptdraft "$ID" Encrypted '{"names":"standard"}')
check "a draft with a key made by lord-server" sh -c 'case "$1" in *"\"ok\":true"*"\"existing\":false"*"\"made\":true"*"\"encoding\":\"base64\""*) exit 0;; esac; exit 1' x "$r"
check "the draft's answer carries no key" sh -c 'case "$1" in *assword*) exit 1;; esac; exit 0' x "$r"
r=$(cmd addcrypt Private)
check "no encrypted folder before its recovery kit: cloud.kitFirst" has "$r" 'cloud.kitFirst'
r=$(cmd addcrypt Private confirmed)
check "a made key needs the kit even when 'written down' is ticked" has "$r" 'cloud.kitFirst'
r=$(cmd kit draft "$T/kit.txt" '{"name":"Private","title":"recovery kit"}')
check "the kit written" has "$r" '"ok":true'
check "the kit is 0600" test "$(stat -c %a "$T/kit.txt")" = 600
KEY=$(sed -n 's/^Password: //p' "$T/kit.txt")
SALT=$(sed -n 's/^Salt: //p' "$T/kit.txt")
check "the kit has the made key (13 groups) and a salt" sh -c 'printf "%s" "$1" | grep -Eq "^([0-9A-HJKMNP-TV-Z]{4}-){12}[0-9A-HJKMNP-TV-Z]{4}$" && [ -n "$2" ] && [ "$2" != "-" ]' x "$KEY" "$SALT"
check "the kit names the folder and has rclone's command" sh -c "grep -q '\"Private\"' '$T/kit.txt' && grep -qF \"rclone config create lordos-crypt crypt 'remote=provider:Encrypted'\" '$T/kit.txt'"
check "no folder made on the server before the account" test ! -e "$S/Encrypted"
r=$(cmd addcrypt Work)
check "the name of another account: cloud.nameTaken" has "$r" 'cloud.nameTaken'
r=$(cmd addcrypt Private)
CID=$(idof "$r")
check "the encrypted folder: $CID" test -n "$CID"
r=$(cmd wait '"name":"Private"' 10)
r=$(cmd wait "\"parent\":\"$ID\"" 10)
check "its state names its account" has "$r" '"ok"'
sleep 2
check "mounted at ~/Cloud/Private" sh -c "grep -q ' $H/Cloud/Private fuse.rclone ' /proc/self/mounts"
check "the folder made in the account" test -d "$S/Encrypted"
r=$(cmd cryptdraft "$ID" Other {})
r=$(cmd cryptdrop)

mkdir -p "$H/Cloud/Private/Taxes 2026"
printf 'TOPSECRET-MARKER %s\n' "$(date)" >"$H/Cloud/Private/Taxes 2026/secret-note.txt"
# up after the write-back delay (5 s) and lord-server's look at the queue
i=0; while [ $i -lt 60 ] && [ -z "$(find "$S/Encrypted" -type f | head -1)" ]; do sleep 1; i=$((i + 1)); done
check "something went up" sh -c "[ -n \"\$(find '$S/Encrypted' -type f | head -1)\" ]"
check "no plain name on the server" sh -c "! find '$S/Encrypted' | grep -Eq 'secret-note|Taxes'"
check "no plain content on the server" sh -c "! grep -rq TOPSECRET '$S/Encrypted'"
check "every file there starts with rclone crypt's header" sh -c "for f in \$(find '$S/Encrypted' -type f); do [ \"\$(head -c 6 \"\$f\")\" = RCLONE ] || exit 1; done"
check "read back through the mount" grep -q TOPSECRET "$H/Cloud/Private/Taxes 2026/secret-note.txt"
check "rclone.conf has the folder but not its key" sh -c "grep -q 'remote = $ID:Encrypted' '$H/.config/lordos/cloud/rclone.conf' && ! grep -Eq '^password|$KEY' '$H/.config/lordos/cloud/rclone.conf'"
check "nothing under ~/.config/lordos/cloud has the key" sh -c "! grep -rq -- '$KEY' '$H/.config/lordos/cloud'"
r=$(cmd secret "$CID")
check "the keyring item has the key, obscured by rclone" sh -c 'case "$1" in *"\"password\":"*) case "$1" in *"$2"*) exit 1;; esac; exit 0;; esac; exit 1' x "$r" "$KEY"
RP=$(pgrep -u "$(id -u)" -f "rcd --rc-addr unix://$R/lordos/cloud/rc.sock" | head -1)
check "the key is not on rclone's command line or in its environment" sh -c "[ -n '$RP' ] && ! tr '\\0' ' ' </proc/$RP/cmdline | grep -q -- '$KEY' && ! tr '\\0' ' ' </proc/$RP/environ | grep -Eq -- '$KEY|RCLONE_CRYPT'"
r=$(cmd state)
check "an encrypted folder offers no links" sh -c 'echo "$1" | grep -q "\"name\":\"Private\".*\"cryptNames\":\"standard\",\"cryptEncoding\":\"base64\",\"linksSupported\":false"' x "$r"
echo one >"$H/Cloud/Private/one.txt"
r=$(cmd link "$H/Cloud/Private/one.txt" never)
check "a link in it: cloud.linkEncrypted" has "$r" 'cloud.linkEncrypted'
r=$(cmd website "$CID")
check "no website for it" test "$r" = "null"

# a plain rclone with nothing but the kit (the portability promise, CLOUD-ENCRYPTION.md 7)
PC=$T/plain.conf
: >"$PC"
RCLONE_CONFIG=$PC "$RC" config create provider webdav url="http://127.0.0.1:$PORT" vendor=other user=dav pass=davpass --obscure >/dev/null 2>&1
LINE=$(sed -n 's/^  rclone config create /config create /p' "$T/kit.txt")
( eval "set -- $LINE"; RCLONE_CONFIG=$PC "$RC" "$@" >/dev/null 2>&1 )
r=$(RCLONE_CONFIG=$PC "$RC" cat "lordos-crypt:Taxes 2026/secret-note.txt" 2>&1)
check "plain rclone opens the folder with the kit's command" has "$r" 'TOPSECRET-MARKER'
r=$(cmd kit "$CID" "$T/kit2.txt" {})
check "a kit for an existing encrypted folder" has "$r" '"ok":true'
check "it has rclone.conf's section with the obscured key, not the key" sh -c "grep -q '^\\[lordos-crypt\\]' '$T/kit2.txt' && grep -q '^password = ' '$T/kit2.txt' && ! grep -q -- '$KEY' '$T/kit2.txt' && grep -q 'rclone reveal' '$T/kit2.txt'"
PC2=$T/plain2.conf
sed -n '/^\[provider\]/,/^$/p' "$PC" >"$PC2"
printf '\n' >>"$PC2"
sed -n '/^\[lordos-crypt\]/,/^$/p' "$T/kit2.txt" >>"$PC2"
r=$(RCLONE_CONFIG=$PC2 "$RC" cat "lordos-crypt:Taxes 2026/secret-note.txt" 2>&1)
check "plain rclone opens it with that section pasted into rclone.conf" has "$r" 'TOPSECRET-MARKER'
r=$(cmd kit "$CID" "$H/Cloud/Work/kit.txt" {})
r=$(cmd state)

# the account off: its encrypted folder goes with it, and comes back with it
r=$(cmd off "$ID" force)
r=$(cmd wait "\"offReason\":\"parentOff\"" 20)
check "turning the account off turns its encrypted folder off (parentOff)" has "$r" '"ok"'
sleep 1
check "both unmounted" sh -c "! grep -q ' $H/Cloud/Private ' /proc/self/mounts && ! grep -q ' $H/Cloud/Work ' /proc/self/mounts"
# a copy of the encrypted folder whose record doesn't read: it is saved apart, as it is readable there (cloud/vfsrescue.c)
VC=$H/.cache/lordos/cloud; mkdir -p "$VC/vfs/$CID" "$VC/vfsMeta/$CID"; printf 'NOT UP YET' >"$VC/vfs/$CID/diary.txt"
r=$(cmd on "$ID")
r=$(cmd wait '"name":"Private"' 5)
sleep 6
r=$(cmd state)
check "on again: the encrypted folder comes back mounted" sh -c "grep -q ' $H/Cloud/Private fuse.rclone ' /proc/self/mounts && grep -q TOPSECRET '$H/Cloud/Private/Taxes 2026/secret-note.txt'"
REC=$(find "$H/Recovered Files" -type f -name diary.txt)
check "what was recovered from it is in Encrypted folders, for the person only" sh -c 'case "$1" in "$2/Recovered Files/Encrypted folders/Private/"*) [ "$(cat "$1")" = "NOT UP YET" ] && [ "$(stat -c %a "$2/Recovered Files")" = 700 ];; *) exit 1;; esac' x "$REC" "$H"
check "and the state says so, for the notice" has "$(cmd state)" '"encrypted":1'

# removing the account names its encrypted folders first
r=$(cmd remove "$ID")
check "removing the account: hasEncrypted with the folder's name" sh -c 'case "$1" in *"\"error\":\"hasEncrypted\""*"\"Private\""*) exit 0;; esac; exit 1' x "$r"
r=$(cmd removeall "$ID")
check "removed with its encrypted folder" has "$r" '"ok":true'
r=$(cmd wait '"accounts":[]' 20)
check "no account left" has "$r" '"ok"'
r=$(cmd secret "$CID")
check "the encrypted folder's keyring item removed" test "$r" = "null"
check "nothing deleted on the server" sh -c "[ -n \"\$(find '$S/Encrypted' -type f | head -1)\" ] && [ -e '$S/Docs/plain.txt' ]"

# the same folder opened again (another computer): it asks for its key; the kit's passphrase and salt open it
r=$(cmd add webdav Work2 "{\"url\":\"http://127.0.0.1:$PORT\",\"user\":\"dav\",\"pass\":\"davpass\"}")
ID2=$(idof "$r")
r=$(cmd wait '"mounted":true' 30)
r=$(cmd cryptdraft "$ID2" Encrypted {})
check "an encrypted folder already: cloud.cryptExisting" has "$r" 'cloud.cryptExisting'
r=$(cmd cryptdraft "$ID2" Encrypted "{\"passphrase\":\"$KEY\",\"salt\":\"$SALT\"}")
check "with its passphrase and salt: an existing folder" sh -c 'case "$1" in *"\"existing\":true"*"\"made\":false"*) exit 0;; esac; exit 1' x "$r"
r=$(cmd addcrypt Again)
check "an own key needs the kit or 'written down'" has "$r" 'cloud.kitFirst'
r=$(cmd addcrypt Again confirmed)
AID=$(idof "$r")
check "opened again: $AID" test -n "$AID"
sleep 3
check "its files read back" grep -q TOPSECRET "$H/Cloud/Again/Taxes 2026/secret-note.txt"

# a typed passphrase that is wrong: checked through rclone before anything is saved (phase 2)
r=$(cmd cryptdraft "$ID2" Encrypted '{"passphrase":"not the right passphrase at all"}')
r=$(cmd addcrypt Wrong confirmed)
check "a wrong typed key for an existing folder: cloud.kitWrongKey" has "$r" 'cloud.kitWrongKey'
r=$(cmd state)
check "and no account for it" sh -c 'case "$1" in *"\"name\":\"Wrong\""*) exit 1;; esac; exit 0' x "$r"
r=$(cmd cryptdrop)
r=$(cmd quit)
sleep 1

# ---- machine B: a fresh home and rclone, only the kit files (Import Encrypted Folder…, #265 phase 2) ----
HB=$T/homeB RB=$T/runB
mkdir -p "$HB" "$RB"; chmod 700 "$RB"
mkfifo "$T/inB" "$T/outB"
env -i HOME="$HB" XDG_RUNTIME_DIR="$RB" PATH=/usr/bin:/bin LORDOS_CLOUD_RCLONE="$RC" LORDOS_ASSETS="$ASSETS" "$B/cloud-harness" <"$T/inB" >"$T/outB" 2>>"$T/harnessB.log" &
HP=$!
exec 3>"$T/inB" 4<"$T/outB"
H=$HB
r=$(cmd providers)
cp "$T/kit.txt" "$HB/kit.txt"
r=$(cmd kitload "$HB/kit.txt")
check "B: a kit with no account of its kind yet: cloud.kitNoAccount" has "$r" 'cloud.kitNoAccount'
r=$(cmd add webdav Home "{\"url\":\"http://127.0.0.1:$PORT\",\"user\":\"dav\",\"pass\":\"davpass\"}")
BID=$(idof "$r")
r=$(cmd wait '"mounted":true' 30)
check "B: its own account $BID" test -n "$BID"
r=$(cmd kitload "$HB/kit.txt")
check "B: the kit read: its folder, options and the account it can go in, never the key" sh -c 'case "$1" in *"\"ok\":true"*"\"accounts\":[\"$2\"]"*"\"folder\":\"Encrypted\""*"\"kind\":\"webdav\""*"\"name\":\"Private\""*) case "$1" in *assword*|*"$3"*) exit 1;; esac; exit 0;; esac; exit 1' x "$r" "$BID" "$KEY"
r=$(cmd import "$BID" Private)
KID=$(idof "$r")
check "B: imported: $KID" test -n "$KID"
sleep 3
check "B: machine A's files read back" grep -q TOPSECRET "$HB/Cloud/Private/Taxes 2026/secret-note.txt"
check "B: the key only in the keyring item, no file of ~/.config/lordos/cloud has it" sh -c "! grep -rq -- '$KEY' '$HB/.config/lordos/cloud'"
r=$(cmd secret "$KID")
check "B: the keyring item has the key, obscured by rclone" sh -c 'case "$1" in *"\"password\":"*) case "$1" in *"$2"*) exit 1;; esac; exit 0;; esac; exit 1' x "$r" "$KEY"
r=$(cmd kitdelete)
check "B: the kit file deleted on request" sh -c "[ ! -e '$HB/kit.txt' ]"
r=$(cmd kitdelete)
check "B: a second delete names nothing" has "$r" 'cloud.kitGone'

# the later kit's rclone.conf section (obscured key only) opens it too
cp "$T/kit2.txt" "$HB/kit2.txt"
r=$(cmd kitload "$HB/kit2.txt")
check "B: a kit with only rclone.conf's section read" has "$r" '"ok":true'
r=$(cmd import "$BID" FromSection)
check "B: imported from the obscured section" sh -c 'case "$1" in *"\"id\":"*) exit 0;; esac; exit 1' x "$r"
sleep 3
check "B: its files read back" grep -q TOPSECRET "$HB/Cloud/FromSection/Taxes 2026/secret-note.txt"

# a wrong key in a kit: refused through rclone, nothing saved
NEWKEY=$(printf '%s' "$KEY" | sed 's/^./Z/; s/-\(.\)/-Q/')
sed "s/password='[^']*'/password='$NEWKEY'/" "$T/kit.txt" >"$HB/wrong.txt"
r=$(cmd kitload "$HB/wrong.txt")
r=$(cmd import "$BID" WrongKey)
check "B: a kit with a wrong key: cloud.kitWrongKey" has "$r" 'cloud.kitWrongKey'
r=$(cmd state)
check "B: no account and no keyring item for it" sh -c 'case "$1" in *"\"name\":\"WrongKey\""*) exit 1;; esac; exit 0' x "$r"
check "B: no folder for it" test ! -e "$HB/Cloud/WrongKey"

# hostile kits are refused, never run
printf 'LordOS Cloud \342\200\224 x: "X"\n  rclone config create lordos-crypt crypt remote=provider:E$(touch %s/pwned) filename_encryption=standard password=x --obscure\n' "$T" >"$HB/evil.txt"
r=$(cmd kitload "$HB/evil.txt")
check "B: a kit with \$( ) outside quotes: cloud.kitBad, nothing run" sh -c "case \"\$1\" in *cloud.kitBad*) [ ! -e '$T/pwned' ];; *) exit 1;; esac" x "$r"
head -c 20000 /dev/zero | tr '\0' 'a' >"$HB/huge.txt"
r=$(cmd kitload "$HB/huge.txt")
check "B: a kit over 16 KB: cloud.kitTooBig" has "$r" 'cloud.kitTooBig'
sed 's/provider: webdav/provider: s3/' "$T/kit.txt" >"$HB/other.txt"
r=$(cmd kitload "$HB/other.txt")
check "B: a kit of another kind of account: cloud.kitNoAccount" has "$r" 'cloud.kitNoAccount'

r=$(cmd quit)
echo "== cloud crypt integration: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
