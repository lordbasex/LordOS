#!/bin/sh
# touchbar-guest.sh — what the VM runs (as /data/run.sh) to check lordos-mac-touchbar; /data/phase says which part.
# Every line of the result starts with "ok" or "FAIL"; the rest is context. server/tests/macdrv/touchbar.sh drives it.
P=lordos-mac-touchbar M=hid_touchbar_mac RULE=/usr/lib/udev/rules.d/40-lordos-mac-touchbar.rules
K=$(uname -r) FAKE=/sys/kernel/debug/faket1
ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; }
is() { d=$1; shift; if "$@" >/dev/null 2>&1; then ok "$d"; else bad "$d"; fi; }
not() { d=$1; shift; if "$@" >/dev/null 2>&1; then bad "$d"; else ok "$d"; fi; }
loaded() { grep -q "^$1 " /proc/modules; }
trouble() { dmesg | grep -E 'BUG:|Oops|WARNING:|general protection|Call Trace|refcount|use-after|list_(add|del) corruption|UBSAN|hung task'; }
fake() { for m in evdev uinput uhid libcomposite dummy_hcd; do modprobe $m; done; insmod /data/faket1-$K.ko; sleep 4; udevadm settle; }
replug() { echo 0 > $FAKE/plug; sleep 1; echo 0 > $FAKE/log; echo 1 > $FAKE/plug; sleep 4; udevadm settle; }
# the driver of the T1's USB interface $1
drv() { for d in /sys/bus/hid/devices/*05AC:8600*; do case "$(readlink -f "$d")" in *":1.$1/"*) basename "$(readlink "$d/driver")" ;; esac; done; }
has() { [ "$(drv "$1")" = "$2" ]; }
V=$(dpkg-query -W -f '${Version}' $P 2>/dev/null)
echo "kernel $K, $(cat /sys/class/dmi/id/sys_vendor) $(cat /sys/class/dmi/id/product_name), $(cat /data/phase)"
sleep 3
case "$(cat /data/phase)" in
install)
    find /lib/modules/$K -name '*.ko*' -exec sha256sum {} + | sort > /root/before
    is "the package installs" dpkg -i /data/$P.deb
    is "DKMS built and installed it for $K" sh -c "dkms status -m $P -k $K | grep -q installed"
    not "it is the driver, not the empty module" sh -c "modinfo -F lordos_stub $M | grep -q Y"
    find /lib/modules/$K -name '*.ko*' ! -path '*/updates/*' -exec sha256sum {} + | sort > /root/after
    is "Debian's own modules are untouched" cmp /root/before /root/after
    ;;
pc | othermac)
    # a keyboard with the T1's id, made with Debian's own uhid: the test's fake T1 taints the kernel by itself
    modprobe uhid; modprobe uinput; modprobe evdev; /data/t1test none none impostor | grep -E '^(ok|FAIL)' | grep -v RESULT
    not "our module isn't loaded" loaded $M
    is "the kernel isn't tainted ($(cat /proc/sys/kernel/tainted))" grep -qx 0 /proc/sys/kernel/tainted
    fake
    is "with a T1 plugged in, its keyboard is the kernel's own driver's" has 2 hid-generic
    is "and the light sensor too" has 3 hid-sensor-hub
    not "ours isn't loaded" loaded $M
    is "nothing was sent to it" sh -c "! grep -q . $FAKE/log"
    not "loaded by hand, it refuses" modprobe $M
    ;;
mac)
    fake
    /data/t1test none none installed | grep -vE 'plugged in|RESULT'
    replug
    is "again after unplugging it" has 2 hid-touchbar-mac
    rmmod $M; sleep 1; udevadm trigger -c add -s hid; udevadm settle; sleep 1
    is "and when it was there before udev started, as at boot" has 2 hid-touchbar-mac
    is "loaded, and hid_generic too" sh -c "grep -q '^$M ' /proc/modules && grep -q '^hid_generic ' /proc/modules"
    ;;
driver)
    f=$(modinfo -n $M); case "$f" in *.xz) xz -dc "$f" > /tmp/m.ko ;; *) cp "$f" /tmp/m.ko ;; esac
    mv $RULE /root/rule; udevadm control --reload	# t1test loads and unloads it itself
    for m in evdev uinput uhid libcomposite dummy_hcd; do modprobe $m; done
    /data/t1test /tmp/m.ko /data/faket1-$K.ko basic-v stall malformed unplug autosuspend variants
    mv /root/rule $RULE
    ;;
usbmuxd)
    i=0; while ! apt-get -qq update 2>/tmp/o && [ $i -lt 5 ]; do sleep 3; i=$((i + 1)); done
    is "Debian's usbmuxd installs" sh -c 'DEBIAN_FRONTEND=noninteractive apt-get -y install --no-install-recommends usbmuxd > /tmp/o 2>&1' || tail -20 /tmp/o
    # without our rule: usbmuxd's switches the T1 off, and then its daemon chooses a configuration. The real T1 has three
    # and the fake one only one, so here the daemon gives the bar back; a real one may be left in another.
    mv $RULE /root/rule; udevadm control --reload
    systemctl mask --runtime usbmuxd; fake
    is "without our rule, usbmuxd's switches the T1 off (so the test sees it)" [ -z "$(drv 2)" ]
    systemctl unmask --runtime usbmuxd; replug
    echo "     without our rule, with its daemon: $(systemctl is-active usbmuxd), interface 2: $(drv 2)"
    journalctl -b -u usbmuxd --no-pager | grep -iE 'config|driver|open|connect' | tail -5 | sed 's/^/     /'
    mv /root/rule $RULE; udevadm control --reload; systemctl stop usbmuxd
    replug
    is "with our rule the bar works" has 2 hid-touchbar-mac
    is "the light sensor too" has 3 hid-sensor-hub
    not "usbmuxd isn't started for it" systemctl is-active usbmuxd
    systemctl start usbmuxd; sleep 4	# as when an iPhone is plugged in
    is "usbmuxd is running" systemctl is-active usbmuxd
    is "with usbmuxd running the bar is still there" has 2 hid-touchbar-mac
    replug
    is "and after unplugging it" has 2 hid-touchbar-mac
    /data/t1test none none installed | grep -vE 'plugged in|RESULT'
    journalctl -b -u usbmuxd --no-pager | tail -5
    DEBIAN_FRONTEND=noninteractive apt-get -y purge usbmuxd >/dev/null 2>&1
    ;;
broken)
    # a newer kernel that the driver can't be built for: the kernel must install all the same
    s=/usr/src/$P-$V/hid-touchbar-mac.c
    cp $s /root/good.c
    printf '#include <linux/version.h>\n#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 13, 0)\n#error this kernel is not for me\n#endif\n' | cat - /root/good.c > $s
    echo "deb http://deb.debian.org/debian trixie-backports main" > /etc/apt/sources.list.d/bpo.list
    i=0; while ! apt-get -qq update 2>/tmp/o && [ $i -lt 5 ]; do sleep 3; i=$((i + 1)); done
    is "a newer kernel installs though the driver doesn't build for it" sh -c 'DEBIAN_FRONTEND=noninteractive apt-get -y -t trixie-backports install /data/kernel/*.deb > /tmp/o 2>&1'
    tail -12 /tmp/o
    is "the build was tried and failed" sh -c "cat /var/lib/dkms/$P/$V/7.3*/x86_64/log/make.log | grep -q 'this kernel is not for me'"
    is "nothing is half installed" sh -c '[ -z "$(dpkg --audit)" ]'
    N=$(ls /lib/modules | grep '^7\.3\.')
    is "an empty module took its place for $N" sh -c "modinfo -k $N -F lordos_stub $M | grep -q Y"
    is "the kernel has its initrd" test -s /boot/initrd.img-$N
    is "the driver for $K is still there" sh -c "dkms status -m $P -k $K | grep -q installed && ! modinfo -k $K -F lordos_stub $M | grep -q Y"
    ;;
boot)
    fake
    not "with the empty module, ours isn't loaded" loaded $M
    is "the keyboard is the kernel's own driver's" has 2 hid-generic
    is "the log says why there is no bar" sh -c 'dmesg | grep -q "LordOS.s driver is not built for this kernel"'
    cp /root/good.c /usr/src/$P-$V/hid-touchbar-mac.c
    is "with a driver that builds, configuring the package again brings it" sh -c "dkms remove -m $P -v $V -k $K; dpkg-reconfigure -fnoninteractive $P; ! modinfo -F lordos_stub $M | grep -q Y"
    ;;
upgrade)
    is "a newer version of the package installs" dpkg -i /data/$P-next.deb
    v=$(dpkg-query -W -f '${Version}' $P)
    is "DKMS has only the new version, for every kernel" sh -c "[ \$(dkms status -m $P | grep -c '/$v, .*installed') = \$(ls -d /lib/modules/*/build | wc -l) ] && ! dkms status -m $P | grep -qv '/$v,'"
    ;;
remove)
    fake
    is "the package is removed" dpkg -P $P
    is "DKMS has nothing of it" sh -c "! dkms status | grep -q $P"
    not "no module is left" sh -c "find /lib/modules -name '*touchbar-mac*' | grep -q ."
    not "no file is left" sh -c "ls -d /usr/src/$P* $RULE /var/lib/dkms/$P 2>/dev/null | grep -q ."
    find /lib/modules/$K -name '*.ko*' ! -path '*/updates/*' -exec sha256sum {} + | sort > /root/after
    is "Debian's modules are as they were" cmp /root/before /root/after
    ;;
removed)
    fake
    is "after a restart, the keyboard is the kernel's own driver's again" has 2 hid-generic
    not "ours isn't loaded" loaded $M
    ;;
esac
if trouble; then bad "the kernel's log has no trouble"; else ok "the kernel's log has no trouble"; fi
