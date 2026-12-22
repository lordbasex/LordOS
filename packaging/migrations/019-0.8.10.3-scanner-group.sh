# 0.8.10.3: USB scanners for the people who use this computer (GitHub #370; docs/SESSIONS.md, "New user"). lord-sessiond
# sessions have no logind seat, so the uaccess ACLs a Debian desktop gets never reach a LordOS session; libsane1's udev
# rule (99-libsane1.rules) gives a scanner it knows to the scanner group instead (setfacl g:scanner:rw). That group only
# came with sane-utils, so a person had to install it, run usermod and sign in again.
#   - the scanner system group is made when it doesn't exist (sane-utils' postinst keeps one that is there);
#   - on an update (LORDOS_OLD_VERSION set), every person's account (uid 1000-59999 in /etc/passwd) joins it; on a new
#     install nobody is added here: the installer, install.sh (the user it sets up) and the first-run setup add the first
#     account, and Settings > Users every new one;
#   - udev applies its rules again to the USB devices already connected, so a scanner plugged in before gets the ACL.
# A member gets the scanner's device node, nothing else. It takes effect after a restart (the person's services, kept
# running between sign-ins, keep their old groups until then). Running it again
# changes nothing; a usermod that fails never fails the package. LORDOS_MIGRATION_ROOT is for tests only
# (server/tests/migration_scanner_group_test.sh): /etc/passwd and /etc/group are read there and the commands are printed,
# never run.
R=${LORDOS_MIGRATION_ROOT:-}
run() { if [ -n "$R" ]; then echo "would run: $*"; else "$@" >/dev/null 2>&1 || true; fi; }
has_group() { if [ -n "$R" ]; then grep -q '^scanner:' "$R/etc/group" 2>/dev/null; else getent group scanner >/dev/null 2>&1; fi; }
has_group || run groupadd --system scanner
[ -n "${LORDOS_OLD_VERSION:-}" ] || exit 0
[ -f "$R/etc/passwd" ] || exit 0
# the members already listed in /etc/group (scanner:x:gid:a,b,c)
members=$(grep '^scanner:' "$R/etc/group" 2>/dev/null | head -n 1 | cut -d: -f4 | tr ',' ' ')
while IFS=: read -r name _ uid _; do
    case $uid in ''|*[!0-9]*) continue ;; esac
    [ "$uid" -ge 1000 ] && [ "$uid" -le 59999 ] || continue
    case $name in ''|*[!A-Za-z0-9._-]*|-*) continue ;; esac
    case " $members " in *" $name "*) continue ;; esac
    run usermod --append --groups scanner "$name"
done < "$R/etc/passwd"
[ -z "$R" ] || exit 0
if [ -d /run/udev ] && command -v udevadm >/dev/null 2>&1; then
    udevadm trigger --subsystem-match=usb --action=change >/dev/null 2>&1 || true
fi
exit 0
