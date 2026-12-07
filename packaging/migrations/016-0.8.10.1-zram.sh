# 0.8.10.1: compressed swap in RAM by default (approved by the maintainer on 2026-12-07; docs/SESSIONS.md, "Memory").
# The lordos package now Depends on Debian's systemd-zram-generator and ships its drop-in
# /usr/lib/systemd/zram-generator.conf.d/50-lordos.conf (half of the RAM, at most 8 GB, zstd, priority 100 ahead of
# the installer's swap file). The generator makes /dev/zram0 at every boot; this starts it once on a running system,
# so an update doesn't wait for a restart. fstab and the swap file are never touched (hibernation, where someone set it
# up, keeps resuming from the disk swap).
# Only when all of this is true, else nothing is changed and the reason is printed:
#   - the generator and LordOS's drop-in are installed;
#   - systemd runs the system (not an image being built, not a container without it);
#   - no zram swap is active yet, zram-tools' zramswap.service isn't enabled (it uses /dev/zram0 too) and the kernel's
#     command line doesn't say systemd.zram=0;
#   - after systemctl daemon-reload the generator made dev-zram0.swap (the administrator didn't turn it off).
# Running it again changes nothing. It never fails the package's configuration.
# LORDOS_MIGRATION_ROOT (tests only): files are read there and nothing is written or run except the decision, printed.
R=${LORDOS_MIGRATION_ROOT:-}
say() { echo "LordOS: migration 016 (zram swap): $*"; }
[ -x "$R/usr/lib/systemd/system-generators/zram-generator" ] || { say "systemd-zram-generator isn't installed: nothing changed"; exit 0; }
[ -f "$R/usr/lib/systemd/zram-generator.conf.d/50-lordos.conf" ] || { say "LordOS's zram settings aren't installed: nothing changed"; exit 0; }
[ -d "$R/run/systemd/system" ] || { say "systemd isn't running (an image being built?): zram starts at the next boot"; exit 0; }
if grep -qs '^/dev/zram' "$R/proc/swaps"; then say "a zram swap is already active: nothing changed"; exit 0; fi
for w in "$R"/etc/systemd/system/*.wants/zramswap.service; do
    [ -e "$w" ] || [ -L "$w" ] || continue
    say "zram-tools' zramswap.service is enabled and owns /dev/zram0: nothing changed"; exit 0
done
if tr ' ' '\n' < "$R/proc/cmdline" 2>/dev/null | grep -qE '^systemd\.zram=(0|no|false|off)$'; then
    say "systemd.zram=0 on the kernel's command line: nothing changed"; exit 0
fi
if [ -n "$R" ]; then say "would reload systemd and start dev-zram0.swap"; exit 0; fi
command -v systemctl >/dev/null 2>&1 || { say "no systemctl: zram starts at the next boot"; exit 0; }
systemctl daemon-reload >/dev/null 2>&1 || true
if [ ! -e /run/systemd/generator/dev-zram0.swap ]; then
    say "the generator made no zram device (turned off by the administrator): nothing changed"; exit 0
fi
if timeout 60 systemctl start dev-zram0.swap >/dev/null 2>&1 && grep -qs '^/dev/zram0' /proc/swaps; then
    say "zram swap on: $(awk '$1 == "/dev/zram0" { printf "%d MB, priority %s", $3 / 1024, $5 }' /proc/swaps)"
else
    say "dev-zram0.swap didn't start now (see journalctl -u systemd-zram-setup@zram0): it is tried again at the next boot"
fi
exit 0
