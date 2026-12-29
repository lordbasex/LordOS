#!/bin/sh
# build.sh <folder> — QEMU of Debian 13 with fakecam.c in it, for camera.sh: <folder>/qemu-system-x86_64. Only x86-64 and
# user-mode network. It is QEMU's own source from Debian (SHA-256 below, as Debian's signed index gives it); nothing is
# installed. Needs meson, ninja, gcc, libglib2.0-dev, libpixman-1-dev, flex, bison and libslirp-dev (its .deb is unpacked in
# the folder when it isn't installed); about 1.5 GB and ten minutes.
set -eu
H=$(cd "$(dirname "$0")" && pwd)
F=$(mkdir -p "${1:?which folder?}" && cd "$1" && pwd)
V=10.0.13 SUM=6a0888e806c2ffc0c5f0733e974f9aea55491950d3c47c98669c8b236dde59ae
cd "$F"
if [ ! -d qemu-$V ]; then
    [ -f q.tar.xz ] || curl -sSfL -o q.tar.xz "https://deb.debian.org/debian/pool/main/q/qemu/qemu_$V+ds.orig.tar.xz"
    echo "$SUM  q.tar.xz" | sha256sum -c --quiet
    tar xf q.tar.xz
fi
if ! pkg-config --exists slirp; then
    L=$F/slirp/usr/lib/x86_64-linux-gnu
    if [ ! -d "$L" ]; then
        mkdir -p slirp && (cd slirp && apt-get download libslirp-dev && dpkg-deb -x libslirp-dev_*.deb .)
        sed -i "s#^prefix=.*#prefix=$F/slirp/usr#" "$L/pkgconfig/slirp.pc"
        ln -sf /usr/lib/x86_64-linux-gnu/libslirp.so.0 "$L/libslirp.so"
    fi
    export PKG_CONFIG_PATH="$L/pkgconfig"
fi
cd qemu-$V
cp "$H/fakecam.c" hw/misc/edu.c             # in the place of QEMU's teaching device, which is built anyway
if [ ! -f build/build.ninja ]; then
    sed -i '/^pycotap/d' pythondeps.toml     # only for QEMU's own tests
    sed -i 's/^if unpack_edk2_blobs/if false and unpack_edk2_blobs/' pc-bios/meson.build     # not in Debian's source
    nice ./configure --target-list=x86_64-softmmu --without-default-features --enable-kvm --enable-slirp --enable-tcg --disable-docs --disable-install-blobs > "$F/configure.log" 2>&1
fi
nice ninja -C build -j"${JOBS:-4}" qemu-system-x86_64 > "$F/ninja.log" 2>&1 || { tail -20 "$F/ninja.log"; exit 1; }
cp --remove-destination build/qemu-system-x86_64 "$F/"
echo "$F/qemu-system-x86_64"
