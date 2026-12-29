#!/bin/sh
# vault_upgrade.sh OLD_TREE [WORK_DIR] — today's vault, .kdbx and .lvault, made by a version there is (a git worktree of its tag:
# `git worktree add --detach DIR v0.8.10.5-beta`), then opened by this one, a second vault added, opened by the old one again and
# by this one: not a byte of its file changes and everything in it reads the same (docs/PASSWORDS-VAULTS.md 9 and 12).
# Not part of `make test`: it needs the other tree. From server/, after `make build/lord-vault`.
OLD=$(cd "${1:?usage: tests/vault_upgrade.sh OLD_TREE [WORK_DIR]}/server" && pwd) || exit 2
W=$(mktemp -d "${2:-/var/tmp}/vault-upgrade.XXXXXX") || exit 1
trap 'rm -rf "$W"' EXIT
fails=0
say() { if [ "$1" = 0 ]; then echo "  ok: $2"; else echo "  FAIL: $2"; fails=$((fails + 1)); fi; }
CC="cc -D_GNU_SOURCE -Isrc -Ibuild/gen -O2 -g -std=c11 -include stdio.h -include stdlib.h -include limits.h"
S="src/vault/vclient.c src/vault/vplace.c src/vault/vwire.c src/vault/fidodev.c src/fsops.c src/sec/json.c src/pkg/crypto.c"
mkdir -p "$W/old" "$W/new" "$W/other"
[ -x "$OLD/build/lord-vault" ] || nice make -C "$OLD" build/lord-vault >/dev/null || exit 1
cp "$OLD/build/lord-vault" "$W/old/" && cp build/lord-vault "$W/new/" || exit 1
HERE=$PWD
(cd "$OLD" && $CC -o "$W/old/up" "$HERE/tests/vault_upgrade.c" $S -lpthread) && $CC -Wall -Wextra -DNEW -o "$W/new/up" tests/vault_upgrade.c $S src/vault/vlist.c -lpthread || exit 1
for kind in kdbx lvault; do
    H="$W/$kind"; mkdir -p "$H"
    echo "$kind:"
    "$W/old/up" make "$H" $kind; say $? "made by the old version"
    if [ $kind = kdbx ]; then F="$H/Passwords/Passwords.kdbx"; else F=$(find "$H/.local/share/lordos/vault" -name '*.lvault' ! -name 'login*' | head -1); fi
    [ -s "$F" ]; say $? "its file"
    first=$(sha256sum <"$F")
    "$W/old/up" open "$H" >"$W/a"; say $? "opened by the old version"
    [ "$first" = "$(sha256sum <"$F")" ]; say $? "which changes nothing in it"
    (cd "$H/.local/share/lordos/vault" && find . -type f | sort | xargs sha256sum) >"$W/fa"
    "$W/new/up" open "$H" >"$W/b"; say $? "opened by this version"
    cmp -s "$W/a" "$W/b"; say $? "everything in it reads the same"
    [ "$first" = "$(sha256sum <"$F")" ]; say $? "not a byte of the file changed"
    (cd "$H/.local/share/lordos/vault" && find . -type f ! -name lastway | sort | xargs sha256sum) >"$W/fb"
    cmp -s "$W/fa" "$W/fb"; say $? "nor of LordOS's folder: with one vault nothing else is written"
    if [ $kind = kdbx ]; then L=$(find "$H/.local/share/lordos/vault" -path '*/v-*/lastway'); [ "$(cat "$L")" = password ] && [ -s "${L%way}" ]; say $? "but the way it was opened with, beside the note of the last version, which is as it was"; fi
    "$W/new/up" more "$H" >"$W/b"; say $? "a second one added, both open"
    cmp -s "$W/a" "$W/b"; say $? "the first reads the same"
    [ "$first" = "$(sha256sum <"$F")" ]; say $? "and its file has not changed"
    work=$(sha256sum <"$H/Passwords/Work.kdbx")
    "$W/old/up" open "$H" >"$W/b"; say $? "back in the old version: the first opens"
    cmp -s "$W/a" "$W/b"; say $? "and reads the same"
    [ "$first" = "$(sha256sum <"$F")" ] && [ "$work" = "$(sha256sum <"$H/Passwords/Work.kdbx")" ]; say $? "neither file has changed"
    "$W/new/up" both "$H" >"$W/b"; say $? "and in this version again: both are in the list and open"
    cmp -s "$W/a" "$W/b" && [ "$first" = "$(sha256sum <"$F")" ] && [ "$work" = "$(sha256sum <"$H/Passwords/Work.kdbx")" ]; say $? "with nothing changed"
    "$W/old/up" edit "$H" "In the old" && "$W/new/up" edit "$H" "In the new" && "$W/old/up" open "$H" >"$W/b"; say $? "a change in each"
    grep -q "In the old" "$W/b" && grep -q "In the new" "$W/b" && grep -q Netflix "$W/b"; say $? "and both are there"
    if [ $kind = kdbx ]; then
        first=$(sha256sum <"$F")
        "$W/old/up" another "$H"; say $? "in the old one, Open Another…: the second in the place of the first"
        "$W/new/up" both "$H" >"$W/b"; say $? "in this version the first is the first again, and the second the second"
        grep -q "In the new" "$W/b" && ! grep -q There "$W/b"; say $? "each with its own"
        [ "$first" = "$(sha256sum <"$F")" ]; say $? "and the first one's file has not changed"
        "$W/old/up" open "$H" >"$W/b" && grep -q "In the new" "$W/b"; say $? "and in the old one the first is again the one that opens"
        # another file put in the place of the first (another computer's, with an identity of its own), and opened by the old version
        "$W/old/up" make "$W/other" kdbx >/dev/null; cp "$W/other/Passwords/Passwords.kdbx" "$F"
        "$W/old/up" open "$H" >"$W/b"; say $? "the first one's file is another's, and the old version opens it"
        L="$H/.local/share/lordos/vault/vaults"
        n=0
        for i in 1 2 3; do "$W/new/up" both "$H" >"$W/b" && [ "$(grep -c '^vault ' "$L")" = 2 ] && [ "$(grep '^path ' "$L" | sort -u | wc -l)" = 2 ] && n=$((n + 1)); done
        [ $n = 3 ]; say $? "in this version it is the first, once, and the second is there, at each start"
        [ ! -e "$H/.local/share/lordos/vault/vaults.bad" ]; say $? "and the list is a list"
    fi
done
# a file of another program's that the old version opened and never saved, with a change waiting: the same file, and one changed since
echo "a file that doesn't say who it is:"
PWI=lordos-prueba
for k in same changed; do
    H="$W/noid-$k"; mkdir -p "$H/Work"; N="$H/Work/Theirs.kdbx"
    "$W/old/up" make "$H" kdbx >/dev/null; say $? "made by the old version ($k)"
    cp tests/import/kx4-aes-argon2d.kdbx "$N"
    first=$(sha256sum <"$N")
    "$W/old/up" waits "$H" "$N" "$PWI"; say $? "the old version leaves a change of it waiting"
    [ "$first" = "$(sha256sum <"$N")" ]; say $? "and its file is as it was"
    if [ $k = changed ]; then K=$(ls "$H"/.local/share/lordos/vault/v-*/kept/*Theirs.kdbx); printf x >>"$K"; say $? "the version kept of it isn't what the file is now"; fi
    "$W/new/up" found "$H" "$N" "$PWI" >"$W/b"; say $? "added in this version"
    if [ $k = same ]; then grep -qx "in not asked" "$W/b"; say $? "what waited is in it"
    else grep -qx "out asked" "$W/b" && grep -qx "then in" "$W/b"; say $? "it is asked, and only then it goes in"; fi
done
# a vault used with one version and with the other stays whole
echo "in turns:"
says() { echo "$3" >"$W/want"; "$W/new/up" says "$1" $2 >"$W/b" 2>/dev/null && cmp -s "$W/b" "$W/want"; r=$?; say $r "$4"; [ $r = 0 ] || { echo "     want $(cat "$W/want")"; echo "     have $(cat "$W/b")"; }; }
start() { H="$W/lv-$1"; mkdir -p "$H/Work"; LV="$H/.local/share/lordos/vault/contrasenas.lvault"; K="$H/Work/T.kdbx"; "$W/old/up" make "$H" lvault >/dev/null 2>&1; lv=$(sha256sum <"$LV"); }
safe() { [ "$lv" = "$(sha256sum <"$LV")" ]; say $? "not a byte of the .lvault changed"; }
for list in "" list; do
    start "conv$list"
    [ -z "$list" ] || { "$W/new/up" more "$H" >/dev/null 2>&1; say $? "with a second vault in the list"; }
    "$W/old/up" convert "$H" "$K" >/dev/null 2>&1; say $? "converted there"
    "$W/new/up" says "$H" MAINPW 2>/dev/null | grep -q " own "; say $? "it opens here, with what it had"
    [ -s "$K" ]; say $? "and the new file is there"
    safe
done
start new
"$W/new/up" convert "$H" "$K" >/dev/null 2>&1; say $? "converted here"
says "$H" "MAINPW" "1 kdbx own old:made" "it is known what it was made from"
"$W/old/up" open "$H" >/dev/null 2>&1; says "$H" "MAINPW" "1 kdbx own old:made" "opening it there doesn't change that"
safe
[ $fails = 0 ] && echo "vault-upgrade: passed" || { echo "vault-upgrade: $fails failed"; exit 1; }
