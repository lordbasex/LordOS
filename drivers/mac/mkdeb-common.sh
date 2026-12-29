# drivers/mac/mkdeb-common.sh — shared by tools/iso/mkdeb-mac-*.sh (sourced, from the repository root). docs/MAC-DRIVERS.md.
# mac_version: LordOS's version. mac_sources <folder>: the third-party files are the pinned ones (SOURCES).
# mac_patches <folder> <destination>: applies the folder's patches/ to the third-party files already copied there, and leaves
# the patches beside them, so that whoever has the package can see what was changed and undo it. The license (GPL-2.0, 2a)
# wants every changed file to say so with its date: a patch adds that line, and tests/mac_drivers_test.sh looks for it.
# mac_dkms_scripts <package> <module>: dkms-build.sh and stub.c (DKMS's MAKE is "./dkms-build.sh <module> ${kernelver}
# ${kernel_source_dir}"), and DEBIAN/postinst and prerm, which build the module for each installed kernel and take it
# away again ($T: the package's tree, $V: its version). A build that fails is reported and never fails the package:
# the machine goes on as it was without the module.
mac_version() { sed -n 's/.*"version": *"\([0-9.]*\).*/\1/p' package.json | head -1; }
mac_sources() { (cd "$1" && grep -v '^#' SOURCES | sha256sum -c --quiet --strict) || { echo "$1: a file is not the pinned one (SOURCES)" >&2; exit 1; }; }
mac_patches() {
    mkdir "$2/patches"
    for p in "$1"/patches/*.patch; do patch -s --fuzz=0 -d "$2" -p1 < "$p" || exit 1; cp "$p" "$2/patches/"; done
}
mac_dkms_scripts() {
    cp drivers/mac/dkms-build.sh drivers/mac/stub.c "$T/usr/src/$1-$V/"
    chmod 755 "$T/usr/src/$1-$V/dkms-build.sh"; chmod 644 "$T/usr/src/$1-$V/stub.c"
    cat > "$T/DEBIAN/postinst" <<C
#!/bin/sh
set -e
# abort-*: dpkg gave up half way and this version stays, but its prerm has already taken the module away
case "\$1" in configure|abort-upgrade|abort-remove|abort-deconfigure) ;; *) exit 0 ;; esac
dkms add -m $1 -v $V >/dev/null 2>&1 || true
for d in /lib/modules/*/build; do
    [ -e "\$d/include" ] || continue
    k=\${d#/lib/modules/}; k=\${k%/build}
    if ! dkms install -m $1 -v $V -k "\$k" </dev/null || modinfo -k "\$k" -F lordos_stub $2 2>/dev/null | grep -q Y; then
        echo "$1: no driver for the kernel \$k; everything else works as before" >&2
    fi
done
exit 0
C
    cat > "$T/DEBIAN/prerm" <<C
#!/bin/sh
set -e
case "\$1" in remove|upgrade|deconfigure) dkms remove -m $1 -v $V --all >/dev/null 2>&1 || true ;; esac
exit 0
C
    chmod 755 "$T/DEBIAN/postinst" "$T/DEBIAN/prerm"
}
