#!/bin/sh
# all-guest.sh — what the VM runs (as /data/run.sh) with every lordos-mac-* package installed; /data/phase says which part.
# The hardware is there in every phase: a sound card, the Bluetooth chip (bt-chip.py) and a T1 or a keyboard with its id.
# Every line of the result starts with "ok" or "FAIL". server/tests/macdrv/all.sh drives it.
A=snd_hda_codec_cs8409_mac B=hci_bcm_mac T=hid_touchbar_mac C=facetimehd_mac
K=$(uname -r) N=$(cat /sys/class/dmi/id/product_name)
ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; }
is() { d=$1; shift; if "$@" >/dev/null 2>&1; then ok "$d"; else bad "$d"; fi; }
not() { d=$1; shift; if "$@" >/dev/null 2>&1; then bad "$d"; else ok "$d"; fi; }
loaded() { grep -q "^$1 " /proc/modules; }
# loaded or not, as this computer's list says: wants <driver> <yes|no> <what for>
wants() { if [ "$2" = yes ]; then is "$3: ours is loaded at the start" loaded "$1"; else not "$3: ours is not loaded" loaded "$1"; fi; }
trouble() { dmesg | grep -E 'BUG:|Oops|WARNING:|general protection|Call Trace|refcount|use-after|list_(add|del) corruption|UBSAN|hung task'; }
bt() { basename "$(readlink /sys/bus/serial/devices/serial0-0/driver 2>/dev/null)"; }
settled() { i=0; while [ $i -lt 40 ]; do dmesg | grep -qE 'BCM \(0|does not answer|Reset failed' && break; sleep 1; i=$((i + 1)); done; sleep 1; }
files() { find /lib/modules/6.12* /usr/lib/udev /usr/lib/modprobe.d /usr/src /var/lib/dkms -type f ! -name 'mok.*' ! -name 'modules.*' ! -path '/usr/src/linux-*7.3*' -exec sha256sum {} + | sort -k2; }
P=$(cat /data/packages)	# without lordos-mac itself
echo "kernel $K, $N, $(cat /data/phase)"
sleep 3
case "$(cat /data/phase)" in
install)
    files > /root/before
    is "lordos-mac installs, with every package it asks for" sh -c 'apt-get -y install /data/lordos-mac*.deb > /tmp/o 2>&1'; tail -5 /tmp/o
    for p in $P; do is "$p is installed because lordos-mac asks for it" sh -c "apt-mark auto $p; dpkg-query -W -f '\${Depends}' lordos-mac | grep -q '$p '"; done
    files | grep -vE '/updates/|/var/lib/dkms/|lordos-mac' > /root/after
    is "no other file changed" cmp /root/before /root/after ;;
newkernel)
    is "a newer kernel and its headers install" sh -c 'dpkg -i --auto-deconfigure /data/kernel/linux-base_*.deb /data/kernel/cpp-*.deb /data/kernel/gcc-*.deb > /tmp/o 2>&1; dpkg -i /data/kernel/*.deb >> /tmp/o 2>&1'; tail -5 /tmp/o ;;
pc)
    settled
    modprobe uhid; modprobe uinput; modprobe evdev; /data/t1test none none impostor | grep -E '^(ok|FAIL)' | grep -v RESULT
    for m in $A $B $T $C; do not "$m is not loaded" loaded $m; done
    is "the kernel isn't tainted ($(cat /proc/sys/kernel/tainted))" [ "$(cat /proc/sys/kernel/tainted)" = 0 ]
    is "nothing of ours in the kernel's log" sh -c '! dmesg | grep -iE "lordos-mac|cs8409|hci_bcm_mac|touchbar|facetimehd"'
    # without a serial address in its resources the kernel makes the chip's serial device only on Apple's computers
    is "the Bluetooth chip is there, for the udev rule to see" sh -c 'cat /sys/bus/acpi/devices/BCM2E7C:*/modalias | grep -q "^acpi:BCM2E7C:"'
    is "the sound card plays" timeout 20 aplay -q -d 1 -D hw:0,0 -f S16_LE -r 48000 -c 2 /dev/zero ;;
mac)
    a=no b=no t=no s=
    case "$N" in MacBookPro13,3 | MacBookPro14,3) a=yes s=0x106b3900 t=yes ;; MacBookPro13,2 | MacBookPro14,2) a=yes s=0x106b3600 t=yes ;; esac
    case "$N" in MacBookPro13,1 | MacBookPro14,1) a=yes s=0x106b3300 b=yes ;; MacBook9,1 | MacBook10,1) b=yes ;; iMac1[89],*) a=yes s=0x106b1000 ;; esac
    settled
    wants $A $a sound; wants $B $b Bluetooth
    w=hci_uart_bcm; [ $b = no ] || w=$B
    is "the Bluetooth chip is taken by $w ($(bt))" [ "$(bt)" = $w ]
    is "Bluetooth is up" /data/bt-echo up
    for m in evdev uinput uhid libcomposite dummy_hcd; do modprobe $m; done
    insmod /data/faket1-$K.ko; sleep 4; udevadm settle
    wants $T $t "Touch Bar"
    [ $t = no ] || /data/t1test none none installed | grep -E '^(ok|FAIL)' | grep -v RESULT
    if [ $a = yes ]; then
        modprobe -r snd_hda_intel; modprobe -r $A
        insmod /data/fakehda-$K.ko ssid=$s; udevadm trigger -c add -s pci; udevadm settle; sleep 4
        d=$(basename "$(readlink /sys/bus/hdaudio/devices/*/driver)"); is "our sound driver took the chip ($d)" [ "$d" = $A ]
        is "it plays" timeout 60 aplay -q -d 1 -D hw:0,0 -f S24_LE -r 44100 -c 2 /dev/zero
    fi
    is "Bluetooth is still up" /data/bt-echo up
    not "the camera's driver isn't loaded: Apple's file isn't there (camera.sh has the camera)" loaded $C ;;
remove)
    is "lordos-mac and what it brought are removed" sh -c 'apt-get -y purge --autoremove lordos-mac > /tmp/o 2>&1'; tail -3 /tmp/o
    for p in $P; do not "$p is gone" dpkg-query -W $p; done
    not "no module is left" sh -c "find /lib/modules -name '*cs8409-mac*' -o -name 'hci-bcm-mac*' -o -name '*touchbar-mac*' -o -name 'facetimehd*' | grep -q ."
    files > /root/after
    is "every file is as before the packages" cmp /root/before /root/after || diff /root/before /root/after | head ;;
esac
if [ -n "$(trouble)" ]; then bad "the kernel complained"; dmesg | grep -B5 -A40 -m1 -E 'BUG:|Oops|WARNING:|general protection|UBSAN'; else ok "no oops, no warning"; fi
