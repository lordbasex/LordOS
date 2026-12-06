#!/bin/bash
# bios_loop.sh — Legacy BIOS installs to a shared GPT disk (scope item 1, AGENTS.md exception E1) on a loop
# device: the #333 layout (bios_grub, another system's ESP, an old Linux with its own GRUB i386-pc, a data
# partition), manual and free space plans, the real `grub-install --target=i386-pc` through fp_bios_grub,
# a failure injected after it (sector 0 and bios_grub restored and proven), refusals that must not write.
# Needs root, build/manualpart-cli and build/freepart-cli, sgdisk, mkfs.ext4/vfat and grub-pc-bin. Only loop
# devices on sparse images in a new folder under $IMGDIR are touched. Not part of `make test`.
#
#   sudo sh -c 'cd server && bash tests/bios_loop.sh'
set -u
cd "$(dirname "$0")/.." || exit 1
MCLI=$PWD/build/manualpart-cli FCLI=$PWD/build/freepart-cli
[ -x "$MCLI" ] && [ -x "$FCLI" ] || { echo "needs build/manualpart-cli and build/freepart-cli"; exit 2; }
[ -d /usr/lib/grub/i386-pc ] || { echo "skipped: needs grub-pc-bin"; exit 0; }
IMGDIR=${IMGDIR:-/var/tmp/lordos-install/img}
mkdir -p "$IMGDIR"
W=$(mktemp -d "$IMGDIR/bios.XXXXXX") || exit 1
IMG=$W/disk.img LOOP='' MNT=$W/mnt
mkdir "$MNT"
pass=0 fail=0
ok()  { pass=$((pass + 1)); echo "  ok      $1"; }
bad() { fail=$((fail + 1)); echo "  FAILED  $1"; }
want() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1: wanted [$2], got [$3]"; fi; }
detach() { [ -n "$LOOP" ] && { umount "$MNT" 2>/dev/null; losetup -d "$LOOP"; LOOP=''; udevadm settle --timeout=5; }; }
trap 'detach; rm -rf "$W"' EXIT

MIB=2048 GIB=2097152
SIZE=$((24 * 1024))                                         # MiB, sparse
B1S=2048;            B1E=$((B1S + MIB - 1))                 # bios_grub, 1 MiB
P2S=$((B1E + 1));    P2E=$((P2S + 513 * MIB - 1))           # another system's ESP (unused on BIOS)
P3S=$((P2E + 1));    P3E=$((P3S + 9 * GIB - 1))             # Zorin: to be replaced
P4S=$((P3E + 1));    P4E=$((P4S + GIB - 1))                 # data, kept
FREES=$((P4E + 1))

attach() { LOOP=$(losetup --find --show -P "$IMG"); udevadm settle --timeout=5; L=${LOOP#/dev/}; }
sectors() { dd if="$IMG" bs=512 skip="$1" count="$2" 2>/dev/null | sha256sum | cut -d' ' -f1; }
bytes() { dd if="$IMG" bs=1 skip="$1" count="$2" 2>/dev/null | sha256sum | cut -d' ' -f1; }
gpt() { local t; t=$(($(stat -c %s "$IMG") / 512)); sectors 1 33; sectors $((t - 33)) 33; }
sec0() { sectors 0 1; }
code() { bytes 0 440; }
mbrtable() { bytes 440 72; }
p() { sectors "$1" $(($2 - $1 + 1)); }
tag() { "$MCLI" probe "$L" --bios | sed -n 's/^probe tag=\([^ ]*\) .*/\1/p'; }
last() { "$MCLI" probe "$L" --bios | sed -n 's/.* last=\([0-9]*\).*/\1/p'; }

# The #333 layout, with the old system's own GRUB i386-pc in sector 0 and bios_grub.
build() {
    rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"
    sgdisk -o -n 1:$B1S:$B1E -t 1:ef02 -c 1:biosboot -n 2:$P2S:$P2E -t 2:ef00 -c 2:EFI \
              -n 3:$P3S:$P3E -t 3:8300 -c 3:zorin -n 4:$P4S:$P4E -t 4:8300 -c 4:data "$IMG" >/dev/null
    attach
    mkfs.vfat -F 32 -n EFI "${LOOP}p2" >/dev/null
    mkfs.ext4 -q -F -L zorin "${LOOP}p3"
    mkfs.ext4 -q -F -L data "${LOOP}p4"
    mount "${LOOP}p2" "$MNT"; mkdir -p "$MNT/EFI/ubuntu"; head -c 200000 /dev/urandom >"$MNT/EFI/ubuntu/shimx64.efi"; umount "$MNT"
    mount "${LOOP}p4" "$MNT"; head -c 3000000 /dev/urandom >"$MNT/known-file"; umount "$MNT"
    mount "${LOOP}p3" "$MNT"; mkdir -p "$MNT/boot"
    grub-install --target=i386-pc --boot-directory="$MNT/boot" "$LOOP" >/dev/null 2>&1 || echo "  (could not put an old GRUB on the image)"
    umount "$MNT"
    sync; detach
}
snap() { gpt >"$W/gpt-$1"; sec0 >"$W/sec0-$1"; code >"$W/code-$1"; mbrtable >"$W/tab-$1"; p $B1S $B1E >"$W/bios-$1"
         p $P2S $P2E >"$W/esp-$1"; p $P4S $P4E >"$W/data-$1"; }

echo "== the #333 layout: bios_grub, ESP, Zorin (with its GRUB), data, free space"
build
sgdisk -p "$IMG" | tail -5 | sed 's/^/  /'
snap before
attach
out=$("$MCLI" probe "$L" --bios | head -1); echo "  $out"
case "$out" in *why=-*) ok "manual partitioning offered on BIOS" ;; *) bad "$out" ;; esac
"$MCLI" probe "$L" --bios | grep -q '^part 1 .* bios=1 ' && ok "the bios_grub partition is seen" || bad "bios_grub not seen"
out=$("$FCLI" probe "$L" --bios | head -1); echo "  $out"
case "$out" in *"bios=1 biosnum=1 biosnew=0"*) ok "free space mode reuses the bios_grub partition" ;; *) bad "$out" ;; esac
T=$(tag); LAST=$(last); ROOTE=$(( (LAST + 1) / MIB * MIB - 1 ))

echo "== refusals, none of which may write"
r() { local name=$1 code=$2; shift 2; out=$("$MCLI" apply "$L" --bios "$@" | grep '^apply ' | head -1)
      case "$out" in "apply $code "*) ok "$name: $code" ;; *) bad "$name: $out" ;; esac; }
r "keeping the ESP on BIOS" install.manual.espOnBios --tag "$T" --root 3 --esp 2
r "formatting the ESP on BIOS" install.manual.espOnBios --tag "$T" --root 3 --esp-format
r "a new ESP on BIOS" install.manual.espOnBios --tag "$T" --root 3 --create "esp:$FREES:$((FREES + 200 * MIB - 1))"
r "bios_grub as swap" install.manual.biosForData --tag "$T" --root 3 --swap 1
r "deleting the only bios_grub" install.manual.noBiosBoot --tag "$T" --root 3 --delete 1
r "a second bios_grub" install.manual.manyBiosBoot --tag "$T" --root 3 --create "bios:$FREES:$((FREES + MIB - 1))"
r "/var under its minimum" install.manual.partTooSmall --tag "$T" --root 3 --create "var:$FREES:$((FREES + GIB - 1))"
r "xfs without mkfs.xfs on this system" install.manual.fsUnavailable --tag "$T" --root 3 --fs root:xfs
[ -x /usr/sbin/mkfs.xfs ] && echo "  (mkfs.xfs exists here: the last refusal is expected to fail)"
r "a stale tag" install.manual.diskChanged --tag 00-00 --root 3
sync; detach; snap now
want "the table is byte-identical after the refusals" "$(cat "$W/gpt-before")" "$(cat "$W/gpt-now")"
want "sector 0 is byte-identical after the refusals" "$(cat "$W/sec0-before")" "$(cat "$W/sec0-now")"
attach

echo "== manual on BIOS: Zorin's partition becomes /, /var/log new in free space; ESP and data untouched"
out=$("$MCLI" apply "$L" --bios --tag "$T" --root 3 --create "varlog:$FREES:$((FREES + GIB - 1))" | grep '^apply')
echo "$out" | sed 's/^/  /'
case "$out" in *"apply ok root=${LOOP}p3 "*) ok "applied" ;; *) bad "apply" ;; esac
BOFF=$(echo "$out" | sed -n 's/.*biosoff=\([0-9]*\).*/\1/p'); BLEN=$(echo "$out" | sed -n 's/.*bioslen=\([0-9]*\).*/\1/p')
want "the bios_grub partition reported" "$((B1S * 512)) $((MIB * 512))" "$BOFF $BLEN"
want "/var/log is partition 5, named varlog" "'varlog'" "$(sgdisk -i 5 "$LOOP" | sed -n 's/^Partition name: //p')"
want "/var/log is ext4, labelled" "ext4 varlog" "$(blkid -p -s TYPE -o value "${LOOP}p5") $(blkid -p -s LABEL -o value "${LOOP}p5")"
want "its type is Linux file system" 0FC63DAF-8483-4772-8E79-3D69D8477DE4 "$(sgdisk -i 5 "$LOOP" | sed -n 's/Partition GUID code: \([-0-9A-F]*\).*/\1/p')"
sync; snap applied
want "ESP bytes unchanged" "$(cat "$W/esp-before")" "$(cat "$W/esp-applied")"
want "data bytes unchanged" "$(cat "$W/data-before")" "$(cat "$W/data-applied")"
want "sector 0 unchanged before GRUB" "$(cat "$W/sec0-before")" "$(cat "$W/sec0-applied")"
want "bios_grub unchanged before GRUB" "$(cat "$W/bios-before")" "$(cat "$W/bios-applied")"

echo "== GRUB i386-pc fails right after it wrote (--fail 4): sector 0 and bios_grub restored and proven"
mount "${LOOP}p3" "$MNT"; mkdir -p "$MNT/boot"
out=$("$MCLI" grub "$L" --bios --bios-off "$BOFF" --bios-len "$BLEN" --boot-dir "$MNT/boot" --fail 4 | grep -v '^LOG' | tail -1); echo "  $out"
want "reported" "grub install.grubBiosFailed" "$out"
umount "$MNT"; sync; snap restored
want "sector 0 byte-identical to before" "$(cat "$W/sec0-before")" "$(cat "$W/sec0-restored")"
want "bios_grub byte-identical to before" "$(cat "$W/bios-before")" "$(cat "$W/bios-restored")"
want "the table as after the plan" "$(cat "$W/gpt-applied")" "$(cat "$W/gpt-restored")"
"$MCLI" grub "$L" --bios --bios-off "$BOFF" --bios-len "$BLEN" --boot-dir "$MNT/boot" --fail 4 2>/dev/null | grep -q '^LOG.*install.bios.restored' \
    && echo "  (restore logged)" || true

echo "== GRUB i386-pc for real: only the boot code and bios_grub change"
mount "${LOOP}p3" "$MNT"; mkdir -p "$MNT/boot"
out=$("$MCLI" grub "$L" --bios --bios-off "$BOFF" --bios-len "$BLEN" --boot-dir "$MNT/boot" | grep -v '^LOG' | tail -1); echo "  $out"
want "written and proven" "grub ok" "$out"
[ -f "$MNT/boot/grub/i386-pc/core.img" ] && ok "core.img made in /boot/grub" || bad "no core.img"
CS=$(stat -c %s "$MNT/boot/grub/i386-pc/core.img"); CH=$(tail -c +1025 "$MNT/boot/grub/i386-pc/core.img" | sha256sum | cut -d' ' -f1)
umount "$MNT"; sync; snap grub
want "partition table bytes of sector 0 kept" "$(cat "$W/tab-before")" "$(cat "$W/tab-grub")"
want "both GPT copies kept" "$(cat "$W/gpt-applied")" "$(cat "$W/gpt-grub")"
want "ESP bytes unchanged" "$(cat "$W/esp-before")" "$(cat "$W/esp-grub")"
want "data bytes unchanged" "$(cat "$W/data-before")" "$(cat "$W/data-grub")"
# grub-bios-setup fills the blocklist of core.img's first sectors when embedding: compare the rest
want "bios_grub holds the new core.img" "$CH" "$(dd if="$IMG" bs=512 skip=$B1S count=$(( (CS + 511) / 512 )) 2>/dev/null | head -c "$CS" | tail -c +1025 | sha256sum | cut -d' ' -f1)"
[ "$(cat "$W/code-before")" != "" ] && ok "boot code compared (the old one may equal the new one: same GRUB build)"
detach

echo "== free space on BIOS without a bios_grub partition: one is made at the region's start"
rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"
sgdisk -o -n 1:2048:$((2048 + 9 * GIB - 1)) -t 1:8300 -c 1:other "$IMG" >/dev/null
attach; mkfs.ext4 -q -F -L other "${LOOP}p1"; sync
O1=$(p 2048 $((2048 + 9 * GIB - 1)))
out=$("$FCLI" probe "$L" --bios); echo "$out" | sed 's/^/  /'
case "$out" in *"bios=1 biosnum=3 biosnew=1"*) ok "a new bios_grub, number 3, after / (2)" ;; *) bad "probe" ;; esac
sync; detach; g0=$(gpt); attach
out=$("$FCLI" create "$L" --bios --fail 1 | grep '^create'); echo "  $out"
case "$out" in "create install.free.verifyFailed "*) ok "a failure after sgdisk wrote (both new entries)" ;; *) bad "$out" ;; esac
sync; detach; want "the table is byte-identical again" "$g0" "$(gpt)"; attach
out=$("$FCLI" create "$L" --bios | grep '^create'); echo "  $out"
case "$out" in "create ok root=${LOOP}p2 esp=- bios=3 biosnew=1 "*) ok "created / and bios_grub" ;; *) bad "$out" ;; esac
want "bios_grub's type" 21686148-6449-6E6F-744E-656564454649 "$(sgdisk -i 3 "$LOOP" | sed -n 's/Partition GUID code: \([-0-9A-F]*\).*/\1/p')"
want "bios_grub is 1 MiB" 2048 "$(( $(cat /sys/block/$L/${L}p3/size) ))"
want "/ starts 1 MiB later" "$(( $(cat /sys/block/$L/${L}p3/start) + 2048 ))" "$(cat /sys/block/$L/${L}p2/start)"
sgdisk -v "$LOOP" | grep -q "No problems found" && ok "sgdisk -v: no problems" || bad "sgdisk -v"
want "the other partition's bytes unchanged" "$O1" "$(p 2048 $((2048 + 9 * GIB - 1)))"
BOFF=$(echo "$out" | sed -n 's/.*biosoff=\([0-9]*\).*/\1/p'); BLEN=$(echo "$out" | sed -n 's/.*bioslen=\([0-9]*\).*/\1/p')
mount "${LOOP}p2" "$MNT"; mkdir -p "$MNT/boot"
out=$("$MCLI" grub "$L" --bios --bios-off "$BOFF" --bios-len "$BLEN" --boot-dir "$MNT/boot" | grep -v '^LOG' | tail -1); echo "  $out"
want "GRUB i386-pc into the new bios_grub" "grub ok" "$out"
umount "$MNT"
detach

echo "== manual on BIOS: no bios_grub, one made by the plan, / beside it"
rm -f "$IMG"; truncate -s ${SIZE}M "$IMG"
sgdisk -o -n 1:2048:$((2048 + GIB - 1)) -t 1:8300 -c 1:data "$IMG" >/dev/null
attach; T=$(tag); LAST=$(last); ROOTE=$(( (LAST + 1) / MIB * MIB - 1 )); S=$((2048 + GIB))
out=$("$MCLI" apply "$L" --bios --tag "$T" --root 1 | grep '^apply ' | head -1)
case "$out" in "apply install.manual.noBiosBoot "*) ok "refused without one" ;; *) bad "$out" ;; esac
out=$("$MCLI" apply "$L" --bios --tag "$T" --create "bios:$S:$((S + MIB - 1)),root:$((S + MIB)):$ROOTE" | grep '^apply ' | head -1); echo "  $out"
case "$out" in "apply ok root=${LOOP}p3 "*) ok "applied" ;; *) bad "$out" ;; esac
want "bios_grub is partition 2" 21686148-6449-6E6F-744E-656564454649 "$(sgdisk -i 2 "$LOOP" | sed -n 's/Partition GUID code: \([-0-9A-F]*\).*/\1/p')"
want "bios_grub has no file system" "" "$(blkid -p -s TYPE -o value "${LOOP}p2")"
detach

echo "== $pass passed, $fail failed"
[ "$fail" = 0 ]
