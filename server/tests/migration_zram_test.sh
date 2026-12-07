#!/bin/sh
# migration_zram_test.sh — packaging/migrations/016-0.8.10.1-zram.sh's decisions on made-up systems
# (LORDOS_MIGRATION_ROOT: files read there, nothing written or run). Run from server/: sh tests/migration_zram_test.sh
M=../packaging/migrations/016-0.8.10.1-zram.sh
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
ok=0; bad=0
check() { if printf '%s' "$2" | grep -q -- "$3"; then ok=$((ok + 1)); else bad=$((bad + 1)); echo "FAIL $1: got: $2"; fi; }
run() { LORDOS_MIGRATION_ROOT=$1 sh -eu "$M" 2>&1; echo "rc=$?"; }
HDR='Filename				Type		Size		Used		Priority'
mk() {   # mk NAME [nogen] [noconf] [nosystemd]: a system with the generator, LordOS's drop-in and systemd running
    R="$T/$1"; shift
    mkdir -p "$R/usr/lib/systemd/system-generators" "$R/usr/lib/systemd/zram-generator.conf.d" "$R/run/systemd/system" "$R/proc" "$R/etc/systemd/system"
    printf '#!/bin/sh\n' > "$R/usr/lib/systemd/system-generators/zram-generator"; chmod 755 "$R/usr/lib/systemd/system-generators/zram-generator"
    printf '[zram0]\n' > "$R/usr/lib/systemd/zram-generator.conf.d/50-lordos.conf"
    printf '%s\n/swapfile                               file\t\t2097148\t\t0\t\t-2\n' "$HDR" > "$R/proc/swaps"
    echo 'BOOT_IMAGE=/boot/vmlinuz root=UUID=x ro quiet splash' > "$R/proc/cmdline"
    for o in "$@"; do case $o in
        nogen) rm -f "$R/usr/lib/systemd/system-generators/zram-generator" ;;
        noconf) rm -f "$R/usr/lib/systemd/zram-generator.conf.d/50-lordos.conf" ;;
        nosystemd) rm -rf "$R/run/systemd/system" ;;
    esac; done
    echo "$R"
}

o=$(run "$(mk plain)")
check "an installed system with a swap file: started" "$o" "would reload systemd and start dev-zram0.swap"
check "never fails" "$o" "rc=0"
check "no generator: nothing" "$(run "$(mk nogen nogen)")" "isn't installed"
check "no drop-in: nothing" "$(run "$(mk noconf noconf)")" "settings aren't installed"
check "an image being built: next boot" "$(run "$(mk image nosystemd)")" "zram starts at the next boot"
R=$(mk active); printf '%s\n/dev/zram0 partition 2002940 0 100\n' "$HDR" > "$R/proc/swaps"
check "zram already on: nothing" "$(run "$R")" "already active"
R=$(mk tools); mkdir -p "$R/etc/systemd/system/multi-user.target.wants"; ln -s /lib/systemd/system/zramswap.service "$R/etc/systemd/system/multi-user.target.wants/zramswap.service"
check "zram-tools enabled (a dangling link in a test root counts): nothing" "$(run "$R")" "zramswap.service is enabled"
R=$(mk off); echo 'BOOT_IMAGE=/boot/vmlinuz root=UUID=x ro systemd.zram=0 quiet' > "$R/proc/cmdline"
check "systemd.zram=0: nothing" "$(run "$R")" "systemd.zram=0"
R=$(mk on); echo 'BOOT_IMAGE=/boot/vmlinuz root=UUID=x ro systemd.zram=1' > "$R/proc/cmdline"
check "systemd.zram=1: started" "$(run "$R")" "would reload"
check "an empty root: nothing" "$(run "$T/empty")" "isn't installed"
echo "migration-zram-test: $ok ok, $bad failed"
[ $bad = 0 ]
