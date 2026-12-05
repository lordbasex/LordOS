#!/bin/bash
# lab.sh ROW_REGEX [shot]: "Label with Alma" on the row matching, prints the proposal, cancels
q=$(dirname "$0")/q.sh
$q m1 tree | grep -qE "$1" || { echo "ROW NOT VISIBLE: $1"; exit 1; }
$q m1 rclicktext "$1" >/dev/null; sleep 1
$q m1 clicktext 'menuitem "Labels ›"' >/dev/null; sleep 1
$q m1 clicktext 'menuitem "✦ Label with Alma"' >/dev/null
t0=$(date +%s)
for i in $(seq 1 60); do sleep 2; T=$($q m1 tree | sed -n '/clickable "✦ Label with Alma/,/^clickable "LordOS/p'); echo "$T" | grep -q 'working\|Working\|…"' || break; done
echo "== $1 ($(( $(date +%s) - t0 )) s)"; echo "$T" | grep "text\|button" | cut -c1-160
[ -n "$2" ] && $q m1 shot "$2" >/dev/null
R=$(echo "$T" | grep 'button "Cancel"' | grep -o 'ref_[0-9]*'); [ -n "$R" ] && $q m1 clickref $R >/dev/null
sleep 1
