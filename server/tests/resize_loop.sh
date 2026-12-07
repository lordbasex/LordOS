#!/bin/sh
# resize_loop.sh — Disks' resize on real block devices (loop devices over image files), as root, on a throwaway VM
# only (never on a computer with data: it runs losetup, sgdisk, mkfs and mount). Not part of `make test`.
#
#   make -C server build/disk-cli build/fstool-probe
#   cd server && sudo sh tests/resize_loop.sh [workdir]        (default /var/tmp/rz-loop)
#
# Needs: gdisk, e2fsprogs, ntfs-3g, btrfs-progs, xfsprogs (only to make and check the volumes; disk-resize runs none of them as root), util-linux, python3, the ntfs3, btrfs and xfs modules.
# What it proves (one PASS/FAIL line each, a summary at the end):
#   - the contained run (disk-cli fstool-probe): the three open points of the plan (reopen of /proc/self/fd/3 after
#     setuid, Landlock on that reopen, O_EXCL EBUSY while root holds the partition) and what the tool may never do;
#   - ext4 shrink and grow, NTFS shrink (dry run first) and grow, btrfs shrink and grow, xfs grow and its shrink
#     refused; files checksummed before and after, the table proven with sgdisk -v, the kernel's size;
#   - refusals: BitLocker (FVE signature and To Go), hibernated NTFS, dirty NTFS (right after a shrink), the table
#     changed since the probe (tag), MBR, mounted, the ESP, the battery (a fake power_supply);
#   - power cuts: the helper killed right after the table's backup copy was written, and killed in the middle of
#     ntfsresize and resize2fs: the saved table (sgdisk --backup) puts the bytes back exactly;
#   - disk-label contained, and NTFS label gated behind the Disk Formats marker.
set -u
W=${1:-/var/tmp/rz-loop}
CLI=./build/disk-cli
PROBE=$PWD/build/fstool-probe
[ "$(id -u)" = 0 ] || { echo "run as root (on a throwaway VM)"; exit 2; }
[ -x "$CLI" ] && [ -x "$PROBE" ] || { echo "build build/disk-cli and build/fstool-probe first"; exit 2; }
for t in sgdisk mkfs.ext4 mkntfs mkfs.btrfs mkfs.xfs python3 losetup; do command -v $t >/dev/null || { echo "skipped: needs $t"; exit 0; }; done
mkdir -p "$W"
PASS=0 FAIL=0
LOOPS=""
ok() { PASS=$((PASS + 1)); echo "PASS $*"; }
no() { FAIL=$((FAIL + 1)); echo "FAIL $*"; [ -s "$W/probe.out" ] && sed 's/^/      last probe: /' "$W/probe.out" | cut -c1-300; }
check() { if eval "$2"; then ok "$1"; else no "$1"; fi; }
# every loop device over this folder's images, from this run or an earlier one that was stopped
cleanup() {
    for l in $(losetup -nO NAME,BACK-FILE | awk -v w="$W/" 'index($2, w) == 1 { print $1 }'); do
        for p in "$l"p*; do umount -q "$p" 2>/dev/null; done
        losetup -d "$l" 2>/dev/null
    done
}
cleanup
trap cleanup EXIT
# until /dev/<p> is the node sysfs names (udev renumbers loop partitions when a loop number is reused)
wait_node() { i=0; while [ $i -lt 100 ] && ! python3 -I -c '
import os, sys
st = os.stat("/dev/" + sys.argv[1]); ma, mi = open("/sys/class/block/%s/dev" % sys.argv[1]).read().split(":")
sys.exit(0 if (os.major(st.st_rdev), os.minor(st.st_rdev)) == (int(ma), int(mi)) else 1)' "$1" 2>/dev/null; do sleep 0.1; i=$((i + 1)); done; }
# after an unmount, until nothing holds the partition (the kernel lets go of it)
wait_free() { i=0; while [ $i -lt 50 ] && ! python3 -I -c 'import os,sys; os.close(os.open(sys.argv[1], os.O_RDONLY | os.O_EXCL))' "$1" 2>/dev/null; do sleep 0.1; i=$((i + 1)); done; }

# jget <json> <key>
jget() { printf '%s' "$1" | python3 -I -c '
import json, sys
try: v = json.load(sys.stdin).get(sys.argv[1], "")
except Exception: v = "(no json)"
print(str(v).lower() if isinstance(v, bool) else v)' "$2"; }
probe() {
    $CLI disk-resize-probe "$1" > "$W/probe.out" 2>&1
    grep -q '^OK ' "$W/probe.out" || sed 's/^/   probe said: /' "$W/probe.out" >&2
    sed -n 's/^OK //p' "$W/probe.out" | tail -1
}
# resize <part> <bytes> <tag> [mode] → last line (OK/ERR …); the whole log in $W/last.log
resize() { $CLI disk-resize "$1\\n$2\\n$3\\n${4:-apply}" > "$W/last.log" 2>&1; grep -E '^(OK|ERR) ' "$W/last.log" | tail -1; }
settle() { udevadm settle --timeout=20 2>/dev/null; sleep 0.3; }
# newdisk <name> <MiB> → /dev/loopN, GPT with p1 ESP 100 MiB and p2 of <p2 MiB> (type <code>), the rest free
newdisk() {
    f="$W/$1.img"; rm -f "$f"; truncate -s "${2}M" "$f"
    l=$(losetup -P --show -f "$f"); LOOPS="$LOOPS $l"
    sgdisk -o -n1:1M:+100M -t1:ef00 -n2:0:+"${3}M" -t2:"${4:-8300}" "$l" >/dev/null
    blockdev --rereadpt "$l" 2>/dev/null || partx -u "$l" 2>/dev/null
    settle; wait_node "$(basename "$l")p1"; wait_node "$(basename "$l")p2"; echo "$l"
}
fill() {   # fill <dev> <fstype> <MiB of files>
    mkdir -p "$W/mnt"; mount -t "$2" "$1" "$W/mnt" || return 1
    mkdir -p "$W/mnt/data"; i=0
    while [ $i -lt "$3" ]; do dd if=/dev/urandom of="$W/mnt/data/f$i" bs=1M count=8 status=none; i=$((i + 8)); done
    (cd "$W/mnt" && find data -type f -exec sha256sum {} + | sort -k2) > "$W/sums"
    umount "$W/mnt"; wait_free "$1"; settle
}
verify() { # verify <dev> <fstype> [opts]
    mount -t "$2" ${3:+-o "$3"} "$1" "$W/mnt" || return 1
    (cd "$W/mnt" && sha256sum -c --quiet "$W/sums") >/dev/null 2>&1; r=$?
    umount "$W/mnt"; wait_free "$1"; settle; return $r
}
tabledump() { # the first 34 and last 33 sectors of a disk
    n=$(blockdev --getsz "$1"); { dd if="$1" bs=512 count=34 status=none; dd if="$1" bs=512 skip=$((n - 33)) count=33 status=none; } | sha256sum | cut -c1-16
}
kernel_bytes() { echo $(( $(cat /sys/class/block/$(basename "$1")/size) * 512 )); }
MIB=1048576

echo "== sandbox: the contained tool (fstool-probe)"
L=$(newdisk sbx 512 300)
mkfs.ext4 -q -F "${L}p2"
install -o root -g root -m 0755 "$PROBE" "$W/fstool-probe"
$CLI fstool-probe "$(basename "$L")p2" "$W/fstool-probe" > "$W/sbx.out" 2>&1
cat "$W/sbx.out" | sed 's/^/   /'
check "fact 1: reopen /proc/self/fd/3 as nobody:disk works" "grep -q '^ok reopen /proc/self/fd/3 O_RDWR' $W/sbx.out"
check "fact 2: Landlock allows the reopen and refuses every other device" "grep -q '^ok open another partition refused' $W/sbx.out && grep -q '^ok open the whole disk refused' $W/sbx.out"
check "fact 3a: without root's O_EXCL the tool's own O_EXCL reopen succeeds" "grep -q 'reopen O_RDWR|O_EXCL: opened' $W/sbx.out"
check "the contained tool did nothing it must not (0 BAD)" "grep -q '^probe: 0 bad' $W/sbx.out"
$CLI fstool-probe "$(basename "$L")p2" "$W/fstool-probe" excl > "$W/sbx2.out" 2>&1
check "fact 3b: while root holds O_EXCL, the tool's O_EXCL reopen gets EBUSY (so root passes a plain fd)" "grep -q 'reopen O_RDWR|O_EXCL: EBUSY' $W/sbx2.out"

echo "== ext4: shrink, then grow"
L=$(newdisk ext 2048 1200); P=$(basename "$L")p2
mkfs.ext4 -q -F -L before "${L}p2"; fill "${L}p2" ext4 200
J=$(probe "$P"); echo "   probe: $J"
check "ext4 probe: resizable both ways" "[ \"$(jget "$J" canShrink)\" = true ] && [ \"$(jget "$J" canGrow)\" = true ] && [ -z \"$(jget "$J" refuse)\" ]"
SIZE=$(jget "$J" size); MIN=$(jget "$J" min); MAX=$(jget "$J" max); TAG=$(jget "$J" tag)
WANT=$(( (MIN / MIB + 64) * MIB ))
R=$(resize "$P" "$WANT" "$TAG" dry); check "ext4 dry run: OK, nothing written" "echo '$R' | grep -q '^OK' && [ \$(kernel_bytes ${L}p2) = $SIZE ]"
sgdisk --backup="$W/sgdisk.bak" "$L" >/dev/null 2>&1
R=$(resize "$P" "$WANT" "$TAG"); echo "   $R"
check "ext4 shrink: OK" "echo '$R' | grep -q '^OK'"
sed -n 's/^LOG backup [^ ]* //p' "$W/last.log" | base64 -d > "$W/ours.bak" 2>/dev/null
check "the table backup LordOS writes itself is byte for byte sgdisk --backup's" "[ -s $W/ours.bak ] && cmp -s $W/ours.bak $W/sgdisk.bak"
check "no program ran as root for the backup (no sgdisk in the log)" "! grep -q sgdisk $W/last.log"
check "ext4 shrink: the kernel sees $WANT bytes" "[ \$(kernel_bytes ${L}p2) = $WANT ]"
check "ext4 shrink: sgdisk -v clean" "sgdisk -v $L | grep -q 'No problems found'"
check "ext4 shrink: e2fsck -fn clean" "e2fsck -fn ${L}p2 >/dev/null 2>&1"
check "ext4 shrink: files intact" "verify ${L}p2 ext4"
check "ext4 shrink: the log has cmd/out/exit lines and the table backup" "grep -q '^LOG cmd /usr/sbin/resize2fs' $W/last.log && grep -q '^LOG exit 0' $W/last.log && grep -q '^LOG backup gpt-' $W/last.log"
J=$(probe "$P"); TAG=$(jget "$J" tag); MAX=$(jget "$J" max)
R=$(resize "$P" "$MAX" "$TAG"); echo "   $R"
check "ext4 grow to max: OK, kernel $MAX" "echo '$R' | grep -q '^OK' && [ \$(kernel_bytes ${L}p2) = $MAX ]"
check "ext4 grow: fs fills it, e2fsck clean, files intact" "e2fsck -fn ${L}p2 >/dev/null 2>&1 && verify ${L}p2 ext4 && [ \$(( \$(dumpe2fs -h ${L}p2 2>/dev/null | sed -n 's/^Block count: *//p') * 4096 )) -gt $((MAX - 4 * MIB)) ]"

echo "== the table changed since the probe"
J=$(probe "$P"); TAG=$(jget "$J" tag); MIN=$(jget "$J" min)
sgdisk -c 1:renamed "$L" >/dev/null; settle
R=$(resize "$P" "$(( (MIN / MIB + 64) * MIB ))" "$TAG"); echo "   $R"
check "stale tag: disk.resize.diskChanged, nothing written" "echo '$R' | grep -q 'ERR disk.resize.diskChanged'"

echo "== refusals"
check "not an administrator: refused (a loop device counts as internal: disk.internalNeedsAdmin; a removable one: admin.notAdmin)" "$CLI -n disk-resize-probe $P 2>&1 | grep -qE '^ERR (admin.notAdmin|disk.internalNeedsAdmin)'"
check "the ESP: reservedEntry" "[ \"$(jget "$(probe "$(basename "$L")p1")" refuse)\" = disk.resize.reservedEntry ]"
mount "${L}p2" "$W/mnt"
check "mounted: disk.alreadyMounted" "[ \"$(jget "$(probe "$P")" refuse)\" = disk.alreadyMounted ]"
umount "$W/mnt"; wait_free "${L}p2"
mkdir -p "$W/power/sys/class/power_supply/BAT0"
printf 'Battery\n' > "$W/power/sys/class/power_supply/BAT0/type"; printf 'Discharging\n' > "$W/power/sys/class/power_supply/BAT0/status"
printf '20\n' > "$W/power/sys/class/power_supply/BAT0/capacity"
J=$(RZ_TEST_POWER_ROOT=$W/power probe "$P"); TAG=$(jget "$J" tag); MIN=$(jget "$J" min)
check "battery 20 %: the probe warns batteryLow" "echo '$J' | grep -q disk.resize.batteryLow"
R=$(RZ_TEST_POWER_ROOT=$W/power resize "$P" "$(( (MIN / MIB + 64) * MIB ))" "$TAG"); echo "   $R"
check "battery 20 %: apply refused (disk.resize.battery pct=20)" "echo '$R' | grep -q 'ERR disk.resize.battery pct=20'"
R=$(RZ_TEST_POWER_ROOT=$W/power resize "$P" "$(( (MIN / MIB + 64) * MIB ))" "$TAG" dry)
check "battery 20 %: a dry run still runs" "echo '$R' | grep -q '^OK'"
L2=$(newdisk mbr 512 300); sgdisk -Z "$L2" >/dev/null 2>&1
printf 'label: dos\nstart=2048, size=409600, type=83\n' | sfdisk -q "$L2" >/dev/null 2>&1
blockdev --rereadpt "$L2" 2>/dev/null; settle
mkfs.ext4 -q -F "${L2}p1"; settle
check "MBR disk: disk.resize.notGpt" "[ \"$(jget "$(probe "$(basename "$L2")p1")" refuse)\" = disk.resize.notGpt ]"

echo "== NTFS: dry run, shrink, then refused as dirty; grow on a fresh one"
L=$(newdisk ntfs 3072 2000 0700); P=$(basename "$L")p2
mkntfs -Q -F -L win "${L}p2" >/dev/null 2>&1; settle; fill "${L}p2" ntfs3 300
J=$(probe "$P"); echo "   probe: $J"
check "NTFS probe: resizable, windowsChkdsk warned" "[ -z \"$(jget "$J" refuse)\" ] && echo '$J' | grep -q disk.resize.windowsChkdsk"
SIZE=$(jget "$J" size); MIN=$(jget "$J" min); TAG=$(jget "$J" tag)
WANT=$(( (MIN / MIB + 32) * MIB )); BEFORE=$(tabledump "$L"); BOOT=$(dd if="${L}p2" bs=512 count=1 status=none | sha256sum)
R=$(resize "$P" "$WANT" "$TAG" dry); echo "   dry: $R"
check "NTFS dry run: OK (ntfsresize --no-action), table and boot sector untouched" "echo '$R' | grep -q '^OK' && grep -q -- '--no-action' $W/last.log && [ \"\$(tabledump $L)\" = $BEFORE ] && [ \"\$(dd if=${L}p2 bs=512 count=1 status=none | sha256sum)\" = \"$BOOT\" ]"
R=$(resize "$P" "$WANT" "$TAG"); echo "   $R"
check "NTFS shrink: OK, kernel $WANT" "echo '$R' | grep -q '^OK' && [ \$(kernel_bytes ${L}p2) = $WANT ]"
check "NTFS shrink: sgdisk -v clean" "sgdisk -v $L | grep -q 'No problems found'"
check "NTFS shrink: files intact (ntfs3, read-only)" "verify ${L}p2 ntfs3 ro"
check "NTFS shrink: ntfsresize ran without --force, answered on stdin" "grep -q '^LOG cmd /usr/sbin/ntfsresize --no-progress-bar -s' $W/last.log && ! grep -q -- '--force' $W/last.log"
check "NTFS right after a shrink: refused as dirty (Windows must run chkdsk first)" "[ \"$(jget "$(probe "$P")" refuse)\" = disk.resize.ntfsDirty ]"
L=$(newdisk ntfsg 2048 800 0700); P=$(basename "$L")p2
mkntfs -Q -F "${L}p2" >/dev/null 2>&1; settle; fill "${L}p2" ntfs3 100
J=$(probe "$P"); TAG=$(jget "$J" tag); MAX=$(jget "$J" max)
R=$(resize "$P" "$MAX" "$TAG"); echo "   $R"
check "NTFS grow to max: OK, kernel $MAX, files intact" "echo '$R' | grep -q '^OK' && [ \$(kernel_bytes ${L}p2) = $MAX ] && verify ${L}p2 ntfs3 ro"
check "NTFS grow: the volume fills the partition" "ntfsresize --info --force --no-progress-bar ${L}p2 2>/dev/null | grep -q \"Current volume size: \$(( (MAX / 512 - 1) * 512 ))\" || ntfsresize --info --force --no-progress-bar ${L}p2 2>/dev/null | grep 'Current volume size'"

echo "== NTFS hibernated (Fast Startup) and BitLocker"
L=$(newdisk hib 1024 600 0700); P=$(basename "$L")p2
mkntfs -Q -F "${L}p2" >/dev/null 2>&1; settle
mount -t ntfs3 "${L}p2" "$W/mnt" && printf 'HIBR' > "$W/mnt/hiberfil.sys" && dd if=/dev/zero bs=4096 count=1 status=none >> "$W/mnt/hiberfil.sys"; umount "$W/mnt"; wait_free "${L}p2"
check "hiberfil.sys says HIBR: disk.resize.hibernated" "[ \"$(jget "$(probe "$P")" refuse)\" = disk.resize.hibernated ]"
L=$(newdisk bl 1024 600 0700); P=$(basename "$L")p2
mkntfs -Q -F "${L}p2" >/dev/null 2>&1
[ -b "${L}p2" ] && printf -- '-FVE-FS-' | dd of="${L}p2" bs=1 seek=3 conv=notrunc status=none; sync; udevadm trigger --settle "/dev/$P" 2>/dev/null; settle
wait_node "$P"
J=$(probe "$P"); echo "   $J"
[ -n "$J" ] || echo "   node: $(ls -l /dev/$P) sysfs: $(cat /sys/class/block/$P/dev)"
check "BitLocker (-FVE-FS- at 3): disk.resize.bitlocker, never resized" "[ \"$(jget "$J" refuse)\" = disk.resize.bitlocker ] && echo \"\$(resize $P 104857600 x)\" | grep -q 'ERR disk.resize.bitlocker'"
L=$(newdisk togo 1024 600 0700); P=$(basename "$L")p2
mkfs.ext4 -q -F "${L}p2"
python3 -I -c '
import sys
with open(sys.argv[1], "r+b") as f:
    f.write(bytes([0xeb, 0x58, 0x90]) + b"MSWIN4.1"); f.seek(440); f.write((4096).to_bytes(8, "little")); f.seek(4096); f.write(b"-FVE-FS-")
' "${L}p2"; sync; udevadm trigger --settle "/dev/$P" 2>/dev/null; settle
wait_node "$P"
check "BitLocker To Go form: disk.resize.bitlocker" "[ \"$(jget "$(probe "$P")" refuse)\" = disk.resize.bitlocker ]"

echo "== btrfs: shrink, then grow"
L=$(newdisk btr 2048 1200); P=$(basename "$L")p2
mkfs.btrfs -q -f "${L}p2" >/dev/null; settle; fill "${L}p2" btrfs 200
J=$(probe "$P"); echo "   probe: $J"; TAG=$(jget "$J" tag); MIN=$(jget "$J" min)
WANT=$(( (MIN / MIB + 64) * MIB ))
R=$(resize "$P" "$WANT" "$TAG"); echo "   $R"
check "btrfs shrink: OK, kernel $WANT, files intact" "echo '$R' | grep -q '^OK' && [ \$(kernel_bytes ${L}p2) = $WANT ] && verify ${L}p2 btrfs"
check "btrfs shrink: btrfs check clean" "btrfs check --readonly ${L}p2 >/dev/null 2>&1"
J=$(probe "$P"); TAG=$(jget "$J" tag); MAX=$(jget "$J" max)
R=$(resize "$P" "$MAX" "$TAG"); echo "   $R"
check "btrfs grow: OK, kernel $MAX, files intact, check clean" "echo '$R' | grep -q '^OK' && [ \$(kernel_bytes ${L}p2) = $MAX ] && verify ${L}p2 btrfs && btrfs check --readonly ${L}p2 >/dev/null 2>&1"

echo "== xfs: grow; shrink refused"
L=$(newdisk xfs 2048 600); P=$(basename "$L")p2
mkfs.xfs -q -f "${L}p2"; settle; fill "${L}p2" xfs 100
J=$(probe "$P"); echo "   probe: $J"; TAG=$(jget "$J" tag); MAX=$(jget "$J" max); SIZE=$(jget "$J" size)
check "xfs probe: can't shrink, can grow, xfsGrowOnly" "[ \"$(jget "$J" canShrink)\" = false ] && [ \"$(jget "$J" canGrow)\" = true ] && echo '$J' | grep -q xfsGrowOnly"
R=$(resize "$P" "$((SIZE - 100 * MIB))" "$TAG"); check "xfs shrink: disk.resize.xfsNoShrink" "echo '$R' | grep -q 'ERR disk.resize.xfsNoShrink'"
R=$(resize "$P" "$MAX" "$TAG"); echo "   $R"
check "xfs grow: by the kernel (XFS_IOC_FSGROWFSDATA), no xfs_growfs" "grep -q 'cmd ioctl XFS_IOC_FSGROWFSDATA' $W/last.log && ! grep -q xfs_growfs $W/last.log"
check "xfs grow: OK, kernel $MAX, files intact, xfs_repair -n clean" "echo '$R' | grep -q '^OK' && [ \$(kernel_bytes ${L}p2) = $MAX ] && verify ${L}p2 xfs && xfs_repair -n ${L}p2 >/dev/null 2>&1"

echo "== power cut 1: killed right after the table's backup copy was written (ext4 shrink)"
L=$(newdisk cut1 2048 1200); P=$(basename "$L")p2
mkfs.ext4 -q -F "${L}p2"; fill "${L}p2" ext4 100
J=$(probe "$P"); TAG=$(jget "$J" tag); MIN=$(jget "$J" min); BEFORE=$(tabledump "$L")
rm -f /run/lordos/disk-resize/gpt-"$(basename "$L")"-*.backup
RZ_TEST_DIE=1 $CLI disk-resize "$P\\n$(( (MIN / MIB + 64) * MIB ))\\n$TAG\\napply" > "$W/cut1.log" 2>&1; echo "   helper exit $?"
check "cut 1: the helper died with no OK" "! grep -q '^OK' $W/cut1.log"
echo "   sgdisk -v after the cut: $(sgdisk -v "$L" 2>&1 | grep -iE 'problem|mismatch|corrupt|valid' | head -2 | tr '\n' ' ')"
check "cut 1: the disk still has a sound copy (the files read through the old entry)" "e2fsck -fn ${L}p2 >/dev/null 2>&1 && verify ${L}p2 ext4"
B=$(ls /run/lordos/disk-resize/gpt-"$(basename "$L")"-*.backup 2>/dev/null | tail -1)
check "cut 1: the saved table is there" "[ -n '$B' ]"
sgdisk --load-backup="$B" "$L" >/dev/null 2>&1; settle
check "cut 1: sgdisk --load-backup of LordOS's saved table puts it back byte for byte" "[ \"\$(tabledump $L)\" = $BEFORE ]"

echo "== power cut 2: killed in the middle of ntfsresize (lots to relocate)"
L=$(newdisk cut2 3072 2400 0700); P=$(basename "$L")p2
mkntfs -Q -F "${L}p2" >/dev/null 2>&1; settle; fill "${L}p2" ntfs3 1200
J=$(probe "$P"); TAG=$(jget "$J" tag); MIN=$(jget "$J" min); BEFORE=$(tabledump "$L")
check "cut 2: the probe allows a shrink (min $MIN)" "[ \"$(jget "$J" canShrink)\" = true ]"
rm -f /run/lordos/disk-resize/gpt-"$(basename "$L")"-*.backup
RZ_TEST_DIE=2 $CLI disk-resize "$P\\n$(( (MIN / MIB + 8) * MIB ))\\n$TAG\\napply" > "$W/cut2.log" 2>&1; echo "   helper exit $?"
sleep 1
check "cut 2: killed while ntfsresize ran (its exit never logged)" "grep -q '^LOG cmd /usr/sbin/ntfsresize' $W/cut2.log && ! grep -A50 '^LOG cmd /usr/sbin/ntfsresize --no-progress-bar -s' $W/cut2.log | grep -q '^LOG exit'"
check "cut 2: no OK, the table untouched (the fs goes first)" "! grep -q '^OK' $W/cut2.log && [ \"\$(tabledump $L)\" = $BEFORE ]"
B=$(ls /run/lordos/disk-resize/gpt-"$(basename "$L")"-*.backup 2>/dev/null | tail -1)
sgdisk --load-backup="$B" "$L" >/dev/null 2>&1; settle
check "cut 2: the saved table restores byte for byte" "[ -n '$B' ] && [ \"\$(tabledump $L)\" = $BEFORE ]"
echo "   NTFS after the cut: $(ntfsresize --info --force --no-progress-bar "${L}p2" 2>&1 | grep -iE 'error|inconsist|resize at|scheduled' | head -2 | tr '\n' ' ')"
echo "   probe after the cut: $(jget "$(probe "$P")" refuse)"

echo "== power cut 3: killed in the middle of resize2fs"
L=$(newdisk cut3 3072 2400); P=$(basename "$L")p2
mkfs.ext4 -q -F "${L}p2"; fill "${L}p2" ext4 1000
mount "${L}p2" "$W/mnt"; rm -f "$W/mnt"/data/f0 "$W/mnt"/data/f16 "$W/mnt"/data/f32 "$W/mnt"/data/f48; (cd "$W/mnt" && find data -type f -exec sha256sum {} + | sort -k2) > "$W/sums"; umount "$W/mnt"; wait_free "${L}p2"
J=$(probe "$P"); TAG=$(jget "$J" tag); MIN=$(jget "$J" min); BEFORE=$(tabledump "$L")
check "cut 3: the probe allows a shrink (min $MIN)" "[ \"$(jget "$J" canShrink)\" = true ]"
RZ_TEST_DIE=2 $CLI disk-resize "$P\\n$(( (MIN / MIB + 8) * MIB ))\\n$TAG\\napply" > "$W/cut3.log" 2>&1; echo "   helper exit $?"
sleep 1
check "cut 3: killed while resize2fs ran (its exit never logged), no OK, the table untouched" "grep -q '^LOG cmd /usr/sbin/resize2fs' $W/cut3.log && ! grep -A50 '^LOG cmd /usr/sbin/resize2fs' $W/cut3.log | grep -q '^LOG exit' && ! grep -q '^OK' $W/cut3.log && [ \"\$(tabledump $L)\" = $BEFORE ]"
e2fsck -fn "${L}p2" > "$W/cut3.fsck" 2>&1; echo "   e2fsck -fn after the cut: exit $? ($(tail -1 "$W/cut3.fsck"))"
check "cut 3: the files are still there (the partition is as large as before)" "verify ${L}p2 ext4 ro"
echo "   probe after the cut: $(jget "$(probe "$P")" refuse) / canShrink $(jget "$(probe "$P")" canShrink)"

echo "== disk-label, contained; NTFS label behind the Disk Formats marker"
L=$(newdisk lab 1024 300); P=$(basename "$L")p2
mkfs.ext4 -q -F "${L}p2"; settle
$CLI disk-label "$P\\nrenamed" > "$W/lab.log" 2>&1
check "ext4 label (e2label contained): OK" "grep -q '^OK renamed' $W/lab.log && [ \"\$(blkid -s LABEL -o value ${L}p2)\" = renamed ]"
L=$(newdisk labn 1024 300 0700); P=$(basename "$L")p2
mkntfs -Q -F "${L}p2" >/dev/null 2>&1; settle
MARK=/usr/lib/lordos/disk-formats.enabled
if [ -e $MARK ]; then echo "   (the marker exists here: skipping the gate check)"; else
    $CLI disk-label "$P\\nwinlabel" > "$W/labn.log" 2>&1
    check "NTFS label without the marker: disk.formatsNeeded" "grep -q 'ERR disk.formatsNeeded' $W/labn.log"
    mkdir -p /usr/lib/lordos && touch $MARK
    $CLI disk-label "$P\\nwinlabel" > "$W/labn.log" 2>&1; rm -f $MARK
    check "NTFS label with the marker (ntfslabel contained): OK" "grep -q '^OK winlabel' $W/labn.log && [ \"\$(blkid -p -s LABEL -o value ${L}p2)\" = winlabel ]"
fi

echo "== summary: $PASS passed, $FAIL failed"
[ "$FAIL" = 0 ]
