#!/bin/sh
# bluetooth.sh <VM folder> <data folder> [phase ...] — lordos-mac-bluetooth on the throwaway VM (vm.sh make <VM folder>
# first). The data folder has lordos-mac-bluetooth.deb and, for "newkernel", kernel/*.deb with a newer Debian kernel and its
# headers. A phase is <what>[,<computer>[,<chip>]][@7.3]; bluetooth-guest.sh has the <what>, bt-chip.py the chips. Commas in
# a computer's name are written "_". Ends with an error when any check failed. Needs also iasl and gcc. docs/MAC-DRIVERS.md.
set -eu
H=$(cd "$(dirname "$0")" && pwd)
VM=${1:?which VM folder?} DATA=${2:?which data folder?}
shift 2
[ $# -gt 0 ] || set -- stock,MacBookPro14_1,ok stock,MacBookPro14_1,fragile install pc,PC,ok \
    mac,MacBook9_1,ok mac,MacBook10_1,ok mac,MacBookPro13_1,ok mac,MacBookPro14_1,ok other,MacBookPro14_2,ok other,MacBook8_1,ok \
    start,MacBookPro14_1,fragile start,MacBookPro14_1,late:2 dead,MacBookPro14_1,dead noise,MacBookPro14_1,noise \
    broken newkernel stub,MacBookPro14_1,ok@7.3 rebuild@7.3 pc,PC,ok@7.3 mac,MacBookPro14_1,ok@7.3 other,MacBookPro14_2,ok@7.3 \
    start,MacBookPro14_1,fragile@7.3 start,MacBookPro14_1,late:2@7.3 dead,MacBookPro14_1,dead@7.3 noise,MacBookPro14_1,noise@7.3 remove
S=$(mktemp -d)
trap 'rm -rf "$S"' EXIT
PATH=$PATH:/usr/sbin
iasl -p "$S/ssdt" "$H/bt-ssdt.dsl" >/dev/null 2>&1
gcc -static -O2 -Wall -o "$DATA/bt-echo" "$H/bt-echo.c"
cp "$H/bluetooth-guest.sh" "$DATA/run.sh"
fails=0
chip() { if [ "$2" = 0 ]; then echo "ok   chip: $1"; else echo "FAIL chip: $1 ($2)"; fails=$((fails + 1)); fi; }
for p in "$@"; do
    case "$p" in *@7.3) K=7.3 ;; *) K=6.12 ;; esac
    q=${p%@*}; what=${q%%,*}; q=${q#"$what"}; q=${q#,}; dmi=${q%%,*}; mode=${q#"$dmi"}; mode=${mode#,}
    dmi=$(echo "${dmi:-PC}" | tr _ ,)
    R=$(debugfs -R 'ls -p /boot' "$VM/disk.img" 2>/dev/null | cut -d/ -f6 | sed -n "s/^vmlinuz-\($K\..*\)/\1/p" | sort -V | tail -1)
    echo "== $p: $dmi, ${R:-no kernel}"
    echo "$what" > "$DATA/phase"
    out=$VM/bt-$(echo "$p" | tr ',:@' '---')
    A=; pid=
    if [ -n "$mode" ]; then
        rm -f "$S/u" "$S/g"
        python3 -I "$H/bt-chip.py" "$mode" "$S/u" "$S/g" "$out.chip" & pid=$!
        while [ ! -S "$S/g" ]; do sleep 0.1; done
        A="-chardev socket,id=bt,path=$S/u -serial chardev:bt -chardev socket,id=gp,path=$S/g -device isa-debugcon,iobase=0x620,chardev=gp -acpitable file=$S/ssdt.aml"
    fi
    VM_ARGS=$A sh "$H/vm.sh" run "$VM" "$DATA" "$dmi" "$R" > "$out.log" 2>&1 || true
    [ -z "$pid" ] || { kill "$pid" 2>/dev/null || true; wait "$pid" 2>/dev/null || true; }
    tr -d '\r' < "$out.log" | grep -E '^(ok|FAIL) |^-- ' || true
    fails=$((fails + $(tr -d '\r' < "$out.log" | grep -c '^FAIL ' || true)))
    grep -q VM-END "$out.log" || { echo "FAIL $p: the VM did not get to the end ($out.log)"; fails=$((fails + 1)); }
    case "$what" in start|mac|noise|dead)	# what the chip saw: these are the package's differences with the kernel's driver
        chip "it was switched on" "$(grep -q 'power on' "$out.chip" && echo 0 || echo never)"
        chip "no speed command" "$(grep -c 'cmd fc18' "$out.chip" || true)"
        chip "BT_WAKE is never low at a power-up" "$(grep -c 'power on with BT_WAKE low' "$out.chip" || true)"
        # only information: on a busy computer bt-chip.py reads late
        awk '$2 == "power" && $3 == "on" { t = $1; n = 1; next } n && $2 == "cmd" { n = 0; print int(1000 * ($1 - t)) }' "$out.chip" | sort -n |
            awk '{ a[NR] = $1 } END { print "     first command after a power-up, median as seen here: " a[int((NR + 1) / 2)] " ms" }' ;;
    esac
done
echo "== $fails failed"
[ "$fails" = 0 ]
