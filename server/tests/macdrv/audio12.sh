#!/bin/sh
# audio12.sh <VM folder> <data folder> [phase ...] — lordos-mac-audio12 on the throwaway VM (vm.sh make <VM folder> first).
# The data folder has lordos-mac-audio12.deb, attack (fakecs4208/attack.c, static), fakecs4208-<kernel>.ko for each kernel
# (fakecs4208/) and, for "newkernel", kernel/*.deb with a newer Debian kernel and its headers. "before" goes first, on a
# fresh disk: it writes down what other computers do without the package. Ends with an error when any check failed.
# docs/MAC-DRIVERS.md.
set -eu
H=$(cd "$(dirname "$0")" && pwd)
VM=${1:?which VM folder?} DATA=${2:?which data folder?}
shift 2
[ $# -gt 0 ] || set -- before other-before install pc other mac8 mac9 mac10 control desktop broken newkernel pc-7.3 other-7.3 mac8-7.3 mac9-7.3 mac10-7.3 control-7.3 desktop-7.3 remove other-before-7.3
fails=0
PATH=$PATH:/usr/sbin
for p in "$@"; do
    case "$p" in *-7.3) K=7.3 ;; *) K=6.12 ;; esac
    case "$p" in mac8* | desktop* | control*) DMI=MacBook8,1 ;; mac9*) DMI=MacBook9,1 ;; mac10*) DMI=MacBook10,1 ;; other*) DMI=MacBookPro11,2 ;; *) DMI=PC ;; esac
    R=$(debugfs -R 'ls -p /boot' "$VM/disk.img" 2>/dev/null | cut -d/ -f6 | sed -n "s/^vmlinuz-\($K\..*\)/\1/p" | sort -V | tail -1)
    echo "== $p, $DMI, $R"
    echo "${p%-7.3}" > "$DATA/phase"
    cp "$H/audio12-guest.sh" "$DATA/run.sh"
    out=$VM/$p.log
    sh "$H/vm.sh" run "$VM" "$DATA" "$DMI" "$R" > "$out" 2>&1 || true
    tr -d '\r' < "$out" | grep -E '^(ok|FAIL) |^-- ' || true
    n=$(tr -d '\r' < "$out" | grep -c '^FAIL ' || true)
    fails=$((fails + n))
    case "$p" in mac*)	# said by the imitation, after the guest's script has ended
        if grep -q 'turning off, amplifiers on' "$out" && grep -q 'amplifiers off while the computer turns off' "$out"; then echo "ok   turning off while it plays: amplifiers off"
        else echo "FAIL $p: the amplifiers were not turned off with the computer"; fails=$((fails + 1)); fi ;;
    esac
    grep -q VM-END "$out" || { echo "FAIL $p: the VM did not get to the end ($out)"; fails=$((fails + 1)); }
done
echo "== $fails failed"
[ "$fails" = 0 ]
