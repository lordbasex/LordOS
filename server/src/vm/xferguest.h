/* The transfer folder inside a Linux guest (docs/VIRTUALIZATION.md 6.7.1): where the guest's agent mounts it and the
 * fixed script that does it. In a header of its own so tests/xferguest_test.c runs the very script lord-vm sends.
 *
 * Since 0.8.9.6.3 (#292) the folder is mounted at /media/<person>/LordOS, one mount per person with a home, and each
 * person's ~/LordOS is a link to their own. /media/<person> is where a person's mounted disks live: a LordOS guest's
 * Files (fsops_allowed) writes there, shows thumbnails and lists the folder with the other volumes. Before, the one mount
 * was /mnt/LordOS, outside what a LordOS guest lets its apps write, so the folder was read-only there. The script moves
 * an older guest over by itself at every connection of the agent: its /mnt/LordOS is unmounted and removed and the
 * ~/LordOS links that pointed there point at the new place. A guest with no person (a server with root only) keeps
 * /mnt/LordOS, root's own folder.
 *
 * As root, $1 the parent of the people's folders (XFER_GUEST_MEDIA), $2 the old place (XFER_GUEST_OLD). For each account
 * of a person (uid 1000..59999, a login shell, a plain name): /media/<name> must be a real folder owned by root (made
 * 0750 with an ACL for the person when it isn't there, as udisks makes it; 0755 where setfacl isn't installed), never a
 * link, so the person can't point the mount anywhere else; its LordOS must be free or already the transfer folder
 * (virtiofs). It is mounted there with nosuid,nodev (virtiofs lets the same tag be mounted more than once: one file
 * system). Then, as the person (runuser), ~/LordOS is made when that name is free, or moved when it is the old link.
 * Prints "mounted"; exit 3 when the old place is a link, 4 when it can't be mounted at all. */
#ifndef LORD_VM_XFERGUEST_H
#define LORD_VM_XFERGUEST_H

#include "machine.h"                  /* VM_XFER_TAG */

#define XFER_GUEST_MEDIA "/media"
#define XFER_GUEST_OLD   "/mnt/LordOS"

static const char XFER_MOUNT_SH[] =
    "m=\"$1\"; o=\"$2\"; "
    "ours() { [ \"$(findmnt -rn -o FSTYPE -M \"$1\" 2>/dev/null | head -n 1)\" = virtiofs ]; }; "
    "f=$(getent passwd | awk -F: '$3>=1000 && $3<60000 && $7 !~ /(nologin|false)$/ {print $1}' | { f=; while read -r u; do "
    "case \"$u\" in ''|.*|*[!A-Za-z0-9._-]*) continue;; esac; "
    "h=\"$m/$u\"; p=\"$h/LordOS\"; "
    "if [ ! -e \"$h\" ] && [ ! -L \"$h\" ]; then "
    "mkdir -p \"$m\" && mkdir -m 0750 \"$h\" && chown 0:0 \"$h\" || continue; "
    "setfacl -m \"u:$u:rx\" \"$h\" 2>/dev/null || chmod 0755 \"$h\"; fi; "
    "{ [ -d \"$h\" ] && [ ! -L \"$h\" ] && [ \"$(stat -c %u \"$h\")\" = 0 ]; } || { echo \"$h: not a folder of root's\" >&2; continue; }; "
    "if ! ours \"$p\"; then "
    "if [ -L \"$p\" ] || mountpoint -q \"$p\"; then echo \"$p: taken\" >&2; continue; fi; "
    "mkdir -p \"$p\" && mount -t virtiofs -o nosuid,nodev " VM_XFER_TAG " \"$p\" || continue; fi; "
    "runuser -u \"$u\" -- /bin/sh -c '"
    "l=\"$HOME/LordOS\"; [ -d \"$HOME\" ] || exit 0; "
    "if [ -L \"$l\" ] && [ \"$(readlink \"$l\")\" = \"$2\" ]; then ln -sfn \"$1\" \"$l\"; "
    "elif [ ! -e \"$l\" ] && [ ! -L \"$l\" ]; then ln -s \"$1\" \"$l\"; fi' lordos-xfer \"$p\" \"$o\" >/dev/null 2>&1; "
    "[ -n \"$f\" ] || f=\"$p\"; done; printf '%s' \"$f\"; }); "
    "if [ -n \"$f\" ]; then "
    "if ours \"$o\"; then umount \"$o\" 2>/dev/null || umount -l \"$o\" 2>/dev/null; fi; "
    "if [ -d \"$o\" ] && [ ! -L \"$o\" ] && ! mountpoint -q \"$o\"; then rmdir \"$o\" 2>/dev/null; fi; "
    "elif ! ours \"$o\"; then "
    "[ -L \"$o\" ] && { echo 'not a folder' >&2; exit 3; }; "
    "mkdir -p \"$o\" && mount -t virtiofs -o nosuid,nodev " VM_XFER_TAG " \"$o\" || exit 4; fi; "
    "printf mounted";

#endif
