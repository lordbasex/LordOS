# LordBridge (separate project): Windows, games and Android apps on LordOS

LordBridge lives in its own repository (`LordBridge/`, outside this tree). It detects what a program is, prepares an
isolated place for it, and launches it with the right engine: Wine for Windows programs, Proton (through umu-run) for
Windows games, and LordOS's own unprivileged Android container for Android apps. Engine versions sit side by side and
switch like `nvm` (`lordos-bridge runtime use wine 9.0`, a per-app pin). macOS apps are research only.

Status (after 0.8.10.4, December 2026): stage 0 (`lordos-bridge detect`, `doctor`, the runtime layout) is done, and LordOS's side of
Android's first stage is in LordOS 0.8.10.3 and later (x86-64 PCs). Its two packages, `lordos-android-image` 17.0+b26 and
`lordos-bridge-android` 0.0.5, are in LordOS's APT repository, published apart from any LordOS version, so Settings → Android
offers the switch. The Windows stages follow.
Nothing in LordOS needs LordBridge until the person turns on Android apps.

## Android (beta, for LordOS 0.8.10.3 and later)

**Its network, and saying when there is none.** Android's network is `pasta`, under Debian's own AppArmor profile where that is loaded
(since 0.0.5; before, that profile stopped it and Android had no network). In development, with `lordos-bridge-android` 0.0.6:
`lord-droid` writes `net=on`, `starting` or `off` in its state file, `lord.android.state().net` gives exactly one of those words or
`""`, and `off` is told once per start with what to do (`sdk/androidsysmodel.js` `netNotice`, `netRow`). `off` means that Android's
own network process ended, not that the internet doesn't answer: a computer without a default route, or a firewall rule for
`lordos:android`, isn't told as a fault; Settings → Android's "Network" row names it.

Direction approved on 2026-12-06, replacing the 2026-11-22/24 decision that left Android containers out of LordOS
(and Waydroid's root LXC container, the earlier plan for phase 4):

- **`lord-droid`** (package `lordos-bridge-android`), LordOS's own launcher, started only through closed `admin.c`
  actions, runs Android in an **unprivileged user-namespace container** (a subordinate uid range, its own unit,
  seccomp, bounded capabilities, a device filter); network through `pasta` with one firewall row. Not Waydroid's
  privileged container, not a Machines VM. x86-64 PCs only for now.
- **Our own image** (package `lordos-android-image`, [ANDROID-IMAGE-PACKAGE.md](ANDROID-IMAGE-PACKAGE.md); Android 17,
  from LineageOS 24.0): each Android app opens as its own LordOS window with LordOS's frames, resizes, and copy and
  paste work both ways.
- **In LordOS:** Settings → Android, Android apps in a launcher category and a Store section of their own (F-Droid,
  IzzyOnDroid and vendors' own servers), icons in LordOS's shape with a green A (re-encoded through lord-media), files
  through `~/Android`, drops and Share, microG as an option that is off by default, and the lifecycle (started on demand,
  frozen when idle, stopped after 10 minutes, a per-app background exception, shown in the menu bar, stopped at logout).
  Each hook is recorded in `AGENTS.md`.
- **In development, not in a release: the folders apps save in are the person's.** Android's Download, Pictures, DCIM, Movies,
  Music, Documents and Recordings are the folders of those names in `~/Android`, one set of files (LordBridge's docs/ANDROID.md
  §7.1). The person's switch, on by default, is root's record (`android-volume on|off`, `.<uid>.volume-off`; `android-start` reads it
  and never takes it as an argument), and only a `lord-droid` with `volume` in its `lord-droid-caps:` line gets `--volume`; `lord.android.state().volume` says `on`, `moving <percent>` or `off <why>`, `volumeSupported` whether it
  can, `volumeWanted` the switch. Files keeps those seven folders in place while Android runs (`fsops_set_pinned`). Files added from LordOS show in Android's
  galleries only after its next start.
- **Prototype, not in a release:** the camera lent through a proxy that LordOS's permissions control; sensors.
- **Google Play** is installed only on the person's decision, from its publisher; LordOS never hosts or ships it.

How to turn it on, its sizes and its limits: [ANDROID-IMAGE-PACKAGE.md](ANDROID-IMAGE-PACKAGE.md), "Status". Every check so
far was on virtual machines without a graphics card: on real hardware only the graphics
card was tried, once, on an AMD Radeon RX 580 (in development, [ANDROID-GPU.md](ANDROID-GPU.md)). The stages, hook tables and estimates are in
LordBridge's `docs/PHASES.md`; what is left on LordOS's side is the row "Android apps" in `docs/ROADMAP.md`.

## What LordOS already gives it

- **Xwayland on demand** (docs/WAYLAND.md): Wine draws through it today; WM_CLASS matching puts each program on the
  Dock.
- **Per-app scopes and the firewall's per-app rows** (docs/FIREWALL.md): a Windows program launched in its own scope
  gets its own firewall row: allow, ask or block the network per Windows app.
- **Session restore, Search, Dock** treat any program with a `.desktop` as a Linux app: LordBridge writes one per app.
- **Steam** already runs on LordOS; its own Proton games need nothing from LordBridge.
- On the maintainer's machine (`lordos-bridge doctor`): Xwayland, RADV Vulkan, i386 libraries, Steam, the
  `binder_linux` module (Android), user namespaces and Landlock are there; wine and umu-run are not. Android needs
  neither Waydroid nor LXC.

## What it would need from LordOS (each one a reviewed exception, AGENTS.md)

| Phase | Need | Kind |
|---|---|---|
| 1 · Wine | `lord.bridge.*` in lord-server: run `/usr/lib/lordos/bin/lordbridge` with fixed verbs (detect an fd, run/stop an app id, list runtimes), arguments checked in C, no shell; the Manager is a LordOS app | new JS→program exception |
| 1 · Wine | Debian's `wine` from the Store (no new code) | package |
| 2 · Versions | a signed catalog of engine builds (SHA-256 each) and a sandboxed downloader into the home folder | new network path |
| Android | X1–X30, N2–N12, S1–S7 (see "Android" above) | **approved 2026-12-07**; in LordOS since 0.8.10.3 what the section above lists |

Until the Windows ones are approved, those stages run only from a terminal, like any user program.

## Phases (LordBridge's docs/PHASES.md)

Android first: A0 spike (done: the unprivileged container boots Android) · A1 Android MVP (in LordOS 0.8.10.3) · A3 devices
and privacy (camera, mic, location, sensors; prototype) · A5 our own image (in LordOS 0.8.10.3). Then Windows: Wine, versions
side by side, Proton for games outside Steam; later ARM64 with FEX/Box64 and macOS (research; GUI apps a no-go).

PlayOnLinux is not used (unmaintained); its install-recipe idea comes back as LordBridge's own recipes.
