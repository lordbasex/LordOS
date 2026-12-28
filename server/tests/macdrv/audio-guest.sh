#!/bin/sh
# audio-guest.sh — what the VM runs (as /data/run.sh) to check lordos-mac-audio; /data/phase says which part.
# Every line of the result starts with "ok" or "FAIL"; the rest is context. server/tests/macdrv/audio.sh drives it.
P=lordos-mac-audio M=snd_hda_codec_cs8409_mac D=snd_hda_codec_cs8409
K=$(uname -r)
ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; }
is() { d=$1; shift; if "$@" >/dev/null 2>&1; then ok "$d"; else bad "$d"; fi; }
not() { d=$1; shift; if "$@" >/dev/null 2>&1; then bad "$d"; else ok "$d"; fi; }
loaded() { grep -q "^$1 " /proc/modules; }
trouble() { dmesg | grep -E 'BUG:|Oops|WARNING:|general protection|Call Trace|refcount|use-after|list_(add|del) corruption|UBSAN|hung task'; }
card_off() { modprobe -r snd_hda_intel; modprobe -r $M; modprobe -r $D; }
echo "kernel $K, $(cat /sys/class/dmi/id/sys_vendor) $(cat /sys/class/dmi/id/product_name), $(cat /data/phase)"
sleep 3
case "$(cat /data/phase)" in
install)
    find /lib/modules/$K -name '*.ko*' -exec sha256sum {} + | sort > /root/before
    is "the package installs" dpkg -i /data/$P.deb
    is "DKMS built and installed it for $K" sh -c "dkms status -m $P -k $K | grep -q installed"
    find /lib/modules/$K -name '*.ko*' ! -path '*/updates/*' -exec sha256sum {} + | sort > /root/after
    is "Debian's own modules are untouched" cmp /root/before /root/after
    ls /lib/modules/$K/updates/dkms
    ;;
pc)
    not "nothing loads our module on a PC" loaded $M
    is "the kernel isn't tainted" [ "$(cat /proc/sys/kernel/tainted)" = 0 ]
    is "nothing of ours in the kernel's log" sh -c '! dmesg | grep -iE "lordos-mac|cs8409"'
    is "the PC's own sound card is there" sh -c 'cat /proc/asound/cards | grep -q HDA'
    is "it plays" timeout 20 aplay -q -d 1 -D hw:0,0 -f S16_LE -r 48000 -c 2 /dev/zero
    is "Debian's CS8409 driver loads" modprobe $D
    not "without ours" loaded $M
    is "the kernel still isn't tainted" [ "$(cat /proc/sys/kernel/tainted)" = 0 ]
    not "loaded by hand, ours refuses" modprobe $M
    ;;
mac)
    is "ours is loaded at boot" loaded $M
    dmesg -C
    is "Debian's loads beside it" modprobe $D
    i=0; while [ $i -lt 20 ]; do modprobe -r $M; modprobe $M || break; i=$((i + 1)); done
    is "20 loads and unloads" [ $i = 20 ]
    is "another sound chip of the same Mac still plays" timeout 20 aplay -q -d 1 -D hw:0,0 -f S16_LE -r 48000 -c 2 /dev/zero
    for s in $(cat /data/ssids); do
        echo "-- fake CS8409, subsystem id $s"
        case $s in 0x106b1000 | 0x106b0?00) c=2 ;; *) c=4 ;; esac	# an iMac has one pair of speakers, a MacBook Pro two
        card_off 2>/dev/null
        insmod /data/fakehda-$K.ko ssid=$s
        udevadm trigger -c add -s pci; udevadm settle; sleep 4	# as at boot: the rule, then the controller's driver
        drv=$(basename "$(readlink /sys/bus/hdaudio/devices/*/driver)")
        if [ "$s" = 0x10138409 ]; then
            is "an id that isn't Apple's goes to Debian's driver ($drv)" [ "$drv" = snd_hda_codec_cs8409 ]
        else
            is "our driver took the chip ($drv)" [ "$drv" = snd_hda_codec_cs8409_mac ]
            cat /proc/asound/pcm
            is "playing 2 s goes through" timeout 60 aplay -q -d 2 -D hw:0,0 -f S24_LE -r 44100 -c $c /dev/zero
            # what crashed in snd_hda_macbookpro issue 193, at every start (see "control" below)
            is "every sound control can be written" sh -c 'alsactl store -f /tmp/s && alsactl restore -f /tmp/s'
            is "recording 1 s goes through" timeout 20 arecord -q -d 1 -D hw:0,0 -f S24_LE -r 44100 -c 2 /dev/null
            echo devices > /sys/power/pm_test; echo freeze > /sys/power/state 2>/dev/null
            is "it plays after a (test) suspend and resume" timeout 60 aplay -q -d 1 -D hw:0,0 -f S24_LE -r 44100 -c $c /dev/zero
        fi
        is "the card comes off" modprobe -r snd_hda_intel
        rmmod fakehda; modprobe -r $M 2>/dev/null
        not "our module is out" loaded $M
    done
    echo "lines of the driver in the log: $(dmesg | grep -c cs8409_mac)"
    dmesg | grep -E 'lordos|cs8409|CS8409|autoconfig|fakehda' | tail -25
    ;;
remove)
    is "the package is removed" dpkg -P $P
    is "DKMS has nothing of it" sh -c "! dkms status | grep -q $P"
    not "no module is left" sh -c "find /lib/modules -name '*cs8409-mac*' | grep -q ."
    not "no file is left" sh -c "ls -d /usr/src/$P* /usr/lib/udev/rules.d/*$P* /var/lib/dkms/$P 2>/dev/null | grep -q ."
    find /lib/modules/$K -name '*.ko*' ! -path '*/updates/*' -exec sha256sum {} + | sort > /root/after
    is "Debian's modules are as they were" cmp /root/before /root/after
    is "Debian's driver loads" modprobe $D
    not "ours doesn't exist" modprobe $M
    ;;
broken)
    # the kernel's private sound interface "changes": the build must refuse it, and nothing else may fail
    v=$(dpkg-query -W -f '${Version}' $P)
    dkms remove -m $P -v "$v" --all >/dev/null 2>&1; dkms add -m $P -v "$v" >/dev/null
    sed -i.bak 's/^0x[0-9a-f]*\(\tsnd_hda_gen_spec_init\t\)/0x00000001\1/' /usr/src/linux-headers-$K/Module.symvers
    for p in linux-image-$K linux-headers-$K; do
        dpkg-reconfigure -fnoninteractive $p > /tmp/o 2>&1; r=$?
        tail -15 /tmp/o
        is "$p configures (exit $r)" [ $r = 0 ]
    done
    is "the build was tried and refused" grep -q "private sound interface changed" /var/lib/dkms/$P/$v/$K/x86_64/log/make.log
    is "our package configures" dpkg-reconfigure $P
    is "dpkg has nothing half done" sh -c '[ -z "$(dpkg --audit)" ]'
    is "an empty module took its place" sh -c "modinfo -F lordos_stub $M | grep -q Y"
    not "it doesn't load" modprobe $M
    is "Debian's driver loads" modprobe $D
    mv /usr/src/linux-headers-$K/Module.symvers.bak /usr/src/linux-headers-$K/Module.symvers
    is "with the right headers it builds again" sh -c "dkms remove -m $P -v $v --all; dpkg-reconfigure -fnoninteractive $P; dkms status -m $P -k $K | grep -q installed && ! modinfo -F lordos_stub $M | grep -q Y"
    ;;
skipped)
    # a kernel series the package doesn't know (dkms.conf): skipped, and neither the kernel nor the sound may notice
    v=$(dpkg-query -W -f '${Version}' $P)
    dkms remove -m $P -v "$v" --all >/dev/null 2>&1
    sed -i.bak 's/^BUILD_EXCLUSIVE_KERNEL=.*/BUILD_EXCLUSIVE_KERNEL="^9\\."/' /usr/src/$P-$v/dkms.conf; grep EXCL /usr/src/$P-$v/dkms.conf
    dkms add -m $P -v "$v" >/dev/null
    for p in linux-image-$K linux-headers-$K $P; do
        dpkg-reconfigure -fnoninteractive $p > /tmp/o 2>&1; r=$?
        tail -4 /tmp/o
        is "$p configures (exit $r)" [ $r = 0 ]
    done
    is "dpkg has nothing half done" sh -c '[ -z "$(dpkg --audit)" ]'
    not "there is no module" modinfo $M
    card_off 2>/dev/null; udevadm trigger -c add -s pci; udevadm settle; sleep 2
    is "without it the Mac's other sound card still comes up" timeout 20 aplay -q -d 1 -D hw:0,0 -f S16_LE -r 48000 -c 2 /dev/zero
    mv /usr/src/$P-$v/dkms.conf.bak /usr/src/$P-$v/dkms.conf
    dkms remove -m $P -v "$v" --all >/dev/null 2>&1; dpkg-reconfigure -fnoninteractive $P > /dev/null 2>&1
    is "with the right list it builds again" sh -c "dkms status -m $P -k $K | grep -q installed"
    ;;
upgrade)
    is "a newer version of the package installs" dpkg -i /data/$P-next.deb
    v=$(dpkg-query -W -f '${Version}' $P)
    is "DKMS has only the new version, for every kernel" sh -c "[ \$(dkms status -m $P | grep -c '/$v, .*installed') = \$(ls -d /lib/modules/*/build | wc -l) ] && ! dkms status -m $P | grep -qv '/$v,'"
    ;;
control)
    # does this test see a wrong layout? The driver built with issue 193's mistake: one field missing in the headers
    # (the crash leaves the card's controls locked for ever: from there on, nothing may touch the card)
    cp -r /usr/src/$P-* /tmp/c && cd /tmp/c && cp kernel-6.12/*.h . && sed -i '/int order;/d' hda_auto_parser.h
    make -C /lib/modules/$K/build M=/tmp/c modules > /tmp/o 2>&1 || tail -5 /tmp/o
    card_off 2>/dev/null
    insmod /data/fakehda-$K.ko ssid=0x106b3300; modprobe snd_hda_codec_generic; insmod ./snd-hda-codec-cs8409-mac.ko
    modprobe snd_hda_intel; sleep 6
    [ -n "$(trouble)" ] || { timeout -s KILL 5 alsactl store -f /tmp/s; timeout -s KILL 5 alsactl restore -f /tmp/s; } &
    sleep 8
    if [ -n "$(trouble)" ]; then ok "a driver built with the wrong headers crashes here, so this test would see it"; else bad "the wrong headers went unnoticed"; fi
    echo VM-END; sync; echo o > /proc/sysrq-trigger; sleep 20
    ;;
newkernel)
    echo "deb http://deb.debian.org/debian trixie-backports main" > /etc/apt/sources.list.d/bpo.list
    i=0; while ! apt-get -qq update 2>/tmp/o && [ $i -lt 5 ]; do sleep 3; i=$((i + 1)); done
    is "a newer kernel and its headers install" sh -c 'DEBIAN_FRONTEND=noninteractive apt-get -y -t trixie-backports install /data/kernel/*.deb > /tmp/o 2>&1'
    tail -25 /tmp/o
    dkms status
    is "DKMS built it for the new kernel" sh -c "dkms status -m $P | grep -q '7\.3\..*installed'"
    ls -la /boot
    ;;
esac
if [ -n "$(trouble)" ]; then bad "the kernel complained"; dmesg | grep -B5 -A40 -m1 -E 'BUG:|Oops|WARNING:|general protection|UBSAN'; else ok "no oops, no warning"; fi
