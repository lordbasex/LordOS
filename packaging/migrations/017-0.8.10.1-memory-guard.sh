# 0.8.10.1: the memory pressure guard is on by default (the maintainer's decision of 2026-12-07; docs/SESSIONS.md,
# "Memory pressure guard"). lord-sessiond's guard acts only while /etc/lordos/memory-guard says "on" (root-owned, 0644,
# not a link: sec/memguard.h MG_CONF), the file the closed admin action memory-guard on|off writes or removes. This
# writes it once, on an update to 0.8.10.1 and on every new install (the ISO, the Raspberry Pi image and install.sh
# all configure the lordos package, whose postinst runs the migrations).
# Once only: /usr/lib/lordos/migrate records 017 in /var/lib/lordos/migrations after it ran, so a later update never
# runs it again and a person who turned the guard off (Settings → General → Memory) keeps it off.
# If anything is already at that path (a file, a link, a folder) it is left as it is. It never fails the package's
# configuration.
# LORDOS_MIGRATION_ROOT (tests only): the file is written under that folder instead of /.
R=${LORDOS_MIGRATION_ROOT:-}
F=$R/etc/lordos/memory-guard
say() { echo "LordOS: migration 017 (memory pressure guard): $*"; }
if [ -e "$F" ] || [ -L "$F" ]; then say "$F is already there: left as it is"; exit 0; fi
mkdir -p "$R/etc/lordos" 2>/dev/null || { say "can't make $R/etc/lordos: the guard stays off"; exit 0; }
T=$R/etc/lordos/.memory-guard.017
rm -f "$T"
if (umask 022 && set -C && printf 'on\n' > "$T") 2>/dev/null && chmod 644 "$T" && mv -T "$T" "$F" 2>/dev/null; then
    say "on (Settings → General → Memory turns it off)"
else
    rm -f "$T"; say "couldn't write $F: the guard stays off"
fi
exit 0
