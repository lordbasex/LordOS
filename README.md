<p align="center">
  <a href="https://lordos.org">
    <img src="docs/brand/png/logo-horizontal-light-800.png#gh-light-mode-only" alt="LordOS" width="360">
    <img src="docs/brand/png/logo-horizontal-dark-800.png#gh-dark-mode-only" alt="LordOS" width="360">
  </a>
</p>

<h3 align="center">The free, fast and secure Linux desktop.</h3>

<p align="center">
  <a href="https://lordos.org"><b>lordos.org</b></a> ·
  <a href="https://lordos.org/#download">Download</a> ·
  <a href="https://lordos.org/features/own-desktop/">Features</a> ·
  <a href="https://lordos.org/gallery/">Gallery</a> ·
  <a href="https://lordos.org/paper/">Paper</a> ·
  <a href="https://lordos.org/faq/">FAQ</a> ·
  <a href="docs/README.md">Docs</a>
</p>

LordOS is a free GNU/Linux distribution based on Debian, with its own desktop environment:
a display server and Wayland compositor written in C, its own interface engine, and native apps
made to feel calm, clear and private. It runs on 64-bit PCs and on the Raspberry Pi 5, and the
Linux apps you already use (Chromium, Firefox, GTK and Qt apps) run alongside the native ones. The machines it has
been reported on (40 so far: 24 with Intel graphics, 5 with AMD, 7 with NVIDIA) are listed in
[`docs/HARDWARE-REPORT.md`](docs/HARDWARE-REPORT.md).

<p align="center">
  <img src="docs/screenshots/desktop-overview-light.png#gh-light-mode-only" alt="The LordOS desktop" width="860">
  <img src="docs/screenshots/desktop-overview-dark.png#gh-dark-mode-only" alt="The LordOS desktop in dark mode" width="860">
</p>

## Everything you need. Nothing you don't.

| | |
|---|---|
| **[A desktop of its own](https://lordos.org/features/own-desktop/)** | Its own display server and Wayland compositor in C and its own interface engine, on a solid Debian base. Smooth on 64-bit PCs (amd64; [what it has been run on](docs/HARDWARE-REPORT.md)), and light enough for the Raspberry Pi 5 (arm64). |
| **[Private by design](https://lordos.org/features/private-by-design/)** | Installable LordOS apps run isolated and ask before using your camera, microphone, files or network. You decide. |
| **[A firewall you can see](https://lordos.org/features/visible-firewall/)** | Watch every connection on a live world map, then allow or block it per app, by domain, address or network, and restrict camera, microphone, files and more. Subscribe to public blocklists of ads, trackers and malware, or deny everything a rule doesn't allow. |
| **[Passwords built in](https://lordos.org/features/passwords/)** | A vault for passwords, 2FA codes and cards that unlocks with a password or a USB key. Keep it in a standard `.kdbx` file, in the folder you choose, if you want other password managers to open it. |
| **[Safes](https://lordos.org/features/files/)** | An encrypted file that opens as a disk in Files, for what nobody else should read. It closes when you sign out, and any Linux with `cryptsetup` opens it too. |
| **[Mail, Calendar, Contacts](https://lordos.org/features/mail-calendar/)** | Native apps for your accounts, with remote images blocked until you say so. |
| **[LordOS Web Runtime](https://lordos.org/features/web-apps/)** | Web apps installed as LordOS apps, with their own window, Dock icon and unread count. Each app and each profile runs in its own sandboxed process, and the Store offers a catalog of 37. |
| **[Your Linux apps too](https://lordos.org/features/linux-apps/)** | Chromium, Firefox and GTK apps fit right in, with the same window frame and dark mode. |
| **AI apps in the Store** | A curated catalog: Claude Code, Claude Desktop, Visual Studio Code, Cursor, Codex CLI, goose, opencode, and llama.cpp and whisper.cpp to run models on your own computer, each from a pinned, verified source. The Store downloads over HTTPS. |
| **System Information** | Every piece of hardware and what LordOS makes of it, a report you can read before you copy it, and checks that try LordOS's security claims on your own computer. A Performance tab runs LordBench: quick and full tests shown against reference machines, never as one score. Community hardware reports: share yours on GitHub with your own account (LordOS sends nothing); the Compatibility panel shows the accepted ones, and [`docs/HARDWARE-REPORT.md`](docs/HARDWARE-REPORT.md) compares every machine reported so far (40). |
| **Cleaner** | See what uses the disk and remove what can safely go. A scan only reads, and nothing changes until you review and confirm a plan. |
| **Remote Desk** | One app for RDP and VNC, drawn by LordOS itself, with no client window or toolkit. Files connects to servers too: SMB, NFS, SFTP, FTP and WebDAV open as folders. And other computers of your network can open the folders you choose to share, off until you turn it on. |
| **Moving wallpapers** | Short loops behind the desktop and the login screen, for a compatible GPU with hardware decoding, with no software mode. They pause when nobody sees them. |
| **Disk Formats** | One Store item opens NTFS, exFAT, FAT, HFS+ and APFS volumes on the desktop, with every driver's license and source shown first. HFS+ and APFS are read-only. |

Measured, not promised: on the final ISO test before the first release (a 0.7.0 build, 2026-10-18) the
whole system idled at **465–487 MB of RAM**, of which `lord-server` (the display server with the whole
desktop) was **32–36 MB**, and booted in about **16 s** (see [`docs/ISO.md`](docs/ISO.md), "Final ISO
test"). The released 0.8.5-beta, updated in place on a VMware VM with GPU composition, used **592 MB** for
the whole system about five minutes after sign-in and showed its first frame **7.4 s** after the kernel
started ([`results/0.8.5-beta/vmware-fusion`](results/0.8.5-beta/vmware-fusion)). What is isolated today, exactly, is in
[`docs/PRIVACY.md`](docs/PRIVACY.md).

## Get LordOS

The latest release is **[0.8.10.5-beta](https://github.com/lordbasex/LordOS/releases/tag/v0.8.10.5-beta)**
(2026-12-28), with safes, shared folders and a vault that is a standard file, many fixes, and no new images: installed systems get it through Store → Updates and `apt`. To install
LordOS, use the images below and then update from the Store: the amd64 ones are
[0.8.10.3-beta](https://github.com/lordbasex/LordOS/releases/tag/v0.8.10.3-beta)'s and the arm64 ones
[0.8.10.1-beta](https://github.com/lordbasex/LordOS/releases/tag/v0.8.10.1-beta)'s (arm64 has nothing newer yet).
Releases are signed and published on [GitHub Releases](https://github.com/lordbasex/LordOS/releases)
and on [lordos.org](https://lordos.org/#download). Before you download, see
[what LordOS needs](https://lordos.org/requirements/) and
[how to run it in a virtual machine](https://lordos.org/virtual-machine/).

- **PC (64-bit):** a live and installable ISO, `lordos-live-0.8.10.3-amd64.iso`. Try it without installing.
- **Intel computers of 2006 to 2020 that came with a system of their own, by model** (in development for the next version, almost none tried yet): [which models, and what each one needs](docs/MAC-SUPPORT.md).
- **Virtual machine:** an OVA for VirtualBox and VMware, `lordos-0.8.10.3-amd64.ova`. Give any virtual machine at least 4 CPUs and 4 GB of memory, ideally 16 GB with many apps.
- **Generic arm64 (UEFI):** a live and installable ISO for arm64 machines and virtual machines,
  `lordos-live-0.8.10.1-arm64.iso`, new in 0.8.7. Tested on emulated QEMU only.
- **Raspberry Pi 5:** a ready-to-flash image for SD card or NVMe, `lordos-0.8.10.1-rpi5-arm64.img.xz`,
  with fan control and our own kernel. The Raspberry Pi 5 and the Raspberry Pi 500 (same image) are the supported boards.
- **Already running LordOS?** It updates in place from the signed repository on lordos.org.
- **Android apps (beta), on x86-64 PCs with LordOS 0.8.10.3 or later:** Settings → Android → *Turn on Android apps*, then
  install them from the Store. They come as two packages of their own, about 0.6 GB to download and 2.6 GB installed, with
  no new LordOS version; if Settings still says "Soon", press Check for updates in Store → Updates. Not for arm64 or the
  Raspberry Pi. Drawing with the graphics card is still in development, so games and heavy 3D aren't for it; apps built only
  for ARM don't install; and almost all its tests were on virtual machines
  ([`docs/ANDROID-IMAGE-PACKAGE.md`](docs/ANDROID-IMAGE-PACKAGE.md)).
- **Already on Debian 13?** Install LordOS on top of your current system with one command:

  ```sh
  curl -fsSL https://lordos.org/install.sh | sh
  ```

**Verify your download.** `SHA256SUMS` is signed with the LordOS release key (Ed25519),
fingerprint `c7155b8e6bbbb180f907381994d06af76d333016cd6f3facf67cadd053ea108e`. See
[code signing](https://lordos.org/legal/code-signing/) and [`docs/SIGNING.md`](docs/SIGNING.md).

Status: **beta**. See [`CHANGELOG.md`](CHANGELOG.md) and [`docs/ROADMAP.md`](docs/ROADMAP.md).

## Documentation

- [`docs/README.md`](docs/README.md): the index of every document.
- [The paper](https://lordos.org/paper/) ([`docs/PAPER.md`](docs/PAPER.md)): vision, architecture,
  security model, performance and roadmap, with links to the source files.
- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md): components, processes and dependencies.

## Repository map

- `server/`: `lord-server` (display server and Wayland compositor: DRM/KMS and evdev straight
  from the kernel, without X11, libdrm or libinput) plus `lord-sessiond`, `lord-netd`,
  `lord-netperm`, `lord-fand` and the sandboxed helpers (`lord-media`, `lord-doc`, `lord-vault`,
  `lord-maild`, `lord-fetch`, `lord-tls`, `lord-clean`, `lord-lan`, `lord-rdesk`, `lord-screencast`,
  `lord-tts`, `lord-ocr`, `lord-sftp`, `lord-sql`, and LordBench's `lord-bench`), and `lord-web`, the
  LordOS Web Runtime, one process per web app and profile inside WebKit's own sandbox.
- `runtime/`: `@lordos/runtime`, the React renderer for lord-server.
- `sdk/`: `@lordos/sdk`, the API for themes and apps.
- `apps/`: the native apps. See [`apps/README.md`](apps/README.md).
- `themes/`: complete desktops in React, swappable live. See [`themes/README.md`](themes/README.md).
- `assets/`: fonts, icons, the brand and Alma, and the UI texts per language.
- `tools/`: ISO and Raspberry Pi image builders, the Debian installer, release signing, the website.
- `web/`: the [lordos.org](https://lordos.org) website.
- `third_party/`: QuickJS, stb, Monocypher and word lists, vendored (see [`THIRD_PARTY.md`](THIRD_PARTY.md)).

## Building from source

On the development machine (needs Node.js):

```sh
npm install && npm run build        # bundles every theme with the SDK and the apps
```

On Debian 13 (see [`docs/VM-SETUP.md`](docs/VM-SETUP.md) for the full list of packages):

```sh
make -C server -j4 && make -C server test
```

Images: [`docs/ISO.md`](docs/ISO.md) (PC) and [`docs/RASPBERRY.md`](docs/RASPBERRY.md) (Raspberry Pi 5).

## Contributing and security

- [`CONTRIBUTING.md`](CONTRIBUTING.md) and the [code of conduct](CODE_OF_CONDUCT.md).
- Found a vulnerability? Please read [`SECURITY.md`](SECURITY.md) and don't open a public issue.
- Bugs and ideas: [how to report](https://lordos.org/legal/issues/).

## Support the project

LordOS is free and open source. If it makes your computer better, help us keep building it:
[lordos.org/#support](https://lordos.org/#support).

## Made by iPERFEX

LordOS is developed by [iPERFEX](https://www.iperfex.com/?lang=en). Meet Alma, the guardian of
LordOS, in the [brand guide](docs/LORDOS-BRAND.md). To work with us on LordOS (sponsorship,
collaborations, custom apps or support), see [lordos.org/about](https://lordos.org/about/).

## License

MIT for LordOS's code (see [`LICENSE`](LICENSE)). Each third-party component keeps its own
license (see [`THIRD_PARTY.md`](THIRD_PARTY.md) and [`docs/COMPLIANCE.md`](docs/COMPLIANCE.md)).
The LordOS name, logo and Alma are covered by the [trademark policy](https://lordos.org/legal/trademark/).

Copyright © 2026 [iPERFEX](https://www.iperfex.com/?lang=en). All rights reserved for the website, brand and content; the code is free software under the MIT license.
