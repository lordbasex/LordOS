# Updating LordOS in place

From 0.8.1, a LordOS system moves to a new version without reinstalling: the Store shows
"LordOS <version> is available" with the release notes, installs it with the same package engine
it uses for Debian packages, applies whatever the new version changes in the system (the
migrations below) and asks for a restart. Files, settings and accounts are kept. It works the same
on a PC installed from the ISO, on the Raspberry Pi 5 image, on Debian 13 with `install.sh` and on
a server or VPS, and `apt` sees the same repository.

| Piece | Where |
|---|---|
| The signed repository | `https://lordos.org/apt`, suite `stable`, component `main`, amd64 and arm64 |
| Its source on every system | `/etc/apt/sources.list.d/lordos.sources` (deb822, `Signed-By:`) |
| Its key on every system | `/usr/share/keyrings/lordos-archive-keyring.gpg` (in the `lordos` package) |
| Building, signing and uploading it | `tools/release/apt-repo.sh` (on the maintainer's LordOS machine) |
| The Store's side | `apps/store/debian.js` (`Updates`), `sdk/updates.js`, `lord.pkg.releaseNotes` and `lord.pkg.rebootRequired` (`server/src/ui/js_pkg.c`) |
| Version-to-version changes | `packaging/migrations/` (system, as root) and `MIGRATIONS` in `sdk/settings.js` (each user's settings) |
| The tested-hardware snapshot (0.8.7) | the `lordos-hwdata` package (`tools/iso/mkdeb-hwdata.sh`), which `lordos` depends on; published with a release or alone between releases (below) |
| Classic, Workspaces and Luna (0.8.9.6.3) | the `lordos-themes` package (`tools/iso/mkdeb-themes.sh`, its own signed code manifest, [SIGNING.md](SIGNING.md) "Package manifests"), which `lordos` recommends; published with a release or alone between releases as `<version>+t<N>` ([RELEASING.md](RELEASING.md), "lordos-themes") |
| The Store's Disk Formats item (0.8.7) | the `lordos-disk-formats` package (`tools/iso/mkdeb-diskformats.sh`, `FILES.md`, "Disks' file systems") |

## The repository

```
https://lordos.org/apt/
  dists/stable/InRelease               signed (clear-signed Release)
  dists/stable/Release, Release.gpg    the same, with a detached signature
  dists/stable/main/binary-amd64/Packages(.xz, .gz)
  dists/stable/main/binary-arm64/Packages(.xz, .gz)
  dists/stable/main/notes/ReleaseNotes(.xz)   release notes of each lordos version (below)
  pool/main/l/lordos/lordos_<version>_<arch>.deb
  pool/main/l/lordos-hwdata/lordos-hwdata_<YYYY.MM.DD[.N]>_all.deb   (0.8.7) the signed tested-hardware snapshot
  pool/main/l/lordos-disk-formats/lordos-disk-formats_<version>_<arch>.deb   (0.8.7) the Store's Disk Formats item
  pool/main/l/lordos-themes/lordos-themes_<version>[+t<N>]_all.deb   (0.8.9.6.3) Classic, Workspaces and Luna
  lordos.sources                       the same file the package installs
https://lordos.org/keys/lordos-archive-keyring.gpg (.asc)   the public key
https://lordos.org/apt-staging/        the same layout, for tests before anything goes live
```

- **One suite, `stable`,** with every published release (until 1.0 every release is a beta, and the
  betas are what users run). Origin and Label are `LordOS`. Test builds go to `apt-staging`, never to
  `apt`. A `beta` suite can be added later for opt-in previews.
- **The pool only grows.** A published `.deb` is never replaced (`apt-repo.sh` refuses a version that
  already exists with other contents); the previous versions stay, so `apt install lordos=<version>`
  can go back. Versions follow dpkg's order, so a test build named `0.8.1~staging1` sorts after
  `0.8.0` and before `0.8.1` (checked by `build/pkg-test`).
- **Built with Debian's tools.** `apt-ftparchive` writes `Packages` and `Release` (in a
  `debian:trixie` container on a machine without them, or natively on a Debian host such as the maintainer's LordOS
  machine); `gpg` signs on that machine.
- **Release notes.** `main/notes/ReleaseNotes` is a deb822 file covered by the signed `Release`:
  one stanza per lordos version with `Package`, `Version` and `Notes` (the version's section of
  [CHANGELOG.md](../CHANGELOG.md) as Markdown, through `tools/release/release-notes.sh` without its
  footer; continuation lines start with a space, ` .` is an empty line). Our package engine downloads
  it in `pkg-update`, checks its SHA-256 against `InRelease` like any index and keeps it in
  `/var/lib/lordos/pkg/notes`; `lord.pkg.releaseNotes(name, version)` returns the Markdown. `apt`
  ignores the file.

### Serving it (CDN)

`lordos.org` is S3 behind CloudFront. Two things the website's defaults do would break APT, so the
repository paths need their own CloudFront cache behaviors, `apt/*` and `apt-staging/*`:

1. **Plain HTTP must be served, not redirected.** Until 0.8.4 our package engine had no TLS of its
   own and read `https://` sources over `http://`, exactly like `http://deb.debian.org`: what protects
   the files is the signature and the SHA-256 of every file, not the transport. Since 0.8.5 it speaks
   HTTPS through `lord-tls` ([PACKAGES.md](PACKAGES.md), "HTTPS") and sources written as `https://`
   stay HTTPS, but systems updating from 0.8.4.1 or older still read the repository over `http://`
   until they have 0.8.5, and `apt` itself uses HTTPS. Viewer protocol policy: **HTTP and HTTPS**
   (`allow-all`).
2. **No URL rewriting.** The site's `lordos-router` function (viewer request) turns a path without
   an extension into `<path>/index.html`, and APT's files `InRelease`, `Release` and `Packages` have
   none. The two behaviors have **no function association**.

Everything else is copied from the default behavior: origin `s3-lordos.org`, GET/HEAD, the same
cache policy and response headers policy. `keys/*` needs nothing special (HTTPS, files with an
extension). `tools/web/cdn-apt-behaviors.sh <admin-profile>` makes this change (once, by the
account's administrator: the deploy profile cannot change the distribution). The website's deploy
script (`tools/web/deploy.sh`) never touches `apt/`, `apt-staging/` or `keys/`.
`apt-repo.sh verify <target>` checks all of this from the outside.

## The keys

| Key | Private part | Public part |
|---|---|---|
| **APT archive key** (signs `InRelease`/`Release.gpg`): OpenPGP v4, Ed25519, sign only, `LordOS Archive Signing Key`, fingerprint `1DDA F390 107D F264 FA8A  0918 3972 CC6D E4DA 2336`, expires 2031-10-18 | the maintainer's Mac only: GnuPG home `~/.config/lordos-release/apt-gnupg` (0700) and an armored export `~/.config/lordos-release/apt-archive-signing.secret.asc` (0600); backup copies of both in `~/.ssh/ssh/lordos-release/`, the same place as the release key's | `packaging/keys/lordos-archive-keyring.gpg` (and `.asc`), installed as `/usr/share/keyrings/lordos-archive-keyring.gpg`, published at `https://lordos.org/keys/` |
| **Release key** (signs `SHA256SUMS` of a GitHub release; raw Ed25519) | `~/.config/lordos-release/release-ed25519.key.pem` | see [SIGNING.md](SIGNING.md) |

APT needs OpenPGP, so the repository has its own key instead of reusing the raw Ed25519 release key.
Neither private key is ever copied to a VM, a build machine, a server or the repository. Keep an
offline copy of `~/.config/lordos-release/` (the whole folder) as well.

**Before 2031-10-18**, extend the key's expiry on the maintainer's LordOS machine (`gpg --quick-set-expire <fingerprint> 5y`
with `GNUPGHOME=~/.config/lordos-release/apt-gnupg`), export it again into `packaging/keys/` and ship
it in a release some months before the old date: a system that has not updated by then needs
`install.sh` again. To replace the key, ship the new one in the keyring file next to the old one for
at least one release before signing with it.

## How a system gets the repository

- **The `lordos` package** carries the source as `/usr/lib/lordos/apt/lordos.sources`. Its
  `postinst` copies it to `/etc/apt/sources.list.d/lordos.sources` when that file is missing, and
  its `postrm` removes it with the package (otherwise `apt update` would fail on a repository whose
  key is gone). It is not a conffile: an administrator's change, such as `Enabled: no` to stop
  LordOS updates, is kept on every upgrade.
- **New installs** from the 0.8.1 ISO, the Raspberry Pi image and `install.sh` get it with the
  package; none of them needs a step of its own.
- **LordOS 0.8.0** (one time): its package has no repository yet. Either run the installer again,
  which upgrades in place (it keeps the login setup, the users and their settings). A system
  installed from the 0.8.0 ISO has no `curl`, so install it first:

  ```sh
  sudo apt update && sudo apt install -y curl
  curl -fsSL https://lordos.org/install.sh | sh
  ```

  or add the repository by hand and upgrade with apt (or with Store → Updates afterwards):

  ```sh
  sudo curl -fsSLo /usr/share/keyrings/lordos-archive-keyring.gpg https://lordos.org/keys/lordos-archive-keyring.gpg
  gpg --show-keys /usr/share/keyrings/lordos-archive-keyring.gpg    # 1DDA F390 107D F264 FA8A  0918 3972 CC6D E4DA 2336
  sudo curl -fsSLo /etc/apt/sources.list.d/lordos.sources https://lordos.org/apt/lordos.sources
  sudo apt update && sudo apt install lordos
  ```

  That file is byte for byte the one the package would write, so the package keeps it as it is.

```
# /etc/apt/sources.list.d/lordos.sources
Types: deb
URIs: https://lordos.org/apt
Suites: stable
Components: main
Signed-By: /usr/share/keyrings/lordos-archive-keyring.gpg
```

## Store → Updates

| | |
|---|---|
| ![LordOS update available](store-update-available-light.png) | ![LordOS update available, dark](store-update-available-dark.png) |
| "LordOS <version> is available", with the release notes | The same in dark mode |
| ![Updating](store-update-progress-light.png) | ![Restart required](store-update-restart-dark.png) |
| Updating (the plan, then the progress of `pkg-install lordos`) | Installed: "Restart required" |
| ![The daily check's notification](store-update-notification-dark.png) | |
| The daily check found an update and says so once (here a Debian update; after the restart, About shows the new version) | |

(Screenshots from the staging test on VM 120: the test builds are called `0.8.1~staging5` and
`~staging6`, and their notes are 0.8.1's unreleased changelog.)

- **"Check for updates"** runs `pkg-update`: every source's signed `InRelease`, Debian's and
  LordOS's, then the indexes and the release notes.
- **"LordOS <version> is available"** appears when the candidate of the `lordos` package is newer
  than the installed one: the installed version, the download size, **What's new** (the release
  notes, the first lines with "Show all") and **Update**. Update shows the plan first
  (`lord.pkg.plan({ install: ['lordos'] })`: lordos and any new dependency), then runs
  `pkg-install lordos` through the administration helper, with the same progress bar as any
  install. Only administrators (members of `sudo`, `admin` or `wheel`; `SESSIONS.md`, "Who is an administrator") can update.
- **Debian updates** are listed below with "Update all" (`pkg-upgrade`, which also takes lordos if
  it is pending).
- **"An update was interrupted"** (0.8.10.3) appears when `dpkg` was cut short, usually by a restart in the middle of an
  update: its journal (`/var/lib/dpkg/updates`) isn't empty, or packages are unpacked, half configured or half installed
  (`lord.pkg.unfinished()`, `status.c` `dpkg_unfinished`), and nobody holds dpkg's lock. "Finish the Update" runs
  `pkg-upgrade`, which first runs `dpkg --configure -a`, then plans the upgrades together with the packages dpkg can only
  install again. The Store of 0.8.10.2 says nothing, but Check for updates and Update (or Update all) repair it too.
  **The same repair in a terminal**, one line:

  ```sh
  sudo apt update; cd $(mktemp -d) && apt download lordos lordos-themes && sudo dpkg -iB *.deb; sudo dpkg --configure -a; sudo apt --fix-broken full-upgrade
  ```

  It gives the two LordOS packages to `dpkg` directly (`-B` deconfigures what depends on them), configures what was
  waiting, and lets apt finish with everything else. The shorter ways don't cover every cut: `apt full-upgrade` alone stops
  with "dpkg was interrupted" while dpkg's journal isn't empty; `apt --fix-broken install` asks again for the *installed*
  version of a half installed `lordos` and runs `dpkg --configure` on `lordos-themes` first, which its exact dependency
  (`lordos (= <version>)`) refuses; and a `lordos` left unpacked with "reinstall required" is never unpacked again by
  `--fix-broken` or `full-upgrade`. Tried on 2026-12-22 on virtual machines of 0.8.10.2 with 0.8.10.3 on staging: 14 reset
  in the middle of an update (nine by apt or by the Store at different moments of `lordos`, one of them left worse by a
  failed repair; three with Machines, Databases and Web too; one with 76 Debian packages) and 3 healthy ones, all ending
  with every package installed. The Store's own repair was tried on 8 of them.
- **"Restart required"** appears when an installed update needs it: the running `lord-server` is
  not the installed `lordos` version, or `/run/reboot-required` exists (the Debian convention: the
  lordos `postinst` writes it on an upgrade, and its kernel hook
  `/etc/kernel/postinst.d/zz-lordos-reboot-required` on every new kernel). "Restart Now…" opens the
  session's Restart dialog (with its countdown and the open apps; [SESSIONS.md](SESSIONS.md)) when
  the session can restart; otherwise it says to log out and choose Restart on the login screen.
  "Later" hides it. Nothing restarts on its own: the update replaces the files under the running
  session, which keeps working with what it already loaded until the restart.
- **Check for updates automatically** (on by default, per user, `settings.json` → `updates.autoCheck`):
  five minutes after login and then every hour, if the lists are more than a day old and the user is
  an administrator, the session runs `pkg-update` quietly and, when the set of available updates is
  new, shows one notification ("LordOS 0.8.2 is available", or "3 updates are available") that
  opens Updates. It never installs anything. When nothing changed it costs a few small requests
  (`If-Modified-Since`, 304). LordOS has no metered-connection setting yet; turning the check off
  is the way to avoid it on a metered link.
- **The tested-hardware snapshot** (0.8.7, `lordos-hwdata`): a newer one published between releases is an
  ordinary update of that package, listed with the other packages ("Debian updates") as "Tested hardware list" with
  its date in the user's region (`apps/store/syspkg.js`; the package name is not shown) and
  announced by the daily check as "1 update is available"; *Update all* installs it. It needs no restart and no
  migration: `lord.sysinfo.community()` reads the files again whenever System Information's Compatibility panel
  asks, and verifies the snapshot's Ed25519 signature before using it. Updating `lordos` from 0.8.5 or 0.8.6
  brings `lordos-hwdata` in as a new dependency (the plan shows it). See "The tested-hardware snapshot" below.
- **Classic, Workspaces and Luna** (0.8.9.6.3, `lordos-themes`): updating `lordos` from 0.8.9.6.2 or older brings
  `lordos-themes` in as a new recommendation (below), and dpkg moves the three themes' files to it (`Replaces`/`Breaks`);
  a later `lordos` takes its `lordos-themes` along (`Breaks: lordos-themes (<< <version>)`). A newer one between
  releases is an ordinary update of that package; a session reads its new signed manifest under the running session
  (`codesig_reload`). A session that is still the old `lord-server` (the one running during the update to
  0.8.9.6.3) doesn't know that manifest: switching to Classic, Workspaces or Luna in it needs a new log in, while
  the style already running keeps running.
- **New recommendations come with the update.** Updating `lordos` also installs the Recommends the new version adds
  (never one the installed version already recommended: a recommended package the user removed stays removed), and
  one the system's sources don't carry is left out without stopping the update (`server/src/pkg/resolve.c`
  `enqueue_new_recommends`, `pkg-test`). That is how firmware reaches systems installed from an older ISO: since
  0.8.9.6.1 the package recommends `firmware-mediatek` (MediaTek MT7921/MT7922 Wi-Fi, #227; ~46 MB installed, Debian's
  `non-free-firmware`, which the ISO and Raspberry Pi images write into `/etc/apt/sources.list`). A Debian system
  whose sources leave out `non-free-firmware` updates without it.
- **Local repositories.** The engine also reads `file:/path` sources (a copy of the repository on a
  disk or USB stick, for machines without internet), checked the same way.

The whole path is our own engine ([PACKAGES.md](PACKAGES.md)): the `InRelease` signature is checked
by `server/src/pkg/pgp.c` (Ed25519 v4, SHA-512) against the keyring named in `Signed-By`, every
file by its SHA-256, and dpkg installs. `apt` and the Store share dpkg's lock and see the same
state, so either can be used. In a terminal: `sudo apt update && sudo apt full-upgrade`.

**While it updates.** The Store before 0.8.10.3 can leave the desktop without answering for seconds at a time while it
downloads and installs (up to 10.8 s in the measured run, for more than half of the job), and `dpkg` goes on meanwhile.
Wait for it: restarting then is what leaves packages half done. Closing the session doesn't stop `dpkg`; turning off or
restarting the computer does.

## The tested-hardware snapshot (lordos-hwdata)

(0.8.7; design and reasons in [BENCHMARK.md](BENCHMARK.md), "Newer snapshots between releases".) System
Information's Compatibility panel shows what the community confirmed about this machine's devices, from a signed
snapshot of the accepted hardware reports. The snapshot is not in the `lordos` package but in its own:

| | |
|---|---|
| Package | `lordos-hwdata`, `Architecture: all`, `Multi-Arch: foreign`, built by `tools/iso/mkdeb-hwdata.sh` |
| Contents | `/usr/lib/lordos/assets/hwreport/snapshot.json` and `snapshot.json.sig` (Ed25519, release key), its copyright and changelog |
| Version | the snapshot's date (its newest report), `YYYY.MM.DD`, plus `.N` (`HWDATA_SERIAL`) for a second, different snapshot on the same date |
| Dependency | `lordos` `Depends: lordos-hwdata (>= 2026.10.27)` (any snapshot of format 1) |
| Reproducible | file times, the changelog date and the archive times come from the snapshot's date: the same snapshot and signature give the same bytes, so `apt-repo.sh` takes it again unchanged and refuses another one under the same version |

How it gets to a system: the ISO and the Raspberry Pi image install it with `lordos`; `install.sh` takes it from
the same GitHub release as the `lordos` package (checked against the signed `SHA256SUMS`, as the main package),
or from the folder of a `--deb` file; afterwards it comes from this repository like any update. Publishing a newer
one alone is in [RELEASING.md](RELEASING.md), "A newer hardware snapshot between releases".

What is checked: `apt-repo.sh` adds a `lordos-hwdata` only if its snapshot verifies with
`tools/release/lordos-release.pub.pem`, and refuses a `lordos` that depends on it while the pool has none; the
package engine checks `InRelease` and the file's SHA-256; `lord-server` verifies the snapshot's signature with the
key compiled into it before parsing anything (`sysreport/hwsnap.c`). Without the package (removed by hand with
`dpkg --force-depends`, or a development install) the panel says there is no community data (`state: "missing"`;
`build/hwsnap-test` checks a missing folder) and everything else works.

Tests (2026-10-29): `build/pkg-test` plans the update of a 0.8.5 system to a `lordos` that depends on
`lordos-hwdata` (the dependency comes in, at its newest version, both with *Update* and with *Update all*) and a
newer snapshot alone on a 0.8.7 system (one upgrade, nothing else), and checks the date versions' order. Both
packages were built on VM 116 and checked with `dpkg-deb --info`/`--contents` (no `hwreport` file left in
`lordos`; the `Depends` line); in a `debian:trixie` container, apt refuses `lordos` alone, installs both, upgrades
`2026.10.27` to `2026.10.27.2`; `install.sh`'s download and `--deb` paths take the newest `lordos-hwdata` the signed
`SHA256SUMS` lists, refuse a changed one and refuse to start apt when there is none; `apt-repo.sh build staging`
(offline, with a throwaway archive key and a throwaway snapshot key) refused `lordos` without `lordos-hwdata`, a
snapshot signed with another key, a test key on `live` and the same version with other bytes, accepted the same
bytes again, indexed the package for amd64 and arm64, and apt on a system with `2026.10.27` saw `2026.10.27.2` as an
upgrade from the `file:` copy. Not yet run: the end-to-end staging test on a VM (publish to `apt-staging`, see the
notification, update, see the panel change), which needs the maintainer's keys.

## Migrations

What changes between versions in the installed system (not in the files the package ships) is a
migration. Two kinds:

**System migrations** (root), `packaging/migrations/NNN-<version>-<name>.sh`, installed in
`/usr/lib/lordos/migrations/` and run by `/usr/lib/lordos/migrate` from the package's `postinst`:

- each one runs **once**, in `NNN` order; `/var/lib/lordos/migrations/<name>` records it (the time
  it ran). So 0.8.1 → 0.8.2 → 0.8.3 and 0.8.0 → 0.8.3 in one step run the same migrations and end
  in the same state;
- it gets the version it upgrades from in `LORDOS_OLD_VERSION` (empty on a new install, where
  most migrations have nothing to do) and runs under `sh -eu`;
- it must be **idempotent** and safe without systemd (a chroot building an image), must not touch
  the users' home folders, and must keep what an administrator changed;
- if one fails, the ones after it don't run, `dpkg` leaves lordos unconfigured and says so, and the
  next `dpkg --configure -a` or Store update runs it again.

Today's migrations:

| Migration | What it does |
|---|---|
| `001-0.8.1-network-permissions` | Enables `lord-netperm.service` (per-app network permissions) where `lordos.service` is enabled. The ISO, the Pi image and `install.sh` already did; a system set up with `apt` alone had it off. Runs once: disabling it later sticks. |
| `002-0.8.1-root-ssh-keys` | 0.8.1 adds `PermitRootLogin no` (`/etc/ssh/sshd_config.d/10-lordos.conf`). On an **upgrade** from 0.8.0 with SSH installed and keys in `/root/.ssh/authorized_keys` (a VPS run as root), it writes `09-lordos-root-keys.conf` with `PermitRootLogin prohibit-password`, so root keeps logging in with keys (never passwords) instead of being locked out at the next restart. New installs never get it; delete the file to apply LordOS's default. |
| `003-0.8.2-drivetemp` | 0.8.2 ships `/usr/lib/modules-load.d/lordos-drivetemp.conf` (SATA disk temperatures in Monitor → Disks, read at boot). On a running system it loads `drivetemp` once, so the temperatures show without a restart. Does nothing without systemd (an image being built) or where the kernel has no `drivetemp`. |
| `004-0.8.3-smartd-off` | 0.8.3 ships a drop-in that keeps Debian's smartd (`smartmontools.service`) off unless `/etc/lordos/smartd-enabled` exists ([SYSTEM.md](SYSTEM.md), "smartd"). A condition is only checked at start, so a smartd already running from an earlier smartmontools install is stopped once. Does nothing without systemd, without smartmontools or where an administrator opted in. |
| `005-0.8.4-browser-frames` | 0.8.4 makes the preinstalled browsers draw their own bar with LordOS's window buttons (`WAYLAND.md`, "The browsers by default"). Where `/etc/chromium/master_preferences` still has the 0.8.3 ISO's `"custom_chrome_frame": false` it becomes `true` and the GTK theme is added (new Chromium profiles only); where `/etc/firefox-esr/lordos.js` is still exactly the 0.8.3 file it becomes `inTitlebar` 1 (every Firefox profile whose user didn't change «Title Bar»). Anything an administrator changed is kept; home folders are not touched. |
| `006-0.8.7-greeter-gpu` | 0.8.7 composes the login screen on the GPU: `lordos-greeter` joins `render` and `video`. On a Raspberry Pi it adds FFmpeg to `/etc/apt/preferences.d/raspberrypi`, and the next update brings Raspberry Pi's build ([WALLPAPERS.md](WALLPAPERS.md)) |
| `007-0.8.8.8-logs` | 0.8.8.8 moves LordOS's logs to `/var/log/lordos` ([SYSTEM.md](SYSTEM.md), "Log files"). It creates `/var/log/lordos` (0755) and `users/` (0711), owned by root, and moves aside (to `<name>.not-a-folder`) anything at those paths that isn't a folder, without following links. The old `~/.cache/lordos/*.log` stay where they are (a migration never touches home folders); the Logs app shows them under "Older logs". |
| `008-0.8.8.9-tablet-power` | On a tablet (SMBIOS chassis type 30 or 32) a tap on the power button sleeps and a 5 s hold shuts down (issue #131, [SETTINGS.md](SETTINGS.md), "Power button and lid"). Writes `/etc/systemd/logind.conf.d/lordos.conf` with those values and reloads logind, only where nobody chose: no `lordos.conf`, or an older Settings' file with the short press on shut down and no hold line (its lid values are kept). Leaves alone a file with a hold line or another choice, a link, an administrator's `HandlePowerKey`/`HandlePowerKeyLongPress` in `logind.conf` or another `/etc` drop-in, and lid values Settings can't show. Does nothing without systemd (an image being built: the disk installer writes the file for new installs) or on any other machine. Tested by `server/tests/migration_tablet_power_test.sh`. |
| `009-0.8.8.9-chromium-family` | Google Chrome, Brave or Microsoft Edge already installed (the closed list of `server/src/pkg/browserprefs.c`) get Chromium's first-run defaults, their own bar and the GTK theme, in `initial_preferences` next to their binary ([PACKAGES.md](PACKAGES.md), "Browser defaults"); from 0.8.8.9 the package engine writes them after installing or upgrading one. Runs `/usr/lib/lordos/bin/lord-browser-prefs` (the same C code, a separate root tool built from `browserprefs.c` and the JSON reader only, no arguments): a vendor file is merged (its keys and values stay, LordOS's are added only where absent), one that isn't a JSON object or is a symlink is left alone, a browser that isn't installed gets nothing; always exits 0. Only new profiles get them; home folders are never touched. Tested by `server/tests/migration_chromium_family_test.sh`. |
| `010-0.8.9.6-machines-shutdown-delay` | 0.8.9.6 raises `InhibitDelayMaxSec` in `/usr/lib/systemd/logind.conf.d/lordos-machines.conf` from 30 to 45 s, so a running machine that can't be saved to disk (a graphics card, 3D graphics) has time for the guest's own ACPI shutdown when the computer shuts down or restarts ([VIRTUALIZATION.md](VIRTUALIZATION.md) 6.1). dpkg replaces the drop-in; this reloads logind (`systemctl reload systemd-logind`), so the restart right after the upgrade already gives 45 s. Sessions are kept; an administrator's own value in `/etc` still wins. Does nothing without systemd (an image being built). |
| `011-0.8.9.6-shmem-huge-pages` | 0.8.9.6 gives shared memory transparent huge pages where it asks for them: `/sys/kernel/mm/transparent_hugepage/shmem_enabled` goes from `never` (the kernel's default) to `advise`, so a machine with a shared folder or the transfer folder gets 2 MB pages like one without ([VIRTUALIZATION.md](VIRTUALIZATION.md) 3.7.2). The package's `/usr/lib/tmpfiles.d/lordos-thp.conf` sets it at every boot; this applies it at once. Only from `never`: `always`, `within_size`, `deny`, `force` or `advise` already stay. Only that file. Does nothing without systemd (an image being built) or on a kernel without transparent huge pages. Tested by `server/tests/migration_shmem_huge_test.sh`. |
| `016-0.8.10.1-zram` | 0.8.10.1 turns compressed swap in RAM on by default ([SESSIONS.md](SESSIONS.md), "Memory"): the package Depends on Debian's `systemd-zram-generator` and ships `/usr/lib/systemd/zram-generator.conf.d/50-lordos.conf` (half of the RAM, at most 8 GB, zstd, priority 100 ahead of the swap file). The generator makes `/dev/zram0` at every boot; this runs `systemctl daemon-reload` and starts `dev-zram0.swap` once, so the update needs no restart for it. fstab and the swap file are never touched. Does nothing without systemd (an image being built: the device comes at the first boot), where a zram swap is already active, where zram-tools' `zramswap.service` is enabled, with `systemd.zram=0` on the kernel's command line or where the administrator turned the generator's device off. Never fails. Tested by `server/tests/migration_zram_test.sh`. |
| `017-0.8.10.1-memory-guard` | 0.8.10.1 turns the memory pressure guard on by default ([SESSIONS.md](SESSIONS.md), "Memory pressure guard"; the maintainer's decision of 2026-12-07): writes `/etc/lordos/memory-guard` ("on", root, 0644, through a temporary file and a rename) once, on an update and on every new install. Recorded as done like every migration, so a guard the person turned off later (Settings → General → Memory, the admin action removes the file) stays off on every later update. Anything already at that path (a file, a link, a folder) is left as it is. Never fails. Tested by `server/tests/migration_memguard_test.sh`. |
| `021-0.8.10.6-https-sources` | Debian's package sources from `http://` to `https://`, and Raspberry Pi's (GitHub #637). Only a file that is, whole, what LordOS wrote, only when every list it names answers over HTTPS at that moment, and never when apt has a proxy; the old file is kept in `/var/lib/lordos/sources-http/`. See "Debian's sources over HTTPS" below. Always exits 0. Tested by `server/tests/migration_https_sources_test.sh`. |

**Settings migrations** (each user), in `sdk/settings.js`: `MIGRATIONS` is a list of
`[schema, (settings) => newSettings]` applied in order when the session loads
`~/.config/lordos/settings.json`; the file records the last one in `schema`. 0.8.1 starts recording
it (schema 1, nothing changes). A setting renamed or reshaped in a release gets an entry here, so a
user who skips versions still converges.

Things that only need new files (a new unit, a new default config) ship in the package as usual; a
new unit that must be enabled on upgraded systems needs a migration, since `postinst` only enables
`lord-fand`.

## Debian's sources over HTTPS

(0.8.10.6, in development; GitHub #637.) The signatures decide what is installed, over HTTP or HTTPS. HTTPS adds that nobody on
the network can read which packages a computer downloads.

- **New systems.** The PC ISO, the Raspberry Pi image and the immutable prototype ship `https://deb.debian.org/debian` and
  `https://security.debian.org/debian-security`, and the Raspberry Pi image also `https://archive.raspberrypi.com/debian`
  (`tools/iso/apt-sources.sh`). The PC installer copies the live system, so it installs the same file. An image is still
  built from `$MIRROR`, which is checked by the signatures and may be the builder's own; it never stays in the image.
- **Debian with `install.sh`.** Its sources are the person's own, whatever their address: LordOS doesn't write them. A later
  update changes them only if the whole file happens to be, byte for byte, the three lines LordOS's images wrote (below).
- **Systems installed before.** Migration 021 changes `/etc/apt/sources.list` and, on a Raspberry Pi,
  `/etc/apt/sources.list.d/raspberrypi.list` when the whole file is exactly what LordOS wrote. A mirror, an apt-cacher address, a
  line added, removed or commented, a link or the file of Debian's own installer stays. So does every file when apt has a
  proxy (`apt-config dump`, the environment or `/etc/environment`), which may not pass HTTPS on, or TLS settings of its own
  (`Acquire::https::` `CaInfo`, `CaPath`, `Verify-Peer`, `Verify-Host` or `SslCert`), which only apt follows: the package engine
  uses the system's certificates and could refuse what apt accepts. Each list is first asked for over
  HTTPS with apt's own downloader; if one doesn't answer (no network, a wrong clock, a network that blocks it), the file stays on
  HTTP and goes on working. The kept copy and the new file are written to the disk (`sync`) before the rename: on XFS a power
  cut could otherwise leave the file empty, and with it no updates of Debian's and no error. A migration runs once, so it isn't
  tried again later. To go back, copy the file in `/var/lib/lordos/sources-http/` over the new one.
- By hand, on any system: `sudo sed -i 's#http://deb.debian.org#https://deb.debian.org#; s#http://security.debian.org#https://security.debian.org#' /etc/apt/sources.list`.
- **What reads them** can speak HTTPS: the package engine through `lord-tls` ([PACKAGES.md](PACKAGES.md), "HTTPS"), and apt
  itself, both with `ca-certificates`, which the `lordos` package depends on. Pins name a server and not a scheme, so the
  Raspberry Pi's still match, and apt names its stored lists without the scheme.

### A wrong clock

A certificate is only good between two dates, so with a wrong clock no source can be checked over HTTPS (over HTTP a clock
in the past already failed: the signed lists came "from the future"). A Raspberry Pi has no clock battery, and starts at about
the time it was last on until the network sets it.

- When no source could be verified and the clock may be why (`server/src/pkg/clock.h`), the engine answers `pkg.clockWrong`
  with the time the clock shows, instead of `pkg.noVerifiedSource`: the clock is before the day this LordOS was built, or nothing
  has set it from the network, or a correctly signed list has a date after today. It only chooses the message: nothing is
  accepted because of it, and a source never goes back to HTTP.
- The daily check (`sdk/updates.js`) tries again five minutes later, and if the clock is still wrong says so once, with a button
  to Settings → Date & Time. It goes on trying every hour, so updates come back by themselves once the clock is right. An index with
  a date after the clock's counts as old, so a clock behind the last check doesn't stop the checks.

### Updates that stopped arriving

A network that blocks or intercepts HTTPS answers `pkg.noVerifiedSource` for ever, and one where only some servers answer ends well
with `pkg.updatedWithProblems`: the index is built without the rest and gets today's date. `sdk/updates.js` keeps in
`settings.json` → `updates` the last check in which every source answered (`wholeAt`), the date of an index built without some of them
(`partAt`) and when it was last said (`staleAt`).

- More than seven days since `wholeAt`: one notification with that date and a button to Store → Updates, again every seven days.
- Every check of the session counts, also one asked for by hand (`admin.onAnswer`). An index newer than `wholeAt` whose date isn't
  `partAt` was a whole check of another account or of an earlier version. **Limit:** an index doesn't say
  whether sources were missing, so a check with problems made by another account is taken for a whole one, and this account starts to count again
  from there. With several accounts whose checks take turns, the notice can come late or not at all.
- With no answer at all, the first time only tries again five minutes later: after two weeks off, the network may not be up yet.
- `pkg.busy`, a person who isn't an administrator and a wrong clock (above) don't count, and with the daily check off nothing is said.

### The daily check

LordOS looks for updates once a day and only tells the person. The first time an account starts on an installed system, a notification
says so, and where to turn it off (Store → Updates → Check for updates automatically). With no package list at all the
list is still fetched once with the check off, or the Store would be empty.

## Raspberry Pi firmware packages

Since 0.8.4.1 the repository also carries, **for arm64 only**, the Raspberry Pi bootloader updater
and exactly what its `Depends` need that Debian 13 doesn't have, copied unchanged from Raspberry
Pi's archive (`archive.raspberrypi.com/debian`, trixie, main):

| Package | Why |
|---|---|
| `rpi-eeprom` | the bootloader images (`/usr/lib/firmware/raspberrypi/bootloader-2712/…`) and `rpi-eeprom-update`, used by Settings → Board firmware (`SETTINGS.md`) |
| `raspi-utils`, `raspi-utils-core`, `-dt`, `-eeprom`, `-otp`, `raspinfo`, `libgpiolib0`, `libdtovl0` | `rpi-eeprom` depends on `raspi-utils` (`vcgencmd`, used to read the running bootloader), which depends on these |
| `kms++-utils`, `libkms++0` | `raspinfo` depends on them |

Their recommendations (`flashrom`, `rpieepromab`) are not mirrored: without them a Pi 5 stages the
update for the bootloader to apply at the next boot. Raspberry Pi's whole archive is never added to a
system by LordOS's packages.

- **Pinned and verified.** `tools/release/rpi-mirror.list` names each package, version, architecture
  and SHA-256 (with its licence). `apt-repo.sh build <target> --rpi …` fetches Raspberry Pi's
  `InRelease`, verifies it with `gpgv` against `tools/release/raspberrypi-archive-keyring.pgp` (the
  key from Raspberry Pi's `raspberrypi-archive-keyring` package; the script checks that it holds that
  key alone, `CF8A 1AF5 02A2 AA2D 763B  AE7E 82B1 2992 7FA3 303E`), checks `main/binary-arm64/Packages.gz`
  against it, and takes a file only when its SHA-256 matches both the index and the pinned line.
  Verified files are kept in `~/.local/share/lordos-apt/rpi-cache`, so a pinned version can still be
  published after Raspberry Pi's archive keeps only a newer one (it keeps one version per package).
  (Since 0.8.8.9.) A pinned file missing from the cache is also taken from the published pool
  that `build` syncs first, when its SHA-256 is the pinned one, so the build works on any machine with the key;
  without `gpgv` the script checks Raspberry Pi's `InRelease` with `gpg` in an empty home holding only that key.
  `apt-repo.sh rpi-fetch <target>` only fetches and verifies. A new upstream version is a new line
  in the list, reviewed like code; the pool only grows.
- **Only on arm64.** They live under `pool/rpi/` and only the `binary-arm64` index lists them (most
  are `Architecture: all`, which would otherwise appear on every PC's Store).
- **Licences** (each package's `debian/copyright`, shipped inside it): the scripts and `raspi-utils`
  are BSD-3-Clause; the bootloader images are under Raspberry Pi's binary licence (redistribution in
  unmodified binary form, for use with Raspberry Pi devices, with the notice: the `.deb` is copied
  as is); `kms++` is MPL-2.0, and its source, Raspberry Pi's `kms++` source package of the pinned
  version, is published next to the binaries: https://lordos.org/apt/pool/rpi/source/k/kms++/ (the
  `.dsc`, `.orig.tar.xz` and `.debian.tar.xz`, pinned in `rpi-mirror.list` with architecture `source`
  and checked against Raspberry Pi's signed `Sources` index; not indexed for `apt source`)
  ([COMPLIANCE.md](COMPLIANCE.md)). The same folder, `pool/rpi/source/`, keeps the sources of the
  copyleft Raspberry Pi packages in the Pi image and of the LordOS Raspberry Pi kernel, with two more
  kinds of line ([SOURCE-OFFER.md](SOURCE-OFFER.md)): `source-pool`, a source version Raspberry Pi's
  signed index has dropped but its pool keeps (the `.dsc` by the SHA-256 recorded in the list, the rest by
  the `.dsc`'s checksums), and `tarball`, an upstream tree by https URL and SHA-256, published with
  `tools/rpi/kernel/<name>_<version>/`. The storage reads `+` in a path as a space: links write it `%2B`.
- **Which source wins.** On the LordOS Pi image, which also lists Raspberry Pi's archive with
  priority 990 for these packages (`/etc/apt/preferences.d/raspberrypi`), apt takes the newest
  version among the 990 sources; ours mirrors the same files, so it only matters when a newer version
  is in one of them. No pin is needed for our copy: on a board without Raspberry Pi's archive it is
  the only candidate (priority 500), and our package engine (which follows apt's preferences since
  0.8.5) takes the highest version among equal priorities. A newer `rpi-eeprom` reaches a board through Store → Updates or `apt upgrade` like any
  other package.

## Mirrored apps (catalog)

LordOS offers a curated list of third-party apps (today nine AI apps; three free-of-charge
proprietary apps in a "commercial" section: Google Chrome, Microsoft Edge and Spotify; three open
source apps from other projects in Store → Third-party apps: ArtCraft, VSCodium and Brave Browser;
and, since 0.8.8.6, Tailscale in Store → Remote access)
through the Store with its normal package engine. The list is `apt/catalog.json` in the repository (schema,
update steps and trust rules: `apt/README.md`); the vendors' signing keys are in `apt/keys/`,
LordOS's build recipes in `apt/recipes/`. An app reaches a system in one of two ways:

| Delivery | Apps | How |
|---|---|---|
| **direct** | Claude Code (`claude-code`), Claude Desktop (`claude-desktop`), Visual Studio Code (`code`), Cursor (`cursor`); commercial: Google Chrome (`google-chrome-stable`, amd64 and arm64), Microsoft Edge (`microsoft-edge-stable`, amd64), Spotify (`spotify-client`, amd64); third-party apps (0.8.8.4): VSCodium (`codium`, amd64 and arm64), Brave Browser (`brave-browser`, amd64 and arm64); remote access (0.8.8.6): Tailscale (`tailscale`, amd64 and arm64, suite `trixie`) | the vendor has a signed APT repository: the user's system adds it (a deb822 `.sources` with the key pinned in the catalog) and installs and updates from the vendor. Nothing is copied to lordos.org. |
| **mirror** | `llama.cpp`, `whisper.cpp`, `codex-cli` (built by LordOS); `goose`, `opencode`, `artcraft-launcher` (the vendor's .deb) | no vendor repository: verified on the maintainer's LordOS machine and published in `pool/catalog/` of lordos.org/apt, signed with the LordOS archive key with everything else. |

The flow, on the maintainer's LordOS machine only (like the rest of the repository):

1. `apt/build.sh check` validates the catalog and, for every vendor repository, that its key file
   holds exactly the pinned fingerprint, that `InRelease` verifies with it (`gpgv`, `VALIDSIG` by that
   fingerprint, suite and `Valid-Until`), that `Packages` matches `InRelease`, and that the package
   exists for each architecture (it prints the newest version).
2. `tools/release/apt-repo.sh build <target> --catalog …` runs `apt/build.sh fetch`: every pinned
   download over https, checked against its SHA-256 (and codex-cli against its sigstore signature with
   `cosign`); every vendor .deb checked again for its `Package`, `Version` and `Architecture`; the
   recipes run in `debian:trixie` containers of each architecture (amd64 natively, arm64 under qemu)
   with no network. The results go to `pool/catalog/<letter>/<name>/` and into the `binary-amd64` and
   `binary-arm64` indexes like `pool/main`, then the whole repository is signed as before.
3. Everything verified or built is kept in `~/.local/share/lordos-apt/catalog-cache`: a version that
   disappears upstream can still be published, and a built package is never rebuilt for the same
   version (the pool is append-only; `apt-repo.sh` refuses a different file with a published name).

What LordOS builds, and how:

- **llama.cpp** (the local model runner; `llama-cli -hf <user>/<model>-GGUF` and `llama-server -hf …`
  download models from Hugging Face themselves, over HTTPS with OpenSSL) and **whisper.cpp**: built
  from the upstream source tarball of a pinned tag, portable (`GGML_NATIVE=OFF`, every CPU variant of
  the architecture built as a backend module and the best one loaded at run time), programs in
  `/usr/bin`, libraries in `/usr/lib/<name>` (RUNPATH). llama.cpp also has the Vulkan backend
  (`GGML_VULKAN`) as one more module, `libggml-vulkan.so`, loaded only when a Vulkan device exists;
  `libvulkan1` (the loader, about 0.5 MB) is a dependency and `mesa-vulkan-drivers` a recommendation.
  Checked on 2026-10-27 in `debian:trixie` containers (amd64, and arm64 under qemu), with no GPU: with
  no Vulkan driver `llama-cli --list-devices` lists none and the CPU backends are used; with Mesa's
  software driver (lavapipe) the Vulkan backend loads and, with `GGML_VK_VISIBLE_DEVICES=0`, lists
  `Vulkan0: llvmpipe` (ggml skips CPU-type Vulkan devices unless asked). On real AMD, Intel or NVIDIA
  hardware the GPU is picked by default; that path has not been tested on hardware yet.
  whisper.cpp is CPU only. llama-server's web UI is upstream's CI build of the same commit (a pinned
  input), because the build has no network; whisper.cpp's `talk-llama` example (which clones llama.cpp
  at configure time) is left out. No model is downloaded at build time.
- **codex-cli**: OpenAI's static musl binary as `/usr/bin/codex`, with the Apache-2.0 `LICENSE` and
  `NOTICE`; it recommends `bubblewrap` (Codex's Linux sandbox) and `ripgrep`.

**Vendor maintainer scripts.** LordOS never modifies a vendor package. The package engine runs `dpkg`
with `DEBIAN_FRONTEND=noninteractive` and no terminal, without preseeding debconf, so this is what each
does on installation (read from the packages of 2026-10-26: code 1.143.1, claude-desktop 3.6556.2,
cursor 3.27.14, claude-code 2.1.308, goose 1.56.0, opencode 1.19.4; of 2026-10-27: google-chrome-stable
156.0.8078.47-1, microsoft-edge-stable 156.0.4314.50-1, spotify-client 1:1.2.95.453.g0eeebbed):

| Package | On install, unattended |
|---|---|
| `claude-code` | no maintainer scripts. |
| `code` | debconf `code/add-microsoft-repo` defaults to true and there is no terminal, so it writes `/etc/apt/sources.list.d/vscode.sources` (Signed-By `/usr/share/keyrings/microsoft.gpg`, created with `gpg --dearmor`) **unless** a source file already has `URIs: https://packages.microsoft.com/repos/code`; it writes the keyring in both cases. It also links `/usr/bin/code`, registers `/usr/bin/editor` (priority 0) and, with `code/add-copilot-command` defaulting to true, links `/usr/bin/copilot` to VS Code's Copilot CLI shim (which offers to install Copilot CLI when run). postrm deletes `vscode.sources` and the keyring. |
| `claude-desktop` | writes `/usr/share/keyrings/claude-desktop-archive-keyring.asc` always, and `/etc/apt/sources.list.d/claude-desktop.list` plus `/etc/apt/apt.conf.d/50claude-desktop` (unattended-upgrades origin) **unless** another source already lists `downloads.claude.ai/claude-desktop/apt/stable` (or `/etc/default/claude-desktop` has `CLAUDE_DESKTOP_ADD_REPO=false`). It also writes an unconfined AppArmor `userns` profile when `/etc/apparmor.d/abi/4.0` exists, a GNOME Shell search provider, MIME types and `/usr/bin/ccd`. `chrome-sandbox` is setuid root. It recommends `qemu-system-x86`, `ovmf` and `virtiofsd`. |
| `cursor` | debconf `cursor/add-cursor-repo` defaults to true and it does **not** look for an existing source: it always writes `/etc/apt/sources.list.d/cursor.sources` (Signed-By `/usr/share/keyrings/anysphere.gpg`, created with `gpg --dearmor` if missing). Ships `/etc/apparmor.d/cursor-sandbox` (loaded if AppArmor is active) and `/etc/sysctl.d/50-cursor.conf` (comments only); `chrome-sandbox` setuid root; `/usr/bin/cursor`, `/usr/bin/editor` (priority 0). postrm deletes `cursor.sources` and the keyring. |
| `goose` | no maintainer scripts; `chrome-sandbox` is shipped setuid root. |
| `google-chrome-stable` | always writes `/usr/share/keyrings/google-chrome.gpg` (Google's key EB4C 1BFD … D38B 4796 with its three current signing subkeys). On a new install (no `/etc/default/google-chrome`), or when `google-chrome.sources` already exists, it writes `/etc/apt/sources.list.d/google-chrome.sources` (`URIs: https://dl.google.com/linux/chrome-stable/deb/`, `Architectures:` the machine's, Signed-By that keyring) and `/etc/default/google-chrome` (`repo_add_once="false"`, `repo_reenable_on_distupgrade="true"`); it migrates and removes a legacy `google-chrome.list` and `/etc/apt/trusted.gpg.d/google-chrome.gpg`. The daily `/etc/cron.daily/google-chrome` rewrites the key and, while `google-chrome.sources` exists, the source; it doesn't recreate a removed one. An `/etc/default/google-chrome` with `repo_add_once="false"` and no `google-chrome.sources` stops it from adding one. Also `x-www-browser`/`gnome-www-browser` alternatives (priority 200), icons, `defaults.list`, and an AppArmor profile when `/etc/apparmor.d/abi/4.0` exists. postrm cleans the source, key and defaults file only on purge. |
| `microsoft-edge-stable` | the same scripts as Chrome's: `/usr/share/keyrings/microsoft-edge.gpg` (Microsoft's key BC52 8686 … BE12 29CF, the same as VS Code's), `/etc/apt/sources.list.d/microsoft-edge.sources` (`URIs: https://packages.microsoft.com/repos/edge-stable`, the same index as `repos/edge`; the file carries `Architectures: amd64` twice, which apt accepts), `/etc/default/microsoft-edge`, `/etc/cron.daily/microsoft-edge`; purge-only cleanup. |
| `spotify-client` | copies its key (`spotify-2025-11-21-5384CE82BA52C83A.gpg`, E109 6BCB … BA52 C83A) into `/etc/apt/trusted.gpg.d/` (trusted for every source without Signed-By), and writes `/etc/apt/sources.list.d/spotify.list` (`deb https://repository.spotify.com stable non-free`, no signed-by) unless a `.list` file already names that repository or `spotify.list` exists. It only looks at `.list` files, not `.sources`. Icons and the menu entry through `xdg-icon-resource`/`xdg-desktop-menu`; no postrm. The vendor-documented opt-out is an empty `spotify.list`. |
| `codium` (1.143.17232, read on 2026-11-05) | links `/usr/bin/codium` and registers `/usr/bin/editor` (priority 0). It carries VS Code's script for adding Microsoft's repository, but behind a check that is always false for `codium`, so it adds no source and no key; the `/usr/bin/copilot` link code it also carries only acts for the `code` and `code-insiders` editions. Desktop and MIME databases refreshed. |
| `brave-browser` (1.99.55, read on 2026-11-05) | depends on `brave-keyring`. Its postinst installs icons, `defaults.list` entries, the `x-www-browser`/`gnome-www-browser`/`brave-browser` alternatives (priority 201), an AppArmor profile when `/etc/apparmor.d/abi/4.0` exists, and the `chromemgmt` group only when `/etc/default/brave-browser` asks for it; its Chrome-style source and key writer is cut off by an `exit 0` before it runs (Brave's own comment: "Don't add the Chrome repo"), so it writes no source. |
| `brave-keyring` (1.20) | ships `/usr/share/keyrings/brave-browser-archive-keyring.gpg` (Brave's three release keys: DBF1 A116 … 2003 8257, 47D3 2A74 … 6A73 CD96, B2A3 DCA3 … E4B0 DCA0) and `/etc/sysctl.d/30-brave.conf` (comments only). Its postinst links that keyring into `/etc/apt/trusted.gpg.d/` (trusted for every source) **unless** `/etc/apt/sources.list.d/brave-browser-release.sources` (or `.list`) already uses it as Signed-By, in which case it removes the link; postrm removes the link. |
| `tailscale` (1.104.5, read on 2026-11-08) | depends on `iptables`; recommends `tailscale-archive-keyring` and `iproute2`. Ships `tailscaled.service`, `tailscale-wait-online.service`, `tailscale-online.target` and the conffile `/etc/default/tailscaled` (`PORT="41641"`, `FLAGS=""`). Its postinst is debhelper's standard one: `deb-systemd-helper` enables `tailscaled.service` on a new install (`was-enabled` is true when there is no earlier state) and `deb-systemd-invoke restart` starts it. It writes no source and no key. prerm stops the daemon; postrm masks the unit on remove and, on purge, deletes `/var/lib/tailscale` (the machine's node key and login). |
| `tailscale-archive-keyring` (1.35.181) | ships `/usr/share/keyrings/tailscale-archive-keyring.gpg`, byte for byte the key LordOS pins (2596 A99E … 957F 5868); no maintainer scripts, so nothing is linked into `trusted.gpg.d`. Installed only when recommends are, and unused by LordOS's `lordos-tailscale.sources`. |
| `opencode` | `/usr/bin/ai.opencode.desktop` through update-alternatives; `chrome-sandbox` made setuid only when unprivileged user namespaces don't work; an AppArmor profile copied to `/etc/apparmor.d/ai.opencode.desktop` when AppArmor is enabled. It ships electron-updater's `app-update.yml` (GitHub releases). |

So that the vendor scripts and LordOS's own source agree, a direct app's source should be written
**before** its package is installed, with `Types: deb` and the `URIs` exactly as in the catalog (VS
Code and Claude Desktop then skip their own entry), and for Cursor, which always writes its own, the
system's file should be exactly Cursor's: `/etc/apt/sources.list.d/cursor.sources` with
`Signed-By: /usr/share/keyrings/anysphere.gpg` (the pinned key, dearmored). Two entries for the same
repository with different `Signed-By` make `apt update` fail ("Conflicting values set for option
Signed-By … The list of sources could not be read", checked with Debian 13's apt in a `debian:trixie`
container on 2026-10-26).

That is what `pkg-source-add` does (`server/src/pkg/sources_admin.c`): the Store adds the source before
installing, and an entry with `"files": {"sources": "cursor", "keyring": "anysphere.gpg"}` is written
under the vendor's own names (the key dearmored because the name ends in `.gpg`) instead of
`lordos-<id>.sources` and `lordos-<id>.asc`; `pkg-source-remove` removes the same files. Both names
come only from the root-owned catalog and pass a strict character set (`lordos*` source names are
refused).

The commercial entries, checked in `debian:trixie` containers on 2026-10-27 with Debian 13's apt (source
written as `pkg-source-add` writes it, then `apt-get install`, `apt-get update` and, for Chrome and Edge,
their cron job):

- **Google Chrome** uses `"files": {"sources": "google-chrome", "keyring": "google-chrome.gpg"}` and the
  URL the package itself writes (`dl.google.com/linux/chrome-stable/deb`): the package replaces the
  file with its own text for the same repository and key, and `apt-get update` is clean. With
  `lordos-<id>` names and the documented `linux/chrome/deb` URL the system would keep two sources for
  the same packages (different URLs, so apt doesn't refuse them; both appear in `apt-cache policy`).
- **Microsoft Edge** is the same with `microsoft-edge` / `microsoft-edge.gpg` and `repos/edge-stable`.
- **Brave Browser** (0.8.8.4) uses `"files": {"sources": "brave-browser-release", "keyring":
  "brave-browser-archive-keyring.gpg"}`, the names of Brave's own instructions: the source is the one
  `brave-keyring` looks for, so it doesn't link its keyring into `trusted.gpg.d`, and the keyring is the
  path that package then installs (dpkg replaces the file LordOS wrote, which no package owns, with
  Brave's three keys; the one LordOS pins, DBF1 A116 … 2003 8257, signs the repository today). Checked
  on VM 116 on 2026-11-05 with the engine (`pkg-test run pkg-source-add`, `pkg-update`, `pkg-install
  "codium brave-browser"`): both sources verified, `brave-browser` 1.99.55, `brave-keyring` 1.20 and
  `codium` 1.143.17232 installed, no `trusted.gpg.d` link, nothing else in `sources.list.d`, and the
  next engine update and `apt-get update` clean. **VSCodium** needs no `files`: its package writes no
  source. If Brave starts signing with one of its other two keys, the catalog's key and fingerprint
  change in a reviewed pull request, as for any key rotation.
- **Spotify** has no `files`: its package writes a `.list` whatever `.sources` exist. With LordOS's
  `lordos-spotify.sources` and the package's `spotify.list` apt only warns ("Target Packages … is
  configured multiple times") and `apt-get update` succeeds; with an empty `spotify.list` created
  before the install (Spotify's documented opt-out) there is no warning, but `pkg-source-add` doesn't
  write that file yet. Spotify's key goes into `trusted.gpg.d` in both cases.
- **Steam** (0.8.8.9) can't use `files` the same way: `steam-launcher` owns its source as package
  files (the conffile `steam-stable.list` and `/usr/share/keyrings/steam.gpg`), so dpkg would find LordOS's copies in
  its way. Its entry uses `"files": {"list": "steam-stable.list", "keyring": "steam.gpg", "ownedBy":
  "steam-launcher"}`: `pkg-source-add` writes the `lordos-steam` bootstrap source and key, and the engine removes them
  as soon as `steam-launcher` is installed with its own list (naming the same URL and suite) and its own keyring
  (holding the pinned key), so only Valve's entry remains (`docs/PACKAGES.md`, "A vendor package that owns its own
  source"). Its source also says `"multiarch": ["i386"]`: the client is 32-bit, and Valve's repository serves
  `steam-libs-i386` for i386 (`docs/PACKAGES.md`, "Multiarch"). Its `"with"` also names Debian's
  `mesa-vulkan-drivers:i386`, `libasound2-plugins:i386` and `mesa-vulkan-drivers`, which Valve's library packages only
  recommend (32-bit Vulkan games otherwise run on Lavapipe), and `"keep"` leaves the amd64 driver installed when Steam
  is removed; `apt/build.sh check` finds those three in Debian trixie's signed index. The key LordOS pins is Valve's 2025 repository key
  (`DB23 C56B F0F3 77FD 0297 0A2A 8470 6F31 879D 59CB`, RSA 4096); Valve's `InRelease` is signed with it and with the
  2012 key (`BA18 16EF …`), and the engine needs one valid signature from a pinned key (checked with the real
  `InRelease` of 2026-07-15). Installed on one LordOS system so far, the maintainer's PC (Intel Core i9-10900, AMD Radeon RX 580, Vulkan through RADV, Mesa 25.0.7), with
  0.8.8.9 test builds, where Lost Ark, a Windows game, runs through Proton.

### Remote access: Tailscale (0.8.8.6, #68)

Tailscale is in Store → Remote access (`"section": "remote"`), from its maker's official distribution
only. What was checked on 2026-11-08 (`apt/build.sh check`, on the development machine): Tailscale's
index for both architectures. It hasn't been installed on a LordOS system yet.

RustDesk (#66) was offered in the same section from 0.8.8.6, as its maker's `.deb` mirrored in
LordOS's repository, and is removed from the catalog in 0.8.8.9 (maintainer's
decision, 2026-11-12). LordOS doesn't redistribute it; people who want it can get it from its maker.
It was never published in lordos.org/apt's pool, so no installed system has it from LordOS and no
migration is needed. How it could come back (a direct `.deb` delivery): `ROADMAP.md`, 0.8.8.9.

**Tailscale** (`"delivery": "direct"`, `https://pkgs.tailscale.com/stable/debian`, key
`apt/keys/tailscale.asc`, 2596 A99E AAB3 3821 893C 0A79 458C A832 957F 5868, Tailscale's own
`trixie.gpg`). Its `Release` has a `Codename` (`trixie`) and no `Suite`, like Cursor's, so the
catalog's suite is `trixie` and must change with LordOS's Debian release, in a reviewed pull request.
The package writes no source, so the system keeps `lordos-tailscale.sources` and no `files` entry is
needed. After installing:

- `tailscaled` is running: its postinst enables and starts it (table above). Nothing in LordOS
  starts or stops it.
- There is no LordOS page for Tailscale. Signing in is in Terminal, by an administrator:
  `sudo tailscale up` prints the sign-in address; `sudo tailscale set --operator=$USER` lets that
  user run `tailscale` without `sudo` afterwards.
- **Firewall.** `tailscaled` is a root system service in `system.slice`, not an app: the per-app
  firewall doesn't see its own traffic (WireGuard on UDP 41641, Tailscale's relays over HTTPS), and
  it isn't one of the essential services the Monitor counts (`np_sysc`). The apps' traffic over the
  tailnet is theirs and follows their rules: Tailscale's addresses (100.64.0.0/10 and
  fd7a:115c:a1e0::/48) are local network for LordOS (`np_is_lan4`, `np_is_lan6`), so an app with
  "no local network" can't reach tailnet peers and one with "no internet" can, and incoming
  connections from the tailnet to an app's port are decided like LAN ones. Nothing needs to be added
  to lord-netperm. Not tested yet on a LordOS system.
- **Name resolution.** LordOS uses systemd-resolved; `tailscaled` sets MagicDNS through it on its
  own interface (`tailscale0`), which lord-netd doesn't manage (its VPNs set DNS with `resolvectl`
  on their own interfaces). The network state lists `tailscale0` as a `tun` interface. Not tested yet.

## The Store's banner

Store → Discover opens with a banner LordOS can change between releases. Its source is in the
repository: `apt/featured/featured.json` and `apt/featured/banner.png` (1400 × 340 works; the picture
is drawn with `objectFit: cover` under a shade on the text side). The JSON:

```json
{
  "schema": 1,
  "catalog": "llama.cpp",          // a catalog app id (apt/catalog.json), or "package": "<Debian package>"
  "kicker": { "en": "…", "es": "…", "pt": "…" },
  "title":  { "en": "…", "es": "…", "pt": "…" },
  "text":   { "en": "…", "es": "…", "pt": "…" },
  "colors": ["#1c1638", "#3a2f8a"] // the gradient under the picture
}
```

`tools/release/apt-repo.sh build` checks both (a schema 1 object of at most 64 KB; a PNG of at most
2 MB) and publishes them as `dists/stable/main/featured/Featured` and `…/Banner`, listed in the
signed Release. The package engine (`server/src/pkg/pkg.c`, `featured_valid`/`banner_valid`) fetches
them on each list update only from a source whose signed Release says `Origin: LordOS`, checks their
hashes like every index, parses the JSON and the PNG signature, and writes
`/var/lib/lordos/pkg/featured.json` and `featured.png`; `lord.pkg.featured()` reads them, with no
arguments. Without them the Store shows a skeleton until the first list update, and a catalog app
when the repository publishes no banner. To change it: edit the two files, rebuild and publish the
repository; machines see it at their next list update.

## The Raspberry Pi kernel

The LordOS kernel for the Pi 5 (`linux-image-<version>-lordos-rpi-2712`, from
`tools/rpi/build-kernel.sh`) is **not** in the repository yet: kernel updates on the Pi come with a
new image for now. Its package installs exactly like Raspberry Pi's own (`raspi-firmware`'s hook
copies the newest kernel to `kernel_2712.img`), with no `tryboot` fallback, so a broken kernel would
leave the board unbootable with no way back from the Store. It goes into the repository when the
image boots new kernels through the firmware's `tryboot` first and keeps the previous one as the
fallback. The `lordos` package itself updates on the Pi like anywhere else (arm64).

Since `6.18.57-3+lordos` (0.8.4) each kernel revision is its own release and package
(`linux-image-6.18.57-lordos.3-rpi-2712`), so a new one installs next to the previous one instead of
over it, and the previous one stays bootable from its own folder on `bootfs` (`RASPBERRY.md`,
"Switching kernels on a board"). That is the package side of the repository path; the automatic
`tryboot` first boot is still missing, so the kernel stays out of the repository (staging and live)
for now.

## Release tests

- **0.8.6 (2026-10-30):** 0.8.5 → 0.8.6 with `apt` against `lordos.org/apt-staging` on a live-session
  amd64 VM (no restart is possible there) and on the Raspberry Pi 5 with a restart: no migration ran,
  the settings files are unchanged, and the Pi came back with 0.8.6-beta build 20261030, the first frame
  7.63 s after the kernel, in a release build with signed code. The Store's own package engine and the
  Store → Updates screen were not exercised, and a second reinstall was not run.
- **0.8.5 (2026-10-27):** 0.8.4.1 → 0.8.5 with `apt` on a VMware machine and 0.8.4 → 0.8.5 with `apt`
  on the Raspberry Pi 5, both tested before the release with the same package built as `0.8.5~rc2`,
  then a restart; no migration runs (`/var/lib/lordos/migrations` unchanged from 0.8.4) and the
  settings are kept. The VMware machine was also updated from 0.8.4.1 to the 0.8.5 package with
  LordOS's package engine against `lordos.org/apt-staging` and measured afterwards
  (`results/0.8.5-beta/vmware-fusion/`, [RESULTS.md](RESULTS.md)).
- **0.8.4.1 (2026-10-25):** 0.8.4 → 0.8.4.1 from the Store and with `apt` on VM 120 (no migration,
  nothing kept back) and with `apt` on the Raspberry Pi 5; the Raspberry Pi packages of the new
  `pool/rpi/` resolve on a Pi with only Debian and LordOS sources ([ISO.md](ISO.md), "Release test
  (0.8.4.1 Beta)").
- **0.8.4 (2026-10-25):** 0.8.3 → 0.8.4 from the Store and with `apt` on VM 120, and with `apt` on the
  Raspberry Pi 5: migration 005 only, the two new libraries (`libsrtp2-1`, `libusrsctp2`) installed
  as dependencies, settings byte-identical; `apt-get upgrade` keeps `lordos` back (new
  dependencies). A staging package re-published under the same version was refused by the Store's
  size check while the CDN still served the old file: staging is append-only too, and a re-upload
  needs a CloudFront invalidation of its path ([ISO.md](ISO.md), "Release test (0.8.4 Beta)").

## Tests (2026-10-18)

- **Staging** (`https://lordos.org/apt-staging`, built and signed on the maintainer's LordOS machine with `apt-repo.sh`):
  lordos 0.8.0 (amd64, arm64, from the 0.8.0 release, checked against its signed `SHA256SUMS`) and
  test builds `0.8.1~staging*`.
- **Signatures:** `InRelease` verifies with LordOS's own code (`build/pkg-test pgp
  packaging/keys/lordos-archive-keyring.gpg InRelease`: 1 key, 1 valid signature) and with Debian
  13's `apt` (`sqv`); one changed byte is rejected (`pkg.pgp.badSignature`).
- **apt, VM 120 (0.8.0 installed from the ISO, user logged in):** the 0.8.0 one-time step, then
  `apt install lordos`: 0.8.0 → 0.8.1~staging in 29 s with the session open; migration 001
  applied; `lordos`, `lord-netperm`, `lord-fand` active; `settings.json` byte for byte the same;
  `/run/reboot-required.pkgs` = `lordos`; after the restart the login screen came back with the new
  version. That run found the `PermitRootLogin no` lock-out (the VM is administered as root with a
  key), which migration 002 now prevents.
- **`install.sh` on an installed LordOS** (VM 120 back at 0.8.0, session running): with the
  staging package (`--deb`) it upgraded in place to 0.8.1~staging5, kept `session.conf`, the users,
  groups and settings, ran migrations 001 and 002, and reported "LordOS is running and was upgraded
  in place"; running it again reinstalls the same version and changes nothing else.
- **Store → Updates, VM 120 at 0.8.1~staging5,** the repository as a `file:` source (the same
  signed tree as staging): Check for updates verified LordOS's `InRelease` with our own code
  (73,103 packages from 4 sources), showed "LordOS 0.8.1~staging6 is available" with its notes and
  liblzma5 under Debian updates; Update showed the plan (1 to update, 6.0 MB) and installed it with
  progress; "Restart required" appeared; after the restart the session came back on staging6 with
  the user's settings (and `schema: 1` recorded). **Daily check:** with the lists aged two days,
  five minutes after login the session ran `pkg-update` on its own and showed "1 update is
  available" once (`updates.notified` recorded in `settings.json`). **Second upgrade:** a build with a third
  migration ran only that one (`old version: 0.8.1~staging3`); `apt install --reinstall lordos` and
  running `/usr/lib/lordos/migrate` again applied nothing.
- **Raspberry Pi 5 (arm64, lordos 0.8.0):** `apt-get update` against a copy of staging in a
  temporary `Dir::State::Lists` (nothing on the board changed; removed afterwards): signature good,
  `binary-arm64/Packages` read, `lordos 0.8.0 arm64` listed with the right `Filename` and SHA-256.
- `make -C server test` (21 suites passed, 5 skipped for missing tools; `pkg-test` 83/83 with the
  release-notes reader and pre-release version order), `node tools/i18n-check.mjs`, the brand
  check and `shellcheck` on every new script.
- **Not yet:** the CDN change above, so `https://lordos.org/apt-staging` is uploaded and signed but
  `InRelease` still answers 404 (the router) and http 301; `apt-repo.sh verify staging` passes
  only after `tools/web/cdn-apt-behaviors.sh` is run by the account administrator. (Done since: the 0.8.2
  release test updated a 0.8.1 system from `https://lordos.org/apt`, `ISO.md`.)
