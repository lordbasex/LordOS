# 0.8.10.4: the account folder sharing's smbd runs as (GitHub #528; docs/FOLDER-SHARING.md): lordos-share, a system user
# with no home, no shell, no password and no other group, from /usr/lib/sysusers.d/lordos-fileshare.conf. It is made on a
# new install and on an update; an account that is already there is kept as it is. Nothing is turned on.
# LORDOS_MIGRATION_ROOT is for tests only (server/tests/migration_folder_sharing_test.sh): the commands are printed.
R=${LORDOS_MIGRATION_ROOT:-}
C=/usr/lib/sysusers.d/lordos-fileshare.conf
if [ -n "$R" ]; then
    grep -q '^lordos-share:' "$R/etc/passwd" 2>/dev/null && exit 0
    if [ -x "$R/usr/bin/systemd-sysusers" ]; then echo "would run: systemd-sysusers $C"; else echo "would run: useradd lordos-share"; fi
    exit 0
fi
getent passwd lordos-share >/dev/null 2>&1 && exit 0
if command -v systemd-sysusers >/dev/null 2>&1; then
    systemd-sysusers "$C" >/dev/null 2>&1 || true
fi
# sysusers left out of a small image, or it failed: the same account by hand
getent passwd lordos-share >/dev/null 2>&1 ||
    useradd --system --user-group --no-create-home --home-dir /nonexistent --shell /usr/sbin/nologin \
        --comment "LordOS folder sharing" lordos-share
