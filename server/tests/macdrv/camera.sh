#!/bin/sh
# camera.sh <VM folder> <data folder> <QEMU folder> [phase ...] — lordos-mac-camera on the throwaway VM (vm.sh make first),
# with a made-up camera chip (fakecam/build.sh <QEMU folder> first: it builds a QEMU that has it).
# The data folder has lordos-mac-camera.deb, lordos-mac-camera-next.deb (the same with a higher version), camtest
# (camtest.c, gcc -static) and, for "broken", kernel/*.deb with a newer Debian kernel and its headers. There is nothing of
# Apple's: the firmware is a file of zeros. Phases, in order: see below; "boot" and the "7.3" ones need "broken". "fault"
# phases start the VM with a chip that answers wrongly on purpose (the numbers are in fakecam.c). Ends with an error when
# any check failed. docs/MAC-DRIVERS.md.
set -eu
H=$(cd "$(dirname "$0")" && pwd)
VM=${1:?which VM folder?} DATA=${2:?which data folder?} Q=$(cd "${3:?which QEMU folder?}" && pwd)
shift 3
F=; for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25; do F="$F fault-$i"; done
# shellcheck disable=SC2086
[ $# -gt 0 ] || set -- install pc othermac nofile mac use away sleep sleep-fails $F early-0 early-18 broken boot-7.3 upgrade pc-7.3 mac-7.3 use-7.3 away-7.3 sleep-7.3 remove removed
fails=0
PATH=$Q:$PATH:/usr/sbin
for p in "$@"; do
    case "$p" in *-7.3) K=7.3 ;; *) K=6.12 ;; esac
    case "$p" in pc*) DMI=PC ;; othermac*) DMI=MacBookPro14,2 ;; *) DMI=MacBookPro12,1 ;; esac
    X=fakecam q=${p%-7.3}
    case "$q" in
    fault-*) X=fakecam,fault=${q#fault-} ;;
    early-*) X=fakecam,early=on,fault=${q#early-} ;;
    sleep-fails) X=fakecam,fault=26 ;;
    esac
    R=$(debugfs -R 'ls -p /boot' "$VM/disk.img" 2>/dev/null | cut -d/ -f6 | sed -n "s/^vmlinuz-\($K\..*\)/\1/p" | sort -V | tail -1)
    echo "== $p, $DMI, $R"
    echo "$q" > "$DATA/phase"
    cp "$H/camera-guest.sh" "$DATA/run.sh"
    out=$VM/camera-$p.log
    VM_ARGS="-L /usr/share/qemu -L /usr/share/seabios -device $X" sh "$H/vm.sh" run "$VM" "$DATA" "$DMI" "$R" > "$out" 2>&1 || true
    tr -d '\r\0' < "$out" | grep -aE '^(ok|FAIL) |^     ' || true
    fails=$((fails + $(tr -d '\r\0' < "$out" | grep -ac '^FAIL ' || true)))
    # the chip itself: a picture written over memory that isn't the camera's any more
    if grep -aqE 'fakecam: (DMA to page 0|still writing)' "$out"; then echo "FAIL the chip wrote where it must not"; fails=$((fails + 1)); fi
    grep -aq VM-END "$out" || { echo "FAIL $p: the VM did not get to the end ($out)"; fails=$((fails + 1)); }
done
echo "== $fails failed"
[ "$fails" = 0 ]
