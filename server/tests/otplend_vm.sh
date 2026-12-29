#!/bin/sh
# The lending of a YubiKey's keyboard interface with the kernel's own hidraw, in a virtual machine of its own: 256 MB, no USB, no network, no disk (tests/otplend_vm.c).
# Never on the computer itself. usage: tests/otplend_vm.sh [kernel version]; from server/
set -e
K=${1:-$(uname -r)}
M=/usr/lib/modules/$K/kernel/drivers/hid
[ -e /dev/kvm ] && [ -r "/boot/vmlinuz-$K" ] && command -v qemu-system-x86_64 >/dev/null && command -v cpio >/dev/null || { echo "skipped: needs KVM, qemu-system-x86, cpio and the kernel in /boot"; exit 0; }
d=$(mktemp -d build/otplend-XXXXXX)
trap 'rm -r "$d"' EXIT
mkdir "$d/r"
${CC:-cc} -D_GNU_SOURCE -std=c11 -O1 -Wall -Wextra -static -Isrc -Itests -o "$d/r/init" tests/otplend_vm.c src/vault/otpkey.c src/vault/otpdev.c src/vault/vcrypto.c src/pkg/crypto.c tests/import_smem_shim.c \
    src/sec/sandbox.c src/sec/cgroup.c -lpthread
for f in hid.ko hid-generic.ko uhid.ko; do
    if [ -e "$M/$f" ]; then cp "$M/$f" "$d/r/$f"; elif [ -e "$M/$f.xz" ]; then xz -dc "$M/$f.xz" > "$d/r/$f"; elif [ -e "$M/$f.zst" ]; then zstd -qdc "$M/$f.zst" > "$d/r/$f"; fi
done
(cd "$d/r" && find . | cpio -o -H newc --quiet) > "$d/i.cpio"
timeout 120 qemu-system-x86_64 -nodefaults -no-user-config -enable-kvm -m 256 -smp 1 -nographic -serial stdio -no-reboot -kernel "/boot/vmlinuz-$K" -initrd "$d/i.cpio" -append 'console=ttyS0 quiet panic=-1' | tee "$d/said"
n=$(tr -d '\r' < "$d/said" | sed -n 's/^otplend-vm: \([0-9]*\)\/\([0-9]*\)$/\1 \2/p')
[ -n "$n" ] && [ "${n% *}" = "${n#* }" ]
