#!/bin/sh
# backup_outside_vm.sh "SSH COMMAND" [PART] — tests/backup_outside_vm.py in a throwaway virtual machine (Debian 13 with lordos, cryptsetup, btrfs-progs, xfsprogs, exfatprogs and
# nfs-kernel-server, and an account with sudo that asks for no password). Run from server/ after `make build/lord-server-test build/lordos-backup`
# and `npm run build`.
# It sends those, the fonts and the texts, and no disk or folder of this computer is given to the machine.
set -e
SSH=$1
[ -n "$SSH" ] || { echo "usage: $0 \"ssh …\" [part]"; exit 2; }
$SSH 'systemd-detect-virt -q --vm' || { echo "that isn't a virtual machine"; exit 2; }
# it makes file systems, mounts over /mnt and /srv and deletes that account's settings of Backups: whoever made the machine for this says so in it, by hand
$SSH 'test -f /etc/lordos-throwaway-vm' || { echo "backup-outside-vm: that machine doesn't have /etc/lordos-throwaway-vm. Only make that file (sudo touch) in one that can be lost"; exit 2; }
M=; [ ! -x build/lord-media ] || M=server/build/lord-media          # (it writes the pictures)
tar -C .. -cf - $M server/build/lord-server-test server/build/lordos-backup server/tests/backup_outside_vm.py server/tests/backup_outside_window.js server/tests/backup_jobs_scene/pre.js themes/default assets | $SSH 'mkdir -p ~/lordos-tree && tar -C ~/lordos-tree -xf -'
$SSH "sudo python3 ~/lordos-tree/server/tests/backup_outside_vm.py ~/lordos-tree \$(id -un) $2"
