# LordOS roadmap

Every milestone is verified on the `lordos-dev` VM (see `VM-SETUP.md`) with real
screenshots (QEMU `screendump`) and documented.

## M1 — Minimal display server ✅ (2026-10-15)

- [x] Our own modesetting with DRM ioctls (no libdrm), double buffering + page flip.
- [x] Our own input from evdev (no libinput): keyboard, relative mouse, absolute tablet, `EVIOCGRAB`.
- [x] Our own 2D rasterizer: alpha, antialiased rounded rectangles, shadows.
- [x] Test scene: wallpaper, menu bar, dock with magnification, draggable window, cursor.
- [x] Measured: 1280×800, full CPU render ≈ 13 ms/frame on the VM.

## M2 — UI engine with React ✅ (2026-10-15)

- [x] QuickJS 2025-04-26 vendored in `third_party/quickjs`, embedded in `lord-server`.
- [x] Native node tree (`View`, `Text`, `Image`) + styles (a CSS subset, see `themes/README.md`).
- [x] Our own flexbox layout (`server/src/ui/layout.c`).
- [x] Text with `stb_truetype` and the Inter font (OFL); PNG/JPEG images with `stb_image`.
- [x] React 18 renderer (`runtime/`, `react-reconciler` 0.29) that creates and updates native nodes.
- [x] Mouse events with bubbling (enter/leave/click), keyboard, timers, `requestAnimationFrame`.
- [x] "Flow" theme: menu bar with blur, dock with magnification and tooltip, draggable
      windows with traffic lights, Files/Settings/About apps, light/dark mode and live accents.
- [x] Cached shadows, reduced-resolution blur, damage tracking.

Measured on the VM (1280×800, CPU, no GPU):

| Situation | Render |
|---|---|
| First frame (full screen) | ~65 ms |
| Menu hover | 0.3–0.6 ms |
| Dock hover with magnification | 2–4 ms |
| Window drag | ~5 ms |
| Total server RAM (with React theme) | ~24 MB |
| Theme load (126 KB, React included) | ~28 ms |

Left for later: per-corner radii, `transform: scale`, text
input (keyboard → characters per layout), copying only the damaged region to the back buffer.

## M3 — SDK, apps as packages and swappable themes ✅ (2026-10-15)

- [x] Security: `lord-server` drops root after opening the display/input; it runs as the user with
      only `CAP_SYS_TTY_CONFIG` (verified in `/proc/<pid>/status`).
- [x] Native APIs: `lord.fs` (read-only, confined to `$HOME`), `lord.system` (/proc),
      `lord.settings` (`~/.config/lordos/settings.json`), `lord.themes`, `lord.quit`.
- [x] Input: right click, wheel, double click; keyboard with `latam` and `us` layouts,
      accents with dead keys, keypad.
- [x] `@lordos/sdk` (`sdk/`): window manager, persistent settings, token contract
      (`ThemeProvider`/`useTheme`), `TextInput`, `ScrollView`, controls, system hooks.
- [x] Apps as packages (`apps/<id>/manifest.json`): Files (real FS), Settings, About
      (real data), Calculator, Terminal (M4 notice).
- [x] "Flow" theme: app launcher with search, Control Center (live CPU/RAM),
      drop-down menus, context menu, 4 wallpapers of our own.
- [x] "Classic" theme as a template (taskbar + start menu, a single file).
- [x] Live theme switching from Settings, persistent, with protection against broken themes.

Measured on the VM: server RAM 24–26 MB with Flow, 11 MB with Classic; theme
switch ~30 ms + first frame ~60 ms.

Left over from M3 and moved to later: volume and brightness (no audio or backlight on the VM),
real per-app isolation by permissions, a development environment in the development machine's browser.

## M4 — Native terminal ✅ (2026-10-15)

Moved ahead of Wayland at the project's request: the LordOS terminal is our own, not a Linux
app. Full details, shortcuts and the parity table with popular terminal emulators in `TERMINAL.md`.

- [x] C engine (`server/src/term/`): xterm-256color emulator (VT500 parser, direct color,
      alternate screen, mouse, bracketed paste, synchronized output), scrollback with
      reflow, unprivileged PTY, drawing with per-row damage, hand-drawn boxes/blocks/powerline.
- [x] OSC 1337 extensions: inline images (`imgcat`), badges, marks, bash
      integration (OSC 133/7), Sixel, OSC 8 hyperlinks, OSC 52, OSC 9 notifications.
- [x] React app: tabs, split panes, profiles with 16 color schemes, transparency and
      blur, regex search, toolbelt, status bar, hotkey window (F12),
      copy mode, Instant Replay, triggers, automatic profile switching, saved
      arrangements, undo close, composer, autocomplete, command and paste history.
- [x] Platform: several windows per app, dynamic title, app menus in the theme's
      bar, confirmation on close, arguments when opening apps, window resizing,
      `<Terminal>` component, session clipboard, `Stepper` and `Slider`.

- [x] Parity with popular terminal emulators completed: font choice and "non-ASCII" font,
      ligatures (our own GSUB engine, `server/src/ui/otf.c`), color emoji (CBDT), combining
      characters and graphemes (mode 2027), zsh and fish integration, configurable shortcuts and
      keys, profile switching by user@host, highlight/mark/title triggers,
      sessions that survive a server restart (holders, `term/hold.c`),
      `tmux -CC` with native tabs and panes, and **profile import from other terminal emulators**
      (JSON, `.itermcolors`, XML and binary plist).

Measured on the VM: `seq 1 1000000` in 2.1 s with transparency; server RAM ~39 MB with
3 terminals, ~43 MB with 6 sessions + 3 tmux panes + emoji; ~2.2 MB per holder.
What is left out (background image, COLR/SVG emoji, GPOS) is in `TERMINAL.md`.

## M5 — Language and region (system-wide) ✅ (2026-10-15)

Details in `LANGUAGES.md`. It comes before Wayland so GTK/Qt apps receive the same language.

- [x] Per-user system region (`~/.config/locale.conf`) inherited by the session and the
      shells; Debian messages (gettext) in the chosen language (verified with `ls`, `date`, `printf`).
- [x] Interface: catalogs per namespace (`assets/locales/<language>/*.json`), `t()`/`useLocale()`,
      plurals (our own CLDR rules), dates and numbers per region; live switching without losing
      windows or terminals; English fallback. 391 keys.
- [x] Spanish, English and Portuguese complete; `tools/i18n-check.mjs` and `tools/i18n-pack.mjs`;
      test French pack installed from Settings.
- [x] Language packs: LordOS catalogs (user, no root) + glibc region + the language's Debian
      packages (manpages, hunspell, aspell, hyphen, mythes, fonts for the script).
- [x] Keyboard with libxkbcommon + xkb-data: every layout and variant, up to 4 at
      once, dead keys and compose.
- [x] System time zone and region from Settings.
- [x] Minimal privileged helper (`server/src/admin.c`) with closed actions, approved.

## M5b — Complex scripts ✅ (2026-10-15)

Details in `LANGUAGES.md` → "Complex scripts". No HarfBuzz, fribidi, ICU, ibus or fcitx.

- [x] Full Unicode bidi (UAX #9): 91,707/91,707 cases of `BidiCharacterTest.txt`.
- [x] Arabic contextual forms, ligatures, marks, cursive (nastaliq), Indic shaper
      (9 scripts) and Thai/Lao: 217/217 sentences identical to HarfBuzz.
- [x] Per-script font fallback in the interface and the terminal (Noto; CJK by language).
- [x] Line breaking for Chinese and Japanese.
- [x] Mirrored interface for RTL languages (`direction` as in CSS, `textAlign` start/end),
      tested in Arabic with both themes.
- [x] Input methods: Korean (hangul), Japanese (romaji → kana + SKK, phrase
      conversion with segments), Chinese (pinyin with abbreviations); in the terminal and in text fields.
- [x] Terminal: Arabic and Hebrew in visual order and shaped complex scripts (per-profile option).
- [x] Khmer and Myanmar shapers and the Universal Shaping Engine (Tibetan, Sinhala, Balinese,
      Javanese, Mongolian and ~80 more scripts): with the above, 409/409 sentences identical to HarfBuzz
      (2026-10-16).
- [x] Thai word-based line breaking with the libthai-data dictionary and our own
      reader (identical to libthai on 705/705 test paragraphs); Khmer and Myanmar by syllable (2026-10-16).
- [ ] Pending: Lao by words, vowel constraints with ◌, Japanese with frequencies.

## M6 — Linux app compatibility (Wayland) ✅ (2026-10-16)

Details in `WAYLAND.md`.

- [x] `libwayland-server` + `wl_compositor`, `wl_shm`, `wl_subcompositor`, `xdg_shell`
      (windows and popups), `wl_seat` (pointer and XKB keyboard), `wl_output`.
- [x] GTK4 (own frame) and Qt6 (theme frame) app windows inside both themes:
      title, focus, move, resize, maximize, minimize, close, Dock.
- [x] Clipboard shared with LordOS in both directions, `xdg-decoration`.
- [ ] Launching `.desktop` apps from the app launcher (needs an approved exception to "the server
      doesn't execute commands"), `linux-dmabuf`, app cursors, drag and drop,
      `text-input`, Xwayland. (Later: the launcher in M7, `linux-dmabuf` with the GPU path, app
      cursors and `cursor-shape-v1` in M8, Xwayland in 0.8.3; drag and drop and `text-input` are
      still missing.)

## M7 — Apps, packages and system services ✅ (2026-10-16)

Defined with the user on 2026-10-16: our own store (Debian apps and native LordOS apps),
our own installer, and network, VPN, sound and clipboard with our own interface.

- [x] Launcher for installed Linux apps (`.desktop`) in the app launcher, the start menu and the
      Dock, with the approved `lord.apps.launch(id)` exception (`WAYLAND.md`, "The launcher").
- [x] Installable native `.lpk` apps (no root), with React and the SDK shared with the theme,
      `<Image pixels>` and `loadWasm` (`NATIVE-APPS.md`); example `examples/apps/fractal`. Since 0.8.10 only
      LordOS-signed packages install; apps from other authors are an item under "Before 1.0".
- [x] Our own WebAssembly interpreter and the `WebAssembly` global (`WASM.md`): 26,290/26,290
      assertions of the official wg-2.0 suite; 3–5× faster than the same code in JS.
- [x] Our own Debian package engine (`PACKAGES.md`): our own OpenPGP (RSA/Ed25519), xz, HTTP and
      resolver, `dpkg` at the end; plans identical to apt in 12 cases; orphans.
- [x] Store: Debian apps by category (AppStream), search, plan before installing or
      removing, updates, local `.deb` and `.lpk`.
- [x] App launcher and start menu with categories (freedesktop), AppStream icons for apps
      that only ship SVG.
- [x] Settings grouped as in TangoOS (search, user, General, Network, Sound,
      Updates…).
- [x] Clipboard: images between Linux apps that survive the source app, history (❖V).
- [x] Sound on PipeWire with our own client (`SOUND.md`): Control Center and Settings.
- [x] Our own networking (netlink, DHCP, Wi-Fi with wpa_supplicant) and VPN (WireGuard over our own netlink,
      OpenVPN) in Settings → Network (`NETWORK.md`).
- [x] React 19.3.1 (`react-reconciler` 0.34): adapted renderer (`runtime/index.js`), tested with
      both themes, live theme switching, installed apps (.lpk) and Linux apps. lord-server: 34 MB RSS.
- [x] Files (`FILES.md`): tabs, four views, freedesktop
      Trash, Quick Preview, Get Info, background copy/move (`fsops.c`),
      drag and drop, tags, search, mounted disks and «Open With» (`launchWith`).
- [ ] Left over from M7: OpenConnect and IPsec (strongSwan), WPA3/Enterprise, real per-app
      permissions (done in M8, `PRIVACY.md`), a signed LordOS app repository. (OpenConnect and IPsec/IKEv2
      came in M9, `NETWORK.md`; WPA-Enterprise is still missing.)
- [x] `flexWrap` in our own layout engine (`layout.c`).
- [x] Notes: sticky notes on the desktop (widgets), markdown with reading view and index, images,
      attachments and emoji, saved automatically in `~/Notes` (`NOTES.md`).

## M8 — Session and system

- [x] Our own session: `lord-sessiond` with a login screen, lock (❖L), fast user
  switching, parallel sessions and Settings → Users (`SESSIONS.md`).
- [x] Remote desktop on the LAN from the browser (port 5673, off by default;
  `REMOTE.md`). Audio came with WebRTC in 0.8.4 (Opus; see "Remote desktop over WebRTC" below).
- [x] Privacy and signing of `.lpk` apps (`PRIVACY.md`, `SIGNING.md`):
  - [x] Our own sandbox (`server/src/sec/sandbox.c`): Landlock (ABI≤6), seccomp-bpf (allow
    list), no network without permission, `no_new_privs`, dropped capabilities and per-app cgroup v2;
    tested on the VM (`build/sandbox-test`, 7/7). No bubblewrap/flatpak/firejail.
  - [x] per-app permissions: prompts drawn by the system, decisions stored where
    the app can't write (`permisos.json`), Settings → Privacy and the green/orange
    camera/microphone dots in both themes.
  - [x] Our own Ed25519 signing (SHA-256/Ed25519, verify and sign), `contenido.json` with hashes,
    trust levels, signed catalog with revocation, and «Modified by you» / «Restore
    original» / «Share my version». Tests `build/sign-test` (55/55, RFC 8032 + NIST) and
    `build/pkgstate-test` (11/11).
  - [x] `tools/lpk.mjs`: `keygen`, signing when packaging, `sign`, `verify` and `catalog`.
  - [x] Each `.lpk` as an isolated process (`lord-server --app <id>`): a Wayland client with the
    theme's frame, in the Dock and the remote desktop; a broker that checks every `lord.*`; system
    prompts requested by the app. The malicious app (`tests/lpk-evil`) fails at everything at
    run time; the legitimate one (`tests/lpk-legit`) works after consent.
  - [x] Per-session delegated cgroup (`Delegate=yes`, `lord-sessiond` in the `supervisor` leaf):
    `app-lordos-lpk-<id>.scope` and `app-lordos-<id>.scope` (Linux apps) under
    `lordos-session-<uid>`; tested with fast user switching and remote desktop.
  - [x] `sandbox_apply_helper` hardened for lord-media and lord-doc (no sockets or exec, threads
    only, TSYNC, folders by fd, ioctl by class, our own kcmp): `sandbox-test helper` 17/17.
  - [x] Graphical powerbox (a dialog drawn by `lord-server` that hands over only the fd), the
    camera as a read-only frame ring and the microphone stream for the app, live
    tokens/language/RTL and menus for the isolated app (`PRIVACY.md`).
- [x] **Per-app firewall**, steps 1 to 4 (`FIREWALL.md`), tested on VM 122:
  - [x] rule store, precedence, `dnsmap` and JSON (`server/src/fw`, step 1);
  - [x] `lord-netperm`, the root service that enforces the rules with cgroup BPF (connect, sendmsg,
    bind, sock_create) in the sessions' subtree, with our own loader (no libbpf), rules
    compiled to LPM/hash maps (`build/npcompile-test`: 480,000 connections against `fw_decide`,
    0 differences) and names only from the system resolver (systemd-resolved monitor);
  - [x] kernel test `tests/netperm_integration.sh` 18/18: deny/allow, "only
    example.com", LAN only, no incoming, no network, off;
  - [x] Monitor: the Rule column is a per-app switch (`lord.fw.setAppRule`, enforced in the
    kernel) with allowed/denied counters (`MONITOR.md`, "Phase 2"); Settings → Privacy: mode,
    Trusted apps and Restricted apps;
  - [x] non-network restrictions (camera, microphone, screen, USB, files, clipboard, Bluetooth,
    notifications) enforced for LordOS apps in the broker, `js_media.c` and `sdk/notify.js`, with
    live revocation (`FIREWALL.md`, "Non-network restrictions"); Linux apps: network only (later
    also devices, files and notifications, `FIREWALL.md`, "Linux apps");
  - [x] root-owned scopes: `lord-sessiond` places every app process and a Linux app can't move
    itself to another cgroup (VM 122). Then still open, closed since: `systemd-run --user --scope`
    (PID 1 moves it into `user@<uid>.service`; `lord-netperm` now holds it to the per-user union and
    device-restricted apps get their own view, `FIREWALL.md`, «Escape via `systemd-run --user`»).
  - [ ] "ask" mode (designed). (Per-destination switches: done in 0.8.2, `MONITOR.md`.)
- [x] **Monitor** app, phase 1 (`MONITOR.md`), tested on VM 123:
  - [x] Overview, CPU, Memory, Network, Disks and Processes tabs with the look of TangoOS's
    Monitor;
  - [x] metrics read by `lord-server` in its own thread, at 4 Hz and only while the app is open
    (closed, it costs nothing);
  - [x] per-app connections with sock_diag, from process to app through the `.desktop` files;
  - [x] our own vector map with zoom and arcs, in the style of a per-app network monitor;
  - [x] country by IP with our own MaxMind DB reader and DB-IP Lite (CC BY 4.0), no network;
  - [x] item in Settings → Privacy.
  - [x] Phase 2, firewall: see "Per-app firewall" above.
  - [ ] Phase 2, the rest: connection alerts ("ask"), camera and microphone in use (`monitor.deviceUsers()`)
    and usage alerts. (Host names from the system resolver, without reverse DNS, and the traffic
    history: done in 0.8.2, `MONITOR.md`.)
- [ ] VT switching. (GPU sessions: done, `lord-sessiond` lends the card to the visible session,
  `SESSIONS.md`; multiple monitors: done in M9, `DISPLAYS.md`.)
- [ ] A native browser. (The text editor and the image viewer are done: `EDITOR.md`, Photos in
  `MEDIA.md`.)
- [x] Installable image based on minimal Debian 13, with LordOS as `.deb` packages: the live ISO
  with its installer (`ISO.md`), and since 0.8.1 updates from the signed APT repository (`UPDATES.md`).
- [ ] **ARM64 / Raspberry Pi 5 as an official platform** (`RASPBERRY.md`):
  - [x] Portability audit of `server/` for aarch64: unsigned char, 16K pages,
    arm64 seccomp, alignment and `ARCH` in the Makefile (no `-march=native`).
  - [x] Optional per-architecture NEON in `canvas.c` (blit and masks), bit-identical to C
    (`build/canvas-test`); `STBI_NEON`.
  - [x] Separate display and GPU (vc4 + v3d):
    - the card with connectors (`drmcard.h`), in lord-server and lord-sessiond;
    - `IN_FORMATS` of the primary plane and direct scanout only with accepted modifiers;
    - the EGL render node in the dmabuf feedback.
  - [x] `tools/rpi/build-img.sh`: `lordos-<version>-rpi5-arm64.img.xz` for Raspberry Pi Imager:
    - Debian 13 arm64 with the Raspberry Pi kernel and firmware;
    - the same `.deb` as the ISO;
    - the partition grows by itself;
    - first boot with `lordos-user.txt`/`userconf.txt` (login screen) or setup
      mode.
  - [x] LordOS build of the Raspberry Pi kernel with Landlock (`tools/rpi/build-kernel.sh`,
    `6.18.57-lordos-rpi-2712`), pinned over the archive kernel.
  - [x] Switch files on the boot partition: `ssh`, `remote-desktop`, Wi-Fi in `lordos-user.txt`;
    `tools/rpi/verify-board.sh` after flashing.
  - [x] Run `build-img.sh` and test on the 16 GB Pi 5 (test list in `RASPBERRY.md`; the image is
    a release file since 0.8.0; results in `RASPBERRY.md` and the release tests in `ISO.md`).
  - [x] (0.8.7, `WALLPAPERS.md`) Hardware video on the Pi 5 (HEVC via V4L2 stateless; H.264 in software) in
    `lord-media`.
  - [ ] A «create user» step on the login screen, instead of setup mode.

## M9 — Documents and printing ✅ (2026-10-17)

Details in `DOCUMENTS.md` and `PRINTING.md`. Tested on VM 116 with screenshots (`archives-*`, `pdf-*`, `print-*`, `fonts-*` and related `.png` files).

- [x] **`lord-doc`, the sandboxed helper:**
  - it is the only binary with Poppler (glib interface) and libarchive;
  - it is launched on demand with a fixed path and no arguments, and works only with the fds
    lord-server passes it;
  - it locks itself in with `sandbox_apply_helper`: no network or sockets, Landlock with writes only
    under the destination, seccomp, cgroup and a memory cap;
  - pages come back in sealed memfds;
  - the compositor never waits: there are deadlines, and if the helper crashes nothing else happens.
- [x] **PDF Viewer:**
  - continuous and single-page scrolling, thumbnails, outline;
  - search with highlighting, zoom and fit, rotate, select and copy, go to page, links;
  - annotations (highlight, note, freehand) saved as a copy, forms;
  - inverted dark page;
  - print.
- [x] **Files:**
  - looking inside archives as if they were a folder;
  - Extract Here (zip, tar.gz/xz/zst/bz2, 7z, bare gz) without leaving the folder, with
    `arcpath-test` and malicious archives: 31/31;
  - Compress to `.zip`;
  - Quick Preview for PDFs, fonts, archives and what is inside an archive;
  - Quick Preview for audio and video with `media.poster` when available.
- [x] **Fonts:** samples, character table by block, information, installing and removing
  user fonts.
- [x] **Emoji & Symbols:**
  - global picker (❖.) with search in es/en/pt (CLDR), categories, recents and skin tone;
  - it types through the input method path;
  - an app with Unicode symbols by block.
- [x] **Printing:**
  - our own IPP client for CUPS (no libcups), our own mDNS;
  - Settings → Printers & Scanners: add driverless printers (IPP Everywhere), manual URI,
    default, queue and cancel, administration through `lpadmin` + PeerCred;
  - the system print dialog with preview, used by the PDF Viewer, the Editor and
    Notes (Photos has the API ready).
- [x] **Scanner:** our own eSCL client, no SANE: preview, area, resolution, color, and
  saving as PDF/PNG/JPEG. Tested with a test scanner (`tests/escl_server.py`).
- [ ] **Pending:**
  - PDF thumbnails in icon view;
  - encrypted archives;
  - PDF signatures;
  - scanners and `ipps` over TLS from lord-server;
  - complex-script shaping in printed text;
  - ZWJ emoji in the text engine;
  - testing with real printers and scanners.

## M9 — Native media apps ✅ (2026-10-17)

Details in `MEDIA.md`. Tested on VM 119 with screenshots (`photos-*`, `music-*`, `video-*`, `recorder-*`, `screenshots-*` and related `.png` files).

- [x] **`lord-media`, the sandboxed helper:**
  - it is the only binary with FFmpeg (libavcodec, libavformat, libswscale, libswresample) and libva;
  - it is launched on demand with a fixed path and no arguments, and works only with the fds
    lord-server passes it (files, camera, render node);
  - `sandbox_apply_helper`: no sockets, exec or network, ioctl by class (DRM, V4L2) only when
    needed, TSYNC; `media-test sandbox` verifies it;
  - frames come back through three sealed shared-memory slots; if it crashes, only the
    window finds out (tested with a real segfault).
- [x] **Audio over shared memory:** the PipeWire stream belongs to lord-server; the PCM goes through a
  ring and the video clock through a seqlock on the same page (no round trips). Mean A/V offset
  0.5–1.9 ms. The microphone, the other way around.
- [x] **Player:**
  - video with synchronized audio, time bar, volume, `.srt` and in-track subtitles;
  - fullscreen and picture in picture (`wm.setFullscreen`/`wm.setPip` in the SDK);
  - music library by artist and album with cover art, queue, shuffle and repeat;
  - media keys and the Control Center tile.
- [x] **Photos:** photo library from the pictures folder (`~/Pictures` in English) with thumbnails in `~/.cache/lordos/thumbs`, viewer with zoom,
  panning, rotation, fullscreen, slideshow, animated GIF, HEIC/AVIF/WebP/BMP, basic
  editing saved as a copy, and printing.
- [x] **Screenshots:**
  - screen, window or area, and a timer;
  - to the clipboard or to `~/Pictures/Screenshots`;
  - floating thumbnail and annotation editor;
  - screen recording to MP4 (H.264 + AAC from the microphone);
  - shortcuts ❖⇧3/❖⇧4/❖⇧5 and Print Screen.
- [x] **Protected windows** (`wm.setProtected`): black in screenshots, recordings, the remote
  desktop and thumbnails; also Wayland apps and their menus.
- [x] **Camera:** our own V4L2, JPEG photo, H.264 + AAC video, mirror, camera choice (tested with
  v4l2loopback).
- [x] **Recorder:** microphone over PipeWire, waveform, rename, trim and export to Opus,
  MP3 or WAV.
- [x] **Files:** «Open With» Photos and Player, video thumbnails, cover art and WebP/HEIC/AVIF;
  `media.poster` for Quick Preview.
- [x] **Performance:** painting straight from the video when only an opaque frame changed: lord-server with
  a 1080p video went from 42 % to 13 % of a core windowed and from 92 % to 15 % fullscreen.
- [ ] **Pending:**
  - measure VA-API on the AMD PC (the VM has no driver);
  - zero-copy dmabuf → EGL on the GPU path;
  - HEVC via `v4l2request` on the Raspberry Pi 5;
  - image-based subtitles;
  - recording an area and the system audio;
  - saving as WebP.

## M9 — System apps and system network ✅ (2026-10-18)

Details in `SYSTEM.md` (apps), `NETWORK.md` (network) and `SESSIONS.md` (user folders). Tested on VM 119
with screenshots (`backup-*`, `disks-*`, `logs-*`, `clock-*`, `help-*` `.png` files).

- [x] **The network belongs to the system (`lord-netd`):** a small root service started and
  supervised by `lord-sessiond` at boot. DHCP, saved Wi-Fi, saved configs and DNS come up before
  anyone logs in (IP on the greeter, remote desktop reachable); sessions forward their `net-*`
  actions over `/run/lordos/netd.sock`. It survives two users logging in and out, its own crash
  (the DHCP lease is resumed without dropping the address) and a `lord-sessiond` restart (adopted
  through a pidfd).
- [x] **User folders:** the installer and Settings → Users create Escritorio, Documentos,
  Descargas, Música, Imágenes and Videos in the user's language plus `user-dirs.dirs`
  (`users/homedirs.c`, with `build/homedirs-test`).
- [x] **Disks** (`apps/disks`): disks and partitions with usage, our own SMART reader (ATA over
  `SG_IO`, NVMe health log; `build/smart-test`), mount/unmount/eject, format FAT32/exFAT/ext4/NTFS,
  rename, erase, bootable USB from an ISO/IMG verified with SHA-256; closed `disk-*` actions that
  never touch the system disk.
- [x] **Backups** (`apps/backup`): scheduled hard-link snapshots of the home, hourly/daily/weekly
  retention, browse by date and restore, exclusions, optional encryption with Monocypher; a
  lord-server thread at nice 19 and idle I/O, paused on battery (`build/backup-test`).
- [x] **Logs** (`apps/logs`): our own systemd journal reader, the user's own journal and LordOS
  logs, system logs for admins through a closed action, filters, search, live follow and export
  (`build/journal-test`).
- [x] **Clock** (`apps/clock`): world clock with our own TZif reader (`build/tzif-test`), alarms that
  fire with the app closed, timer and stopwatch, a menu-bar status item.
- [x] **Help** (`apps/help`): searchable markdown articles in es/en/pt, a skippable welcome tour on
  first login, links to Settings pages, indexed by Search.
- [x] **Session notifications** (`sdk/notify.js`) and **menu-bar status items**
  (`sdk/statusitems.js`) for any theme.
- [ ] **Pending:**
  - install a new ISO to disk and repeat the network-before-login and user-folder checks there;
  - test `lord-netd` with real NICs and Wi-Fi; a per-VPN "connect at boot" option;
  - Disks: GPT for disks over 2 TiB, manual partitioning, LUKS/LVM, real NVMe;
  - Backups: test pausing on a real laptop battery, store the passphrase in the Passwords keyring;
  - Logs: zstd-compressed journal fields;
  - RTL screenshots of the five apps.

## M9 — Passwords and the system keyring ✅ (2026-10-18)

Details in `PASSWORDS.md`. Tested on VM 116 with a real `lord-sessiond` session
(`passwords-*.png`).

- [x] **`lord-vault`**, sandboxed helper (no network, no sockets, no exec, fd-only files); the only
  binary with Monocypher; decrypted data in an mlock/MADV_DONTDUMP arena, wiped on lock.
- [x] **Own `.lvault` format:** XChaCha20-Poly1305, vault key wrapped per unlock method (Argon2id
  tuned per machine, BLAKE2b), attachments sealed separately, atomic save with `.bak`; every flipped
  byte and every truncation detected (`vault-test`, 74/74).
- [x] **Unlock:** master password, FIDO2 `hmac-secret` key (own CTAP2 client), key file on a USB
  stick, password + key file, printable recovery key. Auto-lock on idle, ❖L and user switch.
- [x] **App:** sidebar (All, Favorites, Archived, 2FA codes, Wi-Fi, Secure
  notes, Cards, Security), KeePassX-style category tree with 16 built-in templates and user
  categories with their own fields, tags, history, trash, attachments, rotation reminders, Wi-Fi QR,
  TOTP with countdown (also from a QR image), generator, security report (offline breach check),
  import (own KDBX 4/3.1 reader, Bitwarden, Chrome, Firefox, CSV from other password managers) and export. Protected window.
- [x] **Clipboard:** secrets marked sensitive (out of the history, `x-kde-passwordManagerHint` for
  Wayland clients), cleared after 30 s.
- [x] **Session keyring** (`login.lvault`) opened with the login password via `lord-sessiond`;
  `keyring` API per app with sharing; Settings → Network stores Wi-Fi/VPN secrets there;
  `<AutofillButton>`.
- [x] **Secret Service** with our own D-Bus code (plain + DH sessions): `secret-tool` and Chromium
  work without gnome-keyring.
- [x] **The Passwords UI runs as its own sandboxed process** (`lord-server --app passwords`, a
  system package built into `assets/sysapps/`): its own channel to `lord-vault`
  (`vc_attach_app`), files through the powerbox, FIDO2 and secret clipboard through the broker
  (`BOP_VAULT_FIDO`, `BOP_CLIP_SECRET`), protected Wayland window. Revealed values never enter
  `lord-server`'s JavaScript heap. In-process fallback kept (see `PASSWORDS.md`).
- [x] Keyring for isolated `.lpk` apps: a broker op (`BOP_KEYRING`, `sec/brokerkr.c`) that sets
  the owner from the verified app id (`PASSWORDS.md`, "Keyring for isolated .lpk apps").
- [ ] Test with real FIDO2 keys (only the uhid software authenticator was available).

## M9 — Settings: hardware pages ✅ (2026-10-18)

Details in `SETTINGS.md`. Tested on VM 118 (`settings-*.png`), Bluetooth with a virtual controller
(`btvirt`).

- [x] **Displays:** outputs, resolutions and refresh rates from KMS with EDID names; live modeset
  with the system's 15-second "Keep these display settings?"; saved per display (EDID identity) and
  used from the first frame; main display choice and move on unplug (DRM uevents); software rotation
  and a doubled 200 % scale (CPU path); brightness through a closed action; Night Light on the gamma
  LUT or by software, scheduled sunset-to-sunrise from the time zone's coordinates or custom hours.
- [x] **Bluetooth:** BlueZ over our own D-Bus client: power, discovery, pair (system-drawn PIN,
  passkey and confirmation prompts), connect, disconnect, forget; headsets in Sound through
  PipeWire.
- [x] **Energy:** battery state, time and health from sysfs, low-battery notices, percentage in the
  menu bar, power profiles (power-profiles-daemon or the cpufreq governor), display off / lock /
  sleep after N minutes, power button and lid (logind drop-in).
- [x] **Notifications:** per-app allow, style, sound; Do Not Disturb with a schedule; grouping;
  `org.freedesktop.Notifications` for Linux apps; packages use the sandbox permission.
- [x] **Date & Time:** NTP (timesyncd) or manual time, manual time zone (never from the network),
  12/24 h, menu bar clock format.
- [x] **Default Apps:** `mimeapps.list` and `xdg-terminals.list`; Files' "Open With" and
  `lord.apps.launchWith('', path)` honor them.
- [ ] **Pending:** Night Light on the GPU path without a LUT; suspend and resume and power profiles on real laptops;
  notifications on the lock screen and a notification center.
  (Done since: extend/mirror across displays and sharp HiDPI at 100–200 % (300 % since 0.8.8.6), `DISPLAYS.md`;
  Wayland idle inhibit in 0.8.5; battery, brightness keys, the lid and a Bluetooth headset confirmed on real laptops
  by hardware reports #25, #12, #97 and #78, `HARDWARE-REPORT.md`.)

## M9 — Mail, Calendar, Contacts and Reminders ✅ (2026-10-18)

Details in `MAIL.md`. Tested on VM 123 against local Dovecot, Postfix and Radicale with a test CA
(`mail-*.png`, `calendar-*.png`, `contacts*.png`, `reminders*.png`).

- [x] **`lord-maild`**, sandboxed helper with no sockets of its own: `lord-server` connects only to
  the configured servers (or public image hosts after *Load Images*) and passes the fd. OpenSSL,
  certificates verified against the system CA store, explicit per-account trust otherwise.
- [x] **IMAP** (IDLE, CONDSTORE, MOVE, UIDPLUS, SPECIAL-USE, modified UTF-7), **SMTP** 465/587,
  local cache and offline prefix search; a 10,000-message folder syncs in ~2 s and opens from the
  cache in ~20 ms; virtualized list.
- [x] **Mail app:** three panes, toolbar, unified inbox, conversations, flags, six categories (IMAP
  `$label1…6`), attachments through the system's default apps, signatures, rich text / markdown /
  plain compose, server drafts, send later, new-mail notifications.
- [x] **HTML** through our own sanitizer into native views (no web engine), remote images blocked
  until asked, tracking pixels dropped, deceptive links flagged; plain-text fallback.
- [x] **Accounts:** any IMAP/SMTP; popular providers (Gmail, Yahoo and others) from our own table; app
  passwords in the keyring; OAuth prepared and disabled ("needs your client ID").
- [x] **Calendar** (day / week / month, colored calendars, local and CalDAV, recurrence),
  **invitations** from Mail (Accept / Maybe / Decline with iTIP REPLY), **Reminders** (lists, due
  dates, priorities, flags, smart lists, VTODO over CalDAV), **Contacts** (local and CardDAV,
  groups, photo; Mail autocompletes from it). Alarms ring with the apps closed.
- [x] **Isolated apps (0.8.2):** Mail, Calendar, Contacts and Reminders run as their own sandboxed
  processes (`lord-server --app <id>`), with `BOP_MAIL` and per-app allow lists in the broker
  (`sec/brokermail.c`, `MAIL.md`).
- [x] **Tests:** `mail-test` 30,953 checks (IMAP, MIME, charsets, HTML sanitizer, iCal, vCard, XML,
  mutation fuzzing), `mailnet-test` 138, `mailc-test` 69; ASan/UBSan target.
- [ ] Real providers (Gmail, Yahoo and the others in the table) and OAuth2 with a registered client ID.
- [ ] Edit a single occurrence of a repeating event; create calendars/address books on the server.
- [ ] CJK multibyte charsets; S/MIME and OpenPGP; QRESYNC.

## Before the final ISO ✅ (all done; shipped in 0.8.0)

- [x] **Mail, Calendar, Contacts and Reminders** (see "M9 — Mail, Calendar, Contacts and
  Reminders" above and `MAIL.md`).
- [x] **Missing Settings sections:** Displays, Bluetooth, Energy, Notifications, Date &
  Time, Default Apps (see "M9 — Settings: hardware pages" above and `SETTINGS.md`).
- [x] **Chromium and Firefox** preinstalled (Linux apps, not native; verified in the final ISO, see
  `docs/ISO.md`, "Final ISO test").
- [x] **Camera in isolated apps** (`.lpk`) and **several windows per isolated app** (VM 122,
  `PRIVACY.md`): read-only frame ring from `lord-media` with validated ACKs, photo/video through
  the powerbox, instant revoke; one Wayland toplevel per window, grouped in the Dock, «New
  window» from the app and the Dock.
- [x] **Visual polish, app by app** (before the ISO; done 2026-10-18, see `docs/polish/`): review every native app
  (Settings, Files, Terminal, Store, Editor, Notes, Calculator, Monitor, PDF, Fonts,
  Emoji, Scanner, Photos, Player, Screenshots, Camera, Recorder, Passwords, Disks, Backups,
  Logs, Clock, Help, Mail…) following our design guide, modeled on widely used desktop human-interface conventions (`DESIGN.md`): 8 px grid,
  uniform margins and spacing, alignment, typographic hierarchy, sidebars,
  toolbars and sheets as in the design guide, controls with the same size and height, nothing overlapping or
  clipped; in light, dark, RTL and in small windows; with before and after screenshots.
- [x] **Final ISO** with everything (check that `lord-doc` and `lord-media` are inside) and a **Raspberry
  Pi 5 image** (`tools/rpi/build-img.sh`), tested on the real Pi: released as 0.8.0 (`ISO.md`,
  `RASPBERRY.md`).

## Release 0.8.5-beta ✅ (2026-10-27)

Released 2026-10-27 (`CHANGELOG.md`, "0.8.5-beta"; ISO `lordos-live-0.8.5-amd64.iso` and the
Raspberry Pi 5 image `lordos-0.8.5-rpi5-arm64.img.xz`). Updated in place from 0.8.4.1 and 0.8.4 with
no migration (`UPDATES.md`). What it delivered, each item described in its own document:

- [x] Monitor → Network, second generation, the menu bar network item, blocklists and the "Deny
  silently" mode; LordOS's own components (mail, Store, printing, Terminal, blocklists) in their own
  firewall scopes (`MONITOR.md`, `FIREWALL.md`; item below).
- [x] The Store: a new look, the Artificial Intelligence catalog and the Commercial page (vendor
  repositories added with `pkg-source-add`), a signed featured banner, downloads over HTTPS
  (`lord-tls`) and apt's priorities (`PACKAGES.md`, `UPDATES.md`, "Mirrored apps (catalog)").
- [x] System Information with its Sandbox Probe, `lordos-sysreport`, `lordos-fetch`, the Test Bench,
  the boot time on the splash and on record, and versioned results (`BENCHMARK.md`, `PRIVACY.md`,
  `RESULTS.md`).
- [x] Files: This Computer and every disk (item below; `FILES.md`, `SYSTEM.md`).
- [x] Root over SSH as an advanced option (`REMOTE.md`, "Root over SSH").
- [x] Settings → Displays: numbers, Identify and snapping; one place to choose the desktop style;
  the themes renamed Flow and Classic; the app menu and Force Quit, a fuller Window menu,
  menus inside the window in Classic, Dock Open at Login and Assign To (`SETTINGS.md`,
  `WINDOWS.md`); a guide to building an appearance (`THEMES-GUIDE.md`); a version per native app
  (`NATIVE-APPS.md`).
- [x] The login screen runs only while it is shown, follows a monitor plugged in after boot, and lock
  and user switch are faster (`SESSIONS.md`); software vblank pacing on drivers that complete flips at
  once (`CHANGELOG.md`, `RESULTS.md`); idle-inhibit for Linux apps (`WAYLAND.md`).

Flatpak and Flathub are not planned for any release (decided by the maintainer on 2026-10-27, item below).

## Release 0.8.6-beta ✅ (2026-10-30)

Released 2026-10-30 (`CHANGELOG.md`, "0.8.6-beta"; ISO `lordos-live-0.8.6-amd64.iso` and the
Raspberry Pi 5 image `lordos-0.8.6-rpi5-arm64.img.xz`). Updated in place from 0.8.5 with no migration
(`UPDATES.md`).

LordBench and a desktop that stays smooth under load. Each item is described in its own document.

**LordBench** (`BENCHMARK.md`; the item under "Before 1.0" has the details):
- [x] The sandboxed `lord-bench` helper: CPU, memory, GPU, storage and sustained workloads; the thermal, throttle
  and battery guards; versioned results and System Information → Performance.
- [x] Video workloads (software decoding, the remote desktop's encoders), the desktop-impact mode, the
  pointer-to-screen latency, the N-boot test, `lordos-sysreport bench` and the Pi 5 reference.
- [x] LordOS's own interface work as workloads (`cpu.ui`, `cpu.shape`, fonts built into the helper) and the
  helper-sandbox self-test inside `lord-bench` (2026-10-28).
- [x] The interface workloads measured on the Pi 5 for its reference. *Two Quick runs from a terminal (2026-10-29):*
  layout and paint 39.3–39.4 fps on one core, 45.4 fps with the paint threads; shaping 630–632 runs/s on one core,
  2,522–2,527 on four. *Full run (2026-10-30, over SSH without the monitor, `ondemand`, 180 s sustained, 37.0 → 49.6
  °C):* 39.22 / 45.23 fps and 628.3 / 2,514.0 runs/s, now in `apps/sysinfo/references.js` (a second Full run without
  the sustained part: within 0.4 %). That run found `lordos-sysreport bench --full` passed no sustained time; it now
  runs the app's 180 s (`BENCHMARK.md`).
- The x86 PC reference and hardware video decoding moved to 0.8.7 (decided by the maintainer on 2026-10-29;
  "Release 0.8.7-beta" below).
- [x] Detecting the Pi 5 firmware's throttling. *Built (2026-10-28/29), checked on the Pi 5 on 2026-10-29:* the
  LordOS kernel (`rpi-6.18.y`) only exposes the firmware's under-voltage alarm (`rpi_volt`'s `in0_lcrit_alarm`, the
  last 2 s), not its capped, throttled or soft-limit bits, so LordBench watches that alarm and `get_throttled` where
  an older kernel has it, and counts 80 °C on a Pi as the firmware's limit (peak tests stop as throttled); System
  Information's Raspberry Pi rows read the same way through the shared `hw/rpifw.c`. Tested on fake sysfs trees, and
  on the Pi 5: the `rpi_volt` alarm is present and reads 0 with the official supply (`piFirmware.voltageAlarm` true,
  `underVoltage` false), `get_throttled` absent. An actual under-voltage was not provoked.

**The desktop under load** (`BENCHMARK.md`, "The desktop under load"; `GPU.md`). On the Pi 5 with its monitor the
desktop fell to 24 fps under an all-core load:
- [x] The compositor's cgroup CPU weight and its real-time priority (main and paint threads at `SCHED_RR` 2): the
  main thread no longer waits for a CPU; 24 → 29–30 fps on the Pi 5.
- [x] Black squares at a dragged window's rounded corners (also in 0.8.5, CPU and GPU paths, the remote desktop's
  frames too): the corner restore on the drag layer now mixes both pixels alpha included (`mix_px` in `canvas.c`),
  checked against a full repaint by `test_drag_corners` on both paths (`WINDOWS.md`).
- [x] The frame-cost work (`WINDOWS.md`, `GPU.md`, `BENCHMARK.md` "The drag frame's cost"): steps 0–11, pixel-identical
  (golden hashes of 2,417 drag frames per path) except the approved 1-level corner change of step 9; LordBench's
  square and the Cooling fans turn (the `rotate` key); a transformed node repaints when its own style changes; GPU
  composition without `GL_EXT_unpack_subimage`; the dragged window composited on the GPU ("GPU drag", step 10) with
  its self-test, `LORD_GPU_DRAG` (only `1` turns it on) and `LORD_GPU_VERIFY`; LordBench's per-frame phase timing (CPU-late or GPU-late per
  frame, GPU drag's refusals by cause); GPU drag's textures catching up in slices between frames; the paint pool
  turning on for slow whole frames; `lord.stats()` in O(1) (a QuickJS patch, `THIRD_PARTY.md`). Pi 5 with its monitor,
  GPU drag off: alone 53–58 → 59.8–60 fps, under load 24–25 → 30 fps; with GPU drag on it stalled (52 fps alone; that
  run predates the slices and the phase timing).
- [x] Build the next frame while the previous flip is pending (the frame pipeline, `fpipe.c`, `LORD_PIPELINE`; `GPU.md`,
  "The frame pipeline"): one display with real page flips, pixels unchanged (`fpipe-test`, `engine-test`'s pipelined
  drag runs). Estimated 30 → 52–58 fps under load; measured on the Pi 5, 30.8 → 33–36 fps for 17–29 ms more pointer
  latency, so it is off by default (`LORD_PIPELINE=1` while frames are heavy, `2` always).
- [x] Measure the frame-cost work, GPU drag and the frame pipeline on the Pi 5 with its monitor and the phase timing
  (`BENCHMARK.md`, "What was run on the Pi 5"), with `LORD_GPU_VERIFY=1` once and a real screenshot (2026-10-29).
  Both off (the defaults now): 59.9 fps alone, 30.5–31.1 fps under load, pointer to screen p50 25.7–25.9 / 48.5–49.0
  ms; GPU drag on: 59.9 and 30.8–31.6 fps; the pipeline while frames are heavy: 60.0 and 33.0–36.2 fps, pointer
  42 / 78 ms. GPU drag's self-test passes on V3D and 138 verified frames had 0 differences; the dragged window's
  corners are clean on the monitor. Under load 320 of 374 frames are GPU-late (the GPU's time per frame 1.5 → 14–16
  ms, no clock or thermal throttling).
- [x] Decide GPU drag's default after that run: **off** (`LORD_GPU_DRAG=1` turns it on): correct on V3D, no
  measurable gain.
- Step 12 of GPU drag and the next work on the Pi 5 under load (fewer pixels per frame, what slows V3D) moved to
  0.8.7 (decided by the maintainer on 2026-10-30; "Release 0.8.7-beta" below).
- [x] Merge `perf-frame` (2026-10-29), with CHANGELOG, `BENCHMARK.md`, `GPU.md`, `WINDOWS.md`, `FANS.md`, the paper,
  the FAQ, the features page and `THIRD_PARTY.md` (the QuickJS `JS_GetMallocSize` patch), with the final Pi 5 run's
  numbers and the frame pipeline and GPU drag off by default.

**Release:**
- [ ] Re-measure the references after the release (results compare only within one LordOS version; the engine
  references stay tagged 0.8.5-beta until then).
- [x] Release cleanup, packages, the Pi 5 image and the ISO, as for 0.8.5 (2026-10-30).

## Release 0.8.7-beta ✅ (2026-11-01)

Released 2026-11-01 (`CHANGELOG.md`, "0.8.7-beta"; ISOs `lordos-live-0.8.7-amd64.iso` and
`lordos-live-0.8.7-arm64.iso`, and the Raspberry Pi 5 image `lordos-0.8.7-rpi5-arm64.img.xz`). It also has moving
wallpapers (`WALLPAPERS.md`), Desktops and Overview (`DESKTOPS.md`), Remote Desk, Connect to Server and Files → Network
(`FILES.md`), Disk Formats in the Store and the on-screen keyboard (`ON-SCREEN-KEYBOARD.md`).

Decided by the maintainer on 2026-10-30: everything below goes in 0.8.7, with **Cleaner** added. Items still open below did not reach this release.

Community hardware reports (the item under "Before 1.0", `BENCHMARK.md`), what LordBench and the desktop under load
left for after 0.8.6, and the new native app:
- [x] An arm64 live ISO (decided by the maintainer on 2026-10-30): generic UEFI arm64 machines and virtual machines, so
  they no longer need a Debian install plus the script. `tools/iso/build.sh` takes the architecture from the host and
  `tools/iso/build-arm64.sh` runs it from x86-64; an unsigned development build reached the live desktop, installed to disk
  and booted the result on emulated QEMU (`ISO.md`, "The arm64 ISO"). Not tested yet: a hypervisor with hardware
  acceleration, real hardware.
- [x] **Cleaner** (`apps/cleaner/`): a native storage and maintenance app with its own engine and rule catalogue. Scans
  are read-only, and every change goes through a reviewed plan the user confirms. Nothing is copied from other
  projects. Design: `CLEANER-ARCHITECTURE.md`, in phases: the core, then system care, then the optional modules. The
  Phase 1 and the rows of Phase 2 shipped in 0.8.7; each feature's state is in `CLEANER-ROADMAP.md`.
- [ ] The x86 PC reference for LordBench (a modest PC still to be chosen; moved from 0.8.6 on 2026-10-29).
- [ ] Hardware video decoding (VA-API on PCs; the Pi 5's HEVC decoder needs FFmpeg's `v4l2request`, which Debian's
  FFmpeg lacks), in `lord-media` and LordBench's video workloads (moved from 0.8.6 on 2026-10-29). In 0.8.7: the Pi 5's
  HEVC decoder in `lord-media` through Raspberry Pi's FFmpeg (`WALLPAPERS.md`), and the player leaves a failing hardware
  decoder (`MEDIA.md`), not run on real hardware. Left: LordBench's video workloads, whose job's sandbox waits for the
  maintainer.
- [x] Step 12: GPU drag for the whole drag, also where the Dock or the menu bar overlap the window (moved from 0.8.6
  on 2026-10-30). Built and measured on the Pi 5 on 2026-10-31, and on by default since (`GPU.md`, "The whole drag").
- [ ] Next on the Pi 5 under load: fewer pixels uploaded and composed per frame (a buffer-age scissor so the GPU
  composes only the damage, PBO uploads or a linear canvas) and finding what slows V3D under an all-core CPU load
  (14–16 ms of GPU a frame instead of 1.5 with no clock change; memory contention measured as the cause on 2026-10-31, `GPU.md`:
  read a memory-bandwidth counter). Optional: a 1000 Hz kernel tick for the Pi 5 (moved from 0.8.6 on 2026-10-30).
  The scissor was run on the Pi 5 on 2026-10-31: slower on V3D, it stays off (`LORD_GPU_SCISSOR=1`, `GPU.md`).

## Release 0.8.8-beta ✅ (2026-11-02)

Released 2026-11-02 (`CHANGELOG.md`, "0.8.8-beta"; ISOs `lordos-live-0.8.8-amd64.iso` and
`lordos-live-0.8.8-arm64.iso`, the Raspberry Pi 5 image `lordos-0.8.8-rpi5-arm64.img.xz` and, new, the OVA
`lordos-0.8.8-amd64.ova` for VirtualBox and VMware). What shipped:
- [x] **Screen sharing** for an app the launcher started (`SCREEN-SHARING.md`): its own socket, a system prompt on first
  use, an indicator with Stop, and nothing on the login screen or while the session is locked.
- [x] **Packaged apps with a companion** (`PACKAGED-APPS.md`): a root-owned app root in `/usr/lib/lordos-apps/<id>/`
  for packages a Verified author signed, with one sandboxed helper per app, live media in `<MediaView>` and an item by
  the clock (`status-item`).
- [x] **Install in free space** beside another system on a GPT disk booted through UEFI (the copy and the reboot beside
  another system were not run to the end; see the changelog's known issues).
- [x] **The OVA** (`ISO.md`, "OVA"): 4 CPUs and 4 GB to start, a first-boot account setup; imported in VirtualBox and
  VMware Fusion.
- [x] **French** as a built-in interface language.
- [x] Settings: your own wallpaper picture (desktop and login screen), Desktops in Desktop & Dock, Mouse & Trackpad always
  shown, the app switcher's keys and look in Keyboard.
- [x] The system file dialog looks and works like Files, and answers the FileChooser portal for Linux apps.
- [x] Administrator rights for Linux apps through `pkexec`, with LordOS's own prompt (`lord-pkexec`).
- [x] `lordos-issue` for bug reports, Broadcom Wi-Fi firmware and the regulatory database on the images, and `.local`
  names through `libnss-mdns`.
- [x] Fixes from the community reports: Firefox's input, Wi-Fi after a reboot, the volume and brightness keys,
  VirtualBox's VMSVGA display, the pointer on Intel laptops with a motion sensor (`CHANGELOG.md`, "Fixed").
- [x] Release tests (`ISO.md`, "Release test (0.8.8 Beta)"): every image built with `RELEASE=1` and signed code, the
  server tests, the OVA in VirtualBox and VMware Fusion, and an in-place upgrade from 0.8.7 through the staging
  repository. The arm64 ISO and the Pi 5 image were built but not booted for this release.

## Release 0.8.8.1-beta ✅ (2026-11-03)

An update of 0.8.8 through the Store and `apt`, only the `lordos` package; no new images.

- [x] **Unattended install** (`UNATTENDED.md`): an optional boot entry, never the default, that installs from
  `lordos-auto.conf` (hashed password, SSH key, target disk and its exact size) and stops before touching anything if
  the file or the disk doesn't match. An erase install ran to the end on VM 127. The program ships in the package; the
  boot entry comes with the next ISO.
- [x] **Store: "Third-party suites"**, featured suites from other projects, starting with ArtCraft: its launcher's
  official `.deb` with a pinned SHA-256, described in our own words.
- [x] The system file dialog's look in the remaining callers (the powerbox, Passwords and Notes), and the FileChooser
  portal answered for a Linux app's request on the update.
- [x] Settings → Desktops showed the four finger swipe as on by default.
- [x] **Release checks left from 0.8.8:** an upgrade done from the Store's own screen, with a user who has logged in and
  changed settings, checking they survive. Done on 2026-11-03 too: the OVA's first account on VMware Fusion, and the
  OVA's download card, a step-by-step page with screenshots and a requirements page on lordos.org.

## Release 0.8.8.5-beta ✅ (2026-11-07)

An update for 0.8.8 to 0.8.8.4 through the Store and `apt` (`CHANGELOG.md`, "0.8.8.5-beta"); no new images.

- [x] **Cloud** (`CLOUD.md`): cloud storage accounts in Settings and in Files, built on rclone, which ships in its own
  package, `lordos-rclone` (rclone's official release binary, unmodified). Backups to Cloud is not in this version.
- [x] **Machines, the MVP** (`VIRTUALIZATION.md`, "Phases"; planned for 0.8.9, shipped here): with `lord-vm` and direct
  QMP, and the Machines app: a Control Center, a New Machine assistant that downloads Debian, Ubuntu, Fedora or Kali
  (each maker's signed checksum list checked) and installs without questions, suspend, snapshots, Clone and Duplicate,
  migrating a machine from another virtualization app, and an optional guest agent with a shared clipboard. QEMU and
  passt are installed when Machines first needs them.

## Release 0.8.8.6-beta ✅ (2026-11-08)

An update through the Store and `apt` (`CHANGELOG.md`, "0.8.8.6-beta"); no new ISO.

- [x] **Voice, phase 1** (`VOICE.md`): `say` and its sandboxed engine `lord-tts`, Kyutai's Pocket TTS through audio.cpp
  on the CPU or the GPU (Vulkan), without the internet.
- [x] **Voice, phase 2**: Speech (Start Speaking, Stop Speaking, Save as Audio…) in the Text Editor, the Terminal, Notes
  and Linux apps' Edit menu, with a player.
- [x] **Voice, phase 3**: Settings → AI → Voice downloads a Standard and an HD model per language (Spanish, English,
  Portuguese) and 23 voices that speak every language, as `lordos-voice-*` packages; a personal voice and Live Speech.
- [x] **Screenshots: copy the text** in a selection and the markup editor's Transcribe, through the new sandboxed
  `lord-ocr` (Tesseract).
- [x] Fixes from the community reports and new requests: automatic screen rotation and the touchscreen on a turned panel
  ([#60](https://github.com/lordbasex/LordOS/issues/60), [#61](https://github.com/lordbasex/LordOS/issues/61)), the
  region's formats ([#45](https://github.com/lordbasex/LordOS/issues/45),
  [#53](https://github.com/lordbasex/LordOS/issues/53)), the keyboard layout
  ([#55](https://github.com/lordbasex/LordOS/issues/55)), empty emoji boxes
  ([#56](https://github.com/lordbasex/LordOS/issues/56)), Mail's passwords with a locked keyring
  ([#63](https://github.com/lordbasex/LordOS/issues/63)), the remote desktop's stuck Ctrl
  ([#44](https://github.com/lordbasex/LordOS/issues/44)), Cloud's panel ([#71](https://github.com/lordbasex/LordOS/issues/71)),
  Tailscale and RustDesk in Store → Remote access ([#66](https://github.com/lordbasex/LordOS/issues/66),
  [#68](https://github.com/lordbasex/LordOS/issues/68); RustDesk is removed from the catalog in 0.8.8.9, below), and the rest in `CHANGELOG.md`, "Fixed".
- [x] The CPU's microcode updates on amd64, and the same command-line tools on every image (below, under 0.8.9).

## Release 0.8.8.7-beta ✅ (2026-11-09)

An update through the Store and `apt` (`CHANGELOG.md`, "0.8.8.7-beta"); no new ISO.

- [x] **Store updates install a package's new Recommends**, as `apt upgrade` does: Store → Updates (`pkg-upgrade`,
  `server/src/pkg/pkg.c`) plans without Recommends, so a system updated from the Store to 0.8.8.6 got its new Depends
  (the microcode) but not the command-line tools added as Recommends (`screen`, `mc`, `htop`, `tcpdump`, `jq`, `rsync`,
  `rfkill`, Tesseract's languages…); `install.sh`, `apt` and the images do install them. Only Recommends that are new
  in the upgraded version, so one the user removed stays removed; tests in the package engine's suite.
- [ ] **Logitech's special keys and buttons** (MX Keys, MX Master 3/3S): evdev keys with defaults, device profiles as
  data, and per-device actions in Settings → Keyboard and Mouse & Trackpad (work on branch `feat/special-keys`).
  HID++ (battery, DPI, SmartShift, gesture button) is a design for review first (`docs/drafts/HIDPP.md` on branch `feat/special-keys`, needs an
  AGENTS.md exception). Not in 0.8.8.7 or 0.8.8.8; still open.
- [ ] The LordOS Imager 0.8.8.6 for the Mac (built and signed on the maintainer's Mac) and
  [#73](https://github.com/lordbasex/LordOS/issues/73) closed once it is published. Not in 0.8.8.7 or 0.8.8.8; still open.

## Release 0.8.8.8-beta ✅ (2026-11-12)

An update through the Store and `apt` (`CHANGELOG.md`, "0.8.8.8-beta"); no new ISO, the images stay 0.8.8's.

- [x] **The LordOS Web Runtime** (`WEBAPPS.md`): web apps installed from the Store, each app and profile in its own
  `lord-web` process with Debian's WPE WebKit, in the optional package `lordos-web`; a catalog of 37 apps, one marked
  tested on LordOS. Runs on VM 127.
- [x] **Desktop parity for Linux apps** (`DESKTOP-PARITY.md`, `WAYLAND.md`): drag and drop and copied files with Files,
  LordOS's input methods inside Linux apps, tray icons, MPRIS, `xdg-activation`, dialogs kept over their window, the
  ScreenCast portal with the sandboxed `lord-screencast`, SVG icons and apps that take the shortcuts (all but
  `xdg-activation` and the dialogs checked on VM 127; those two by tests); global shortcuts, XDND with X11 apps, security contexts and X11 apps scaled on HiDPI (built and tested, not yet
  checked on the VM).
- [x] **Keyboard focus, keyboard menus and password fields with an eye** in every LordOS app (checked on VM 127); the
  SDK's lists, tables and choice controls with the keyboard and the bidi caret (built and tested, not yet checked on
  the VM).
- [x] **The Terminal over the tab's own `ssh`**: port forwards, uploads by dropping files, downloads from `ls`, the
  remote shell's directory, Open and Edit for a server's file; Terminal apps (`Terminal=true`) in a Terminal tab.
- [x] **Logs in `/var/log/lordos`** (`SYSTEM.md`, "Log files"): one per app, rotated, the previous session kept;
  migration `007-0.8.8.8-logs.sh`.
- [x] Fixes and requests from GitHub: [#94](https://github.com/lordbasex/LordOS/issues/94),
  [#96](https://github.com/lordbasex/LordOS/issues/96), [#97](https://github.com/lordbasex/LordOS/issues/97),
  [#99](https://github.com/lordbasex/LordOS/issues/99), [#100](https://github.com/lordbasex/LordOS/issues/100),
  [#101](https://github.com/lordbasex/LordOS/issues/101), [#103](https://github.com/lordbasex/LordOS/issues/103),
  [#104](https://github.com/lordbasex/LordOS/issues/104), [#107](https://github.com/lordbasex/LordOS/issues/107),
  [#109](https://github.com/lordbasex/LordOS/issues/109), [#110](https://github.com/lordbasex/LordOS/issues/110),
  [#111](https://github.com/lordbasex/LordOS/issues/111), [#112](https://github.com/lordbasex/LordOS/issues/112),
  [#113](https://github.com/lordbasex/LordOS/issues/113), [#115](https://github.com/lordbasex/LordOS/issues/115),
  [#116](https://github.com/lordbasex/LordOS/issues/116), [#117](https://github.com/lordbasex/LordOS/issues/117),
  [#118](https://github.com/lordbasex/LordOS/issues/118), [#119](https://github.com/lordbasex/LordOS/issues/119),
  [#121](https://github.com/lordbasex/LordOS/issues/121), [#123](https://github.com/lordbasex/LordOS/issues/123),
  [#124](https://github.com/lordbasex/LordOS/issues/124), [#125](https://github.com/lordbasex/LordOS/issues/125),
  [#128](https://github.com/lordbasex/LordOS/issues/128), [#130](https://github.com/lordbasex/LordOS/issues/130) and
  [#64](https://github.com/lordbasex/LordOS/issues/64); the rest in `CHANGELOG.md`.

## Release 0.8.8.9-beta ✅ (2026-11-15)

An update through the Store and `apt` (`CHANGELOG.md`, "0.8.8.9-beta"); no new ISO, the images stay 0.8.8's.

- [x] 35 interface languages, each complete (12,486 keys; `LANGUAGES.md`, `TRANSLATING.md`).
- [x] Web apps: each profile's Browser identity and developer tools (Developer mode); a web app opened without network
  loads by itself when it is back (#144) (`WEBAPPS.md`). Each app's Appearance is built but held back until
  WPEPlatform.
- [x] **Steam in Store → Commercial and Games**, with i386 multiarch in the package engine (`PACKAGES.md`,
  "Multiarch"); tried on the maintainer's PC (AMD Radeon RX 580, Vulkan through RADV, Mesa 25.0.7): Lost Ark, a
  Windows game, runs through Proton (`HARDWARE-REPORT.md`).
- [x] Files and Disks mount a free partition of the system disk; NTFS left hibernated is mounted read-only (#122,
  `SYSTEM.md`).
- [x] The power button held for 5 s; a tablet sleeps on a tap and shuts down on a hold (#131, migration
  `008-0.8.8.9-tablet-power`).
- [x] Administrators are `sudo`, `admin` or `wheel` everywhere: every check uses `server/src/users/admingroups.c`
  (`sessiond.c`, `fand.c` and `js_sys.c` moved to it on 2026-11-15), and turning Administrator off really removes the
  rights.
- [x] Each image's source list (written by the image builders; 0.8.8.9 has no new images) and the written source offer
  (`SOURCE-OFFER.md`); the Pi kernel sources kept on lordos.org.
- [x] Hardware reports compared in `HARDWARE-REPORT.md` (22 machines, every issue up to #159).
- [x] **Trademark notice in the Store's Web apps section** (asked by the maintainer on 2026-11-12, left out of 0.8.8.8 so
  the release wasn't delayed): a short note in the Web apps section and on each web app's detail page, in all 35
  interface languages, saying that the product names, logos and icons shown belong to their owners, are used only to
  identify the services, that LordOS is not affiliated with, endorsed or sponsored by them, and that LordOS runs the
  sites unmodified. The website already carries the same notice (the LordOS Web Runtime feature page, the paper's §5.4
  and the legal pages). Done 2026-11-15: `apps/store/trademark.js` (string `webapps.store.trademark`), tested by
  `store-trademark-scene`.
- [x] **RustDesk removed from the Store catalog** ([#66](https://github.com/lordbasex/LordOS/issues/66); maintainer,
  2026-11-12: not distributed for now). If it comes back, it should be delivered directly from its maker: the Store
  downloads the maker's `.deb` from its own release URL and checks the pinned SHA-256 on the person's computer, and
  lordos.org never hosts it, so LordOS isn't the distributor and has no AGPL source obligation. That needs a new
  "direct deb" delivery in the Store's package engine (today "direct" exists only for vendor APT repositories). The same
  option is worth considering for the other mirrored vendor `.deb`s (ArtCraft, goose, opencode).

## Release 0.8.9 (released 2026-11-18; the open items below carry over)

- [ ] **Workspaces** (approved by the maintainer on 2026-11-15; shipped in 0.8.9,
  `WORKSPACES.md`): a third theme with activities, a Context Spine, tiling per display and three effects styles
  (Opaque, Translucent, Crystal). Built and checked in headless sessions and scene tests; still to check on a real
  session with real monitors, Linux apps with their own bar, right to left and the GPU path, then the screenshots for
  the site. Compositor and SDK work it leaves for later:
  - live miniatures of hidden activities (keeping and scaling a hidden desktop's last buffers);
  - real frosted glass over Linux apps on the GPU path (today the blur only tints there);
  - a key table of its own over Linux apps (Alt+Space and others; `keygrab.c` is a fixed, reviewed list), reusing
    Flow's until then;
  - a different activity per monitor (per-display desktops in the SDK and the compositor's parking) and the Overview
    per display;
  - ~~**Weather widget**~~: done in 0.8.8.10 (approved 2026-11-16; docs/WORKSPACES.md, "Weather").
  - **LordBridge** (separate project, 2026-11-16; docs/LORDBRIDGE.md): Windows programs (Wine), games (Proton), Android
    apps, engine versions side by side like nvm. Phase 0 done outside this tree; Android comes first (row "Android"
    below); the Windows stages need a `lord.bridge` exception.
  - **Voice assistant** (stage 4, maintainer's decision 2026-11-16, "más adelante"): speak, LordOS turns it into text
    (whisper.cpp, local), an AI answers and LordOS reads it aloud (lord-say). Decisions first: which AI answers (local or
    a cloud service, and with which account) and the microphone permission (the broker's device grant).
  - More widgets suggested 2026-11-16: world clocks, countdown and timer (with the Clock app), recent files, LordOS
    updates, an app launcher of 4 or 8 pinned apps; the Wi‑Fi network's name in the Network widget can now use
    `lord.net.interfaces()`'s `ssid` (0.8.9.1, #192).

- [ ] **Later, from GitHub suggestions** (maintainer's decisions 2026-11-15, "más adelante"):
  - [x] Display scale below 100 % ([#158](https://github.com/lordbasex/LordOS/issues/158)), shipped in 0.8.9:
    75 % and 80 % only, never 50 % (docs/DISPLAYS.md, "Below 100 %"); Wayland and X11 clients stay at 100 % and are drawn
    smaller. Still to check with a screenshot on the VM and on a real 1280 × 800 laptop.
  - Flow personalisation ([#151](https://github.com/lordbasex/LordOS/issues/151)): the menu bar at the bottom,
    window-button size, hiding the tiling submenu. *Window-button size and the tiling menu's items shipped in 0.8.9.5*
    (Settings → Appearance → Window options, every theme); the menu bar at the bottom is still open.
  - Copy and paste with a VMware host ([#76](https://github.com/lordbasex/LordOS/issues/76)): start Debian's
    `vmware-user` only inside VMware (a new AGENTS.md exception), then LordOS → host through an authenticated X
    requestor (`vmtoolsd -n vmusr` by X-Resource pid and `/proc/<pid>/exe`); the design is in WAYLAND.md, "Proposed for
    guest → host", waiting for approval. Host → guest confirmed by the reporter on 0.8.8.8.
  - Mounting non-LordOS partitions automatically at startup ([#122](https://github.com/lordbasex/LordOS/issues/122),
    second step after mounting by hand).
  - [ ] **In development for 0.8.10.6, stage 1** (`BACKUP-JOBS.md` section 16): several jobs, folders and files of the home, several disks each,
    whole or in part, with a schedule and a time for each. Left: the days on real disks and the security review of 16.7. After it: other
    disks as sources, the cloud, the security key, a destination a thread. What was asked:
    backup with several jobs ([#200](https://github.com/lordbasex/LordOS/issues/200), maintainer's decision 2026-11-19,
    "en algún momento"): a named job each with its own source folders, exclusions, destination, schedule (time and day for
    hourly, daily, weekly) and encryption; a job's source folders picked with the file browser (the destination and the
    exclusions already are, since 0.8.9.5); a job may keep the computer from
    sleeping until it ends; a list of the jobs with their last run and pause, resume and delete. Review first: jobs in
    parallel (disk and processor), and folders outside the home folder (permissions).
  - Small towns in the weather's city search ([#193](https://github.com/lordbasex/LordOS/issues/193)): GeoNames'
    places of 1,000 people or more (172,038 against 34,247; 7 MB on disk against 1.4 MB). The search reads the file on
    the interface thread, about 80 ms per key in the worst case against 16 ms today, so first make it one pass or index
    the names, or move it off the interface thread.
  - From the #190 and #201 fixes: Classic's taskbar has a 4 px band at the screen edge that does nothing;
    Flow's top-left corner under the logo too; with ⌃ arrows off by default, Flow's Overview has no default key
    (a ❖ shortcut).

- [ ] **Later: languages of countries that already meet the visits rule (November 2026)** (`LANGUAGES.md`,
  "Languages that already meet the rule"): Norwegian Bokmål (`nb`), Czech (`cs`), Sinhala (`si`), Hebrew (`he`),
  Serbian (`sr`), Slovak (`sk`), Nepali (`ne`), Burmese (`my`), Croatian (`hr`), Kinyarwanda (`rw`), Khmer (`km`),
  Slovenian (`sl`), Danish (`da`), Estonian (`et`), Uzbek (`uz`), Kazakh (`kk`) and Tamil (`ta`: India, Sri Lanka,
  Singapore). Added when people ask for them or in coming pre-releases (maintainer's decision 2026-11-15, no release
  fixed), each one complete at 100 % (every key, `meta.json`, plural rule, `format.json`), never partial. Hebrew is
  right to left; Burmese, Khmer, Sinhala and Tamil need their script, font and shaping checked in the engine
  (fallback fonts, `shape-test` and `tests/hb_compare.py` against HarfBuzz, line breaking) with real screenshots.

- [ ] **A zero-copy path for moving wallpapers** (`WALLPAPERS.md`): showing the decoder's buffer directly on the GPU,
  instead of reading each frame back and converting it.
- [ ] **Screen sharing on the Raspberry Pi 5 without dropped video frames** (the 0.8.8 known limitation): no CPU repaint
  of the interface while sharing, colour conversion on the GPU, the tile comparison off the main thread, and an
  optional 720p stream. The asynchronous capture is on the branch `v089-capture-work` (drops went from 36 % to 23 %).
- [ ] **Unattended install, the rest:** the boot entry on the new ISOs, and tests of the free space mode, UEFI, a USB
  stick, `ssh_key`, `after = poweroff` and the arm64 ISO.
- [x] **Manual partitioning in the installer** ([#31](https://github.com/lordbasex/LordOS/issues/31), built 2026-11-05 on
  `i31-parts`; reaches people with the new ISOs): **Choose partitions** on a GPT disk booted through UEFI, with `/`,
  `/home` kept or formatted, the EFI partition kept or formatted on request, swap, delete and create in free space,
  every change listed and confirmed (`ISO.md`, "Manual partitioning"). Tested on images and with a full install
  through the wizard in a throwaway UEFI VM.
- [ ] **Manual partitioning, the rest:** resizing, more than one disk, BIOS boot and MBR disks, LUKS and LVM, other
  file systems for new partitions, and a run on real hardware beside another system.
- [ ] **Command-line tools on the new images** (requested 2026-11-05): `dnsutils` (dig, nslookup), `screen`, `mc`,
  `tcpdump`, `net-tools` (ifconfig, netstat, route) and `vim`, on the PC ISO and the Raspberry Pi image. Systems
  already installed get them from the Store or `apt`; decide whether the `lordos` package should also recommend them.
  Since 0.8.8.6: `screen`, `mc`, `tcpdump`, `net-tools` and `vim`, with `curl`, `wget`, `rsync`, `htop`,
  `fdisk`, `rfkill` and `jq`, are in one list both images read (`tools/iso/packages-tools.sh`) and are Recommends of
  `lordos`. Since 0.8.9.6.2 the list also has `bind9-dnsutils` (`dig`, `nslookup`, `host`).
- [x] The boot menu's font draws parentheses as braces ("{live}" for "(live)") in every entry: seen on the 0.8.8 ISO. GRUB draws
  the 16 px Inter bitmap without smoothing, and its 3-pixel "(" reads as "{". The entries use " · " instead (0.8.8.8).
- [ ] **LordOS Imager 0.8.8 with French** (French reached the Imager's code after Imager 0.8.6): the Mac build signed
  and notarized by the maintainer, Windows and Linux built too, then `"lordos": {"imager"}` in `package.json` moves so
  the site and the release notes point at it. It can ship on its own before 0.8.9.
- [ ] Mail attachments, a real USB disk and a real Linux app tested with the system file dialog; the portal tested when
  two sessions start at once; `results-<version>.tar.gz` collected and attached with the next images.
- [ ] Keys of laptops whose top row sends desktop actions instead of F3 and F4 (the overview, the app launcher):
  [#12](https://github.com/lordbasex/LordOS/issues/12).
- [x] **A thumbnail view in the system file dialog** (`sdk/filepicker.jsx`): a switch between the list and small
  pictures, remembered, and thumbnails by default when the dialog only accepts images (wallpaper, Notes). One change
  for every app, since 0.8.8.1 they all share the dialog: [#13](https://github.com/lordbasex/LordOS/issues/13),
  [#22](https://github.com/lordbasex/LordOS/issues/22). Done for 0.8.8.3 (`FILES.md`, "The system file dialog").

## Release 0.8.9.1 (released 2026-11-19)

- [x] **Workspaces: a window brought back from Minimized fills its slot.** Found in the scene test while taking the
  screenshots for the 0.8.9 article (2026-11-18): the window came back at its old width (923 px in a 1231 px slot).
  The tiler was right; the scene ran more than 60 tiler passes in a second, so the tiler's limit (`MAX_PASSES` in
  `themes/workspaces/tiler.js`) put the next pass 1 s later and the scene checked before it. `workspaces_scene.mjs` now
  changes Two halves to Main and side while a window is minimized, waits out the limit and checks that the window fills
  its new slot (2026-11-19). Still to do: the same check by hand on a real desktop.
- [x] **Memory at rest** (2026-11-19): 269 → 183 MB for a session with three 1080p displays, 7 widgets and a Terminal
  running Claude Code (transform rasters freed at rest, the Terminal's history growing as it fills, no huge pages for
  the static arrays). Method and data: `docs/perf/MEMORY-HEAPTRACK.md`.
- [x] **GitHub issues of 2026-11-18 and 19** (2026-11-19, `CHANGELOG.md`): Ctrl+←/→ move by word again (#201); the
  clock's calendar shows seven days a week (#197); the menu bar answers at the top edge and switches menus on hover
  (#190); each weather widget has its own city (#193); a paused Cloud account sends nothing to its provider and the Logs
  time filters work (#194); verified Cloud providers read verified again (#195); the Logs sidebar scrolls and folds
  (#199); the Control Center's Wi-Fi tile (#192); Mail's account names (#191). Still to do: screenshots on the VM and a
  check on real hardware (Wi-Fi switch and network name, a paused Google Drive account, the calendar on a 4K Pi).
- [ ] **Raspberry Pi: Flow's headless session uses more processor than 0.8.8.9's** (6.1 % against 3.4 % at rest, an
  hour each, fresh session per run; 6.2 % with 0.8.9.1). Workspaces on the same `lord-server` uses 0.06 %, so it is
  something Flow's theme keeps doing with nothing on screen. Find it.
- [x] **The 0.8.9 performance report** (`docs/PERFORMANCE-0.8.9.md`, 2026-11-19): PC and Raspberry Pi, method, the
  slideshow's cost (19.0 % of one core on three 1080p displays, 2.0 % with it off), the floor (177 MB, 0.2 %) and what
  widgets and a Terminal add, the memory work's runs, the Pi's 0.8.8.9 and 0.8.9 sessions; the CSVs in `docs/perf/`.
  The memory chart on the site and in the paper (`[[chart:…]]`, `web/lib/chartsvg.mjs`).
- [x] **Raspberry Pi with 0.8.9.1** in the same report (2026-11-19): Flow 113 MB and 6.2 % of one core, as 0.8.9;
  Workspaces, measured on the Pi for the first time, 99 MB and 0.06 %.

## Release 0.8.9.6.3 (the next pre-release; chosen by the maintainer on 2026-11-27)

- [ ] **Files: Replace / Keep Both / Skip on a name conflict** ([#263](https://github.com/lordbasex/LordOS/issues/263)),
  with **Keep Both** as the default, for copies, moves and drops; an "apply to all" for the rest of the batch. It never
  offers Replace where `lord.fs` may not write: the protected folders (`fsops_protected`) and read-only places keep
  refusing, checked again in C, not only by the dialog.
- [ ] **iCloud: choose which calendars and contacts to sync** ([#241](https://github.com/lordbasex/LordOS/issues/241));
  the plan is the item "iCloud: choose what to sync" under *Next release after 0.8.9.6.1* below.
- [ ] **Cloud: a shortcut to the existing "Encrypted folder"** (rclone crypt;
  [#265](https://github.com/lordbasex/LordOS/issues/265)) from an account's menu, and a careful export of its keys (a
  file the person saves, with a clear warning that whoever has it can read the folder). No union view of several
  remotes.
- [ ] **Text Editor: soft word wrap** ([#264](https://github.com/lordbasex/LordOS/issues/264), part 2; part 1, the
  horizontal scroll bar, is in 0.8.9.6.2): long lines wrap at the window's edge without changing the file, as a View
  option remembered per file kind, with the caret, selection and line numbers following the wrapped rows.

## Next release after 0.8.9.6.1

- [ ] **Toolkit audit** (`docs/TOOLKIT-AUDIT.md`; branches `feat/toolkit-audit`, `feat/ta-score`, `feat/ta-report`).
  Done in code: `lordos-testbench --toolkits` scores GTK 3, GTK 4, Qt 5, Qt 6 (both backends each) and a plain X11
  client from small Python harnesses in `/usr/lib/lordos/toolkit-audit/` (no new dependency); its result in the
  hardware report ("Include framework compatibility", the `toolkit:*-fail` labels, lordos.org/hardware), in
  `lordos-issue` (`--toolkits --last`) and in `tools/wl-conformance.mjs`. Left: Qt 5 and Qt 6 end to end, the X11
  rows inside a real LordOS session (dev VM screenshot), creating the 9 `toolkit:*` labels on GitHub, and turning on
  the snapshot's `toolkits` field once no supported release reads it with the old 5-field check.
- [ ] **Remote desktop (5673): improvements 2 to 5** (`docs/drafts/REMOTE-5673-OPTIMIZATION.md`; improvement 1, VA-API on the
  compositor's GPU, one frame in flight, rate and colour, ships in 0.8.9.6.1):
  2. RTP `playout-delay` (min 0, max 0) so Chrome and Edge hold no frames: 15–60 ms less click-to-pixel.
  3. GPU path: read back only the damaged region, asynchronously (fence fd), instead of a whole-frame `glReadPixels`.
  4. Damage into the encoder: convert only the changed rects to YUV, x264 `mb_info`.
  5. Packet pacing, round-trip time from receiver reports, and a cap on keyframe size.
  Decisions still open there: D1 (dmabuf + sync_file fds into lord-media for zero copy), D3 (a GPU capture mode for
  protected windows), D4 (Constrained High profile), D5 (libva directly), D6 (display picker for 5673).
- [ ] **Lord Desk** (`lordos-desk`; name chosen by the maintainer on 2026-11-25; design `docs/drafts/NATIVE-REMOTE-APP.md`).
  A native, LordOS-exclusive remote-desktop app on the go-link Desk network (signalhub, TURN, 9-digit codes, links),
  100 % compatible with the go-link Desk clients (iOS, iPadOS, Android, web viewer) unchanged; UI in the style of
  Machines; shares the capture and encode pipeline with 5673. Plan: grow `server/src/remote/rtc.c` into a shared
  `server/src/rtc/` (full ICE agent, SDP offer, data channels, TWCC), a sandboxed network helper `lord-desk-net`,
  picture/sound/input through the screen-sharing API. Decisions to take before code: the WebRTC stack (own, libjuice
  only as a fallback), the helper and its AGENTS.md entries, the screen-share prompt, unattended access and the
  device key, the go-link attribution text, and the end of the `go-link-desk-lordos` port (import its `device.json`).
  Depends on 5673 improvements 1 and 3. To do first, in go-link's repository: push `feat/lordos-app` and
  `feat/lordos-build`, which exist only on the maintainer's machine.

- [ ] **Sentinela, phase 1** (approved by the maintainer on 2026-11-23; `docs/SENTINELA.md`; branch `feat/sentinela`).
  Done in code: the rules over the Monitor's process list every 10 s (high CPU for 5 minutes, memory that keeps
  growing, a program imitating a system one, a program deleted or replaced after it started, a new autostart entry),
  a desktop notification with the closed actions, the local model through `lord-llm` (llama-server in a user and
  network namespace, Landlock and seccomp, a 0600 Unix socket, 2 cores, stopped after 2 minutes idle), the answer
  checked against a fixed schema, Settings → AI → Sentinela. Left before it ships: build, sign and publish
  `lordos-llm-qwen3-1.7b` and `lordos-llm-qwen3-4b` (`tools/llm/fetch-models.sh`, `mkdeb-llm.mjs`,
  `tools/release/apt-repo.sh` on the maintainer's Mac); the AGENTS.md entries; a check on the VM with a real
  screenshot (a notification and the Settings page) and on a Raspberry Pi. Later: the network trigger (per-process
  connections), packaged programs checked against dpkg's checksums, cancelling a model download (needs a root-side
  cancel for `pkg-install`), the engine on the GPU, the "Live statistics" board.
- [x] **Icons and files on the desktop** (maintainer, 2026-11-24; #307; built, shipped in 0.8.10,
  with an on/off switch in Settings → Desktop & Dock per style, on by default in Flow, Classic and Luna, off in
  Workspaces; `docs/DESKTOP-ICONS.md`, decisions D1–D13 approved). The files and folders of the Desktop folder, and Home, the Trash,
  the disks and network places behind their own switches, are icons on each display in all four desktop styles,
  through one SDK piece (`sdk/deskicons.jsx`, `sdk/deskiconsmodel.js`): per-display cells keyed by connector, grid
  snap, right to left, Files' selection rules, rubber band, the context menus, renaming by Enter, F2 or the slow second
  click, drag and drop to and from Files, LordOS apps and Linux apps, and widgets and each theme's own bars kept clear.
  A `.desktop` file never runs; JS never writes one. It follows the folder with the read-only `lord.fs.watch` (0.8.9.6.2)
  and `protected` in `lord.fs.stat` and `statAsync`. Left for later (`docs/DESKTOP-ICONS.md` §12): the check on VM 127 with real Thunderbird and
  Chromium drags and on several monitors, "Add to Desktop" from each theme's app launcher, undo and Quick Preview on
  the desktop, and Files watching its open folders.
- [ ] **iCloud: choose what to sync** ([#241](https://github.com/lordbasex/LordOS/issues/241); on the roadmap, not
  started). Today adding an iCloud account in Mail syncs every calendar and every address book it finds and adds an
  "iCloud – Calendar & Contacts" row to Mail's sidebar even when it carries no mail. Plan:
  - **Setup asks what to sync:** Mail (IMAP), Calendars and Contacts, each on or off; with Calendars on, the calendars
    the server lists (CalDAV discovery already reads them) as a checklist, all checked by default, so only the chosen
    ones sync. The same choices later from the account's sheet in Mail, Calendar and Contacts.
  - **A per-collection `subscribed` flag** in `lord-maild` (`server/src/mail/pim.c`, `dav.c`): kept in `pim/colls`, an
    unsubscribed collection is listed (so it can be turned on again) but never fetched or shown, and its cached items
    are dropped. The `pim/colls` line gains a field, so a **migration** reads the old line as subscribed (every
    collection syncs as today) and the old format stays readable; `mail-test` cases for the old and new lines and for a
    discovery answer with collections added or removed on the server.
  - **Labels by what is synced:** "iCloud – Calendar" when only calendars sync, "iCloud – Contacts" when only contacts,
    "iCloud – Calendar & Contacts" when both; **Mail's sidebar shows the account only when it carries mail** (IMAP on).
    Texts in all 35 languages; the same rule for any CalDAV/CardDAV account, not only iCloud.
  - Tests: the setup's model and the label rule as node tests; a scene with an account that has mail off; checked on
    the VM against a CalDAV server with several calendars before it is marked done.
- [ ] **The five X11 items at 100 % but not "complete"** (`docs/WAYLAND.md`, "Conformance"): `ewmh.wm_pid`, `xdnd`,
  `xwayland.hidpi`, `xwayland.cursor` and `xwayland.security` need tests written for each that cover every point, so
  all 28 X11 items are complete as the 48 Wayland globals are.
- [x] **Thunderbird's drag and drop ([#188](https://github.com/lordbasex/LordOS/issues/188))**: tested on VM 127 with
  Thunderbird 153 ESR on Wayland and X11; the freeze was not reproduced, and the one failure found (a message dropped on
  a Files folder copied nothing) is fixed in 0.8.9.6.1. A drop on the desktop comes with desktop icons (above). (The
  menus of [#209](https://github.com/lordbasex/LordOS/issues/209) were fixed in 0.8.9.6.)
- [ ] **Moving and resizing a window with the keyboard only** (every theme, from the Window menu: arrows move or
  resize, Enter keeps, Esc goes back), for people who can't use a pointer.

## Release 0.8.9.6.1 (released 2026-11-25)

An update of the package through the Store and `apt` (`CHANGELOG.md`, "0.8.9.6.1-beta"); no new images, and Machines'
LordOS card is unchanged.

- [x] **Monitor → GPU: why NVIDIA data couldn't be read, and Copy report** (`MONITOR.md`, "NVIDIA"); `lord-nvgpu` counts
  what its sandbox refuses (`SECCOMP_RET_TRAP` for this helper only, still EPERM, nothing new allowed). Left: reports
  from NVIDIA owners (asked on #235, #224 and #157).
- [x] **Diagnostics:** `lordos-testbench --globals` against the 48-protocol table generated from
  `docs/wayland-protocols.json`; `lordos-issue`'s Wayland and X11 section and `--app` (a scrubbed Wayland log, no
  keycodes); `lordos-sysreport`'s display engine facts through the DRM uapi.
- [x] **Remote desktop (5673), improvement 1:** VA-API on the compositor's render node, one frame in flight, following
  the bit rate, BT.709 tags (`REMOTE.md`). Improvements 2 to 5 are in the next release's list.
- [x] **Fixes:** Monitor's seal tooltip under a group row's summary; Files' rename field moving the grid;
  Workspaces' top band in right-to-left languages and narrow screens; a Thunderbird message dropped on a Files folder
  (#188); Check This Account on pCloud (#243); `firmware-mediatek` (#227) and `firmware-intel-graphics` as Recommends;
  the CPU microcode as a Recommends, so `lordos` installs on a Debian without `non-free-firmware`.

## Release 0.8.9.6 (released 2026-11-25)

An update of the package through the Store and `apt` (`CHANGELOG.md`, "0.8.9.6-beta"); no new images.

- [x] **Monitor → GPU, redrawn** (`MONITOR.md`, "GPU"): a chip per GPU, load, temperature, power, fan or RC6 idle,
  clocks and the PCIe link, use per engine over three minutes, memory by kind of process, the processes on the GPU and
  "AI on this computer"; `/proc` walked every 5 s (about 0.45 ms a second on the RX 580 PC). **NVIDIA through
  `lord-nvgpu`** (approved 2026-11-24): the sandboxed helper that alone loads NVML, numbers only. Left: run it on NVIDIA
  hardware and check its sandbox there with `strace` (in development).
- [x] **Workspaces' bar** (`WORKSPACES.md`): open and minimized windows of the activity on each display, launches
  that land on the display, activity and slot they came from (Chrome's profile picker included), late-parent dialogs
  over their parent, browser profiles for Chrome, Chromium, Brave and Edge with `lord.apps.launchProfile` (approved
  2026-11-24), ❖` through an app's windows, and the FileChooser portal at version 3 so Chromium-family browsers use
  LordOS's dialog for Open and Save as. Left: a screenshot on real monitors.
- [x] **Files**: rename by a slow second click or F2 (`sdk/slowclick.js`), rubber-band selection
  ([#233](https://github.com/lordbasex/LordOS/issues/233)).
- [x] **Voice in French, German, Italian and Dutch** ([#215](https://github.com/lordbasex/LordOS/issues/215)): Standard
  and HD models, the voices Estelle, Juergen, Giovanni and Daan, numbers, dates and times read in each language, a pop-up
  language picker; the `lordos-voice-*` packages of version `2026.11.24` and the seven-language previews, signed and
  published by the maintainer with the release. Left: a whisper.cpp round trip for the four languages.
- [x] **The login and lock screens at the desktop's scale, set by an administrator**
  ([#242](https://github.com/lordbasex/LordOS/issues/242); `DISPLAYS.md`). Left: a screenshot on the VM.
- [x] **Notes** ([#238](https://github.com/lordbasex/LordOS/issues/238)): attachments open alone and never run a
  program, + New Note, inserting from the reading view, the sticky note's emoji picker, links that can't reach out.
- [x] **A mouse's Back and Forward buttons in LordOS's own apps** ([#234](https://github.com/lordbasex/LordOS/issues/234)).
- [x] **Cloud**: each file moving now with its percentage ([#244](https://github.com/lordbasex/LordOS/issues/244)), empty
  files and folders no longer "coming down" ([#240](https://github.com/lordbasex/LordOS/issues/240)), Check This Account
  on pCloud (#243). **Backups** restores several files and folders at once
  ([#231](https://github.com/lordbasex/LordOS/issues/231)).
- [x] **Machines toward its full checklist** (`VIRTUALIZATION.md`): encrypted machines, disposable sessions for any
  machine, raw disks and Export; this computer's USB devices and camera (`vm-usb-allow`, only the person at the seat);
  machine groups and the Whonix (Tor) card with its isolation layers; All Displays; each machine its own firewall row;
  Start Linux directly, Guest can see, `machines migrate`; Vulkan for Linux guests; vCPU pinning and a guest performance
  profile; Send to LordOS, the agent's shell and the Guest Tools disc; QEMU in its own namespaces and non-dumpable, a
  seccomp allowlist, nothing it writes executable; every card run to the installed login on amd64 and the Raspberry Pi 5.
- [x] **The Store**: each origin's shop first with its own Installed and Settings, Store → Installed across every
  package system, LordOS apps as LordOS's own store.
- [x] **lord-web on WPEPlatform with LordOS's WPE WebKit 2.54 for Debian 13**
  ([#142](https://github.com/lordbasex/LordOS/issues/142); `WPEWEBKIT.md`): the backend interface and LordOS's rebuild of
  Debian's 2.54.3 with WPEPlatform (no DRM backend, no `libinput`/`libudev`), its source next to the binaries in the
  APT repository. Left: running WebKit on arm64 on the Raspberry Pi 5 (in development), and every web app feature on
  the VM (below, "lord-web on the new WPE API").
- [x] **The Claude Security review of 2026-11-24, all 16 findings fixed**: `vm-usb-allow` at the seat only (F1, F3), the
  `machines` command's guest text and `apply` (F2, F8, F11), the encrypted machine's key hand-off (F4), `lord-web`'s
  shared-memory frames (F5), the test scripts' `/var/tmp` folders (F6, F7, F12, F14, F15, F16), a LordOS guest's agent
  port for its administrators (F9, F13, migration 013) and Monitor's signed seal (F10).
- [x] **From GitHub reports**: menus of X11 apps ([#209](https://github.com/lordbasex/LordOS/issues/209)), a fullscreen
  video in Firefox ([#232](https://github.com/lordbasex/LordOS/issues/232)), Screenshots' Options menu
  ([#237](https://github.com/lordbasex/LordOS/issues/237)), region names ([#239](https://github.com/lordbasex/LordOS/issues/239)),
  MediaTek Wi-Fi on the live ISO ([#227](https://github.com/lordbasex/LordOS/issues/227), with the next ISO).

## Release 0.8.9.5 (released 2026-11-23)

An update of the package through the Store and `apt` (`CHANGELOG.md`, "0.8.9.5-beta"); no new images.

- [x] **Wayland conformance 48 of 48** (`WAYLAND.md`, "Conformance"; `tools/wl-conformance.mjs`): every advertised
  global at 100 %, all 48 "complete", with new protocols (colour management and representation, explicit sync,
  `fifo-v1`, `commit-timing-v1`, tearing control, content type, tablets, `drm-lease` for VR headsets only if allowed,
  pointer warp, toplevel icons, idle notify, tab tear-off, toplevel tags, the bell, session management, background
  blur, `wl_fixes`, xdg-shell 7 and newer versions); X11 at 100 % for 28 items (23 complete); the results on
  lordos.org's protocol table and its conformance page (lordos.org/wayland-conformance/). Left: five X11 items not
  complete ("Next release after 0.8.9.5").
- [x] **`wp_fifo_manager_v1` passes every conformance run** (it was about 91 % in some runs on a loaded PC): without a
  monitor a frame drawn late let the next come 1 to 7 ms after it; the software vblank (`server/src/softpace.h`,
  `GPU.md`) restarts its grid from a late frame and waits half a refresh after a frame painted slowly. Old pacing 12
  of 12 runs failed; fixed, 35 of 35 with a busy loop on every core (`tests/softpace_test.c`).
- [x] **`xdg_session_manager_v1` passes every conformance run** (it was about 97 % in some runs on a loaded PC): a
  window maximized the whole time it was open is restored too (`xs_top_note`, `server/src/wl/xsstore.c`); the new
  check `session.toplevel_restored_maximized` failed 12 of 12 runs under load before and passed 35 of 35 after.
- [x] **Always on top in every theme** (`WINDOWS.md`): stacking apart from focus in the SDK; X11's ABOVE/BELOW honoured.
- [x] **LordOS Studio** (`CAMERA-STUDIO-PLAN.md`, phases 0–3; exceptions E-S1 to E-S7): background blur and pictures,
  video backgrounds, green screen, Auto Framing, Face Light, filters, Retouch, Mic Mode with Noise Reduction, the
  camera for every app through v4l2loopback with a guided Secure Boot (MOK) enrolment, OBS's virtual camera beside it.
  Not yet tried on real hardware: the virtual camera in browsers and OBS, the MOK flow, Mic Mode in a real Meet call,
  the Raspberry Pi.
- [x] **Machines** (`VIRTUALIZATION.md`, `MACHINES-GPU.md`): Windows 11 machines with an unattended install and the
  LordOS tools for Windows, apps mode with its status item and controller panel, a LordOS card,
  sound and microphone, forwarded ports and Bridged and Host-only networks, 3D for Linux machines, Intel GVT-g with
  LordOS's own GOP option ROM, the Keys panel, Capture mouse, the `machines` command, a transfer folder, the clipboard
  on demand, and a picture at the guest's full rate.
- [x] **The Store and Flathub** (`FLATPAK.md`): Flathub's home with collections, categories and subcategories;
  Popular, Trending, Recently added and updated, app of the day and of the week through `lord-fetch` (E10); Chromium
  and Electron apps from Flathub; the Store arranged by where apps come from; long lists that load as you scroll.
- [x] **Security and privacy**: theme switches after a package update without logging out (`codesig_reload`); one
  capture indicator that names every program; every password surface protected from capture; Screenshots' `screen`
  permission allowed from the start (#219).
- [x] **From GitHub requests and reports**: window options in Appearance (#151, #219), backup destination and
  exclusions in the file dialog (#200), clipboard snippets (first step of #205), Print Screen's action (#202), the
  clipboard panel's scrolling and arrows (#203, #204), the wallpaper from anywhere (#219), Classic's apps by
  category (#210's idea), Cloud fixes (#206–#208, #216, #217), the screen back after sleep (#214), Files' drag in big
  folders (#218), Browsers' Done note (#222), hardware reports (#212, #221, #224).
- [x] **Celeste**, a community theme (`themes/celeste`); `lordos-fetch` behind `fastfetch` and `neofetch`.

## Release 0.8.9.4 (released 2026-11-20)

- [x] **Flatpak apps from Flathub** (`FLATPAK.md`, `CHANGELOG.md`): Store → Flathub (turn on, verified catalog, what
  each app declares and what LordOS does about it, install, update, remove), Settings → Flatpak (space, remove
  completely), every app in its own root-owned scope and LordOS's view under the Firewall and restrictions, LordOS's
  own sub-sandbox service, X11 for unrestricted apps. x86-64 only. The automated test plan passes its 31 checks; a
  security review's four findings were fixed before the release. Left for later: Electron/Chromium apps, the
  Raspberry Pi 5.

## Release 0.8.9.3 (released 2026-11-20)

- [x] **The per-app firewall applies its rules again** (`CHANGELOG.md`): the 0.8.8.6 to 0.8.9.2 PC (amd64) packages were
  built without clang, so `lord-netperm` had no BPF programs. Found while testing Flatpak on VM 127; `tools/iso/mkdeb.sh` now
  refuses such a build.

## Release 0.8.9.2 (released 2026-11-19; the clipboard items move to the next update)

- [x] **A restricted Linux app starts from the desktop again** (released as 0.8.9.2 on 2026-11-19, `CHANGELOG.md`): the
  launcher's child re-executes itself (`lord-server --launch-view`) to build the view, since lord-server isn't dumpable
  after dropping from root. Found while testing Flatpak in a session on VM 127.
- [x] **Clipboard history scrolls by itself under the pointer** ([#204](https://github.com/lordbasex/LordOS/issues/204);
  fixed in 0.8.9.5 with [#203](https://github.com/lordbasex/LordOS/issues/203), `CHANGELOG.md`).
  The full panel (❖⇧V, `sdk/clipboard.js`) draws a window of 16 entries around the selected one, and hovering an entry
  selects it: with the pointer resting near the top or bottom edge, the selection moves, the window slides, another
  entry comes under the pointer and the list keeps sliding. Make the list scroll as a list, and let hovering select
  only when the pointer really moves. Probably the same cause as
  [#203](https://github.com/lordbasex/LordOS/issues/203) (↑ ↓ seem not to work): the entry left under a still pointer
  takes the selection back after each arrow. Check both on the VM with a long history.

## Before 1.0

- [ ] **Cube: read a community style's own aquarium models without blocking** (follow-up to 0.8.10.1; the maintainer
  kept the 1 s budget for 0.8.10.1 on 2026-12-07). Today `aquacomm_prefetch` (`server/src/cube/aquacomm.c`) reads them
  all through `lord-model` in one blocking pass of at most 1 s (`aquarium.c` `AQUA_COMM_BUDGET_MS`, below the 2 s stall
  watchdog), inside a preparation step that is otherwise at most 4 ms; on slow hardware a full pack can be partly
  skipped for LordOS's own models. Make it a set of `lordmodel_start`/`lordmodel_poll` jobs polled between frames like
  the signed models in `prep_models`, and give it back the full 3 s budget in wall-clock time.

- [ ] **Installing native apps (`.lpk`) from other authors** (maintainer's decision, 2026-11-30: not for now, taken up
  again for 1.0). Since 0.8.10 `lord-server` installs only LordOS-signed packages (`sig_install_allowed` in
  `server/src/sec/sign.c`, `lpk.notLordOS`; `NATIVE-APPS.md`, `SIGNING.md`), and Store → LordOS apps no longer lists
  `.lpk` files. Apps installed before keep working and can be removed. For 1.0: decide which levels install (Verified
  author, Signed, Unsigned), how a person is warned, whether app makers get a developer mode to install their own
  unsigned build, the signed app repository, and the claims on the site and in the paper.

- [ ] **Signing in with a security key** (approved by the maintainer on 2026-12-28 with its design, [LOGIN-KEY.md](LOGIN-KEY.md); the version
  after 0.8.10.6; nothing built). In Settings → Users, each account chooses: password, password **and** key, or password **or** key with its
  PIN. For the login and lock screens and the text consoles, with several keys and a recovery code. "And" doesn't ship before the remote
  desktop, PAM and packaging parts, or a text console would go around it.

- [ ] **Backups to a server or a cloud account** (approved by the maintainer on 2026-12-29 with its design, [BACKUP-JOBS.md](BACKUP-JOBS.md)
  sections 4, 6.6 and 8; the version after 0.8.10.6; nothing built). A job's destination can be an account of Settings → Cloud: a NAS or a
  server over SFTP, S3 storage, WebDAV, OneDrive and the others. It uploads by itself on the job's schedule, always encrypted, and deletes
  only the old backups that the same job made there.
  - [ ] It ships when 100,000 files have gone up, changed for a week and come back on another computer with only the account and the recovery
    key, on two providers; with the network cut at any moment, and a full account.
  - Ideas still to be decided, with pictures first: earlier versions of a file from Files' menu; "Back up and eject" for a disk that is kept
    in a drawer; a button that checks that the backups are whole.

- [ ] **Japanese: whole sentences right at the first Space** ([#537](https://github.com/lordbasex/LordOS/issues/537); approved by the maintainer
  on 2026-12-29 after a study; the version after 0.8.10.6; nothing built). The open data of Google's Mozc (words, costs and which word follows
  which) read by LordOS's own input method, in C: no new program, library or process, and nothing else sees what is typed. On 304 phrases never
  used for tuning, 101 come out right today, 262 with the data in a prototype, and 262 with Mozc's own engine.
  - [ ] The data in a package of its own (10 to 12 MB) that comes with the Japanese language, with the notices of its licences. SKK's dictionary
    stays for whoever doesn't have it.
  - [ ] The file read ahead on a thread of its own (from a cold disk the first phrase took over a second), and its reader checked with damaged files.
  - [ ] What the person chose before still comes first, unless the words around say otherwise.
  - [ ] Both sets of phrases, with every accepted spelling, as a test for each change of the data; read by somebody who speaks Japanese; and
    measured on a Raspberry Pi 4.

- [ ] **Encrypt this computer from the installer** (asked for by the maintainer on 2026-12-28; after 0.8.10.6, no release
  assigned, nothing built). On "Erase the disk", **Encrypt this disk**: off at first, with a password and a recovery key,
  LUKS2, the same format as the safes. The design, its limits and the order of the work are in
  [ENCRYPTED-DISKS.md](ENCRYPTED-DISKS.md), section 10; its root part (S7) still needs approval.
  - [ ] The keyboard at the start screen is the one chosen in the installer, and the screen says which one it is.
  - [ ] The start screen's password field, tried with a real encrypted disk.
  - [ ] The installer: password, recovery key, UEFI and BIOS, and a kernel update afterwards.
  - [ ] Speed on an NVMe disk, a mechanical disk and an old computer without AES instructions.
  - [ ] Opening it with a security key at start (needs `dracut` in place of `initramfs-tools`).
  - [ ] Raspberry Pi, after measuring the Pi 4, which has no AES instructions.

- [ ] **Desktop extensions (under study, not scheduled).** [EXTENSIONS.md](EXTENSIONS.md) is a study of JS-only
  desktop extensions (2026-12-03): nothing is built and no release is assigned; it is decided after a small prototype
  and the community's proposals.

- [x] **Clipboard Snippets, first step of [#205](https://github.com/lordbasex/LordOS/issues/205)** (approved by the
  maintainer on 2026-11-22; `SPOTLIGHT.md`, `CHANGELOG.md`): a Snippets tab in the full clipboard panel (❖⇧V) with
  named texts the person keeps, edits, renames, reorders and deletes, pasted like a history entry; "Save as snippet" on
  a history entry. Kept in `~/.local/share/lordos/clipboard/snippets.json`, 0600 in a 0700 folder.
- [ ] **Global keys that paste a snippet** (the rest of
  [#205](https://github.com/lordbasex/LordOS/issues/205)). Needs its own design and security review first: a key
  must never override an app's own shortcut (Linux apps included), never capture keys typed into another app, detect
  and refuse conflicts with the system's, the apps' and the other snippets' keys, and paste only into the focused
  field through the same path as ❖V. Also per-snippet enable/disable.
- [ ] **Monitors on a second graphics card** ([#186](https://github.com/lordbasex/LordOS/issues/186)). On laptops whose
  HDMI or DisplayPort is wired to the discrete GPU (Legion Y530: GTX 1060), lord-server drives one card, so that port
  stays dark. Drive the outputs of a second DRM device (scan out a copy of the shared buffer, or compose per card),
  per-card in Settings → Displays, with the NVIDIA opt-in driver (docs/NVIDIA-PLAN.md) and with AMD/Intel hybrids.
  Large; after the 0.8.9.x series.
- [ ] **lord-web on the new WPE API (WPEPlatform)** ([#142](https://github.com/lordbasex/LordOS/issues/142), maintainer's
  decision 2026-11-15: it will be done, before 1.0; 2026-11-23: on LordOS's own wpewebkit 2.54 backport for Debian 13
  with both APIs on). The legacy API lord-web uses (libwpe, wpebackend-fdo) is deprecated upstream and already missing
  on some distributions; Debian 13 keeps it for its whole life. **Done (0.8.9.6):** the backend interface
  (`server/src/web/webback.h`) with the legacy code behind it unchanged and a WPEPlatform backend of lord-web's own
  (`webback_platform.c`: our buffer path, dmabuf and shm, input, scale, cursor, clipboard, screen; the IME and drag and
  drop are lord-web's own on both), `mk/web.mk` choosing it, and `build/web-backend-test` passing on both backends
  (Debian 13's 2.48.3 and sid's 2.54.3) plus lord-web in a headless weston on 2.54.3 (shm and dmabuf), and LordOS's own
  2.54.3 build for Debian 13 (`2.54.3-1~lordos13+2`), with which both backends pass `web-backend-test` and the probe test
  on amd64. **Left:** run WebKit from the arm64 build on the Raspberry Pi 5 (in development); the backport packages are built by `tools/pkg/build-wpewebkit.sh` and published with their source in the LordOS APT
  repository ([WPEWEBKIT.md](WPEWEBKIT.md); from then on LordOS rebuilds them for every WebKit security release); then re-test every web app feature on the VM and the PC (keys and IME with a
  real input method, touch, the clipboard both ways, drops, the context menu, downloads, notifications, the developer
  tools, fractional scale on a real output), ship lordos-web built on WPEPlatform with the backport, and drop the
  legacy backend once no supported LordOS has 2.48. Watch trixie's wpewebkit security updates until then. With it comes real
  dark mode for web apps (maintainer, 2026-11-15): set `prefers-color-scheme` through the new API so CSS `@media`
  rules follow too, then bring back each app's Appearance (Light and Dark), held back until then (`WEBSCHEME_PER_APP`
  in `server/src/web/webscheme.h`, `COLOR_SCHEMES_AVAILABLE` in `sdk/webappsmodel.js`, `webAppearanceItem` in the app
  menu; docs/WEBAPPS.md, "Each app's Appearance").
- [ ] **Each session in its own systemd unit** ([#140](https://github.com/lordbasex/LordOS/issues/140), maintainer's decision
  2026-11-15: before 1.0 and before Debian 14). With systemd 258 or later, `systemctl restart lordos` fails while
  sessions are alive (EBUSY): move each session out of `lordos.service` into a delegated `lordos-session-<uid>.scope`
  (fixed `systemd-run --scope` from lord-sessiond's root child, or StartTransientUnit), and adapt the cgroup
  delegation and the app scopes inside it. Meanwhile (0.8.8.10) the restart works on 258+ without moving anything:
  `lord-sessiond --release-cgroups` (ExecStartPre) turns the controllers off for the start and the new lord-sessiond
  turns them on again with the noted limits (docs/SESSIONS.md, "cgroups"); this item stays for the cleaner layout
  (no controller round trip, the firewall's attach point and `sec/appid.c`'s trusted path reviewed with it).

- [x] **Monitor → Network, second generation (0.8.5)** — done 2026-10-19 on VM 118, see
  `MONITOR.md` ("Network, second generation", "The menu bar network item", "Blocklists") and
  `FIREWALL.md` ("LordOS components in their own scopes", "The essential system services",
  "Blocklists", "The modes"). Our own design; same function as the
  best per-app firewalls, no copied look or names.
  - **Native apps as their own rows:** every built-in component that uses the network gets a row
    with its name and icon, backed by its own process and cgroup so rules are enforced by the
    kernel: Mail (`lord-maild`, also the Calendar, Contacts and Reminders sync), Store and
    updates (the package engine), Remote desktop, Printers, VPN, and the Terminal (its programs in
    their own scope, shown as "Terminal" with the program's name). Apps that never touch the
    network (Calculator) don't appear. Essential system traffic (DNS, time, DHCP) is shown but
    can't be blocked; blocking Store and updates warns that security updates stop. Goal: the
    "LordOS" row near zero; anything left gets its own process.
  - **A tree with traffic everywhere:** app → its domains and IPs (and ports under them), each row
    with sent and received bytes, a small up/down activity meter and its allow/deny switch
    (domain rules from the row, e.g. deny one tracker and keep the site). "N more…" folds long
    lists.
  - **Left column view selector** (a pop-up button): group by app, domain, IP, port or country;
    direction filter (all, incoming, outgoing); protocol filter (all, TCP, UDP/QUIC); status
    filter (all, allowed, denied, with rules); sort by name, most traffic, least traffic, most
    recent, most connections. Remembered per user.
  - **Search with tokens:** typed search turns into chips for app, domain, IP/CIDR, port,
    protocol, country and city, combinable (an app chip plus a domain chip).
  - **Time range:** the traffic histogram (sent up, received down) with zoom and back/forward by
    hour, day and week; the list follows the selected range.
  - **Menu bar network item** (optional, off by default): live up/down rate in the status area;
    its panel shows the sent/received graph of the last minutes, recent network activity by app,
    "Recently denied" with a count, quick controls (firewall mode: ask, allow silently, deny
    silently; rule profiles such as Home/Public) and a link to the Monitor.
  - **Blocklists:** a curated catalog of public lists by topic (malware, advertising, trackers),
    domain- and IP-based, each with its licence checked before inclusion; enable with a checkbox,
    entry counts shown, daily updates downloaded over HTTPS by an unprivileged fetcher with size and
    format limits, parsed strictly, compiled into the existing domain/IP rule maps; custom list
    URLs allowed. Lists never override a user's explicit allow rule.
  - Performance budget measured as in 0.8.3 (no visible cost with thousands of list entries).
  - **Done as described, except:** no city chip and no grouping by city (no city-level IP database
    with a compatible licence); a history window lists apps only (the history never keeps
    destinations); the switches are on destinations, not on single ports; the menu bar item offers
    allow silently / deny silently / off (the ask mode doesn't exist yet) and no rule profiles
    (0.8.5); "Recently denied" counts the last ten minutes.
  - [ ] Test Mail's and the printers' connectors against a real mail server and a network printer
    (the same connector was tested live with the blocklists); a laptop's real DHCP and VPN rows.
  - [ ] The per-packet cost of the per-port accounting (+0.6 µs at 104,000 packets/s): find it.

- [ ] **Firewall rules manager (its own release after 0.8.5)** — a "Rules" section in the Monitor (our own design):
  - **Sidebar:** All rules, Active, Denied, Recently modified, Recently used, Temporary, Unapproved
    (rules created silently, waiting for review, with a count); then Rule groups, Blocklists and
    Profiles, each with an on/off checkbox.
  - **Table:** process (with icon; "Any process" for global rules) → its rules, each with an
    enable checkbox, allow/deny icon, a readable sentence ("allow outgoing connections to domain
    example.org"), lock for system rules, a tag for the group it belongs to; detail panel with
    the app's identity (path, package, signature check), priority, owner, the rule's usage
    statistics (times applied, last used) and an editor.
  - **Rule scope:** app → servers, domains, IP/CIDR, ports and port ranges, protocol (TCP, UDP,
    ICMP), direction (outgoing, incoming, both), local network only; durations (forever, until
    the app quits, until restart, once, for N minutes); actions beyond allow/deny: notify, play a
    sound (optionally scaled by traffic volume).
  - **Identity that survives updates:** Linux apps identified by their Debian package and
    `.desktop` id (not a versioned path); system code by LordOS's signed manifest; rules don't
    break when an app updates.
  - **Rule groups:** local groups by topic, and subscriptions to remote rule-group files over
    HTTPS (validated, size-limited, unprivileged fetcher, never able to allow what a local deny
    rule denies), switched on/off together.
  - **Profiles:** sets of rules and groups (Home, Work, Public…), switched by hand, from the menu
    bar item, or automatically by Wi-Fi network / connection; "effective in all profiles" rules.
  - **Tidy up:** flags invalid rules (app no longer installed), redundant ones (covered by a
    broader rule), never-used ones, and suggests new rules from what was recorded silently.
  - **Quick filters** in the search field (deny rules only, temporary, from a group) and
    import/export of rules as JSON.
  - **Encrypted DNS:** DNS over HTTPS / TLS for the system resolver, with a short list of
    privacy-respecting resolvers to choose from and a custom one (Settings → Network, shown in
    the Monitor).
  - **Command line:** `lordos-fw` to list, add and remove rules, switch profiles, export, and log
    allow/deny events, through the same validated API as the Monitor (no root shortcut).

- [x] **System Information (released in 0.8.5-beta, 2026-10-27; the open sub-items remain)** — design in `BENCHMARK.md`. A native app (`apps/sysinfo`,
  also About LordOS → System Report…) with every piece of hardware detected and what LordOS uses:
  each GPU as separate layers (device, driver, DRM, render node, EGL context, composition, scanout,
  video decode and encode), the services, a Compatibility panel, and the paper's claims checked on
  this machine, each marked *configured* or *effective* (a probe app tries what must fail). JSON
  and Markdown reports with preview, built from an allow-list of fields. The logic lives in
  `server/src/sysreport/`, shared by the app, the `lordos-sysreport` command and tests.
  - [x] collector, `pci.ids`/`usb.ids`/EDID readers, fake-sysfs fixtures, anonymization test,
    `lordos-sysreport report` (2026-10-26);
  - [x] the GPU's live layers (EGL, composition, scanout) through `lord.sysinfo` (2026-10-26);
  - [x] the read-only `hw-memory-modules` admin action (2026-10-26);
  - [x] Overview, Hardware and Compatibility tabs (en, es, pt; 2026-10-26; right to left not yet checked on screen);
  - [x] Checks part 1: what lord-server sees itself, configured and effective (2026-10-26);
  - [x] Checks part 2: the Sandbox Probe tries what must fail (app sandbox, helper sandbox, broker, scope; 2026-10-26);
  - [ ] a connection refused by the per-app firewall (an app with network access and a temporary rule);
  - [x] reports: the Report tab with the exact text, Copy and Save to Documents (2026-10-26);
  - [ ] first real reports from the RX 580 PC, and a full report from the Pi 5 with a monitor (LordBench has measured
    the Pi 5 on its monitor, `BENCHMARK.md`; System Information's report from it is not published yet).
  - [ ] from the live USB without installing: a *Check this computer* boot entry, reports marked
    live, nothing written to the computer's disks, saved to a removable drive; the installer shows
    the Compatibility summary before installing.
- [x] **Files: this computer and every disk (released in 0.8.5-beta, 2026-10-27; approved 2026-10-25)** — a "This computer"
  place named after the machine: the system's root folder, **read-only and as the user** (what the
  user can already read; folders they can't read show a lock; writing stays limited to the home
  folder and the user's mounts), and every disk and partition, mounted or not, with size and free
  space; a click mounts it through the existing `disk-mount` action (internal disks ask for an
  administrator, removable ones don't), plus unmount and eject. **No "as root" mode** (decided: it
  would be generic root file access from the interface); "Open in Terminal here" for `sudo` work.
  *Implemented (not yet checked on screen):* the place, read-only `lord.fs` outside the writable
  roots (`fsops_readable`, without `/proc`, `/sys`, `/dev`, `/run`), the lock, unmounted disks that
  mount on a click, ⏏ to eject or unmount. "Open in Terminal" came in 0.8.7. *Left:* size and free
  space per disk in the sidebar.
- [x] **Files: network shares (released in 0.8.7-beta; approved 2026-10-25)** — SMB and NFS shares
  found with mDNS or typed ("Connect to server…", `smb://host/share`), mounted by the kernel through
  one new closed admin action, `share-mount` (host, share and user validated; the password on
  standard input, never in argv; fixed options `nosuid,nodev` and the user's uid; only under
  `/media/<user>/`), the password in the keyring, the mount's traffic as its own firewall app.
  *Built (0.8.7, `FILES.md`, "Network"):* Files → Network, the sandboxed helper `lord-lan`, listing
  shares and exports, `share-mount` and `share-unmount`, the keyring, the `lan` connector for the search inside a
  session (`FIREWALL.md`, "Files → Network and the connectors"), Connect to Server and listing shares with a password.
  *Can't be done as written:* the mount's traffic as a firewall app (the kernel's client has no cgroup of an app).
  *Not built:* IPv6.

- [x] **Voice, phase 4 — more languages** (`VOICE.md`; French approved on 2026-11-22,
  [#215](https://github.com/lordbasex/LordOS/issues/215)): French, German, Italian and Dutch, released in 0.8.9.6
  (models, voices, numbers written out as words, Settings → AI → Voice); left: a whisper.cpp round trip like Spanish's. LordOS's own
  voice is phase 5.
- [x] **Flatpak and Flathub — approved 2026-11-19, phase 1 released in 0.8.9.4 (2026-11-20)** (`FLATPAK.md`; the seven exceptions E1–E7
  in `AGENTS.md`). Phase 1, x86-64 only: a Flathub switch in the Store (installs `flatpak` without Recommends, masks
  its root helper and portal), the `verified` catalog through a sandboxed parser, install/update/remove per user, the
  launcher in its root-owned `app-lordos-fp-<id>.scope` with LordOS's restrictions, firewall, Monitor and Privacy for
  `flatpak:<id>`, and the VM test plan (run 2026-11-20; automated as `server/tests/fwflatpak/flatpak.sh`). Built after
  the test plan: LordOS's own sub-sandbox service (E9; GNOME apps that load images through glycin need it), X11 for
  unrestricted apps, Settings → Flatpak with "Remove Flatpak completely". Phase 2: LordOS's portals for Flatpak callers,
  the Raspberry Pi 5. **Electron/Chromium apps: done, released in 0.8.9.5 (2026-11-23)**: the Spawn runs through
  the app's Spawn helper in its own view and Landlock domain, so bubblewrap joins the app's namespaces; the Store marks
  them no more (checked with Whatsie, Chromium and FreeTube; `docs/FLATPAK.md`, "Sub-sandboxes"). History: a Flathub section in the Store. On
  2026-10-27 the maintainer decided not to implement it for now: the priority is the system's stability, and Flatpak
  would add complexity (bubblewrap, OSTree, portals, seven new exceptions to `AGENTS.md`) and future problems. The
  design review is kept as documentation (`FLATPAK.md`); nothing is built until the maintainer decides whether to
  do it at all. On 2026-11-15 (GitHub #164) the maintainer confirmed: no Flatpak support for now; it may be
  considered for 1.0.0, not before. The review was checked again on 2026-11-19 against 0.8.9.1 and Debian 13's
  security updates (`FLATPAK.md`, "What changed since 2026-10-27"). Today LordOS neither uses nor integrates
  Flatpak, and its rules keep isolation as LordOS's own code (no bubblewrap/flatpak for `.lpk`). What
  has to be solved so Flatpak apps follow LordOS's security model:
  - **Identity and the firewall:** `flatpak run` moves the app into its own transient
    `app-flatpak-<id>-*.scope` under `user@`, where `lord-netperm` treats it as an escape and applies
    the per-user union, not that app's rules. Flatpak apps must start through LordOS's launcher in
    LordOS's app scope (a root-owned `app-lordos-fp-<id>.scope`, `FLATPAK.md`) so Monitor, the firewall and the
    device restrictions see them as themselves; device-restricted apps have no session bus, which
    `flatpak run` needs today.
  - **The launcher:** their `.desktop` files live in `/var/lib/flatpak/exports/share/applications`
    and `~/.local/share/flatpak/exports/share/applications`; adding a launch path is an `AGENTS.md`
    exception that needs its own review.
  - **Permissions:** each app declares its own (often the whole home, X11, every device) and asks
    through xdg-desktop-portal, which LordOS doesn't run; they would need to be shown and limited in
    Settings → Privacy, and a LordOS portal backend would route file, screen, camera and microphone
    requests to LordOS's own prompts.
  - **Installing:** per user (`--user`, no root), so no new admin action; the Flathub remote pinned by
    its key, and its signed appstream data (not the website's API) as the Store's catalog, through a
    network path that needs approval like `lord-fetch`.

- [x] **Steam in the Store's Commercial section (needs multiarch)** — *Released in 0.8.8.9-beta (approved by the
  maintainer on 2026-11-15; tried on one LordOS system, the maintainer's PC with an AMD Radeon RX 580, where Lost Ark,
  a Windows game, runs through Proton):* the closed admin action `pkg-foreign-arch i386`,
  i386 lists from Debian and from Valve's repository, the index and dpkg's status keyed by (name, architecture), the
  Multi-Arch rules in the resolver with `Multi-Arch: same` pairs kept at one version, a catalog entry whose vendor
  package owns its source, and Steam in Store → Commercial and Store → Games (`PACKAGES.md`, "Multiarch").
  The original item: Debian 13's `steam-installer`
  (contrib) depends on `steam-libs-i386`: 72 i386 packages with `--no-install-recommends`, after
  `dpkg --add-architecture i386` (checked in a `debian:trixie` container, 2026-10-27). LordOS's package
  engine is native-architecture only today (`binary-<native>` and `binary-all` indexes, foreign
  packages skipped, `:i386` qualifiers dropped). Needs: a closed admin action for the one fixed value
  (`pkg-foreign-arch i386`), an index and status keyed by (name, arch), the Multi-Arch rules in the
  resolver (same arch by default; `foreign`, `allowed` with `:any`, explicit `:i386`), co-installable
  `Multi-Arch: same` packages and dpkg called with `name:arch`.

- [x] **LordBench (first part released in 0.8.6-beta, 2026-10-30; the open items moved to 0.8.7)** — `BENCHMARK.md`. Workloads in the sandboxed `lord-bench` helper
  (CPU and LordOS's own work, memory, GPU, compositor, video, storage, sustained load); peak
  performance and desktop impact measured apart; frame times against the refresh rate actually in
  use; stops on the hardware's trip points and throttling; every result records its conditions;
  three verdicts (performance against several reference machines, compatibility, stability), no
  single score; results versioned.
  *Built (2026-10-27):* the `lord-bench` helper, CPU, memory, GPU, storage and sustained workloads,
  the thermal, throttle and battery guards, the boot history and System Information → Performance are built
  (`BENCHMARK.md`, "Built so far"), and so are the video workloads (software decoding, the remote desktop's
  encoders), the desktop-impact mode (the compositor's frame times alone and under a low-priority load), the N-boot
  test, the pointer-to-screen latency, `lordos-sysreport bench` and the Pi 5 reference. *(2026-10-28)* Also built:
  LordOS's own interface work as workloads (layout and paint of a fixed 1920×1080 scene with the engine's real
  code, one core and with the paint threads, and shaping fixed paragraphs in five scripts, with the fonts built
  into the helper; VM 116: 37.0 and 39.9 fps, 619 and 3,595 runs/s), and the helper-sandbox self-test inside
  `lord-bench` (six tries that must fail, checked by the Stability verdict and `lordos-sysreport bench`). The Pi 5's
  reference has the interface workloads since a Full run on 2026-10-30 (39.22 / 45.23 fps, 628.3 / 2,514.0 runs/s).
  What it found on the Pi 5 under load (the desktop fell to 24 fps under load;
  the compositor's CPU weight and its real-time priority fix it on VM 116; on the Pi 5 with its monitor they take it
  to 29–30 fps; the frame-cost work cuts a drag frame's build under load to 12.9 ms and keeps 60 fps alone, but
  under load the frames still miss the refresh, at about 31 fps, now on the GPU's side (its time per frame 1.5 → 14–16
  ms under load, no throttling); the frame pipeline and GPU drag, measured on 2026-10-29, gave too little and are off
  by default: `BENCHMARK.md` "The desktop under load" and "The drag frame's cost"). The firmware throttling
  detection was checked on the Pi 5 (the under-voltage alarm present, reading 0). Hardware video decoding and the x86 PC
  reference moved to 0.8.7 (2026-10-29, "Release 0.8.7-beta"), and so did GPU drag for the whole drag and the
  rest of the Pi 5 under load (fewer pixels per frame, what slows V3D; 2026-10-30).
- [ ] **Community hardware reports (0.8.7)** — `BENCHMARK.md`. Share on GitHub with the
  `hardware-report` template (the user submits it, LordOS sends nothing), schema validation and
  labels in a workflow, and a tested-hardware catalogue on lordos.org that the Compatibility panel
  reads as a signed snapshot. Released in 0.8.7-beta, except the open items:
  - [x] The report format: a versioned JSON Schema that is an allow-list (`apps/sysinfo/hwreport.schema.json`),
    with the live session flag.
  - [x] The boot medium as a class (internal, USB, SD, eMMC, optical, network), a USB medium's link speed and the
    copy to memory of a live session, from world-readable kernel facts without root (`collect_boot` in
    `sysreport/sysreport.c`; no device names), in the report, the schema, the summary, the workflow's labels and
    plausibility checks.
  - [x] Share on GitHub in System Information: the report and a self-contained page in Documents, opened with
    `lord.apps.launchWith('', path)`; the issue link carries only the short summary.
    Checked on VM 116 with a browser (2026-10-29): the page opens from the user's default for `text/html`; with no
    default chosen the app says where the page is (a fallback for that is the maintainer's decision).
  - [x] The `hardware-report` issue form and its workflow: safe download, schema, privacy and plausibility checks,
    labels from fixed lists, one comment (`tools/hwreport/validate.mjs`).
  - [x] The catalogue: lordos.org/hardware (en, es, pt; built, not published) and the snapshot, from the accepted
    reports, with the two reference machines as fixtures (`tools/hwreport/catalog.mjs`).
  - [x] The signed snapshot (release key, signed on the maintainer's machine), verified in C before the
    Compatibility panel shows it as community data (`lord.sysinfo.community()`).
  - [x] The repository's labels (`RELEASING.md`).
  - [x] The first community reports: nine with the report file and twelve more machines from other issues, 22 in all,
    #42 accepted into the catalogue (`HARDWARE-REPORT.md`).
  - [ ] A captured Raspberry Pi 5 report (no ARM machine has been reported).
  - [x] A newer snapshot between releases (approved 2026-10-29): the snapshot is its own `Architecture: all`
    package, `lordos-hwdata` (`tools/iso/mkdeb-hwdata.sh`, version = the snapshot's date), which `lordos` depends
    on; the ISO, the Pi image and `install.sh` install it, `apt-repo.sh` checks its signature, and a newer one is
    published alone between releases (`RELEASING.md`, "A newer hardware snapshot between releases"). No new
    network code. Resolver, packaging, apt and repository tests done; the staging test with the real keys is left.
  - [x] The live ISO's *Check this computer* boot entry (`lordos.check=1`, `sdk/livestart.js`): checked in QEMU with
    BIOS, not on a real ISO of this branch, UEFI or a real PC (`BENCHMARK.md`, "The boot entry").
  - [ ] The rest of "From the live USB": live references, the overlay's size.

- [x] **Remote desktop over WebRTC (0.8.4)** — see `REMOTE.md`, "Video (WebRTC)". Until 0.8.3 the
  browser got PNG/JPEG tiles over a TLS WebSocket, and a connection switched the session to CPU
  composition. Now:
  - [x] **Media:** H.264 (constrained baseline) or VP8 video and Opus audio as WebRTC media tracks
    (RTP/SRTP), keyboard, mouse, clipboard and a lossless refresh of still areas (sharp text) over two
    data channels. **Stack:** Debian 13 doesn't package libdatachannel (nor libjuice), so it is our
    own small peer in C (`remote/rtc.c`, `remote/rtcwire.c`) on what Debian does ship: OpenSSL's
    DTLS (already in `lord-sessiond`), libsrtp2 and usrsctp.
  - [x] **WebRTC only (0.8.4):** the image path (PNG/JPEG tiles over the WebSocket) and its «images
    only» switch are removed, not kept as a fallback. Instead: ICE over TCP on the remote desktop
    port (passive candidates; the root connection child hands the socket to the bridge its check
    names), TURN over UDP, TCP or TLS (pinned fingerprint optional), ICE restarts on the same DTLS
    association, a new peer and a new WebSocket with backoff without signing in again, and a page
    that explains each failure (no route, DTLS, lost, offer, media, server) with what to do, or the
    requirements for a browser without WebRTC or H.264/VP8 (`REMOTE.md`, "Reconnecting" and "When it
    can't connect").
  - [x] **Rendering once:** the GPU keeps composing while someone watches (the composed frame is read
    back once; only protected windows on screen, or screen recording, still need the CPU path); the
    same frame feeds the encoder (`lord-media` MK_STREAM: VA-API when the card encodes H.264, libx264
    otherwise; frames only when something changed, and fewer when the encoder is behind).
  - [x] **Per session:** one encoder per session and codec, shared by every viewer (only the
    encryption is per connection); two users means two sessions, two encoders, each as its user.
  - [x] **ICE:** ICE-lite with a built-in STUN server per connection (LAN works with no outside
    server), plus optional external STUN and TURN in Settings → Sharing (off by default). The TURN
    password is kept in `/etc/lordos/remote/turn.key` (root 0600) rather than a keyring, because
    `lord-sessiond` needs it before any user signs in and for every user; it never leaves
    `lord-sessiond`'s bridge. Signaling only over the existing authenticated WebSocket; DTLS-SRTP runs
    in the bridge that already dropped root, and the browser's DTLS certificate must match the
    fingerprint of the offer that came over that WebSocket. Protected windows stay black.
  - [x] Measured against 0.8.3's numbers, and again after the image path was removed (`REMOTE.md`,
    "Measurements (0.8.4, video)": the same CPU while the video plays; video over TCP where UDP is
    blocked).
  - [ ] later: VA-API encoding tested on real hardware (only the software path ran, on a VM without
    a video encoder); a GPU's concurrent-encode limit (today a session falls back to software only
    when the encoder can't be opened); sessions without a monitor composing on the GPU off-screen;
    stereo sound; bandwidth estimation from transport-wide feedback (today: receiver reports, NACK
    and REMB); an external security review of the new network surface.

- [ ] **Two-step sign-in (TOTP) for the remote desktop** — proposal (0.8.3 security review,
  `REMOTE.md`): an optional one-time code from an authenticator app after the password, enabled
  per user in Settings → Users (secret stored by `lord-sessiond` in a root-only file, QR shown once,
  recovery codes), checked in the same constant-time path, and counted by the same lockout. Off by
  default; required for "Any address".

- [ ] **Immutable edition (A/B system images)** — 0.8.2 published the design study and an
  experimental, VM-verified prototype (`IMMUTABLE.md`, `tools/immutable/`): read-only `/usr` with
  dm-verity in two slots, one boot image per version, automatic fallback, `/etc` and `/home` kept.
  Still to do, in phases: the full desktop as an image with an "Immutable (experimental)" installer
  option and Store updates (phase 1), Secure Boot and the TPM (phase 2), the Raspberry Pi 5 with
  `tryboot` (phase 3), Debian packages as system extensions and delta updates (phase 4), `/etc` and
  execution hardening (phase 5). The classic edition stays as it is.

- [x] **Xwayland** (X11 app compatibility) — 0.8.3, see `WAYLAND.md` ("X11 apps (Xwayland)") and
  `PRIVACY.md` ("X11 apps"):
  - [x] `Xwayland` on demand (rootless), started by the first connection to the session's X socket
    and stopped 10 s after the last X app; our own X window manager in C (map, stacking, focus,
    move and resize, titles, `WM_CLASS` → `.desktop`, override-redirect menus and tooltips,
    fullscreen, minimize, close, our window frame and cursor);
  - [x] clipboard and primary selection bridged both ways (and `zwp_primary_selection_v1` for
    Wayland apps); drag and drop X11 ↔ Wayland: not yet (LordOS has no Wayland drag and drop yet);
  - [x] HiDPI policy (scale 1, scaled by the compositor) and positions across displays; not tested on
    a HiDPI display;
  - [x] the same per-app identity as Wayland apps (scope, firewall, Dock grouping); restricted apps
    get no X display;
  - [x] X11 apps never see Wayland apps, protected windows or keys typed into them; documented in
    `PRIVACY.md`;
  - [x] tests with real X11 apps (XTerm, xeyes, a Swing app, Neverball), CPU and GPU paths.
  - [ ] later: a separate or "untrusted" X display for restricted apps; X11 ↔ Wayland drag and drop;
    sharp X11 apps on HiDPI displays.
- [x] **Turn the "Classic" theme into a second full appearance** (0.8.3; Settings → Appearance → Desktop style, see `DESIGN.md`, "Classic"), for people coming from the
  most common desktop layout: a centered taskbar with a start menu, pinned and running apps, a
  system tray with quick settings and a notification panel, snap layouts for windows, rounded
  corners and translucent materials. Until 0.8.3 `themes/classic` was only a template (taskbar and
  start menu); it became a complete, polished theme with the same name:
  - **same apps, different skin:** no app is rewritten. Native apps keep every feature; the theme
    supplies the window frame, title bar buttons on the right, menus, controls, typography scale and
    spacing through the SDK's theme tokens and components (`configureWindows`, shared controls), so
    every app adapts automatically;
  - shell pieces of its own: taskbar, start menu with search and pinned apps, tray, quick settings,
    notification panel, window snapping (halves, quarters), task view;
  - switchable at runtime, in light and dark, RTL, and with the same accent colors;
  - **our own design and assets only:** inspired by the familiar layout, but with LordOS icons,
    fonts (Inter / Plus Jakarta Sans), wallpapers and names. No copied logos, icons, wallpapers,
    fonts, sounds or product names from any company, and no third-party "clone" projects' assets
    (they often bundle copyrighted material). See `docs/LORDOS-BRAND.md` and the no-brand rule;
  - before/after screenshots of every app in both themes, like the polish pass.
  - done in 0.8.3: shape tokens for the shared controls, the frame, taskbar, start menu with
    search, tray, quick settings, notification panel, snapping (halves, thirds, quarters, by drag,
    layouts and Super+arrows), task view and the live switch; screenshots of every app in both
    themes, light and dark, in `docs/classic/`. Left for later: snap groups (a pair of snapped
    windows that move together), window thumbnails over the taskbar buttons, and a typography
    scale token (apps still set their own font sizes).
- [ ] **Mail: sign in with Google and Microsoft (OAuth2)**, so nobody needs an app password. The
  pieces are prepared and disabled today (`sdk/mail.js` `OAUTH_PROVIDERS`, `lord-maild` answers
  `oauth-disabled`; see `MAIL.md`, "OAuth"):
  - the authorization-code flow with PKCE in the system browser and a loopback redirect served by
    `lord-server`; the refresh token stored in the system keyring (Passwords), never in the account
    file; `AUTHENTICATE XOAUTH2` in `imap.c` and `smtp.c`; token refresh and revoke on account removal;
  - Google calendars and contacts (CalDAV/CardDAV) with the same sign-in;
  - **needs iPERFEX to register LordOS with each provider** (only the project owners can do this):
    a Microsoft Entra app registration (public client, personal and work accounts,
    `IMAP.AccessAsUser.All`, `SMTP.Send`, `offline_access`; publisher verification optional) and a
    Google Cloud OAuth client of type "Desktop app" with the `https://mail.google.com/` scope and the
    calendar/contacts scopes, pointing to the privacy policy and terms on lordos.org. Gmail's mail
    scope is restricted: until Google verifies the app, only up to 100 listed test users can sign in;
  - Microsoft first: it is retiring password sign-in for IMAP, so OAuth will become the only way in.

- [x] **Browsers with their own bar (0.8.4)** — lord-server honors the decoration mode an app asks
  for (xdg-decoration and KDE's server-decoration), also while the window is open; Chromium and
  Firefox draw their own bar by default, with LordOS's window buttons (traffic lights from LordOS's
  GTK theme in Chromium), and the window menu, resize edges and snap layouts keep working. See
  `docs/WAYLAND.md`, "Who draws the frame".
- [x] **Settings → Appearance: "Browsers: tabs in the title bar" (0.8.4)** — one switch, on by
  default, that sets the browsers' own preference in the user's profiles instead of each browser's
  settings page (`docs/WAYLAND.md`, "The switch in Settings"):
  - **Chromium:** `browser.custom_chrome_frame` (and `extensions.theme.system_theme` = 1, the GTK
    theme, unless the profile uses a theme extension) in each profile's `Preferences`, only while
    Chromium is closed (if it is open, applied as soon as it quits), through the narrow
    `lord.browserFrame` call (`hw/brframe.c`): those keys and nothing else, validated JSON before
    and after, a backup and an atomic rename;
  - **Firefox:** a marked `user.js` line `user_pref("browser.tabs.inTitlebar", 1|0)` in each
    profile under `~/.config/mozilla/firefox` (where Firefox 153 puts them) and `~/.mozilla/firefox`,
    removed again once Firefox has read it; a line the user wrote is kept;
  - existing Chromium profiles that don't follow the switch (upgrades from 0.8.3) are counted on the
    page, with a «Change them» button;
  - the page says the change applies the next time each browser opens.
- [ ] **Traffic lights in Firefox too** (optional, separate). Firefox draws its window buttons
  itself (not with the GTK theme), so it would need a per-profile `chrome/userChrome.css` plus
  `toolkit.legacyUserProfileCustomizations.stylesheets`; weigh it against touching browser profiles
  before doing it.
- [x] **LordOS Imager (0.8.4)** — our own card and stick writer with a first-run experience for the
  Raspberry Pi 5, in LordOS (`apps/imager`) and as a Tauri app for other computers
  (`desktop/imager`, one UI for both): signed releases downloaded and cached with resume, only
  removable drives, verified writes (read back and compared), the first-run file
  (`lordos-firstrun.txt`: computer name, language, user, Wi-Fi with the derived key, SSH, remote
  desktop, appearance, cooling) applied once by `lordos-firstrun` on the board. See `docs/IMAGER.md`.
  - [ ] boot a card it wrote on a real Raspberry Pi 5 (applied with `--root` to the 0.8.3 image so far);
  - [ ] real sticks and cards on each desktop platform (only virtual ones so far), the Mac's
    authorized-open prompt and udisks2/polkit on a desktop Linux;
  - [ ] sign the Mac and Windows downloads (an identity to be chosen) and publish them with the release;
  - [ ] Wi-Fi scan in the desktop app; WPA3-only networks (today the board needs the password typed there).

## After the final ISO

- [ ] **AI assistants through MCP, with permissions** (study first, then build). Let an AI
  assistant, local or remote, use LordOS through the Model Context Protocol only as far as the
  user allows, following the same rules as the rest of the distribution. Today there is no
  automation API at all (see `PAPER.md`, "Automation").
  - **Study before code:** a design document (`docs/MCP.md`) reviewed like the security review:
    threat model (prompt injection from web pages, mail and files the assistant reads; a
    compromised or over-eager assistant; data leaving the machine), transports (local socket
    only by default; remote access only through an explicit, authenticated opt-in), which MCP
    features to support (tools first; resources read-only; no sampling), and how it fits the
    privilege split (`lord-server` never runs as root and never runs arbitrary commands).
  - **Off by default.** A switch in Settings → Privacy, and every assistant appears as its own
    client with a name and an identity, like an app.
  - **Ask, then grant, like camera and microphone:** each assistant requests the capabilities it
    wants and the user approves them in a LordOS prompt, per assistant, with "once", "while
    connected" or "always", revocable at any time in Settings. Nothing is granted silently, and
    a request text written by the assistant is never shown as if LordOS wrote it.
  - **Closed, validated tools only:** a fixed catalogue of actions with typed arguments (open an
    app or a file the user picked, read the system or network state, create a calendar event,
    draft a mail, change a named setting, take a screenshot of one window), each mapped to an
    existing SDK or broker operation with the same checks as the UI. **No shell, no arbitrary
    command execution, no generic file access**, never root; anything destructive or
    outward-facing (sending mail, deleting, installing, changing security settings) needs a
    confirmation from the user every time, and some actions are never exposed (passwords and
    the keyring, the firewall's own rules, the signing keys).
  - **Visible and auditable:** a menu bar indicator while an assistant is connected or acting,
    every call logged and shown in the Monitor (who, what, when, result), a "stop all" button,
    rate limits, and the per-app firewall and sandbox still applying to whatever the assistant
    triggers.
  - **Tests:** permission prompts and revocation, injection attempts through web pages and
    mail, denied and confirmation-required paths, and an external security review of the
    design and the code before it ships.

- [ ] **Alma, the local assistant (after 0.8.7)** — an assistant that
  runs on the machine, talks with the user and uses LordOS only through the closed tools of the
  MCP item above. Input: the maintainer's design notes and the results of a prototype on another system (Qwen3 1.7B and
  4B with llama.cpp; on the test PC the CPU beat the RX 580 offload by 2.5×, so nothing is assumed
  per vendor). Adapted to LordOS's rules:
  - **Inference in a sandboxed helper** (`lord-ai`, like `lord-media`): the only binary that links
    llama.cpp; no network, the model file as an fd, a private channel to `lord-server` (no TCP port,
    no HTTP API another app could reach). The Python prototype is reference only and doesn't ship.
  - **Models only with consent:** a signed catalogue on lordos.org (hash and licence per model),
    downloaded through the package engine's checks, loaded on demand and unloaded when idle.
  - **AutoTune** on `server/src/sysreport/` and LordBench: the CPU always measured as the baseline,
    thread counts, partial and full GPU offload where the backend allows it (Vulkan in `lord-ai`
    only), prompt and generation speed, memory; the choice and its reason stored per machine,
    re-measured after a kernel, driver or engine change; the desktop keeps its share of the CPU.
  - **Permission levels mapped to what exists:** reading (level 0) through the SDK's read-only
    calls; user actions (level 1) behind a LordOS prompt like camera and microphone; administrator
    actions (level 2) only through existing closed admin actions, with the password typed in a
    system dialog checked by the root side, never in the chat or the model's context. The level is
    LordOS's policy, never something the model declares.
  - **First demo:** "Alma, open the calculator" opens it through `lord.apps.launch(id)` with an id
    LordOS offered, and the result shown is the launcher's real result.
  - **For the benchmark:** explain a report in plain words, compare it with published community
    reports, suggest what to try (a driver, a setting) and draft the issue text the user sends.
  - **Tests:** `alma-agent-bench`, 50–100 scenarios (right tool, valid arguments, unknown tools,
    ambiguous requests, consent, admin without rights, real errors, prompt injection through files,
    mail and pages), scored separately from speed; a fast model that misuses tools isn't chosen.
  - **Off by default**, visible while working (menu bar indicator, every call in the Monitor), and
    reviewed like the MCP study before it ships.

- [ ] **Virtual machines** (the plan is `VIRTUALIZATION.md`; the MVP shipped in 0.8.8.5 as the Machines app): a **free desktop virtualization app**, with the polish and
  way of working of the best commercial ones (not Proxmox's, which only contributes the pieces underneath: KVM, QEMU and drivers).
  A generic name and our own logo, icon and colors:
  - **Control Center** with the list of VMs and their live thumbnail, state, start, pause,
    suspend and shut down;
  - **Installation Assistant**: cards for downloading popular guest systems,
    Ubuntu, Debian, Fedora, «Install from an ISO file», «Migrate from another PC»;
  - **VM window** with its bar (Actions, Devices: USB, CD, folders, network, sound) and
    the **Window, Full Screen, Seamless and Picture in Picture** modes;
  - **Configuration** on one screen, its sections down the side with a summary of each: General, Options (startup and shutdown,
    optimization, sharing, applications, Seamless), Hardware (CPU and memory, graphics,
    mouse and keyboard, network, sound, USB, disks, printers, TPM, boot), Security, Backup;
  - **profiles** when creating the VM (Productivity, Software Development, Testing, Design, Games)
    that tune CPU, memory and options automatically;
  - the guest's apps in the app launcher and the Dock, opening LordOS files with a guest
    app, clipboard and dragging files between the two;
  - the **KVM** hypervisor (the kernel's); **QEMU** as the device engine, with **swtpm** (TPM)
    and **OVMF** (UEFI and secure boot) for guests that require them;
  - the same drivers Proxmox uses: **virtio-win** (disk, network, memory, 2D display
    `viogpudo`, virtiofs for non-Linux guests) signed by Red Hat, the **QEMU guest agent**
    (`qemu-ga`) and the **SPICE agent** (clipboard, resolution, file dragging); they are
    downloaded from Fedora's official source the first time and their signature is verified; Linux
    guests already ship them in the kernel;
  - our own assistant (automatic download and installation, mounts virtio-win during the guest
    install and installs the tools at the end), snapshots, cloning, host USB passthrough to the
    VM, shared folders (virtiofs), resolution that follows the window;
  - the VM's display inside our compositor via dmabuf (no QEMU windows);
  - **Seamless** mode: apps of a Linux guest as standalone LordOS windows (forwarding
    Wayland); other guests with our own agent, later;
  - accelerated 3D in Linux guests (virgl/venus); on other guests only 2D for now (there is no good free
    3D driver);
  - another architecture (arm64 on a PC, amd64 on the Pi) through TCG emulation: it works, but 5–20×
    slower;
  - later, a lightweight engine of our own only for Linux guests (like crosvm/Firecracker).
- [ ] **Android apps** (available as a beta on x86-64 PCs with 0.8.10.3 or later, from the packages `lordos-bridge-android`
  0.0.4 and `lordos-android-image` 17.0+b26, published after 0.8.10.4 with no new LordOS version; LordBridge's stage A1,
  `docs/LORDBRIDGE.md`). Direction
  approved 2026-12-06: Android in an unprivileged user-namespace container started by LordBridge's own `lord-droid`
  launcher (not Waydroid's privileged container, not a Machines VM); it replaced the 2026-11-22 "Android only as a
  Machines VM" decision. Every LordOS hook for it is recorded in `AGENTS.md`. Android runs from our own image,
  `lordos-android-image` (Android 17, from LineageOS 24.0), a package with its own versions
  (`docs/ANDROID-IMAGE-PACKAGE.md`); the Store installs from F-Droid, IzzyOnDroid and vendors' own servers; microG is
  opt-in. Google Play only on the person's decision, never hosted by us. Left:
  - [x] publish the two packages (the signed image first);
  - [ ] a whole round on real hardware (so far only the graphics card's run on an RX 580, 2026-12-24; the rest on virtual machines);
  - [ ] the graphics card for Android (in development, with its code already in 0.8.10.5, `docs/ANDROID-GPU.md`: the desktop passes `gpu=` and falls back to the
        processor; it ran on an RX 580 on 2026-12-24; left: Intel, two cards, video layers, long use);
  - [ ] the composer sometimes raises another Android app's window after repeated crashes of the one in front;
  - [ ] the camera and the location through LordOS's permissions (A3), apps built only for ARM (A2), arm64 (A4), the
        Monitor row.
- [ ] **Firewall, ask mode** (an alert on the first connection attempt, like a per-app network monitor).
- [ ] **Accessibility:** screen reader, zoom, high contrast.
- [ ] Full **demo video** (installation + tour, English voice-over with Spanish
  subtitles).
