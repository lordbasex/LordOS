#!/bin/sh
# kdbxw_cli.sh — LordOS's KDBX writer (src/vault/kdbxw.c) and KeePassXC on each other's files. Run from server/ by
# tests/run_suites.sh, or by hand: sh tests/kdbxw_cli.sh [path of kdbxw-tool]. Only files it makes, in a temporary folder.
# Exit 77: keepassxc-cli isn't installed.
TOOL=${1:-build/kdbxw-tool}
command -v keepassxc-cli >/dev/null 2>&1 || { echo "skipped: needs keepassxc-cli"; exit 77; }
[ -x "$TOOL" ] || { echo "no $TOOL"; exit 1; }
TOOL=$(realpath "$TOOL")
T=$(mktemp -d "${TMPDIR:-/tmp}/kdbxw-cli.XXXXXX") || exit 1
trap 'find "$T" -mindepth 1 -delete; rmdir "$T"' EXIT
trap 'exit 130' INT TERM
cd "$T" || exit 1
export QT_QPA_PLATFORM=offscreen LC_ALL=C.UTF-8 HOME="$T"
PW='test ñ pass'
n=0 bad=0
is() { n=$((n + 1)); if [ "$2" = "$3" ]; then :; else bad=$((bad + 1)); printf 'FAILED %s\n  got:    %s\n  wanted: %s\n' "$1" "$2" "$3"; fi; }
yes() { n=$((n + 1)); w=$1; shift; if "$@" >out 2>&1; then :; else bad=$((bad + 1)); printf 'FAILED %s\n' "$w"; tail -5 out; fi; }
cli() { c=$1; shift; printf '%s\n' "$PW" | keepassxc-cli "$c" -q $KF "$@"; }
# the plain XML, without the date KeePassXC puts on every export
xml() { cli export "$1" 2>/dev/null | grep -v '_LAST_MODIFIED<\| GMT</Value>' | sort | md5sum; }
get() { cli show -s -a "$2" "$1" "$3"; }

echo "keepassxc-cli $(keepassxc-cli --version)"

# 1. our files, opened by KeePassXC: every cipher, KDF and compression, with and without a key file
head -c 64 /dev/urandom >key.bin
for c in aes chacha twofish; do for z in gzip plain; do for k in aes argon2d argon2id; do for kf in '' key.bin; do
    f=o-$c-$z-$k-${kf:-nokey}.kdbx
    KF=${kf:+-k $kf}
    yes "make $f" "$TOOL" make "$f" "$PW" $c $z $k $kf
    is "$f password" "$(get "$f" Password Internet/Bank)" 'p<&>"'"' ñ 🔑"
done; done; done; done
KF=
f=o-chacha-gzip-argon2id-nokey.kdbx
is "groups" "$(cli ls -R -f "$f" | sort | tr '\n' '|')" "Cards/|Cards/Visa|Internet/|Internet/Bank|Internet/Clientes ñ/|Internet/Clientes ñ/Passkey|Recycle Bin/|Recycle Bin/Thrown away|Servers/|Servers/Server|Wi-Fi/|Wi-Fi/Home|"
is "notes" "$(get $f Notes Internet/Bank)" 'first line
second <line> & "more"'
is "url" "$(get $f URL Internet/Bank)" 'https://bank.example/?a=1&b=2'
is "tags" "$(get $f Tags Internet/Bank | tr ';' ',')" 'two words,work'
is "card number" "$(get $f 'Card number' Cards/Visa)" 4111111111111111
is "cardholder" "$(get $f Cardholder Cards/Visa)" 'Ana Pérez'
is "Wi-Fi" "$(get $f 'Network name' Wi-Fi/Home)" Casa
is "private key" "$(get $f 'Private key' Servers/Server)" "$(printf -- '-----BEGIN TEST KEY-----\nabc\n-----END TEST KEY-----\n')"
S='otpauth://totp/bank:ana?secret=JBSWY3DPEHPK3PXP&period=30&digits=6&issuer=bank'
a=$("$TOOL" totp "$S"); b=$(cli show -t $f Internet/Bank); c=$("$TOOL" totp "$S")
[ "$a" = "$b" ] || a=$c                                     # the period ended in between
is "one-time code" "$b" "$a"
yes "attachment" cli attachment-export $f Internet/Bank scan.txt scan.out
is "attachment" "$(cat scan.out)" 'attached text'
yes "binary attachment" cli attachment-export $f Servers/Server id_test bin.out
is "binary attachment" "$(od -An -tx1 bin.out | tr -d ' \n')" 000102ff
cli show --all $f Cards/Visa >all.out 2>&1
is "hidden fields are hidden" "$(grep -c PROTECTED all.out)" 2

# 1b. saved with the salt it had, as a file with a security key's answer in its key is (docs/PASSWORDS-COMPAT.md 3): twice, and after a save of KeePassXC's
s0=$("$TOOL" salt $f)
yes "same salt" "$TOOL" again $f same1.kdbx "$PW" - -
yes "same salt, twice" "$TOOL" again same1.kdbx same2.kdbx "$PW" - -
is "the salt" "$("$TOOL" salt same2.kdbx)" "$s0"
is "same salt, opened" "$(get same2.kdbx URL Internet/Bank)" 'https://bank.example/?a=1&b=2'
yes "add" cli add -u new same2.kdbx Internet/Fresh
yes "same salt, after KeePassXC" "$TOOL" again same2.kdbx same3.kdbx "$PW" - -
is "same salt, after KeePassXC, opened" "$(get same3.kdbx UserName Internet/Fresh)" new

# 2. changed by KeePassXC, opened by us: what we keep in it is still there
cp $f k.kdbx
yes "edit" cli edit -u bob k.kdbx Internet/Bank
yes "mv" cli mv k.kdbx Cards/Visa Wi-Fi
yes "add" cli add -u new k.kdbx Internet/Fresh
yes "rm" cli rm k.kdbx Wi-Fi/Home
"$TOOL" dump $f "$PW" >before; "$TOOL" dump k.kdbx "$PW" >after || bad=$((bad + 1))
[ -n "$KDBXW_KEEP" ] && cp before after $f k.kdbx "$KDBXW_KEEP"
for want in 'LordOS_Settings\]/Value = ' 'Group\[Internet\]/CustomData/Item\[LordOS_Category\]/Value = "internet"' \
    'Group\[Internet\]/Entry\[Bank\]/CustomData/Item\[LordOS_Item\]/Value = ' 'Group\[Wi-Fi\]/Entry\[Visa\]/CustomData/Item\[LordOS_Item\]/Value = ' \
    'Entry\[Bank\]/String\[UserName\]/Value = "bob"' 'Entry\[Bank\]/History/Entry\[Bank\]/String\[UserName\]/Value = "ana@example.com"' \
    'Entry\[Bank\]/Binary\[scan.txt\]/Value = 14 bytes' 'Entry\[Passkey\]/String\[KPEX_PASSKEY_USERNAME\]' 'Entry\[Visa\]/PreviousParentGroup' \
    'Entry\[Fresh\]' 'Group\[Recycle Bin\]/Entry\[Home\]' '^header 12 = .*4c6f72644f535f536c6f7473'; do
    yes "after KeePassXC: $want" grep -q "$want" after
done
yes "copied by us" "$TOOL" copy k.kdbx k1.kdbx "$PW"
is "exports the same" "$(xml k1.kdbx)" "$(xml k.kdbx)"
yes "written back by us" "$TOOL" edit k.kdbx k2.kdbx "$PW"
is "both changes" "$(get k2.kdbx UserName Internet/Bank) $(get k2.kdbx Edited Internet/Bank)" 'bob by LordOS'

# 3. files made by KeePassXC, rewritten by us, opened by KeePassXC again. It makes 3.1 files, and
# turns them into 4.1 when they need it, as when something goes to the recycle bin
printf 'some bytes' >at.bin
for v in 3 4; do
    x=x$v.kdbx y=y$v.kdbx
    printf '%s\n%s\n' "$PW" "$PW" | keepassxc-cli db-create -q -p -t 100 $x >/dev/null 2>&1
    [ $v = 4 ] && { cli add $x tmp; cli rm $x tmp; } >/dev/null 2>&1
    is "$x is version $v" "$(od -An -tu1 -j10 -N1 $x | tr -d ' ')" $v
    yes "$x group" cli mkdir $x 'A & B'
    yes "$x add" cli add -u ana --url https://e.com --notes 'n1' -g $x 'A & B/one'
    yes "$x attach" cli attachment-import $x 'A & B/one' at.bin at.bin
    yes "$x edit" cli edit -u ana2 $x 'A & B/one'
    p=$(get $x Password 'A & B/one')
    yes "$x copy" "$TOOL" copy $x $y "$PW"
    "$TOOL" dump $x "$PW" | grep -v '^cipher' >dx; "$TOOL" dump $y "$PW" | grep -v '^cipher' >dy
    yes "$x nothing lost" cmp dx dy
    is "$x password after" "$(get $y Password 'A & B/one')" "$p"
    [ $v = 4 ] && is "$x exports the same" "$(xml $y)" "$(xml $x)"
    yes "$x attachment after" cli attachment-export $y 'A & B/one' at.bin at.out
    yes "$x same attachment" cmp at.bin at.out
    yes "$x edited by us" "$TOOL" edit $x z$v.kdbx "$PW"
    is "$x edited by us" "$(get z$v.kdbx Edited 'A & B/one')" 'by LordOS'
done
# 4. merged by KeePassXC: our change wins in the copy that lacks it, and the other version goes to its history
cp x4.kdbx m.kdbx
printf '%s\n' "$PW" | keepassxc-cli merge -q -s m.kdbx z4.kdbx >out 2>&1 || { bad=$((bad + 1)); cat out; }
is "merged" "$(get m.kdbx Edited 'A & B/one')" 'by LordOS'
# 5. a damaged file is refused
head -c 900 y4.kdbx >cut.kdbx
if cli ls cut.kdbx >out 2>&1; then is "truncated" opened refused; else is "truncated" refused refused; fi

echo "kdbxw-cli: $((n - bad))/$n"
[ $bad = 0 ]
