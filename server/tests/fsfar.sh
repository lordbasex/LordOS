#!/bin/sh
# fsfar.sh — build/fsfar-test on a share that stops answering (build/stuckfs), with a home folder of its own. Run from server/.
# The process has to end by itself too, with the share still asleep: more than 110 s is a failure.
set -u
d=$(mktemp -d "${TMPDIR:-/tmp}/fsfar.XXXXXX") || exit 1
mkdir -p "$d/share/sub" "$d/home"
printf 'hello' > "$d/share/a.txt"; printf 'b' > "$d/share/b.txt"; printf 'v' > "$d/share/v.kdbx"; printf 'o' > "$d/share/sub/old.kdbx"
printf 'keep me' > "$d/share/kept1.txt"; printf 'keep me' > "$d/share/kept2.txt"
HOME="$d/home" timeout -k 5 110 ./build/stuckfs "$d/share" "My Share" "$d/asleep" -- ./build/fsfar-test "$d/asleep"
r=$?
rm -f "$d/asleep"
printf 'keep me' > "$d/share/kept2.txt"
if [ $r = 0 ]; then HOME="$d/home" timeout -k 5 60 ./build/stuckfs "$d/share" "My Share" "$d/asleep" -- ./build/broker-restrict-test far "$d/asleep"; r=$?; fi
rm -f "$d/asleep" "$d"/share/sub/* "$d"/share/*.* "$d"/share/.lordos* "$d"/home/*.txt "$d/home/link"
find "$d" -depth -type d -exec rmdir {} + 2>/dev/null
exit $r
