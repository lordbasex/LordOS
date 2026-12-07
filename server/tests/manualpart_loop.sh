#!/bin/bash
# manualpart_loop.sh — the real steps of manual partitioning (src/install/manualpart.c) on a loop
# device: refusals that must not write, failures that must put the table back, and real plans proven by
# checksum (what the plan keeps is byte for byte what it was). Needs root and build/manualpart-cli; only
# loop devices on a sparse image in a new scratch folder are ever touched. Not part of `make test`:
# docs/ISO.md, "Manual partitioning".
#
#   sudo sh -c 'cd server && bash tests/manualpart_loop.sh'
set -u
cd "$(dirname "$0")/.." || exit 1
CLI=$PWD/build/manualpart-cli
[ -x "$CLI" ] || { echo "needs build/manualpart-cli"; exit 2; }
W=$(mktemp -d "$PWD/build/manualpart.XXXXXX") || exit 1
IMG=$W/disk.img LOOP='' MNT=$W/mnt
mkdir "$MNT"
pass=0 fail=0
ok()  { pass=$((pass + 1)); echo "  ok      $1"; }
bad() { fail=$((fail + 1)); echo "  FAILED  $1"; }
want() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1: wanted [$2], got [$3]"; fi; }
detach() { [ -n "$LOOP" ] && { umount "$MNT" 2>/dev/null; losetup -d "$LOOP"; LOOP=''; udevadm settle --timeout=5; }; }
trap 'detach; rm -rf "$W"' EXIT

MIB=2048 GIB=2097152
SIZE=$((24 * 1024))                             # MiB, sparse
P1S=2048;              P1E=$((P1S + 200 * MIB - 1))     # EFI, with another system's loader
P2S=$((P1E + 1));      P2E=$((P2S + GIB - 1))           # an old /home, with a known file
P3S=$((P2E + 1));      P3E=$((P3S + 2 * GIB - 1))       # something to delete
P4S=$((P3E + 1));      P4E=$((P4S + 9 * GIB - 1))       # an old system, to reinstall over
FREES=$((P4E + 1))

attach() { LOOP=$(losetup --find --show -P "$IMG"); udevadm settle --timeout=5; L=${LOOP#/dev/}; }
sectors() { dd if="$IMG" bs=512 skip="$1" count="$2" 2>/dev/null | sha256sum | cut -d' ' -f1; }
entry() { dd if="$IMG" bs=128 skip=$((2 * 4 + $1 - 1)) count=1 2>/dev/null | sha256sum | cut -d' ' -f1; }
fullgpt() { local t; t=$(($(stat -c %s "$IMG") / 512)); sectors 0 34; sectors $((t - 33)) 33; }
esp_state() { sectors $P1S $((P1E - P1S + 1)); }
home_state() { sectors $P2S $((P2E - P2S + 1)); }
tag() { "$CLI" probe "$L" --uefi | sed -n 's/^probe tag=\([^ ]*\) .*/\1/p'; }
last() { "$CLI" probe "$L" --uefi | sed -n 's/.* last=\([0-9]*\).*/\1/p'; }

build() {
    rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"
    sgdisk -o -n 1:$P1S:$P1E -t 1:ef00 -c 1:EFI -n 2:$P2S:$P2E -t 2:8302 -c 2:home \
              -n 3:$P3S:$P3E -t 3:8300 -c 3:old -n 4:$P4S:$P4E -t 4:8304 -c 4:oldroot "$IMG" >/dev/null
    attach
    mkfs.vfat -F 32 -n EFI "${LOOP}p1" >/dev/null
    mkfs.ext4 -q -F -L home "${LOOP}p2"
    mkfs.ext4 -q -F -L old "${LOOP}p3"
    mkfs.ext4 -q -F -L oldroot "${LOOP}p4"
    mount "${LOOP}p1" "$MNT"
    mkdir -p "$MNT/EFI/BOOT" "$MNT/EFI/other"
    head -c 300000 /dev/urandom >"$MNT/EFI/BOOT/BOOTX64.EFI"
    head -c 300000 /dev/urandom >"$MNT/EFI/other/loader.efi"
    umount "$MNT"
    mount "${LOOP}p2" "$MNT"
    mkdir -p "$MNT/alice"
    head -c 5000000 /dev/urandom >"$MNT/alice/known-file"
    umount "$MNT"
    sync; detach
}

echo "== build the image: EFI (1), an old /home (2), something to delete (3), an old system (4), free space"
build
sgdisk -p "$IMG" | tail -5
fullgpt >"$W/gpt-before"; esp_state >"$W/esp-before"; home_state >"$W/home-before"
attach
"$CLI" probe "$L" --uefi | sed 's/^/  /'
T=$(tag); LAST=$(last)
ROOTE=$(( (LAST + 1) / MIB * MIB - 1 ))
[ -n "$T" ] && ok "a tag for the table: $T" || bad "no tag"
"$CLI" probe "$L" --uefi | grep -q '^loader 1 other$' && ok "the other system's loader folder is seen (EFI/BOOT left out)" || bad "loaders"
"$CLI" probe "$L" --uefi | grep -q '^part 2 .* fs=ext4$' && ok "file system of each partition" || bad "fs types"

echo "== refusals, none of which may write"
r() { local name=$1 code=$2; shift 2; out=$("$CLI" apply "$L" "$@" | tail -1)
      case "$out" in "apply $code "*) ok "$name: $code" ;; *) bad "$name: $out" ;; esac; }
out=$("$CLI" probe "$L" --bios | head -1)
case "$out" in *why=-*) ok "BIOS boot offered on GPT (its rules: tests/bios_loop.sh)" ;; *) bad "BIOS: $out" ;; esac
r "a stale tag" install.manual.diskChanged --uefi --tag 00-00 --root 4 --esp 1
r "no tag" install.manual.diskChanged --uefi --root 4 --esp 1
r "no /" install.manual.noRoot --uefi --tag "$T" --esp 1
r "no EFI partition" install.manual.noEsp --uefi --tag "$T" --root 4
r "/ on the EFI partition" install.manual.espForData --uefi --tag "$T" --root 1 --esp 1
r "EFI role on a data partition" install.manual.notEsp --uefi --tag "$T" --root 4 --esp 3
r "a partition twice" install.manual.usedTwice --uefi --tag "$T" --root 4 --home 4 --esp 1
r "a deleted partition in use" install.manual.deletedInUse --uefi --tag "$T" --root 4 --esp 1 --delete 4
r "/ too small" install.manual.rootTooSmall --uefi --tag "$T" --root 2 --esp 1
r "new / over a kept partition" install.manual.overlap --uefi --tag "$T" --esp 1 --create "root:$P4S:$ROOTE"
r "new / misaligned" install.manual.notAligned --uefi --tag "$T" --esp 1 --create "root:$((FREES + 1)):$ROOTE"
r "new / past the end" install.manual.outside --uefi --tag "$T" --esp 1 --create "root:$FREES:$((ROOTE + MIB))"
r "a swap partition and a swap file" install.manual.twoSwaps --uefi --tag "$T" --root 4 --esp 1 --swap 3 --swap-file 2048
mount -o ro "${LOOP}p3" "$MNT"; r "something mounted" install.manual.busy --uefi --tag "$T" --root 4 --esp 1; umount "$MNT"
sync; detach; fullgpt >"$W/gpt-now"
cmp -s "$W/gpt-before" "$W/gpt-now" && ok "the table is byte-identical after the refusals" || bad "a refusal wrote"
attach

for f in 1 2; do
    echo "== failure $f (after sgdisk wrote / before the first format), a plan in free space only: the table comes back"
    "$CLI" apply "$L" --uefi --tag "$T" --esp 1 --create "root:$FREES:$((FREES + 9 * GIB - 1)),swap:$((FREES + 9 * GIB)):$ROOTE" --fail $f | sed 's/^/  /'
    sync; detach; fullgpt >"$W/gpt-now"
    cmp -s "$W/gpt-before" "$W/gpt-now" && ok "failure $f: every table byte as it was" || bad "failure $f: table differs"
    attach
done
echo "== a later step fails (copy, grub) after a free-space-only plan: undo"
"$CLI" apply "$L" --uefi --tag "$T" --esp 1 --create "root:$FREES:$ROOTE" --undo | sed 's/^/  /'
sync; detach; fullgpt >"$W/gpt-now"
cmp -s "$W/gpt-before" "$W/gpt-now" && ok "undo: every table byte as it was" || bad "undo: table differs"
[ "$(esp_state)" = "$(cat "$W/esp-before")" ] && [ "$(home_state)" = "$(cat "$W/home-before")" ] && ok "undo: EFI and /home bytes as they were" || bad "undo: data changed"
attach

echo "== a plan that deletes and fails before the first format: the table is not put back (by design)"
out=$("$CLI" apply "$L" --uefi --tag "$T" --esp 1 --home 2 --delete 3 --create "swap:$P3S:$((P3S + GIB - 1)),root:$FREES:$ROOTE" --fail 2 | tail -1)
case "$out" in "apply install.formatRootFailed "*"undo=none") ok "reported, with nothing left to undo" ;; *) bad "$out" ;; esac
sync; detach; fullgpt >"$W/gpt-now"
cmp -s "$W/gpt-before" "$W/gpt-now" && bad "the table should be the new one" || ok "the new table stays"
build; attach; T=$(tag)
sync; esp_state >"$W/esp-before"; home_state >"$W/home-before"

echo "== the real thing: delete 3, swap in its place, / in free space, keep /home (2) and the EFI partition (1)"
out=$("$CLI" apply "$L" --uefi --tag "$T" --esp 1 --home 2 --delete 3 --create "root:$FREES:$ROOTE,swap:$P3S:$((P3S + GIB - 1))" | tail -1)
echo "  $out"
case "$out" in "apply ok root=${LOOP}p3 home=${LOOP}p2 swap=${LOOP}p5 esp=${LOOP}p1 homefs=ext4 espnum=1 espformatted=0 "*) ok "applied" ;; *) bad "apply: $out" ;; esac
sync; detach
sgdisk -p "$IMG" | tail -5 | sed 's/^/  /'
sgdisk -v "$IMG" | grep -q "No problems found" && ok "sgdisk -v: no problems" || bad "sgdisk -v"
want "EFI partition bytes unchanged" "$(cat "$W/esp-before")" "$(esp_state)"
want "/home bytes unchanged" "$(cat "$W/home-before")" "$(home_state)"
# new partitions take the lowest free numbers (manual.c, contract §3), the deleted 3 included, in the plan's order:
# / (first in --create) is 3, swap is 5
want "the new / is number 3 (the deleted one's number)" "$FREES $ROOTE" "$(sgdisk -i 3 "$IMG" | sed -n 's/First sector: \([0-9]*\).*/\1/p;s/Last sector: \([0-9]*\).*/\1/p' | paste -sd' ')"
want "its type" 4F68BCE3-E8CD-4DB1-96E7-FBCAF984B709 "$(sgdisk -i 3 "$IMG" | sed -n 's/Partition GUID code: \([-0-9A-F]*\).*/\1/p')"
want "swap is number 5, in 3's old place, of type Linux swap" "$P3S 0657FD6D-A4AB-43C4-84E5-0933C84B4F4F" "$(sgdisk -i 5 "$IMG" | sed -n 's/First sector: \([0-9]*\).*/\1/p;s/Partition GUID code: \([-0-9A-F]*\).*/\1/p' | sort -r | paste -sd' ')"
want "partition 4 untouched" "$P4S" "$(sgdisk -i 4 "$IMG" | sed -n 's/First sector: \([0-9]*\).*/\1/p')"
attach
want "/ is ext4" "ext4 LordOS" "$(blkid -p -s TYPE -o value "${LOOP}p3") $(blkid -p -s LABEL -o value "${LOOP}p3")"
want "swap is swap" swap "$(blkid -p -s TYPE -o value "${LOOP}p5")"
want "partition 4 still has its old system" oldroot "$(blkid -p -s LABEL -o value "${LOOP}p4")"
mount -o ro "${LOOP}p1" "$MNT"; [ -f "$MNT/EFI/other/loader.efi" ] && ok "the other loader is still there" || bad "loader gone"; umount "$MNT"
detach

echo "== reinstall over partition 4: no table change, /home and EFI kept"
build; attach; T=$(tag)
fullgpt >"$W/gpt-before"; esp_state >"$W/esp-before"; home_state >"$W/home-before"
out=$("$CLI" apply "$L" --uefi --tag "$T" --root 4 --esp 1 --home 2 | tail -1); echo "  $out"
case "$out" in "apply ok root=${LOOP}p4 "*) ok "applied" ;; *) bad "$out" ;; esac
want "/ was formatted" LordOS "$(blkid -p -s LABEL -o value "${LOOP}p4")"
sync; detach
want "the table is byte-identical" "$(cat "$W/gpt-before")" "$(fullgpt)"
want "EFI partition bytes unchanged" "$(cat "$W/esp-before")" "$(esp_state)"
want "/home bytes unchanged" "$(cat "$W/home-before")" "$(home_state)"
attach

echo "== formatting the EFI partition is only done when asked"
out=$("$CLI" apply "$L" --uefi --tag "$T" --root 4 --esp 1 --esp-format --home 2 --home-format | tail -1); echo "  $out"
case "$out" in *"espformatted=1"*) ok "formatted on request" ;; *) bad "$out" ;; esac
mount -o ro "${LOOP}p1" "$MNT"; [ -d "$MNT/EFI" ] && bad "EFI folder survived a format" || ok "the old loaders are gone, as asked"; umount "$MNT"
want "/home formatted on request" home "$(blkid -p -s LABEL -o value "${LOOP}p2")"
mount -o ro "${LOOP}p2" "$MNT"; [ -e "$MNT/alice" ] && bad "old /home files survived" || ok "old /home files gone"; umount "$MNT"
detach

echo "== a new EFI partition and / in free space"
build; attach; T=$(tag)
ES=$FREES; EE=$((FREES + 512 * MIB - 1))
out=$("$CLI" apply "$L" --uefi --tag "$T" --create "esp:$ES:$EE,root:$((EE + 1)):$ROOTE" | tail -1); echo "  $out"
case "$out" in "apply ok root=${LOOP}p6 "*"esp=${LOOP}p5 "*"espformatted=1"*) ok "applied" ;; *) bad "$out" ;; esac
want "the new EFI partition's type" C12A7328-F81F-11D2-BA4B-00A0C93EC93B "$(sgdisk -i 5 "$LOOP" | sed -n 's/Partition GUID code: \([-0-9A-F]*\).*/\1/p')"
want "and FAT" vfat "$(blkid -p -s TYPE -o value "${LOOP}p5")"
out=$("$CLI" probe "$L" --uefi | head -1)
case "$out" in *why=-*) ok "two EFI partitions: still offered" ;; *) bad "$out" ;; esac
detach

echo "== 4K logical sectors"
rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"
LOOP=$(losetup --find --show -P -b 4096 "$IMG"); L=${LOOP#/dev/}
sgdisk -o -n 1:256:+200M -t 1:ef00 -c 1:EFI "$LOOP" >/dev/null
udevadm settle --timeout=5; partx -u "$LOOP" 2>/dev/null; sleep 1
mkfs.vfat -F 32 -S 4096 "${LOOP}p1" >/dev/null
T=$(tag); LAST=$(last)
S4=$(( (256 + 51200 + 255) / 256 * 256 )); E4=$(( (LAST + 1) / 256 * 256 - 1 ))
out=$("$CLI" apply "$L" --uefi --tag "$T" --esp 1 --create "root:$S4:$E4" | tail -1); echo "  $out"
case "$out" in "apply ok "*) ok "4K: applied" ;; *) bad "4K: $out" ;; esac
want "4K: the kernel's start, in 512-byte units" $((S4 * 8)) "$(cat /sys/block/$L/${L}p2/start)"
want "4K: ext4" ext4 "$(blkid -p -s TYPE -o value "${LOOP}p2")"
detach
echo "== a blank disk (0.8.10.1): no table, nothing on it; a new GPT with the whole disk free"
isblank() { [ "$(blkid -p -o export "$LOOP" 2>/dev/null)" = "" ] && ! ls /sys/block/$L/ | grep -q "^${L}p"; }
rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"; attach
out=$("$CLI" probe "$L" --uefi | head -1); echo "  $out"
case "$out" in "probe tag=blank-512-"*"why=- lsec=512 first=34 last="*) ok "blank: offered, a blank tag, the new table's usable area" ;; *) bad "blank: $out" ;; esac
T=$(tag); LAST=$(last); BE=$(( (LAST + 1) / MIB * MIB - 1 ))
want "blank: last = total - 34" $(( SIZE * MIB - 34 )) "$LAST"
r "blank: a GPT tag" install.manual.diskChanged --uefi --tag 00112233445566778899aabbccddeeff-00000000 --create "esp:2048:$((2048 + 512 * MIB - 1)),root:$((2048 + 512 * MIB)):$BE"
r "blank: nothing to reuse" install.manual.noSuchPartition --uefi --tag "$T" --esp 1 --create "root:$((2048 + 512 * MIB)):$BE"
r "blank: nothing to delete" install.manual.noSuchPartition --uefi --tag "$T" --delete 1 --create "esp:2048:$((2048 + 512 * MIB - 1)),root:$((2048 + 512 * MIB)):$BE"
r "blank: an ESP is still needed on UEFI" install.manual.noEsp --uefi --tag "$T" --create "root:2048:$BE"
sync; isblank && [ "$(sectors 0 34)" = "$(dd if=/dev/zero bs=512 count=34 2>/dev/null | sha256sum | cut -d' ' -f1)" ] && ok "blank: the refusals wrote nothing" || bad "blank: a refusal wrote"
for f in 1 2; do
    "$CLI" apply "$L" --uefi --tag "$T" --create "esp:2048:$((2048 + 512 * MIB - 1)),root:$((2048 + 512 * MIB)):$BE" --fail $f | tail -1 | sed 's/^/  /'
    sync; udevadm settle --timeout=5
    isblank && [ "$("$CLI" probe "$L" --uefi | head -1 | cut -d' ' -f2)" = "tag=$T" ] && ok "blank: failure $f leaves it blank, the same tag" || bad "blank: failure $f: $(blkid -p -o export "$LOOP")"
done
"$CLI" apply "$L" --uefi --tag "$T" --create "esp:2048:$((2048 + 512 * MIB - 1)),root:$((2048 + 512 * MIB)):$BE" --undo | tail -1 | sed 's/^/  /'
sync; udevadm settle --timeout=5; isblank && ok "blank: a later failure (undo) leaves it blank" || bad "blank: undo"
out=$("$CLI" apply "$L" --uefi --tag "$T" --create "esp:2048:$((2048 + 512 * MIB - 1)),root:$((2048 + 512 * MIB)):$((2048 + 512 * MIB + 10 * GIB - 1)),home:$((2048 + 512 * MIB + 10 * GIB)):$BE" | tail -1); echo "  $out"
case "$out" in "apply ok root=${LOOP}p2 "*"esp=${LOOP}p1 "*) ok "blank UEFI: applied (EFI 1, / 2, /home 3)" ;; *) bad "blank UEFI: $out" ;; esac
want "blank UEFI: a GPT" gpt "$(blkid -p -s PTTYPE -o value "$LOOP")"
want "blank UEFI: /home ext4" ext4 "$(blkid -p -s TYPE -o value "${LOOP}p3")"
want "blank UEFI: the first usable sector" 34 "$(sgdisk -p "$LOOP" | sed -n 's/^First usable sector is \([0-9]*\),.*/\1/p')"
out=$("$CLI" apply "$L" --uefi --tag "$T" --create "esp:2048:$((2048 + 512 * MIB - 1)),root:$((2048 + 512 * MIB)):$BE" | tail -1)
case "$out" in "apply install.manual.diskChanged "*) ok "blank: its tag no longer fits once the table is there" ;; *) bad "blank tag reused: $out" ;; esac
detach
rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"; attach
out=$("$CLI" probe "$L" --bios | head -1); T=$(tag)
out=$("$CLI" apply "$L" --bios --tag "$T" --create "bios:2048:4095,root:4096:$BE" | tail -1); echo "  $out"
case "$out" in "apply ok root=${LOOP}p2 "*) ok "blank BIOS: applied (bios_grub 1, / 2)" ;; *) bad "blank BIOS: $out" ;; esac
want "blank BIOS: bios_grub type" 21686148-6449-6E6F-744E-656564454649 "$(sgdisk -i 1 "$LOOP" | sed -n 's/Partition GUID code: \([-0-9A-F]*\).*/\1/p')"
detach
rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"; attach
mkfs.ext4 -q -F "$LOOP"
out=$("$CLI" probe "$L" --uefi | head -1)
case "$out" in *"why=install.manual.notBlank "*) ok "a whole-disk file system is not blank: refused" ;; *) bad "whole-disk ext4: $out" ;; esac
detach
rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"; attach
sgdisk -o "$LOOP" >/dev/null; dd if=/dev/zero of="$LOOP" bs=512 count=1 conv=notrunc 2>/dev/null; sync
out=$("$CLI" probe "$L" --uefi | head -1)
case "$out" in *"why=-"*) bad "a GPT without its first sector was taken as blank: $out" ;; *) ok "a GPT whose first sector was wiped is not blank: ${out#* why=}" ;; esac
detach
rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"
LOOP=$(losetup --find --show -P -b 4096 "$IMG"); L=${LOOP#/dev/}
T=$(tag); LAST=$(last); E4=$(( (LAST + 1) / 256 * 256 - 1 ))
want "blank 4K: last = total - 6" $(( SIZE * 256 - 6 )) "$LAST"
out=$("$CLI" apply "$L" --uefi --tag "$T" --create "esp:256:$((256 + 512 * 256 - 1)),root:$((256 + 512 * 256)):$E4" | tail -1); echo "  $out"
case "$out" in "apply ok "*) ok "blank 4K: applied" ;; *) bad "blank 4K: $out" ;; esac
detach
echo "== #361: tables made by util-linux (sfdisk = cfdisk's libfdisk), fdisk, parted and gdisk; an enlarged disk"
FREECLI=$PWD/build/freepart-cli
# the issue's disk, scaled: EFI 512M (FAT32), swap 2G, a 8G btrfs, the rest btrfs (cfdisk: first usable sector 2048)
ul_disk() {                                     # $1: the EFI partition's type in sfdisk's terms (U: EFI System, L: Linux filesystem)
    rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"
    printf 'label: gpt\nsize=512M, type=%s\nsize=2G, type=S\nsize=8G, type=L\ntype=L\n' "$1" | sfdisk -q "$IMG" || bad "sfdisk"
    attach
    mkfs.fat -F32 "${LOOP}p1" >/dev/null; mkswap "${LOOP}p2" >/dev/null
    if command -v mkfs.btrfs >/dev/null; then mkfs.btrfs -q -f "${LOOP}p3" >/dev/null; mkfs.btrfs -q -f "${LOOP}p4" >/dev/null
    else mkfs.ext4 -q -F "${LOOP}p3"; mkfs.ext4 -q -F "${LOOP}p4"; fi
    mount "${LOOP}p4" "$MNT"; mkdir -p "$MNT/alice"; head -c 3000000 /dev/urandom >"$MNT/alice/known-file"; umount "$MNT"
    sync
}
ul_disk U
sgdisk -v "$LOOP" | grep -q "util-linux fdisk program" && ok "util-linux: sgdisk -v prints its gap note" || bad "util-linux: no gap note"
out=$("$CLI" probe "$L" --uefi | head -1); echo "  $out"
case "$out" in *"why=- lsec=512 first=2048 "*) ok "util-linux: manual partitioning offered" ;; *) bad "util-linux manual: $out" ;; esac
"$CLI" probe "$L" --uefi | grep -q '^part 1 2048 1050623 esp=1 bios=0 fs=vfat$' && ok "util-linux: the EFI partition seen" || bad "util-linux: EFI partition"
out=$("$FREECLI" probe "$L" --uefi); echo "  $out"
case "$out" in *"why=install.free.noRoom "*) ok "util-linux: beside refused only for room (the disk is full)" ;; *) bad "util-linux free: $out" ;; esac
# the issue's plan: EFI kept as /boot/efi, 3 formatted as /, 4 kept as /home, swap reused
T=$(tag); sync; esp_ul=$(sectors 2048 1048576); home_ul=$(dd if="${LOOP}p4" bs=1M count=64 2>/dev/null | sha256sum)
out=$("$CLI" apply "$L" --uefi --tag "$T" --esp 1 --swap 2 --root 3 --home 4 | tail -1); echo "  $out"
case "$out" in "apply ok root=${LOOP}p3 home=${LOOP}p4 swap=${LOOP}p2 esp=${LOOP}p1 "*) ok "util-linux: the issue's plan applied" ;; *) bad "util-linux apply: $out" ;; esac
sync
want "util-linux: EFI partition bytes unchanged" "$esp_ul" "$(sectors 2048 1048576)"
want "util-linux: kept /home unchanged" "$home_ul" "$(dd if="${LOOP}p4" bs=1M count=64 2>/dev/null | sha256sum)"
want "util-linux: / is ext4" ext4 "$(blkid -p -s TYPE -o value "${LOOP}p3")"
detach
sgdisk -v "$IMG" | grep -q "No problems found" && ok "util-linux: sgdisk -v still clean" || bad "util-linux: sgdisk -v after"

# writes on that table: delete 3 and put / back in its place (failure 1 and undo put the table back byte for byte)
ul_disk U
ulends() { local t; t=$(($(stat -c %s "$IMG") / 512)); sectors 0 2048; sectors $((t - 2048)) 2048; }
P3E_UL=$((5244928 + 8 * GIB - 1))
T=$(tag); sync; ulends >"$W/ul-before"
"$CLI" apply "$L" --uefi --tag "$T" --esp 1 --swap 2 --home 4 --delete 3 --create "root:5244928:$P3E_UL" --fail 1 >/dev/null 2>&1
sync; detach; ulends >"$W/ul-now"; attach
cmp -s "$W/ul-before" "$W/ul-now" && ok "util-linux: delete + create, failure 1: every table byte as it was" || bad "util-linux: failure 1: table differs"
T=$(tag)
out=$("$CLI" apply "$L" --uefi --tag "$T" --esp 1 --swap 2 --home 4 --delete 3 --create "root:5244928:$P3E_UL" | tail -1); echo "  $out"
case "$out" in "apply ok root=${LOOP}p3 "*) ok "util-linux: delete 3, / created in its place, proven" ;; *) bad "util-linux delete+create: $out" ;; esac
sync; detach
sgdisk -v "$IMG" | grep -q "^No problems found" && ok "util-linux: sgdisk -v clean after the write" || bad "util-linux: sgdisk -v after the write"
want "util-linux: first usable sector kept" 2048 "$(sgdisk -p "$IMG" | sed -n 's/First usable sector is \([0-9]*\),.*/\1/p')"
attach
detach

ul_disk L                                       # cfdisk's default type left on the FAT32 partition
out=$("$CLI" probe "$L" --uefi | head -1)
case "$out" in *"why=- "*) ok "util-linux, EFI left as Linux filesystem: table accepted (the editor names the partition)" ;; *) bad "util-linux L: $out" ;; esac
out=$("$FREECLI" probe "$L" --uefi)
case "$out" in *"why=install.free.fatNotEsp "*) ok "util-linux, EFI left as Linux filesystem: beside says the type is wrong" ;; *) bad "util-linux L free: $out" ;; esac
T=$(tag); out=$("$CLI" apply "$L" --uefi --tag "$T" --esp 1 --root 3 | tail -1)
case "$out" in "apply install.manual.notEsp "*) ok "util-linux L: it can't be the EFI partition" ;; *) bad "util-linux L apply: $out" ;; esac
detach

for tool in fdisk parted gdisk; do
    rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"
    case $tool in
        fdisk)  printf 'g\nn\n\n\n+512M\nt\n1\nn\n\n\n+8G\nw\n' | fdisk "$IMG" >/dev/null 2>&1 ;;
        parted) parted -s "$IMG" mklabel gpt mkpart esp fat32 1MiB 513MiB set 1 esp on mkpart r ext4 513MiB 8705MiB ;;
        gdisk)  printf 'o\ny\nn\n\n\n+512M\nef00\nn\n\n\n+8G\n8300\nw\ny\n' | gdisk "$IMG" >/dev/null 2>&1 ;;
    esac
    attach
    out=$("$CLI" probe "$L" --uefi | head -1)
    case "$out" in *"why=- "*) ok "$tool: manual partitioning offered ($(echo "$out" | grep -o 'first=[0-9]*'))" ;; *) bad "$tool: $out" ;; esac
    "$CLI" probe "$L" --uefi | grep -q '^part 1 2048 1050623 esp=1 ' && ok "$tool: EFI partition typed" || bad "$tool: EFI type"
    detach
done

# a virtual disk enlarged after partitioning: the backup copy is no longer at the end
rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"
printf 'label: gpt\nsize=512M, type=U\nsize=4G, type=L\n' | sfdisk -q "$IMG"
truncate -s $((SIZE + 1024))M "$IMG"; attach
out=$("$CLI" probe "$L" --uefi | head -1)
case "$out" in *"why=install.gpt.notAtEnd "*) ok "enlarged disk: said so" ;; *) bad "enlarged: $out" ;; esac
detach; sgdisk -e "$IMG" >/dev/null; attach
out=$("$CLI" probe "$L" --uefi | head -1)
case "$out" in *"why=- "*) ok "enlarged disk after sgdisk -e: offered" ;; *) bad "after -e: $out" ;; esac
detach
# the backup header damaged; the two copies' entries differ
rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"
printf 'label: gpt\nsize=512M, type=U\nsize=4G, type=L\n' | sfdisk -q "$IMG"
TS=$(( SIZE * 2048 ))
printf 'X' | dd of="$IMG" bs=1 seek=$(( (TS - 1) * 512 + 24 )) conv=notrunc 2>/dev/null; attach
out=$("$CLI" probe "$L" --uefi | head -1)
case "$out" in *"why=install.gpt.backupBad "*) ok "damaged backup header: said so" ;; *) bad "backup: $out" ;; esac
detach
printf 'label: gpt\nsize=512M, type=U\nsize=4G, type=L\n' | sfdisk -q "$IMG"
printf 'X' | dd of="$IMG" bs=1 seek=$(( 512 + 16 )) conv=notrunc 2>/dev/null; attach
out=$("$CLI" probe "$L" --uefi | head -1)
case "$out" in *"why=install.gpt.primaryBad "*) ok "damaged main header: said so" ;; *) bad "main: $out" ;; esac
detach

echo "== $pass passed, $fail failed"
[ "$fail" = 0 ]
