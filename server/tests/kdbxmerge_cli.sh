#!/bin/sh
# kdbxmerge_cli.sh — LordOS and another program change the same .kdbx, and LordOS joins them (src/vault/kdbxmap.c). Run from
# server/ by tests/run_suites.sh, or by hand: sh tests/kdbxmerge_cli.sh [path of kdbxmerge-test]. Only files it makes, in a
# temporary folder. pykeepass is used too if it is there. Exit 77: keepassxc-cli isn't installed.
TOOL=${1:-build/kdbxmerge-test}
command -v keepassxc-cli >/dev/null 2>&1 || { echo "skipped: needs keepassxc-cli"; exit 77; }
[ -x "$TOOL" ] || { echo "no $TOOL"; exit 1; }
TOOL=$(realpath "$TOOL")
T=$(mktemp -d "${TMPDIR:-/tmp}/kdbxmerge-cli.XXXXXX") || exit 1
trap 'find "$T" -mindepth 1 -delete; rmdir "$T"' EXIT
trap 'exit 130' INT TERM
cd "$T" || exit 1
export QT_QPA_PLATFORM=offscreen LC_ALL=C.UTF-8 HOME="$T"
PW='test pass'
n=0 bad=0
is() { n=$((n + 1)); if [ "$2" = "$3" ]; then :; else bad=$((bad + 1)); printf 'FAILED %s\n  got:    %s\n  wanted: %s\n' "$1" "$2" "$3"; fi; }
yes() { n=$((n + 1)); w=$1; shift; if "$@" >out 2>&1; then :; else bad=$((bad + 1)); printf 'FAILED %s\n' "$w"; tail -5 out; fi; }
cli() { c=$1; shift; printf '%s\n' "$PW" | keepassxc-cli "$c" -q "$@"; }
pass() { cli show -s -a Password "$1" "$2" 2>/dev/null; }
setpass() { printf '%s\n%s\n' "$PW" "$3" | keepassxc-cli edit -q -p "$1" "$2"; }
all() { cli export "$1" 2>/dev/null; }
path() { cli ls -R -f "$1" 2>/dev/null | grep "$2\$" | head -1; }
nothing() { is "$1: nothing to ask or to change" "$("$TOOL" file merge last.kdbx "$2" "$3" out.kdbx "$PW")" "asked 0 added 0 changed 0 deleted 0"; }

echo "keepassxc-cli $(keepassxc-cli --version)"
yes "make" "$TOOL" file make last.kdbx "$PW"
A=$(path last.kdbx 'item 1') B=$(path last.kdbx 'item 2')
is "the two items" "${A:+a}${B:+b}" ab
yes "ours, edited" "$TOOL" file edit last.kdbx ours.kdbx "$PW" 1 ours-1

# 1. saved there with nothing of the person's changed: no question
cp last.kdbx same.kdbx
yes "a group made" cli mkdir same.kdbx Temporary
yes "and taken away" cli rmdir same.kdbx Temporary
is "really saved" "$(cmp -s last.kdbx same.kdbx; echo $?)" 1
nothing "saved by the other program" last.kdbx same.kdbx
is "with ours edited" "$("$TOOL" file merge last.kdbx ours.kdbx same.kdbx out.kdbx "$PW" | cut -d' ' -f1,2)" "asked 0"
is "ours is there" "$(pass out.kdbx "$A")" ours-1

# 2. each side another item: both, and no question
cp last.kdbx t.kdbx
yes "edit two there" setpass t.kdbx "$B" theirs-2
is "different items" "$("$TOOL" file merge last.kdbx ours.kdbx t.kdbx out.kdbx "$PW" | cut -d' ' -f1,2)" "asked 0"
is "ours" "$(pass out.kdbx "$A")" ours-1
is "theirs" "$(pass out.kdbx "$B")" theirs-2

# 3. the same item: one question, and the other version in its past
cp last.kdbx t.kdbx
yes "edit one there" setpass t.kdbx "$A" theirs-1
is "the same item" "$("$TOOL" file merge last.kdbx ours.kdbx t.kdbx out.kdbx "$PW" | cut -d' ' -f1,2)" "asked 1"
is "both are in the file" "$(all out.kdbx | grep -c '>ours-1<\|>theirs-1<')" 2
cp out.kdbx again.kdbx
yes "it saves the result" cli mkdir again.kdbx Temporary
is "and nothing of it is lost" "$(all again.kdbx | grep -c '>ours-1<\|>theirs-1<')" 2

# 4. a new one there, and one sent to the bin there that we were changing
cp last.kdbx t.kdbx
yes "add there" cli add -u new t.kdbx Fresh
yes "one to the bin there" cli rm t.kdbx "$A"
is "binned there, changed here" "$("$TOOL" file merge last.kdbx ours.kdbx t.kdbx out.kdbx "$PW" | cut -d' ' -f1-4)" "asked 1 added 1"
is "ours is somewhere" "$(all out.kdbx | grep -c '>ours-1<')" 1
is "in the category it was in" "$(cli ls -R -f out.kdbx | grep 'item 1$')" "$A"
is "the new one too" "$(cli ls -R -f out.kdbx | grep -c 'Fresh$')" 1

# 5. the merge has to make a group: the general category (ours was binned there), and the bin (deleted for good there, by who had no mark
#    of what we changed). The other program opens, lists and saves both
cp last.kdbx t.kdbx
yes "its category to the bin there" cli rmdir t.kdbx "$(dirname "$A")"
is "its category binned" "$("$TOOL" file merge last.kdbx ours.kdbx t.kdbx out.kdbx "$PW" | cut -d' ' -f1)" asked
is "it is out of the bin" "$(cli ls -R -f out.kdbx | grep 'item 1$' | grep -vc '^Recycle')" 1
is "with what we typed" "$(pass out.kdbx "$(path out.kdbx 'item 1')")" ours-1
yes "saved there" cli mkdir out.kdbx Temporary
yes "make with no bin" "$TOOL" file make nobin.kdbx "$PW" nobin
is "no bin yet" "$(cli ls -R -f nobin.kdbx | grep -c Recycle)" 0
yes "deleted for good there" "$TOOL" file edit nobin.kdbx t.kdbx "$PW" 1 ""
yes "ours, saved" "$TOOL" file edit nobin.kdbx o1.kdbx "$PW" 1 ours-2
yes "and edited by the other program" setpass o1.kdbx "$A" theirs-3
is "the bin made by the merge" "$("$TOOL" file merge o1.kdbx o1.kdbx t.kdbx out.kdbx "$PW" | cut -d' ' -f1)" asked
is "with it inside" "$(cli ls -R -f out.kdbx | grep -c '^Recycle.*item 1$\|^Trash.*item 1$')" 1
is "nothing of it is lost" "$(all out.kdbx | grep -c '>theirs-3<')" 1
yes "saved there too" cli mkdir out.kdbx Temporary

# 6. pykeepass opens and saves it
if python3 -c 'import pykeepass' 2>/dev/null; then
    cp last.kdbx p.kdbx
    yes "pykeepass saves it" python3 -c 'import sys, pykeepass; pykeepass.PyKeePass(sys.argv[1], password=sys.argv[2]).save()' p.kdbx "$PW"
    nothing "saved by pykeepass" last.kdbx p.kdbx
    yes "pykeepass changes one" python3 -c 'import sys, pykeepass
k = pykeepass.PyKeePass(sys.argv[1], password=sys.argv[2])
e = [x for x in k.entries if x.title == "item 2"][0]
e.save_history(); e.password = "py-2"; e.touch(modify=True); k.save()' p.kdbx "$PW"
    is "joined" "$("$TOOL" file merge last.kdbx ours.kdbx p.kdbx out.kdbx "$PW" | cut -d' ' -f1,2)" "asked 0"
    yes "pykeepass reads the result" python3 -c 'import sys, pykeepass
k = pykeepass.PyKeePass(sys.argv[1], password=sys.argv[2])
assert sorted(x.password for x in k.entries if x.title in ("item 1", "item 2")) == ["ours-1", "py-2"]' out.kdbx "$PW"
else echo "without pykeepass"; fi
printf 'kdbxmerge-cli: %d/%d\n' $((n - bad)) $n
[ $bad -eq 0 ]
