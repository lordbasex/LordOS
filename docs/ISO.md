# LordOS live ISO

An image to boot LordOS from a USB stick or a CD on any 64-bit PC (and, since 0.8.7, on
UEFI arm64 machines and virtual machines: "The arm64 ISO" below), without installing anything. It
is the LordOS distribution itself (a minimal Debian 13 with the LordOS desktop environment) and
it boots straight into the desktop. It's for testing real hardware: the GPU (Intel, AMD; NVIDIA has no report yet),
sound, Wi-Fi and displays. What it has been run on so far is in `HARDWARE-REPORT.md`. It is the first step of M8 (the
installable image).

| | |
|---|---|
| ![bios](iso-bios-boot.png) | ![uefi](iso-final/live-about.png) |
| VM with SeaBIOS: boots on its own into LordOS | VM with OVMF (UEFI); screenshot from the final 0.7.0 ISO test |
| ![grub](iso-grub-menu.png) | ![terminal](iso-final/live-services.png) |
| Boot menu (screenshot from before the grub font fix: the borders showed up as "?") | Network via LordOS's own DHCP, DNS, `ping` without root, sound (PipeWire) and boot in 11.8 s (screenshot: services and network in the final 0.7.0 ISO test) |

## Writing it to a USB stick

The ISO is **hybrid**: it is written as is, without special tools. Careful: the whole USB stick is
erased.

- **Linux and other Unix-like systems:**
  ```sh
  sha256sum -c lordos-live-0.8.8-amd64.iso.sha256      # or: shasum -a 256 -c …
  sudo dd if=lordos-live-0.8.8-amd64.iso of=/dev/sdX bs=4M status=progress conv=fsync
  ```
  `/dev/sdX` is the whole USB stick (not a partition). On BSD-derived systems it is usually `/dev/rdiskN`: find
  it with the system disk tool and unmount it first.
- **Other systems:** Rufus in **DD** mode (when it asks "ISO or DD", choose DD) or balenaEtcher.
- **Ventoy** also works: copy the `.iso` onto the stick.

Then boot the PC from the USB stick: usually F12, F11, F8 or Esc at power-on, depending on the
motherboard. It works with **UEFI** and with **BIOS/Legacy**. **Secure Boot** has to be off (see
"Pending").

## Boot menu

| Entry | What for |
|---|---|
| LordOS · live | normal, in English (the default language) |
| Check this computer · nothing is installed | `lordos.check=1`: the session opens System Information on its Performance tab instead of the installer (0.8.7). Nothing is measured until the user asks. The interface is in English, like the first entry |
| LordOS · safe mode: no GPU | passes `lordos.gpu=0` → `LORD_GPU=0`: lord-server doesn't use the GPU path and composites on the CPU |
| LordOS · Español (Argentina) / LordOS · Português / LordOS · Français | `lordos.lang=es` / `lordos.lang=pt` / `lordos.lang=fr`: the interface in that language the first time |
| LordOS · copy to RAM | `toram`: copies the system to memory and the USB stick can be removed. The ISO is about 1.1 GB and all of it goes to memory, so give the machine at least 4 GB |
| Install automatically · lordos-auto.conf: erases the disk it names | `lordos.auto=1` (in the package since 0.8.8.1; on the ISO from 0.8.9): the unattended install from a configuration file on a disk labelled `LORDOSAUTO`, in text, also on the first serial port. Never the default; it stops before touching any disk when something is missing or doesn't match. See [UNATTENDED.md](UNATTENDED.md) |

The GRUB menu itself is in English (GRUB's default). Every entry except safe mode and the unattended install
boots with the boot splash (`splash`); those two boot in text (`nosplash`).

## Firmware and displays

The ISO boots with **UEFI** and with **legacy BIOS** (a hybrid image from `grub-mkrescue`: El
Torito for BIOS and `efi.img` for UEFI). Secure Boot has to be off. For virtual machines the
smoothest setup is UEFI firmware, at least 4 CPUs and 4 GB of memory (16 GB is the ideal with many apps;
2 CPUs are too few) and the "Debian 64-bit" guest type; legacy BIOS works too since 0.8.1.

**The 0.8.0 legacy BIOS bug.** On VMware Fusion with BIOS firmware (2 GB, 2 vCPUs, SVGA) the
machine triple-faulted when the menu's 5 s timeout fired; with UEFI it booted. On Proxmox with
SeaBIOS and the "VMware compatible" display, GRUB hung right after drawing the menu (the CPU
halted in real mode, keys did nothing); with standard VGA it booted. Cause, found by bisecting the
GRUB configuration on VM 123 with small test ISOs (kernel and initrd only):
- with BIOS, GRUB draws through VBE, and `gfxmode=auto` falls back to **640×480** when the
  display reports no EDID (both VMware's SVGA and QEMU's `vmware-svga`; VMware's log shows the
  640×480 mode being set right before the fault);
- at 640×480 GRUB's graphical terminal (`gfxterm`) corrupts GRUB's own memory when its font is
  **Inter 16**, the proportional font the theme used for `terminal-font`. Without the theme's fonts,
  with Inter 14 alone, at 800×600 or 1024×768, or with GRUB's Unifont as the terminal font, the
  same 640×480 boot works.

**Fix (0.8.1).** The theme's `terminal-font` is GRUB's fixed-width "GNU Unifont Regular 16"
(the command line, the entry editor and boot messages; the menu items keep Inter), and on BIOS
`grub.cfg` asks for `1024x768x32,800x600x32,auto` so the theme's layout fits (the crown no longer
starts above the top edge). UEFI keeps `gfxmode=auto` (GOP, native mode). The theme
(`tools/iso/grub/lordos/theme.txt`) is also the installed system's, so installed systems get the
fix through the `lordos` package; their `/etc/default/grub` keeps `GRUB_GFXMODE=auto`, which is
now safe at 640×480.

**No KMS display.** LordOS draws through kernel modesetting. QEMU's VMware-compatible display is
refused by `vmwgfx` ("unsupported hypervisor", "no pitchlock"), and Debian's kernel has no
`simpledrm`, so there is no `/dev/dri/card0` with any firmware: the boot ended on a black screen.
Since 0.8.1 `vmwgfx` loads only on VMware itself and, since 0.8.8, on VirtualBox, whose default VMSVGA display needs it (VirtualBox 7.2.22, 0.8.7 ISO: VMSVGA showed no desktop, VBoxSVGA and VBoxVGA did; 0.8.8 test ISO: VMSVGA, VBoxSVGA and VBoxVGA all reach the desktop, with BIOS and with EFI). Before, it loaded only on VMware (`/etc/modprobe.d/lordos-vmwgfx.conf`, DMI vendor
check), so the firmware framebuffer stays, and lord-sessiond writes on the text console that no
display device with KMS was found and which display to choose instead. On VMware itself `vmwgfx`
works (the user's VMware machine reaches the desktop with UEFI and, since 0.8.1, BIOS).

**VMware guests** get `open-vm-tools` (shutdown and restart from the hypervisor, time sync, the
guest's IP); its units have `ConditionVirtualization=vmware` and stay inactive elsewhere
(checked on Proxmox: "unmet condition"). Shared clipboard and automatic resize need the desktop
part (`open-vm-tools-desktop`, X11) and are not supported yet. GPU or CPU composition on VMware:
see `GPU.md`.

**QEMU/KVM guests** get `qemu-guest-agent` too, from the next live ISO (the `lordos` package's side shipped in 0.8.9.5, which had no new images): Debian's udev rule starts it only when the
host gives the machine the `org.qemu.guest_agent.0` port, so it stays inactive on a computer and on a machine without an
agent. With it, and `lordos-guest.service` from the `lordos` package (`VIRTUALIZATION.md` 7.2), a LordOS machine made by
Machines' LordOS card has its guest agent and apps mode from the first boot. Installed systems keep getting it as the
Store's suggestion (`PACKAGES.md`).

**Typing lag in Chromium on VMware (0.8.0 and the first 0.8.1 ISOs):** it was a GPU-path
presentation bug, not `open-vm-tools`, and it is fixed in 0.8.1. See
[TROUBLESHOOTING.md](TROUBLESHOOTING.md), "Typing feels slow"; `tools/diag/keylag.sh` checks a
machine in two minutes.

Tested with the rebuilt ISO on VM 123 (Proxmox, q35, 4 vCPUs, emulated HD Audio):

| Firmware | Display | RAM | Result |
|---|---|---|---|
| SeaBIOS | VMware compatible | 2 GB | menu at 1024×768 ([screenshot](boot/bios-menu-1024.png)), the timeout boots the kernel (0.8.0: GRUB hung at the menu); no KMS device, so the text console explains it ([screenshot](boot/bios-no-kms-notice.png)) |
| SeaBIOS | standard VGA | 2 GB | menu, splash, desktop ([screenshot](boot/bios-std-2g-desktop.png)); 1.6 GB available after login; `open-vm-tools` inactive (unmet condition); sink ERR 0 with audio playing from ~1 to ~5 minutes after login and 2 CPU burners |
| SeaBIOS | standard VGA | 4 GB | desktop |
| SeaBIOS | standard VGA | 2 GB | "safe mode: no GPU" entry: desktop |
| OVMF (UEFI) | VirtIO GPU | 2 GB | menu at the native 1280×800 with the theme, splash with its bar, desktop: as in 0.8.0 |
| VMware Fusion, BIOS | SVGA | 2 GB | 0.8.0: triple fault; 0.8.1: not re-tested on VMware here (the same GRUB code path as the QEMU case) |
| VMware Fusion, UEFI | SVGA | 4 GB | 0.8.0 already boots to the desktop and the installer (the user's machine) |

Not tested: installing to disk on a BIOS machine with this ISO (no free test disk; the installer
writes both BIOS and UEFI GRUB, as tested on VM 117 in 0.7.0).

## The arm64 ISO

`lordos-live-<version>-arm64.iso` (released since 0.8.7-beta, tested on emulated QEMU only) is the same live system and disk
installer for generic UEFI arm64 machines and virtual machines. `tools/iso/build.sh` takes the architecture from the
host (`dpkg --print-architecture`); amd64 keeps every step as it was. On arm64:

- `linux-image-arm64` and `grub-efi-arm64-bin`; UEFI only, with no BIOS boot and no `grub-pc-bin`.
- `mksquashfs` without a BCJ filter (squashfs-tools has none for 64-bit ARM; its `arm` is the 32-bit instruction set).
- The disk installer's differences are under "Installing to disk". The firmware packages are `all`, the same list.
- The `lordos` package carries the GRUB theme on both architectures (before, amd64 only). The Pi doesn't use it.

**Building on x86-64** (VM 116): `sudo tools/iso/build-arm64.sh [work folder]` runs `build.sh` in an arm64 chroot under
qemu-user. The chroot (`/var/tmp/lordos-arm64-br`, see `RASPBERRY.md`) is only read: an overlay in a private mount
namespace takes every change. It compiles `server/build` for aarch64 in the tree it's given, so use a separate copy. On
an arm64 host, run `build.sh` itself. It needs about 6 GB free: `xorriso` checks the space for the whole ISO before it starts, with the chroot still there.

Measured on VM 116 (8 vCPUs, 4 GB) for an unsigned development build of the 0.8.6 version string, 2026-10-30:

| | |
|---|---|
| Build | about 75 min, shared with other work (the first run: 63 min for `build.sh`), all emulated |
| ISO | 980 MB (1,028,743,168 bytes), sha256 `5bb77915…31637584` |
| squashfs | 853 MB |
| uncompressed system | 2.6 GB |
| `lordos_0.8.6_arm64.deb` | 12.8 MB |

These are the 0.8.6 development build's numbers. The 0.8.8-beta release files are larger:
`lordos-live-0.8.8-arm64.iso` is 1,063,763,968 bytes and `lordos_0.8.8_arm64.deb` 22,288,464 bytes (about 22.3 MB).

**Tested** with `qemu-system-aarch64` on VM 116 under TCG (no KVM: the host is x86-64): `virt` machine, `-cpu max`, 6
vCPUs, 2.2 GB, edk2 2025.02 (`AAVMF_CODE.no-secboot.fd`, Secure Boot off), `virtio-gpu-pci` at 1280×800 without 3D,
xHCI keyboard and tablet, the ISO on virtio-scsi, a 16 GB qcow2 on virtio-blk.

| What | Result |
|---|---|
| ISO boot through GRUB | menu with the theme ([screenshot](boot/arm64-grub-menu.png)) on GOP; the menu's timeout boots the kernel; live desktop about 3 minutes after power on, with the installer open ([screenshot](boot/arm64-live-desktop.png)) |
| Live session | `lordos`, `lord-netperm` and `lord-fand` active, no failed unit; network by LordOS's own DHCP on `enp0s1` |
| Composition | CPU path, on its own: `gpu: the card (virtio_gpu) has no 3D acceleration: CPU composition`; the KMS driver is `virtio_gpu` (features `-virgl`) |
| Safe mode (`lordos.gpu=0`) | the menu's "safe mode" entry: `LORD_GPU=0` in the session (`gpu: off (LORD_GPU=0), CPU composition`), desktop and installer |
| Disk installer, through the wizard | installed onto the qcow2 in about 17 minutes ([screenshot](boot/arm64-installed.png)): GPT with `vda1` EFI and `vda2` of type "Linux root (ARM-64)", no BIOS partition; the Summary step shows that layout |
| The installer's Restart | the machine restarts into the firmware |
| Installed system, ISO removed | boots from `EFI/BOOT/BOOTAA64.EFI` (fresh firmware variables) to the login screen, first frame 60.4 s after power on under TCG; login, the desktop ([screenshot](boot/arm64-installed-desktop.png)), Store, Cleaner; root on ext4, ESP on vfat, no failed unit |

The disk installer and the installed system ran on the first build; the final one differs only by Cleaner's images in the package (below), and was booted to the desktop and in safe mode.

**Kernel and firmware findings on virtual machines.**

- Debian's arm64 kernel (6.12.113) has `virtio_gpu`, `vmwgfx`, `bochs`, `qxl`, `nouveau`, `amdgpu`, `radeon`, `msm` and
  `panfrost` as modules, and `virtio_blk`, `virtio_scsi`, `nvme`, `virtio_input` and `snd_virtio`. It has no `simpledrm`, as on
  amd64: **a machine with only a firmware framebuffer has no KMS device**, so no desktop (lord-sessiond says so on the
  text console). A virtual machine needs a virtio or similar KMS display; a headless one has nothing to show.
- Landlock, Yama, BPF LSM (in `CONFIG_LSM`) and BTF are in the kernel, with 4K pages, so the sandbox and the firewall have what
  they need; on the virtual machine `lord-netperm` is active.
- **The disk's boot entry.** The installer writes the removable path with `--no-nvram`, so a firmware finds it by itself. On
  edk2 with variables kept from the live boot and the disk at another PCI slot (the ISO's controller removed), the firmware
  did not add the disk: PXE, HTTP, then its shell. With fresh variables it booted. If that happens, run
  `FS0:\EFI\BOOT\BOOTAA64.EFI` in the shell, or reset the machine's firmware variables.
- `update-initramfs` says "No zstd" and uses gzip, because the list has no `zstd` (amd64 too): the initramfs is 82 MB.
- The installer's disk list shows a virtio disk's model as `0x1af4` (sysfs's vendor file on virtio). Only the text.

**Not tested:** real arm64 hardware, a USB stick, any hypervisor with hardware acceleration (KVM on arm64, or desktop hypervisors on ARM
laptops), a virtual GPU with 3D, sound, the browsers, a signed release build, and
Secure Boot, which has to be off as on amd64.

## Boot splash and boot menu

From power-on to the login screen LordOS shows its own look: the boot menu, then the crown with a
progress bar, then the login screen (or the desktop, with autologin) without a black frame or console
text in between.

| Boot menu (GRUB theme) | Boot splash (Plymouth) |
|---|---|
| ![Boot menu](boot/iso-grub.png) | ![Boot splash](boot/iso-splash.png) |

- **Boot menu:** the GRUB theme `tools/iso/grub/lordos/` (`theme.txt`, images and Inter as GRUB
  fonts): the navy background, a small crown, the entries in the brand colours with the selected one
  on a rounded violet band,. The ISO copies it to
  `/boot/grub/themes/lordos/`; the package installs it in `/usr/share/grub/themes/lordos/` (on arm64
  too since 0.8.7) and the disk installer sets `GRUB_THEME` to it. The entries (English, Español (Argentina) since 0.8.10.3, Español before, Português, Français,
  safe mode, copy to RAM) are the same as before; *Check this computer* joined them in 0.8.7, and the menu's height
  went from 290 to 344 for its six lines, to 396 for the seven since French joined them, and to 410 with 12 px between
  lines (18 before) for the eight since *Install automatically* joined them, which keeps the menu above the key hints. GRUB's theme has no scrollbar and takes the padding and the selection
  band's edges from that height (`get_num_shown_items`), so 290 shows five lines. `tests/livestart_test.mjs` works
  the same count out from `theme.txt` and fails if an entry wouldn't show.
- **Boot splash:** the Plymouth theme `lordos` (`tools/boot/plymouth/lordos/`, the `script`
  module), installed by the package in `/usr/share/plymouth/themes/lordos/`. The ISO installs
  `plymouth` and `plymouth-label` and selects it (`plymouth-set-default-theme lordos`) before building
  the initramfs, so it shows from the initramfs on. The bar follows Plymouth's boot progress, eased so
  it never jumps or goes back; there are no text messages, and **Esc** shows the text console as
  usual. If a disk is encrypted (LUKS), a styled password field with a lock replaces the bar.
  Since 0.8.5 the bottom right corner shows the time since the splash started, in seconds and
  milliseconds (it never goes backwards); the time from the kernel's start to LordOS's first frame
  is logged by lord-sessiond on every boot (`journalctl -b -u lordos | grep "first frame"`, kept in
  `/var/lib/lordos/boot-times.jsonl`, the last 200 boots) and shown in About LordOS → Startup time
  (`RESULTS.md`, "Boot time").
- **Installed system:** the installer writes `GRUB_CMDLINE_LINUX_DEFAULT="quiet splash
  vt.global_cursor_default=0 loglevel=3"`, `GRUB_GFXPAYLOAD_LINUX=keep`, `GRUB_TERMINAL_OUTPUT=gfxterm`
  and `GRUB_THEME` (each only when Plymouth and the themes are in the copied system), then rebuilds
  the initramfs and the GRUB menu. `nosplash` on the kernel command line (`e` in the menu) boots in
  text for one boot.
- **Hand-off:** see `SESSIONS.md`, "Boot splash": Plymouth gives up the card just before
  lord-sessiond takes it, its last frame stays until LordOS's first frame replaces it, and only then
  is Plymouth ended with `--retain-splash`.
- **On Debian (install.sh):** optional and asked for; see `INSTALL-DEBIAN.md`.

**Tested on VM 117** (OVMF, `vga: virtio`, 2026-10-18), recording the screen at 4 frames per second
over QMP (`tools/demo/record.py`): the boot menu, ~2.5 s of black while the kernel loads virtio-gpu
and Plymouth starts, the splash from ~19 s, and at ~43 s the desktop (autologin) replaces the
splash directly: no black or console frame between the last splash frame and the first LordOS one.
The journal (of the first test boot, the same hand-off code) shows the chain: `lordos.service` started (21.2 s), lord-sessiond "first frame on the
monitor" (27.9 s), `lordos-splash-quit.service` finished, then `plymouth-quit.service`.

| Last splash frame | Next frame: LordOS | The journal |
|---|---|---|
| ![Splash before the hand-off](boot/iso-handoff-1-splash.png) | ![Desktop after the hand-off](boot/iso-handoff-2-desktop.png) | ![Journal](boot/iso-handoff-journal.png) |

Not done yet: while GRUB loads the kernel it clears its terminal area to black for about a second
(visible in the recording; a known issue of 0.8.5-beta: on legacy BIOS, which reads the disc slowly,
the black rectangle inside the theme's background lasts a few seconds, seen on QEMU with SeaBIOS; 0.8.4's
ISO does the same, and neither a background image in each entry nor a hidden countdown in the theme
changed it); and an encrypted-disk (LUKS) boot was not tested on a VM, only the
static preview of the password field (`docs/boot/splash-preview-password.png`).

**0.8.10: the black rectangle is gone.** It was GRUB's terminal, which GRUB shows while it loads the chosen entry, drawn
as the theme's box (10 % margins) over the menu, black inside (rc1: over the ISO's entries for the seconds the DVD took).
The theme's terminal now fills the screen (`terminal-left/top 0`, `width/height 100%`), and the ISO's `grub.cfg` sets
`background_image` to the theme's backdrop, which GRUB shows behind the terminal's black text background: while an entry
loads, the ISO shows the menu's backdrop without its entries, and an installed system a plain text screen ("Loading
Linux …"). Checked on PROXMOX2 VM 135 (UEFI): the backdrop behind the terminal with the ISO's GRUB, the full-screen
terminal with and without the backdrop with the installed one.

The images come from `python3 tools/boot/gen-boot-assets.py` (rsvg-convert; `--preview` also
writes the static previews in `docs/boot/`). The GRUB fonts are made on a Debian with `grub-common`:

```sh
R=0x20-0x7E,0xA0-0x17F,0x2010-0x2027
grub-mkfont -s 16 -r $R -o tools/iso/grub/lordos/inter-regular-16.pf2  assets/fonts/Inter-Regular.ttf
grub-mkfont -s 14 -r $R -o tools/iso/grub/lordos/inter-regular-14.pf2  assets/fonts/Inter-Regular.ttf
grub-mkfont -s 16 -r $R -o tools/iso/grub/lordos/inter-semibold-16.pf2 assets/fonts/Inter-SemiBold.ttf
```

Inter is under the SIL Open Font License 1.1 (`assets/fonts/Inter-LICENSE.txt`).

In the live session:
- **User:** `lordos`, no password, with passwordless `sudo`.
- **root:** password `lordos`, only for the emergency console.
- **Changes:** everything you change stays in RAM and is lost on power-off. The Store and package
  installation work the same, but in memory.

## Installing to disk

On the live ISO the **Install LordOS** assistant (`apps/installer`) opens on its own. It only exists
on the live system: the manifest has `"live": true` and the SDK hides it if
`/run/live/medium/live/filesystem.squashfs` is not there.

| | |
|---|---|
| ![welcome](iso-installer-welcome.png) | ![disk](iso-installer-disk.png) |
| Welcome | Disk: model, size, contents and a strong confirmation |
| ![user](iso-installer-user.png) | ![progress](iso-installer-progress.png) |
| User, password and computer name, with validation | Installing: progress bar by phase |
| ![installed](iso-installer-installed.png) | ![terminal](iso-installer-terminal.png) |
| Booted from the disk (UEFI), with the created user | Groups, fstab with UUIDs, es_AR, time zone, no live-boot, network; sudo asks for a password |
| ![bios](iso-installer-bios.png) | ![gpu](iso-live-gpu.png) |
| The same disk booting through SeaBIOS (BIOS + GPT) | The ISO ships the GPU path (`GPU=1`); in the VM (virtio without 3D) it falls back to the CPU on its own |

Assistant steps:

1. **Welcome.**
2. **Language, region and time zone.** The language changes the interface live.
3. **Keyboard.** The layout is applied live and there's a field to try it.
4. **Disk.** Lists the disks (model, size, connection and what's on them), excluding the disk the
   live system booted from. Up to three ways to install appear: **Beside what is there** when the disk
   qualifies (see "Installing in free space"), **Choose partitions** when it qualifies (see "Manual
   partitioning") and **Erase the disk**, always; for a way that isn't offered the reason is shown. To
   erase you have to tick "I understand the whole disk will be erased" and type the disk's name
   (`sda`). To install beside, you read what stays untouched and tick a confirmation of its own. To
   choose the partitions, you review the list of every change, tick "I have checked every change
   above" and, when a change loses data already on the disk, type the disk's name too. Optional: swap
   as a file, of 2, 4 or 8 GB (or, choosing the partitions, a swap partition). On four MacBook Pro
   models, erasing the EFI partition has a warning and a tick of its own (see "MacBook Pros with a T1
   chip").
5. **User.**
   - The user name is suggested from the full name.
   - The password is typed twice.
   - The computer name is suggested as `<user>-pc`.
   - The same rules are validated again later, on the root side.
6. **Summary** and "Install".
7. **Progress**, in four phases:
   - partitioning;
   - copying the system, with the percentage reported by `unsquashfs`;
   - configuring;
   - installing the bootloader.

   At the end "Restart" appears.

How the disk ends up:

| Partition | Size | What for |
|---|---|---|
| 1 `biosboot` (EF02) | 1 MiB | grub for BIOS on a GPT disk |
| 2 `EFI` (EF00) | 512 MiB, FAT32 | grub for UEFI, at the removable path (`EFI/BOOT/BOOTX64.EFI`: boots on any firmware without an NVRAM entry); on a 64-bit computer with a 32-bit EFI, `BOOTIA32.EFI` (see "64-bit computers with a 32-bit EFI") |
| 3 `LordOS` (8304) | the rest, ext4 | the system; swap is `/swapfile` |

On **arm64** (UEFI only) there is no BIOS partition: 1 `EFI` (EF00, 512 MiB, FAT32, `EFI/BOOT/BOOTAA64.EFI`) and
2 `LordOS` (8305, the Linux ARM64 root type). `grub-install --target=arm64-efi` is the only grub target, and the wizard's
Summary shows that layout.

The installed system is a copy of the live system with these changes:

- **Live-only things removed:**
  - `live-boot` and the `lordos` user are removed, along with its passwordless sudo;
  - root is locked (`*`).
- **The new user** is in the `sudo`, `audio`, `video`, `input` and `render` groups, and has
  linger, so their PipeWire starts with the system.
- **Configuration** that gets written:
  - `fstab` with UUIDs;
  - hostname and `/etc/hosts`;
  - `/etc/default/locale`, `/etc/localtime` and `/etc/default/keyboard`;
  - the user's LordOS settings (language and keyboard);
  - a new `machine-id`;
  - the regenerated initramfs and `grub.cfg`.
- **Login:**
  - `lordos.service` starts `lord-sessiond`, which shows LordOS's own login screen
    (`SESSIONS.md`): the installer writes an empty `AUTOLOGIN=` to `/etc/lordos/session.conf`;
  - automatic login is turned on in Settings → Users;
  - the password is used for `sudo` and for administration actions.

### Installing in free space

The second mode (`"mode": "free"` in `install-run`) adds LordOS to a disk that already holds another
system. It creates exactly **one** new partition and leaves the rest alone.

What the disk needs. The root side checks each of these itself, and the wizard only shows the choice
when `install-disks` says the disk qualifies:

| Needs | Refused with |
|---|---|
| The live system booted through UEFI, and `efibootmgr` is in the image | `install.free.needUefi`, `install.free.noBootTool` |
| A GPT with a plain protective MBR: not MBR, not a hybrid MBR, not a blank disk | `install.free.mbr`, `install.free.hybridMbr`, `install.free.noTable` |
| A sound table (below) | `install.gpt.*` (which check failed, below); `install.free.tableDamaged` only when none applies |
| Exactly one EFI partition, on FAT, with 32 MB free and no `EFI/LordOS` folder yet; a FAT partition whose type is not "EFI System" (cfdisk's default type is "Linux filesystem") is named as such | `install.free.noEsp`, `install.free.fatNotEsp`, `manyEsps`, `espNotFat`, `espUnreadable`, `espFull`, `espHasLordOS` |
| An unpartitioned region of at least 8 GB (the size an erase install requires of the disk), after aligning it, and a free table slot; an existing empty partition doesn't count, it has to be deleted first | `install.free.noRoom`, `install.free.tableFull` |
| Nothing mounted, swapped or held (device-mapper, md) on the disk | `install.free.busy` |

A sound table means all of this agrees: both GPT headers and both entry arrays, read directly from
the disk, with their CRCs; `sgdisk -v` says "No problems found." with no warning but its notes that a partition doesn't end on the alignment
and that there is a gap the UEFI specification allows (exactly those texts, numbers aside): between the main entry array and the first usable
sector (every util-linux table: fdisk, sfdisk and cfdisk start the usable area at sector 2048, #361), between the main header and its entry
array (`sgdisk -j`), and between the backup entry array and the backup header (`sgdisk -e` on such a disk after it was enlarged); `sgdisk -p`
has only the lines a healthy GPT prints; and the two descriptions match, partition by partition, the first and last usable sectors included.
sgdisk answers 0 on a corrupt table, so its exit code means nothing here. An MBR disk never reaches sgdisk. Anything unknown is a refusal: at
worst, erasing is the only option offered. Tables made by util-linux (first usable 2048), parted, gdisk and sgdisk (first usable 34) are all
sound (`tests/manualpart_loop.sh`, #361 section).

When the table isn't sound, the reason says which check failed (free space and manual partitioning alike):

| What failed | Reason |
|---|---|
| The disk can't be read | `install.gpt.unreadable` |
| The main GPT header (sector 1): signature, CRC or fields | `install.gpt.primaryBad` |
| The main header is sound for a disk of another size: the disk was enlarged or shrunk after partitioning (fix: `sgdisk -e`) | `install.gpt.notAtEnd` |
| The backup header (last sector) | `install.gpt.backupBad` |
| The two copies or their entry arrays differ, or an array's CRC is wrong | `install.gpt.copiesDiffer` |
| `sgdisk -v` reports anything but the notes above | `install.gpt.toolProblem` |
| `sgdisk -p` can't be read, or doesn't match the bytes | `install.gpt.unclear` |
| Partitions overlap or leave the usable area | `install.gpt.overlap` |

When the disk has no room. The installer doesn't shrink partitions. It says why the choice isn't
available; make room with the other system's own disk tool, by shrinking or deleting a partition, keep
a copy of what matters, and search again. Reusing an existing empty partition is not supported either:
delete it, so its space counts as unpartitioned.

What it does, in `server/src/install/freepart.c`; the decisions are in `freespace.c`, tested by
`tests/freespace_test.c` in `make test`:

1. Reads everything again and requires the region to be the same one `install-disks` reported
   (`freeStart`, `freeEnd`): a disk that changed behind the wizard gives `install.free.diskChanged`.
2. Saves the table with `sgdisk --backup` to `/run/lordos-install` and takes a byte copy of the
   first sector, both headers and both entry arrays. Compares them again right before writing.
3. `sgdisk -n N:start:end -t N:8304 -c N:LordOS` (8305 on arm64), in the largest free region, aligned
   to 1 MiB, by explicit sectors. N is the lowest free number: existing partitions are not renumbered.
4. Proves the result on the raw disk: the first sector's boot code, each existing entry byte for byte,
   and exactly one new entry with those sectors and that type. Then that the kernel sees it there.
5. `mkfs.ext4` on the new partition, and nothing else is ever formatted.

No existing partition is deleted, moved, resized or formatted, the EFI one included. The system is
then copied and configured as in an erase install, except:

- grub goes in `EFI/LordOS` on the existing EFI partition (`--bootloader-id=LordOS`, no `--removable`),
  and nothing is written to the disk's first sectors: no BIOS grub in this mode.
- The removable path (since 0.8.10.3; decided 2026-12-21): **only when `EFI/BOOT` doesn't
  exist** on that EFI partition (in any case; an empty folder or a file of that name counts as existing),
  a copy of `EFI/LordOS/grubx64.efi` goes to `EFI/BOOT/BOOTX64.EFI` (`BOOTAA64.EFI` on arm64) with the
  marker `EFI/BOOT/LORDOS.TXT`, which records the copy's SHA-256 (`server/src/pkg/efifallback.c`). So the
  disk still boots on firmware that forgets its entries, or after the `LordOS` entry is deleted (QA
  2026-12-20: without it the machine said "No bootable option or device was found"). An existing
  `EFI/BOOT` (Windows' or another system's fallback loader) is never written to, renamed or removed. The
  dry run lists the copy only when `EFI/BOOT` is absent (read-only probe mount). A copy that fails is
  logged and removed; the install goes on, since the firmware entry boots. Debian's
  `grub2/force_efi_extra_removable` stays false here: after each package run, LordOS's package engine
  refreshes the copy from `EFI/LordOS` only while it is ours (the marker is there and the loader's
  SHA-256 is one it records); a loader another system put there, even beside our marker, is never
  touched again. A failed install removes the copy (only when ours and alone in the folder).
- `efibootmgr -c` adds a `LordOS` entry, as the last step of all. The other entries stay; LordOS goes
  first in the boot order.
- `GRUB_DISABLE_OS_PROBER=false` and a 5 second menu; when `os-prober` is in the image, grub lists the
  other system. **The ISO ships `os-prober` from this version on. In an image without it, the other
  system is not in the LordOS menu**, and is reached from the firmware's boot menu.
- `/etc/fstab` mounts the EFI partition with `nofail` and pass 0: a shared partition is not checked or
  repaired at every boot.

If a step fails after the write (partitioning, formatting, copying, configuring, grub or the boot
entry), the installer deletes `EFI/LordOS`, which it knows is its own, restores the table with `sgdisk
--load-backup` and compares it with the byte copy. If that comparison fails it says so, with the path of
the backup: don't restart before saving it. A power cut in the middle can't be rolled back: the
new partition stays in the table, unfinished, with the others untouched.

To keep in mind: another system that is hibernated or was closed with a fast startup may have the
EFI partition cached, so shut it down fully first. Secure Boot has to be off, as for any LordOS install.

`build/freepart-cli` (`make -C server build/freepart-cli`, root, loop devices only, never installed) and
`server/tests/freepart_loop.sh` run the real partitioning step on an image, with failures injected.

#### Beside Windows (0.8.10, rc1 dual-boot test on PROXMOX2 VM 135)

Windows 11 on UEFI with Secure Boot and a TPM, C: shrunk from Windows, LordOS installed in the free space
(`lord-autoinstall`, `mode = free`, `accept_warnings = W2`):

- **The video mode GRUB hands to Windows.** On UEFI beside another system, `/etc/default/grub` has
  `GRUB_VIDEO_BACKEND=efi_gop`: GRUB draws only through the firmware's GOP and keeps the mode the firmware set.
  Before, `all_video` also loaded GRUB's own `bochs` and `cirrus` drivers; on QEMU's standard display (Proxmox,
  Machines) the bochs one won (`videoinfo`: "EFI GOP driver: a video driver is active") and set 800x600 behind the
  firmware's back, so Windows Boot Manager, chainloaded from the menu, drew for the firmware's 1280x800 into an
  800x600 screen: green stripes, then grey noise. With the line, the menu is at the firmware's 1280x800, Windows
  starts to its lock screen, and LordOS's splash goes straight to 1280x800 (before, it switched from 800x600). The
  initrd takes as long to load either way (about 22–24 s for its 133 MB on that VM's SATA disk). Real hardware never
  matches the bochs or cirrus driver, so nothing else changes there. Legacy BIOS isn't affected (each system sets its
  own mode; `efi_gop` doesn't exist there). Systems installed before get the line from migration 015 (only an
  installer-written `/etc/default/grub` with os-prober on, UEFI, `efi_gop.mod` in `/boot/grub`; `update-grub`, and
  the file put back if that fails).
- **The boot order.** The installer puts its `LordOS` entry first. The first time Windows starts afterwards, Windows
  Boot Manager puts itself first again (`bcdedit /enum {fwbootmgr}`), so the computer goes straight to Windows.
  LordOS never rewrites the firmware's boot order by itself. To start LordOS first again: choose LordOS in the
  computer's boot menu (the key the firmware shows at power-on, often F12, F11, F8 or Esc), or from Windows, in an
  administrator terminal: `bcdedit /enum firmware` (the entry whose path is `\EFI\LordOS\grubx64.efi`), then
  `bcdedit /set {fwbootmgr} displayorder {<that identifier>} /addfirst`. On VM 135, after that, a second Windows start
  from LordOS's menu left LordOS first. A "Start LordOS first" button in Settings would need a new root action that
  writes `BootOrder`; it is proposed, not built.
- **The clock.** Windows keeps the hardware clock in local time; LordOS, like every Linux, keeps it in UTC and never
  changes that by itself. Until the network time arrives, LordOS's clock is off by the time zone (the login screen was
  3 h off on a computer in UTC−3), and after LordOS sets it, Windows is off by the same amount until it syncs. The fix
  is on the Windows side, once, in an administrator terminal:
  `reg add HKLM\SYSTEM\CurrentControlSet\Control\TimeZoneInformation /v RealTimeIsUniversal /t REG_QWORD /d 1 /f`,
  then restart Windows. (The other way, `timedatectl set-local-rtc 1` on LordOS, works too but isn't recommended:
  daylight saving changes and file system checks then depend on which system started last.)
- **Windows' hibernation.** VM 135's snapshot `win-hibernated2` is a real `shutdown /h` (its `hiberfil.sys` starts
  with `HIBR`), for the installer's W3 refusal test; the earlier `win-hibernated` (a hybrid shutdown whose
  `hiberfil.sys` header was zeros) was replaced.

### Manual partitioning

The third mode (`"mode": "manual"` in `install-run`, **Choose partitions** in the wizard, 0.8.8.4,
[#31](https://github.com/lordbasex/LordOS/issues/31)) lets the person decide where LordOS goes on a
disk: which partition is `/`, an optional separate `/home` (keeping its files or formatted), the EFI
partition to boot from (kept, or formatted only when asked) and an optional swap partition. Partitions
can be deleted, and new ones created in free space, with a size. Nothing is written until **Install**.

| Disk step | ![list](installer-manual-list.png) |
|---|---|
| A partition's menu | ![menu](installer-manual-menu.png) |
| A new partition in free space | ![add](installer-manual-add.png) |
| Every change, confirmed before going on | ![changes](installer-manual-changes.png) |
| The summary | ![summary](installer-manual-summary.png) |

What the disk needs (the root side checks each, `mp_disk_why` in `server/src/install/manual.c`):

| Needs | Refused with |
|---|---|
| The live system booted through UEFI, and `efibootmgr` is in the image | `install.manual.needUefi`, `install.manual.noBootTool` |
| A GPT with a plain protective MBR, or a blank disk (below); not MBR, not a hybrid MBR (use **Erase the disk** for those) | `install.manual.mbr`, `hybridMbr` |
| A disk without a table must be really blank: no file system, encryption or anything else blkid finds on the whole disk | `install.manual.notBlank` |
| A sound table, read exactly as in "Installing in free space" | `install.gpt.*` (the same reasons), `install.manual.tableDamaged` only when none applies |
| Nothing mounted, swapped or held on the disk | `install.manual.busy` |

**A blank disk** (0.8.10.1: a new disk, or a new virtual machine's; the Disk step shows "empty (no partitions)").
Advanced and its templates are offered there too: the editor starts from a new, empty GPT with the whole disk as free
space, on UEFI and on Legacy BIOS alike (a GPT in both cases, as **Erase the disk** makes: on BIOS the template adds
the 1 MiB BIOS boot partition, on UEFI a 512 MiB EFI partition). **Install in free space** is not offered on a blank
disk: it means beside another system, and there the whole disk is free, which is what **Erase the disk** or Advanced
already do. What the root side requires before it believes a disk is blank (`fp_blank` in
`server/src/install/freepart.c`), each read again by `install-run`:

- the first sector has no partition table, and neither LBA 1 nor the last sector holds a GPT header (`EFI PART`): a
  GPT whose first sector was wiped is not blank;
- the kernel shows no partition of it, and nothing on it is mounted, swapped or held;
- `blkid -p` finds nothing on the whole disk (no file system, LUKS, LVM, RAID or other partition table).

`install-disks` then reports `ptable: "none"`, `manualOk: true`, the new table's usable area (`lsec`, `first` =
2 + 16 KiB of entries, 34 on 512-byte sectors and 6 on 4096; `last` = the disk's last sector minus as much) and a
`tableTag` of its own: `blank-<lsec>-<sectors>-<CRC-32 of every byte the new table will write>` (the first 34 and the
last 33 sectors on 512-byte sectors). A plan for it holds only new partitions (`delete` and `<role>Part` are refused:
there is nothing to delete or reuse). `install-run` checks the tag again in its dry run and once more right before the
write, then writes the table and the partitions in the same single sgdisk call, with `-o` (a new GPT) first; the dry
run lists that call. Afterwards it proves a sound GPT with a protective first sector, exactly the predicted usable area
and 128 entries, and every entry empty but the planned ones. If a step fails before the install is done, the table
goes again with `sgdisk --zap-all` (the same call an erase install starts with) and the disk must be blank again; its
first and last sectors are then zero rather than what they held before, which on a blank disk was no data. The rest is
an Advanced install as below (grub in `EFI/LordOS` plus the removable path on the new EFI partition, or GRUB i386-pc
on BIOS, exception E1).

What each partition can become (the menu on each row):

| Choice | What happens to it |
|---|---|
| Leave as it is | nothing: byte for byte as it was |
| / (system): format (ext4) | formatted; at least 8 GB |
| /home: keep its files | mounted as `/home`, nothing formatted; only ext4, ext3, ext2, XFS or Btrfs |
| /home: format (ext4) | formatted |
| Swap: format | `mkswap`; 256 MB to 64 GB |
| EFI partition: keep it, add LordOS | grub goes in `EFI/LordOS`; the other folders stay. FAT, readable, 32 MB free. Only for a partition of the EFI type |
| EFI partition: format it | FAT32, every boot loader on it is erased; only when chosen. At least 64 MB |
| Delete | its table entry is removed |

A new partition goes at the start of a free region (counting the space of partitions marked for
deletion), aligned to 1 MiB, with a role: `/` (8 GB at least), `/home` (1 GB), swap or an EFI
partition (100 MB). One partition per role, and one role per partition; `/` and an EFI partition are
required. A swap partition replaces the swap file.

The plan the wizard sends: `tableTag` (the disk's GUID and its entries' CRC from `install-disks`),
`delete` (`"3,5"`), `create` (`"root:S:E,swap:S:E"`, sectors), `rootPart`, `homePart`, `swapPart`,
`espPart` (existing partition numbers) and `homeFormat`, `espFormat`. The root side reads the disk
again and refuses a plan that doesn't fit it, before anything is written: the table changed since it
was listed (`install.manual.diskChanged`), a partition that isn't there or is also deleted, a role
twice, a non-EFI partition as the EFI one or the EFI one as anything else, a new partition off the
1 MiB alignment, outside the usable area or over a partition that stays, sizes, a full table, a kept
`/home` with another file system, a kept EFI partition that isn't FAT or has no room, and a swap
partition together with a swap file. `tests/manual_test.c` (in `make test`) feeds these rules hostile
plans; `tests/installer_manual_test.mjs` checks the wizard's model.

What it does, in `server/src/install/manualpart.c`:

1. Reads everything again and checks the plan against the disk as it is now.
2. When the table changes: `sgdisk --backup` to `/run/lordos-install`, a byte copy of the first
   sector, both headers and both entry arrays, compared again right before writing; then **one**
   `sgdisk -d N … -n N:start:end -t N:code -c N:name …` call. New partitions take the lowest numbers
   the table doesn't use; a deleted number stays empty, existing partitions are not renumbered. Types:
   8304 (8305 on arm64) for `/`, 8302 for `/home`, 8200 for swap, EF00 for an EFI partition.
3. Proves the result on the raw disk: the first sector's boot code, the headers, every entry that
   stays byte for byte, every deleted entry empty, every new entry with its sectors and type. Then
   that the kernel dropped the deleted partitions and sees every partition the plan uses where the
   table says. If not, the table is put back from the backup and compared again.
4. `wipefs` and the file system on each partition that gets one, and nothing else.

Then the system is copied and configured as in "Installing in free space" (grub in `EFI/LordOS`, its own
firmware entry first in the boot order, a 5 second menu, `os-prober`, nothing written to the disk's
first sectors), plus:

- `/etc/fstab` gets `/home` (`UUID=… /home <type> defaults 0 2`, pass 0 for XFS and Btrfs) and the swap
  partition (`UUID=… none swap sw 0 0`). An EFI partition LordOS formatted is its own, as in an erase
  install (`0 1`, and grub also at the removable path `EFI/BOOT`); one it kept is shared (`nofail`, `0 0`),
  and gets LordOS's marked copy at `EFI/BOOT` only when that folder doesn't exist (as in free space).
- `/home` is mounted only after the live user's folder was removed, so that removal can never reach
  a kept `/home`.
- A kept `/home` that already has a folder with the new user's name keeps it and its files. If its
  files belonged to another user id (an earlier system), `chown -R -h --from=<old uid>` gives that
  owner's files to the new user and nothing else, never following a link. The user's
  `~/.config/lordos/settings.json` and `~/.config/locale.conf` are written only when missing, and
  nothing is written through a link in that folder.
- A kept EFI partition that already has `EFI/LordOS` (an earlier LordOS) is reused; that folder is
  then not removed if the install fails.

If a step fails: a plan that deletes nothing puts the table back as in "Installing in free space". A
plan that deletes a partition keeps the new table once the first partition is formatted, because the
deleted space may already be written and the old entries would point at data that is gone; the
installer says so (`install.manual.tableKept`). The other partitions are untouched either way.

Not done yet (0.8.8.4): resizing a partition, choosing partitions on more than one disk, BIOS (non-UEFI)
boot and MBR disks in this mode, encryption (LUKS) and LVM, and file systems other than ext4 for new
partitions.

`build/manualpart-cli` (`make -C server build/manualpart-cli`, root, loop devices only, never installed)
and `server/tests/manualpart_loop.sh` run the real steps on a sparse image: 54 checks, including
refusals that must not write, failures that put the table back byte for byte, a plan that deletes,
creates, keeps `/home` and the EFI partition (their bytes unchanged by checksum), a reinstall over an
old system without touching the table, and 4 KiB sectors. `build/install-run-cli` runs the whole
`install-run` as a command on a throwaway machine booted from the ISO.

Tested on 2026-11-05 in a throwaway UEFI virtual machine (Proxmox, OVMF) booted from the 0.8.8 ISO with
this branch's `lord-server` and wizard copied over the live system: a 24 GB disk with an EFI partition
holding another system's loader, an old `/home` with files of another user id, a partition to delete and
another system's partition. Through the wizard: delete it, a 1 GB swap partition in its place, `/` in
the free space, keep `/home` and the EFI partition. The install finished in about a minute and a half. Afterwards: the
table had exactly the planned entries (5 swap, 6 `/` of type 8304, 3 gone, 1, 2 and 4 as they were,
`sgdisk -v` clean); the other system's partition was byte-identical by checksum and every file on the EFI
partition outside `EFI/LordOS` unchanged; the firmware had a `LordOS` entry first in the boot order;
`fstab` had `/`, the EFI partition (`nofail`), `/home` and the swap partition by UUID; the installed
system booted to its login screen, `/home` was the old partition with `keep.txt` and the other files
intact, the user's old folder now owned by the new user, another user's folder left as it was, and the
swap partition active.

![installed](installer-manual-installed.png)

### MacBook Pros with a T1 chip

In development, not in a release yet. **Not tested on a real one of these computers.**

On MacBookPro13,2, 13,3, 14,2 and 14,3 (2016 and 2017, with a Touch Bar) the Touch Bar, with Escape and F1–F12 on it, the camera,
the light sensor and Touch ID hang from Apple's T1 chip. The chip starts from files on the disk's EFI partition, in
`EFI/APPLE/EMBEDDEDOS` (`combined.memboot`, `version.plist`, `FDRData`). Without them it stays in recovery mode and all of those stop,
until macOS is installed again **and started once**, which can erase LordOS. Copying the files from another Mac doesn't work.

| | On those four models | On any other computer |
|---|---|---|
| **Erase the disk** | the root side refuses (`install.appleEfiNotAcknowledged`) unless the plan has `"eraseAppleEfi": true` | as always; a plan with `"eraseAppleEfi": true` is refused (`install.badPlan`) |
| **Choose partitions** | the same, only when the plan deletes or formats a partition of type EFI | as always |
| **Beside what is there** | nothing is asked: it formats and deletes nothing | as always |
| `install-disks` | each disk has `"appleEfi": true` | no such field |

- **In the wizard**, those choices show a warning: what stops, how to get it back, and how to avoid it: a button to **Beside what is there**
  when the disk has room for it, and otherwise how to make room first. When its own system is what fills the disk, one text above the choices
  says that only that system can shrink its partition, with both numbers: at least 8 GB, better about 20 GB. Next stays off until its own tick is on, apart from "I understand the
  whole disk will be erased". The tick belongs to that disk, its table and that choice: changing any of them asks again. The Summary repeats
  the warning. As with the Windows warnings, Hands and Alma can't press the tick.
- **In an unattended install** the key is `erase_apple_efi = yes` ([UNATTENDED.md](UNATTENDED.md)).
- **How the model is known:** `/sys/class/dmi/id/sys_vendor` is `Apple Inc.` and `product_name` is exactly one of the four
  (`server/src/install/t1mac.c`). A computer that doesn't say so installs as always.
- **It asks whichever disk is chosen**, but only says that the choice erases those files when the disk may hold them. On a USB disk, or one whose
  table was read and has no EFI partition (nor a FAT partition that could be it with another type), it says that they are on the computer's own
  disk and that this one isn't expected to hold them. When that can't be told, it is the first text. The wizard (`warningsmodel.js`
  `efiElsewhere`) and the unattended install (`autoinstall.c` `t1_stop`) decide it alike.
- **The check is in `validate`** (`apple_efi_check`, `install.c`), which the dry run, the real run and the unattended install all go through
  before the first write.
- The **Disks** app of the live system can delete that partition too, and doesn't warn about this.

Sources, read on 2026-12-28 (Apple documents none of this):
[what macOS keeps in EMBEDDEDOS and repairs at start](https://onemoreadmin.wordpress.com/2016/11/27/the-untouchables-apples-new-os-activation-for-touch-bar-macbook-pros/),
[Linux on the 2016 MacBook Pro](https://github.com/Dunedan/mbp-2016-linux),
[its driver notes](https://gist.github.com/roadrunner2/1289542a748d9a104e7baec6a92f9cd7) and
[t1bridge](https://github.com/standardagents/t1bridge) (the four models, and that macOS has to finish its first start).

Tests: `build/install-plan-test` (whole plans through `validate`, and `install-disks`, on made-up computers) and `build/autoinstall-test`, `tests/installer_warnings_test.mjs`, and
`tests/app_scene_headless.sh installer_t1_scene` (the wizard with a made-up disk). By hand, `build/install-run-cli` in a small QEMU machine
that says it is one of these computers (`-smbios "type=1,manufacturer=Apple Inc.,product=MacBookPro14,,3"`) and a disk image: refused with
the disk unchanged, and it goes on to erase with the acknowledgement; as MacBookPro12,1 it goes on without one, and as QEMU itself the dry run
passes as always. That machine had no `mkfs` or system image, so none of those installs ran to its end.

### 64-bit computers with a 32-bit EFI

In development, not in a release yet. **Tested in virtual machines only, not on a real one of these computers.** With more than 2 GB of memory
Debian's kernel stopped there in many starts. LordOS avoids it with a kernel option, `efi=noruntime`, on these computers only (below, "Starts that stop").

**This is not support for 32-bit computers.** LordOS needs a 64-bit processor and has no 32-bit version, and none of its own programs is
32-bit. Some computers have a 64-bit processor whose firmware (EFI) is 32-bit, and that firmware starts only a 32-bit loader. The ISO
also carries that loader, GRUB's from Debian. It starts the same 64-bit kernel and the same 64-bit system as on any other computer.

| Computer | Year |
|---|---|
| iMac5,1, iMac5,2, iMac6,1 | 2006 |
| MacBook2,1 | 2006–2007 |
| MacBookPro2,1, MacBookPro2,2 | 2006 |
| MacPro1,1, MacPro2,1 | 2006, 2007 |
| Macmini2,1 | 2007 |
| MacBookAir1,1 | 2008 |
| Xserve1,1 | 2006 |
| Some PCs and tablets with the same mix (many with an Atom "Bay Trail") | 2013–2015 |

The Macs with a Core Duo or a Core Solo (MacBook1,1, MacBookPro1,1 and 1,2, iMac4,1 and 4,2, Macmini1,1) have a 32-bit **processor**: LordOS
doesn't start on them and won't.

**What differs**

| | 32-bit EFI | Any other computer |
|---|---|---|
| The ISO | `EFI/BOOT/BOOTIA32.EFI` starts | `EFI/BOOT/BOOTX64.EFI` or the BIOS code starts, as always |
| How the root side knows | `/sys/firmware/efi/fw_platform_size` is exactly `32`. The installer's root side reads it itself; the wizard has no such field | anything else, or no file |
| `grub-install` | `--target=i386-efi` | `--target=x86_64-efi` and `i386-pc`, as always |
| On the EFI partition | `EFI/BOOT/BOOTIA32.EFI`, and `EFI/LordOS/grubia32.efi` when installing beside another system | `BOOTX64.EFI`, `grubx64.efi` |
| GRUB's package | `grub-efi-ia32`, with `grub-efi-ia32-bin` and `grub-efi-ia32-unsigned`, installed with `dpkg` from the ISO's folder `/usr/lib/lordos/installer/grub` | `grub-pc` or `grub-efi-amd64`, as always; the three files stay on the ISO and aren't installed |
| GRUB's picture, beside another system | GRUB's own choice of driver: the EFI of these Macs has UGA, and GOP alone would leave no picture | only the firmware's GOP (`GRUB_VIDEO_BACKEND=efi_gop`), as always |
| Linux's options | `efi=noruntime`, on every entry of the ISO's menu and in the installed system's `/etc/default/grub` | none more, as always |
| The firmware's boot entry | never added, and the installer doesn't promise it: LordOS starts from `EFI/BOOT` | added beside another system; if it can't be, the install stops, as always |
| `EFI/BOOT` already there, beside another system | an earlier LordOS's marked copy is brought up to date; with another system's, the install is refused before anything is written (below) | not touched, as always |
| The three packages missing from the ISO | the install is refused before anything is written, and says so | not looked for |

- **The kernel:** `CONFIG_EFI_MIXED=y` in Debian's 6.12 and in the backports kernel, so the 64-bit kernel can start from a 32-bit EFI. The menu is the same.
- **What is on the ISO:** besides `EFI/BOOT/BOOTX64.EFI`, as always, `grub-mkrescue` writes `EFI/BOOT/BOOTIA32.EFI` and a second copy of it,
  `EFI/BOOT/boot.efi`, both in the ISO and on its EFI partition, and GRUB's 32-bit modules in `/boot/grub/i386-efi`. The three packages below
  are inside the system's image. Read in the finished test ISO.
- **`EFI/BOOT` beside another system:** LordOS can't add an entry to this firmware (below), so `EFI/BOOT` is the only place it starts from. When the
  EFI partition you keep already has another system's files there, LordOS doesn't touch them, as everywhere, and so it can't be installed beside
  that system: the summary says so and nothing is written. The same when that partition can't be read. Installing on the whole disk works, and so
  does formatting that partition in Advanced; both erase what the other system starts from. If the copy fails during the install, the install fails and is undone.
- **Updates:** GRUB's package is an ordinary one, so its updates run `grub-install` for the right target, and a new kernel only runs
  `update-grub`. While the firmware is a 32-bit EFI, LordOS's package engine doesn't take `grub-efi-ia32` out for another package: not for one that
  conflicts with it, such as `grub-efi-amd64`, not for a `.deb` file you open, and not as an unused dependency. The loader on the disk would
  stay, but it would get no more updates. An update that can't go in beside it waits, and the others go in. Removing it by its own name still
  works; removing what it depends on is refused. `apt` and `dpkg` in a terminal follow Debian's rules, not these. On a computer with any other
  firmware it is a package like the rest.
- **Secure Boot** is off, as for all of LordOS. Debian signs no 32-bit loader for this architecture.
- **The ISO grows** by about 4.8 MB (0.3 %): 2.7 MB of loader and modules, and 2.1 MB for the three packages.
- **Code:** `server/src/pkg/efi32.h` (the one place that reads the firmware's size), `grub_efi`, `efi_boot`, `efi32_boot_check` and `grub_defaults`
  (`server/src/install/install.c`), `server/src/pkg/efifallback.c`, `keeps_ia32_boot`, `ia32_boot_holds` and `plan_file_hits_ia32_boot`
  (`server/src/pkg/resolve.c`), `tools/iso/build.sh`, `mkrescue-xorriso.sh` and `check-loaders.sh`.

**64-bit Macs start the same file as before.** With both loaders, `grub-mkrescue` would replace the ISO's `System/Library/CoreServices/boot.efi`
by a file that holds both. `tools/iso/mkrescue-xorriso.sh` puts the plain 64-bit loader back there, as in every earlier ISO, and
`tools/iso/check-loaders.sh` compares the two in the finished ISO, or the build stops. The 32-bit Macs use the EFI partition, which 64-bit Macs
also see, now with two more files in `EFI/BOOT` beside `BOOTX64.EFI`. We haven't tried this ISO on a real Mac, of either kind.

#### What these computers need

Measured in QEMU with 2 CPUs, a 32-bit UEFI and no graphics acceleration, so with the CPU doing all the drawing, as "safe mode: no GPU" does:

| Memory | What happened |
|---|---|
| 1 GB | the live system reached its desktop with the installer open: 378 MB in use, 582 MB available, no swap used |
| 2 GB | the live system: 436 MB in use. Installed: 362 to 383 MB |

- **Memory:** 2 GB for the desktop, its own apps and little else. A browser is what fills it: 4 GB is LordOS's stated minimum, and most of these
  models take 2 to 4 GB at most (the Mac Pro and the Xserve, 32). Installing with 1 GB wasn't tried. The live system reads from the stick and doesn't have to fit in memory; the
  "copy to RAM" entry does need it to, so don't use it with less than 4 GB.
- **Processor:** a Core 2 or a Xeon of those years is enough to start everything that was tried. None of LordOS's programs needs anything newer than plain
  x86-64: SSE4, POPCNT and AVX are only in code that checks the processor first (the table below). They have 2 cores and LordOS recommends 4, so it will be slow.
- **Graphics: this is what isn't known.** GMA 950, GMA X3100, Radeon X1300 and X1600, and GeForce 7300 have a driver in Debian's kernel (`i915`,
  `radeon`, `nouveau`), and LordOS needs one to show anything: the kernel has no generic driver to fall back to. Started through EFI, some
  Radeon X1600 don't give their driver the video BIOS it wants, and then there is no desktop. If the card's OpenGL isn't enough, lord-server
  draws with the CPU by itself; "safe mode: no GPU" in the menu forces that.
- **Wi-Fi:** several have a Broadcom card whose firmware Debian can't include. Have a network cable at hand.

| Program | Newer instructions in it | On a Core 2 |
|---|---|---|
| LordOS's own programs, the desktop included | none | works |
| `lord-studio`, `lord-vault` | AVX2; AES | chosen when it starts (`target_clones`, `__builtin_cpu_supports`); plain code otherwise |
| `lord-upscale` (ncnn) | AVX, AVX2, AVX-512 | only in ncnn's per-processor files, chosen when it runs |
| Speech and the local assistant (ggml, llama.cpp) | AVX and later | the plain `libggml-cpu-x64.so` is the one loaded, checked; speech or a model's answer weren't tried, and would be very slow |
| Web apps (WPE WebKit) | SSE4.1, POPCNT, AVX | JavaScript, regular expressions and WebAssembly checked; WebAssembly SIMD turns itself off; drawing whole pages wasn't tried |
| `rclone` (Cloud), `lordos-guest` | AVX2 and others | Go checks the processor; both start |
| Chromium, Firefox ESR | not looked at | both drew a page |

How it was checked: `objdump` over every program of LordOS's packages, and then runs with QEMU's `core2duo` processor **emulated** (`-accel tcg`, `qemu-x86_64 -cpu core2duo`),
where a missing instruction really fails. With KVM it wouldn't: the real processor would run it. The desktop and both browsers ran that way, and the kernel logged no
invalid instruction; so did the start of 31 of LordOS's programs, WebKit's JavaScript engine and ggml's choice of library. For `lord-studio` and `lord-upscale` the proof
is their code: their own tests were too slow to finish under emulation.

#### Starts that stop

**What happened.** In the virtual machine with a 32-bit UEFI and more than 2 GB, Debian's kernel often stopped within its first second, with a black
screen. It died in its first call to the firmware (`SetVirtualAddressMap`), in some starts and not in others. Found on 29 December 2026 by counting starts.

**Why: two faults in Linux, and the place it draws.** The kernel puts itself at a random place in memory at each start (KASLR). In all the starts whose
place we read, that place decided whether it lived:

1. **Above 4 GB it dies.** To call a 32-bit firmware, `__efi64_thunk` gives it a 32-bit address to come back to. From a kernel above 4 GB that
   address loses its upper half, and the processor lands in ordinary memory. Linux's EFI stub never places a kernel there with a 32-bit firmware,
   but GRUB's 32-bit loader can't start a 64-bit kernel through the stub ("non-native image not supported" in its `loader/efi/linux.c`) and uses the older way, whose
   `arch/x86/boot/compressed/kaslr.c` has no such limit.
2. **On a processor without 1 GB pages** (`pdpe1gb`; no Core 2 has it), **memory above 2 GB is mapped wrongly for the firmware**, when one stretch of free memory
   runs from below 1 GB to above 2 GB. `populate_pud()` in `arch/x86/mm/pat/set_memory.c` leaves out what the stretch has above 2 GB, and writes it over the map
   of the same place 1 GB lower. A kernel above 2 GB has no stack during the call, and one in the overwritten part runs other bytes than its own. Both die.

| Memory, processor | Kernel below 1 GB | In the overwritten part | From there to 2 GB | 2 to 4 GB | Above 4 GB |
|---|---|---|---|---|---|
| 2.5 GB, Core 2 Duo | 12 lived | **6 of 6 died** | 11 lived | **7 of 7 died** | |
| 3 GB, all below 4 GB, Core 2 Duo | 11 lived | **10 of 10 died** | 1 lived | **9 of 9 died** | |
| the same two, `pdpe1gb` added | all lived | all lived | all lived | all lived | |
| 3 GB, 1 of them above 4 GB, Core 2 Duo | 32 lived, anywhere below 2 GB | | | | **23 of 23 died** |

The overwritten part goes from 1 GB to 1 GB below the stretch's end: to 1.41 GB in the first row, to 1.91 GB in the second. No start went against this.
The row with `pdpe1gb` tests the explanation: only that changed, and 0 of 37 died instead of 32 of 67.

**Known upstream.** The second fault was described with a patch in March 2020
([Arvind Sankar, "x86/mm/pat: Handle no-GBPAGES case correctly in populate_pud"](https://lkml.iu.edu/2003.0/03483.html)); the EFI maintainer
[couldn't reproduce it](https://lkml.iu.edu/hypermail/linux/kernel/2003.0/04694.html), with a map that had 1 GB pages. That function is the same, byte for byte, in 6.12.122, 7.3.8
and 7.4-rc7. The first fault is in the three too: none of their `kaslr.c` has a limit for a 32-bit firmware. Debian's patches to 6.12.122 and 7.3.8 touch neither file. We found no fix in Linux, and no report to Debian.

**Is it only the virtual machine?** Nothing in either fault is about the firmware's own code. Debian's 32-bit UEFI of 2020 and of 2022 stop too (5 of 16 and 7 of 19), but
they are older versions of the same firmware. A [published memory map](https://lkml.iu.edu/hypermail/linux/kernel/0906.1/01926.html) of a MacBook with a Core 2 T7400 and 4 GB has the shape the second fault needs: one stretch from 1 MB to 3.04 GB, and
nothing above 4 GB. That map is the BIOS one, not the EFI's own list, so it shows that the fault is likely there, not that it happens. **We haven't seen a real Mac stop this way.** But owners of a Mac Pro
1,1 or 2,1, whose EFI is 32-bit, start Linux with `noefi`, which is the same switch as `efi=noruntime` in Linux's code (`disable_runtime` in `drivers/firmware/efi/efi.c`): one
[wrote in 2019](https://blog.sergem.net/boot-ubuntu-18-04-1-live-usb-on-macpro-11/) that without it the screen stays black, while that page's author no longer needed it, and a
[guide](https://wiki.ponovo.rs/wiki/Linux_on_Mac_Pro_1.1/2.1) says that without it the installer doesn't start. None of them says why, so it isn't proof of these two faults. The first fault needs
memory above 4 GB, which among these Macs, as far as we know, only the Mac Pro and the Xserve can have.

**What LordOS does: `efi=noruntime`, on a 32-bit EFI only.** Linux then never calls the firmware once it runs, so neither fault can act.

- **On the ISO,** the menu adds it when GRUB says it is the 32-bit EFI one (`$grub_platform` is `efi` and `$grub_cpu` is `i386`), to every entry. GRUB knows
  it from its own build, so no 64-bit EFI and no BIOS can get it.
- **On the installed system,** the installer's root side writes it in `GRUB_CMDLINE_LINUX` in `/etc/default/grub`, by the same rule as everything else here. That is where
  `update-grub` reads it at each kernel update, for the recovery entries too. It is the person's file: LordOS doesn't write it again, nor put the option back if they take it out.
- **Why not `nokaslr`:** it also avoids the panic, by a fixed place low in memory. But it takes a protection away from the kernel, and the wrong map of the second fault stays, for
  every later call to the firmware. No other option of Linux is narrower: none limits only where the kernel goes, and none fixes the map.

**What it costs,** for whoever uses one of these computers. Once LordOS is running it can't ask the firmware for anything:

| | With the option |
|---|---|
| Starting the installed LordOS, alone on the disk | It starts from `EFI/BOOT`, the place a firmware looks when it has no entry. Resetting the firmware (PRAM) doesn't break that. Tried in QEMU with empty firmware variables. On a real Mac: not tried |
| Starting it beside macOS | Hold **Option** at power-on and choose the disk called "EFI Boot" (owners of other Linux systems describe it that way). Without the key, expect macOS to start. LordOS can't make itself the default, and doesn't say it does. Not tried on a Mac |
| LordOS's name in the firmware's list | None. `efibootmgr` says "EFI variables are not supported on this system" |
| The clock | As always: Linux reads and sets the computer's own clock chip (`rtc_cmos`), not the firmware's |
| Restarting and turning off | As always, through ACPI. Some tablets of 2013 to 2015 turn off only through the firmware (`efi_poweroff_required`): there the screen may stay on, and the power button has to be held. Not tried |
| "Restart into the firmware's settings" from the system (`systemctl reboot --firmware-setup`) | Doesn't work. LordOS has no button for it on any computer, and a Mac has no such settings. On a PC or a tablet, its own key at power-on still opens them, and so does "UEFI Firmware Settings" in the boot menu when the firmware offers it: GRUB asks before Linux starts |
| Firmware updates through `fwupd`'s UEFI way | Not possible. LordOS doesn't include `fwupd` |

An owner of a MacBook2,1 [reports](https://gist.github.com/schmonz/b1c7fe7c8f784f07de117a08412e3268) that Ubuntu starts by itself there after marking its loader for Apple's firmware with `hfs-bless`. LordOS doesn't do that.

**Other systems' entries:** another Linux that LordOS's boot menu offers starts with its own options, so it can stop as described here.

**When it can go:** when both `populate_pud()` and `kaslr.c` are fixed in the kernel Debian ships, and the counts below say so without the option. A system installed with it keeps it until someone takes it
out of `/etc/default/grub`, so removing it will need a migration.

**Counted.** The live system from the ISO's first entry, and the installed one, started again and again with no key pressed. A start counts only when the picture on the
screen is the desktop. QEMU with KVM, 2 CPUs, a Core 2 Duo without 1 GB pages:

| 32-bit UEFI, `efi=noruntime` | Live | Installed |
|---|---|---|
| 2 GB | 79 of 80 | 40 of 40 |
| 3 GB, all below 4 GB | 40 of 40 | 40 of 40 |
| 3 GB, 1 of them above 4 GB | 20 of 20 | |
| 4 GB, 1 of them above 4 GB | 40 of 40 | 40 of 40 |
| 4 GB, 2 of them above 4 GB | 20 of 20 | |

No start stopped with a panic. **The one that isn't counted was cut by the test** after 150 seconds, on LordOS's splash screen, with this computer very busy (the next start took 59
seconds instead of 17). Everything points to slow, not stuck, though that very start can't be asked any more. The same case was then repeated, live with 2 GB, with a limit of 20 minutes and
a shell on the serial port:

| Live, 2 GB, 32-bit UEFI | To the desktop | Time |
|---|---|---|
| as before, limit of 450 seconds | 40 of 40 | 16 to 34 s |
| as it is | 60 of 60 | 15 to 84 s |
| the disk held at 0.3 MB/s for 30 to 90 seconds, at a random moment | 40 of 40 | 15 to 126 s |
| both processors at 22 % of one core, the disk at 2.5 MB/s | 12 of 12 | 156 to 183 s |

In the last row, every start that wasn't there after 150 seconds showed the same picture as that one: the bar near its end and the clock in the corner stopped. That clock stops when LordOS
takes the screen over; the serial log says that the desktop was still being read from the disk, and it came.

The installed system's desktop had its first-start assistant open. In the same way, without the option (live, 3 GB): 8 of 12 stopped with the panic, 2 reached the desktop and 2 were cut after 75 seconds. With a 64-bit UEFI, where the menu doesn't add it (live, 2 GB): 40 of 40 to the desktop.
Before the option, with a small disc that has only GRUB and the kernel (stopped, of the starts counted): 0 of 40 with 2 GB, 13 of 36 with 2.5 GB, 31 of 77 with 3 GB, 17 of 39 with 4 GB, 10 of 17 with
8 GB; 6 of 9 with kernel 7.3.8 and 4 GB; 0 of 37 with a 64-bit UEFI and 3 GB.

#### For owners: trying it

Nobody in the project has one of these computers. If you do, this is what helps. **Back up first**; trying the live system writes nothing to your disk.

1. **Write the ISO to a USB stick** of 2 GB or more, as is (see "Writing it to a USB stick"). On a Mac, balenaEtcher or
   `sudo dd if=lordos-live-….iso of=/dev/rdiskN bs=1m`, where `diskutil list` says which `N` is the stick. It erases the whole stick. Don't
   use a tool that copies the files instead of the image.
2. **Start from it.** Turn the Mac on holding **Option (Alt)** and choose the orange disk, "EFI Boot". The menu of LordOS appears.
   If two icons appear for the stick, try both, and tell us which one works: one of them may be the loader for 64-bit Macs.
3. **On the crown, wait.** On a slow computer or stick, the bar and the clock in the corner stop for the last stretch, while the desktop loads: it can look frozen and not be. Give it 5
   minutes before turning it off, and tell us how long it took.
4. **If the screen stays black or freezes** after the menu, start again once or twice and tell us how many times of how many: it shouldn't depend on luck any more ("Starts that
   stop", above). If it goes on, press `e` on the first entry, add `nomodeset` at the end of the line that begins with `linux`, and press F10. LordOS's desktop doesn't start that way, because it needs the graphics driver, but the text it leaves says what failed: photograph it.
5. **Look before installing:** picture, keyboard, trackpad, Wi-Fi, sound. Install only on a disk you can lose, and only when started from the stick.
   **After installing**, if the Mac doesn't start LordOS by itself, hold Option at power-on and choose its disk. Tell us which of the two happened.
6. **Tell us** in an issue ([github.com/lordbasex/LordOS/issues](https://github.com/lordbasex/LordOS/issues)), whether it worked or not:
   - the model, as "iMac5,1" (About This Mac → More Info → Model Identifier), its memory and its graphics card;
   - how far it got: the stick in the Option menu, LordOS's menu, the desktop, the install, the first start from the disk;
   - the file that `lordos-issue` makes in a Terminal, if the desktop starts. It says "firmware: UEFI, 32-bit" on these computers. It leaves out serial numbers,
     Wi-Fi names and addresses; read it before you post it;
   - a photo of the screen where it stopped, if it stopped.

   **Don't send the serial number**: not in the text, nor in a photo of About This Mac or of the label.

#### The DVD of these Macs

**Use a USB stick.** Many of these Macs hang on a DVD that offers both a BIOS and an EFI start, with "Select CD-ROM Boot Type" on the screen and the
keyboard dead. The ISO is one of those, as Debian's own 64-bit image is, and it stays that way: taking either out would stop it on other computers.

For a Mac that can only start from a DVD, a copy of the ISO with one start only (BIOS) avoids the question. It changes 64 bytes: the second entry of the
CD's boot catalog. The ISO itself isn't changed, and the copy is no longer the file whose SHA-256 is published:

```sh
cp lordos-live-….iso old-mac-dvd.iso
lba=$(od -An -tu4 -j $((17 * 2048 + 71)) -N 4 old-mac-dvd.iso | tr -d ' ')
dd if=/dev/zero of=old-mac-dvd.iso bs=1 seek=$((lba * 2048 + 64)) count=64 conv=notrunc
```

Tried in QEMU: the copy has one boot record and starts to the desktop in BIOS mode. **Not tried on a Mac.** The copy is **to try LordOS, not to install it**: a system
started this way runs in BIOS mode, its install would be a BIOS one, and nobody has checked that these Macs start that from a GPT disk. Some old
Radeon cards only give their driver what it needs in that mode.

Sources, read on 2026-12-28 and 2026-12-29:
[Debian: Intel Mac mini](https://wiki.debian.org/MacMiniIntel) (more than one boot record hangs the firmware),
[debian-cd, March 2025](https://lists.debian.org/debian-cd/2025/03/msg00013.html) (blanking the second record),
[FreeBSD bug 215143](https://bugs.freebsd.org/bugzilla/show_bug.cgi?id=215143) (an image with one start works on an old iMac and a MacBookPro2,2),
[FreeBSD bug 291935](https://bugs.freebsd.org/bugzilla/show_bug.cgi?id=291935) (a MacBook2,1 has UGA and no GOP),
[Matt Gadient: DVDs for Macs with a 32-bit EFI](https://mattgadient.com/linux-dvd-images-and-how-to-for-32-bit-efi-macs-late-2006-models/) (the models; USB needs `bootia32.efi`) and
[Debian: MacBook 2,1](https://wiki.debian.org/InstallingDebianOn/Apple/MacBook/2-1).

#### Tests

On 29 December 2026, in QEMU with 2 CPUs, a Core 2 Duo processor model and Debian's `ovmf-ia32`. How many starts reach the desktop is counted above
("Starts that stop"); this table is about what is installed, each case tried once or a few times. The ISO was made from 0.8.10.3-beta's system with
the new installer, menu and loaders in it; the next part has what was repeated with an ISO from a whole `build.sh`.

| | 32-bit UEFI | 64-bit UEFI | BIOS |
|---|---|---|---|
| The released 0.8.10.3 ISO | doesn't start (the firmware's shell) | starts | starts |
| The new ISO as a CD | live desktop | live desktop | live desktop |
| The new ISO as a USB stick | live desktop | starts, and installs | starts, and installs |
| Unattended install, whole disk | `grub-efi-ia32`, `BOOTIA32.EFI` | `grub-efi-amd64`, `BOOTX64.EFI` | `grub-pc` |
| Any 32-bit loader on the disk | yes | none, nor its packages | none, nor its packages |
| `efi=noruntime` in the live system's command line | yes, on every entry of the menu | no | no |
| `efi=noruntime` in the installed `/etc/default/grub` and boot menu | yes, on every entry, the recovery ones too | nowhere | nowhere |
| The command line of the installed system's first start, from its journal | with the option | without it | without it |
| Starts from the disk, with empty firmware variables | yes, to the desktop | yes, to the desktop | yes, to the desktop |
| GRUB's package installed again, after deleting its loaders | writes them back | not repeated | not repeated |
| Kernel 7.3.8 from backports, and a restart | starts with it | not repeated | not repeated |

**Beside another system** (32-bit UEFI, a disk with an EFI partition that has an `EFI/APPLE` folder, a partition of another type and free space; installed
with 3 and with 4 GB, unattended). LordOS went into the free space with the option in its boot menu, `EFI/LordOS/grubia32.efi` and the marked copy
`EFI/BOOT/BOOTIA32.EFI`, and no firmware entry; `EFI/APPLE` stayed the same. An earlier LordOS's marked copy, on a second disk, was brought up to date. Both disks
started to the desktop with empty firmware variables, 4 of 4 times each. The first disks made for this had an EFI partition with a FAT32 the firmware can't read (too few
clusters for its size, our mistake in making them) and stopped in the firmware's shell; the installer's own `mkfs.vfat` gives a valid one at every size it allows.

**Another system's `EFI/BOOT`** (the same kind of disk, with another `BOOTIA32.EFI` there): the dry run and the real install were both refused with the same
sentence, and the whole disk had the same SHA-256 afterwards.

**Updates and the person's own changes** (the whole-disk install, 3 GB). `/etc/default/grub` was edited as a person would (another kernel option added, the menu's wait changed), and
then Debian's packages were installed with `dpkg`: a new kernel (7.3.8, from backports) and GRUB's three (the same version again: Debian had no newer one). LordOS's own update screen wasn't used.

| What was done | `efi=noruntime` in the boot menu | The person's changes |
|---|---|---|
| a new kernel installed | on all 6 entries, the new kernel's and the recovery ones too | on all 6 |
| GRUB's packages installed again | on all 6 | on all 6 |
| the person takes the option out of `/etc/default/grub`; both again | gone, and **nothing puts it back** | on all 6 |
| the person writes it back and runs `update-grub` | on all 6 | on all 6 |

Then it started 5 of 5 times to the desktop, and in one more start the running system said 7.3.8, with both options in its command line. So whoever edits that file should leave `efi=noruntime` in `GRUB_CMDLINE_LINUX` on these computers: without it, starts can stop again. On the two disks
beside another system, configuring both packages again also brought the option back to all 4 entries, wrote GRUB's loaders again and left `EFI/APPLE` as it was.

**Restarting and turning off** from the live system with the option: both work through ACPI in QEMU.

- **Other computers, what was compared:** the boot step's real commands. The installer's lines of before this change and today's ran under the
  same test recorder in 13 cases of a 64-bit EFI and one of BIOS (whole disk, free space, manual keeping and formatting the EFI partition, `EFI/BOOT` there or not, a failing
  `grub-install`, `grub-mkconfig`, copy or `efibootmgr`): the same programs, arguments, answers for GRUB's package, messages and errors. `build/install-plan-test`
  keeps those lists. The other BIOS lines, beside another system, didn't change; that was checked by reading them.
- **What says little:** the summary's list of writes was also the same in 216 cases. That list doesn't show which GRUB is installed, the
  firmware entry's arguments or the packages, so it could hardly have changed.
- **Automatic:** `build/install-plan-test` (the commands on both kinds of EFI, the kernel's option, the refusals), `build/grubmeta-test`,
  `build/efifallback-test`, `build/pkg-test` (the package engine's rules, on both firmwares), `build/autoinstall-test`,
  `server/tests/installer_disk_model_test.mjs`, and `server/tests/pkg_local_ia32_test.sh` (the real action for a `.deb` file, with a pretend `dpkg`). Each new rule was broken on purpose, and a test noticed every time.
- **An ISO from a whole `build.sh`** (29 December 2026, commit 1bd15a985, unsigned and not published; used without changing a byte of it, 2 CPUs and 3 GB):
  - `tools/iso/check-loaders.sh` passes on it.
  - As a USB stick its first menu entry reached the desktop with a 32-bit UEFI, a 64-bit UEFI and BIOS. Its own Terminal showed `efi=noruntime` in `/proc/cmdline` on the first alone.
  - Its unattended entry installed on an empty disk on the three, turned the machine off, and each disk then started alone, with empty firmware variables, to the first-start
    screen. The packages, loaders and options on each disk are the table's.
  - With a 32-bit UEFI, beside another system: installed and started, with `EFI/APPLE` as it was. With another system's `EFI/BOOT`: refused, and the whole disk had the same SHA-256.
  - Counted starts with a 32-bit UEFI, on an overloaded computer: 12 of 12 live reached the desktop (19 to 69 s), and all 12 installed ones started, none with a panic. Of those,
    10 were at the desktop in 150 s, one in 234 s, and one showed the sign-in screen instead of signing in by itself: its session took more than the 20 seconds that
    `lord-sessiond` waits for it. The longer counts of "Starts that stop" are the hand-made ISO's and weren't repeated.
  - After that commit the installer changed once more, in two sentences of the wizard: that was seen with its packages put in a live system, not in this ISO.
- **Not run end to end:** the package engine's rules have only their tests; in the virtual machine the updates were done with `dpkg`.
- **On the wizard's screen** (29 December 2026, a virtual machine with a 32-bit UEFI, in Spanish): beside another system whose files are in `EFI/BOOT`, the
  Summary shows the refusal, Install stays off, and the disk's partitions and those files were as before. The Disk step and the list of changes of Advanced
  say nothing of the boot order there.
- **Only a real one can tell:** whether its firmware shows the stick and then starts the installed disk by itself, whether its graphics card gives a picture when started through EFI, its Wi-Fi, sound,
  camera, trackpad and sleep, and whether it really is as slow as expected.

### Installer security

It adds three actions to the privileged helper (`server/src/install/install.c`, macro
`INSTALL_ADMIN_ACTIONS` in `admin.c`):

| Action | Who | What it does |
|---|---|---|
| `install-disks` | administrator | lists the installable disks (JSON via `LOG`), with each one's table type, EFI partition, largest free GPT region and whether it qualifies for free space, and for manual partitioning the table's sectors, its tag, each partition's number, sectors, file system and (EFI partitions) the folders under `EFI/`; `"efi32": true` only with a 32-bit EFI, where the wizard then says nothing of the boot order. It only reads, mounting EFI partitions read-only to measure and list them |
| `install-run <json>` | administrator, in a separate process | installs |
| `install-account <json>` | administrator, in a separate process; only while `/etc/lordos/first-account` exists | the OVA's first boot: makes the person's account (see "OVA image") |
| `install-reboot` | administrator | `systemctl reboot` |

All three answer **ERR outside live mode**: `/run/live/medium/live/filesystem.squashfs` has to
exist. On an installed system that file doesn't exist.

What `install-run` validates on the root side, without trusting the interface:

- **The disk:**
  - it has to be in the same list as `install-disks` (from `/sys/block`, without loop, ram, zram,
    sr, dm, md or nbd, without read-only ones and without the disk that contains
    `/run/live/medium`);
  - it has to be at least 8 GB;
  - it can't have anything mounted or active swap.
- **User:**
  - `^[a-z_][a-z0-9_-]{0,31}$`;
  - it can't be a reserved name or a user that already exists on the system.
- **Full name:** UTF-8, without `:`, `,` or control characters.
- **Computer name:** `^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$`.
- **Region:** it has to appear in `/usr/share/i18n/SUPPORTED` with UTF-8.
- **Time zone:** a regular file in `/usr/share/zoneinfo`, without `..`.
- **Keyboard:** the layout has to exist in `/usr/share/X11/xkb/symbols`; the variant,
  `[A-Za-z0-9_-]`.
- **Swap:** from 0 to 16384 MiB.
- **Mode:** `erase`, or absent as before, or `free`, which adds every rule of "Installing in free
  space", or `manual`, which adds every rule of "Manual partitioning". Anything else is refused, and a `mode` that isn't a string, or comes twice, makes the plan
  invalid: it can't fall through to an erase.
- **`eraseAppleEfi`:** only `true` or `false`, once; see "MacBook Pros with a T1 chip".
- **The password:**
  - never goes into an argv: it arrives through the helper's socketpair;
  - it is hashed with `crypt(3)` yescrypt (`$y$`, like Debian, with `crypt_gensalt_ra`);
  - the hash is written directly to the new system's `/etc/shadow`;
  - afterwards it is wiped from memory (`explicit_bzero`), and the interface also forgets it when
    starting.
- **Fixed-path programs:** `wipefs`, `sgdisk`, `udevadm`, `mkfs.vfat`, `mkfs.ext4`, `unsquashfs`,
  `blkid`, `fallocate`, `mkswap`, `efibootmgr`, `rm`, `chown` (manual mode, a kept `/home`), `chroot` (with `dpkg`, `userdel`, `useradd`, `locale-gen`,
  `systemd-machine-id-setup`, `update-initramfs`, `grub-install` and `grub-mkconfig` inside) and
  `systemctl`. `install.c` builds the arguments from the already validated values.

## OVA image

`lordos-<version>-amd64.ova` is a virtual machine that is already installed. Open it in VirtualBox or VMware (double click) and start it.

**Sizing a virtual machine** (Proxmox, VirtualBox, VMware and others): at least 4 CPUs and 4 GB of memory. 2 CPUs are too few for good performance. With many apps open, 16 GB of memory is the ideal.

It is a standard OVA, amd64 only: an OVF 1.0 descriptor, a SHA-256 manifest and a stream-optimized VMDK.

| | |
|---|---|
| Machine | 4 CPUs, 4 GB of memory, a 32 GB dynamic disk (SCSI, LSI Logic), one E1000 network adapter on NAT |
| Firmware | the descriptor leaves the hypervisor's default, BIOS. The disk has both boot paths, like an installed system, so UEFI works too |
| Display on VirtualBox | VBoxSVGA, through the optional `vbox:Machine` section. Other hypervisors ignore that section (`ovf:required="false"`) and read only the standard ones |
| Size | about 1.2 GB; the imported disk grows as it is used |

### No default account

The image has no account for a person and no password. The ISO's emergency root password is not in it: root is locked, as on an installed system.

1. The first boot logs in by itself as `lordos`, the same setup account as the Raspberry Pi image. It exists only for this: no password, not offered by the login screen, and remote desktop refuses it. There is no SSH server in the image.
2. `/etc/lordos/first-account` exists, so `lord.system.info().firstAccount` is true: the **Install LordOS** assistant opens by itself as **Set up LordOS**, without the disk step, and can't be closed until the account exists. Its steps are Language & region, Keyboard, User and Summary.
3. **Create account** runs `install-account`, which does what `install-run` does for the person: the same validation and the same code (`setup_person` in `install.c`), on the running system. `lordos` as a user name is refused here.
4. After **Restart**, `lordos-live-prep` removes `lordos`, and the login screen is what starts from then on.

Each machine makes its own `machine-id` on its first boot. The image has no SSH host keys and no random seed. Imported copies do share the disk's UUIDs, as any clone does.

### Building it

```sh
sudo tools/iso/build.sh                    # the ISO
sudo tools/iso/build-ova.sh [work folder]  # the same folder; default /var/tmp/lordos-iso
```

The result is `<work>/out/lordos-<version>-amd64.ova` and its `.sha256`. It needs root and loop devices.

`build-ova.sh` takes the ISO's own `filesystem.squashfs` and does what the installer does in mode "erase", minus the person's account: same partitions, same removal of the live-only parts, same `/etc/default/grub`, same `grub-install` for both firmwares. A change to those steps in `install.c` has to be made there too.

**The same squashfs and script give the same bytes.** The clock is the squashfs's creation time and every id comes from its hash. After grub is installed the partitions are written again from a tar with those times, with `mke2fs -d`, `mkfs.vfat --invariant` and `mcopy`, because a mounted file system can't keep them. Two ISO builds are not the same squashfs, so they give different OVAs.

The VMDK is cut at its end-of-stream marker. `qemu-img` pads the file after it, and VMware's reader stops at the marker, so it reported "SHA digest of file does not match manifest" and refused the image.

### Test (November 2)

The released file is `lordos-0.8.8-amd64.ova`, 1,255,577,600 bytes, sha256
`98ff7979993093840834e65b92f25dd8e4972451ce5e8d519007c80fb9f6d7a9`. On the maintainer's own computer it was imported in
VirtualBox 7.2: the account was created in **Set up LordOS**, the machine restarted into the login screen and signed in
with that password. It was also imported in VMware Fusion through Fusion's own import window (File → Import), without problems,
and on 2026-11-03 the same steps passed there: the account created, the restart into the login screen and the sign-in.
The screenshots of both are in `docs/vm/` and on lordos.org/virtual-machine/.

The table below is from the first build, `lordos-0.8.7-amd64.ova`. The test build of 0.8.8, with test keys, is `lordos-0.8.8-amd64.ova`, 1,255,546,880 bytes, sha256 `997869abff6777e5540522020b5a1b3764a13af68d21a080d5a3054506de8112`: imported on VirtualBox 7.2.22, it reached **Set up LordOS** with VBoxSVGA (its own setting) and with VMSVGA, both BIOS.

| Check | Result |
|---|---|
| Built twice from the same squashfs on VM 116, about 6 minutes each | byte-identical (`cmp`), `e2fsck -f` clean |
| `VBoxManage import` on VirtualBox 7.2.22 | `graphicscontroller="vboxsvga"`, BIOS, 2 CPUs, 4096 MB, LsiLogic, NAT, USB tablet |
| Boot, headless, VBoxSVGA, BIOS | **Set up LordOS** in about 75 s, in 1024×768 |
| Same machine with VMSVGA, VirtualBox's default for Linux | **Set up LordOS** at 1280×800, `vmwgfx` in use, so the fix for [#9](https://github.com/lordbasex/LordOS/issues/9) holds on this image |
| Same machine with UEFI (an earlier build, same boot files) | **Set up LordOS** |
| Inside, in the setup session's terminal (an earlier build) | `systemctl` says running, no failed units, a `machine-id` of its own, no SSH host keys, DHCP on NAT and a ping out |
| The wizard, with the mouse (an earlier build) | Language & region, Keyboard and User open in order; Next stays off on an empty User step; the window's close button doesn't close it |
| `ovftool` 5.0.0 to a VMX | manifest and disk digests pass, conversion completes. Its guest type comes out as `otherlinux-64` with a warning |
| VMware Fusion, headless, with that VMX (an earlier build, with the VMDK cut by hand the same way) | **Set up LordOS** at 1280×800, read over a local VNC port added for the test |

Not tested: **Create account**, the reboot after it and the login screen on VMware Fusion (on VirtualBox they were tested with the released file, above), VMware Workstation, VirtualBox before 7.2 and Windows or Linux hosts. Sound in the machine.

## What it ships

- **LordOS** as its own package, `lordos_<version>_amd64.deb`, built by `tools/iso/mkdeb.sh`. The
  version and the release channel come from `package.json` (`"version"` and `"lordos": {"channel": "beta"}`;
  an empty channel is a stable release). `make -C server` bakes both, plus the build date and git
  commit, into `lord-server`, and About and Settings → General show them. The package contains:
  - `/usr/lib/lordos/bin/lord-sessiond` (root: sessions, login screen, remote desktop off, port
    5673) and `/usr/lib/lordos/bin/lord-server` (each session);
  - the prebuilt themes, in `/usr/lib/lordos/themes`;
  - `assets/`: fonts, texts, icons and the shell integration;
  - `lordos.service`.
- **Boot:** `lordos.service` starts `lord-sessiond` on tty1 as root.
  - `/etc/lordos/session.conf` says `AUTOLOGIN=lordos`: it logs in on its own, as before. The user
    has no password; after locking the screen you get back in with the field empty (only on the
    physical display).
  - Before that, `lordos-live-prep` (`ExecStartPre`, only if `/run/live` exists) applies
    `lordos.lang` (to `/etc/default/locale` and the user's settings), creates their folders and
    leaves `/etc/network/interfaces` with only `lo`.
  - `lordos.gpu=0` (safe mode) still works: lord-sessiond reads it from `/proc/cmdline` and passes
    `LORD_GPU=0` to every session. Without that option, the session on the display composites on
    the GPU as before (Mesa: EGL, GBM, GLES2, linux-dmabuf and direct scanout).
  - The user has linger, so their PipeWire starts with the system.
  - The system user `lordos-greeter`, the login screen's user, is created when building the ISO
    (lord-sessiond also creates it if it's missing).
- **Network:** LordOS's own DHCP, in `lord-netd` from boot (`NETWORK.md`). No ifupdown,
  systemd-networkd or NetworkManager.
- **Sound:** PipeWire, pipewire-pulse, pipewire-alsa, WirePlumber, alsa-ucm-conf, the SOF firmware
  (`firmware-sof-signed`, audio on Intel laptops) and, since 0.8.10, `firmware-intel-sound` (the older
  Intel sound DSPs: Bay Trail and Cherry Trail, Skylake and Kaby Lake; #345). The `lordos` package
  recommends all of them, the two firmware packages on amd64 only.
- **GPU:** Mesa (radeonsi, iris, nouveau, llvmpipe and RADV/ANV/NVK for Vulkan), `libgbm1`,
  `libegl1`, `libgles2`, `firmware-amd-graphics` and `firmware-misc-nonfree`. To test it:
  `glmark2-es2-wayland`, `eglinfo`/`glxinfo` (mesa-utils) and `vulkaninfo`.
- **Wi-Fi:** wpa_supplicant and Intel (iwlwifi), Realtek and Atheros firmware. In development, on amd64: Broadcom's own driver for
  the Macs that need it, stored in `/usr/lib/lordos/mac-wifi` and not installed ([PACKAGES.md](PACKAGES.md), "Broadcom Wi-Fi on
  Macs"). `build.sh` fails if the headers of the ISO's own kernel aren't among the stored packages.
- **Fonts:** Noto (core, CJK, emoji) and DejaVu; the rest of what M5b needs: libthai-data, skkdic
  and rime-data-pinyin-simp.
- **Disk installer:** `gdisk` (sgdisk), `dosfstools`, `e2fsprogs`, `squashfs-tools`, `util-linux`, `grub-common`,
  `grub2-common`, `efibootmgr`, `os-prober`, `grub-efi-amd64-bin` and `grub-pc-bin` (`grub-efi-arm64-bin` on arm64)
  and, since 0.8.10, `xfsprogs` and `btrfs-progs`, for the XFS and Btrfs choices of the advanced mount points.
  The disk installer copies this image, so an installed system has the same ones.
  In development: the `.deb` files of `grub-efi-ia32`, `grub-efi-ia32-bin` and `grub-efi-ia32-unsigned` beside GRUB's others in
  `/usr/lib/lordos/installer/grub`; they are installed only on a 64-bit computer with a 32-bit EFI.
- **Linux apps:** Chromium and Firefox ESR (preinstalled browsers that draw their own bar with
  LordOS's window buttons, `WAYLAND.md`), plus foot and FeatherPad as samples.
- **X11 apps (0.8.3):** `xwayland`, started by lord-server only when an X11 app connects
  ([WAYLAND.md](WAYLAND.md), "X11 apps (Xwayland)").

## Building it

On a Debian 13, from the root of an already compiled repository. Since M8 it is built on **VM 116**
(`lordos-gpu`, 172.17.0.52, a clone of 115), in `~/LordOS-iso`: 115 is the user's development VM and
is not used for this.

```sh
# on the development machine: the themes (also the login screen, themes/greeter)
npm run build
COPYFILE_DISABLE=1 tar czf - --no-xattrs --exclude build --exclude node_modules \
  package.json README.md server third_party assets themes tools | \
  ssh lord@172.17.0.52 'rm -rf ~/LordOS-iso && mkdir ~/LordOS-iso && cd ~/LordOS-iso && tar xzf -'
# on VM 116
make -C server -j4                            # lord-server (GPU=1) and lord-sessiond (needs libssl-dev, libsrtp2-dev, libusrsctp-dev)
sudo tools/iso/build.sh /var/tmp/lordos-iso   # → /var/tmp/lordos-iso/out/
```

The ISO is copied to Proxmox (`local:iso/lordos-live-<version>-amd64.iso`). Before overwriting it, the
previous one is kept with its date: `lordos-live-0.7.0-amd64-20261016-1529.iso` is the last one with
`lordos-session` (sha256 `d4a8b25f…4b4dc5`).

`build.sh` steps:
1. `mkdeb.sh`: the LordOS package; (0.8.7) `mkdeb-hwdata.sh`: `lordos-hwdata_<date>_all.deb`, the signed
   tested-hardware snapshot it depends on (installed together with it in step 3); (0.8.9.6.3) `mkdeb-themes.sh`:
   `lordos-themes_<version>_all.deb`, Classic, Workspaces and Luna with their own signed manifest (a Recommends,
   installed by name in step 3).
2. `debootstrap --variant=minbase` of trixie, with main, contrib, non-free and non-free-firmware.
3. `apt-get install --no-install-recommends` of the list above and the LordOS package.
4. Configuration:
   - locales `es_ES`, `es_AR`, `es_MX`, `en_US`, `pt_BR` and `fr_FR`;
   - the `lordos` user, with linger;
   - `lordos.service` enabled and `getty@tty1` masked;
   - `/etc/resolv.conf` as a regular file, for LordOS's DHCP;
   - `/etc/network/interfaces` with only `lo`;
   - `net.ipv4.ping_group_range`, so `ping` works without root.
5. Cleanup: apt lists, caches and `machine-id`.
6. `mksquashfs` (xz, BCJ x86 on amd64, no BCJ on arm64).
7. `grub-mkrescue`: a single ISO with El Torito for BIOS and an EFI image (`efi.img`) for UEFI, with
   the hybrid MBR for USB. On arm64, the EFI image only.

lord-server is compiled with `make -C server GPU=1` (it needs `libgbm-dev libegl-dev libgles-dev`) so
the ISO ships GPU compositing (Mesa; see `GPU.md`).

Measured on VM 116 (4 Xeon Silver 4108 cores, 4 GB) for 0.7.0: **~8 minutes** (14.5 minutes for 0.8.0, see
"Release test (0.8.0 Beta)"), almost all of it downloading and
installing packages and compressing.

| | |
|---|---|
| ISO | 651 MB (650 809 344 bytes; with lord-sessiond, the login screen, the installer and the GPU path) |
| squashfs | 545 MB |
| uncompressed system | 1.5 GB |
| `lordos_0.7.0_amd64.deb` | 2.9 MB |

### Build packages

```sh
sudo apt-get install -y --no-install-recommends debootstrap squashfs-tools xorriso grub-pc-bin \
  grub-efi-amd64-bin grub-efi-ia32-bin grub-common mtools dosfstools lintian libgbm-dev libegl-dev libgles-dev libssl-dev \
  libpoppler-glib-dev libarchive-dev libavcodec-dev libavformat-dev libavutil-dev libswscale-dev \
  libswresample-dev libva-dev libsrtp2-dev libusrsctp-dev libtesseract-dev libpipewire-0.3-dev libsystemd-dev \
  clang cmake glslc libvulkan-dev spirv-headers python3
sh tools/tts/fetch-audiocpp.sh          # audio.cpp for lord-tts, at its pinned commit (network)
sh tools/upscale/fetch-ncnn.sh          # ncnn for lord-upscale, its pinned release, SHA-256 checked (network)
```

Since 0.8.8.7, `tools/iso/mkdeb.sh` refuses to build the package when any helper is missing (`lord-media`, `lord-doc`,
`lord-ocr`, `lord-tts`, `lord-screencast`, `lord-vmdisplay`, `lord-vault`, `lord-maild`, `lord-bench`, `lord-clean`,
`lord-lan`, `lord-fetch`, `lord-tls`, `lord-sql`, `lord-sftp`, `lord-vm`, `lordos-guest`) and names what each needs.
Where the table says `make` skips a helper, the build goes on without it, and `mkdeb.sh` then stops unless
`ALLOW_MISSING="<helper> …"` names it to leave it out on purpose; only then does the package ship without that feature.

| Package | What for |
|---|---|
| `libssl-dev` | compiling `lord-sessiond` (remote desktop TLS), `lord-maild` (Mail) and, since 0.8.5, `lord-fetch` (the blocklists) and `lord-tls` (the package engine's HTTPS); without it, `make` builds only lord-server and `mkdeb.sh` refuses |
| `libpoppler-glib-dev`, `libarchive-dev` | compiling `lord-doc` (PDF and archives); without them `make` skips it, and a package left without it (`ALLOW_MISSING`) has no PDF viewer |
| `cmake`, `glslc`, `libvulkan-dev`, `spirv-headers` | compiling `lord-tts` (since 0.8.8.6: text to speech, `say`; docs/VOICE.md) with audio.cpp from `tools/tts/fetch-audiocpp.sh`: Pocket TTS, ggml's CPU kernels for every x86-64 generation and its Vulkan backend. Without them, or without the source, `make` skips it; in a package left without it (`ALLOW_MISSING`), `say` says speech isn't installed. The package then depends on `libvulkan1`, `libgomp1` and `libstdc++6`; no voice model is installed |
| `cmake`, `g++`, `unzip` | compiling `lord-upscale` (Real-ESRGAN, "Enhance image (×4)"; docs/AI.md "Image") with ncnn from `tools/upscale/fetch-ncnn.sh` (its pinned release's full source, SHA-256 checked; glslang and ncnn's own Vulkan header come in it, so no Vulkan development package is needed). Without the source `make` skips it; the package then depends on `libstdc++6` and `libvulkan1`; no model is installed (`lordos-ai-esrgan-x4`, `lordos-ai-esrgan-x4-anime`) |
| `libpipewire-0.3-dev` | compiling `lord-screencast` (since 0.8.8.8: a screen or a window shared with a Linux app, the ScreenCast portal); without it `make` skips it, and in a package left without it (`ALLOW_MISSING`) the portal offers no source types. The package then depends on `libpipewire-0.3-0t64` |
| `libtesseract-dev` | compiling `lord-ocr` (since 0.8.8.6: Screenshots' "copy the text"); without it `make` skips it, and in a package left without it (`ALLOW_MISSING`) Screenshots says text recognition isn't available. The package then depends on `libtesseract5` and `tesseract-ocr-eng`, and recommends Spanish, Portuguese, French and Italian |
| `libavcodec-dev`, `libavformat-dev`, `libavutil-dev`, `libswscale-dev`, `libswresample-dev` | compiling `lord-media` (video, photos, camera, recorder); without them `make` skips it and `mkdeb.sh` refuses the package |
| `libsystemd-dev` | compiling `lord-vmdisplay` (Machines: the machine's picture and input over D-Bus) and logind support in `lord-vm`; without it `make` skips `lord-vmdisplay` and `mkdeb.sh` refuses the package |
| `libva-dev` | optional: GPU decoding (VA-API) in `lord-media` |
| `libsrtp2-dev`, `libusrsctp-dev` | the remote desktop (WebRTC: SRTP and the data channels) in `lord-sessiond`; required: without them `make` stops with an error for `lord-sessiond` (or build with `SESSIOND=0`), and the package always depends on `libsrtp2-1` and `libusrsctp2` |
| `clang` | compiling `lord-netperm`'s BPF programs (per-app network permissions); without it the build still works, but no rules are applied |
| `grub-efi-ia32-bin` | GRUB's 32-bit EFI loader, for 64-bit computers with a 32-bit EFI (amd64 only); without it `build.sh` stops |
| `debootstrap` | the Debian base system |
| `squashfs-tools` | `mksquashfs` |
| `xorriso`, `grub-pc-bin`, `grub-efi-amd64-bin`, `grub-common`, `mtools`, `dosfstools` | `grub-mkrescue`: the hybrid BIOS + UEFI ISO. On an arm64 host, `grub-efi-arm64-bin` instead of the two grub binaries (`build-arm64.sh` installs them in its overlay) |
| `lintian` | checking the `.deb` |
| `libwpewebkit-2.0-dev`, `libwpebackend-fdo-1.0-dev` | not for the `lordos` package: compiling `lord-web` (the LordOS Web Runtime, 0.8.8.8), packaged on each architecture as the optional `lordos-web` by `tools/iso/mkdeb-web.sh`; without them `make` skips `lord-web` with a message |
| `qemu-utils`, `libarchive13t64`, `gdisk`, `e2fsprogs` 1.47.1 or later | the OVA (`build-ova.sh`): `qemu-img` writes the VMDK, `mke2fs -d` reads a tar through libarchive |

### lintian

`lintian lordos_0.7.0_amd64.deb` reported no errors and two warnings, on purpose (the later release
tests list theirs: 0 errors and 17 known warnings for 0.8.4.1). The two:

- **`duplicate-font-file`:** JetBrains Mono ships in `assets/fonts` because the Terminal needs it even
  when `fonts-jetbrains-mono` isn't installed.
- **`uses-dpkg-database-directly`:** our own package engine reads `/var/lib/dpkg/status` (see
  `PACKAGES.md`); it doesn't write the dpkg database.

## Test with lord-sessiond (M8, October 16)

The ISO starts `lord-sessiond` instead of `lordos-session`. ISO tested:
`lordos-live-0.7.0-amd64.iso`, 650 817 536 bytes, sha256
`7cf1c1b1d97ee040e74dcf8d93a6996f1ae369b457f51aba23cdd2bdd64e898c`.

| | |
|---|---|
| ![grub](iso-grub-m8.png) | ![desktop](iso-desktop.png) |
| UEFI (OVMF): grub menu | Logs straight into the desktop, without going through the login screen |
| ![terminal](iso-terminal-m8.png) | ![locked](iso-final/live-locked.png) |
| `lordos`, `AUTOLOGIN=lordos`, `/sys/firmware/efi`, network via DHCP, port 5673 closed | ❖L: locked screen, with the IP at the bottom |
| ![unlocked](iso-session-unlocked.png) | ![sharing](iso-final/live-settings-sharing.png) |
| Enter with the field empty: back to the same session | Settings → Sharing: remote desktop off (there's no `/etc/lordos/remote/config`) |
| ![safe grub](iso-grub-safe-mode.png) | ![safe mode](iso-safe-mode.png) |
| "Safe mode" entry | `lordos.gpu=0` → the session receives `LORD_GPU=0` and composites on the CPU |
| ![english](iso-english.png) | ![disk](iso-installer-disk-m8.png) |
| `lordos.lang=en`: the interface in English | Installer, in a temporary VM with an empty 24 GB disk (OVMF) |
| ![user](iso-installer-user-m8.png) | ![summary](iso-installer-summary-m8.png) |
| User `jordan` / «Jordan Lee», computer `jordan-pc` | Summary, with the new login text |
| ![progress](iso-installer-progress-m8.png) | ![done](iso-installer-ready-m8.png) |
| Installing (~1 minute) | Done; "Restart" with one click |
| ![greeter](iso-final/installed-greeter.png) | ![session](iso-final/installed-desktop.png) |
| The installed system boots to the login screen | Logging in with the new user's password (final 0.7.0 ISO test) |
| ![installed terminal](iso-final/installed-terminal.png) | |
| Empty `AUTOLOGIN=`; no `live-boot` or `lordos` user; groups sudo, audio, video, render and input; network; UEFI | |

**Fixes found in this test:**

- **The network didn't come up.** With lord-sessiond, every session is `--headless`, including the
  one on the display. `main.c` only sent `net-restore` without `--headless`, so `ens18` stayed DOWN.
  - Now every user session sends `net-restore`.
  - `net_act_restore` (`server/src/net/actions.c`) records in `/run/lordos/net-owner` the pid of the
    helper that brought the network up. While that helper is alive, the other sessions don't start
    another DHCP on the same interface.
- **The installer summary said** the system logged in on its own and that the login screen would
  come "in an upcoming version". `installer.summary.login` was changed in es, en and pt.

The installer screenshots up to "Done" and those of the installed system are from the ISO before that
text was fixed (sha256 `daba6313…c8ec65`). That ISO has the same binaries; only those texts change.
With the final ISO, UEFI boot, the network, ❖L/Enter and the installer summary were repeated. Nothing
was installed in that repeat.

## Release test (0.8.8 Beta, November 2)

`lordos-live-0.8.8-amd64.iso` (1,091,844,096 bytes, sha256 `e9fc3f51303407718eb7635d073a917fbecd77b24a0fcd1bb1965ad2e682b836`),
`lordos-live-0.8.8-arm64.iso` (1,063,763,968 bytes, sha256 `88667b7181aa00fee97e5b4a1253198720ca30a1bd150eb0a33e6fc1f11823f5`),
`lordos-0.8.8-amd64.ova` (1,255,577,600 bytes, sha256 `98ff7979993093840834e65b92f25dd8e4972451ce5e8d519007c80fb9f6d7a9`) and
`lordos-0.8.8-rpi5-arm64.img.xz` (811,565,352 bytes, sha256 `648e3d159616617ccbb31d80381c5fb990a1d722ea4c231769843783c16ffdc4`)
are the 0.8.8-beta release files, with `lordos_0.8.8_amd64.deb` and `lordos_0.8.8_arm64.deb`, all built with `RELEASE=1`
from signed code. The checksums are in the release's `SHA256SUMS`.

| Test | Result |
|---|---|
| Server tests | 26 passed, 0 failed |
| The released OVA in VirtualBox 7.2 on the maintainer's own computer | account created in **Set up LordOS**, restart, login with its password: works |
| The released OVA in VMware Fusion, through its own import window | imported without problems; on 2026-11-03 the account, the restart and the sign-in passed there too |
| Update 0.8.7 → 0.8.8 with `apt` against lordos.org/apt-staging, a clean installed amd64 VM (VM 125) | installed; `/usr/bin/pkexec` diverted to `lord-pkexec`; a clean restart with no failed units; a reinstall ran no migration (0.8.8 adds none) |
| Raspberry Pi 5 against apt-staging | arm64 index read, candidate 0.8.8 |
| arm64 ISO | built, not booted for this release |
| Raspberry Pi image | built, not flashed or booted for this release |

Not checked: the Store's own update screen ("LordOS 0.8.8 is available", then "Restart required") on screen.

## Release test (0.8.7 Beta, November 1)

`lordos-live-0.8.7-amd64.iso` (1,081,851,904 bytes, sha256 `0b2fec20c44e0ff69fa835d6a3095a37cebe1ca3516e40b795a3fa4105679042`), `lordos-live-0.8.7-arm64.iso`
(1,053,931,520 bytes, sha256 `4255b2f6e39036cdb1a916243741bdeb012d7832e89da96690ff2706893eae40`) and `lordos-0.8.7-rpi5-arm64.img.xz` (811,451,772 bytes, sha256
`5c98a83e4c58e48921a724ba93dd4d08fac2863c8858ff7783b4249ace7e9555`) are the 0.8.7-beta release files, built on VM 116 with `GPU=1 RELEASE=1` from a signed tree.

| Test | Result |
|---|---|
| Development build of the same code on VM 116 | `make test`: 23 passed, 0 failed, 22 skipped; `clean-test`: 1,097 checks, 0 failed |
| Release `lord-server --check-code` | 10 files verified |
| amd64 ISO in a new VM (Proxmox, q35, no network), 2.5 minutes | live desktop with the installer open; not installed from |
| arm64 ISO on emulated QEMU (`virt`, edk2, virtio-gpu, no acceleration), 11 minutes | live desktop with the installer open; not installed from |
| Raspberry Pi image | not booted: the board ran the same code in a development build |
| Update 0.8.6 → 0.8.7 with `apt` against lordos.org/apt-staging, an installed amd64 VM | migration 006 ran once, a reinstall ran none, `lordos-greeter` in `render` and `video`; session back after a restart |
| Raspberry Pi against apt-staging, temporary lists | arm64 index read; the board wasn't changed |

## Release test (0.8.6 Beta, October 30)

`lordos-live-0.8.6-amd64.iso` (1,054,357,504 bytes, sha256
`3de95e586041de3a8d0a8dbea11970600468a1988527862efac5a679568b7efe`) and the Raspberry Pi image `lordos-0.8.6-rpi5-arm64.img.xz` (783,667,748 bytes, sha256
`a81a2e068870099ac70aef8eaa08d0f1e33c0b3825f18f231f2e43ee251ea613`) are the 0.8.6-beta release files, from the tag `v0.8.6-beta`, built on VM 116 with `GPU=1 RELEASE=1`
from a signed tree. What was tested before the release:

| Test | Result |
|---|---|
| Development build of the tag's code on VM 116 (not rerun on the final ISO or on the Pi) | `make test`: 23 passed, 0 failed, 13 skipped (12 need node and ran on the maintainer's machine, 12/12; `bidi-test` needs its data file); `engine-test` 7,010 checks; `defaults-test` 38/38; `test-full` 7 passed |
| Update 0.8.5 → 0.8.6 with `apt` against lordos.org/apt-staging, a live-session amd64 VM (no restart is possible there) | no migration ran, settings files unchanged |
| Update 0.8.5 → 0.8.6 with `apt` against lordos.org/apt-staging, Raspberry Pi 5, then a restart | no migration ran, settings files unchanged; came back with 0.8.6-beta build 20261030, first frame 7.63 s after the kernel, a release build with signed code |

The Store's own package engine and the Store → Updates screen were not exercised in these updates, and a second
reinstall was not run.

The final `lordos-live-0.8.6-amd64.iso` booted once under QEMU/KVM on VM 116 (BIOS, 1.8 GB of memory, 2 cores, virtio display) to the live desktop with the installer open, on its own. That is the whole boot test: UEFI, an install from it, and a real PC were not tried with this file.

Known issues of the release that concern the image: the legacy BIOS black rectangle between the boot
menu and the splash, as in 0.8.5 ("Boot splash and boot menu" above). The others are in the CHANGELOG.

## Release test (0.8.5 Beta, October 27)

`lordos-live-0.8.5-amd64.iso` and the Raspberry Pi image `lordos-0.8.5-rpi5-arm64.img.xz` are the
0.8.5-beta release files. What the CHANGELOG records as tested before the release:

| Test | Result |
|---|---|
| Update with apt, the same package built as `0.8.5~rc2`: a VMware machine on 0.8.4.1 and a Raspberry Pi 5 on 0.8.4, then a restart | no migration (`/var/lib/lordos/migrations` unchanged from 0.8.4), settings kept |
| Update 0.8.4.1 → 0.8.5 through LordOS's package engine against lordos.org/apt-staging, VMware Fusion guest (`results/0.8.5-beta/vmware-fusion/`) | first frame on the monitor 7.4 s after the kernel started; GPU composition on SVGA3D; Test Bench 59.8 frames a second at 60 Hz |

Known issues of the release that concern the image: the legacy BIOS black rectangle between the boot
menu and the splash ("Boot splash and boot menu" above). The others (the remote desktop's black corners
on a dragged window, llama.cpp on a GPU not tested on real hardware, the "displays" search, a small
display's name cut in Settings → Displays) are in the CHANGELOG.

## Release test (0.8.4.1 Beta, October 25)

An update of 0.8.4 (no new ISO: the 0.8.4 ISO stays the current one). `lordos_0.8.4.1_amd64.deb` built
on VM 116 (build `20261025.9796cda3`) and `lordos_0.8.4.1_arm64.deb` with the Raspberry Pi 5 image on
the Pi itself, natively, in `build-img.sh`'s arm64 chroot (build `20261025.5adba3b7`; the two builds
differ only in `tools/rpi/build-img.sh`), both `RELEASE=1` from a tree whose `code-manifest.json` was
signed on the maintainer's machine; `lord-server --check-code`: verified, release build.
`make -C server test`: 23 passed, 0 failed, 8 skipped on VM 116 and 21 passed, 0 failed, 11 skipped in
the Pi's arm64 chroot (`settings-hw-test` 160/160 on both, with the new `rpi-eeprom-update` parser
cases); the seven node suites pass on the maintainer's machine; 0 compiler warnings. Both `.deb`:
lintian 0 errors (17 warnings, the known ones); both SBOMs validated with `pyspdxtools`.

The image: `lordos-0.8.4.1-rpi5-arm64.img.xz`, 784 982 908 bytes, sha256
`da398fc6ee1cad611a07e34399a018250ab403a525157aa50a52172293d0e0da`, signed into its own
`SHA256SUMS`/`SHA256SUMS.sig` with the release key. Against 0.8.4's image: 533 → 749 MiB compressed,
2 747 → 3 674 MiB raw (Chromium, Firefox ESR and the ISO's system packages); the system is 2.3 GB.

| Check | Result |
|---|---|
| Image, read-only (loop device on the Pi): `config.txt` has `display_auto_detect`/`camera_auto_detect` (lines 15–16) **before** `dtoverlay=vc4-kms-v3d` (line 21); `lordos` 0.8.4.1 verified, release build; Chromium 156 and Firefox ESR 153 (Debian's) with `custom_chrome_frame` true, the GTK theme and `inTitlebar` 1; `systemd-timesyncd`, `cups`, `avahi-daemon`, `exfatprogs`, `ntfs-3g`, `power-profiles-daemon`, `gsettings-desktop-schemas`, `rpi-eeprom` 28.34-1 installed; `lord-doc`, `lord-media` and `lord-netperm` with its BPF programs in the package; `dpkg --audit` clean | pass |
| Store → Updates on VM 120 (0.8.4 installed from its ISO, UEFI, user `rtester`, `lordos.sources` on `apt-staging`): "LordOS 0.8.4.1 is available" with the notes; the plan is `lordos` only (11 MB); Update → no migration → "Restart required" → Restart (the sheet with the open apps) → login screen → About "Version 0.8.4.1 · Beta", build `20261025.9796cda3`, **Verified**; `lordos`, `lord-netperm`, `lord-fand` active, 0 failed units; Settings has no Board firmware on a PC (search "firmware": no results) | pass |
| `apt update && apt-get upgrade` (VM 120 back at the fresh 0.8.4): 27 s, `lordos` and a Debian update, nothing kept back, no migration, `settings.json` byte-identical, `/run/reboot-required.pkgs` = `lordos`; `apt install --reinstall lordos` runs no migration; after the restart 0 failed units | pass |
| Staging repository: the 11 Raspberry Pi packages verified against Raspberry Pi's signed index and the pinned SHA-256s; only the arm64 index lists them; `apt-repo.sh verify staging` passes. On the Pi, `apt-get install -s rpi-eeprom` with only Debian and LordOS sources (Raspberry Pi's archive left out, empty dpkg status) resolves everything from `LordOS:stable` and Debian | pass |
| Raspberry Pi 5 (test SD, 0.8.4 image with the `config.txt` fix by hand): `apt-get install lordos` from staging: 0.8.4.1 in 18 s, no migration, `sshd -t` clean, `lord-server --check-code` verified | pass |
| Settings → Board firmware on the Pi (a test account over the LordOS remote desktop): "Update available", installed Tuesday, May 26, 2026, latest Friday, September 25, 2026, release Default; **Update** → "Update ready: restart to finish" with the note and **Restart…** (the session's Restart sheet); the board staged `pieeprom.upd`, `pieeprom.sig` and `recovery.bin` and wrote `/run/rpi-eeprom-update-pending` (no `flashrom`, no `rpieepromab`) | pass |
| After the restart: `vcgencmd bootloader_version` 2026/09/25 (`1accd665…`, was 2026/05/26 `086b83e3…`), the staged files gone; the page says "Up to date", installed = latest = September 25, 2026 | pass |
| Browsers on the Pi (installed on the test SD the same way as the image, defaults from `browser-defaults.sh`): Chromium 156 on Wayland with one bar and LordOS's traffic lights; Firefox ESR 153 with its own single bar; Settings → Displays → Video: "Automatic", this board can't decode VP9 or AV1 in hardware, so sites are asked for H.264 | pass |

Found in this test:

- **The first arm64 package was incomplete.** Built in `build-img.sh`'s arm64 chroot (0.8.4's was built
  natively on the development SD), it had no `lord-doc`, no `lord-media` and no BPF programs in
  `lord-netperm`: the chroot lacked Poppler, libarchive, FFmpeg and clang, and `make` leaves those
  parts out silently. It was published to staging only, then replaced there (the CDN path
  invalidated). `build-img.sh` now installs the ISO's build packages in the chroot, copies
  `packaging/`, and refuses a package without `lord-doc`, `lord-media` or the BPF programs.
- **The Pi image had no network time client** (`systemd-timesyncd`): the board starts months behind
  and refuses every signed index ("not valid yet"); the test SD needed its clock set by hand. Added.
- **Restart from a session that is not on the monitor** (here the remote desktop) shows the Restart
  sheet, but `lord-sessiond` only accepts power requests from the session shown on the monitor, so
  nothing happens after the countdown; the board was restarted with `systemctl reboot`. The same
  holds for Store → Updates' Restart Now; to fix in a later version (`canPower()` should be false
  there).
- **The Store's package engine ignored `/etc/apt/preferences.d`**, so on the Pi image its "Update all"
  would take Raspberry Pi's `+rpt` builds (Chromium, BlueZ…) over Debian's; `apt` follows the
  priorities (release notes, Known issues). Fixed for 0.8.5 (`PACKAGES.md`, "How it resolves").

## Release test (0.8.4 Beta, October 19–25)

`lordos-live-0.8.4-amd64.iso`, built from ca52be1 (build `20261025.ca52be13`; the `v0.8.4-beta` tag,
b022dc3, only adds the website's Imager guide on top), 1 052 588 032 bytes, sha256
`73bf0124149ecd4e46efc751c1d082d2eb3e7d4c2406a19451f4dedfc144dc72`, built on VM 116 with `GPU=1
RELEASE=1` from a tree whose `code-manifest.json` was signed on the maintainer's machine
(`REQUIRE_SIGNED_CODE=1`); `lord-server --check-code`: verified, release build. `make -C server test`:
23 passed, 0 failed, 8 skipped on VM 116 (the seven node suites ran on the maintainer's machine, all
pass) and 24 passed, 0 failed, 7 skipped on the Raspberry Pi 5; 0 compiler warnings. Both `.deb`:
lintian 0 errors (17 warnings, the known ones); both SBOMs validated with `pyspdxtools`. New
dependencies: `libsrtp2-1` and `libusrsctp2` (the WebRTC remote desktop). The release also carries the
LordOS Imager's desktop downloads (`lordos_imager_0.8.4_universal.dmg`, signed and notarized;
`_amd64.deb`; `_x64_setup.exe`, not code-signed), listed in the signed `SHA256SUMS`. The test VMs got
a fresh 0.8.3 install from the published 0.8.3 ISO first (user `rtester`), so the upgrade ran on a
clean system. The tests started on October 19 with build `20261019.13bdd697` and were repeated on
October 25 with the final build (it adds the Pi HDMI wait, 4d17d2d, and strips `lordos-firstrun`).

| Check | Result |
|---|---|
| Store → Updates on VM 120 (0.8.3 installed from its ISO, UEFI, `lordos.sources` pointed at `apt-staging`): "LordOS 0.8.4 is available" with the notes; the plan is `lordos` plus `libsrtp2-1` and `libusrsctp2`; Update → migration 005 only → "Restart required" → Restart (the sheet with the open apps) → login screen → About "Version 0.8.4 · Beta", build `20261025.ca52be13`, **Verified**; `lordos`, `lord-netperm`, `lord-fand` active, 0 failed units | pass |
| `apt update && apt upgrade` (0.8.3 → 0.8.4, VM 120 back at the clean 0.8.3): 41 s, migration 005, the two libraries installed, `settings.json` byte-identical, restart, 0 failed units; `apt install --reinstall lordos` runs no migration again. `apt-get upgrade` keeps `lordos` back (new dependencies; noted in the release notes) | pass |
| Migration 005 on the upgraded system: `/etc/chromium/master_preferences` `custom_chrome_frame` false → true, `/etc/firefox-esr/lordos.js` `inTitlebar` 0 → 1. Settings → Appearance → "Browsers: tabs in the title bar" lists "1 Chromium profile still uses the LordOS frame" (a profile opened on 0.8.3); **Change them** → Chromium opens with a single bar and LordOS's traffic lights | pass |
| Smoke checks: XTerm opens (Xwayland `:0`, `app-lordos-debian-xterm.scope`); the native LordOS Imager opens (Device step); the overlay scroll bar shows while scrolling and is gone once the pointer leaves; smartmontools installed and smartd forced past its virtualization check: it stays off | pass |
| Remote desktop on the upgraded VM 120 (Settings → Sharing on, "Local network"), from the maintainer's machine in headless Chrome: H.264 video over UDP, 1280×800, the data channel up, audio packets flowing; with UDP and every TCP connection to 5673 beyond the first dropped (`iptables` on the VM, for the test only) the page shows "Couldn't connect to the remote desktop" with why and what to do, and Try again | pass |
| VM 117, OVMF: the final ISO boots to the live desktop, About "Version 0.8.4 · Beta", build `20261025.ca52be13`, **Verified**; the install itself was tested with the first build's ISO (`20261019.13bdd697`, the same installer): install on the disk (en_US, Buenos Aires, 2 GB swap) in under 2 minutes; installed: login screen, `lordos` 0.8.4, `xwayland` and `libsrtp2-1` installed, Chromium's new-profile default `custom_chrome_frame: true`, `lordos-firstrun` present, 0 failed units, boot 6.8 s, 4.6 GB used | pass |
| Raspberry Pi 5 (lordos 0.8.3, kernel `6.18.57-lordos.3-rpi-2712`): `apt-get install lordos` from staging: 0.8.4 in 13 s, migration 005, `sshd -t` clean, `lord-server --check-code` verified; `lordos`, `lord-netperm`, `lord-fand` restarted (no reboot), `display: /dev/dri/card1`; then the source switched back to the live repository: `lordos 0.8.4` installed and candidate | pass |
| Pi firewall cut on kernel `-3` with 0.8.4 (`server/tests/netperm_cut.sh` as root with a hand-made session cgroup, removed afterwards): TCP download cut 0.34 s after the rule, idle session 0.02 s, HTTP/3 0.07 s, a domain rule cuts only that destination, "no internet" keeps the LAN; 15/15 | pass |
| Raspberry Pi 5 image (build `20261019.13bdd697`): decompressed and attached as a loop device on the Pi; a first-run file written by the Imager's own writer (`apps/imager/core/firstrun.js`: Spanish, Classic, user with autologin, hidden Wi-Fi, SSH keys only, remote desktop, active cooler with the performance profile and overclock) applied by the image's own arm64 `lordos-firstrun` with `--root/--boot`: 26/26 checks (every file, owners and modes, no Wi-Fi password, the file shredded, a broken file applies nothing) | pass |
| GitHub: the release downloaded back, the key fingerprint `c7155b8e…53ea108e`, "Signature Verified Successfully" and every SHA-256 OK; the downloaded `.dmg`, marked as downloaded, accepted by the system's app check ("Notarized Developer ID") and its staple validated | pass |

Found in this test:

- `lordos-firstrun` was never built by `make -C server` (the Makefile reset `ALL` after adding it), so
  the package couldn't be made; fixed (13bdd69). It wasn't stripped either (lintian error); fixed.
- The Store refused a re-published staging package with "the file is larger than allowed": the CDN
  still served the first 0.8.4 test build at the same URL after the staging pool was replaced. The
  check did its job (nothing was installed); invalidating the path fixed it. Versions are never
  replaced in the live repository, so this only concerns staging.
- **The Pi image is not published:** a user report showed the 0.8.3 Pi image staying on the text
  console on an HDMI monitor at its first boot. 4d17d2d makes the session wait for the display
  driver; the rebuilt 0.8.4 image (`20261025.ca52be13`) hasn't been booted on a board with a monitor
  yet, so it is held back (release notes, Known issues).

## Release test (0.8.3 Beta, October 19)

`lordos-live-0.8.3-amd64.iso`, built from 36cf07b (build `20261019.36cf07b4`; the `v0.8.3-beta` tag,
9eff265, only adds two CHANGELOG notes on top), 1 051 269 120 bytes, sha256
`2416c730da65afe37ed6be615fd67448edf100452d443786a9113b90a05c7f5d`, built on VM 116 with `GPU=1
RELEASE=1` from a tree whose `code-manifest.json` was signed on the maintainer's machine
(`REQUIRE_SIGNED_CODE=1`); `lord-server --check-code`: verified, release build. `make -C server test`:
23 passed, 0 failed, 7 skipped on VM 116 (the six node suites ran on the maintainer's machine, all
pass) and 24 passed, 0 failed, 6 skipped on the Raspberry Pi 5; 0 compiler warnings. Both `.deb`:
lintian 0 errors (17 warnings, the known ones); both SBOMs validated with `pyspdxtools`. New in the
images: `xwayland` (also recommended by the package). The test VMs got a fresh 0.8.2 install from
the published 0.8.2 ISO first (user `rtester`), so the upgrade ran on a clean system.

| Check | Result |
|---|---|
| Store → Updates on VM 120 (0.8.2 installed from its ISO, UEFI, `lordos.sources` pointed at `apt-staging`): "LordOS 0.8.3 is available" with the notes; the plan is `lordos` only; Update → migration 004 only (a running smartd, started for the test, was stopped) → "Restart required" → Restart (the sheet with the open apps) → login screen → About "Version 0.8.3 · Beta", build `20261019.36cf07b4`, **Verified**; `lordos`, `lord-netperm`, `lord-fand` active, 0 failed units | pass |
| `apt update && apt upgrade` (0.8.2 → 0.8.3, VM 120 back at the clean 0.8.2): 31 s, migration 004, `xwayland` installed as a new recommendation, `settings.json` byte-identical, restart, 0 failed units, X display reserved; `apt install --reinstall lordos` runs no migration again. `apt-get upgrade` keeps `lordos` back (new recommended package; noted in the release notes) | pass |
| Smoke checks on the upgraded system: XTerm opens (Xwayland `:0`, `app-lordos-debian-xterm.scope`); the Passwords padlock and the Backups clock centered in the Dock; Settings → Appearance → Classic and back, live; overlay scroll bar visible while scrolling and gone 3 s later; smartmontools installed and smartd forced past its virtualization check: it stays off (`ConditionPathExists=/etc/lordos/smartd-enabled`) | pass |
| Firewall: Chromium playing a video, its row switched off in Monitor → Network: its established sockets went from 10 to 0 within 0.5 s of the click, received bytes stopped; Monitor counts the denials; switching it back on works | pass |
| Remote desktop on the upgraded VM 120 (Settings → Sharing on, "Local network"): login from the LAN (303 + `__Host-` cookie); 3 wrong passwords (1.25 s each) block the address, the 4th connection is cut before TLS; the block notification and the "Temporarily blocked" row in Settings; **Unblock** → login works again; Monitor → Network shows the "Remote desktop" row with the 3 denials | pass |
| VM 117, OVMF: live desktop, About 0.8.3 Verified; install on the disk (en_US, Buenos Aires, 2 GB swap) in under 5 minutes; installed: login screen, `lordos` 0.8.3 and `xwayland` installed, `DISPLAY=:0`, 0 failed units, boot 7.4 s, 4.6 GB used | pass |
| Raspberry Pi 5 (lordos 0.8.0, no repository yet): the 0.8.0 one-time step (key and `lordos.sources`), then `apt-get install lordos` from staging: 0.8.3 in 15 s, migrations 001–004, `xwayland` installed, `sshd -t` clean with root keys kept (migration 002), `lord-server --check-code` verified, `lordos` restarted to the login screen without a reboot; then the source switched to the live repository: `lordos 0.8.3` is the candidate | pass |
| Raspberry Pi 5 image, read-only: the signed manifest (same SHA-256 as the maintainer's), build `20261019.36cf07b4` in `lord-server`, migrations 001–004, `/usr/bin/Xwayland`, the smartd drop-in, the LordOS kernel `6.18.57-lordos-rpi-2712` | pass |

Found in this test:

- `xwayland` was not in the ISO, the Pi image or the package's Recommends, so a new install could
  not open X11 apps; it is now in all three (`tools/iso/build.sh`, `tools/rpi/build-img.sh`,
  `tools/iso/mkdeb.sh`). The Store's update installs only dependencies, so a system updated from
  the Store needs `xwayland` installed once (release notes).
- The Pi image keeps 0.8.2's kernel, built before `CONFIG_INET_DIAG_DESTROY`: on the Pi the
  firewall drops a denied connection's packets but doesn't close its socket (release notes).

## Release test (0.8.2 Beta, October 19)

`lordos-live-0.8.2-amd64.iso` from the `v0.8.2-beta` tag (dcb8293, build `20261019.dcb8293e`),
1 047 648 256 bytes, sha256 `00d52aa1408805a869c383484f3e1ef675e6ffd42da299d63db916e76e1f4e73`, built on
VM 116 with `GPU=1 RELEASE=1` from a tree whose `code-manifest.json` was signed on the maintainer's
machine (`REQUIRE_SIGNED_CODE=1`); `lord-server --check-code`: verified, release build; `make -C server
test`: 23 passed, 0 failed, 5 skipped (the four node suites ran on the maintainer's machine), 0 compiler
warnings. Both `.deb`: lintian 0 errors; both SBOMs validated with `pyspdxtools`. This is the first
version delivered to installed systems as an update, so the upgrade path was tested first.

| Check | Result |
|---|---|
| Store → Updates on VM 120, 0.8.1 installed from the published 0.8.1 ISO (UEFI), `lordos.sources` only (`https://lordos.org/apt`): "LordOS 0.8.2 is available", the whole "What's new" with no overlapping lines | pass |
| Update from the Store (a `file:` copy of the final live tree, then the staging repo with the first 0.8.2 build): migration 003 only, "Restart required" → Restart Now (the sheet with the open apps) → login screen with Crystal Crown → About "Version 0.8.2 · Beta", build `20261019.dcb8293e`, **Verified**; wallpaper `aurora` kept; 0 failed units; `apt install --reinstall lordos` runs no migration again | pass |
| `apt update && apt upgrade` (0.8.1 → 0.8.2): migration 003, `settings.json` byte-identical, restart, code verified | pass |
| `install.sh --deb` 0.8.1 → 0.8.2 and 0.8.0 → 0.8.2 (0.8.0 from its ISO, after `apt install curl`): "valid Ed25519 signature of SHA256SUMS", migrations 001–003, `session.conf` unchanged, settings kept, restart | pass |
| VM 117, OVMF: boot menu, live desktop, About 0.8.2 Verified; install on the disk (en_US, Buenos Aires, 2 GB swap) in about 95 s; installed: login screen with Crystal Crown, new user on **Celestial**, boot 7.5 s, 0 failed units | pass |
| VM 123, SeaBIOS, standard VGA: menu at 1024×768, live desktop (VM restored afterwards) | pass |
| Keys and system prompts: a Wayland test client (`tools/diag/keylag-client`, `server/tests/keyfocus/shellkeys.sh`) got 6 key presses typed into the search with the first 0.8.2 build and **0** with the fix; it gets them again when the search closes | pass |
| Disks offers smartmontools; Monitor → Disks says "No sensor" for the virtual disk; Settings → Displays → Video "Automatic" (virtual GPU: H.264); Mail, Calendar, Contacts and Reminders as `lord-server --app <id>` (seccomp, own scope); Monitor → Network history (1 h) and per-destination switches with Chromium; typing in Chromium; a copy of `/usr/lib/lordos` with one changed byte → `--check-code` FAILED | pass |
| Raspberry Pi 5 image, read-only on the board: 33 checks pass (kernel with BPF LSM, signed manifest, build, migrations 001–003, wallpapers, drivetemp, video extension); `apt-get update` against `https://lordos.org/apt` in temporary lists: `lordos 0.8.2 arm64`, SHA-256 of the released `.deb` | pass |

Found in this test: Store → Discover showed no suggestions on the QEMU VM (`qemu-guest-agent` needs the
`org.qemu.guest_agent.0` virtio port, which these VMs don't have), so that card was not seen here.

## Release test (0.8.1 Beta, October 19)

`lordos-live-0.8.1-amd64.iso` from the `v0.8.1-beta` tag (7cba92d, build `20261019.7cba92d2`),
1 043 156 992 bytes, sha256 `04f388d6d3d252c5c51d0ff4260a553b7e3dfaf904d7c0d04b7122fce21950e4`, built on
VM 116 with `GPU=1`; `make -C server test`: 23 passed, 0 failed, 3 skipped, 0 compiler warnings.
`lordos_0.8.1_amd64.deb` and `_arm64.deb`: lintian 0 errors (the known warnings). Both SBOMs validated
with `pyspdxtools`.

| Check | Result |
|---|---|
| VM 117, OVMF: menu, splash, desktop; About "Version 0.8.1 · Beta", build `20261019.7cba92d2`; `lordos`, `lord-netperm` (11 BPF programs), `lord-fand` active, 0 failed units | pass |
| Crown menu → Restart…: the sheet with its countdown and the open apps, Cancel | pass |
| Settings → Sharing → Remote login (SSH): installs `openssh-server`, port 22 open, host key fingerprint matches; off closes the port | pass |
| Monitor → Processes (Get Info, the Quit/Force Quit sheet, cancelled), Network (Chromium's traffic counted, the map), the Dock's quick actions | pass |
| Chromium typing: no "buggy presentation feedback" lines; audio through the HDA sink with 0 errors; a per-app firewall restriction blocks and unblocks | pass |
| Install on VM 117's disk (OVMF, en_US, Buenos Aires, 2 GB swap) in about 90 s, "Restart" in one click; installed: login, services, 0 failed units, boot 7.3 s, 474 MB used | pass |
| VM 123, SeaBIOS, VMware-compatible display, 2 GB: menu at 1024×768, the timeout boots the kernel, the "no KMS display" notice on the console (0.8.0: GRUB hung) | pass |
| VM 123, SeaBIOS, standard VGA, 2 GB: menu, splash, live desktop | pass |
| Upgrade with apt (VM 120, 0.8.0 from the ISO, `apt-staging`): 0.8.1 in 33 s, migrations 001 and 002, settings and `session.conf` unchanged, restart, `--reinstall` runs no migration again | pass |
| Upgrade with `install.sh` (VM 117, 0.8.0 installed from the 0.8.0 ISO): after adding `apt-staging`, the 0.8.0 Store's Updates lists `lordos 0.8.0 → 0.8.1`; `install.sh --deb` (the tag's file) upgrades in place, migrations 001 and 002, `session.conf` unchanged, settings kept (only window positions and recent apps changed, `schema: 1` added), after the restart About shows 0.8.1 | pass |
| Raspberry Pi 5 image, checked read-only: LordOS kernel `6.18.57-2+lordos` with BPF LSM, BTF and Yama, Bluetooth packages and helper, services enabled, SSH off, the repository and migrations; `apt-get update` against staging on the board in temporary lists lists `lordos 0.8.1 arm64` | pass |

Found in this test: a system installed from the 0.8.0 ISO has no `curl`, so the one-time
`curl -fsSL https://lordos.org/install.sh | sh` step needs `sudo apt update && sudo apt install -y curl`
first (added to the release notes, [UPDATES.md](UPDATES.md) and the FAQ). The 0.8.1 ISO doesn't need
that step: its package carries the repository.

## Release test (0.8.0 Beta, October 18)

`lordos-live-0.8.0-amd64.iso` from the `v0.8.0-beta` tag (46c972a, build `20261018.46c972ac`),
1 041 377 280 bytes, sha256 `e3a370eca1c756888fd0efcc6f02def8cf6d4c99b3618b8ed3f31465074af90c`, built on
VM 116 with `GPU=1` in 14.5 minutes; `make -C server test`: 23 passed, 0 failed, 2 skipped, 0 compiler
warnings. `lordos_0.8.0_amd64.deb` (6.3 MB): lintian 0 errors, 14 warnings (the known ones). SBOM
validated with `pyspdxtools` (spdx-tools 0.8.5). Most checks were made on the build just before it
(f4f266d), which differs only in the build id and `/etc/.updated`; boot, About, services, audio,
network, the greeter restart and the full install were repeated with the tagged ISO.

| Check | Result |
|---|---|
| Boot menu with the LordOS theme ("LordOS 0.8.0 (live)"), splash with its bar, hand-off to the desktop without a black or text frame (recorded at 5 fps on VM 117) | pass |
| About "Version 0.8.0 · Beta", build `20261018.46c972ac`; Settings → General 0.8.0 | pass |
| `lordos`, `lord-netperm` (9 BPF programs, devices and Bluetooth: yes), `lord-fand` active; 0 failed units; `ptrace_scope = 1`; pipewire-pulse module loading off; remote desktop off | pass |
| Network (DHCP from `lord-netd`, ping) and audio (tone through the HDA sink, 0 errors in `pw-top`) | pass |
| Chromium and Firefox ESR open pages with the LordOS frame; Passwords opens as `lord-server --app passwords` (own scope, seccomp, NoNewPrivs) | pass |
| Firewall: Foot launched from the app launcher, "No internet (LAN only)" set in Settings → Privacy while it runs: a connection to the internet gets EPERM (logged by `lord-netperm`), the LAN still works; Monitor's per-app switch blocks it too | pass |
| Domain rules: Settings → Privacy → Network rules by app → Add rule opens the "Block a destination" sheet | pass |
| SIGPIPE: Foot killed with `kill -9` while flooding output; `lord-server` (same pid) and the session survive; shells keep the default SIGPIPE | pass |
| `systemctl restart lordos` twice: exactly one login screen process (the old one is stopped) | pass (fixed in this release) |
| Live boot: 5.4 s kernel + 16.1 s userspace; 666 MB used after login; `ldconfig.service` no longer runs on every live boot | pass |
| Install on VM 120 (OVMF, 24 GB): en / en_US / Buenos Aires / US / 2 GB swap, 81 s; "Restart" in one click | pass |
| Installed: splash, login screen, sign in, `lordos`/`lord-netperm`/`lord-fand` active, 0 failed units, boot 4.3 + 3.0 s, 493 MB used, UEFI, network | pass |
| `install.sh --remote-desktop` on the installed VM 120: port 5673 listening, login page and a login from another machine | pass |

Seen and left for later: the installed system's GRUB prints "Booting `LordOS GNU/Linux`" and
"Loading Linux …" in the theme's text box for about a second (Debian's `10_linux` echoes them).

## Final ISO test (0.7.0 Beta, October 18)

`lordos-live-0.7.0-amd64.iso`, 963 794 944 bytes, sha256
`999afa4009de0a67ba980e982cdeac42c2c9121f4d1fcf945346a6852919474a`, built on VM 116 from `main`
8941033 (new brand and Alma) with `GPU=1`; `make -C server test`: 23 passed, 0 failed, 1 skipped
(bidi data not installed). `lordos_0.7.0_amd64.deb` (6.0 MB): lintian 0 errors. squashfs 843 MB,
uncompressed system 2.5 GB, build 14.5 minutes. Screenshots in `docs/iso-final/`.

The live checks were made on VM 117 (OVMF) with the build just before this one (sha256
`881c24c3…88dd9cfd`), which only lacks `gsettings-desktop-schemas`; the GTK app, both browsers and
the whole installation were repeated with the final ISO.

| Check | Result |
|---|---|
| Boot menu: English default, safe mode, Español, Português, copy to RAM | pass ([grub](iso-final/grub.png), [es](iso-final/live-es-desktop.png)) |
| Live user → desktop (autologin), keyboard follows the entry's language (US / LA) | pass (after fix 1) |
| `lordos`, `lord-netperm`, `lord-fand` active; `lord-fand` enabled | pass ([terminal](iso-final/live-services.png)) |
| `lord-fand` on a VM: "0 fan(s) … profile auto", Cooling says "No controllable fans" calmly | pass |
| Firewall step 2: 7 BPF programs loaded and attached to `lordos.service` and `user@1000.service` | pass |
| Remote desktop off: no `/etc/lordos/remote/config`, port 5673 closed, toggle off in Sharing | pass |
| Chromium 155 and Firefox ESR 153 preinstalled, open pages, LordOS frame | pass |
| GTK 3 app (Mousepad, installed with apt in the live session) with the LordOS titlebar and dark theme | pass (after fix 2) |
| Passwords: separate `lord-server --app passwords` in its own scope, seccomp, NoNewPrivs; create, lock | pass |
| Mail, Monitor (Cooling and Network tabs), Settings (General, Cooling, Sharing), Files, Store (73 097 packages), Terminal, About "0.7.0 · Beta" | pass |
| Audio: 30 s tone through PipeWire (HDA), 0 errors in `pw-top`, data loop real time (FIFO 88) | pass |
| Network: DHCP from `lord-netd`, ping to the internet | pass |
| ❖L lock and unlock with an empty password | pass |
| Install on VM 120 (24 GB, OVMF): en / en_US / Buenos Aires / US / 2 GB swap, ~2 minutes | pass |
| Installed: login screen, sign in, services active, no `live-boot` or `lordos` user, `AUTOLOGIN=` empty, groups, UEFI, network, Chromium, Firefox, audio | pass |

Idle (after a minute without input):

| | Used RAM (`free`) | CPU idle (`vmstat`) | Boot |
|---|---|---|---|
| Live, VM 117 (4 GB, 4 cores) | 465 MB | 99 % | 16.3 s (4.9 kernel + 11.4 userspace) |
| Installed, VM 120 (4 GB, 4 cores) | 487 MB | 99 % | — |

**Fixes made in this test:**

1. **English live session with the Latin American keyboard.** The SDK's default layout is `latam`,
   and `lordos-live-prep` only wrote the language. It now also writes `keyboards` for the live user
   from the boot entry: English → `us`, Español (Argentina) → `latam`, Português → `br`, Français → `fr`.
2. **GTK 3 apps drew light Adwaita.** lord-server writes `gtk-theme` to the GSettings keyfile, but
   without `gsettings-desktop-schemas` GTK 3 can't read it. The ISO installs it and the package
   recommends it.
3. **Package copyright** said the license was undefined; it now carries the MIT text and lists
   Plus Jakarta Sans with the other OFL fonts.

Noted then, fixed for 0.7.0-beta: Notes stored its notes in `~/Notas`, a Spanish folder name that
also appeared in English sessions. It now uses `~/Notes` and moves `~/Notas` there on first run
(`docs/NOTES.md`).

## Tests (VM 117 `lordos-live`, Proxmox)

VM 117 has 4 GB of RAM, 4 cores, q35, `vga: virtio`, an HDA sound card and the ISO as a CD. It also
has a 24 GB `scsi0` disk, left over from an earlier installer test, with an old installation on it.
It boots from the CD first.

- **SeaBIOS:** boots on its own into LordOS; `systemd-analyze` gives 11.8 s (4.3 s kernel and 7.5 s
  userspace). Working:
  - the Terminal;
  - PipeWire, which sees the HDA card: `wpctl status` lists the output and the input, and LordOS as
    a client;
  - Settings, Files and the Store;
  - the network, with LordOS's own DHCP: IP, route, DNS and internet access.
- **OVMF (UEFI)**, with the efidisk without preloaded keys (Secure Boot off): boots on its own into
  LordOS (`/sys/firmware/efi` present) in 12.5 s, with the network and the rest the same as with BIOS.
- **Installation to disk** (24 GB, OVMF): the full assistant in ~3 minutes; afterwards it boots from the disk via **UEFI and SeaBIOS**, logs in on its own with the created user, with network (DHCP), sound (HDA), 2 GB swap, es_AR, America/Argentina/Buenos_Aires and the Latin American keyboard; `sudo` asks for the chosen password; `live-boot` and the `lordos` user are gone.
- **"Restart" when finished** (bug found on VM 120): after installing, the first click did nothing and the second left a black screen without restarting. The cause was the recursive `bind` of `/dev`, `/proc`, `/sys` and `/run` for the chroot: with systemd those mounts are *shared*, so unmounting the target also unmounted the live system's `/run/live/medium`. From then on the live system lost files and the action answered "only from the live system". Now the `bind`s are slaves (`MS_SLAVE`). Also:
  - `install-reboot` launches `systemctl --no-block reboot` from a separate process and doesn't wait. If nothing has ended it after 20 s, it does `sync` + `reboot(2)`;
  - `lordos.service` has `TimeoutStopSec=5`;
  - the button shows "Restarting…".
  Measured on VM 117 after the fix: a single click, shutdown completes and after ~5 s the firmware is already up.
- **Bugs found and fixed along the way:**
  - **Network down:** `live-boot` writes `/etc/network/interfaces` with the interface on DHCP. LordOS
    reads that as "managed by ifupdown" (even though ifupdown isn't there) and didn't touch it, so
    the network stayed down. Now `lordos-live-prep` leaves that file with only `lo` when there's no
    ifupdown. I tried `ip=frommedia`, but Debian's initramfs takes it as an interface name and wastes
    a few seconds looking for it.
  - **No `ping` for the user:** the executable's `cap_net_raw` capability doesn't survive on the live
    system. `ping_group_range` was added.
  - **Menu borders as "?":** `loadfont unicode` was missing from `grub.cfg`.
  - **PipeWire without real time:** `rtkit` was missing.
  - **The service didn't restart:** `systemctl restart lordos` waited for the terminals, which are
    designed to outlive the server. Now it uses `KillMode=process`.
  - **Missing symbols:** some Settings icons (◐ ▣ ◧) came out blank. Now the ISO ships
    `fonts-dejavu-core`.

## Pending

- **Secure Boot:** sign with shim and our own MOK, or with Debian's shim plus a signed grub. Today
  Secure Boot has to be turned off.
- **Switching consoles** (Ctrl+Alt+F2) while LordOS runs (still not possible, see `SESSIONS.md`).
- Optional persistence on the USB stick (live-boot's `persistence`). (The installer to disk is done:
  "Installing to disk" above.)
- **Keyboard:** `lordos-live-prep` sets the live user's layout from the boot entry's language
  (English: US, Español (Argentina): Latin American, Português: Brazilian, Français: French) and it's changed in Settings →
  Keyboard. A selector on first boot is missing.
- **NVIDIA GPUs:** no report yet (`HARDWARE-REPORT.md`, "Untested combinations"); Intel and AMD cards compose on
  the GPU on every machine reported. The ISO ships Mesa and the firmware, and the "safe mode" entry passes
  `LORD_GPU=0`.
- **Network robustness:** `net/state.c` takes `/etc/network/interfaces` as a sign of ifupdown even
  when ifupdown isn't installed. It should also check that `/sbin/ifup` exists. Today the ISO works
  around it in `lordos-live-prep`.
- Audio diagnostic tools (`pactl`) aren't included; `wpctl status` is.
- ~~**Network before the first login**~~ and ~~**folders of the installed user**~~: fixed in M9.
  The network belongs to the system (`lord-netd`, started by `lord-sessiond` at boot; see `NETWORK.md`)
  and the installer creates Desktop, Documents, Downloads, Music, Pictures and Videos in the chosen
  language (in Spanish: Escritorio, Documentos, Descargas, Música, Imágenes, Videos), with
  `~/.config/user-dirs.dirs` (`server/src/users/homedirs.c`, the same list as Settings → Users and
  `lordos-live-prep`). Still to be repeated with a new ISO installed to disk.
- **First mouse movement after unlocking:** on VM 117, the first absolute QMP event after ❖L/Enter
  left the cursor at the top (y≈8). The following ones worked fine. Not investigated.

## For VM-SETUP.md

M8 step (live ISO), on the development VM:

```sh
sudo apt-get install -y --no-install-recommends debootstrap squashfs-tools xorriso grub-pc-bin \
  grub-efi-amd64-bin grub-efi-ia32-bin grub-common mtools dosfstools lintian libssl-dev libsrtp2-dev libusrsctp-dev
```

In Proxmox, VM 117 `lordos-live` is used to test the ISO. It has 4 GB, 4 cores, q35, `vga: virtio`,
`audio0: ich9-intel-hda`, OVMF with an efidisk and the ISO at
`local:iso/lordos-live-<version>-amd64.iso`. For BIOS: `qm set 117 --bios seabios`.
