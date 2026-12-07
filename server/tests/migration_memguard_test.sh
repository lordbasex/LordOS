#!/bin/sh
# migration_memguard_test.sh — packaging/migrations/017-0.8.10.1-memory-guard.sh on made-up systems, through the real
# runner packaging/migrations/migrate (its done-record makes 017 run once: a later "off" stays off).
# Run from server/: sh tests/migration_memguard_test.sh
M=../packaging/migrations/017-0.8.10.1-memory-guard.sh
MIG=../packaging/migrations/migrate
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
ok=0; bad=0
check() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); else bad=$((bad + 1)); echo "FAIL $1: wanted [$3], got [$2]"; fi; }
grepc() { if printf '%s' "$2" | grep -q -- "$3"; then ok=$((ok + 1)); else bad=$((bad + 1)); echo "FAIL $1: got: $2"; fi; }
# the runner over a folder holding only 017, its state under the test root
runner() { R=$1; mkdir -p "$T/dir"; cp "$M" "$T/dir/"; LORDOS_MIGRATION_ROOT=$R LORDOS_MIGRATIONS_DIR=$T/dir LORDOS_MIGRATIONS_STATE=$R/var/lib/lordos/migrations sh "$MIG" "${2:-}" 2>&1; }

R=$T/new; mkdir -p "$R"
o=$(runner "$R" "")
grepc "a new install: on" "$o" "017 (memory pressure guard): on"
check "the file says on" "$(cat "$R/etc/lordos/memory-guard" 2>/dev/null)" "on"
check "mode 644" "$(stat -c %a "$R/etc/lordos/memory-guard")" "644"
check "no temporary left" "$(ls -A "$R/etc/lordos" | tr '\n' ' ')" "memory-guard "
[ -e "$R/var/lib/lordos/migrations/017-0.8.10.1-memory-guard" ]; check "the runner recorded it" $? 0
runner "$R" "0.8.10.1" >/dev/null
check "run again: still on" "$(cat "$R/etc/lordos/memory-guard")" "on"
rm -f "$R/etc/lordos/memory-guard"          # the person turns it off (the admin action removes the file)
o=$(runner "$R" "0.8.10.1")
check "a later update after off: nothing runs" "$o" ""
[ -e "$R/etc/lordos/memory-guard" ]; check "a later off stays off" $? 1

R=$T/up; mkdir -p "$R/etc/lordos"
grepc "an update from 0.8.10: on" "$(runner "$R" "0.8.10")" ": on"
check "file" "$(cat "$R/etc/lordos/memory-guard")" "on"

R=$T/link; mkdir -p "$R/etc/lordos"; ln -s /etc/passwd "$R/etc/lordos/memory-guard"
grepc "a link there: left" "$(LORDOS_MIGRATION_ROOT=$R sh -eu "$M")" "left as it is"
check "the link untouched" "$(readlink "$R/etc/lordos/memory-guard")" "/etc/passwd"
R=$T/dirthere; mkdir -p "$R/etc/lordos/memory-guard"
grepc "a folder there: left" "$(LORDOS_MIGRATION_ROOT=$R sh -eu "$M")" "left as it is"
R=$T/off; mkdir -p "$R/etc/lordos"; printf 'off\n' > "$R/etc/lordos/memory-guard"
LORDOS_MIGRATION_ROOT=$R sh -eu "$M" >/dev/null
check "a file already there is kept as it is" "$(cat "$R/etc/lordos/memory-guard")" "off"
R=$T/ro; mkdir -p "$R"; : > "$R/etc"      # /etc/lordos can't be made
o=$(LORDOS_MIGRATION_ROOT=$R sh -eu "$M"; echo "rc=$?")
grepc "can't write: never fails" "$o" "rc=0"
echo "migration-memguard-test: $ok ok, $bad failed"
[ "$bad" -eq 0 ]
