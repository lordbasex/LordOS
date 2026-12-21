#!/bin/sh
# migration_android_images_test.sh — packaging/migrations/018-0.8.10.3-android-image-leftovers.sh on made-up systems
# (LORDOS_MIGRATION_ROOT): only the removed X2/X11 actions' temporary files go; the images, lord-droid's record, a
# link's target and anything else stay. Run from server/: sh tests/migration_android_images_test.sh
M=../packaging/migrations/018-0.8.10.3-android-image-leftovers.sh
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
ok=0; bad=0
check() { if [ "$2" = 1 ]; then ok=$((ok + 1)); else bad=$((bad + 1)); echo "FAIL $1"; fi; }
has() { if printf '%s' "$1" | grep -q -- "$2"; then echo 1; else echo 0; fi; }
run() { LORDOS_MIGRATION_ROOT=$1 sh -eu "$M" 2>&1; echo "rc=$?"; }
R=$T/sys; D=$R/var/lib/lordos/android/images
mkdir -p "$D" "$T/outside"
for f in system.img vendor.img .image-info .sums.get .sig.get .get.lock .system.img.get.part .vendor.img.get .system.img.new other; do
    echo x > "$D/$f"
done
echo keep > "$T/outside/target"
ln -s "$T/outside/target" "$D/.vendor.img.get.part"
o=$(run "$R")
check "never fails" "$(has "$o" rc=0)"
check "says what it removed" "$(has "$o" '7 left over')"
for f in .sums.get .sig.get .get.lock .system.img.get.part .vendor.img.get .system.img.new .vendor.img.get.part; do
    if [ -e "$D/$f" ] || [ -L "$D/$f" ]; then check "$f removed" 0; else check "$f removed" 1; fi
done
for f in system.img vendor.img .image-info other; do
    if [ -f "$D/$f" ]; then check "$f kept" 1; else check "$f kept" 0; fi
done
check "a link's target untouched" "$([ "$(cat "$T/outside/target")" = keep ] && echo 1 || echo 0)"
o=$(run "$R")
check "again: nothing to do" "$(has "$o" '0 left over')"
check "no folder: nothing" "$(has "$(run "$T/empty")" 'nothing to tidy')"
mkdir -p "$T/linked/var/lib/lordos/android" "$T/elsewhere"
echo x > "$T/elsewhere/.sums.get"
ln -s "$T/elsewhere" "$T/linked/var/lib/lordos/android/images"
o=$(run "$T/linked")
check "a linked folder is never entered" "$([ -f "$T/elsewhere/.sums.get" ] && echo 1 || echo 0)"
echo "migration-android-images-test: $ok ok, $bad failed"
[ $bad = 0 ]
