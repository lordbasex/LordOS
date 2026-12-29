#!/bin/sh
# mac_drivers_test.sh — the lordos-mac-* packages (docs/MAC-DRIVERS.md): builds each one into a temporary folder and
# checks what it holds, its scripts, and that its module is only for the listed Macs. When a Debian kernel's headers are
# installed the module is compiled too, and its private structures compared with Debian's own module. It never installs
# a package and never loads a module: that is done on a throwaway VM (tests/macdrv/).
#   sh tests/mac_drivers_test.sh          (from server/; needs dpkg-deb and patch)
set -eu
cd "$(dirname "$0")/../.."
for t in dpkg-deb patch; do command -v $t >/dev/null || { echo "skipped: needs $t"; exit 77; }; done
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fails=0
# notices <source in a package>: the license's part about changed files (GPL-2.0, 2a). A third-party file that is not the
# pinned one says that LordOS changed it and when, one that is says nothing, and undoing patches/ gives the originals.
notices() {
    grep -E '^[0-9a-f]{64}  upstream/' "$1/SOURCES" | sed 's#  upstream/#  #' > "$T/sums"
    [ -s "$T/sums" ] || return 1
    while read -r sum f; do
        [ -f "$1/$f" ] || { echo "$f is not there"; return 1; }
        if [ "$(sha256sum < "$1/$f" | cut -d' ' -f1)" = "$sum" ]; then want=0; else want=1; fi
        [ "$(grep -cE 'Modified by the LordOS contributors, 20[0-9]{2}-[0-9]{2}-[0-9]{2}' "$1/$f")" = $want ] || { echo "$f"; return 1; }
    done < "$T/sums"
    rm -rf "$T/orig"; cp -r "$1" "$T/orig"
    for p in $(ls -r "$T/orig/patches"); do patch -s -R --fuzz=0 -d "$T/orig" -p1 < "$T/orig/patches/$p" || return 1; done
    (cd "$T/orig" && sha256sum -c --quiet --strict "$T/sums")
}
check() { if eval "$2"; then echo "  ok   $1"; else echo "  FAIL $1"; fails=$((fails + 1)); fi; }

# every package: pinned sources, no compiled module, honest text, scripts that never fail
for S in tools/iso/mkdeb-mac.sh tools/iso/mkdeb-mac-*.sh; do
    N=$(basename "$S" .sh); N=lordos-${N#mkdeb-}
    echo "$N:"
    D=$(sh "$S" "$T")
    check "built $(basename "$D")" '[ -f "$D" ]'
    rm -rf "$T/x"; dpkg-deb -R "$D" "$T/x"
    X=$T/x
    check "its name" '[ "$(dpkg-deb -f "$D" Package)" = "$N" ]'
    check "says it is not tested on a real Mac" 'dpkg-deb -f "$D" Description | grep -qi "not tested on a real Mac yet"'
    check "no compiled module, no program, no service" '[ -z "$(find "$X" -name "*.ko*" -o -name "*.service" -o -path "*/bin/*" -type f -o -path "*/sbin/*" -type f)" ]'
    check "a copyright file" '[ -s "$X/usr/share/doc/$N/copyright" ]'
    [ -d "$X/usr/src" ] || continue
    V=$(dpkg-deb -f "$D" Version)
    check "nothing is downloaded" '! grep -rlE "(curl|wget|git clone|https?_proxy)" "$X/DEBIAN" "$X"/usr/src/*/build.sh "$X"/usr/src/*/dkms.conf 2>/dev/null | grep -q .'
    check "the module has no alias of its own" '! grep -rqE --include="*.[ch]" "MODULE_DEVICE_TABLE|MODULE_ALIAS" "$X/usr/src/$N-$V"'
    check "the module asks for the Mac's name" 'grep -rq "dmi_check_system" "$X/usr/src/$N-$V"'
    # a DKMS that always fails: neither installing nor removing may
    mkdir -p "$T/bin"; printf '#!/bin/sh\necho "$*" >> "%s/dkms-calls"\nexit 10\n' "$T" > "$T/bin/dkms"; chmod 755 "$T/bin/dkms"
    mkdir -p "$T/mods/1.0/build/include"
    sed "s#/lib/modules/#$T/mods/#g" "$X/DEBIAN/postinst" > "$T/postinst"
    : > "$T/dkms-calls"
    check "postinst with a build that fails" 'PATH="$T/bin:$PATH" sh "$T/postinst" configure "" 2>/dev/null && grep -q "install -m $N -v $V -k 1.0" "$T/dkms-calls"'
    : > "$T/dkms-calls"
    check "an upgrade that dpkg gives up puts the driver back" 'PATH="$T/bin:$PATH" sh "$T/postinst" abort-upgrade 9.9 2>/dev/null && grep -q "install -m $N -v $V -k 1.0" "$T/dkms-calls"'
    [ ! -d "$X/usr/src/$N-$V/patches" ] || check "every changed file says so with its date, and the patches undo it" 'notices "$X/usr/src/$N-$V"'
    check "prerm with a DKMS that fails" 'PATH="$T/bin:$PATH" sh "$X/DEBIAN/prerm" remove'
done

echo "files made from somebody else's, with no copy of the original here:"
for f in audio/cs8409-mac.h bluetooth/hci-bcm-mac.c touchbar/hid-touchbar-mac.c audio12/cs4208-mac.c audio12/cs4208-mac.h audio12/desktop/lordos-macbook12.conf audio12/desktop/lordos-macbook12-speaker.conf; do
    check "$f says that LordOS changed it, and when" 'head -40 "drivers/mac/$f" | grep -qiE "changed by the LordOS contributors, 20[0-9]{2}-[0-9]{2}-[0-9]{2}"'
done
check "the packages with pinned files have their patches" '[ -d "$(sh tools/iso/mkdeb-mac-camera.sh "$T" >/dev/null; rm -rf "$T/x"; dpkg-deb -R "$T"/lordos-mac-camera_*.deb "$T/x"; echo "$T"/x/usr/src/*/patches)" ] && [ -d "$(rm -rf "$T/x"; dpkg-deb -R "$T"/lordos-mac-audio_*.deb "$T/x"; echo "$T"/x/usr/src/*/patches)" ]'

echo "lordos-mac-audio, the module:"
D=$(sh tools/iso/mkdeb-mac-audio.sh "$T"); rm -rf "$T/x"; dpkg-deb -R "$D" "$T/x"; A=$(echo "$T"/x/usr/src/lordos-mac-audio-*)
for m in MacBookPro13,1 MacBookPro13,2 MacBookPro13,3 MacBookPro14,1 MacBookPro14,2 MacBookPro14,3 iMac18,1 iMac18,2 iMac18,3 iMac19,1 iMac19,2; do
    check "$m is in the list" "grep -q 'MAC(\"$m\")' \"$A/cs8409-mac.c\""
done
check "the udev rule has the same list" '[ "$(grep -o "product_name}==\"[^\"]*" "$T"/x/usr/lib/udev/rules.d/79-lordos-mac-audio.rules)" = "product_name}==\"MacBookPro13,[123]|MacBookPro14,[123]|iMac18,[123]|iMac19,[12]" ]'
check "nothing in modprobe.d: other computers would try the module" '[ ! -e "$T/x/usr/lib/modprobe.d" ] && [ ! -e "$T/x/etc" ]'
check "an unknown kernel series is refused" '! (cd "$A" && ./build.sh 6.18.5+deb13-amd64 /nonexistent) 2>/dev/null'
K=$(ls -d /usr/src/linux-headers-6.12.*+deb13-amd64 2>/dev/null | sort -V | tail -1)
if [ -z "$K" ] || ! command -v make >/dev/null; then
    echo "  skipped: compiling needs make and Debian's linux-headers-amd64"
else
    R=${K#/usr/src/linux-headers-}
    check "it compiles for $R" '(cd "$A" && nice ./build.sh "$R" "$K") > "$T/log" 2>&1 || { tail -20 "$T/log"; false; }'
    check "without warnings" '! grep -q "warning:" "$T/log"'
    # issue 193 of snd_hda_macbookpro: a different hda_gen_spec loads and then crashes
    G=$(ls /lib/modules/$R/kernel/sound/pci/hda/snd-hda-codec-generic.ko* 2>/dev/null | head -1)
    if command -v pahole >/dev/null && [ -n "$G" ] && command -v xz >/dev/null; then
        case "$G" in *.xz) xz -dc "$G" > "$T/g.ko" ;; *) cp "$G" "$T/g.ko" ;; esac
        for s in hda_gen_spec hda_jack_tbl hda_codec auto_pin_cfg nid_path; do
            pahole --btf_base "$K/vmlinux" -C $s "$T/g.ko" > "$T/a" 2>/dev/null || true
            pahole --btf_base "$K/vmlinux" -C $s "$A/snd-hda-codec-cs8409-mac.ko" > "$T/b" 2>/dev/null || true
            check "layout: struct $s is Debian's" '[ -s "$T/a" ] && cmp -s "$T/a" "$T/b"'
        done
    else
        echo "  skipped: the layout needs pahole, xz and Debian's kernel $R"
    fi
    # the empty module that takes the driver's place, so that a build that fails can't stop a kernel's installation
    check "a build that fails leaves an empty module and no error" '(cd "$A" && nice ./dkms-build.sh snd-hda-codec-cs8409-mac 6.18.5+deb13-amd64 "$K") > "$T/log" 2>&1 && grep -q "lordos_stub=Y" "$A/snd-hda-codec-cs8409-mac.ko"'
    # a kernel whose private interface changed: the same headers with one other checksum
    mkdir "$T/k"; for f in "$K"/* "$K"/.config "$K"/.kernelvariables; do ln -s "$f" "$T/k/"; done
    rm "$T/k/Module.symvers"; sed 's/^0x[0-9a-f]*\(\tsnd_hda_gen_spec_init\t\)/0x00000001\1/' "$K/Module.symvers" > "$T/k/Module.symvers"
    rm -f "$A"/*.ko
    check "a kernel with another private interface is refused" '! (cd "$A" && nice ./build.sh "$R" "$T/k") > "$T/log" 2>&1 && grep -q "private sound interface changed" "$T/log" && [ ! -e "$A/snd-hda-codec-cs8409-mac.ko" ]'
    # issue 193 itself: private headers with one field missing
    cp "$A/kernel-6.12/hda_auto_parser.h" "$T/h"; sed -i '/int order;/d' "$A/kernel-6.12/hda_auto_parser.h"
    check "headers with a field missing are refused" '! cmp -s "$T/h" "$A/kernel-6.12/hda_auto_parser.h" && ! (cd "$A" && nice ./build.sh "$R" "$K") > "$T/log" 2>&1 && grep -q "private sound interface changed" "$T/log"'
fi

echo "lordos-mac-touchbar, the module:"
D=$(sh tools/iso/mkdeb-mac-touchbar.sh "$T"); rm -rf "$T/x"; dpkg-deb -R "$D" "$T/x"; A=$(echo "$T"/x/usr/src/lordos-mac-touchbar-*)
check "exactly the four Macs with a T1 chip" '[ "$(grep -o "MAC(\"[^\"]*\"" "$A/hid-touchbar-mac.c" | cut -d\" -f2 | tr "\n" " ")" = "MacBookPro13,2 MacBookPro13,3 MacBookPro14,2 MacBookPro14,3 " ]'
check "the udev rule loads it only on the same four" '[ "$(grep -h "kmod load" "$T"/x/usr/lib/udev/rules.d/*.rules | grep -cv "sys_vendor}==\"Apple Inc.\", ATTR{\[dmi/id\]product_name}==\"MacBookPro13,2|MacBookPro13,3|MacBookPro14,2|MacBookPro14,3\"")" = 0 ]'
command -v udevadm >/dev/null && check "the udev rule is valid" 'udevadm verify "$T"/x/usr/lib/udev/rules.d/40-lordos-mac-touchbar.rules >/dev/null 2>&1'
check "nothing but that rule loads the module" '[ ! -e "$T/x/usr/lib/modprobe.d" ] && [ ! -e "$T/x/usr/lib/modules-load.d" ]'
if [ -n "$K" ] && command -v make >/dev/null; then
    check "it compiles for $R" '(cd "$A" && nice ./build.sh "$R" "$K") > "$T/log" 2>&1 || { tail -20 "$T/log"; false; }'
    check "without warnings" '! grep -q "warning:" "$T/log"'
    mv "$A/hid-touchbar-mac.c" "$T/c"; echo "#error" > "$A/hid-touchbar-mac.c"
    check "a build that fails leaves an empty module and no error" '(cd "$A" && nice ./dkms-build.sh hid-touchbar-mac "$R" "$K") > "$T/log" 2>&1 && grep -q "lordos_stub=Y" "$A/hid-touchbar-mac.ko"'
fi

echo "lordos-mac-bluetooth, the module:"
D=$(sh tools/iso/mkdeb-mac-bluetooth.sh "$T"); rm -rf "$T/x"; dpkg-deb -R "$D" "$T/x"; A=$(echo "$T"/x/usr/src/lordos-mac-bluetooth-*)
L=$(grep -oE 'MAC\("[^"]*"\)' "$A/hci-bcm-mac.c" | tr '\n' ' ')
# MacBook8,1 and the Touch Bar models have the same device and must stay with the kernel's driver
check "the list is the four Macs and no other" '[ "$L" = "MAC(\"MacBook9,1\") MAC(\"MacBook10,1\") MAC(\"MacBookPro13,1\") MAC(\"MacBookPro14,1\") " ]'
U=$T/x/usr/lib/udev/rules.d/79-lordos-mac-bluetooth.rules
check "only a udev rule loads it, with the same list" '[ ! -e "$T/x/usr/lib/modprobe.d" ] && [ "$(grep -v "^#" "$U" | sed "s/.*product_name}==.\([^\"]*\).*/\1/" | tr "|" "\n")" = "$(echo "$L" | grep -o "Mac[^\"]*")" ]'
if command -v udevadm >/dev/null; then check "udev accepts the rule" 'udevadm verify --resolve-names=never "$U" >/dev/null 2>&1'; fi
check "an unknown kernel series is refused" '! (cd "$A" && ./build.sh 6.18.5+deb13-amd64 /nonexistent) 2>/dev/null'
if [ -z "$K" ] || ! command -v make >/dev/null; then
    echo "  skipped: compiling needs make and Debian's linux-headers-amd64"
else
    check "it compiles for $R" '(cd "$A" && nice ./dkms-build.sh hci-bcm-mac "$R" "$K") > "$T/log" 2>&1 && ! grep -q "lordos_stub=Y" "$A/hci-bcm-mac.ko" || { tail -20 "$T/log"; false; }'
    check "without warnings" '! grep -q "warning:" "$T/log"'
    check "it needs nothing of hci_uart, which would load first" '! strings "$A/hci-bcm-mac.ko" | grep "^depends=" | grep -q hci_uart'
    check "a build that fails leaves an empty module and no error" '(cd "$A" && nice ./dkms-build.sh hci-bcm-mac 6.18.5+deb13-amd64 "$K") > "$T/log" 2>&1 && grep -q "lordos_stub=Y" "$A/hci-bcm-mac.ko"'
fi

echo "lordos-mac-audio12, the module and the desktop's part:"
D=$(sh tools/iso/mkdeb-mac-audio12.sh "$T"); rm -rf "$T/x"; dpkg-deb -R "$D" "$T/x"; A=$(echo "$T"/x/usr/src/lordos-mac-audio12-*); X=$T/x
for m in MacBook8,1 MacBook9,1 MacBook10,1; do
    check "$m is in the module's list and in udev's" "grep -q 'MAC(\"$m\")' \"$A/cs4208-mac.c\" && grep -qE '==\"([^\"]*\|)?$m(\||\")' \"$X/usr/lib/udev/rules.d/70-lordos-mac-audio12.rules\""
done
check "no modprobe file: another computer never tries the module" '[ ! -e "$X/usr/lib/modprobe.d" ] && [ ! -e "$X/etc" ]'
check "the only udev rule that loads anything asks for Apple and the model first" '[ "$(grep -v "^#" "$X"/usr/lib/udev/rules.d/* | grep -cE "RUN|PROGRAM|IMPORT")" = 1 ] && grep -q "sys_vendor}==\"Apple Inc.\".*product_name}==.*RUN" "$X"/usr/lib/udev/rules.d/* && ! grep -vE "^#|^\$" "$X"/usr/lib/udev/rules.d/* | grep -qv "Apple Inc."'
check "the driver writes no register that isn't known" '! grep -nE "cs_coef_set\(codec, 0x(1[0-9a-e]|2|4|5|6|7)" "$A/cs4208-mac.c"'
check "an unknown kernel series is refused" '! (cd "$A" && ./build.sh 6.18.5+deb13-amd64 /nonexistent) 2>/dev/null'
if command -v cc >/dev/null; then
    check "samples, volumes and models (mac_audio12_test.c)" 'cc -O2 -Wall -Wextra -Werror -o "$T/a12" server/tests/mac_audio12_test.c -lm && "$T/a12" > "$T/log" || { cat "$T/log"; false; }'
fi
if [ -z "$K" ] || ! command -v make >/dev/null; then
    echo "  skipped: compiling needs make and Debian's linux-headers-amd64"
else
    check "it compiles for $R" '(cd "$A" && nice ./build.sh "$R" "$K") > "$T/log" 2>&1 || { tail -20 "$T/log"; false; }'
    check "without warnings" '! grep -q "warning:" "$T/log"'
    if command -v pahole >/dev/null && [ -s "$T/g.ko" ]; then
        for s in hda_gen_spec hda_jack_tbl hda_codec auto_pin_cfg; do
            pahole --btf_base "$K/vmlinux" -C $s "$T/g.ko" > "$T/a" 2>/dev/null || true
            pahole --btf_base "$K/vmlinux" -C $s "$A/snd-hda-codec-cs4208-mac.ko" > "$T/b" 2>/dev/null || true
            check "layout: struct $s is Debian's" '[ -s "$T/a" ] && cmp -s "$T/a" "$T/b"'
        done
    fi
    rm -f "$A"/*.ko
    check "a kernel with another private interface is refused" '! (cd "$A" && nice ./build.sh "$R" "$T/k") > "$T/log" 2>&1 && grep -q "private sound interface changed" "$T/log" && [ ! -e "$A/snd-hda-codec-cs4208-mac.ko" ]'
    check "and leaves an empty module and no error" '(cd "$A" && nice ./dkms-build.sh snd-hda-codec-cs4208-mac "$R" "$T/k") > "$T/log" 2>&1 && grep -q "lordos_stub=Y" "$A/snd-hda-codec-cs4208-mac.ko"'
fi
echo "lordos-mac-camera, the module:"
D=$(sh tools/iso/mkdeb-mac-camera.sh "$T"); rm -rf "$T/x"; dpkg-deb -R "$D" "$T/x"; A=$(echo "$T"/x/usr/src/lordos-mac-camera-*)
U=$T/x/usr/lib/udev/rules.d/79-lordos-mac-camera.rules
check "the list is the fifteen Macs with this camera" '[ "$(grep -oE "MAC\(\"[^\"]*\"" "$A/fthd_drv.c" | cut -d\" -f2 | tr "\n" " ")" = "MacBookAir6,1 MacBookAir6,2 MacBookAir7,1 MacBookAir7,2 MacBookPro11,1 MacBookPro11,2 MacBookPro11,3 MacBookPro11,4 MacBookPro11,5 MacBookPro12,1 MacBookPro13,1 MacBookPro14,1 MacBook8,1 MacBook9,1 MacBook10,1 " ]'
check "the udev rule has the same list" '[ "$(grep -o "product_name}==\"[^\"]*" "$U")" = "product_name}==\"MacBookAir6,[12]|MacBookAir7,[12]|MacBookPro11,[1-5]|MacBookPro12,1|MacBookPro13,1|MacBookPro14,1|MacBook8,1|MacBook9,1|MacBook10,1" ]'
check "and only with the camera's chip, on Apple's computers, with the file there" 'for w in "ATTR{vendor}!=\"0x14e4\"" "ATTR{device}!=\"0x1570\"" "ATTR{\[dmi/id\]sys_vendor}!=\"Apple Inc.\"" "TEST!=\"/lib/firmware/facetimehd/firmware.bin\""; do grep -q "^$w, GOTO=" "$U" || exit 1; done'
if command -v udevadm >/dev/null; then check "udev accepts the rule" 'udevadm verify --resolve-names=never "$U" >/dev/null 2>&1'; fi
check "nothing but that rule loads the module" '[ ! -e "$T/x/usr/lib/modprobe.d" ] && [ ! -e "$T/x/usr/lib/modules-load.d" ] && [ ! -e "$T/x/etc" ]'
check "nothing of Apple's: no file but text, and none in the folder for firmware" '[ ! -e "$T/x/usr/lib/firmware" ] && [ ! -e "$T/x/lib" ] && [ -z "$(find "$T/x" -type f -size +0 -exec grep -LI . {} +)" ]'
check "every patch says why" 'for p in drivers/mac/camera/patches/*.patch; do [ "$(sed -n "/^Subject:/,/^---$/p" "$p" | grep -vcE "^(Subject:|---|Signed-off-by:|)$|^ ")" -ge 2 ] || { echo "$p"; exit 1; }; done'
if [ -n "$K" ] && command -v make >/dev/null; then
    check "it compiles for $R" '(cd "$A" && nice ./build.sh "$R" "$K") > "$T/log" 2>&1 || { tail -20 "$T/log"; false; }'
    check "without warnings" '! grep -q "warning:" "$T/log"'
    check "it asks for no file by itself: initramfs would warn on every kernel" '! strings "$A/facetimehd-mac.ko" | grep -q "^firmware="'
    mv "$A/fthd_hw.c" "$T/c"; echo "#error" > "$A/fthd_hw.c"
    check "a build that fails leaves an empty module and no error" '(cd "$A" && nice ./dkms-build.sh facetimehd-mac "$R" "$K") > "$T/log" 2>&1 && grep -q "lordos_stub=Y" "$A/facetimehd-mac.ko"'
fi
[ "$fails" = 0 ] && echo "mac-drivers-test: all passed" || { echo "mac-drivers-test: $fails failed"; exit 1; }
