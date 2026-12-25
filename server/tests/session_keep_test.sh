#!/bin/bash
# session_keep_test.sh — the unit that holds a person's /run/user/<uid> (docs/SESSIONS.md, "The runtime folder is held") is
# what was approved and nothing more: what it runs, as whom, its PAM file, who starts it, and that the package carries both.
# What it does with logind can only be seen on a running system (docs/SESSIONS.md).
set -u
cd "$(dirname "$0")/../.." || exit 2
n=0 bad=0
ok() { n=$((n + 1)); if ! eval "$2"; then bad=$((bad + 1)); echo "FAIL $1"; fi; }
U=packaging/systemd/lordos-keep@.service P=packaging/pam.d/lordos-keep
lines() { grep -v '^[[:space:]]*\(#\|$\)' "$1"; }
ok "it runs only sleep"             '[ "$(lines $U | grep ^Exec)" = "ExecStart=/usr/bin/sleep infinity" ]'
ok "as that user"                   '[ "$(lines $U | grep -E "^(User|Group|SupplementaryGroups|DynamicUser)=")" = "User=%i" ]'
ok "no privilege is given"          '! lines $U | grep -qE "^(AmbientCapabilities|CapabilityBoundingSet|Environment|Delegate)"'
ok "with its own PAM service"       'lines $U | grep -qx "PAMName=lordos-keep"'
ok "tied to that user's manager"    'lines $U | grep -qx "Requires=user@%i.service" && lines $U | grep -qx "After=user@%i.service"'
ok "comes back when it is killed"   'lines $U | grep -qx "Restart=always"'
# after user-del's 0.3 s, before logind's 10 s (UserStopDelaySec)
ok "in time"                        'r=$(lines $U | sed -n "s/^RestartSec=//p"); [ "$r" -ge 2 ] && [ "$r" -le 6 ]'
ok "never started at boot"          '! lines $U | grep -q "^\[Install\]"'
ok "the PAM file"                   '[ "$(lines $P)" = "account required pam_permit.so
session required pam_systemd.so class=background" ]'
ok "lord-sessiond starts it, with a number" 'grep -q "\"lordos-keep@%u.service\", (unsigned)uid" server/src/remote/sess.c'
ok "and nothing else names it"      '[ "$(grep -rl "lordos-keep@%" server/src)" = server/src/remote/sess.c ]'
ok "the package carries both"       'grep -q "install .*packaging/systemd/lordos-keep@.service" tools/iso/mkdeb.sh && grep -q "install .*packaging/pam.d/lordos-keep" tools/iso/mkdeb.sh'
echo "session-keep: $n checks, $bad failures"
[ $bad = 0 ]
