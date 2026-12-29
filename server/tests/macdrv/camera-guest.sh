#!/bin/sh
# camera-guest.sh — what the VM runs (as /data/run.sh) to check lordos-mac-camera; /data/phase says which part.
# Every line of the result starts with "ok" or "FAIL"; the rest is context. server/tests/macdrv/camera.sh drives it.
P=lordos-mac-camera M=facetimehd_mac RULE=/usr/lib/udev/rules.d/79-lordos-mac-camera.rules
K=$(uname -r) FW=/lib/firmware/facetimehd DRV=/sys/bus/pci/drivers/facetimehd_mac C=/data/camtest
ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; }
is() { d=$1; shift; if "$@" >/tmp/o 2>&1; then ok "$d"; else bad "$d"; tail -5 /tmp/o | sed 's/^/     /'; fi; }
not() { d=$1; shift; if "$@" >/dev/null 2>&1; then bad "$d"; else ok "$d"; fi; }
loaded() { grep -q "^$1 " /proc/modules; }
trouble() { grep -E 'BUG:|Oops|WARNING:|general protection|Call Trace|refcount|use-after|list_(add|del) corruption|UBSAN|hung task|kernel BUG' /tmp/dmesg; }
said() { dmesg | grep -q "$1"; }
stream() { is "$1x$2: $3 pictures, right, about 30 a second" sh -c "$C stream $1 $2 $3 | tee /tmp/s && awk '{f=\$(NF-1)} END {exit !(f > 24 && f < 36)}' /tmp/s"; sed 's/^/     /' /tmp/s; }
id=$(basename "$(dirname "$(grep -lx 0x1570 /sys/bus/pci/devices/*/device)")")
unbind() { echo "$id" > $DRV/unbind; }
bind() { echo "$id" > $DRV/bind; }
again() { echo 1 > /sys/bus/pci/devices/$id/remove; sleep 1; echo 1 > /sys/bus/pci/rescan; sleep 3; }
nap() { echo 0 > /sys/class/rtc/rtc0/wakealarm; echo "+4" > /sys/class/rtc/rtc0/wakealarm; echo mem > /sys/power/state; }
V=$(dpkg-query -W -f '${Version}' $P 2>/dev/null)
PH=$(cat /data/phase)
echo "kernel $K, $(cat /sys/class/dmi/id/sys_vendor) $(cat /sys/class/dmi/id/product_name), $PH, camera at $id"
dmesg -w > /tmp/dmesg & log=$!      # the kernel's own log is too small for a hundred starts
sleep 3; udevadm settle
case "$PH" in
install)
    find /lib/modules/$K -name '*.ko*' -exec sha256sum {} + | sort > /root/before
    is "the package installs" dpkg -i /data/$P.deb
    is "DKMS built and installed it for $K" sh -c "dkms status -m $P -k $K | grep -q installed"
    not "it is the driver, not the empty module" sh -c "modinfo -F lordos_stub $M | grep -q Y"
    find /lib/modules/$K -name '*.ko*' ! -path '*/updates/*' -exec sha256sum {} + | sort > /root/after
    is "Debian's own modules are untouched" cmp /root/before /root/after
    # made up: eight letters and zeros. From here on it is there for every phase, also the PC's
    mkdir -p $FW; { printf FAKEFIRM; head -c 600000 /dev/zero; } > $FW/firmware.bin; head -c 18044 /dev/zero > $FW/1674_01XX.dat
    not "Debian's kernel has no bdc_pci, which would take the camera first" modinfo bdc_pci
    ;;
pc | othermac)
    not "our module isn't loaded, with the camera's chip and the file there" loaded $M
    is "the kernel isn't tainted ($(cat /proc/sys/kernel/tainted))" grep -qx 0 /proc/sys/kernel/tainted
    not "nothing about it in the kernel's log" said -i facetimehd
    not "no driver took the chip" test -e /sys/bus/pci/devices/$id/driver
    not "loaded by hand, it refuses" modprobe $M
    ;;
nofile)
    # the state after installing the package and nothing else. The module is loaded at this start: take both away first
    rmmod $M; mv $FW /root/fw; dmesg -C
    udevadm trigger -c add -s pci; udevadm settle; sleep 1
    not "without Apple's file nothing is loaded" loaded $M
    modprobe $M; sleep 1
    is "loaded by hand, it says which file it needs" said "Apple's firmware is needed in /lib/firmware/facetimehd/firmware.bin"
    not "and doesn't touch the camera" said "S2 PCIe link"
    not "there is no camera" test -e /dev/video0
    rmmod $M; mkdir $FW; head -c 9000000 /dev/zero > $FW/firmware.bin; modprobe $M
    is "a file that is too large is refused" said "too large to be the camera's"
    rmmod $M; rm -r $FW; mv /root/fw $FW
    udevadm trigger -c add -s pci; udevadm settle; sleep 2
    is "with the file in place it works without a restart" test -e /dev/video0
    ;;
mac)
    is "loaded at the start" loaded $M
    is "it took the camera" test -e $DRV/$id
    is "there is a camera" test -c /dev/video0
    is "it found the calibration of its sensor" said "loaded set file facetimehd/1674_01XX.dat"
    is "the sensor is in the log" said "sensor 0004 9774"
    not "no text of the firmware in the log" said FWMSG
    stream 1280 720 60
    ;;
use)
    stream 1280 720 300; stream 640 480 60; stream 640 360 60; stream 320 240 60; stream 848 480 60
    is "started with no buffer, which come after" $C late
    is "a larger picture is refused while there are small buffers" $C grow
    is "ten streams with a signal every 0.7 ms" $C signals
    $C hold 0 > /tmp/h & h=$!; sleep 2
    kill -9 $h; wait $h 2>/dev/null
    stream 1280 720 30
    is "unloads" rmmod $M; is "loads again" modprobe $M; sleep 1
    stream 1280 720 30
    ;;
away)
    $C hold 4 > /tmp/h & h=$!; sleep 2
    unbind; sleep 1; bind; sleep 1
    is "a program that has the camera open when it goes gets an answer" grep -q "G_FMT No such device, read No such device" /tmp/h; sed 's/^/     /' /tmp/h
    is "and poll says that it hung up" grep -q 'poll 0x18$' /tmp/h
    export CAM=$(ls /dev/video* | tail -1)      # the first number is still that program's
    stream 1280 720 30; wait $h
    $C pound 200 > /tmp/p1 & a=$!; $C pound 200 > /tmp/p2 & b=$!
    n=0; t=$(($(date +%s) + 195))
    while [ $n -lt 600 ] && [ "$(date +%s)" -lt $t ]; do
        unbind; bind; n=$((n + 1)); [ $((n % 3)) = 0 ] || sleep 0.0$((n % 10))
    done 2>/dev/null
    wait $a; ra=$?; wait $b; rb=$?
    is "two programs read and poll while the driver is taken off and on $n times" [ $n -ge 100 ]
    is "for both it goes, stays gone, and nothing else happens" [ $ra$rb = 00 ]; sed 's/^/     /' /tmp/p1 /tmp/p2
    sleep 1; export CAM=$(ls /dev/video* | tail -1); stream 1280 720 30
    ;;
sleep)
    nap; sleep 3
    is "slept" said "PM: suspend exit"
    stream 1280 720 30
    $C hold 3 > /tmp/h & h=$!; sleep 2; nap; sleep 3
    is "slept with the camera in use" sh -c '[ "$(dmesg | grep -c "PM: suspend exit")" = 2 ]'
    is "the program was told that the camera went" grep -q "the stream ended: " /tmp/h; sed 's/^/     /' /tmp/h
    wait $h; export CAM=$(ls /dev/video* | tail -1)
    stream 1280 720 30
    is "unloads after sleep" rmmod $M
    ;;
sleep-fails)
    stream 1280 720 30
    $C hold 3 > /tmp/h & h=$!; sleep 2; nap; sleep 14
    is "the start after sleep failed" said "No wake signal"
    not "there is no camera" sh -c 'ls /dev/video* 2>/dev/null | grep -q .'
    wait $h; nap; sleep 3
    is "sleeps again all the same" sh -c '[ "$(dmesg | grep -c "PM: suspend exit")" = 2 ]'
    is "unloads" rmmod $M
    ;;
small)
    # the 12-inch MacBooks' sensor
    stream 848 588 60
    is "a larger picture is brought down to it" sh -c "$C stream 1280 720 30 | grep 'of 848x588, 0 wrong'"
    ;;
fault-31)
    is "a first stream" $C stream 1280 720 30
    is "one that returns a buffer that it wasn't given, and doesn't start" sh -c "$C dqwait 30 | grep 'STREAMON: Input/output error'"
    is "the next one works" $C stream 1280 720 30
    is "unloads" rmmod $M
    ;;
fault-10 | fault-11 | fault-12 | fault-23 | fault-24 | fault-25 | fault-27 | fault-29 | fault-5 | fault-6 | reset-*)
    # it is cut off. fault: this computer can't reset it, so it stays off. reset: it is behind a bridge, as in a Mac
    n=${PH#*-}
    if [ $n = 29 ]; then
        sleep 5     # the start may end before the second it takes to notice: then there is a camera, that is no use
        timeout 9 $C dqwait 9 > /tmp/s 2>&1; sed 's/^/     /' /tmp/s
        is "the start is refused, or the camera gives an error at once" sh -c "dmesg | grep -q 'facetimehd_mac failed with error' || grep -xE '(QBUF|STREAMON): Input/output error' /tmp/s"
    else
        is "there is a camera" test -c /dev/video0
        timeout -k 2 40 $C dqwait 90 > /tmp/s 2>&1; r=$?; sed 's/^/     /' /tmp/s
        is "the program ends by itself, and stopping takes less than 3 seconds" [ $r = 0 ]
        case $n in 10 | 23 | 25) is "it gets an error, it isn't left waiting" grep -q "^Input/output error" /tmp/s ;; esac
        is "another one is told at once" sh -c "timeout 2 $C dqwait 9 | grep 'STREAMON: Input/output error'"
    fi
    case $n in 10 | 23 | 29) w="interrupt is stuck" ;; 25) w="doesn't take buffers" ;; *) w="doesn't stop" ;; esac
    is "the log says it: $w" said "$w.*it is cut off"
    not "the driver can't be unloaded: it would forget" rmmod $M
    case $PH in
    fault-*)
        nap; sleep 3; is "it sleeps" said "PM: suspend exit"
        not "there is no camera after that" test -e /dev/video0
        [ -e $DRV/$id ] && unbind
        not "taken off and on again, it doesn't start: it can't be reset" bind
        is "the log says why" said "can't be reset .*; it stays off until the computer restarts"
        not "nor the next time" bind
        again; not "nor when it is removed and found again" test -e $DRV/$id
        is "and the log says why" [ "$(grep -c "can't be reset (" /tmp/dmesg)" = 4 ]
        not "there is no camera" test -e /dev/video0
        not "and the driver stays" rmmod $M ;;
    *)
        unbind; not "there is no camera" test -e /dev/video0
        is "taken off and on again, it is reset first" bind; sleep 1
        is "the log says it" said "the camera was cut off; it has been reset"
        is "there is a camera" test -c /dev/video0
        is "it can be unloaded now" rmmod $M; is "loads again" modprobe $M; sleep 1
        is "with no other reset" [ "$(grep -c 'has been reset' /tmp/dmesg)" = 1 ]
        timeout -k 2 40 $C dqwait 90 > /tmp/s 2>&1
        is "it works until the same fault" grep -q "all frames\|Input/output error" /tmp/s
        nap; sleep 4
        is "after sleep it is reset too" [ "$(grep -c 'has been reset' /tmp/dmesg)" = 2 ]
        is "and there is a camera" test -c /dev/video0
        # removed and found again it is another device for the kernel, and the same chip
        timeout -k 2 40 $C dqwait 90 > /tmp/s 2>&1
        not "given up once more, the driver can't be unloaded" rmmod $M
        again; is "removed and found again it is reset" [ "$(grep -c 'has been reset' /tmp/dmesg)" = 3 ]
        is "and there is a camera again" test -c /dev/video0
        i=0         # the driver is taken off before, while and after it is given up
        while [ $i -lt 20 ]; do
            timeout -k 2 20 $C dqwait 60 > /tmp/s 2>&1 & s=$!
            sleep $((i % 3)).$((i % 10)); unbind; wait $s; bind || break; i=$((i + 1))
        done
        is "taken off at any moment, it comes back ($i times, $(grep -c 'has been reset' /tmp/dmesg) resets)" [ $i = 20 ]
        sleep 1; is "with its camera" test -c /dev/video0
        is "unloads" rmmod $M ;;
    esac
    ;;
fault-* | early-*)
    n=${PH#*-}; i=0
    while [ $i -lt 60 ] && ! [ -e /dev/video0 ] && ! said "facetimehd_mac failed with error\|asks for no heap"; do sleep 1; i=$((i + 1)); done
    case "$PH" in
    fault-1 | fault-2 | fault-3 | fault-4 | fault-14 | fault-15 | fault-18 | fault-20 | early-18)
        is "the start is refused" said "facetimehd_mac failed with error\|asks for no heap"
        not "there is no camera" test -e /dev/video0 ;;
    *)
        is "there is a camera" test -c /dev/video0
        case $n in
        17 | 30)
            is "the program is told that it doesn't start" sh -c "timeout 10 $C dqwait 90 | tee /tmp/s | grep '^STREAMON: '"; sed 's/^/     /' /tmp/s
            sleep 4 ;;                      # 30 would start by now
        *) stream 1280 720 60 ;;
        esac
        case $n in
        21) is "the lost page table is noticed and written again" said "page table was lost.*written again" ;;
        28) is "the page table that can't be read is noticed, and no reason to stop" said "page table can't be read back" ;;
        *) not "nothing about the page table" said "page table" ;;
        esac
        not "it isn't cut off" said "cut off" ;;
    esac
    is "unloads" timeout 60 rmmod $M
    not "nothing is left" test -e /dev/video0
    ;;
broken)
    # a newer kernel that the driver can't be built for: the kernel must install all the same
    s=/usr/src/$P-$V/fthd_buffer.c
    cp $s /root/good.c
    printf '#include <linux/version.h>\n#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 13, 0)\n#error this kernel is not for me\n#endif\n' | cat - /root/good.c > $s
    is "a newer kernel installs though the driver doesn't build for it" sh -c 'dpkg -i --auto-deconfigure /data/kernel/linux-base_*.deb /data/kernel/cpp-*.deb /data/kernel/gcc-*.deb; dpkg -i /data/kernel/*.deb'
    is "the build was tried and failed" sh -c "cat /var/lib/dkms/$P/$V/7.3*/x86_64/log/make.log | grep -q 'this kernel is not for me'"
    is "nothing is half installed" sh -c '[ -z "$(dpkg --audit)" ]'
    N=$(ls /lib/modules | grep '^7\.3\.')
    is "an empty module took its place for $N" sh -c "modinfo -k $N -F lordos_stub $M | grep -q Y"
    is "the kernel has its initrd" test -s /boot/initrd.img-$N
    is "the driver for $K is still there" sh -c "dkms status -m $P -k $K | grep -q installed && ! modinfo -k $K -F lordos_stub $M | grep -q Y"
    not "the newer kernel has no bdc_pci either" modinfo -k $N bdc_pci
    ;;
boot)
    not "with the empty module, ours isn't loaded" loaded $M
    not "there is no camera, and nothing else happens" test -e /dev/video0
    is "the log says why" said "LordOS.s driver is not built for this kernel"
    cp /root/good.c /usr/src/$P-$V/fthd_buffer.c
    is "with a driver that builds, configuring the package again brings it" sh -c "dkms remove -m $P -v $V -k $K; dpkg-reconfigure -fnoninteractive $P; ! modinfo -F lordos_stub $M | grep -q Y"
    ;;
upgrade)
    is "a newer version of the package installs" dpkg -i /data/$P-next.deb
    v=$(dpkg-query -W -f '${Version}' $P)
    is "DKMS has only the new version, for every kernel" sh -c "[ \$(dkms status -m $P | grep -c '/$v, .*installed') = \$(ls -d /lib/modules/*/build | wc -l) ] && ! dkms status -m $P | grep -qv '/$v,'"
    is "Apple's file is still there" test -s $FW/firmware.bin
    # one that dpkg gives up half way: the old version was already taken out
    rm -rf /tmp/bad; dpkg-deb -R /data/$P-next.deb /tmp/bad
    sed -i 's/^Version: .*/&.1/' /tmp/bad/DEBIAN/control; mv /tmp/bad/usr/src/$P-$v /tmp/bad/usr/src/$P-$v.1
    printf '#!/bin/sh\nexit 1\n' > /tmp/bad/DEBIAN/preinst; chmod 755 /tmp/bad/DEBIAN/preinst; dpkg-deb -b /tmp/bad /tmp/bad.deb
    not "an upgrade that fails" dpkg -i /tmp/bad.deb
    is "leaves the version that there was, installed" sh -c "[ \"\$(dpkg-query -W -f '\${Status} \${Version}' $P)\" = 'install ok installed $v' ]"
    is "with its driver, for every kernel" sh -c "[ \$(dkms status -m $P | grep -c '/$v, .*installed') = \$(ls -d /lib/modules/*/build | wc -l) ] && ! modinfo -F lordos_stub $M | grep -q Y"
    ;;
remove)
    is "the package is removed" dpkg -P $P
    is "DKMS has nothing of it" sh -c "! dkms status | grep -q $P"
    not "no module is left" sh -c "find /lib/modules -name '*facetimehd*' | grep -q ."
    not "no file is left" sh -c "ls -d /usr/src/$P* /usr/share/$P /usr/share/doc/$P $RULE /var/lib/dkms/$P 2>/dev/null | grep -q ."
    find /lib/modules/$K -name '*.ko*' ! -path '*/updates/*' -exec sha256sum {} + | sort > /root/after
    is "Debian's modules are as they were" cmp /root/before /root/after
    is "Apple's file, which the owner put there, is still there" test -s $FW/firmware.bin
    ;;
removed)
    not "after a restart ours isn't loaded" loaded $M
    not "no driver took the chip" test -e /sys/bus/pci/devices/$id/driver
    is "the kernel isn't tainted ($(cat /proc/sys/kernel/tainted))" grep -qx 0 /proc/sys/kernel/tainted
    ;;
esac
if [ -n "$(trouble)" ]; then bad "the kernel complained"; grep -B3 -A25 -m1 -E 'BUG:|Oops|WARNING:|general protection|UBSAN' /tmp/dmesg; else ok "the kernel's log has no trouble"; fi
kill $log
