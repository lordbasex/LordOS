#!/bin/sh
# zram_shutdown_test.sh — the zram swap stays on until every process has ended at a shutdown (#500): the two files that do
# it say what they must, udev accepts the rule, and mkdeb.sh installs both where systemd and udev read them. What systemd
# then does at a real shutdown was measured on a VM (docs/SESSIONS.md, "Memory"). Run from server/.
cd "$(dirname "$0")/../.." || exit 1
fails=0
check() { if [ "$2" = 0 ]; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
D=packaging/systemd/zram-setup-lordos-slice.conf
R=packaging/udev/61-lordos-zram.rules
[ "$(grep -v '^#' $D)" = "[Service]
Slice=system.slice" ]; check "the drop-in only sets the slice" $?
[ "$(grep -v '^#' $R)" = 'SUBSYSTEM=="block", KERNEL=="zram[0-9]*", SYMLINK=""' ]; check "the rule only clears a zram device's links" $?
if command -v udevadm >/dev/null 2>&1 && udevadm verify --help >/dev/null 2>&1; then udevadm verify --resolve-names=never $R >/dev/null 2>&1; check "udev accepts the rule" $?; fi
grep -q "^install .*$D \"\$PKG/usr/lib/systemd/system/systemd-zram-setup@.service.d/50-lordos.conf\"\$" tools/iso/mkdeb.sh; check "mkdeb.sh installs the drop-in" $?
grep -q "^install .*$R \"\$PKG/usr/lib/udev/rules.d/61-lordos-zram.rules\"\$" tools/iso/mkdeb.sh; check "mkdeb.sh installs the rule" $?
[ "$fails" = 0 ]
