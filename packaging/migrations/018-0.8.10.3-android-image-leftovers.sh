# 0.8.10.3: the Android images became the lordos-android-image package (docs/ANDROID-IMAGE-PACKAGE.md), and the admin
# helper's android-image-get (X11) and android-image-install (X2) were removed. Their temporary files in
# /var/lib/lordos/android/images are nobody's now, so nothing would tidy them again: a cut download (".<slot>.get.part")
# can hold gigabytes. This removes exactly those names. It never touches system.img, vendor.img (the package's files,
# or images a test machine got before) or .image-info (lord-droid's record), and never follows a link (rm -f on a link
# removes the link). Running it again finds nothing to do; it never fails the package's configuration.
# LORDOS_MIGRATION_ROOT (tests only): the folder is looked for under that folder instead of /.
R=${LORDOS_MIGRATION_ROOT:-}
D=$R/var/lib/lordos/android/images
say() { echo "LordOS: migration 018 (Android image leftovers): $*"; }
if [ -L "$D" ] || [ ! -d "$D" ]; then say "nothing to tidy"; exit 0; fi
n=0
for f in .sums.get .sig.get .get.lock .system.img.get .system.img.get.part .vendor.img.get .vendor.img.get.part \
         .system.img.new .vendor.img.new; do
    if [ -L "$D/$f" ] || [ -f "$D/$f" ]; then rm -f "$D/$f" 2>/dev/null && n=$((n + 1)); fi
done
say "$n left over file(s) removed"
exit 0
