#!/bin/sh
# backup_stop_scene.sh OUT_DIR [theme] [language] [dark|light] — Stop and Pause on a disk that takes its time (docs/BACKUP-JOBS.md 16.6), with the real backups
# of a real headless desktop: in every phase of one (it looks at the disk, counts, copies, copies a large file, deletes what is old, waits for the disk to
# save), from the window, from the menu bar item and with `lordos-backup stop`. How long each took, and the pictures. A test tool, never installed.
# The home is made up, and the disk is a tmpfs in a namespace of its own, where this computer's disks and sockets don't exist.
cd "$(dirname "$0")/.." || exit 1
command -v bwrap >/dev/null && [ -x build/lordos-backup ] || { echo "skipped: needs bwrap and build/lordos-backup"; exit 77; }
make -s build/slowcalls-preload.so || exit 1
exec bwrap --dev-bind / / --tmpfs /run --tmpfs /media --dir /media/scene/Respaldo --size $((512 << 20)) --tmpfs /media/scene/Respaldo \
    --unsetenv LORDOS_SESSIOND --unsetenv DBUS_SESSION_BUS_ADDRESS --unsetenv XDG_RUNTIME_DIR --setenv SUDO_USER scene --setenv USER scene --setenv SCENE_DISKS Respaldo \
    --setenv SCENE_SIZE "${SCENE_SIZE:-1300x860}" --setenv SCENE_TIMEOUT "${SCENE_TIMEOUT:-400}" --setenv SCENE_WAIT "${SCENE_WAIT:-390}" --setenv SCENE_PRELOAD build/slowcalls-preload.so \
    sh tests/app_scene_headless.sh backup_stop_scene "$@"
