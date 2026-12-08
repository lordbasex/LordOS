# LordBridge (separate project): Windows, games and Android apps on LordOS

LordBridge lives in its own repository (`LordBridge/`, outside this tree). It detects what a program is, prepares an
isolated place for it, and launches it with the right engine: Wine for Windows programs, Proton (through umu-run) for
Windows games, and LordOS's own unprivileged Android container for Android apps. Engine versions sit side by side and
switch like `nvm` (`lordos-bridge runtime use wine 9.0`, a per-app pin). macOS apps are research only.

Status (2026-12-07): stage 0 (`lordos-bridge detect`, `doctor`, the runtime layout) is done. Android comes first (the
maintainer's order, 2026-12-06) and is **in development, not in a release** (the latest release is 0.8.10.1-beta);
the Windows stages follow. Nothing in a LordOS release depends on LordBridge yet.

## Android (in development)

Direction approved on 2026-12-06, replacing the 2026-11-22/24 decision that left Android containers out of LordOS
(and Waydroid's root LXC container, the earlier plan for phase 4):

- **`lord-droid`**, LordOS's own launcher, started only through closed `admin.c` actions, runs Android in an
  **unprivileged user-namespace container** (a subordinate uid range, the scope `lordos-android-<uid>.scope`, seccomp,
  bounded capabilities, a device filter); network through `pasta` with one firewall row. Not Waydroid's privileged
  container, not a Machines VM. x86-64 PCs first.
- **Our own image, `lordos-android`** (LineageOS 23.2, Android 16). So far only TEST images (test keys, labelled "not
  for release"), tried on the build host and test VMs: each Android app opens as its own LordOS window with LordOS's
  frames, resizes, and copy and paste work both ways. A release build signed with our own keys and its package are
  still to do.
- **Done on a LordOS branch, not released:** Android apps in a launcher category and a Store section of their own,
  icons in LordOS's shape with a green A (re-encoded through lord-media), a loading window while Android starts.
- **Approved on 2026-12-07, not yet written in LordOS** (each is recorded in `AGENTS.md` when it is written): the
  hooks X1–X30 and N2–N12 (admin.c verbs, `lord.android.*`, the sandboxed `lord-droidd`, a dedicated Wayland security
  context, `fsops_protected` entries), Settings → Android, apps from F-Droid and other F-Droid-format repositories such
  as IzzyOnDroid (signed indexes, sandboxed parser), files between LordOS and Android through `~/Android` and drops on
  Android windows (S1–S7), and the lifecycle (started on demand, frozen when idle, stopped after 10 minutes, a per-app
  background exception, shown in the menu bar and Monitor, stopped at logout).
- **Prototype:** the camera lent through a proxy that LordOS's permissions control; sensors.
- **Google Play** is installed only on the person's decision, from its publisher; LordOS never hosts or ships it.

Nothing of this is available to users yet, and nothing has been tried on real hardware. The stages, hook tables and
estimates are in LordBridge's `docs/PHASES.md`; LordOS's side is the row "Android apps" in `docs/ROADMAP.md`.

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
| Android | X1–X30, N2–N12, S1–S7 (see "Android" above) | **approved 2026-12-07**, being written |

Until the Windows ones are approved, those stages run only from a terminal, like any user program.

## Phases (LordBridge's docs/PHASES.md)

Android first: A0 spike (done: the unprivileged container boots Android) · A1 Android MVP (in progress) · A3 devices
and privacy (camera, mic, location, sensors; prototype) · A5 our own image (TEST builds). Then Windows: Wine, versions
side by side, Proton for games outside Steam; later ARM64 with FEX/Box64 and macOS (research; GUI apps a no-go).

PlayOnLinux is not used (unmaintained); its install-recipe idea comes back as LordBridge's own recipes.
