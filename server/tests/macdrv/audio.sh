#!/bin/sh
# audio.sh <VM folder> <data folder> [phase ...] — lordos-mac-audio on the throwaway VM (vm.sh make <VM folder> first).
# The data folder has lordos-mac-audio.deb, lordos-mac-audio-next.deb (the same with a higher version), fakehda-<kernel>.ko
# for each kernel (fakehda/) and, for "newkernel", kernel/*.deb: a newer Debian kernel, its headers, and what they need
# that the disk doesn't have (the VM downloads nothing). The phases are below, in order; the "7.3" ones need newkernel.
# It is heavy on the disk: a VM folder in /dev/shm is much faster. Ends with an error when any check failed.
# docs/MAC-DRIVERS.md.
set -eu
H=$(cd "$(dirname "$0")" && pwd)
VM=${1:?which VM folder?} DATA=${2:?which data folder?}
shift 2
[ $# -gt 0 ] || set -- install pc mac control broken skipped newkernel upgrade pc-7.3 mac-7.3 remove
fails=0 LIMIT=${VM_TIMEOUT:-900}
for p in "$@"; do
    case "$p" in *-7.3) K=7.3 ;; *) K=6.12 ;; esac
    case "$p" in mac* | control | skipped) DMI=MacBookPro14,3 ;; *) DMI=PC ;; esac
    PATH=$PATH:/usr/sbin
    R=$(ls "$VM" | sed -n "s/^vmlinuz-\($K\..*\)/\1/p" | sort -V | tail -1)
    [ -n "$R" ] || R=$(debugfs -R 'ls -p /boot' "$VM/disk.img" 2>/dev/null | cut -d/ -f6 | sed -n "s/^vmlinuz-\($K\..*\)/\1/p" | sort -V | tail -1)
    echo "== $p, $DMI, $R"
    echo "${p%-7.3}" > "$DATA/phase"
    echo "0x106b3900 0x106b3300 0x106b3600 0x106b1000 0x106b0f00 0x106b0e00 0x10138409" > "$DATA/ssids"
    cp "$H/audio-guest.sh" "$DATA/run.sh"
    out=$VM/$p.log
    [ "$p" = control ] && export VM_TIMEOUT="${CONTROL_TIMEOUT:-600}" || export VM_TIMEOUT="$LIMIT"	# "control" may hang: less is waited for it
    sh "$H/vm.sh" run "$VM" "$DATA" "$DMI" "$R" > "$out" 2>&1 || true
    tr -d '\r' < "$out" | grep -E '^(ok|FAIL) |^-- ' || true
    n=$(tr -d '\r' < "$out" | grep -c '^FAIL ' || true)
    fails=$((fails + n))
    grep -q VM-END "$out" || { echo "FAIL $p: the VM did not get to the end ($out)"; fails=$((fails + 1)); }
done
echo "== $fails failed"
[ "$fails" = 0 ]
