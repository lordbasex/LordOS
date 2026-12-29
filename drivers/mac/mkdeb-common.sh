# drivers/mac/mkdeb-common.sh — shared by tools/iso/mkdeb-mac-*.sh (sourced, from the repository root). docs/MAC-DRIVERS.md.
# mac_version: LordOS's version. mac_sources <folder>: the third-party files are the pinned ones (SOURCES).
# mac_dkms_scripts <package> <module>: dkms-build.sh and stub.c (DKMS's MAKE is "./dkms-build.sh <module> ${kernelver}
# ${kernel_source_dir}"), and DEBIAN/postinst and prerm, which build the module for each installed kernel and take it
# away again ($T: the package's tree, $V: its version). A build that fails is reported and never fails the package:
# the machine goes on as it was without the module.
mac_version() { sed -n 's/.*"version": *"\([0-9.]*\).*/\1/p' package.json | head -1; }
mac_sources() { (cd "$1" && grep -v '^#' SOURCES | sha256sum -c --quiet --strict) || { echo "$1: a file is not the pinned one (SOURCES)" >&2; exit 1; }; }
mac_dkms_scripts() {
    cp drivers/mac/dkms-build.sh drivers/mac/stub.c "$T/usr/src/$1-$V/"
    chmod 755 "$T/usr/src/$1-$V/dkms-build.sh"; chmod 644 "$T/usr/src/$1-$V/stub.c"
    cat > "$T/DEBIAN/postinst" <<C
#!/bin/sh
set -e
[ "\$1" = configure ] || exit 0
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
