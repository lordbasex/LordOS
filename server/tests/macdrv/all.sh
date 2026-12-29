#!/bin/sh
# all.sh <VM folder> <data folder> [phase ...] — every lordos-mac-* package together, through the lordos-mac package, on
# the throwaway VM (vm.sh make <VM folder> first). The data folder has fakehda-<kernel>.ko (fakehda/) and faket1-<kernel>.ko
# (faket1/) for each kernel, t1test (faket1/t1test.c, gcc -static) and kernel/*.deb (see audio.sh). It builds the packages
# itself, from this repository. A phase is <what>[,<computer>][@7.3], with "_" for the comma in a computer's name. Ends with
# an error when any check failed. Needs also iasl and gcc. docs/MAC-DRIVERS.md.
set -eu
H=$(cd "$(dirname "$0")" && pwd)
VM=$(cd "${1:?which VM folder?}" && pwd) DATA=$(cd "${2:?which data folder?}" && pwd)
shift 2
M="mac,MacBookPro14_3 mac,MacBookPro14_1 mac,iMac19_1"
# shellcheck disable=SC2086
[ $# -gt 0 ] || set -- install pc $M newkernel pc@7.3 $(for m in $M; do echo "$m@7.3"; done) remove
S=$(mktemp -d)
trap 'rm -rf "$S"' EXIT
PATH=$PATH:/usr/sbin
rm -f "$DATA"/lordos-mac*.deb
(cd "$H/../../.." && for s in tools/iso/mkdeb-mac.sh tools/iso/mkdeb-mac-*.sh; do sh "$s" "$DATA" >/dev/null; done)
for d in "$DATA"/lordos-mac-*.deb; do dpkg-deb -f "$d" Package; done > "$DATA/packages"
iasl -p "$S/ssdt" "$H/bt-ssdt.dsl" >/dev/null 2>&1
gcc -static -O2 -Wall -o "$DATA/bt-echo" "$H/bt-echo.c"
cp "$H/all-guest.sh" "$DATA/run.sh"
fails=0
for p in "$@"; do
    case "$p" in *@7.3) K=7.3 ;; *) K=6.12 ;; esac
    q=${p%@*}; what=${q%%,*}; dmi=PC
    [ "$what" = "$q" ] || dmi=$(echo "${q#*,}" | tr _ ,)
    R=$(debugfs -R 'ls -p /boot' "$VM/disk.img" 2>/dev/null | cut -d/ -f6 | sed -n "s/^vmlinuz-\($K\..*\)/\1/p" | sort -V | tail -1)
    echo "== $p: $dmi, ${R:-no kernel}"
    echo "$what" > "$DATA/phase"
    out=$VM/all-$(echo "$p" | tr ',@' '--').log
    rm -f "$S/u" "$S/g"
    python3 -I "$H/bt-chip.py" ok "$S/u" "$S/g" "$out.chip" & pid=$!
    while [ ! -S "$S/g" ]; do sleep 0.1; done
    VM_ARGS="-chardev socket,id=bt,path=$S/u -serial chardev:bt -chardev socket,id=gp,path=$S/g -device isa-debugcon,iobase=0x620,chardev=gp -acpitable file=$S/ssdt.aml" \
        sh "$H/vm.sh" run "$VM" "$DATA" "$dmi" "$R" > "$out" 2>&1 || true
    kill "$pid" 2>/dev/null || true; wait "$pid" 2>/dev/null || true
    tr -d '\r\0' < "$out" | grep -aE '^(ok|FAIL) ' || true
    fails=$((fails + $(tr -d '\r\0' < "$out" | grep -ac '^FAIL ' || true)))
    grep -aq VM-END "$out" || { echo "FAIL $p: the VM did not get to the end ($out)"; fails=$((fails + 1)); }
done
echo "== $fails failed"
[ "$fails" = 0 ]
