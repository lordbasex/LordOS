#!/bin/sh
# The lending of a YubiKey's keyboard interface with the kernel's own hidraw, in a virtual machine of its own: no USB, no network, no disk (tests/otplend_vm.c);
# and then a vault opened so with lord-vault's own program (tests/otpfull_vm.c). Never on the computer itself. usage: tests/otplend_vm.sh [kernel version]; from server/
set -e
K=${1:-$(uname -r)}
M=/usr/lib/modules/$K/kernel/drivers/hid
[ -e /dev/kvm ] && [ -r "/boot/vmlinuz-$K" ] && command -v qemu-system-x86_64 >/dev/null && command -v cpio >/dev/null || { echo "skipped: needs KVM, qemu-system-x86, cpio and the kernel in /boot"; exit 0; }
d=$(mktemp -d build/otplend-XXXXXX)
trap 'rm -r "$d"' EXIT
COMMON="src/vault/otpkey.c src/vault/otpdev.c src/vault/vcrypto.c src/pkg/crypto.c src/sec/sandbox.c src/sec/cgroup.c"
one() {                                                      # test, its other sources, flags, memory when lord-vault goes too
    mkdir "$d/r"
    ${CC:-cc} -D_GNU_SOURCE -std=c11 -O1 -Wall -Wextra -static -Isrc -Itests -Ibuild/gen -isystem ../third_party/monocypher $3 -o "$d/r/init" "$1" $COMMON $2 -lpthread -lm
    for f in hid.ko hid-generic.ko uhid.ko; do
        if [ -e "$M/$f" ]; then cp "$M/$f" "$d/r/$f"; elif [ -e "$M/$f.xz" ]; then xz -dc "$M/$f.xz" > "$d/r/$f"; elif [ -e "$M/$f.zst" ]; then zstd -qdc "$M/$f.zst" > "$d/r/$f"; fi
    done
    if [ -n "$4" ]; then
        cp build/lord-vault "$d/r/lord-vault"
        for l in $(ldd build/lord-vault | grep -o '/[^ ]*'); do mkdir -p "$d/r$(dirname "$l")"; cp -L "$l" "$d/r$l"; done
    fi
    (cd "$d/r" && find . | cpio -o -H newc --quiet) > "$d/i.cpio"
    timeout 150 qemu-system-x86_64 -nodefaults -no-user-config -enable-kvm -m "${4:-256}" -smp 1 -nographic -serial stdio -no-reboot -kernel "/boot/vmlinuz-$K" -initrd "$d/i.cpio" -append 'console=ttyS0 quiet panic=-1' | tee "$d/said"
    n=$(tr -d '\r' < "$d/said" | sed -n 's/^otp[a-z]*-vm: \([0-9]*\)\/\([0-9]*\)$/\1 \2/p')
    rm -r "$d/r"
    [ -n "$n" ] && [ "${n% *}" = "${n#* }" ]
}
one tests/otplend_vm.c tests/import_smem_shim.c
[ -x build/lord-vault ] || { echo "skipped the second half: needs build/lord-vault"; exit 0; }
one tests/otpfull_vm.c "src/sec/brokerotp.c src/vault/vclient.c src/vault/vplace.c src/vault/vlist.c src/vault/vwire.c src/vault/fidodev.c src/fsops.c src/sec/json.c src/vault/smem.c src/vault/kdbx.c src/vault/kdbxw.c src/vault/twofish.c src/vault/xmlmini.c src/vault/vimport.c src/vault/csvp.c src/vault/vjson.c build/obj/vault/monocypher.o build/obj/vault/vstb.o" "-DVPLACE_TEST" 1024
