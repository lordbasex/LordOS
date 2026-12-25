#!/bin/sh
# fs_slowdisk_vm.sh DISK [OUT_DIR] — how long the desktop stands still while lord.fs works on a slow stick a big file is being
# copied to (tests/fs_slowdisk_scene, docs/MAIN-THREAD.md "Saving on a slow disk"). ONLY IN A THROWAWAY VIRTUAL MACHINE: DISK is
# ERASED (exFAT, mounted as a stick is). Needs sudo there, build/lord-server and the theme's bundle. The slow disk is QEMU's:
#   -drive if=none,id=slow,file=slow.img,format=raw,cache=none,throttling.bps-write=14000000,throttling.bps-read=35000000
#   -device virtio-scsi-pci -device scsi-hd,drive=slow,removable=on
# FS=exfat (or ext4); COLD=1: nothing stays in memory, as for a folder not looked at yet; KINDS='"write","list"', FORMS=0 (the calls
# that answer on lord-server's thread) or 1 (their Async forms): only those. OUTSIDE=1: another
# program copies, not LordOS.
set -eu
PATH=$PATH:/usr/sbin
cd "$(dirname "$0")/.."
DISK=${1:?usage: fs_slowdisk_vm.sh DISK [OUT_DIR]} OUT=${2:-/var/tmp/fs-slowdisk-out} U=$(id -un) M=/media/$(id -un)/slow BIG=/var/tmp/fs-slow-big.bin
systemd-detect-virt -q || { echo "only in a virtual machine: $DISK is erased"; exit 2; }
command -v mkfs.exfat >/dev/null || { echo "skipped: needs mkfs.exfat"; exit 77; }
findmnt -n "$M" >/dev/null && sudo umount "$M"
sudo mkdir -p "$M" /run/lordos
sudo wipefs -qa "$DISK"
if [ "${FS:-exfat}" = exfat ]; then
    sudo mkfs.exfat "$DISK" >/dev/null; sudo mount -t exfat -o "uid=$(id -u),gid=$(id -g),umask=077" "$DISK" "$M"
else sudo "mkfs.$FS" -q "$DISK"; sudo mount "$DISK" "$M"; sudo chown "$(id -u):$(id -g)" "$M"; fi
printf '{"kinds":[%s],"forms":[%s],"round":%s,"outside":%s}\n' "${KINDS:-}" "${FORMS:-0,1}" "${ROUND:-12000}" "$([ -n "${OUTSIDE:-}" ] && echo true || echo false)" >/var/tmp/fs-slow-scene.json
C=
[ -z "${COLD:-}" ] || { sudo sh -c 'while :; do echo 3 >/proc/sys/vm/drop_caches; sleep 0.2; done' & C=$!; }
O=
[ -z "${OUTSIDE:-}" ] || { (while :; do cp "$BIG" "$M/outside.bin"; done) & O=$!; }
[ -f "$BIG" ] || head -c 900M /dev/urandom >"$BIG"
SCENE_WAIT=${SCENE_WAIT:-900} SCENE_TIMEOUT=${SCENE_TIMEOUT:-920} SCENE_LOG=1 USER=$U tests/app_scene_headless.sh fs_slowdisk_scene "$OUT" || rc=$?
[ -z "$O" ] || { kill "$O"; pkill -x cp || true; while pgrep -x cp >/dev/null; do sleep 1; done; }
[ -z "$C" ] || sudo pkill -P "$C" 2>/dev/null || sudo kill "$C"
grep -ah 'stall:' "$OUT"/*server.log 2>/dev/null | grep -a ' call fs\.' | sort -t' ' -k3 -rn | awk '!seen[$6]++' | head -20
sudo umount "$M"
exit "${rc:-0}"
