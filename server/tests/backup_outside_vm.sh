#!/bin/sh
# backup_outside_vm.sh "SSH COMMAND" [PART] — tests/backup_outside_vm.py in a throwaway virtual machine (Debian 13 with lordos, cryptsetup, btrfs-progs, xfsprogs, exfatprogs and
# nfs-kernel-server, and an account with sudo that asks for no password). Run from server/ after `make build/lord-server-test build/lordos-backup`
# and `npm run build`.
# It sends those, the fonts and the texts, and no disk or folder of this computer is given to the machine.
set -e
SSH=$1
[ -n "$SSH" ] || { echo "usage: $0 \"ssh …\" [part]"; exit 2; }
$SSH 'systemd-detect-virt -q --vm' || { echo "that isn't a virtual machine"; exit 2; }
M=; [ ! -x build/lord-media ] || M=server/build/lord-media          # (it writes the pictures)
tar -C .. -cf - $M server/build/lord-server-test server/build/lordos-backup server/tests/backup_outside_vm.py server/tests/backup_outside_window.js server/tests/backup_jobs_scene/pre.js themes/default assets | $SSH 'mkdir -p ~/lordos-tree && tar -C ~/lordos-tree -xf -'
$SSH "sudo touch /etc/lordos-throwaway-vm; sudo python3 ~/lordos-tree/server/tests/backup_outside_vm.py ~/lordos-tree \$(id -un) $2"
