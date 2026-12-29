#!/bin/sh
# dkms_try_test.sh — a driver that doesn't build never stops an update (docs/PACKAGES.md, "Drivers that don't build on a newer
# kernel"): packaging/dkms/dkms-try, its three confs, its hook and the lordos package's part (tools/iso/mkdeb.sh), run as they
# are over a made-up system: /var/lib, /lib/modules and /etc/dkms are a folder of the test's, dkms and dpkg-query two small
# programs. The compilers' messages are real ones. Nothing is built or installed.
#   sh tests/dkms_try_test.sh       (from server/)
set -u
cd "$(dirname "$0")/../.." || exit 2
T=$(mktemp -d) || exit 2
trap 'rm -rf "${T:?}"' EXIT INT TERM
fails=0 n=0
check() { n=$((n + 1)); [ "$2" = "$3" ] && return; fails=$((fails + 1)); printf 'FAIL %s\n  wanted: %s\n  got:    %s\n' "$1" "$3" "$2"; }
N=$T/var/lib/lordos/dkms
A=6.12.122+deb13-amd64 B=7.3.8+deb13-amd64
mkdir -p "$T/bin" "$T/usr/lib/lordos" "$T/etc/dkms" "$T/log"
# the scripts, with every absolute path of theirs inside the folder
here() { sed "s#/var/lib/#$T/var/lib/#g; s#/lib/modules/#$T/lib/modules/#g; s#/etc/dkms/#$T/etc/dkms/#g; s#/usr/sbin/dkms#$T/bin/dkms#g; s#/usr/lib/lordos/#$T/usr/lib/lordos/#g" "$1" > "$2"; }
here packaging/dkms/dkms-try "$T/usr/lib/lordos/dkms-try"
here packaging/dkms/aa-lordos-dkms "$T/hook"
for m in broadcom-sta v4l2loopback linux-apfs-rw; do here packaging/dkms/$m.conf "$T/etc/dkms/$m.conf"; done
{ echo 'set -e'; sed -n '/^# the drivers that DKMS builds/,/^# the LordOS repository/p' tools/iso/mkdeb.sh | sed '$d'; } > "$T/postinst.in"
here "$T/postinst.in" "$T/postinst"
chmod 755 "$T/usr/lib/lordos/dkms-try"

# dpkg-query -W -f '${Version}' <package>: the version in <folder>/pkg/<package>
cat > "$T/bin/dpkg-query" <<E1
#!/bin/sh
for p in "\$@"; do :; done
cat "$T/pkg/\$p" 2>/dev/null
E1
# dkms: it reads the conf as DKMS does; <folder>/how/<module>-<version>-<kernel> (or how/all) says how a build goes
cat > "$T/bin/dkms" <<E2
#!/bin/bash
c=\$1; shift; m= v= k=; while [ \$# -gt 0 ]; do case \$1 in -m) m=\$2; shift;; -v) v=\$2; shift;; -k) k=\$2; shift;; esac; shift; done
D=$T/var/lib/dkms/\$m/\$v S=$T/state/\$m-\$v-\$k
[ \$c = status ] || echo "\$c \$m/\$v \${k%%+*}" >> $T/dkms.log
left_out() { module=\$m module_version=\$v kernelver=\$k BUILD_EXCLUSIVE_KERNEL= BUILD_EXCLUSIVE_KERNEL_MAX=; . $T/etc/dkms/\$m.conf
  [ -z "\$BUILD_EXCLUSIVE_KERNEL" ] || [[ \$k =~ \$BUILD_EXCLUSIVE_KERNEL ]] || return 0
  [ -z "\$BUILD_EXCLUSIVE_KERNEL_MAX" ] || dpkg --compare-versions "\$k" le "\$BUILD_EXCLUSIVE_KERNEL_MAX" || return 0; return 1; }
case \$c in
status) [ ! -e \$S ] || echo "\$m/\$v, \$k, x86_64: \$(cat \$S)";;
out) left_out && echo out || echo in;;
build) left_out && exit 77; h=\$(cat $T/how/\$m-\$v-\$k 2>/dev/null || cat $T/how/all); [ "\$h" != ok ] || { echo built > \$S; exit 0; }
  mkdir -p \$D/build; cp "$T/log/\${h#* }" \$D/build/make.log 2>/dev/null; exit \${h%% *};;
install) [ -e \$S ] || exit 9; echo installed > \$S;;
esac
E2
chmod 755 "$T/bin/dpkg-query" "$T/bin/dkms"
PATH=$T/bin:$PATH; export PATH

# what the compilers said, on real builds of these drivers (Debian 13, gcc 14.2, DKMS 3.2.2)
cat > "$T/log/error" <<'L'
make -C /lib/modules/7.3.8+deb13-amd64/build M=/var/lib/dkms/v4l2loopback/0.15.0/build KCPPFLAGS="" modules
/var/lib/dkms/v4l2loopback/0.15.0/build/v4l2loopback.c:2563:9: error: implicit declaration of function 'del_timer_sync' [-Wimplicit-function-declaration]
make[3]: *** [/usr/src/linux-headers-7.3.8+deb13-common/scripts/Makefile.build:290: /var/lib/dkms/v4l2loopback/0.15.0/build/v4l2loopback.o] Error 1
L
cat > "$T/log/header" <<'L'
/var/lib/dkms/v4l2loopback/0.15.0/build/v4l2loopback.c:20:10: fatal error: linux/signal_not_here.h: No such file or directory
compilation terminated.
L
echo 'ERROR: modpost: "lordos_not_a_symbol" [/var/lib/dkms/v4l2loopback/0.15.0/build/v4l2loopback.ko] undefined!' > "$T/log/modpost"
cat > "$T/log/full" <<'L'
/tmp/ccvI6xk1.s: Assembler messages:
/tmp/ccvI6xk1.s: Fatal error: can't write 13 bytes to section .debug_loclists of /var/lib/dkms/v4l2loopback/0.15.0/build/v4l2loopback.o: 'No space left on device'
/tmp/ccvI6xk1.s: Fatal error: /var/lib/dkms/v4l2loopback/0.15.0/build/v4l2loopback.o: No such file or directory
L
printf '/var/lib/dkms/v4l2loopback/0.15.0/build/v4l2loopback.c:1:1: fatal error: error closing /tmp/ccvI6xk1.s: No space left on device\ncompilation terminated.\n' > "$T/log/full2"
echo 'virtual memory exhausted: Cannot allocate memory' > "$T/log/memory"
printf 'gcc: fatal error: Killed signal terminated program cc1\ncompilation terminated.\n' > "$T/log/killed"
echo 'make[2]: *** [scripts/Makefile.build:234: v4l2loopback.o] Terminated' > "$T/log/stopped"
: > "$T/log/empty"

# a system with v4l2loopback 0.15.4, which has no limit, and the kernels A and B
fresh() {
    rm -rf "${T:?}/var" "${T:?}/lib" "${T:?}/state" "${T:?}/how" "${T:?}/pkg"
    mkdir -p "$N" "$T/state" "$T/how" "$T/pkg" "$T/lib/modules/$A/build" "$T/lib/modules/$B/build" "$T/var/lib/dkms/v4l2loopback/0.15.4/source"
    : > "$T/lib/modules/$A/build/Makefile"; : > "$T/lib/modules/$B/build/Makefile"
    echo 0.15.4-2 > "$T/pkg/v4l2loopback-dkms"; echo ok > "$T/how/all"; : > "$T/dkms.log"
}
try() { : > "$T/dkms.log"; sh "$T/usr/lib/lordos/dkms-try" "$@" > "$T/out" 2>&1; rc=$?; }
notes() { for f in "$N"/*; do [ -e "$f" ] && printf '%s=%s ' "${f##*/}" "$(cat "$f")"; done; }
did() { tr '\n' ';' < "$T/dkms.log"; }
V=v4l2loopback--0.15.4--$B

# ---- it ends well, whatever happens ----
fresh; try "$B"; check "the hook: built" "$rc $(did)$(notes)" "0 build v4l2loopback/0.15.4 7.3.8;"
fresh; echo "10 error" > "$T/how/all"; try "$B"; check "a driver that doesn't build: exit 0" "$rc" 0
fresh; echo "10 error" > "$T/how/all"; sh "$T/hook" "$B" > /dev/null 2>&1; check "its hook too" "$? $(notes)" "0 $V=0.15.4-2 build "
fresh; try "../../x"; check "a kernel's name it doesn't take" "$rc $(did)" "0 "
fresh; mv "$T/bin/dkms" "$T/bin/dkms-"; try "$B"; check "no DKMS" "$rc" 0; mv "$T/bin/dkms-" "$T/bin/dkms"
mv "$T/usr/lib/lordos/dkms-try" "$T/no"; sh "$T/hook" "$B" > /dev/null 2>&1; check "the hook without the program" "$?" 0; mv "$T/no" "$T/usr/lib/lordos/dkms-try"

# ---- only what the compiler refuses is given up ----
for c in "10 error build" "10 header build" "10 modpost build" "7 error build" "10 full again" "10 full2 again" "10 memory again" "10 killed again" "10 stopped again" "10 empty again" "8 empty again" "8 error again" "1 none again"; do
    set -- $c
    fresh; echo "$1 $2" > "$T/how/all"; try "$B"
    check "exit $1, $2" "$rc $(notes)" "0 $V=0.15.4-2 $3 "
    grep -q "doesn't build on Linux" "$T/out"; check "what it says of $2" "$?" "$([ "$3" = build ] && echo 0 || echo 1)"
    check "DKMS leaves it out of that kernel ($2)" "$(dkms out -m v4l2loopback -v 0.15.4 -k "$B") $(dkms out -m v4l2loopback -v 0.15.4 -k "$A")" "out in"
    echo ok > "$T/how/all"; try "$B"                        # the next hook
    if [ "$3" = again ]; then check "$2: tried again, and the note goes" "$rc $(did)$(notes)" "0 build v4l2loopback/0.15.4 7.3.8;"
    else check "$2: not tried again" "$rc $(did)$(notes)" "0 $V=0.15.4-2 build "; fi
done
fresh; : > "$N/$V"; try "$B"; check "a note left empty (a full disk) is tried again" "$(did)$(notes)" "build v4l2loopback/0.15.4 7.3.8;"
fresh; : > "$N/$V"; check "and counts until then" "$(dkms out -m v4l2loopback -v 0.15.4 -k "$B")" out
fresh; : > "$N/v4l2loopback--$B"; check "one without a version too (mac-wifi-driver's)" "$(dkms out -m v4l2loopback -v 0.15.4 -k "$B")" out; try; check "and it is taken away" "$(notes)" ""
fresh; echo "0.15.0-2 build" > "$N/$V"; check "another version's note is nobody's" "$(dkms out -m v4l2loopback -v 0.15.4 -k "$B")" in; try "$B"; check "and is tried" "$(did)$(notes)" "build v4l2loopback/0.15.4 7.3.8;"

# ---- a second version in DKMS's tree ----
fresh; mkdir -p "$T/var/lib/dkms/v4l2loopback/0.15.9/source"; echo ok > "$T/how/v4l2loopback-0.15.4-$B"; echo "10 error" > "$T/how/v4l2loopback-0.15.9-$B"; try "$B"
check "the one that doesn't build isn't the other's note; the good one is installed" "$(did)$(notes)" "build v4l2loopback/0.15.9 7.3.8;build v4l2loopback/0.15.4 7.3.8;install v4l2loopback/0.15.4 7.3.8;v4l2loopback--0.15.9--$B=0.15.4-2 build "
check "DKMS leaves only that one out" "$(dkms out -m v4l2loopback -v 0.15.9 -k "$B") $(dkms out -m v4l2loopback -v 0.15.4 -k "$B")" "out in"

# ---- without a kernel: from the lordos package ----
fresh; try; check "every kernel, installed too" "$(did)$(cat "$T/state"/* | tr '\n' ' ')" "build v4l2loopback/0.15.4 6.12.122;install v4l2loopback/0.15.4 6.12.122;build v4l2loopback/0.15.4 7.3.8;install v4l2loopback/0.15.4 7.3.8;installed installed "
try; check "nothing to do afterwards" "$(did)" ""
fresh; echo "0.15.4-2 build" > "$N/v4l2loopback--0.15.4--5.10.0-9-amd64"; try "$B"; check "the note of a kernel that is gone goes" "$(notes)" ""
fresh; echo "0.15.4-2 build" > "$N/$V"; rm "$T/pkg/v4l2loopback-dkms"; try; check "the driver was removed: so are its notes" "$(notes)" ""
fresh; : > "$N/broadcom-sta--$B"; try "$B"; check "a kernel's hook leaves the note of a driver not configured yet (mac-wifi-driver)" "$(notes)" "broadcom-sta--$B= "

# ---- the lordos package: configured, or told of one of those drivers ----
post() { : > "$T/dkms.log"; PATH=$T/bin:$PATH sh "$T/postinst" "$@" > /dev/null 2>&1; rc=$?; }
fresh; echo "0.15.4-2 build" > "$N/$V"; echo "1 again" > "$N/broadcom-sta--1--$B"; post configure 0.8.10.5; check "LordOS updated: what the compiler refused isn't built again" "$rc $(did | grep -c '7.3.8')" "0 0"
fresh; echo "0.15.4-2 build" > "$N/$V"; post triggered "/usr/sbin/smbd /usr/share/doc/v4l2loopback-dkms"; check "its package was installed again: tried again" "$rc $(notes)$(did | grep -o 'install v4l2loopback/0.15.4 7.3.8')" "0 install v4l2loopback/0.15.4 7.3.8"
fresh; echo "0.15.4-2 build" > "$N/$V"; post triggered /usr/sbin/smbd; check "Samba's update isn't that" "$rc $(notes)" "0 $V=0.15.4-2 build "
for p in broadcom-sta-dkms v4l2loopback-dkms apfs-dkms; do grep -qx "interest-noawait /usr/share/doc/$p" tools/iso/mkdeb.sh; check "the lordos package is told of $p" "$?" 0; done

# ---- the confs: Debian 13's version up to 6.12, any other as far as it goes ----
for c in "broadcom-sta broadcom-sta-dkms 6.30.223.271 -26 -33" "v4l2loopback v4l2loopback-dkms 0.15.0 -2 -3" "linux-apfs-rw apfs-dkms 0.3.13 -1 -2"; do
    set -- $c
    fresh; echo "$3$4" > "$T/pkg/$2"
    check "$1 $3$4: Linux 6.12" "$(dkms out -m "$1" -v "$3" -k "$A")" in
    check "$1 $3$4: a newer one" "$(dkms out -m "$1" -v "$3" -k "$B") $(dkms out -m "$1" -v "$3" -k 6.16.0-1-amd64)" "out out"
    echo "$3$5" > "$T/pkg/$2"; check "$1 $3$5, a later package, on a newer one" "$(dkms out -m "$1" -v "$3" -k "$B")" in
    echo "9.9-1" > "$T/pkg/$2"; check "$1 9.9 on a newer one" "$(dkms out -m "$1" -v 9.9 -k "$B")" in
    echo "9.9-1 build" > "$N/$1--9.9--$B"; check "$1 9.9 with a note: left out of that kernel" "$(dkms out -m "$1" -v 9.9 -k "$B") $(dkms out -m "$1" -v 9.9 -k "$A")" "out in"
    echo "9.9-1 no" > "$N/$1--9.9--$B"; check "$1: \"no\" is only for the desktop" "$(dkms out -m "$1" -v 9.9 -k "$B")" in
    echo "9.8-1 build" > "$N/$1--9.9--$B"; check "$1: a note of the package before" "$(dkms out -m "$1" -v 9.9 -k "$B")" in
    fresh; rm "$T/pkg/v4l2loopback-dkms"; rmdir -p "$T/var/lib/dkms/v4l2loopback/0.15.4/source" 2>/dev/null; echo "$3$4" > "$T/pkg/$2"; mkdir -p "$T/var/lib/dkms/$1/$3/source"; try "$B"
    check "$1: the limit is written down, for the desktop" "$(notes)" "$1--$3--$B=$3$4 no "
done

echo "dkms_try_test: $((n - fails))/$n passed"
[ "$fails" = 0 ]
