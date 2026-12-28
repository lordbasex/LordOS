#!/bin/sh
# bluetooth-guest.sh — what the VM runs (as /data/run.sh) to check lordos-mac-bluetooth; /data/phase says which part.
# Every line of the result starts with "ok" or "FAIL"; the rest is context. server/tests/macdrv/bluetooth.sh drives it.
P=lordos-mac-bluetooth M=hci_bcm_mac D=hci_uart
K=$(uname -r)
ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; }
is() { d=$1; shift; if "$@" >/dev/null 2>&1; then ok "$d"; else bad "$d"; fi; }
not() { d=$1; shift; if "$@" >/dev/null 2>&1; then bad "$d"; else ok "$d"; fi; }
loaded() { grep -q "^$1 " /proc/modules; }
clean() { is "nothing of ours was even tried: the kernel is not tainted" [ "$(cat /proc/sys/kernel/tainted)" = 0 ]; }
load() { modprobe $M && modprobe $D; }	# by hand, in the order of the udev rule
trouble() { dmesg | grep -E 'BUG:|Oops|WARNING:|general protection|Call Trace|refcount|use-after|list_(add|del) corruption|UBSAN|hung task'; }
drv() { basename "$(readlink /sys/bus/serial/devices/serial0-0/driver 2>/dev/null)"; }
off() { modprobe -r $D; modprobe -r $M 2>/dev/null; ! loaded $M && ! loaded $D; }
up() { a=$(/data/bt-echo up 2>&1); echo "hci0: $a"; [ "$a" = CC:BB:AA:03:02:01 ]; }
settled() { i=0; while [ $i -lt 40 ]; do dmesg | grep -qE 'BCM \(0|does not answer|Reset failed' && break; sleep 1; i=$((i + 1)); done; sleep 1; }
log() { dmesg | grep -E 'hci0|hci_bcm|hci_uart_bcm|lordos|LordOS' | grep -v BCM.hcd | tail -"${1:-14}"; }
echo "kernel $K, $(cat /sys/class/dmi/id/sys_vendor) $(cat /sys/class/dmi/id/product_name), $(cat /data/phase)"
sleep 3
files() { find /lib/modules /usr/lib/udev /usr/lib/modprobe.d /usr/src /var/lib/dkms -type f ! -name 'mok.*' ! -name 'modules.*' -exec sha256sum {} + | sort -k2; }
case "$(cat /data/phase)" in
stock)
    settled; is "Debian's own driver takes the chip ($(drv))" [ "$(drv)" = hci_uart_bcm ]
    is "and hci0 answers, unless the chip went mute" sh -c '/data/bt-echo up || dmesg | grep -q "Reset failed (-110)"'
    is "hci_uart is not in the initrd, where our rule isn't" sh -c "lsinitramfs /boot/initrd.img-$K > /tmp/l && grep -q virtio_blk /tmp/l && ! grep -q hci_uart /tmp/l"; log ;;
install)
    files > /root/before
    is "the package installs" dpkg -i /data/$P.deb
    is "DKMS built and installed it for $K" sh -c "dkms status -m $P -k $K | grep -q installed"
    not "it is the driver, not the empty module" sh -c "modinfo -F lordos_stub $M | grep -q Y"
    files | grep -v -e /updates/ -e /var/lib/dkms/ -e $P > /root/after
    is "Debian's own modules are untouched" cmp /root/before /root/after ;;
pc)
    is "Debian's driver loads as always" modprobe $D
    not "ours didn't come with it" loaded $M
    clean
    not "and it refuses to load when asked" modprobe $M ;;
other)
    settled; is "a Mac that isn't in the list keeps Debian's driver ($(drv))" [ "$(drv)" = hci_uart_bcm ]
    not "ours is not loaded" loaded $M
    is "its Bluetooth is up" up
    clean ;;
mac)
    settled; is "our driver took the chip at the start ($(drv))" [ "$(drv)" = hci_bcm_mac ]
    is "Debian's is loaded too" loaded $D
    is "Bluetooth is up" up
    is "308 packets of up to 1021 bytes come back as they were sent" timeout 90 /data/bt-echo echo
    echo devices > /sys/power/pm_test; echo mem > /sys/power/state; echo none > /sys/power/pm_test
    is "Bluetooth is up after a (test) sleep" up
    i=0; while [ $i -lt 10 ]; do off || break; load || break; sleep 1; i=$((i + 1)); done
    is "10 loads and unloads" [ $i = 10 ]
    is "and the last one is up" up
    i=0; while [ $i -lt 15 ]; do off || break; udevadm trigger --action=add --type=all; udevadm settle; sleep 0.3; loaded $D && [ "$(drv)" = hci_bcm_mac ] || break; i=$((i + 1)); done
    is "through udev ours is first 15 times out of 15 ($i)" [ $i = 15 ]
    echo serial0-0 > /sys/bus/serial/drivers/hci_bcm_mac/unbind; is "the device comes off by hand" [ "$(drv)" != hci_bcm_mac ]
    is "both modules come out" off
    log ;;
start)
    settled; is "our driver took the chip ($(drv))" [ "$(drv)" = hci_bcm_mac ]
    is "Bluetooth is up" up; log ;;
dead)
    # unloading in the middle of the retries, then a chip that never answers
    t=$(date +%s); is "both modules come out while it retries" off; t=$(($(date +%s) - t)); is "in less than 20 s ($t)" [ $t -lt 20 ]
    dmesg -C; load; settled
    is "4 tries and a message" sh -c 'dmesg | grep -q "try 4 of 4" && dmesg | grep -q "does not answer. A full shutdown"'
    not "Bluetooth is not up" up
    is "the computer goes on: both modules come out" off; log ;;
noise)
    for i in 1 2 3 4 5 6; do up; timeout 5 /data/bt-echo echo | tail -1; off; load; sleep 2; done
    is "random bytes from the chip: still running" true; is "both modules come out" off
    echo "lines about them: $(dmesg | grep -cE 'too long|unknown packet|Unexpected|unexpected')" ;;
broken)
    # from here the driver doesn't compile for a 7.x kernel; then such a kernel arrives (newkernel)
    f=$(echo /usr/src/$P-*/hci-bcm-mac.c); cp "$f" /root/good.c
    printf '#include <linux/version.h>\n#if LINUX_VERSION_CODE >= KERNEL_VERSION(7, 0, 0)\n#error made to fail\n#endif\n' >> "$f"
    is "ready" true ;;
newkernel)
    echo "deb http://deb.debian.org/debian trixie-backports main" > /etc/apt/sources.list.d/bpo.list
    i=0; while ! apt-get -qq update 2>/tmp/o && [ $i -lt 5 ]; do sleep 3; i=$((i + 1)); done
    DEBIAN_FRONTEND=noninteractive apt-get -y --no-install-recommends -t trixie-backports install /data/kernel/*.deb > /tmp/o 2>&1; r=$?
    tail -12 /tmp/o; dkms status
    is "a kernel for which our build fails installs, with its headers (exit $r)" [ $r = 0 ]
    is "dpkg has nothing half done" sh -c '[ -z "$(dpkg --audit)" ]'
    n=$(ls /lib/modules | grep '^7\.3')
    is "the build was tried and failed" grep -rq "made to fail" /var/lib/dkms/$P/*/$n/x86_64/log/make.log
    is "an empty module took its place" sh -c "modinfo -k $n -F lordos_stub $M | grep -q Y"
    not "6.12 keeps the driver" sh -c "modinfo -k $K -F lordos_stub $M | grep -q Y" ;;
stub)
    is "hci_uart is not in the initrd, where our rule isn't" sh -c "lsinitramfs /boot/initrd.img-$K > /tmp/l && grep -q virtio_blk /tmp/l && ! grep -q hci_uart /tmp/l"
    settled; is "with the empty module Debian's driver takes the chip ($(drv))" [ "$(drv)" = hci_uart_bcm ]
    is "and works as without the package" up
    is "the log says why" sh -c 'dmesg | grep -q "driver is not built for this kernel"'; log ;;
rebuild)
    v=$(dpkg-query -W -f '${Version}' $P); cp /root/good.c /usr/src/$P-$v/hci-bcm-mac.c
    is "with the right source it builds for $K" sh -c "dkms remove -m $P -v $v --all; dpkg-reconfigure -fnoninteractive $P; dkms status -m $P -k $K | grep -q installed && ! modinfo -F lordos_stub $M | grep -q Y" ;;
remove)
    is "the package installs again over itself" dpkg -i /data/$P.deb
    is "the package is removed" dpkg -P $P
    files | grep -v -e '/lib/modules/7\.' -e '/usr/src/linux-.*7\.3' > /root/after
    is "every file is as before the package" cmp /root/before /root/after || diff /root/before /root/after | head
    not "ours doesn't exist" modprobe $M
    is "Debian's driver loads alone" modprobe $D ;;
esac
if [ -n "$(trouble)" ]; then bad "the kernel complained"; dmesg | grep -B5 -A40 -m1 -E 'BUG:|Oops|WARNING:|general protection|UBSAN'; else ok "no oops, no warning"; fi
