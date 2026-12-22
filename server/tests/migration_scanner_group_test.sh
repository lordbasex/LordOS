#!/bin/sh
# migration_scanner_group_test.sh — packaging/migrations/019-0.8.10.3-scanner-group.sh on made-up systems
# (LORDOS_MIGRATION_ROOT: /etc/passwd and /etc/group read there, the commands printed, none run).
# Run from server/: sh tests/migration_scanner_group_test.sh
M=../packaging/migrations/019-0.8.10.3-scanner-group.sh
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
ok=0; bad=0
check() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); else bad=$((bad + 1)); echo "FAIL $1: wanted [$3], got [$2]"; fi; }
mig() { LORDOS_MIGRATION_ROOT=$1 LORDOS_OLD_VERSION=${2-0.8.10.2} sh -eu "$M"; echo "rc=$?"; }

# no scanner group yet: it is made, and the people's accounts join it; system and out-of-range accounts don't
R=$T/a; mkdir -p "$R/etc"
cat > "$R/etc/passwd" <<'EOF'
root:x:0:0:root:/root:/bin/bash
lordos-greeter:x:998:998:LordOS:/var/lib/lordos-greeter:/usr/sbin/nologin
ana:x:1000:1000:Ana:/home/ana:/bin/bash
bob:x:1001:1001:Bob:/home/bob:/bin/bash
nobody:x:65534:65534:nobody:/nonexistent:/usr/sbin/nologin
android:x:60000:60000::/:/usr/sbin/nologin
EOF
printf 'root:x:0:\nplugdev:x:46:ana\n' > "$R/etc/group"
check "no group: made, both people join" "$(mig "$R")" "would run: groupadd --system scanner
would run: usermod --append --groups scanner ana
would run: usermod --append --groups scanner bob
rc=0"

# the group is there with ana already in it: only bob
R=$T/b; mkdir -p "$R/etc"; cp "$T/a/etc/passwd" "$R/etc/passwd"
printf 'root:x:0:\nscanner:x:120:saned,ana\n' > "$R/etc/group"
check "group there, ana in it: only bob" "$(mig "$R")" "would run: usermod --append --groups scanner bob
rc=0"

# everyone in it already: nothing to do (run again)
printf 'scanner:x:120:ana,bob\n' > "$R/etc/group"
check "run again: nothing" "$(mig "$R")" "rc=0"

# a strange name or uid in passwd is skipped, never handed to usermod
R=$T/c; mkdir -p "$R/etc"
printf 'scanner:x:120:\n' > "$R/etc/group"
printf -- '-o:x:1002:1002::/home/x:/bin/sh\nx y:x:1003:1003::/:/bin/sh\nok:x:abc:1::/:/bin/sh\ncarla:x:1004:1004::/home/carla:/bin/bash\n' > "$R/etc/passwd"
check "odd entries skipped" "$(mig "$R")" "would run: usermod --append --groups scanner carla
rc=0"

# a new install (no previous version): only the group; the installers add the first account themselves
check "new install: nobody added here" "$(mig "$T/a" "")" "would run: groupadd --system scanner
rc=0"

# no passwd at all (an image being built): only the group, never a failure
R=$T/d; mkdir -p "$R/etc"
check "no passwd" "$(mig "$R")" "would run: groupadd --system scanner
rc=0"

echo "migration-scanner-group-test: $ok ok, $bad failed"
[ "$bad" -eq 0 ]
