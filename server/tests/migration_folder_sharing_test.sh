#!/bin/sh
# migration_folder_sharing_test.sh — packaging/migrations/020-0.8.10.4-folder-sharing.sh on made-up systems (the commands
# printed, none run), and the account and unit files it goes with. Run from server/.
M=../packaging/migrations/020-0.8.10.4-folder-sharing.sh
U=../packaging/systemd/lordos-fileshare.service
# a folder of the build tree, written over at every run: nothing to remove afterwards
T=$PWD/build/migration-020-root
ok=0; bad=0
check() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); else bad=$((bad + 1)); echo "FAIL $1: wanted [$3], got [$2]"; fi; }
mig() { LORDOS_MIGRATION_ROOT=$1 sh -eu "$M"; echo "rc=$?"; }
mkdir -p "$PWD/build/migration-020-root/etc" "$PWD/build/migration-020-root/sysusers/etc" "$PWD/build/migration-020-root/sysusers/usr/bin" || exit 1
echo 'root:x:0:0:root:/root:/bin/bash' > "$T/etc/passwd"
check "no systemd-sysusers: useradd" "$(mig "$T")" "would run: useradd lordos-share
rc=0"
S=$T/sysusers; cp "$T/etc/passwd" "$S/etc/passwd"
: > "$S/usr/bin/systemd-sysusers"; chmod 755 "$S/usr/bin/systemd-sysusers"
check "sysusers" "$(mig "$S")" "would run: systemd-sysusers /usr/lib/sysusers.d/lordos-fileshare.conf
rc=0"
echo 'lordos-share:x:990:990::/nonexistent:/usr/sbin/nologin' >> "$S/etc/passwd"
check "run again: nothing" "$(mig "$S")" "rc=0"
check "the account: no home, no shell" "$(grep -c '^u lordos-share - .* /nonexistent /usr/sbin/nologin$' ../packaging/sysusers/lordos-fileshare.conf)" 1
# the unit's limits, as approved (AGENTS.md, "Folder sharing"): a change here is a change of the exception
has() { check "unit: $1" "$(grep -cxF -- "$1" "$U")" 1; }
has 'User=lordos-share'
has 'AmbientCapabilities=CAP_NET_BIND_SERVICE'
has 'CapabilityBoundingSet=CAP_NET_BIND_SERVICE'
has 'NoNewPrivileges=yes'
has 'ProtectSystem=strict'
has 'ProtectHome=yes'
has 'SocketBindDeny=any'
has 'SocketBindAllow=tcp:445'
has 'IPAddressDeny=any'
has 'IPAddressAllow=127.0.0.0/8 ::1 10.0.0.0/8 172.16.0.0/12 192.168.0.0/16 169.254.0.0/16 fc00::/7 fe80::/10'
has 'SystemCallFilter=~@resources @privileged @keyring'
check "unit: one allow line, one bind line" "$(grep -c '^IPAddressAllow=\|^SocketBindAllow=' "$U")" 2
check "unit: only lord-sharemount runs as root" "$(grep -c '=+' "$U") $(grep -c '=+/usr/lib/lordos/bin/lord-sharemount \(up\|down\)$' "$U")" "2 2"
echo "migration_folder_sharing: $ok checks passed, $bad failed"
[ $bad = 0 ]
