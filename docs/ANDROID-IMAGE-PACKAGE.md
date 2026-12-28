# The Android image as an APT package

## Status

Published, as a beta, apart from any LordOS version: `lordos-android-image` 17.0+b26 (Android 17, based on LineageOS 24.0, the
signed release build 26) and `lordos-bridge-android` 0.0.5 (0.0.4 at first; 0.0.5 gives Android its network where AppArmor is on). They work on LordOS 0.8.10.3 and later, on x86-64 PCs.

- **Turning it on:** with 0.8.10.3 or later (Store → Updates), Settings → Android → "Turn on Android apps", then the Store's
  Android apps. The switch appears after LordOS's next check for updates (once a day); Check for updates in Store → Updates
  does it at once.
- **Size:** about 0.6 GB to download and 2.6 GB installed. The exact numbers below ("Install, upgrade, removal") are build
  b25b's, measured before build 26.
- **Limits:**
  - x86-64 PCs only: nothing for arm64 or the Raspberry Pi.
  - Up to 0.8.10.4 Android draws with the processor, so games and heavy 3D aren't for it. The graphics card is in development;
    its code is already in 0.8.10.5 (ANDROID-GPU.md).
  - Apps built only for ARM don't install. The camera and the location don't reach Android.
  - Tested on virtual machines and, for the graphics card, once on one computer with an AMD Radeon RX 580.
  - If an app crashes several times in a row, the window of another Android app can sometimes come to the front.

## The decision

Decided by the maintainer on 2026-12-21 for 0.8.10.3. The Android 17 image used to be a download of its own: two files
from `https://lordos.org/android/<series>/`, checked against a `SHA256SUMS` signed with the release key (`admin.c`
`android-image-get`, AGENTS.md X11), or copied from the person's `~/.cache/lordos/android/images` (`android-image-install`,
X2). Neither was ever published. Now the image is one package in the LordOS APT repository, versioned on its own, like a
library: a new image doesn't need a LordOS release, and a LordOS release doesn't need a new image.

## The packages

- **`lordos-android-image`**, version `<android>.<minor>~b<build>`, for example `17.0~b25b` (the b25b image that QA
  rounds 14 and 15 ran). `~` sorts a build before the plain `17.0`, so a final `17.0` or `17.0+b26` sorts after every
  test build. `Architecture: amd64` only. Data only: two files and no maintainer scripts (its build refuses a
  `preinst`, `postinst`, `prerm`, `postrm` or `triggers`, as `lordos-bridge-android`'s does).
  - `/var/lib/lordos/android/images/system.img`
  - `/var/lib/lordos/android/images/vendor.img`
- **`lordos-bridge-android`** says which images its `lord-droid` runs, with a **Depends** (dpkg enforces a version range
  only for Depends): `Depends: …, lordos-android-image (>= 17.0~b25b), lordos-android-image (<< 18~)`. The next Android
  series (18) is a new bridge with a new range. The two packages never land in an untested combination, and an image
  update arrives through Store → Updates like any other package.

## Where the image lives

The image lives where `lord-droid` already reads it (`DROID_IMAGES`, LordOS-bridge `android/launcher/droid.h`), where
`lord.android.state().images` looks (`js_droidsys.c`), and where `droida_image_version` reads it. None of them changes.
`lord-droid` still writes its `.image-info` record into that folder. dpkg doesn't own the record, so after the package is
removed the record and the folder stay, and they show nothing because the images are gone.

On a test machine that downloaded or copied the images before this change, those files belong to no package. dpkg
replaces them when `lordos-android-image` is installed (dpkg only refuses files another package owns).

## Install, upgrade, removal

- **Turn on** (Settings → Android, `turnOnAndroid`): one `pkg-install lordos-bridge-android lordos-android-image`
  through LordOS's own package engine, then `android-binder`. The engine already downloads each `.deb` checked against
  the signed `Packages` (size and SHA-256) and installs it with `dpkg`. The image package is the large download. Measured
  for `lordos-android-image_17.0~b25b_amd64.deb` (2026-12-21): `system.img` 2,314,706,944 bytes, `vendor.img`
  352,804,864 bytes, the `.deb` 630,506,048 bytes (about 0.63 GB, xz) and `Installed-Size: 2605004` KiB (about 2.67 GB
  unpacked). The switch's hint says what the package engine's plan says for both packages and their dependencies
  (`androidTurnOnSize`, `lord.pkg.plan`: "602 MB to download, 2.5 GB once installed" on the test VM, in the SDK's binary
  units), and says it without numbers when the plan can't (no source read yet). The page shows "Downloading the Android
  system…" and the engine's progress.
- **Disk space.** Before it asks root, the SDK reads `lord.pkg.plan` (the download and the installed size) and
  `lord.fs.free('/var/lib')`. With less free space than the download plus the installed size plus 1 GB, it refuses with
  `android.noSpace` ("{need} GB needed"), as X11 did. Nothing in the package engine changes.
- **Upgrade.** Store → Updates installs a newer `lordos-android-image` within the bridge's range. dpkg writes the new
  file under a temporary name and renames it over the old one. A running Android keeps the old file open through its
  loop device until it stops, and starts on the new image next time. Until that start `version` shows nothing, as
  already documented for a replaced image (`droida_image_version`). While an upgrade runs, the disk needs room for the
  `.deb`, the new images and the old images still held open.
- **Remove my Android data** (`android-remove data`): unchanged.
- **Remove Android completely** (an administrator): `android-remove all` stops the person's Android, removes their data
  and refuses while another person's Android runs, as before, but it **no longer deletes the images folder**. Deleting
  it would remove files dpkg owns behind dpkg's back. Settings then runs `pkg-remove lordos-bridge-android
  lordos-android-image`, the existing action that every package removal uses.
- **Never half removed** (0.8.10.3, found by the VM test of this package): while the package engine's own lock
  (`/var/lib/lordos/pkg/lock`) or dpkg's `lock-frontend` or `lock` is held, `android-remove all` answers
  `android.pkgBusy` before it touches anything (no choice, no stop,
  no data), and Settings says so ("Another program is installing or removing software. Nothing was removed: try again
  when it finishes."). The check doesn't hold the locks, so a job can still start in the moment between
  `android-remove` and `pkg-remove`: Settings tries `pkg-remove` again 5 times, 3 s apart, and if dpkg is still busy says
  `android.removePending` (the data is gone; pressing Remove Android Completely again removes the packages).
- **The launcher entries.** `lord-droid-wm` writes the person's `waydroid.<package>.desktop` entries into
  `~/.local/share/applications`, which a removal can't delete (that folder is protected, and root doesn't write in a
  home). Until the person's Android data is there again (`lord.android.state().data`: `/var/lib/lordos/android/<uid>`,
  made at the first start), the launcher and Settings leave those entries out (`androidEntriesShown`); the first sync
  after a start sweeps the stale ones (until it runs, an entry of an app only the removed Android had can show). While
  Android runs the folder is watched (`sdk/androidwatch.js`, `lord.fs.watch`), so Settings, the launchers, the Dock and
  the Store drop them, and show what Android gained, at once. The Store's own record of what it installed
  (`installed.tsv`) is forgotten when it is read with the person's Android data gone (`asj_forget_installed`).
- **`~/Android` stays.** It holds the protected `~/Android/From LordOS` (S2), so `fsops_rename` refuses to move it
  (`fs.protected`). Until 0.8.10.3 Settings said the folder went to the Trash and asked for that move, which was refused
  without a word. Since 0.8.10.3 it doesn't ask, and both questions (Remove My Android Data, Remove Android Completely) and
  the page say that the folder stays and that the person can delete their files in it. The protection is unchanged.
  Tested by `server/tests/android_remove_scene.mjs`.

## How activation finds it

Settings and the Store offer Android (`lord.android.store.available()`, `js_androidstore.c`) when the bridge is
installed, or when a configured source carries both `lordos-bridge-android` and `lordos-android-image`
(`js_pkg_has_candidate`, #526). Otherwise they say "Soon". `on` is still `installed && images`. Starting is unchanged:
`android-start` checks `images_ready()` (both files root's regular files), and `lord-droid` mounts them.

## Trust

The image is now checked against the APT repository's signature (`InRelease` → `Packages` → the `.deb`'s SHA-256), and
no longer against the release key compiled into `android-image-get`. That is the same trust that already installs
`lord-droid` itself and `lordos`. As with every package, a configured source that carries a package of the same name
could offer it.

## What goes away

- `android-image-get` (X11) and `android-image-install` (X2): both actions are removed from `admin.c`
  (`droid_admin.c`), and so are the compiled-in `https://lordos.org/android/lineage-23.2/` URL, the release-key check of
  `SHA256SUMS`, the staging folder `~/.cache/lordos/android/images`, `images_tidy` and `images_room`.
  `android.imagesUnavailable` is no longer answered. No image was ever published on the site.
- Root migration `packaging/migrations/018-0.8.10.3-android-image-leftovers.sh` removes X11's leftovers in
  `/var/lib/lordos/android/images`: `.sums.get`, `.sig.get`, `.system.img.get[.part]`, `.vendor.img.get[.part]`,
  `.system.img.new`, `.vendor.img.new` and `.get.lock`. It never touches `system.img`, `vendor.img` or `.image-info`.
  It is idempotent.

## arm64

Not offered. Neither package is built for arm64. Settings keeps saying "Android apps need a 64-bit PC (x86-64) for
now" (`androidArchOk`), and `available()` is false there before any source is read.

## Limits

- The package engine keeps a `.deb`'s size in 32 bits (`idx.h`). The image `.deb` must stay under 4 GiB, and its build
  must refuse a bigger one. The Android 17 builds so far are about 2.5 GB before compression.
- The engine doesn't resume a cut package download (X11 did), so a cut 1–2 GB download starts again. Resuming package
  downloads would change the package engine and needs its own approval.

## Release steps (LordOS-bridge and the APT repository)

- LordOS-bridge: `packaging/lordos-android-image/build.sh` builds the `.deb` from the signed release images, and
  `lordos-bridge-android`'s `control.in` gains the Depends range. Both are pushed only from the scrubbed public clone.
- `apt-repo.sh build staging|live` takes `lordos-android-image_<ver>_amd64.deb` along with `lordos-bridge-android`, only
  when the image changes. An image of the next series (18) goes out only with the bridge whose range accepts it: the
  resolver never installs an image outside the installed bridge's range (`build/pkg-test`), so published alone it would
  only be held back. Check on the staging VM: `apt-cache policy lordos-android-image lordos-bridge-android`, then
  Settings → Android → Turn on.
