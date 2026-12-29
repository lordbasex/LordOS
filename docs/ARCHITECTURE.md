# LordOS architecture

LordOS is a **GNU/Linux distribution based on Debian 13** that ships a **desktop environment of
its own** (on the level of KDE or GNOME) with a **real display server and Wayland compositor
written in C**, built from its fundamental components on top of Debian and Wayland. It is not a simulator or a web page: it takes the
graphics card and input directly from the Linux kernel. The interface (desktop, bar, dock,
native apps) is written in **JavaScript with React**, which draws on an engine of our own, just
like React Native but on top of our display server.

## Layers

```
 LordOS themes and apps ── React + JSX + CSS-like styles
        │                 <View style={{flexDirection:'row', borderRadius:12}}>
        ▼
 lord-ui (C, ours) ───── QuickJS (JS engine, vendored)
        │                + a host config for the stock react-reconciler + our own flexbox layout
        │                + our own 2D rasterizer + text (stb_truetype)
        ▼
 lord-server (C, ours)   display server: DRM/KMS + evdev, windows, focus,
        │                composition, theme decorations
        │                + Wayland protocol → GTK (GNOME), Qt (KDE) apps,
        │                  Firefox, Electron; X11 apps through Xwayland (0.8.3)
        ▼
 Linux kernel (minimal Debian 13, generic kernel with DRM)
```

| Component    | Status      | Description                                                   |
|---------------|-------------|---------------------------------------------------------------|
| `server/src/` (kms, input, canvas) | **M1 done** | Display (KMS), input (evdev), 2D rasterizer |
| `server/src/ui/` | **M2 done** | Nodes, styles, flexbox, text, images, painting, damage, QuickJS |
| `runtime/`    | **M2 done** | React renderer (`@lordos/runtime`): a host config for the stock `react-reconciler` package, CSS → native, events |
| `themes/default/` | **M2 done** | Flow (named Lord Default until 0.8.5, Lord Flow until 0.8.9.6.1): theme with a menu bar, a dock and an app launcher, with our own assets |
| `server/src/ui/js_sys.c` | **M3 done** | System APIs: fs (writes in the home folder and the user's mounts; since 0.8.5 reads the whole tree except `/proc`, `/sys`, `/dev`, `/run`), /proc, settings, themes, session |
| `sdk/` | **M3 done** | `@lordos/sdk`: windows, settings, tokens, controls, system hooks |
| `apps/` | **M3 done** | Apps as packages (`manifest.json` + `index.jsx`), independent of the theme |
| `themes/classic/` | **0.8.3 done** | Classic (named Classic until 0.8.5): second full appearance (taskbar, start menu, snapping, menus inside the window since 0.8.5) and a base for new themes (`THEMES-GUIDE.md`) |
| `server/src/term/` | **M4 done** | Our own terminal: xterm emulator, PTY, drawing, session holders (see `TERMINAL.md`) |
| `server/src/ui/otf.c`, `fonts.c` | **M4 done** | Our own OpenType (GSUB substitutions, CBDT emoji) and catalog of installed fonts: no HarfBuzz or fontconfig |
| `apps/terminal/` | **M4 done** | Native Terminal app (tabs, panes, profiles…) |
| `sdk/i18n.js`, `assets/locales/` | **M5 done** | Text, plurals and formats per language and region (see `LANGUAGES.md`) |
| `server/src/keyboard.c` | **M5 done** | Keyboard with libxkbcommon: every XKB layout, compose; the Caps Lock, Num Lock and Scroll Lock lights (`input_set_leds`, EV_LED on the grabbed keyboards) |
| `server/src/admin.c` | **M5 done** | Privileged helper with closed actions (region, time zone, language packs) |
| `server/src/ui/bidi.c`, `unicode.c`, `shape.c`, `textlayout.c` | **M5b done** | Full Unicode bidi, Arabic shaping and marks (GSUB/GPOS), per-script font fallback, CJK line breaking, mirrored interface (`direction`) |
| `server/src/ime.c`, `sdk/ime.js` | **M5b done** | Input methods: Korean, Japanese (SKK), Chinese (pinyin) |
| `server/src/app/`, `ui/js_broker.c`, `runtime/app-host.js` | **M8 done** | App mode: each `.lpk` as an isolated process (`lord-server --app <id>`), a Wayland client of the compositor, with a permission broker (see `PRIVACY.md`) |
| `server/src/sec/`, `ui/js_sec.c` | **M8 done** | Isolation of .lpk apps (Landlock+seccomp+cgroup), per-app permissions and Ed25519 signing (see `PRIVACY.md`, `SIGNING.md`) |
| `server/src/wl/`, `sdk/wayland.js` | **M6 done** | Our own Wayland compositor on libwayland-server: GTK and Qt apps as theme windows (see `WAYLAND.md`) |
| `server/src/tp/`, `wl/wl_input.c`, `js_input.c`, `sdk/trackpad.js` | **done (VM, uinput)** | Our own touchpad and touchscreen driver on evdev (no libinput): pointer acceleration, tap, finger clicks, palm rejection, kinetic scrolling, pinch, swipe; gestures and touches for Wayland apps (see `TRACKPAD.md`) |
| `server/src/doc/`, `js_doc.c`, `apps/pdf`, `apps/fonts`, `apps/characters` | **M9** | Documents: the sandboxed helper `lord-doc` (Poppler, libarchive, FreeType) and its apps: PDF Viewer, archives and Quick Preview in Files, Fonts, Emoji & Symbols (see `DOCUMENTS.md`) |
| `server/src/print/`, `js_print.c`, `sdk/printdialog.jsx`, `apps/scanner` | **M9** | Printing: our own IPP client against CUPS, our own mDNS, eSCL scanners, the system print dialog (see `PRINTING.md`) |
| `server/src/media/`, `js_media.c`, `sdk/media.js`, `apps/{photos,player,screenshots,camera,recorder}` | **M9** | Media: the sandboxed helper `lord-media` (FFmpeg, libva) and the Photos, Player, Screenshots, Camera and Recorder apps; `media` node, audio over shared memory with the PipeWire stream in lord-server, protected windows in every capture (see `MEDIA.md`, `PRIVACY.md`) |
| `server/src/netperm/`, `server/src/fw/`, `js_fw.c` | **M8** | Per-app firewall: the root service `lord-netperm` enforces the rules with cgroup BPF in the sessions; Rule column in the Monitor and Trusted / Restricted apps in Settings (see `FIREWALL.md`) |
| `server/src/media/hwdec.c`, `sdk/video.js`, `assets/browser/video/` | **0.8.2** | Video in the browser without hardware decoding: per-boot VP9/AV1 decoding probe, the closed admin action `video-optimize` and LordOS's own Chromium extension that asks YouTube for H.264 and offers a lower quality when video stutters (see `VIDEO.md`) |
| `server/src/fan/`, `js_fan.c`, `sdk/cooling.jsx` | **M8** | Fans: the root service `lord-fand` drives them by temperature; Settings → Cooling and Monitor → Cooling (see `FANS.md`) |
| `server/src/share/`, `js_fileshare.c`, `apps/settings/FolderSharing.jsx` | since 0.8.10.5 | Folder sharing over SMB (#528): the closed `fileshare-*` actions, Debian's `smbd` in LordOS's own unit without root, the root mount helper `lord-sharemount` and the network check `lord-sharenet` (see `FOLDER-SHARING.md`) |
| `server/src/monitor/`, `js_monitor.c`, `apps/monitor/` | **M8** | Monitor: CPU, memory, network, disks, processes and per-app connections with a map; its own thread only while the app is open, sock_diag and country by IP from a local database (see `MONITOR.md`) |
| `server/src/vault/`, `js_vault.c`, `sdk/vault.js`, `apps/passwords` | **M9** | Passwords and the system keyring (the Passwords UI runs as its own isolated process): the sandboxed helper `lord-vault` (Monocypher: XChaCha20-Poly1305, Argon2id), own `.lvault` format, FIDO2/CTAP2 client, session keyring opened at login, Secret Service on D-Bus with own code (see `PASSWORDS.md`); one more process for each other open vault (in development, `PASSWORDS-VAULTS.md`) |
| `server/src/net/netd.c`, `remote/netsup.c` | **M9** | `lord-netd`: the network belongs to the system. A root service started and supervised by `lord-sessiond` at boot, serving the `net-*` actions for every session (see `NETWORK.md`) |
| `server/src/disk/`, `js_disk.c`, `sdk/disks.js`, `apps/disks` | **M9** | Disks: listing without root (sysfs, udev database, mountinfo), our own SMART reader (ATA PASS-THROUGH over SG_IO, NVMe health log), closed `disk-*` actions, bootable USB verified with SHA-256 (see `SYSTEM.md`) |
| `server/src/imager/`, `server/src/firstrun/`, `js_imager.c`, `apps/imager`, `desktop/imager` | **0.8.4** | LordOS Imager: verified image → removable drive (`imager-*` actions, `xz` and `curl` as the user), the Raspberry Pi first-run file and its applier `lordos-firstrun`, and the same UI as a Tauri app for other computers (see `IMAGER.md`) |
| `server/src/fw/fwlists.c`, `fwsub.c`, `server/src/fetch/`, `server/src/sec/netconn.c`, `apps/monitor/NetTree.jsx`, `Blocklists.jsx`, `sdk/netmodel.js`, `sdk/netstatus.jsx` | **0.8.5** | Monitor → Network, second generation: blocklists (the sandboxed downloader `lord-fetch`, compiled into lord-netperm's maps), the deny mode, LordOS's components in their own scopes (the `--net-connector` processes), the system services' traffic, the tree, chips and view menu, the menu bar network item (see `MONITOR.md`, `FIREWALL.md`) |
| `server/src/sysreport/`, `server/src/app/probe.c`, `apps/sysinfo`, `apps/sysprobe` | **0.8.5** | System Information: the hardware collector behind `lordos-sysreport report` and `lordos-fetch`, the app (Overview, Hardware, Compatibility, Checks, Report) and the Sandbox Probe system package (see `BENCHMARK.md`) |
| `server/src/testbench/` | **0.8.5** | Test Bench (`lordos-testbench`): a Wayland client that checks the display server from the outside (frame timing, presentation, keyboard, pointer, protocols, an optional GLES 3D view) (see `BENCHMARK.md`, `RESULTS.md`) |
| `server/src/tls/`, `server/src/pkg/sources_admin.c`, `apt/catalog.json` | **0.8.5** | The package engine's HTTPS (the sandboxed relay `lord-tls`), the signed featured banner, and vendor APT repositories from LordOS's catalog added and removed by the closed `pkg-source-add`/`pkg-source-remove` actions (Store → Artificial Intelligence and Commercial; see `PACKAGES.md`, `UPDATES.md`) |
| `server/src/safe/`, `disk/safe_*.c`, `remote/safesup.c`, `vault/safevault.c`, `vault/luks2.c`, `js_safe.c`, `sdk/safe*.js` | since 0.8.10.5 | Safes (`ENCRYPTED-DISKS.md` part A): an encrypted file that opens as a disk. `lord-vault` reads its LUKS2 header from a descriptor and hands the volume key to the root helper through a pipe; `safe-open` and `safe-close` attach it (loop device, one fixed `dm-crypt` table, ext4 with `nosuid,nodev`) and unmount it. `safe-freeze` and `safe-thaw` (`disk/safe_room.c`) hold an open safe while the disk below it is about to fill. After the session, `lord-sessiond` closes what was left open (`remote/safesup.c`), with `disk/safe_end.c`, the closing code both share: it links nothing that opens a safe. No library and no program is added: `mkfs.ext4` and `e2fsck` run in the disk tools' sandbox |
| `server/src/lan/`, `js_lan.c`, `sdk/lan.js`, `apps/files/network.jsx` | **0.8.7** | Files → Network: a bounded pass over the LAN (mDNS, ports 445 and 2049 at most 30 connections a second) on a thread of lord-server, its answers read by the sandboxed helper `lord-lan`; SMB and NFS shares mounted by the kernel's clients through the closed `share-mount` action (see `FILES.md`) |
| `server/src/clean/`, `js_clean.c`, `sdk/cleaner.js`, `apps/cleaner` | **0.8.7** | Cleaner: a read-only scan in the sandboxed helper `lord-clean`, then a plan the user confirms, run by lord-server (see `CLEANER-ARCHITECTURE.md`) |
| `server/src/rdesk/`, `js_rdesk.c`, `sdk/remotedesk.jsx`, `apps/remote-desk` | **0.8.7** | Remote Desk: RDP and VNC in the sandboxed helper `lord-rdesk`, drawn by the engine as a media node (see `FILES.md`, "Remote desktop") |
| `server/src/mail/`, `js_mail.c`, `sdk/{mail,calendar,contacts}.js`, `apps/{mail,calendar,contacts,reminders}` | **M9** | Mail, Calendar, Contacts and Reminders (each app an isolated process since 0.8.2): the sandboxed helper `lord-maild` (IMAP with IDLE/CONDSTORE, SMTP, CalDAV/CardDAV, OpenSSL) with no sockets of its own — `lord-server` connects only to configured servers and hands it the fd; own MIME, HTML sanitizer, iCalendar, vCard and XML parsers (see `MAIL.md`) |
| `server/src/backup/`, `js_backup.c`, `sdk/backup.js`, `apps/backup` | **M9** | Backups: hard-link snapshots in a lord-server thread (nice 19, idle I/O), hourly/daily/weekly retention, optional encryption with the vendored Monocypher; several jobs, each with its folders and its destinations (in development, `BACKUP-JOBS.md` section 16); no root and no `admin.c` actions (see `SYSTEM.md`) |
| `server/src/logs/`, `js_logs.c`, `sdk/logs.js`, `apps/logs` | **M9** | Logs: our own systemd journal reader (no libsystemd), LordOS logs, system logs for admins through a closed action, live follow with inotify (see `SYSTEM.md`) |
| `server/src/ui/tzif.c`, `js_help.c`, `sdk/{notify,alarms,statusitems,help}.js`, `apps/{clock,help}` | **M9** | Clock (our own TZif reader, session alarms with the app closed), session notifications, menu-bar status items, Help (markdown articles in es/en/pt, welcome tour, Search source) (see `SYSTEM.md`) |
| `server/src/ui/grab.c`, `cursor.c`, `sdk/windowshell.jsx` | **M8** | Windows: moving and resizing in C (one event per frame, no JS), a layer for the window being moved, edges on all 4 sides and corners, our own cursors and `cursor-shape-v1` (see `WINDOWS.md`) |
| `server/src/outputs.c`, `kms.c`, `hw/display.c`, `ui/paint.c` (`paint_view`) | **M9** | Several displays (extend and mirror, arrangement by EDID identity, hotplug) and sharp HiDPI at 100–300 % per display: one logical space, each display painted at its own resolution; one `wl_output` per display, xdg-output, fractional-scale-v1 (see `DISPLAYS.md`) |
| `server/src/hw/`, `ui/js_hw.c`, `sdk/hardware.jsx`, `sdk/defaults.js` | **M9** | Settings' hardware pages: displays (EDID, live modes with a 15 s revert, per-display persistence, software rotation and 100–300 % scale, Night Light on the gamma LUT or by software), Bluetooth (BlueZ over our own D-Bus client, pairing agent), battery and power profiles, idle (DPMS, lock, sleep), date and time, notifications from Linux apps (`org.freedesktop.Notifications`) and default apps (`mimeapps.list`); kernel uevents and D-Bus signals, no polling (see `SETTINGS.md`) |

### Flow of a frame

1. An event arrives (evdev) → `hit_test` finds the node under the cursor → `__lordEvent` in JS.
2. React updates state → the reconciler calls `lord.setStyle/appendChild/...` → nodes are marked.
   Only the style properties that changed are sent (`applyStyle` in `runtime/style.js`). Since 0.8.6
   `applyProps` in `runtime/index.js` also skips converting a node's style when its
   flattened style has the same keys, in the same order, with the same primitive values as last time
   (kept as a copy, so a style object changed in place is still seen; not when a converted value is
   NaN, which `applyStyle` re-sends every time). The calls are exactly the ones it sent before:
   `server/tests/runtime_props_test.mjs` checks it against the runtime with the skip turned off.
3. `lord-server` recomputes the layout, computes the damaged region and repaints only that region.
4. It copies the scene to the back buffer, draws the cursor, and page-flips on the next vblank.

## Dependency policy

Besides the kernel and libc, only these are allowed:

| Dependency          | Why                                                       | How       |
|----------------------|---------------------------------------------------------------|------------|
| kernel headers   | DRM / evdev ioctls                                            | system    |
| `libwayland-server`  | serializes the Wayland protocol that GTK/Qt speak (M6, in use) | system    |
| `libwayland-client`  | "app mode" (`lord-server --app <id>`): each isolated `.lpk` app is a Wayland client of the compositor (M8); same family and source package as `libwayland-server` | system    |
| `libxkbcommon`       | XKB keyboard layouts (M5) and what Wayland apps require (M6) | system    |
| Mesa: `libgbm`, `libEGL`, `libGLESv2` | GPU composition and dmabuf buffers from apps (games); optional: without a 3D GPU or without the `-dev` packages it builds and runs without Mesa (approved by the user on 2026-10-16, see `GPU.md`) | system |
| QuickJS              | ES2023 JavaScript engine, ~1 MB, written in C                  | vendored|
| `stb_truetype`, `stb_image` | fonts and images (`lord-server`, `lord-doc`, `lord-maild`, and `lord-clean` for similar images); public domain, a single header | vendored|
| `stb_image_write`    | PNG for the remote desktop's lossless refresh of still areas and cursor images (`lord-sessiond`), Remote Desk's computer pictures (`rdesk/thumb.c`, in lord-server), and images written by the `lord-doc` and `lord-maild` helpers; public domain | vendored|
| OpenSSL (`libssl`, `libcrypto`) | TLS. **Only four binaries link it directly** (`lord-rdesk` also loads it, through libfreerdp): `lord-sessiond` (remote desktop on the LAN, `REMOTE.md`), `lord-maild` (IMAP/SMTP/CalDAV/CardDAV, certificates checked against the system CA store, `MAIL.md`) and, since 0.8.5, `lord-fetch` (the blocklist downloads, sandboxed, no sockets of its own, `FIREWALL.md` "Blocklists") and `lord-tls` (the package engine's HTTPS, sandboxed, `PACKAGES.md` "HTTPS"), and (in development, Mail roadmap stage 3) `lord-mailsig` (libcrypto only: S/MIME signatures of received mail, sandboxed, fds only, `MAIL.md` "Signatures"). Never `lord-server` | system |
| FreeRDP (`libfreerdp3`, `libfreerdp-client3`, `libwinpr3`) | RDP in the sandboxed `lord-rdesk` (0.8.7, `FILES.md`, "Remote desktop"); its client library only for shared folders | system |
| `libcrypt`           | verifying passwords against `/etc/shadow` (`lord-sessiond`, `admin.c`) | system |
| `libsrtp2`, `usrsctp` | the remote desktop's video (WebRTC, 0.8.4): SRTP and the data channels' SCTP, in `lord-sessiond`'s bridge only (as the user, after it dropped root); with OpenSSL's DTLS and our own ICE-lite, SDP and RTP code (`remote/rtc.c`, `remote/rtcwire.c`) because Debian 13 packages no libdatachannel. Required for `lord-sessiond` since the remote desktop shows the screen only over WebRTC (the image path was removed in 0.8.4). Never `lord-server` | system |
| FFmpeg (`libavcodec`, `libavformat`, `libavutil`, `libswscale`, `libswresample`) and `libva` (+ `libva-drm`) | Decoding and encoding video, audio and images; VA-API for hardware decoding (M9, approved by the user). **Only `lord-media` links them**, the sandboxed helper (and `lord-stream` and `lord-studio`, built from its sources); the player, synchronization and interface are our own. Never `lord-server` (`MEDIA.md`) | system |
| audio.cpp (`libaudiocpp`, Apache-2.0) and its ggml (MIT) | Text to speech (0.8.8.6, `say`; Pocket TTS, Kyutai, weights CC-BY-4.0; approved by the user). **Only `lord-tts` links them**, the sandboxed helper (`server/src/doc/h_tts.c`); audio.cpp at the commit `tools/tts/fetch-audiocpp.sh` pins, built with Pocket TTS only, ggml's CPU kernels for every x86-64 generation and Vulkan, in `/usr/lib/lordos/lib/tts`. No voice model ships with LordOS. Never `lord-server` (`VOICE.md`) | pinned source |
| whisper.cpp (`libwhisper`, MIT) and its ggml (MIT) | Speech to text, dictation (0.8.10; approved by the maintainer on 2026-11-30). **Only `lord-stt` links them**, the sandboxed helper (`server/src/stt/lordstt.c`); whisper.cpp at the commit `tools/stt/fetch-whispercpp.sh` pins (v1.9.5), CPU only, ggml's CPU kernels for every x86-64 generation as backend modules, in `/usr/lib/lordos/lib/stt`. No Whisper model ships with LordOS (`lordos-ai-whisper-*` packages). Never `lord-server` (`VOICE.md` "Dictation") | pinned source |
| llama.cpp's `llama-server` (MIT), a separate program | Sentinela's local model engine (since 0.8.9.6, `SENTINELA.md`, approved by the maintainer on 2026-11-23). **Linked by nothing of LordOS**: LordOS's own `llama.cpp` package (the Store's catalog, built from a pinned upstream release) is run by `lord-llm` in its sandbox (own user and network namespace, Landlock, seccomp: no network, only a 0600 Unix socket), started on demand and stopped when idle. Its models are signed `lordos-llm-*` packages (Qwen3, Apache-2.0). (In development, awaiting approval: the engine on a GPU through the package's own Vulkan module, `libvulkan1` and Mesa at run time; CUDA only through the optional `llama.cpp-cuda` package, which needs NVIDIA's driver and CUDA runtime from NVIDIA's own repository and is never part of the base system; docs/AI.md "The Brain on the GPU") | LordOS package |
| PipeWire's client library (`libpipewire-0.3`) | Sharing a screen or a window with a Linux app (0.8.8.8, the ScreenCast portal, approved by the maintainer): the video source node and the app's restricted connection. **Only `lord-screencast` links it**, the sandboxed helper (`server/src/cast/lordscreencast.c`), with no real-time module, no D-Bus and no socket of its own: lord-server connects the user's PipeWire socket and hands the fds over. Never `lord-server`, which keeps its own native-protocol code for the guard (`sec/pwguard.c`) (`WAYLAND.md`, "Sharing a screen or a window") | system |
| Tesseract (`libtesseract`) | Text recognition (0.8.8.6, Screenshots' "copy the text", approved by the user). **Only `lord-ocr` links it**, the sandboxed helper (`server/src/doc/h_ocr.c`); it brings Leptonica, libarchive, libcurl and libgomp. The language data is Debian's (`tesseract-ocr-eng` as a dependency, Spanish, Portuguese, French and Italian recommended). Never `lord-server` or `lord-doc` | system |
| ncnn (BSD-3-Clause), with the glslang (BSD-3-Clause and others) its release carries | Image upscaling, Real-ESRGAN ×4 ("Enhance image (×4)", approved by the maintainer on 2026-11-28; `AI.md` "Image"). **Only `lord-upscale` links it**, statically, the sandboxed helper (`server/src/doc/h_upscale.c` on lord-doc's loop): the release `tools/upscale/fetch-ncnn.sh` pins by SHA-256 (Debian 13 has no ncnn), Vulkan compute through ncnn's own loader (libvulkan dlopen'd) and its own OpenMP runtime. The models are LordOS's packages `lordos-ai-esrgan-x4` and `lordos-ai-esrgan-x4-anime` (upstream's BSD-3-Clause weights, converted by `tools/upscale/esrgan2ncnn.py`). Never `lord-server` | pinned source |
| WPE WebKit (`libwpewebkit-2.0`; WPEPlatform, or the legacy `libwpe` and `wpebackend-fdo`) | Web apps (0.8.8.8, `WEBAPPS.md`, approved by the maintainer). **Only `lord-web` links it**, one process per web app and profile, in the optional package `lordos-web`; it brings GLib/GIO, GStreamer and libsoup, and `lord-web` also uses GIO (the session bus), EGL (the dmabuf path) and `libwayland-client`. One backend is built (`server/src/web/webback.h`, `mk/web.mk`): WPEPlatform (WPE WebKit 2.54, LordOS's backport for Debian 13: Debian's source package rebuilt with WPEPlatform's headless and Wayland backends and the legacy API, without its DRM backend so WebKit links no `libinput` or `libudev`; `tools/pkg/build-wpewebkit.sh`, `WPEWEBKIT.md`, published with its source; issue #142, in development) or the legacy API (Debian 13's 2.48). WebKit's own sandbox (bubblewrap, `xdg-dbus-proxy`) runs its web and network processes and is never turned off. Never `lord-server` | system (2.54: LordOS's backport, LordOS APT repository) |
| Poppler (`libpoppler-glib`) and libarchive | PDF and archives (M9, approved by the user). **Only `lord-doc` links them**, the sandboxed helper; Poppler brings cairo, FreeType and fontconfig, which `lord-doc` also uses for font samples and for building PDFs. Never `lord-server` (`DOCUMENTS.md`) | system |
| `clang` (build time only) | the BPF programs of `lord-netperm` (`np.bpf.c`, `clang -target bpf`); they are embedded in the binary. Without clang (`BPF=0`) the service runs without BPF. Neither libbpf nor bcc is used | build machine |
| NVIDIA's NVML (`libnvidia-ml.so.1`, part of NVIDIA's proprietary driver; not shipped by LordOS) | Monitor → GPU's numbers for NVIDIA cards (since 0.8.9.6, approved by the maintainer on 2026-11-24). **Only `lord-nvgpu` loads it** (`dlopen`, only from the fixed root-owned system library folders, `RTLD_NOW \| RTLD_LOCAL`), the sandboxed helper `server/src/monitor/nvgpu_main.c`; never linked into or loaded by `lord-server`, and `nvidia-smi` is never run (`MONITOR.md`, "NVIDIA") | system, when NVIDIA's driver is installed |
| Hunspell (`libhunspell-1.7.so.0`, Debian's `libhunspell-1.7-0`) and its dictionaries (`hunspell-*`) | Spell checking in LordOS's own text fields (since 0.8.9.6.2, approved by the maintainer on 2026-11-26). **Only `lord-spell` loads it** (`dlopen`, only from the fixed root-owned system library folders, `RTLD_NOW \| RTLD_LOCAL`), the sandboxed helper `server/src/spell/lordspell.c`; the dictionaries (`/usr/share/hunspell`) reach it as descriptors lord-server opened. Never linked into or loaded by `lord-server`. The images ship `hunspell-en-us`, `hunspell-es` and `hunspell-pt-br`; others install from Settings → Keyboard (`SPELLING.md`) | system |
| Monocypher 4.0.2 | XChaCha20-Poly1305, Argon2id/Argon2d, BLAKE2b, ChaCha20 for the Passwords vault and the KeePass importer (`lord-vault`), and for encrypted backups (`lord-server`, `server/src/backup/crypt.c`: XChaCha20-Poly1305, Argon2id and BLAKE2b; since 0.8.0) (approved by the user; CC0/BSD-2, one C file). **Those two link it, and nothing else**; `lord-server` uses it only for Backups, on the person's own files and with a key that stays in locked memory. Its official test vectors run in `make test` (`PASSWORDS.md`, `SYSTEM.md` "Encryption") | vendored |
| nanosvg (commit `239e102`) | SVG icons of Linux apps (0.8.8.8): the tray's symbolic icons and apps that only ship SVG, parsed and rasterized with hard limits on size, elements, nesting, shapes and points (approved by the maintainer on 2026-11-10; zlib, two headers, `third_party/nanosvg/README.md`). **Only `lord-media` links it**, in its sandbox, on an fd lord-server opened (`helper/lm_svg.c`, `MW_SVG`); never `lord-server` (`MEDIA.md`, "SVG icons") | vendored |
| EFF word list, 10k common passwords | passphrase generator and the offline "breached" check (CC BY 3.0 US / MIT), embedded in `lord-vault` | `third_party/wordlists` |
| Inter, Plus Jakarta Sans, JetBrains Mono | interface, display and terminal fonts (OFL) | `assets/fonts` |
| Noto Sans Arabic, Devanagari, Thai and CJK SC, subset | LordBench's shaping workload (0.8.6): Debian 13's fonts subset to its fixed paragraphs by `tools/gen-lbfonts.py` (fontTools, on the maintainer's machine only, not a build dependency) and built into `lord-bench` with Inter Regular, which opens no files (OFL; `BENCHMARK.md`) | `server/src/bench/fonts` |

**Xwayland** (Debian's `xwayland` package, 0.8.3) is not linked by anything: it is a separate
program that `lord-server` starts on demand for X11 apps (`WAYLAND.md`, "X11 apps (Xwayland)").
The X window manager inside `lord-server` speaks the X11 protocol itself (`server/src/wl/xwm.c`,
`x11wire.c`): no libxcb or libX11. Without the package, X11 apps simply don't open.

**Samba** (Debian's `samba` package) is not linked by anything either: Settings → Sharing → Folder sharing
installs it on demand, and LordOS's own unit runs its `smbd` without root (`FOLDER-SHARING.md`).

**systemd-zram-generator** (Debian's package, 1.2.1; 0.8.10.1, approved by the maintainer on 2026-12-07) is a
packaging `Depends` of `lordos`, not linked by anything: systemd runs it at boot to make `/dev/zram0`, sized by
LordOS's drop-in `/usr/lib/systemd/zram-generator.conf.d/50-lordos.conf` (`packaging/systemd/zram-generator-lordos.conf`;
`SESSIONS.md`, "Memory"). It is a small Rust program that needs only libc and libgcc_s. LordOS's own code only reads
`/proc/swaps` (`sec/cgroup.c`, the reclaim's room) and migration 016 starts the device once on an updated system.

React (`react`, `react-reconciler`) is a dependency **of the theme**, not of the system: it is bundled
with esbuild inside the theme's `.js`. Since 0.7.0 it is React 19.3.1 with `react-reconciler` 0.34
(the default theme weighs 367 KB with all the apps; React 18 was ~40 KB less). Node.js is only
used on the development machine.

Besides `lord-server`, these programs and helpers run (root services, then sandboxed helpers):

- **`lord-netd`** (M9, root): the system network, started and supervised by `lord-sessiond` at boot;
  only the `net-*` actions of `admin.c`. libc only. See `NETWORK.md`.

- **`lord-sessiond`** (root, `lordos.service`): the login screen, the session list, the
  monitor and the remote desktop. See `SESSIONS.md` and `REMOTE.md`. The remote desktop shows the
  screen only as WebRTC video, from a bridge process that runs as the signed-in user: ICE over UDP
  and over TCP on the remote desktop port (the root connection child only routes an ICE-TCP socket
  to its bridge over `/run/lordos/rtc`), TURN over UDP, TCP or TLS, ICE restarts and reconnection.
- **`lord-server`**: one session per user, always without a monitor of its own (`--headless`); the
  monitor and the browsers look at it through its socket.
- **`lord-netperm`** (root, `lord-netperm.service`): per-app network permissions. It attaches its
  cgroup BPF programs to `lordos.service` and reads each user's rules. No network of its own and no
  execution. See `FIREWALL.md`.
- **`lord-fand`** (root, `lord-fand.service`): fans by temperature from the first boot (the
  Raspberry Pi 5 fan header and motherboard PWM chips). No capabilities, no network, executes
  nothing; sessions pick a profile over `/run/lordos/fand.sock`. See `FANS.md`.
- **`lordos-fileshare.service`** (since 0.8.10.5; off until Settings → Sharing turns it on): Debian's `smbd` as the system
  user `lordos-share`, seeing only the shared folders. Root runs only in `lord-sharemount`, which its unit starts to bring
  those folders in and take them away. **`lord-sharenet`** (`lordos-fileshare-net.service`, no privilege) keeps it stopped
  away from the networks where it was turned on. See `FOLDER-SHARING.md`.

- **`lord-doc`** (M9): the documents helper. `lord-server` launches it when needed, with a
  fixed path (next to its binary) and no arguments. It runs as the user, without network and sandboxed
  (Landlock + seccomp), and works only with the fds `lord-server` passes it. It opens PDFs,
  archives, fonts and images that come from outside. See `DOCUMENTS.md`.
- **`lord-media`** (M9): the media helper, just like `lord-doc`: fixed path, no arguments,
  as the user, no network or files (only the fds `lord-server` passes it, including the
  camera and the render node), in `sandbox_apply_helper`. It decodes and encodes with FFmpeg; the
  frames come back through sealed shared memory and the audio goes to a ring whose PipeWire
  stream belongs to `lord-server`. See `MEDIA.md`.
- **`lord-studio`** (LordOS Studio, since 0.8.9.5; E-S1 approved by the maintainer on 2026-11-22): `lord-media`'s camera
  built with `LM_STUDIO`, plus LordOS's own inference (`server/src/media/studio/nn.c`, MediaPipe's Selfie Segmenter
  converted to our `.lnn` file) and the guided filter, blur and picture composite, on the GPU (GBM + surfaceless EGL +
  GLES 3 on the render node fd, like `lord-bench`) or the CPU. Same rules as `lord-media`: fixed path, no arguments,
  fds only (the camera, the render node, the model whose SHA-256 lord-server checked, a background picture), V4L2 and
  DRM/dma-buf ioctls only, no network, no PipeWire, no exec. See `CAMERA-STUDIO-PLAN.md`.

- **`lord-vault`** (M9): the Passwords and keyring helper. Same rules as `lord-doc`/`lord-media`
  (fixed path, no arguments, minimal environment, `sandbox_apply_helper`: no network, no new
  sockets, no exec), but it lives for the whole session: it holds the decrypted vaults in an
  `mlock`/`MADV_DONTDUMP` arena, receives the vault folder, picked files, the FIDO2 hidraw device
  and the already-connected session D-Bus socket as fds, and serves the Secret Service. See
  `PASSWORDS.md`. (Since 0.8.10.5) It also reads and writes the header of a safe, on a descriptor and never a path, on
  a thread of its own; the safe's volume key leaves it only through a pipe to the root helper (`ENCRYPTED-DISKS.md`).

- **`lord-maild`** (M9): the Mail, Calendar, Contacts and Reminders helper. Same rules as
  `lord-doc` (fixed path, no arguments, minimal environment, `sandbox_apply_helper`), lives while
  the session does (it sends mail later, keeps IMAP IDLE and computes alarms with the apps closed).
  It speaks IMAP, SMTP, HTTP/WebDAV and TLS (OpenSSL) but **cannot create sockets**: it asks
  `lord-server` (`mail/mailc.c`) for a connection, and `lord-server` connects only to the servers
  of the accounts file (or, after *Load Images*, to public addresses for remote images) and passes
  the connected fd. Its only writable folder is its cache. See `MAIL.md`. (Since 0.8.9.6.3) For a
  Microsoft sign-in account it also talks to the fixed token endpoint (`login.microsoftonline.com:443`, allowed only
  while such an account exists); the refresh token lives in Mail's keyring item, the access token in its memory.

- **`lord-oauthcb`** (since 0.8.9.6.3, approved 2026-11-29): the loopback redirect listener of
  Mail's Microsoft sign-in, started by `lord-server` (`mail/mailoauth.c`) for one sign-in from a fixed path. libc
  only. One TCP socket on 127.0.0.1 (kernel-chosen port), then Landlock with no file access and its own seccomp
  allowlist (read, write, close, poll, accept, exit); at most 8 connections, 5 minutes, 8 KiB per request; it hands
  the code and state to `lord-server`, which checks the state and passes the code to `lord-maild`. See
  `MAIL.md`, "Sign in with Microsoft".

- **`lord-fetch`** (0.8.5): the blocklist downloader. Same rules as `lord-maild` (fixed path, no
  arguments, minimal environment, `sandbox_apply_helper` after loading the CA bundle, no sockets of
  its own); it lives for one download job, gets each list's already-connected socket, speaks TLS
  and one HTTP GET with a size limit, parses the list strictly and returns normalized lines in a
  sealed memfd. See `FIREWALL.md`, "Blocklists". Two more jobs, each approved on its own: the weather widget's
  forecast (`FQ_WEATHER`, `api.open-meteo.com` only, numbers back) and the Store's rankings from Flathub's API
  (`FQ_FLATHUB`, E10, `flathub.org` only, a number from a closed list of paths in, app ids out; `FLATPAK.md`,
  "Rankings from Flathub's API").

- **`lord-clean`** (0.8.7): Cleaner's read-only scanner. Same rules as `lord-doc` (fixed path, no
  arguments, minimal environment, `sandbox_apply_helper` in scope `lordos-cleaner` before reading anything, and it
  refuses to run without Landlock). It gets each root as an opened folder over SCM_RIGHTS, walks with `openat2` and
  `statx`, and answers with records lord-server validates. It writes nothing. For similar images it also decodes pictures
  (`stb_image`, PNG, JPEG, GIF and BMP), the only decoding in Cleaner and never in `lord-server`. See `CLEANER-ARCHITECTURE.md`.

- **`lord-lan`** (0.8.7): reads what the local network answers for Files → Network. Same rules as
  `lord-fetch` (fixed path, no arguments, minimal environment, `sandbox_apply_helper` before anything is read), no
  sockets or files; libc only. It gets mDNS datagrams and sockets lord-server already connected (SMB2 negotiate and an
  anonymous share list, portmapper and mountd), with our own parsers, and answers with text lord-server validates. See
  `FILES.md`, "Network".

- **`lord-rdesk`** (0.8.7): one RDP or VNC connection for Remote Desk, in a scope of its own (firewall app
  `desktop:lordos-rdesk`). It connects, applies `sandbox_apply_helper` (no new sockets, no exec) and paints into a memfd
  lord-server shows, with no window or toolkit: our own RFB client for VNC, libfreerdp for RDP. Since 0.8.8.4 the
  remote computer's sound goes into an audio ring lord-server makes and plays (`rdesk/rdesksnd.c`), and lord-server
  keeps a picture of each computer from the shared picture (`rdesk/thumb.c`). See `FILES.md`, "Remote desktop".

- **`lord-tls`** (0.8.5): the package engine's HTTPS. The Store's download child (as `nobody`, in
  `lordos-net-store.scope`) connects the TCP socket itself and execs only `<lord-server dir>/lord-tls`
  (root's, not writable by others) with no arguments, an empty environment, the socket on fd 3 and a
  socketpair on fd 4. It reads one host line, loads the CA bundle, applies `sandbox_apply_helper`,
  verifies the certificate chain and the host name (TLS 1.2+, SNI) and then only relays bytes; it never
  parses HTTP or decides about packages (the signed index still does), and an https:// download is
  never redirected to http://. See `PACKAGES.md`, "HTTPS".

- **`lord-ocr`** and **`lord-tts`** (0.8.8.6): text recognition for Screenshots (Tesseract) and the text-to-speech
  engine (audio.cpp and ggml), each `lord-doc`'s helper loop built with its one library and the only binary that links
  it. Same rules as `lord-doc` (fixed path, no arguments, `sandbox_apply_helper`): `lord-ocr` gets the cropped pixels in
  a sealed memfd and reads only `/usr`; `lord-tts` gets the models folder as an fd. See `VOICE.md`.
- **`lord-stt`** (0.8.10, approved 2026-11-30): dictation's speech to text (Whisper through whisper.cpp). lord-server
  starts it for one job with only descriptors (the request line, the model opened read-only, the audio as a sealed
  memfd of 16 kHz floats, an empty memfd for the text), after the microphone it owns has been closed; no network, no
  files, no fork, no exec. See `VOICE.md`, "Dictation".
- **`lord-upscale`** (since 0.8.9.6.3, approved 2026-11-28): Real-ESRGAN ×4 for pictures, `lord-doc`'s helper loop with
  ncnn only (statically linked). lord-server hands it the decoded pixels in a sealed memfd and the models folder as a
  read-only fd; it answers the enlarged pixels in a sealed memfd, checked for exactly the size asked. With a render
  node it runs on Vulkan, reaching only `renderD*` (as `lord-tts`), else on the processor. See `AI.md`, "Image".
- **`lord-spell`** (since 0.8.9.6.2, approved 2026-11-26): the spell checker. lord-server (`spell/spellsvc.c`) starts it
  from the fixed path next to it with no arguments, an empty environment, a socketpair on fd 0 and the chosen
  dictionaries' `.aff` and `.dic` (opened read-only from `/usr/share/hunspell`) on fds 3…; it dlopens Hunspell, loads
  them, closes every other descriptor and applies `sandbox_apply_helper` before answering. Strict length-capped frames
  both ways (`spell/spellproto.c`): words in, a verdict or at most 8 suggestions out. The person's dictionary is
  written by lord-server, never by the helper. See `SPELLING.md`.
- **`lord-say`** (0.8.8.6): reads text aloud for the desktop and is the `say` command. It holds no speech code and
  starts `lord-tts`; lord-server starts it from the fixed path next to it with fixed arguments, in its own process
  group, with the text on a sealed memfd, never in its arguments. See `VOICE.md`.
- **`lord-llm`** (Sentinela, since 0.8.9.6): the launcher of the local model engine. lord-server starts it from the
  fixed path next to it with no arguments and three fds (the model, its 0700 runtime folder, `/usr/bin/llama-server`
  as `O_PATH`); it lowers its priority, enters `lordos-sentinela.scope` (2 cores, a memory cap), applies
  `llmjail_apply` (user and network namespace, Landlock, seccomp with no `connect` and only `AF_UNIX` stream sockets)
  and execs the engine with fixed arguments. (In development, awaiting approval) lord-server names a backend in one
  closed environment word (`cpu`, `vulkan`, `cuda`): each has its own fixed arguments, and only that GPU's device nodes
  enter the sandbox. See `SENTINELA.md` and `AI.md`.
- **`lord-sftp`** (0.8.8.7): the Terminal's Files mode. It gets the channel lord-server opened on the tab's own `ssh`
  control socket and the local file as fds, never a path, in `sandbox_apply_helper`. See `TERMINAL.md`.
- **`lord-sql`** (0.8.8.7): one process per Databases connection. It gets the connected socket from the `sql`
  connector (or from lord-server for a local Unix socket), loads the CA bundle and applies `sandbox_apply_helper`
  before it reads a byte; it speaks the MySQL protocol itself and links OpenSSL. No sockets of its own, no files.
- **`lord-bench`** (0.8.6): LordBench's workloads, in `sandbox_apply_helper`; it checks its own sandbox before any
  work. See `BENCHMARK.md`.
- **`lord-vm`** and **`lord-vmdisplay`** (Machines): `lord-vm`, one per running machine, is the sandboxed supervisor
  that drives QEMU over QMP with cgroup limits and owns the machine's folder; `lord-vmdisplay`, also one per machine,
  receives and checks its picture and input through QEMU's D-Bus display, sandboxed, with no files and no network.
  See `VIRTUALIZATION.md`.
- **`lord-pgpv`** (0.8.9, approved by the maintainer on 2026-11-22): checks the OpenPGP signature of a system the person
  added to Machines. Fixed path next to lord-server, no arguments, an empty environment; it gets the key, the checksum file
  and the detached signature as three sealed memfds and the fingerprint on a pipe, applies `sandbox_apply_helper` (no
  network, no files, no exec) before reading them, verifies with LordOS's own `pkg/pgp.c` (libc only) and prints one line,
  `valid <fingerprint>` or `invalid <reason>`, which lord-server reads strictly before it looks for the image's SHA-256 in
  the checksum file itself. See `VIRTUALIZATION.md` 5.6.1.
- **`lord-screencast`** (0.8.8.8): one per screen-sharing session, the only binary that links `libpipewire-0.3`.
  lord-server connects the user's PipeWire socket and hands the fds over, and the frames come through a sealed memfd
  ring; it applies `sandbox_apply_helper` (scope `lordos-screencast`, no socket, `connect`, `bind`, process `clone`
  or `exec`) before the connection speaks. See `WAYLAND.md`, "Sharing a screen or a window".
- **`lord-web`** (0.8.8.8, the optional package `lordos-web`): the LordOS Web Runtime, one process per web app and
  profile and the only binary that links WPE WebKit. Only lord-server starts it, from the fixed path next to it with
  exactly `--app <app> --profile <profile>` (plus `--inspect`, only while developer mode is on: WebKit's inspector on
  127.0.0.1 for that window, reached by the browser only through lord-web's own gate, `WEBAPPS.md` "Developer tools"), both checked against the registry; it is a Wayland client of the
  compositor, and WebKit's own sandbox runs its web and network processes. See `WEBAPPS.md`.
- **The `lord-log` child** (0.8.8.8): a small child of lord-server and of each root daemon that stamps the lines of
  its stderr pipe into its log file under `/var/log/lordos` and caps the files. See `SYSTEM.md`, "Log files".

- **The components' connectors** (0.8.5): `lord-server --net-connector mail|print|lists`, the same
  binary re-executed with a fixed argv (like the terminal holders), each in its own
  `lordos-net-<name>.scope`, only creating and connecting sockets for lord-server so the kernel
  counts and decides them as that component (`sec/netconn.h`, `FIREWALL.md`, "LordOS components in
  their own scopes").

- **Packaged apps' companions** (0.8.8): a native app a Verified author signed, installed by a `.deb` in the
  root-owned `/usr/lib/lordos-apps/<id>/` and checked at every load, may run one signed helper program of its own,
  started with the app and stopped with it, in a strict sandbox (`sandbox_exec_companion`). It may hand live media to a
  sandboxed `lord-media` that the app shows in a `<MediaView>`, and reaches the screen-sharing API on a descriptor
  `lord-server` gives it only when the manifest declares `screen-share`. See `PACKAGED-APPS.md`.

- **`lord-pkexec`** (0.8.8): `/usr/bin/pkexec` is diverted to this small unprivileged front, which asks the session's
  `lord-server` (`$XDG_RUNTIME_DIR/lordos-pkagent.sock`) to be the polkit authentication agent for its caller and then
  becomes the real pkexec. `lord-server` draws the password prompt and hands the password to polkit's own setuid helper;
  nothing of LordOS runs as root for it. See `PRIVACY.md`, "Authentication for Linux apps".

`lord-server` can still run on its own, with its own DRM and evdev, for development.

Sockets and services a user session's `lord-server` offers besides its own (0.8.8):

- **Screen sharing:** `$XDG_RUNTIME_DIR/lordos/share.sock` (0600), the screen-sharing API for an app the launcher
  started, separate from remote desktop, with a consent prompt, an indicator with Stop and grants in a root-owned
  file. The login screen's `lord-server` doesn't create it, and it stops delivering while the session is locked or
  away from the monitor. See `SCREEN-SHARING.md`.
- **Its own xdg portal:** `org.freedesktop.portal.Settings` (mode, accent, button order),
  `org.freedesktop.portal.FileChooser` (the system file dialog for Linux apps), `OpenURI` (links and files
  opened the way LordOS opens them, asked first for an app in the background), `Inhibit`, `ScreenCast` (version 4,
  with `Session`; the frames go out through `lord-screencast`, `WAYLAND.md`, "Sharing a screen or a window") and
  `GlobalShortcuts` (version 1, `SHORTCUTS.md`, "Linux apps' global shortcuts"), plus
  `org.freedesktop.ScreenSaver`'s Inhibit (both count as the compositor's idle inhibition), on the session bus
  (`server/src/ui/portal.c`), without xdg-desktop-portal. See `WAYLAND.md` and `FLATPAK.md`, "Portals".

Data shipped with LordOS for the Monitor (`MONITOR.md`): `assets/monitor/geoip-country.mmdb.xz`
(DB-IP Lite Country, CC BY 4.0, read by our own MaxMind DB reader) and the Natural
Earth map (public domain). libmaxminddb is not used.

System data that is read (not linked): `xkb-data` (layouts), `libx11-data`
(only the compose tables in `/usr/share/X11/locale`), `locales` and `tzdata`.

System fonts (for example `fonts-noto-color-emoji` for emoji, or Fira Code) are
optional: if present, the Terminal offers them; HarfBuzz, FreeType and fontconfig are not linked.

Since M7, what LordOS does with its own code and what it delegates to a Debian program:

- **Our own code, no libraries:**
  - OpenPGP (RSA, Ed25519), SHA-256/512, xz, HTTP and the dependency resolver (`server/src/pkg`;
    since 0.8.5 HTTPS goes through the `lord-tls` relay above, which alone links OpenSSL);
  - the sandbox, permissions and signing of `.lpk` apps (`server/src/sec`): Landlock,
    seccomp, cgroup v2, Ed25519 (signing and verifying) and a JSON reader, with no external libraries;
  - the WebAssembly interpreter (`server/src/wasm`);
  - the PulseAudio protocol client (`server/src/sound`);
  - netlink, DHCP and WireGuard (`server/src/net`);
  - the CUPS IPP client, mDNS/DNS-SD and eSCL (`server/src/print`, M9): no libcups, avahi-client
    or SANE;
  - the SMB2 and ONC RPC clients of Files → Network (`server/src/lan`, 0.8.7), only as far as naming a server and
    listing what it shares: no libsmbclient or libnfs. Mounting is the kernel's `cifs` and `nfs`.
- **Debian services spoken to over their protocol:** CUPS (IPP over
  `/run/cups/cups.sock`; it manages the queue and the drivers, see `PRINTING.md`).
- **D-Bus services (Settings, `SETTINGS.md`):** BlueZ (`bluetoothd`), power-profiles-daemon and
  systemd-timedated on the system bus, with our own D-Bus client (`vault/dbus.c`); lord-server also
  serves `org.freedesktop.Notifications` on the session bus, owns `org.kde.StatusNotifierWatcher` and hosts the
  tray (`server/src/ui/sni.c`, `WAYLAND.md`, "Tray icons"), serves `org.lordos.WebApps1` for `lord-web` (`Ask`,
  `SetBadge`; `WEBAPPS.md`) and is an MPRIS client of the players Linux apps publish (`server/src/hw/mpris.c`). No libdbus, sd-bus or libbluetooth.
- **Debian programs** (with a fixed path, never linked, launched by the `admin.c` helper):
  - `dpkg`: unpacking and configuring;
  - `mkfs.vfat`, `mkfs.exfat`, `mkfs.ext4`, `mkfs.ntfs` (optional) and their label tools: formatting
    and renaming in Disks (M9, `disk-*` actions);
  - `wpa_supplicant`: Wi-Fi;
  - `openvpn`;
  - `resolvectl` and `networkctl`.
  - `powerprofilesctl`, `systemctl suspend`/`reload systemd-logind` and `timedatectl` (Settings'
    closed `power-*` and `time-*` actions, `SETTINGS.md`);
  - `smartctl` (0.8.2, `smart-*` actions) and, on the Raspberry Pi 5, `rpi-eeprom-update` (0.8.4.1,
    Settings → Board firmware).
- **Sound server:** PipeWire, over the PulseAudio protocol.

apt, libapt, gpgv, zlib, liblzma, NetworkManager, wireguard-tools, libpulse,
libpipewire (except in the sandboxed `lord-screencast`, see the table), libcups, avahi-client and SANE are not used. `curl` is used only by LordOS Imager's
`imager-*` actions (0.8.4), run as the user with a fixed path, never linked (`IMAGER.md`).

Forbidden: X11/Xorg (Xwayland is a separate program started on demand, see above), wlroots, libdrm, libinput, Mesa as a requirement (only as the optional GPU path), WebKit/Chromium,
GTK/Qt inside LordOS; bubblewrap, flatpak, firejail or libseccomp for isolation (it is
our own code using Landlock and seccomp-bpf directly). The one exception is `lord-web`, the optional web app runtime
(above): a separate program that links WPE WebKit, whose own web and network processes run under WebKit's bubblewrap
sandbox. Vendored = copied as source code into `third_party/`.

## Platforms

| Architecture | Machines | Status | Image |
|---|---|---|---|
| x86-64 (amd64) | PC with UEFI or BIOS; Intel or AMD GPU, or no 3D GPU (CPU); NVIDIA through Mesa (nouveau: one GT 730 composes on the GPU, #283; NVK untested) or NVIDIA's own driver (experimental, `NVIDIA-PLAN.md`) | primary: tested on VMs and on 22 physical machines (14 Intel GPUs, 4 AMD, none NVIDIA; `HARDWARE-REPORT.md`) | live ISO with installer (`ISO.md`) |
| ARM64 (aarch64) | **Raspberry Pi 5** (the only supported board) | tested on the board (`RASPBERRY.md`, release tests in `ISO.md`) | SD/NVMe image, `tools/rpi/build-img.sh` (`RASPBERRY.md`) |
| ARM64 (aarch64) | generic UEFI machines and virtual machines | new in 0.8.7: tested on emulated QEMU only (`ISO.md`, "The arm64 ISO") | live ISO with installer |

The code is the same. The differences:

- **Build:** the Makefile detects `ARCH` with `$(CC) -dumpmachine` and never uses
  `-march=native`.
  - On aarch64 the NEON loops in `canvas.c` (`NEON=0` turns them off) and `STBI_NEON` are enabled.
  - On x86-64 everything is portable C (stb uses SSE2 by itself).
- **Display and GPU:**
  - The card is chosen because it has connectors (`server/src/drmcard.h`), not because it is `card0`.
  - On ARM boards the display (vc4) and the GPU (v3d) are different devices. Mesa joins them
    (kmsro), lord-server advertises the GPU's render node to apps and only sends the display
    the modifiers the plane accepts (`IN_FORMATS`).
- **16K memory pages** (the Pi 5 kernel): nothing in LordOS assumes 4096.
- **Seccomp:** the allow list uses `#ifdef` for the syscalls arm64 doesn't have (`open`, `stat`,
  `epoll_wait`, `pipe`…).
- **Kernel:** on x86-64, Debian's; on the Raspberry Pi, the one from the Raspberry Pi archive (Debian
  13's doesn't handle the Pi 5). Mesa is Debian's on both.

## Why not a browser

WebKit or Chromium cost between 100 and 300 MB of RAM per process and are not our own.
LordOS's goal is to run on very low-end machines. With React on our own
engine, the theme writes JSX and styles, but it is rendered with a subset of CSS
(flexbox, colors, rounded borders, shadows, blur, transitions) that we do control.

## Theme model

A theme is a JS package that exports React components with a fixed contract:
`Desktop`, `MenuBar`, `Dock`, `Launcher`, `ControlCenter`, `WindowFrame` and its tokens
(colors, radii, shadows, fonts, wallpaper). The theme talks to the server only through
`@lordos/sdk` (`useWindows()`, `launch()`, `focus()`, `close()`…), never directly.
The default theme, Flow, follows a familiar menu-bar-and-dock desktop layout, drawn with
our own icons and wallpapers; no third-party desktop assets are used or redistributed.

## JavaScript layers

```
themes/<theme>/  full desktop (bars, dock, window frames)               ─┐
apps/<id>/       content of each window, independent of the theme       ─┤ a single bundle
sdk/             @lordos/sdk: windows, settings, tokens, controls       ─┤ per theme
runtime/         @lordos/runtime: React renderer, CSS → native, events  ─┘ (esbuild)
```

The theme and the apps communicate through the token contract (`useTheme`) and the SDK's window
manager (`wm`). Switching themes discards the whole QuickJS context and loads the
other bundle; settings persist on disk.

## Security

- In a session, `lord-server` runs as the user, started by `lord-sessiond`, which lends it the DRM and
  input devices (`SESSIONS.md`). Run on its own for development, it starts with sudo only to open
  DRM, evdev and the console; right away it switches to the session user (`SUDO_USER` or `--user`), keeping only `CAP_SYS_TTY_CONFIG`.
- `lord.fs` writes only in the home folder and the user's mounts (after `realpath`), with a deny list
  of folders the system reads to launch or install something or that store a security decision;
  since 0.8.5 its reading calls reach the whole tree as the user, except `/proc`, `/sys`, `/dev` and
  `/run` (`FILES.md`).
- `lord.settings` only writes `~/.config/lordos/settings.json` (max. 64 KB, atomic write, 0600).
- `lord.themes.use` only accepts plain folder names in `themes/`; a theme that fails
  to load is banned to avoid loops.
- LordOS's own JavaScript (themes, login screen, app host, system apps) only runs if it matches
  `code-manifest.json`, signed with the release key and checked by lord-server at load time from the
  same read that is evaluated (`server/src/sec/codesig.c`, `SIGNING.md`, "Verified system code").
  A modified bundle is not run: another theme, or the built-in recovery screen.
- There is no API to run arbitrary commands. JS can start a process only through
  `lord.term.create()`, which launches the user's own login shell (the one in `/etc/passwd`)
  with no capabilities and no `SUDO_*` variables, just like any terminal emulator;
  `lord.apps.launch(id)` and its variants, which run only the `Exec` line of an installed `.desktop`
  without a shell (`WAYLAND.md`), except a `Terminal=true` entry, which they never run: its parsed
  `Exec` waits in a one-shot slot (random 128-bit token, 10 s, single use, at most 4 pending), and
  `lord.term.create({ app: token })` types it, shell-quoted in C, into a new tab's login shell
  (`TERMINAL.md`, Security; JS never sees or chooses the command); and `lord.apps.launchPackage(id)`, which starts an installed `.lpk`
  as an isolated process (`PRIVACY.md`).
- The clipboard belongs to the session (in memory). Terminal programs can write it
  (OSC 52) but not read it.
- Manifest `permissions` are enforced since M8: each `.lpk` runs isolated and the broker checks every
  call against the user's decisions (`PRIVACY.md`).
- Installing a home `.lpk` (`lord.apps.installPackage`) is refused in C unless the package is signed with the LordOS
  key and not revoked (`sig_install_allowed`, since 0.8.10): apps from other authors are planned for 1.0
  (`SIGNING.md`). Apps installed before keep running, and can be removed.
- External Wayland apps (M6) only see their own surfaces.
- Documents that come from outside (PDFs, archives, fonts, scanner images) are opened
  only in `lord-doc`, sandboxed. A malicious file can bring that process down, but not
  `lord-server`. Extracting never writes outside the destination folder (`DOCUMENTS.md`, «Extracting
  without leaving the folder»).
- Media (videos, music, photos, the camera) are decoded only in `lord-media`, sandboxed and
  without the PipeWire socket. Screen, microphone and camera ask for permission (`sec/perms.c`, checked
  in C), and protected windows (`wm.setProtected`, `wm.open`'s `protected`) are an opaque neutral fill with a lock in
  every picture that leaves the compositor: screenshots, recordings, the remote desktop, screen sharing and portal
  stills. Every such picture is painted in capture mode (`paint_capture*`) or is a copy of one (`media_composed`), and a
  media source's own pixels leave only through `media_src_exportable` (`PRIVACY.md`, "Protected windows").
- Printers: managing queues (add, remove, default) is authorized by CUPS. Only
  users in the `lpadmin` group (the administrators) can do it, identified with PeerCred over
  the unix socket. There is no new root action in `admin.c` (`PRINTING.md`).
