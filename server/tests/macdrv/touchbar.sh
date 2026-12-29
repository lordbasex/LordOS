#!/bin/sh
# touchbar.sh <VM folder> <data folder> [phase ...] — lordos-mac-touchbar on the throwaway VM (vm.sh make first).
# The data folder has lordos-mac-touchbar.deb, lordos-mac-touchbar-next.deb (the same with a higher version), t1test
# (faket1/t1test.c, gcc -static), faket1-<kernel>.ko for each kernel (faket1/) and, for "broken", kernel/*.deb with a
# newer Debian kernel and its headers. Phases, in order: see below; "boot" and the "7.3" ones need "broken". Ends with an
# error when any check failed. docs/MAC-DRIVERS.md.
set -eu
H=$(cd "$(dirname "$0")" && pwd)
VM=${1:?which VM folder?} DATA=${2:?which data folder?}
shift 2
[ $# -gt 0 ] || set -- install pc othermac mac driver usbmuxd broken boot-7.3 upgrade pc-7.3 mac-7.3 driver-7.3 remove removed
fails=0
PATH=$PATH:/usr/sbin
for p in "$@"; do
    case "$p" in *-7.3) K=7.3 ;; *) K=6.12 ;; esac
    case "$p" in pc*) DMI=PC ;; othermac*) DMI=MacBookPro14,1 ;; *) DMI=MacBookPro14,3 ;; esac
    R=$(debugfs -R 'ls -p /boot' "$VM/disk.img" 2>/dev/null | cut -d/ -f6 | sed -n "s/^vmlinuz-\($K\..*\)/\1/p" | sort -V | tail -1)
    echo "== $p, $DMI, $R"
    echo "${p%-7.3}" > "$DATA/phase"
    cp "$H/touchbar-guest.sh" "$DATA/run.sh"
    out=$VM/$p.log
    sh "$H/vm.sh" run "$VM" "$DATA" "$DMI" "$R" > "$out" 2>&1 || true
    tr -d '\r\0' < "$out" | grep -aE '^(ok|FAIL) |^-- |^     ' || true
    n=$(tr -d '\r\0' < "$out" | grep -ac '^FAIL ' || true)
    fails=$((fails + n))
    grep -aq VM-END "$out" || { echo "FAIL $p: the VM did not get to the end ($out)"; fails=$((fails + 1)); }
done
echo "== $fails failed"
[ "$fails" = 0 ]
