#!/bin/sh
# coldstart_slowdisk.sh <tree> <label> [seconds] [riops] [rbps] — a headless session start on a cold, slow disk
# (docs/MAIN-THREAD.md, "A session start on a cold, busy disk"). Not part of `make test`: it needs sudo (a loop
# device, a cgroup, a private mount namespace) and about a minute per run. <tree> is a LordOS checkout after
# `npm run build` and `make` (BIN=path: another build/lord-server with that tree's assets); the stall lines and the
# log go to /var/tmp/lordslow/out/<label>.log. KEEPHOME=1 keeps the session's home (the font catalog's cache) from the
# run before; REFRESH=1 makes the image again.
#  - the LordOS tree it runs from (binary, assets, theme bundle), its HOME, and copies of /usr/share/{fonts,themes,
#    applications,icons} live on an ext4 image on a loop device, mounted again for each run (nothing of it cached);
#  - the run is in a cgroup whose io.max throttles that loop device (riops/rbps, and the same for writes);
#  - /usr/share/{fonts,themes,applications,icons} are bind-mounted from the image in a private mount namespace.
set -e
SRC=$1; LABEL=$2; SECS=${3:-45}; RIOPS=${4:-40}; RBPS=${5:-4194304}
W=/var/tmp/lordslow
IMG=$W/disk.img; MNT=$W/mnt; OUT=$W/out; CG=/sys/fs/cgroup/lordslow
U=$(id -u); G=$(id -g)
mkdir -p $W $OUT
sudo umount $MNT 2>/dev/null || true
if [ ! -f $IMG ] || [ -n "$REFRESH" ]; then
    rm -f $IMG; truncate -s 3G $IMG; /usr/sbin/mkfs.ext4 -q -F $IMG
    mkdir -p $MNT; sudo mount -o loop $IMG $MNT; sudo chown $U:$G $MNT
    mkdir -p $MNT/sys; for d in fonts themes applications icons; do cp -a /usr/share/$d $MNT/sys/; done
    sudo umount $MNT
fi
mkdir -p $MNT; sudo mount -o loop $IMG $MNT
# the tree under test (replaced each run)
rm -rf $MNT/repo; [ -n "$KEEPHOME" ] || rm -rf $MNT/home; mkdir -p $MNT/repo/server/build $MNT/repo/themes $MNT/home/.config/lordos
cp -a $SRC/package.json $SRC/code-manifest.json $SRC/code-manifest.d $SRC/assets $MNT/repo/
cp -a $SRC/themes/default $MNT/repo/themes/
cp -a ${BIN:-$SRC/server/build/lord-server} $MNT/repo/server/build/lord-server
printf '{"schema": 9, "desktopChosen": true, "language": "es", "sessionRestore": "auto", "welcomeShown": true}\n' >$MNT/home/.config/lordos/settings.json
chmod 700 $MNT/home
sync
# cold: everything on the image leaves the cache
sudo umount $MNT; sudo mount -o loop $IMG $MNT
LOOP=$(findmnt -n -o SOURCE $MNT); MAJMIN=$(lsblk -n -d -o MAJ:MIN $LOOP | tr -d ' ')
sudo mkdir -p $CG
echo "$MAJMIN riops=$RIOPS rbps=$RBPS wiops=$RIOPS wbps=$RBPS" | sudo tee $CG/io.max >/dev/null
RT=$(mktemp -d /tmp/lslow.XXXXXX); chmod 700 $RT
LOG=$OUT/$LABEL.log
sudo sh -c "echo \$\$ > $CG/cgroup.procs; exec unshare -m sh -c '
  for d in fonts themes applications icons; do mount --bind $MNT/sys/\$d /usr/share/\$d; done
  cd $MNT/repo/server
  exec setpriv --reuid=$U --regid=$G --init-groups env -i PATH=/usr/bin:/bin HOME=$MNT/home USER=$(id -un) XDG_RUNTIME_DIR=$RT \
     LORD_GPU=0 LANG=es_AR.UTF-8 LORD_HEADLESS_DRAW=1 ${STRACE:+strace -f -tt -T -o $OUT/$LABEL.strace -e trace=%file,read,pread64,write,fsync,fdatasync,rename,mmap,getdents64} \
     dbus-run-session -- ./build/lord-server --headless 1280x800 --timeout $SECS'" >$LOG 2>&1 || true
rm -rf $RT
ls -la $MNT/home/.cache/lordos/ >&2 2>/dev/null || true
for f in $MNT/home/.cache/lordos/*.log; do [ -f "$f" ] && cat "$f" >>$LOG; done
sudo umount $MNT || true
echo "== $LABEL"
grep -a -E 'stall: [0-9]{3,}|watchdog|session is shown|hash ok|main loop is back' $LOG | cut -c1-200
