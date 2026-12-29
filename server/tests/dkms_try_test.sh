#!/bin/sh
# dkms_try_test.sh — a driver that doesn't build never stops an update (docs/PACKAGES.md, "Drivers that don't build on a newer
# kernel"): packaging/dkms/dkms-try, its three confs, its hook and the lordos package's part (tools/iso/mkdeb.sh), run as they
# are over a made-up system: /var/lib, /lib/modules and /etc/dkms are a folder of the test's, dkms and dpkg-query two small
# programs. The compilers' messages are real ones. Nothing is built or installed.
#   sh tests/dkms_try_test.sh       (from server/)
set -u
umask 022
cd "$(dirname "$0")/../.." || exit 2
T=$(mktemp -d) || exit 2
trap 'rm -rf "${T:?}"' EXIT INT TERM
fails=0 n=0
check() { n=$((n + 1)); [ "$2" = "$3" ] && return; fails=$((fails + 1)); printf 'FAIL %s\n  wanted: %s\n  got:    %s\n' "$1" "$3" "$2"; }
N=$T/var/lib/lordos/dkms
A=6.12.122+deb13-amd64 B=7.3.8+deb13-amd64
echo "100.25 200" > "$T/uptime"
mkdir -p "$T/bin" "$T/usr/lib/lordos" "$T/etc/dkms" "$T/log"
# the scripts, with every absolute path of theirs inside the folder
# and its owner in root's place. A build may take a second here
here() { sed "s#^R='' U=0 #R='$T' U=$(id -u) #; s#-lt 2700 \] || left=2700#-lt 1 ] || left=1#; s#timeout -k 30 #timeout -k 1 #; s#/proc/uptime#$T/uptime#; s#/var/lib/#$T/var/lib/#g; s#/lib/modules#$T/lib/modules#g; s#/usr/src#$T/usr/src#g; s#/etc/dkms/#$T/etc/dkms/#g; s#/etc/kernel/#$T/etc/kernel/#g; s#/usr/sbin/dkms#$T/bin/dkms#g; s#/usr/lib/lordos/#$T/usr/lib/lordos/#g" "$1" > "$2"; }
here packaging/dkms/dkms-try "$T/usr/lib/lordos/dkms-try"
here packaging/dkms/aa-lordos-dkms "$T/hook"
for m in broadcom-sta v4l2loopback linux-apfs-rw; do here packaging/dkms/$m.conf "$T/etc/dkms/$m.conf"; done
{ echo 'set -e'; sed -n '/^# the drivers that DKMS builds/,/^\(C\|# the LordOS repository.*\)$/p' tools/iso/mkdeb.sh | sed '$d'; } > "$T/postinst.in"
here "$T/postinst.in" "$T/postinst"
chmod 755 "$T/usr/lib/lordos/dkms-try"

# dpkg-query -W -f <what> <package>: the version in <folder>/pkg/<package>, and its state in <package>.state when it isn't "installed"
cat > "$T/bin/dpkg-query" <<E1
#!/bin/sh
[ -e "$T/pkg/\$4" ] || exit 1
s=\$(cat "$T/pkg/\$4.state" 2>/dev/null || echo installed)
case \$3 in *Status-Status*Version*) echo "\$s \$(cat "$T/pkg/\$4")";; *Status-Status*) echo "\$s";; *) cat "$T/pkg/\$4";; esac
E1
# dkms: it reads the conf as DKMS does, in its own environment; "install" builds first when it has to; <folder>/how/
# <module>-<version>-<kernel> (or how/all) says how a build goes, and how/install whether it can be installed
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
build|install)
  if [ ! -e \$S ]; then
    left_out && exit 77; h=\$(cat $T/how/\$m-\$v-\$k 2>/dev/null || cat $T/how/all)
    case \$h in ok) echo built > \$S;; hang) echo \$\$ > $T/hung; sleep 97; exit 1;;
    *) mkdir -p \$D/build; cp "$T/log/\${h#* }" \$D/build/make.log 2>/dev/null; exit \${h%% *};; esac
  fi
  [ \$c = install ] || exit 0; [ ! -e $T/how/install ] || exit 6; echo installed > \$S;;
unbuild) [ ! -e \$S ] || unlink \$S;;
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
echo 'make[2]: gcc: No such file or directory' > "$T/log/nogcc"
printf "gcc: fatal error: cannot execute 'cc1': execvp: No such file or directory\ncompilation terminated.\n" > "$T/log/nocc1"
echo "make[1]: *** No rule to make target 'scripts/basic/fixdep'.  Stop." > "$T/log/norule"
# the compiler shows the line it refuses, whatever that line says
cat > "$T/log/quoted" <<'L'
/var/lib/dkms/v4l2loopback/0.15.0/build/v4l2loopback.c:1200:17: error: implicit declaration of function 'pr_errx' [-Wimplicit-function-declaration]
 1200 |                 pr_errx("out of memory: Killed, Input/output error\n");
      |                 ^~~~~~~
L

# a system with v4l2loopback 0.15.4, which has no limit, and the kernels A and B
kernel() { mkdir -p "$T/usr/src/linux-headers-$1" "$T/lib/modules/$1"; : > "$T/usr/src/linux-headers-$1/Makefile"; ln -s "$T/usr/src/linux-headers-$1" "$T/lib/modules/$1/build"; }
driver() { mkdir -p "$T/usr/src/$1-$2" "$T/var/lib/dkms/$1/$2"; ln -s "$T/usr/src/$1-$2" "$T/var/lib/dkms/$1/$2/source"; }
fresh() {
    rm -rf "${T:?}/var" "${T:?}/lib" "${T:?}/usr/src" "${T:?}/state" "${T:?}/how" "${T:?}/pkg" "${T:?}/hung"
    mkdir -p "$N" "$T/state" "$T/how" "$T/pkg"; kernel $A; kernel $B; driver v4l2loopback 0.15.4
    echo 0.15.4-2 > "$T/pkg/v4l2loopback-dkms"; echo 0.8.10.6 > "$T/pkg/lordos"; echo ok > "$T/how/all"; : > "$T/dkms.log"
}
try() { : > "$T/dkms.log"; sh "$T/usr/lib/lordos/dkms-try" "$@" > "$T/out" 2>&1; rc=$?; }
# the notes: <name>=<first line>
notes() { for f in "$N"/*; do [ -f "$f" ] && printf '%s=%s ' "${f##*/}" "$(head -n 1 "$f")"; done; }
did() { tr '\n' ';' < "$T/dkms.log"; }
have() { cat "$T/state"/* 2>/dev/null | tr '\n' ' '; }
out() { dkms out -m v4l2loopback -v 0.15.4 -k "$1"; }
V=v4l2loopback--0.15.4--$B
one="install v4l2loopback/0.15.4 7.3.8;"

# ---- it ends well, whatever happens ----
fresh; try "$B"; check "the hook: built and installed, on that kernel only" "$rc $(did)$(have)$(notes)" "0 ${one}installed "
try "$B"; check "and not again" "$rc $(did)" "0 "
fresh; echo "10 error" > "$T/how/all"; try "$B"; check "a driver that doesn't build: exit 0" "$rc" 0
fresh; echo "10 error" > "$T/how/all"; sh "$T/hook" "$B" > /dev/null 2>&1; check "its hook too" "$? $(notes)" "0 $V=0.15.4-2 build "
fresh; try "../../x"; check "a kernel's name it doesn't take" "$rc $(did)" "0 "
fresh; mv "$T/bin/dkms" "$T/bin/dkms-"; try "$B"; check "no DKMS" "$rc" 0; mv "$T/bin/dkms-" "$T/bin/dkms"
mv "$T/usr/lib/lordos/dkms-try" "$T/no"; sh "$T/hook" "$B" > /dev/null 2>&1; check "the hook without the program" "$?" 0; mv "$T/no" "$T/usr/lib/lordos/dkms-try"

# ---- only what the compiler refuses is given up ----
for c in "10 error build" "10 header build" "10 modpost build" "10 quoted build" "7 error build" "10 full again" "10 full2 again" "10 memory again" "10 killed again" "10 stopped again" \
         "10 empty again" "10 nogcc again" "10 nocc1 again" "10 norule again" "8 empty again" "8 error again" "1 none again"; do
    set -- $c
    fresh; echo "$1 $2" > "$T/how/all"; try "$B"
    check "exit $1, $2" "$rc $(notes)" "0 $V=0.15.4-2 $3 "
    grep -q "doesn't build on Linux" "$T/out"; check "what it says of $2" "$?" "$([ "$3" = build ] && echo 0 || echo 1)"
    check "DKMS leaves it out of that kernel ($2)" "$(out "$B") $(out "$A")" "out in"
    echo ok > "$T/how/all"; try "$B"                        # the next hook
    if [ "$3" = again ]; then check "$2: tried again, and the note goes" "$rc $(did)$(notes)" "0 $one"
    else check "$2: not tried again" "$rc $(did)$(notes)" "0 $V=0.15.4-2 build "; fi
done
fresh; : > "$N/$V"; try "$B"; check "a note left empty (a full disk) is tried again" "$(did)$(notes)" "$one"
fresh; : > "$N/$V"; check "and counts until then" "$(out "$B")" out
fresh; : > "$N/v4l2loopback--$B"; check "one without a version too (mac-wifi-driver's)" "$(out "$B")" out; try; check "and it is taken away" "$(notes)" ""
fresh; echo "0.15.0-2 build" > "$N/$V"; check "another version's note is nobody's" "$(out "$B")" in; try "$B"; check "and is tried" "$(did)$(notes)" "$one"
fresh; echo installed > "$T/state/v4l2loopback-0.15.4-$B"; echo "0.15.4-2 build" > "$N/$V"; try "$B"; check "installed by hand meanwhile: the note goes" "$(did)$(notes)" ""

# ---- three times at most, until its package or LordOS changes ----
fresh; echo "10 full" > "$T/how/all"; k=0; for i in 1 2 3 4 5 6; do try; k=$((k + $(did | grep -o "$one" | wc -l))); done
check "a build that is always cut short is tried three times" "$k $(out "$B")" "3 out"
echo 0.8.10.7 > "$T/pkg/lordos"; try "$B"; check "and again with the next LordOS" "$(did | grep -o "$one")" "$one"
fresh; echo "10 full" > "$T/how/all"; try "$B"; try "$B"; try "$B"; try "$B"; check "(three)" "$(did)" ""; echo 0.15.4-3 > "$T/pkg/v4l2loopback-dkms"; try "$B"; check "and with the driver's next package" "$(did | grep -o "$one")" "$one"
fresh; echo "10 full" > "$T/how/all"; printf '0.15.4-2 again\nx$(touch %s/pwned) 0.8.10.6\n' "$T" > "$N/$V"; try "$B"; check "a count that isn't one" "$rc $(did | grep -o "$one")$(ls "$T/pwned" 2>/dev/null)" "0 $one"

# ---- cut short: what isn't finished stays left out ----
fresh; echo hang > "$T/how/all"; sh "$T/usr/lib/lordos/dkms-try" "$B" > /dev/null 2>&1 & pid=$!
for i in $(seq 100); do [ -e "$T/hung" ] && break; sleep 0.02; done
kill -9 "$pid"; wait "$pid" 2>/dev/null; check "killed in the middle of a build: DKMS's own hook leaves it out" "$(notes)$(out "$B")" "$V=0.15.4-2 again out"
hung=$(cat "$T/hung"); for i in $(seq 40); do kill -0 "$hung" 2>/dev/null || break; sleep 0.1; done; kill -0 "$hung" 2>/dev/null; check "and the build ends too" "$?" 1
fresh; echo hang > "$T/how/all"; try "$B"; check "a build that never ends is stopped" "$rc $(notes)" "0 $V=0.15.4-2 again "
kill -0 "$(cat "$T/hung")" 2>/dev/null; check "with all of it" "$?" 1
fresh; : > "$T/how/install"; try "$B"; check "built and not installed: said, noted, and not left for DKMS's hook to fail with" "$rc $(did)$(have)$(notes)$(out "$B")" "0 ${one}unbuild v4l2loopback/0.15.4 7.3.8;$V=0.15.4-2 again out"

# ---- root builds with root's files only ----
for c in "chmod 775 \$H" "chmod 757 \$H" "chmod 666 \$H/Makefile" "chmod 777 \$T/usr/src" "mv \$H \$T/home/k; ln -s \$T/home/k \$H" "mv \$H \$T/home/k; ln -sfn \$T/home/k \$L" "rm \$L; mkdir -p \$L; chmod 777 \$L; : > \$L/Makefile" \
         "chmod 777 \$T/usr/src/v4l2loopback-0.15.4" "mv \$T/usr/src/v4l2loopback-0.15.4 \$T/home/d; ln -sfn \$T/home/d \$T/var/lib/dkms/v4l2loopback/0.15.4/source"; do
    fresh; rm -rf "${T:?}/home"; mkdir "$T/home"; H=$T/usr/src/linux-headers-$B L=$T/lib/modules/$B/build; eval "$c"
    try "$B"; check "not built: $c" "$rc $(did)" "0 "; try; check "nor from the package: $c" "$rc $(did | grep -c 7.3.8)" "0 0"
    chmod 755 "$T/usr/src"
done
sed "s/U=$(id -u) /U=$(($(id -u) + 1)) /" "$T/usr/lib/lordos/dkms-try" > "$T/other"; fresh; : > "$T/dkms.log"; sh "$T/other" > /dev/null; check "nor with somebody else's files" "$(did)" ""

fresh; chmod 777 "$T/usr/src"; try "$B"; check "and that is said" "$(grep -c "it doesn't prepare the driver v4l2loopback 0.15.4, because" "$T/out")" 1; chmod 755 "$T/usr/src"
fresh; mkdir -p "$T/home"; mv "$T/usr/src" "$T/home/src"; ln -s "$T/home/src" "$T/usr/src"; try "$B"; check "/usr/src on another disk: said too" "$rc $(did)$(grep -c "it doesn't prepare" "$T/out")" "0 1"; rm "$T/usr/src"
fresh; chmod 777 "$T/usr/src/linux-headers-$B"; try; check "one kernel's headers: the others go on" "$(did)$(grep -c "it doesn't prepare" "$T/out")" "install v4l2loopback/0.15.4 6.12.122;1"

# ---- it says what it is doing, and a run has an end ----
fresh; echo hang > "$T/how/all"; try "$B"; check "a line before each build" "$(head -n 1 "$T/out")" "LordOS: preparing the driver v4l2loopback 0.15.4 for Linux $B; it can take several minutes."
fresh; try "$B"; try "$B"; check "and none when there is nothing to build" "$(cat "$T/out")" ""
# the clock of the made-up dkms: each build takes 50 minutes
sed 's#^build|install)#&\n  echo "$(($(cut -d. -f1 '"$T"'/uptime) + 3000)).10 1" > '"$T"'/uptime#' "$T/bin/dkms" > "$T/slow"; mv "$T/bin/dkms" "$T/fast"; mv "$T/slow" "$T/bin/dkms"; chmod 755 "$T/bin/dkms"
fresh; C2=7.4.1+deb13-amd64; kernel $C2; echo "100.25 200" > "$T/uptime"; try; check "an hour for all of it: the third build isn't started" "$rc $(did)" "0 install v4l2loopback/0.15.4 6.12.122;install v4l2loopback/0.15.4 7.3.8;"
check "it is left out of that kernel, and none of its three tries is spent" "$(cat "$N/v4l2loopback--0.15.4--$C2" | tr '\n' ';') $(out $C2)" "0.15.4-2 again;0 0.8.10.6; out"
grep -q "isn't prepared for Linux $C2 now" "$T/out"; check "and that is said" "$?" 0
try; check "the next run does it" "$(did)$(notes)" "install v4l2loopback/0.15.4 7.4.1;"
mv "$T/fast" "$T/bin/dkms"; echo "100.25 200" > "$T/uptime"

# ---- what mac-wifi-driver had left unfinished is finished once its driver is built or gone ----
J=$T/var/lib/lordos/pkg/mac-wifi.new
bcm() { fresh; mkdir -p "${J%/*}"; echo "n broadcom-sta-dkms" > "$J"; driver broadcom-sta 6.30.223.271; echo 6.30.223.271-26 > "$T/pkg/broadcom-sta-dkms"; }
left() { [ -e "$J" ] && echo there || echo gone; }
bcm; try "$A"; check "built" "$(left)" gone
bcm; echo installed > "$T/state/broadcom-sta-6.30.223.271-$A"; try "$A"; check "found built" "$(left)" gone
bcm; echo "10 error" > "$T/how/all"; echo ok > "$T/how/v4l2loopback-0.15.4-$A"; try "$A"; check "another driver built, this one not" "$(left)" there
bcm; rm "$T/pkg/broadcom-sta-dkms"; try "$A"; check "a kernel's hook, with the driver not there yet" "$(left)" there; try; check "removed, whoever did it" "$(left)" gone

# DKMS went in the same run as the driver: there is nothing to build with, and what is left of the driver goes all the same
away() { mv "$T/bin/dkms" "$T/gone"; try "$@"; mv "$T/gone" "$T/bin/dkms"; }
bcm; rm "$T/pkg/broadcom-sta-dkms"; echo "6.30.223.271-26 build" > "$N/broadcom-sta--6.30.223.271--$A"; away; check "removed together with DKMS" "$rc $(left)$(notes)" "0 gone"
bcm; rm "$T/pkg/broadcom-sta-dkms"; away "$A"; check "in a kernel's hook, not even then" "$rc $(left)" "0 there"
bcm; echo "6.30.223.271-26 build" > "$N/broadcom-sta--6.30.223.271--$A"; away; check "DKMS gone and the driver there: nothing is touched" "$rc $(left)$(notes)$(did)" "0 therebroadcom-sta--6.30.223.271--$A=6.30.223.271-26 build "

# ---- a second version in DKMS's tree: the newest, as DKMS does ----
fresh; driver v4l2loopback 0.15.10; echo "10 error" > "$T/how/v4l2loopback-0.15.10-$B"; try "$B"
check "only the newest is tried" "$(did)$(notes)" "install v4l2loopback/0.15.10 7.3.8;v4l2loopback--0.15.10--$B=0.15.4-2 build "

# ---- without a kernel: from the lordos package ----
fresh; try; check "every kernel" "$(did)$(have)" "install v4l2loopback/0.15.4 6.12.122;${one}installed installed "
try; check "nothing to do afterwards" "$(did)" ""
fresh; echo "0.15.4-2 build" > "$N/v4l2loopback--0.15.4--5.10.0-9-amd64"; try "$B"; check "the note of a kernel that is gone goes" "$(notes)" ""
fresh; X=6.1.0--mine; kernel $X; echo "0.15.4-2 build" > "$N/v4l2loopback--0.15.4--$X"; try "$B"; check "not one of a kernel with -- in its name" "$(notes)" "v4l2loopback--0.15.4--$X=0.15.4-2 build "
fresh; echo "0.15.4-2 build" > "$N/$V"; rm "$T/pkg/v4l2loopback-dkms"; try; check "the driver was removed: so are its notes" "$(notes)" ""
fresh; echo "0.15.4-2 build" > "$N/$V"; echo config-files > "$T/pkg/v4l2loopback-dkms.state"; try; check "removed with its configuration kept: too" "$(notes)" ""
fresh; : > "$N/broadcom-sta--$B"; try "$B"; check "a kernel's hook leaves the note of a driver not configured yet (mac-wifi-driver)" "$(notes)" "broadcom-sta--$B= "
fresh; mkfifo "$N/$V" "$N/v4l2loopback--$B"; timeout 5 sh "$T/usr/lib/lordos/dkms-try" "$B" > /dev/null; check "a pipe as a note doesn't stop it" "$? $(did)$(notes)" "0 $one"
fresh; mkdir -p "$N/$V/x"; try; check "nor a folder" "$rc $(did | grep -o "$one")" "0 $one"

# ---- the lordos package: configured, or told of one of those drivers ----
post() { : > "$T/dkms.log"; PATH=$T/bin:$PATH sh "$T/postinst" "$@" > /dev/null 2>&1; rc=$?; }
fresh; echo "0.15.4-2 build" > "$N/$V"; post configure 0.8.10.5; check "LordOS updated: what the compiler refused isn't built again" "$rc $(did | grep -c '7.3.8')" "0 0"
fresh; echo "0.15.4-2 build" > "$N/$V"; post triggered "/usr/sbin/smbd /usr/share/doc/v4l2loopback-dkms"; check "its package was installed again: tried again" "$rc $(notes)$(did | grep -o "$one")" "0 $one"
fresh; echo "0.15.4-2 build" > "$N/$V"; post triggered "/usr/sbin/smbd /usr/lib/x86_64-linux-gnu/samba"; check "Samba's update isn't that: nothing is built" "$rc $(did)$(notes)" "0 $V=0.15.4-2 build "
for c in configure triggered; do for w in unpacked half-configured; do
    fresh; echo "0.15.4-2 build" > "$N/$V"; : > "$N/v4l2loopback--$A"; rm -rf "${T:?}/var/lib/dkms/v4l2loopback"; echo $w > "$T/pkg/v4l2loopback-dkms.state"; post $c /usr/share/doc/v4l2loopback-dkms
    check "$c, with the driver's package $w: its notes stay until it is configured" "$rc $(notes)" "0 v4l2loopback--0.15.4--$B=0.15.4-2 build v4l2loopback--$A= "
done; done
fresh; mkdir -p "$N/$V/x"; post triggered /usr/share/doc/v4l2loopback-dkms; check "what can't be deleted doesn't leave lordos half configured" "$rc" 0
for p in broadcom-sta-dkms v4l2loopback-dkms apfs-dkms; do grep -qx "interest-noawait /usr/share/doc/$p" tools/iso/mkdeb.sh; check "the lordos package is told of $p" "$?" 0; done
check "and it is the last thing its postinst does" "$(sed -n "/DEBIAN\/postinst\" <<'C'/,/^C\$/p" tools/iso/mkdeb.sh | grep -n '^# \|dkms-try' | tail -n 1 | grep -c 'dkms-try')" 1

# ---- the real dpkg, in a folder of its own: lordos and a driver in the same run ----
# two stand-ins with the lordos package's real triggers and its part of the postinst, and a driver whose scripts do what dh_dkms's
# do: its DKMS tree goes before it is unpacked again, and it builds for every kernel while it is configured, or fails
G=$T/dpkg
deb() { mkdir -p "$G/$1-$2/DEBIAN" "$G/$1-$2/usr/share/doc/$1"; echo "$2" > "$G/$1-$2/usr/share/doc/$1/version"
    printf 'Package: %s\nVersion: %s\nArchitecture: all\nMaintainer: t <t@localhost>\nDescription: t\n' "$1" "$2" > "$G/$1-$2/DEBIAN/control"; }
pack() { chmod -R go-w "$G/$1"; dpkg-deb -b "$G/$1" "$G/$1.deb" > /dev/null 2>&1; }
mkdir -p "$G/root/var/lib/dpkg/info" "$G/root/var/lib/dpkg/updates" "$G/bin"; : > "$G/root/var/lib/dpkg/status"
for v in 1 2; do deb lordos $v; { echo '#!/bin/sh'; cat "$T/postinst"; } > "$G/lordos-$v/DEBIAN/postinst"; chmod 755 "$G/lordos-$v/DEBIAN/postinst"
    sed -n "/DEBIAN\/triggers\" <<'C'/,/^C\$/p" tools/iso/mkdeb.sh | sed '1d;$d' > "$G/lordos-$v/DEBIAN/triggers"; pack lordos-$v; done
deb v4l2loopback-dkms 0.15.4-2
printf '#!/bin/sh\nrm -rf %s/var/lib/dkms/v4l2loopback %s/state/v4l2loopback-*\n' "$T" "$T" > "$G/v4l2loopback-dkms-0.15.4-2/DEBIAN/prerm"
cat > "$G/v4l2loopback-dkms-0.15.4-2/DEBIAN/postinst" <<P
#!/bin/sh
[ "\$1" = configure ] || exit 0
mkdir -p "$T/var/lib/dkms/v4l2loopback/0.15.4"; ln -sfn "$T/usr/src/v4l2loopback-0.15.4" "$T/var/lib/dkms/v4l2loopback/0.15.4/source"
for k in $A $B; do dkms install -m v4l2loopback -v 0.15.4 -k \$k; r=\$?; [ \$r = 0 ] || [ \$r = 77 ] || exit \$r; done
P
chmod 755 "$G/v4l2loopback-dkms-0.15.4-2/DEBIAN/prerm" "$G/v4l2loopback-dkms-0.15.4-2/DEBIAN/postinst"; pack v4l2loopback-dkms-0.15.4-2
printf '#!/bin/sh\nexec /usr/bin/dpkg-query --admindir=%s/root/var/lib/dpkg "$@"\n' "$G" > "$G/bin/dpkg-query"; chmod 755 "$G/bin/dpkg-query"
real() { : > "$T/dkms.log"; PATH=$G/bin:$PATH:/usr/sbin:/sbin dpkg --root="$G/root" --force-not-root --force-script-chrootless --force-confdef --log=/dev/null "$@" > "$T/out" 2>&1; rc=$?; }
states() { "$G/bin/dpkg-query" -W -f '${db:Status-Status} ' lordos v4l2loopback-dkms; }
D2=$G/v4l2loopback-dkms-0.15.4-2.deb
fresh; real -i "$D2" "$G/lordos-1.deb"; check "the driver and lordos in one run" "$rc $(states)$(have)$(notes)" "0 installed installed installed installed "
# then a kernel it doesn't build on
rm "$T/state/v4l2loopback-0.15.4-$B"; echo "10 error" > "$T/how/v4l2loopback-0.15.4-$B"; try "$B"; check "what it can't build has its note" "$(notes)" "$V=0.15.4-2 build "
real -i "$G/lordos-2.deb" "$D2"; check "lordos updated and the driver installed again, lordos first: nothing stops" "$rc $(states)$(notes)" "0 installed installed $V=0.15.4-2 build "
real -i "$D2" "$G/lordos-1.deb"; check "the driver first" "$rc $(states)$(notes)" "0 installed installed $V=0.15.4-2 build "
echo ok > "$T/how/v4l2loopback-0.15.4-$B"; real -i "$G/lordos-2.deb"; check "the next LordOS alone: a note of the compiler's stays" "$rc $(notes)" "0 $V=0.15.4-2 build "
real -i "$D2"; check "the driver alone, installed again: its trigger clears the note, and it is built" "$rc $(states)$(notes)$(cat "$T/state/v4l2loopback-0.15.4-$B")" "0 installed installed installed"

# ---- the confs: nothing is ruled out beforehand ----
K1=$T/etc/kernel/postinst.d/aa-lordos-dkms
for c in "broadcom-sta broadcom-sta-dkms 6.30.223.271 -26 -33 6.14 6.15" "v4l2loopback v4l2loopback-dkms 0.15.0 -2 -3 6.15 6.16" "linux-apfs-rw apfs-dkms 0.3.13 -1 -2 6.14 6.15"; do
    set -- $c
    ask() { dkms out -m "$1" -v "$2" -k "$3"; }
    fresh; mkdir -p "${K1%/*}"; : > "$K1"; chmod 755 "$K1"; echo "$3$4" > "$T/pkg/$2"
    check "$1 $3$4: any kernel is tried" "$(ask "$1" "$3" "$A") $(ask "$1" "$3" "$6-amd64") $(ask "$1" "$3" "$7-amd64") $(ask "$1" "$3" "$B")" "in in in in"
    # LordOS and a kernel in one update, the kernel first: dkms-try's hook isn't there yet
    rm "$K1"; check "$1 $3$4, before dkms-try's hook: up to Linux $6" "$(ask "$1" "$3" "$A") $(ask "$1" "$3" "$6-amd64") $(ask "$1" "$3" "$6.13+deb14-amd64") $(ask "$1" "$3" "$7-amd64") $(ask "$1" "$3" "$7.1-1-amd64") $(ask "$1" "$3" "$B")" "in in in out out out"
    echo "$3$5" > "$T/pkg/$2"; check "$1 $3$5, a later package, on a newer one" "$(ask "$1" "$3" "$B")" in
    echo "9.9-1" > "$T/pkg/$2"; check "$1 9.9 on a newer one" "$(ask "$1" 9.9 "$B")" in
    echo "9.9-1 build" > "$N/$1--9.9--$B"; check "$1 9.9 with a note: left out of that kernel" "$(ask "$1" 9.9 "$B") $(ask "$1" 9.9 "$A")" "out in"
    echo "9.9-1 no" > "$N/$1--9.9--$B"; check "$1: \"no\" is only for the desktop" "$(ask "$1" 9.9 "$B")" in
    echo "9.8-1 build" > "$N/$1--9.9--$B"; check "$1: a note of the package before" "$(ask "$1" 9.9 "$B")" in
    fresh; : > "$K1"; chmod 755 "$K1"; rm "$T/pkg/v4l2loopback-dkms"; rm -rf "${T:?}/var/lib/dkms/v4l2loopback"; echo "$3$4" > "$T/pkg/$2"; driver "$1" "$3"; kernel "$6.1-amd64"; echo "10 error" > "$T/how/$1-$3-$B"; try
    check "$1: built where it builds, and left out of the kernel that it refuses" "$(ls "$T/state" | tr '\n' ' ')$(notes)$(ask "$1" "$3" "$B")" "$1-$3-$A $1-$3-$6.1-amd64 $1--$3--$B=$3$4 build out"
    fresh; rm "$K1" "$T/pkg/v4l2loopback-dkms"; rm -rf "${T:?}/var/lib/dkms/v4l2loopback"; echo "$3$4" > "$T/pkg/$2"; driver "$1" "$3"; try "$B"
    check "$1: a limit is written down, for the desktop" "$(notes)" "$1--$3--$B=$3$4 no "
done

echo "dkms_try_test: $((n - fails))/$n passed"
[ "$fails" = 0 ]
