#!/bin/sh
# kernel-check.sh — does a Raspberry Pi image's kernel have what LordOS's isolation and firewall need? (GitHub #636)
#
#   . tools/rpi/kernel-check.sh          for build-img.sh: the functions below
#   sh tools/rpi/kernel-check.sh FLAVOUR CONFIG_FILE     the same check by hand; 1 when a release can't use that kernel
#
# A release (RELEASE=1 or REQUIRE_SIGNED_CODE=1, docs/RELEASING.md) for the Raspberry Pi 5 (rpi-2712) stops without
# LordOS's kernel: Raspberry Pi's own has no Landlock, no BPF LSM and no BTF. The Raspberry Pi 4's (rpi-v8) is Raspberry
# Pi's own, so there, and in a build that isn't a release, it is a warning.
kc_release() { [ "${RELEASE:-0}" != 0 ] || [ "${REQUIRE_SIGNED_CODE:-0}" != 0 ]; }
kc_must() { [ "$1" = 2712 ] && kc_release; }           # FLAVOUR: is a gap an error?
# kc_gaps CONFIG_FILE: the options that kernel lacks, one line ("" when it has them all; all of them without the file)
kc_gaps() {
    kc_g=
    for kc_o in CONFIG_SECURITY_LANDLOCK CONFIG_BPF_LSM CONFIG_DEBUG_INFO_BTF CONFIG_CGROUP_BPF CONFIG_BPF_SYSCALL; do
        grep -q "^$kc_o=y" "$1" 2>/dev/null || kc_g="$kc_g${kc_g:+ }$kc_o"
    done
    printf '%s' "$kc_g"
}
# kc_check FLAVOUR CONFIG_FILE: says it; 1 when this build must stop
kc_check() {
    kc_m=$(kc_gaps "$2")
    [ -n "$kc_m" ] || { echo "   kernel rpi-$1: Landlock, BPF, BPF LSM and BTF built in"; return 0; }
    if kc_must "$1"; then
        echo "build-img.sh: a release image for the Raspberry Pi 5 needs LordOS's kernel; this one lacks: $kc_m" >&2
        echo "build-img.sh: build it first: tools/rpi/build-kernel.sh (docs/RASPBERRY.md)" >&2
        return 1
    fi
    echo "   WARNING: kernel rpi-$1 lacks $kc_m: weaker isolation, or saved firewall rules not in force, on that board" >&2
}
case "${0##*/}" in kernel-check.sh) [ $# = 2 ] || { echo "usage: kernel-check.sh 2712|v8 CONFIG_FILE" >&2; exit 2; }; kc_check "$1" "$2" ;; esac
