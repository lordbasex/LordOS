#!/bin/sh
# vm.sh — a throwaway Debian 13 VM where the lordos-mac-* packages are really installed and their modules loaded, with
# the DMI name of a Mac or of a PC (docs/MAC-DRIVERS.md). Never on a real machine's own kernel: a bad module hangs it.
#   vm.sh make <folder>                                    a disk with Debian 13, its kernel and headers, and DKMS (no root)
#   vm.sh run <folder> <data folder> <DMI product> [kernel release]
#       boots it with a copy of <data folder> as /data, runs /data/run.sh as root, prints what it says and turns off.
#       VM_ARGS: more arguments for QEMU, without spaces inside any (bluetooth.sh adds a serial port).
#       VM_APPEND: more for the kernel's command line.
#       <DMI product>: PC, or a Mac's name such as MacBookPro14,3. The disk keeps its changes between runs.
#   vm.sh fresh <folder>                                   back to the disk as "make" left it
# Needs mmdebstrap, qemu-system-x86, e2fsprogs, libarchive13t64 and /dev/kvm; about 6 GB in <folder>; 2 CPUs, 2 GB, user-mode network.
set -eu
CMD=${1:?usage: vm.sh make|run|fresh <folder> ...}
F=$(cd "${2:?which folder?}" && pwd)
PATH=$PATH:/usr/sbin:/sbin
TMPDIR=$F
export TMPDIR
# the kernel and initrd of the disk, for qemu's -kernel
boot_files() {
    for r in $(debugfs -R 'ls -p /boot' "$F/disk.img" 2>/dev/null | cut -d/ -f6 | sed -n 's/^vmlinuz-//p'); do
        for f in vmlinuz initrd.img; do debugfs -R "dump /boot/$f-$r $F/$f-$r" "$F/disk.img" 2>/dev/null; done
        echo "$r"
    done
}
case "$CMD" in
make)
    nice -n 15 mmdebstrap --mode=unshare --variant=minbase --skip=output/dev --include=systemd-sysv,udev,kmod,dkms,gcc,make,patch,linux-image-amd64,linux-headers-amd64,initramfs-tools,xz-utils,iproute2,ca-certificates,procps,pciutils,python3-minimal,alsa-utils \
        --customize-hook='echo macvm > "$1/etc/hostname"; echo "/dev/vda / ext4 defaults 0 1" > "$1/etc/fstab"' \
        --customize-hook='mkdir "$1/data"; printf "[Unit]\nAfter=multi-user.target\n[Service]\nType=oneshot\nStandardOutput=tty\nStandardError=tty\nTTYPath=/dev/ttyS0\nExecStart=/bin/sh -c \"mount /dev/vdb /data; sh /data/run.sh; echo VM-END; sync; systemctl --no-block poweroff\"\n[Install]\nWantedBy=multi-user.target\n" > "$1/etc/systemd/system/vmtest.service"; chroot "$1" systemctl enable vmtest.service' \
        --customize-hook='printf "[Match]\nType=ether\n[Network]\nDHCP=yes\n" > "$1/etc/systemd/network/10.network"; chroot "$1" systemctl enable systemd-networkd' \
        trixie "$F/rootfs.tar" "deb http://deb.debian.org/debian trixie main" "deb http://security.debian.org/debian-security trixie-security main"
    rm -f "$F/disk.img"
    mke2fs -q -t ext4 -d "$F/rootfs.tar" "$F/disk.img" 8G
    cp --sparse=always "$F/disk.img" "$F/disk.fresh.img"
    boot_files ;;
fresh)
    cp --sparse=always "$F/disk.fresh.img" "$F/disk.img" ;;
run)
    DATA=${3:?which data folder?} PRODUCT=${4:?which DMI product?}
    R=${5:-$(boot_files | sort -V | tail -1)}
    boot_files >/dev/null
    [ -f "$F/initrd.img-$R" ] || { echo "no kernel $R on the disk" >&2; exit 1; }
    rm -f "$F/data.img"
    mke2fs -q -t ext4 -d "$DATA" "$F/data.img" "${VM_DATA:-1500M}"
    case "$PRODUCT" in PC) VENDOR="LordOS test" ;; *) VENDOR="Apple Inc." ;; esac
    nice -n 10 timeout "${VM_TIMEOUT:-900}" qemu-system-x86_64 -enable-kvm -cpu host -smp 2 -m 2048 -nodefaults -display none -no-reboot \
        -kernel "$F/vmlinuz-$R" -initrd "$F/initrd.img-$R" -append "root=/dev/vda rw console=ttyS0 loglevel=4 panic=1 systemd.show_status=false systemd.mask=serial-getty@ttyS0.service ${VM_APPEND:-}" \
        -drive "file=$F/disk.img,format=raw,if=virtio,cache=unsafe" -drive "file=$F/data.img,format=raw,if=virtio,cache=unsafe" \
        -nic user,model=virtio-net-pci -device intel-hda -device hda-duplex,audiodev=a -audiodev none,id=a \
        -smbios "type=1,manufacturer=$VENDOR,product=$(echo "$PRODUCT" | sed 's/,/,,/g')" -serial stdio ${VM_ARGS:-} ;;
*) echo "unknown: $CMD" >&2; exit 1 ;;
esac
