#!/bin/sh
# rpi_kernel_check_test.sh — tools/rpi/kernel-check.sh (GitHub #636): a release image for the Raspberry Pi 5 stops without
# LordOS's kernel; the Raspberry Pi 4's, and a build that isn't a release, only warn. Made-up kernel configurations, and the
# real one of LordOS's kernel kept in the repository. Run from anywhere.
cd "$(dirname "$0")/../.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/rpikc.XXXXXX") || exit 1
trap 'rm -f "$T"/*; rmdir "$T"' EXIT
n=0 bad=0
# is NAME WANTED_EXIT WANTED_TEXT [VAR=VALUE] FLAVOUR CONFIG
is() {
    name=$1 want=$2 text=$3; shift 3
    case $1 in *=*) env=$1; shift ;; *) env=NOTHING=1 ;; esac
    out=$(env -u RELEASE -u REQUIRE_SIGNED_CODE "$env" sh tools/rpi/kernel-check.sh "$1" "$2" 2>&1); got=$?
    n=$((n + 1))
    if [ "$got" = "$want" ] && printf '%s' "$out" | grep -qF -- "$text"; then :; else bad=$((bad + 1)); printf '✗ %s: exit %s (wanted %s): %s\n' "$name" "$got" "$want" "$out"; fi
}
printf 'CONFIG_BPF_SYSCALL=y\nCONFIG_CGROUP_BPF=y\n# CONFIG_SECURITY_LANDLOCK is not set\n# CONFIG_BPF_LSM is not set\n' > "$T/pi"
OWN=$(ls tools/rpi/kernel/*rpi-2712*/config-*-rpi-2712 | sort -V | tail -1)
is "a release, Raspberry Pi's kernel on the 5" 1 "CONFIG_SECURITY_LANDLOCK CONFIG_BPF_LSM CONFIG_DEBUG_INFO_BTF" RELEASE=1 2712 "$T/pi"
is "signed code only: a release too" 1 "needs LordOS's kernel" REQUIRE_SIGNED_CODE=1 2712 "$T/pi"
is "a release, no configuration at all" 1 "CONFIG_CGROUP_BPF" RELEASE=1 2712 "$T/none"
is "a release, LordOS's kernel" 0 "built in" RELEASE=1 2712 "$OWN"
is "a release, the Raspberry Pi 4" 0 "WARNING" RELEASE=1 v8 "$T/pi"
is "not a release" 0 "WARNING" 2712 "$T/pi"
is "RELEASE=0 is not a release" 0 "WARNING" RELEASE=0 2712 "$T/pi"
for o in CONFIG_SECURITY_LANDLOCK CONFIG_BPF_LSM CONFIG_DEBUG_INFO_BTF CONFIG_CGROUP_BPF; do
    grep -v "^$o=y" "$OWN" > "$T/less"
    is "a release, LordOS's kernel without $o" 1 "lacks: $o" RELEASE=1 2712 "$T/less"
done
# build-img.sh asks before it does any work, and again of the kernel it installed
n=$((n + 1))
[ "$(grep -c 'kc_must "$fl"\|kc_check "$fl"' tools/rpi/build-img.sh)" = 2 ] || { bad=$((bad + 1)); echo "✗ build-img.sh doesn't use it"; }
echo "rpi_kernel_check_test: $((n - bad))/$n ok"
[ "$bad" = 0 ]
