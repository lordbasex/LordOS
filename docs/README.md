# LordOS documentation

LordOS is a free GNU/Linux distribution based on Debian 13, with its own desktop environment:
a display server and Wayland compositor written in C, its own interface engine, and native apps.
This folder documents how it works, how to build it and how to verify it. Start with the
[paper](PAPER.md) for the big picture, or [ARCHITECTURE.md](ARCHITECTURE.md) for the technical map.

Website: [lordos.org](https://lordos.org) · Brand kit: [LORDOS-BRAND.md](LORDOS-BRAND.md)

## Start here

| Document | What it covers |
|---|---|
| [SHORTCUTS.md](SHORTCUTS.md) | The shortcut dispatcher, the keys kept from apps, ❖ as Ctrl and the app switcher |
| [PAPER.md](PAPER.md) | The project paper: vision, architecture, security model, performance, roadmap |
| [ARCHITECTURE.md](ARCHITECTURE.md) | Components, processes, dependencies and platforms |
| [ROADMAP.md](ROADMAP.md) | Milestones, what is done and what comes next |
| [DESKTOP-PARITY.md](DESKTOP-PARITY.md) | What KDE Plasma and GNOME have that LordOS still lacks, in phases by priority, with what needs approval |
| [DESIGN.md](DESIGN.md) | Design guide for LordOS apps |
| [SETTINGS-MENUS.md](SETTINGS-MENUS.md) | One menu, with icons and groups, for the pages inside Settings (Privacy, AI, Cloud, Network, Sharing): the rows, how to add one, AI agents, the tests. In development, for 0.8.10.6 |
| [LORDOS-BRAND.md](LORDOS-BRAND.md) | Logo, colours, typography and the Alma mascot |

## Install and build

| Document | What it covers |
|---|---|
| [ISO.md](ISO.md) | The live and installable ISO for 64-bit PCs: building, booting, final test results |
| [RASPBERRY.md](RASPBERRY.md) | The Raspberry Pi 5 image, our kernel with Landlock, boot switch files |
| [IMAGER.md](IMAGER.md) | LordOS Imager: writing LordOS to cards and sticks, in LordOS and on other computers, and the first-run file |
| [UNATTENDED.md](UNATTENDED.md) | The unattended install: the ISO installs itself from `lordos-auto.conf`, for test machines |
| [INSTALL-DEBIAN.md](INSTALL-DEBIAN.md) | Installing LordOS on an existing Debian 13 with one command |
| [VM-SETUP.md](VM-SETUP.md) | The development VM, step by step |
| [UPDATES.md](UPDATES.md) | Updating an installed system in place from the signed APT repository, and migrations |
| [TROUBLESHOOTING.md](TROUBLESHOOTING.md) | Known problems and how to fix them (for example a modified system component) |
| [HARDWARE-REPORT.md](HARDWARE-REPORT.md) | The machines LordOS was run on: the maintainer's PC and every community hardware report on GitHub, compared by GPU, CPU, kind and boot medium |
| [MAC-SUPPORT.md](MAC-SUPPORT.md) | Which Intel Macs LordOS supports: check yours, what it needs, every model by family, what to expect, how to install and how to report. In development for 0.8.10.6; almost none tried yet |
| [MAC-INTEL.md](MAC-INTEL.md) | The technical detail of the same: Intel Macs from 2006 to 2020, model by model: chips, what should work, which optional package, what does not, and how to start the installer on each group; almost none tried yet. Short guides: [Wi-Fi](mac-intel/wifi-broadcom.md), [camera](mac-intel/camera-facetime-hd.md), [sound](mac-intel/sound.md), [32-bit EFI](mac-intel/start-32-bit-efi.md) |
| [RELEASING.md](RELEASING.md) | How a release is made: changelog, tag, build, sign, SBOM and the GitHub release notes |
| [../CHANGELOG.md](../CHANGELOG.md) | What changed in each version (also the body of each GitHub release) |

## Desktop and display

| Document | What it covers |
|---|---|
| [WAYLAND.md](WAYLAND.md) | Linux apps (GTK, Qt, browsers) on our Wayland compositor; its point-by-point conformance scores are in [wayland-conformance.json](wayland-conformance.json) (`tools/wl-conformance.mjs`) |
| [TOOLKIT-AUDIT.md](TOOLKIT-AUDIT.md) | `lordos-testbench --toolkits`: GTK 3/4, Qt 5/6 and plain X11 scored 0 to 100 % on this compositor, on the person's own machine; the harnesses, the weights and the JSON schema |
| [SYNCOBJ-PLAN.md](SYNCOBJ-PLAN.md) | Plan for explicit sync (`linux-drm-syncobj-v1`): approved, built and released in 0.8.9.5 |
| [WEBAPPS.md](WEBAPPS.md) | Web apps and PWAs: the LordOS Web Runtime (`lord-web`, WPE WebKit), profiles, isolation (0.8.8.8) |
| [WPEWEBKIT.md](WPEWEBKIT.md) | LordOS's backport of WPE WebKit 2.54 with WPEPlatform to Debian 13: build, verification, source offer, security rebuilds |
| [WINDOWS.md](WINDOWS.md) | Moving and resizing windows, the Window menu, cursors |
| [DISPLAYS.md](DISPLAYS.md) | Several displays and HiDPI |
| [GPU.md](GPU.md) | GPU composition, dmabuf and the CPU path |
| [DOCK.md](DOCK.md) | Dock and taskbar |
| [DESKTOPS.md](DESKTOPS.md) | Desktops and Overview |
| [DESKTOP-ICONS.md](DESKTOP-ICONS.md) | Icons and files on the desktop in every theme: design, decisions D1–D13, `lord.fs.watch`, what was built (since 0.8.10) |
| [DEVICES.md](DEVICES.md) | The battery of the computer and of mice, keyboards and headphones; lord-hidpp |
| [BATTERY.md](BATTERY.md) | Settings → Battery and Monitor → Battery: charge control, history, condition |
| [WALLPAPERS.md](WALLPAPERS.md) | Moving wallpapers on the desktop and the login screen |
| [MOVING-WALLPAPERS.md](MOVING-WALLPAPERS.md) | How moving wallpapers stay cheap: per-display pause, NV12, zero-copy, the GPU loop cache, measurements, comparison |
| [ON-SCREEN-KEYBOARD.md](ON-SCREEN-KEYBOARD.md) | The on-screen keyboard, for a computer with no physical keyboard |
| [THEMES-GUIDE.md](THEMES-GUIDE.md) | How to build a LordOS appearance (theme): anatomy, tokens, frames, building, verified code, testing |
| [THEMES-PLAN.md](THEMES-PLAN.md) | Plan: many appearances, community themes from a file, a theme store with review and signing |
| [design/THEMES-CATALOG.md](design/THEMES-CATALOG.md) | Design: the one signed catalog of desktop styles (lordos.org/themes/catalog.json), its schema, signing, publishing, the `lordos-themes` package plan |
| [EXTENSIONS.md](EXTENSIONS.md) | Study (2026-12-03, nothing built, not scheduled): JS-only desktop extensions, which extension points are realistic, the stage 1 design and its security analysis |
| [WORKSPACES.md](WORKSPACES.md) | Workspaces (since 0.8.9): activities, tiling per display, effects styles, performance, what is deferred |
| [LAYERS.md](LAYERS.md) | The desktop's stacking order: what is drawn and clicked above what |
| [SPOTLIGHT.md](SPOTLIGHT.md) | Search and the advanced clipboard |
| [TRACKPAD.md](TRACKPAD.md) | Touchpads, gestures and touchscreens |
| [SESSIONS.md](SESSIONS.md) | Login screen, sessions, user switching, boot splash hand-off |
| [REMOTE.md](REMOTE.md) | Remote desktop on the LAN (off by default, port 5673), SSH and root over SSH (0.8.5, advanced) |
| [FOLDER-SHARING.md](FOLDER-SHARING.md) | Sharing folders on the local network over SMB (Settings → Sharing): the service without root, the pause on other networks, what was tried; since 0.8.10.5 (GitHub #528) |
| [SCREEN-SHARING.md](SCREEN-SHARING.md) | The screen-sharing API for third-party apps: its own socket, consent prompt, indicator and grants (0.8.8) |
| [LANGUAGES.md](LANGUAGES.md) | Languages, regions, complex scripts, input methods, error messages |
| [TRANSLATING.md](TRANSLATING.md) | Translators' guide: adding or finishing a language, from the English files to the pull request |

## Privacy and security

| Document | What it covers |
|---|---|
| [PRIVACY.md](PRIVACY.md) | App isolation, permissions, and what is isolated today |
| [LINUX-APP-PERMISSIONS.md](LINUX-APP-PERMISSIONS.md) | The first question for the screen, the microphone and the camera of a Linux program: what LordOS can enforce, how the program is told apart, stages (approved, not built yet) |
| [FIREWALL.md](FIREWALL.md) | Per-app firewall, restrictions, domain rules and blocklists (0.8.5) |
| [SIGNING.md](SIGNING.md) | Package signing, trust levels and release signing |
| [IMMUTABLE.md](IMMUTABLE.md) | Design study: an immutable edition with A/B system images (0.8.2, experimental prototype) |
| [SECURITY-REVIEW-0.8.0.md](SECURITY-REVIEW-0.8.0.md) | Security review before 0.8.0-beta: every finding and its status |
| [PASSWORDS.md](PASSWORDS.md) | Passwords and the system keyring |
| [PASSWORDS-KDBX.md](PASSWORDS-KDBX.md) | The Passwords vault as a KeePass file (.kdbx) in a folder the person chooses: format, saving, merging, converting |
| [PASSWORDS-COMPAT.md](PASSWORDS-COMPAT.md) | That file with other programs: what works, with what limits and what doesn't yet; design for keys that KeePassXC sets up |
| [PASSWORDS-VAULTS.md](PASSWORDS-VAULTS.md) | Several vaults in Passwords, each with its own keys, and a copy of one in a cloud account (in development; section 14 says what is built) |
| [PASSWORDS-YUBIKEY-TEST.md](PASSWORDS-YUBIKEY-TEST.md) | Trying a real security key with that vault, by hand |
| [ENCRYPTED-DISKS.md](ENCRYPTED-DISKS.md) | Safes (an encrypted file that opens as a disk): how they are built, since 0.8.10.5; and the design, not built, of encrypted drives in Disks and of encrypting the computer from the installer |
| [UNLOCK-METHODS.md](UNLOCK-METHODS.md) | Design, not built: password only, security key only, or both, with several keys and the recovery key, in Safes, Passwords and Backups |
| [SAFES-YUBIKEY-TEST.md](SAFES-YUBIKEY-TEST.md) | The procedure to try a real YubiKey on a safe, and the results of the first tries |
| [LOGIN-KEY.md](LOGIN-KEY.md) | Signing in to the account with a security key, alone or with the password: approved design, not built |
| [PASSWORDS-BROWSER.md](PASSWORDS-BROWSER.md) | Design, not approved: Passwords in the browsers, through KeePassXC's published protocol and an extension of our own |
| [COMPLIANCE.md](COMPLIANCE.md) | Licence compliance, the SBOM, and the standards our processes align with |
| [SOURCE-OFFER.md](SOURCE-OFFER.md) | The written offer for the source of the GPL programs in the images, and each image's list of source packages |
| [../SECURITY.md](../SECURITY.md) | How to report a vulnerability |
| [../CONTRIBUTING.md](../CONTRIBUTING.md), [../CODE_OF_CONDUCT.md](../CODE_OF_CONDUCT.md) | How to contribute, and the code of conduct |

## Apps

| Document | What it covers |
|---|---|
| [NATIVE-APPS.md](NATIVE-APPS.md) | Native app packages (`.lpk`): only LordOS's own install for now; apps from other authors are planned for 1.0 |
| [PACKAGED-APPS.md](PACKAGED-APPS.md) | Native apps a signed `.deb` installs in `/usr/lib/lordos-apps/<id>/`, with one sandboxed companion program (0.8.8) |
| [PACKAGES.md](PACKAGES.md) | Debian packages and the Store: our package engine, HTTPS downloads (0.8.5), the AI and Commercial catalogs |
| [WASM.md](WASM.md) | WebAssembly apps |
| [FILES.md](FILES.md) | Files |
| [TERMINAL.md](TERMINAL.md) | Terminal |
| [EDITOR.md](EDITOR.md) | Text Editor |
| [NOTES.md](NOTES.md) | Notes |
| [DOCUMENTS.md](DOCUMENTS.md) | PDFs, archives, fonts and emoji |
| [PRINTING.md](PRINTING.md) | Printing and scanning |
| [MEDIA.md](MEDIA.md) | Photos, Player, Screenshots, Camera and Recorder |
| [MAC-DRIVERS.md](MAC-DRIVERS.md) | The `lordos-mac-*` packages: drivers for Intel Macs that Debian doesn't have, how to test them, how to remove them; not tested on a real Mac yet |
| [CAMERA-STUDIO-PLAN.md](CAMERA-STUDIO-PLAN.md) | Plan: Camera Studio, camera effects for any app (virtual camera, segmentation, backgrounds, mic modes): approved; phases 0 to 3 released in 0.8.9.5 |
| [VIDEO.md](VIDEO.md) | Video in the browser without hardware decoding (H.264 instead of VP9/AV1) |
| [MAIL.md](MAIL.md) | Mail, Calendar, Contacts and Reminders |
| [CLOUD.md](CLOUD.md) | Cloud: the person's cloud storage accounts (rclone) in Files, Settings and Backups (0.8.8.5) |
| [DATABASES.md](DATABASES.md) | Databases, the MySQL / MariaDB client: connections, structure, content, queries, import and export |
| [HANDS.md](HANDS.md) | Hands: an AI agent (Claude Code, Alma) uses the desktop through `lordos-mcp` and `org.lordos.Hands1`, with consent, a banner, Stop, the panic key, and the system layer and passwords out of reach; since 0.8.9.6.2 |
| [TEXT-INPUT-SECRET.md](TEXT-INPUT-SECRET.md) | Secret fields: a password typed into lord-server's own locked buffer, never into JavaScript (`lord.secret`, `<SecretField>`, a form's `<PasswordField>`); who uses one (Hands' prompt, Users, the keyring's prompt, Backups), what it guarantees, when it is an ordinary field, and which fields still use `TextInput secure` |
| [AI.md](AI.md) | Settings → Artificial intelligence: the store around Alma (its pieces, the brain's functions, the models of each capability) |
| [VOICE.md](VOICE.md) | Text to speech without the internet (`lord-tts`): voice packages, reading aloud from the desktop |
| [SENTINELA.md](SENTINELA.md) | Sentinela, the process guard: rules over the Monitor's process list, a local model (llama-server in its sandbox, no network) that explains alerts; since 0.8.9.6 |
| [SPELLING.md](SPELLING.md) | Spell checking in LordOS's text fields: lord-spell (Hunspell in its sandbox), the frames, languages, the personal dictionary shared with lord-web; ✨ AI on selected text is in AI.md; since 0.8.9.6.2 |
| [MONITOR.md](MONITOR.md) | Monitor: usage, processes, network map and connections, firewall, disk health, cooling |
| [BACKUP-JOBS.md](BACKUP-JOBS.md) | Design, not built: Backups with several jobs, each with its sources and one or more destinations (disks and cloud accounts), and the format for encrypted ones |
| [BACKUP-CHANGES.md](BACKUP-CHANGES.md) | Proposal, not built: Backups storing only what changed in a large file (safes, machines), with numbers |
| [SYSTEM.md](SYSTEM.md) | Disks, Backups, Logs, Clock and Help |
| [CLEANER.md](CLEANER.md) | Cleaner: storage and maintenance |
| [CLEANER-ARCHITECTURE.md](CLEANER-ARCHITECTURE.md) | Cleaner's design |
| [CLEANER-SECURITY.md](CLEANER-SECURITY.md) | Cleaner's safety model |
| [CLEANER-TESTS.md](CLEANER-TESTS.md) | Cleaner's tests and measurements |
| [CLEANER-ROADMAP.md](CLEANER-ROADMAP.md) | The state of each Cleaner feature |
| [DISK-HEALTH.md](DISK-HEALTH.md) | Disk life: how much life each disk has left; a design, not built |
| [VIRTUALIZATION.md](VIRTUALIZATION.md) | Machines, the virtualization app: design and status (the MVP shipped in 0.8.8.5) |
| [TRADEMARKS.md](TRADEMARKS.md) | Trademarks: LordOS ships no third-party logo; the opt-in official logos of Machines and which projects are listed, and why |
| [MACHINES-GPU.md](MACHINES-GPU.md) | Machines: plan for a smoother picture and a real GPU for a machine (Intel GVT-g, full passthrough); Part 1 and Mode A since 0.8.9.5 |
| [NVIDIA-PLAN.md](NVIDIA-PLAN.md) | NVIDIA graphics cards: marked experimental, with compatibility reports and the guided Secure Boot step (0.8.9.5); the rest of the plan for the maintainer's review |
| [GO-LINK.md](GO-LINK.md) | go-link Desk on LordOS and the public screen-sharing API: design, API since 0.8.8, status in the document |
| [FLATPAK.md](FLATPAK.md) | Flatpak and Flathub: the design review and what is built (phase 1 since 0.8.9.4, x86-64; the Store's Flathub home and Chromium/Electron apps since 0.8.9.5) |

## System and hardware

| Document | What it covers |
|---|---|
| [SETTINGS.md](SETTINGS.md) | Settings hardware pages: displays, Bluetooth, energy, cooling, notifications, date and time, default apps |
| [NETWORK.md](NETWORK.md) | Networking and VPNs |
| [SOUND.md](SOUND.md) | Sound (PipeWire) |
| [VOICE.md](VOICE.md) | Voice, text to speech: `lord-tts`, the `say` command, voices, Personal Voice and Live Speech |
| [FANS.md](FANS.md) | Fan control on the Raspberry Pi 5 and PCs |
| [BENCHMARK.md](BENCHMARK.md) | System Information (0.8.5), LordBench and hardware reports: design and status |
| [DISK-HEALTH.md](DISK-HEALTH.md) | Disk life in Monitor → Disks and Disks: a design, status and checklist in the document |

## Measurements and validation

| Document | What it covers |
|---|---|
| [PAPER-VALIDATION.md](PAPER-VALIDATION.md) | Each claim of the paper, how it is checked and its state |
| [RESULTS.md](RESULTS.md) | Versioned results: measurements per version and machine, with the commands that produced them |
| [PERFORMANCE-0.8.9.md](PERFORMANCE-0.8.9.md) | Performance of 0.8.9 and 0.8.9.1 on the maintainer's PC and a Raspberry Pi 5: memory and processor at rest, the slideshow's cost, the floor, widgets and a Terminal, the memory work's runs (data in `perf/`) |
| [MAIN-THREAD.md](MAIN-THREAD.md) | The main thread's pauses (0.8.9.5): the stall detector and its log lines, `tools/stall-where.mjs`, `server/tests/perf_headless.sh`, the rules that keep the desktop answering (store subscriptions, memoized apps, pending controls) and what was measured |
| [perf/MEMORY-HEAPTRACK.md](perf/MEMORY-HEAPTRACK.md) | Measuring a session's memory down to the line of code: session-sample.sh, the memory report, heaptrack; the 0.8.9.1 results |

## Images and assets

| Folder | What it holds |
|---|---|
| [screenshots/](screenshots/) | Curated English screenshots, and `gallery.json` for the website gallery |
| [brand/](brand/) | Logo, icons, mascot and colours (see [brand/README.md](brand/README.md)) |
| [boot/](boot/) | Boot menu and splash screenshots |
| [iso-final/](iso-final/) | Screenshots of the final ISO test |
| [polish/](polish/) | Before and after screenshots of the visual polish pass |
| [packs/](packs/) | Sample language pack and script test text |
| [classic/](classic/) | Screenshots of the Classic theme and the Flow theme, light and dark |
| [imager/](imager/) | Screenshots of LordOS Imager (native app and desktop app) |
| [qa/](qa/) | Screenshots of the app-by-app QA pass (see [VM-SETUP.md](VM-SETUP.md)) |

## Research notes

| Document | What it covers |
|---|---|
| [HANDWIRED_NOTES.md](HANDWIRED_NOTES.md) | Research notes on a related UI project |
- [LORDBRIDGE.md](LORDBRIDGE.md) — LordBridge, the separate project for Windows (Wine), games (Proton) and Android apps: phases and what it needs from LordOS.
- [ANDROID-CONTROLLERS.md](ANDROID-CONTROLLERS.md) — game controllers (DualSense, Switch Pro, Xbox and others) for Android games: four ways compared, the one approved and what is built of it, and a test plan.
- [LORDBRIDGE-ROADMAP.md](LORDBRIDGE-ROADMAP.md) — what comes next for Android in LordOS, in order: the graphics card, image b27, game controllers, ARM apps, virtual Bluetooth, Google Play.
- [ANDROID-ADB.md](ANDROID-ADB.md) — debugging Android with adb: the switch, why no port is opened, who can connect, what adb's shell can do, what turning it off ends.
- [ANDROID-GPU.md](ANDROID-GPU.md) — Android on the graphics card: which card, the way back to the processor, the choice in Settings.
- [ANDROID-B27.md](ANDROID-B27.md) — what the next Android image takes in: every page of Android's Settings opened on b26, the crashes found and their patches, and what only a build can prove.
- [ANDROID-BLUETOOTH.md](ANDROID-BLUETOOTH.md) — design only: Android's "Connected devices" opening LordOS's Bluetooth settings, and a virtual Bluetooth adapter for Android apps; what works today and what has to be approved.
- [ANDROID-CAMERA.md](ANDROID-CAMERA.md) — the computer's camera for Android apps: the path of a picture, when the camera is open, AI agents, the package, limits.
- [ANDROID-IMAGE-PACKAGE.md](ANDROID-IMAGE-PACKAGE.md) — the Android image as the APT package `lordos-android-image`: where it lives, install, upgrade, removal, disk space, what replaced the old download.
- [ANDROID-ARM-TRANSLATION.md](ANDROID-ARM-TRANSLATION.md) — a lab: can Digitalis, an open ARM64 to x86_64 translator, run ARM apps in LordOS's Android; origin, security, fit, measurements, recommendation. Nothing ships.
