# Troubleshooting

## "This LordOS component was modified and was not loaded"

LordOS checks its own code (the themes, the login screen, the system apps) against a list signed with
the LordOS key before running it ([SIGNING.md](SIGNING.md), "Verified system code"). This message,
or the recovery screen, means a file in `/usr/lib/lordos` no longer matches: a disk error, an edit by
hand, or tampering. To see which files:

```sh
sudo /usr/lib/lordos/bin/lord-server --check-code
```

To repair it, reinstall the package (your files and settings are not touched):

```sh
sudo apt install --reinstall lordos
```

## What to attach to a bug report

Run this in a terminal (or, if the desktop doesn't start, on a text console with **Ctrl+Alt+F2**; it works on the
live system too):

```sh
lordos-issue
```

It only reads and sends nothing. It saves `~/lordos-issue-<date>.txt` with the LordOS version, the hardware (PCI and
USB devices, CPU, memory, disks, displays, input devices, network, sound (since 0.8.9.6.4 also the sound packages and
the card profile and default devices WirePlumber saved, without Bluetooth entries) and drivers), an integrity check (LordOS's
signed code, each app's signature, changed files, kernel taint and software sources), failed services, firmware
messages, the session's and the shell's logs and the previous session's, the last lines the five most recent apps
printed (`apps/<app>.log`) and Xwayland's log (`xwayland.log`, without its keymap warnings), all from
`/var/log/lordos/users/<you>`, this boot's errors and (since 0.8.9.6.4) how the computer sleeps and the previous boot's
last 40 kernel lines. Addresses, your user and computer names and home paths are
replaced; serial numbers, Wi-Fi names and paired devices are left out. It asks for your password to read the kernel
log and every package file; without it (or with `--no-root`) the report is shorter. `--print` also shows it.
**Read the file before posting it**, since issues are public, and paste it in the issue form's **Logs** box
([CONTRIBUTING.md](../CONTRIBUTING.md)).

Since 0.8.9.6.1 the report has a **Wayland and X11** section, collected as you before the password is
asked: `lordos-testbench --globals` against LordOS's protocol table (offered, missing, older; the globals only some
clients get, such as `xwayland_shell_v1`, say so), the `xwayland` package's version, the variables that choose an
app's backend (`WAYLAND_DISPLAY` and `DISPLAY` only as set or unset; `XDG_SESSION_TYPE`, `GDK_BACKEND`,
`QT_QPA_PLATFORM`, `MOZ_ENABLE_WAYLAND`, `ELECTRON_OZONE_PLATFORM_HINT`, `SDL_VIDEODRIVER`,
`_JAVA_AWT_WM_NONREPARENTING`, a value that isn't a plain word left out) and the programs connected to the Wayland and
X11 sockets (from `ss`, your own processes only: program names, never titles). lord-server has no interface that lists
its windows to a local tool, so the list is of connected programs, not windows.

For a Linux app that misbehaves, run it through the report:

```sh
lordos-issue --app featherpad                # or: lordos-issue --seconds 60 --app firefox --new-window
```

It runs the program as you with `WAYLAND_DEBUG=1` for up to 20 seconds (`--seconds`, at most 300) and saves its last
200 Wayland protocol lines to `~/lordos-wayland-<date>.txt` (0600). Only protocol lines are kept, and in them every text
becomes `<text>` (titles, typed text, file names, error messages, a monitor's name), an app id a short hash, and only
interface names (`wl_registry.global`, `bind`) and clipboard types (`offer`, `receive`, `accept`, `send`) stay. Nothing
raw is written to disk. `lordos-issue --scrub-wayland-debug < log > clean` does the same to a log you made yourself.
Read it before pasting it into the issue.

## Virtual machines

- **VirtualBox's default display (VMSVGA) shows no desktop.** Fixed in 0.8.8 ([#9](https://github.com/lordbasex/LordOS/issues/9)):
  the `vmwgfx` driver it needs is now loaded on VirtualBox too, so VMSVGA, VBoxSVGA and VBoxVGA all reach the desktop,
  with BIOS and with EFI ([ISO.md](ISO.md), "Firmware and displays"). On 0.8.7 or earlier, pick VBoxSVGA in the
  machine's display settings.
- **VirtualBox says `VERR_ALREADY_EXISTS` when importing the OVA.** A folder from an earlier machine with the same name
  is still in `VirtualBox VMs`: removing a machine with "Remove only" keeps its files. Change the machine's name on
  the import screen, or delete that old folder.

## A Linux app doesn't open

LordOS starts the app from its `.desktop` file and writes everything the app prints to its own log,
`/var/log/lordos/users/<you>/apps/<app>.log` (Logs → Apps); an X11 app also starts Xwayland, whose log is
`xwayland.log` there (before 0.8.8.8 both were in `~/.cache/lordos`). When an app closes right after it starts,
its reason is there. To see it live, run the app's command from Terminal (the `Exec=` line of its `.desktop` file, for
example `wordcraft`). Since 0.8.8.7 `lordos-issue` includes the last lines of both logs ([#95](https://github.com/lordbasex/LordOS/issues/95)).

Apps built with winit (egui and Rust apps such as the Craft apps) that pick X11 whenever `DISPLAY` is set can usually be
tried on native Wayland too: for WordCraft, `WORDCRAFT_WAYLAND=1 wordcraft`.

## A Linux app asks for administrator rights

Since 0.8.8, a Linux app that runs `pkexec` (for example a launcher updating itself) gets LordOS's own password prompt,
which names the app and the command; before, it stopped with error 127 ([#4](https://github.com/lordbasex/LordOS/issues/4)).
`/usr/bin/pkexec` is diverted to `lord-pkexec` ([PRIVACY.md](PRIVACY.md), "Authentication for Linux apps"). The prompt
takes a physical keyboard only. Since 0.8.9.6.3 an app started from the launcher that asks polkit over D-Bus (udisks2,
NetworkManager, PackageKit) gets the same prompt, and so does `pkexec --disable-internal-agent` in a terminal, which
before stopped with "No authentication agent found" ([#293](https://github.com/lordbasex/LordOS/issues/293)); a
program started from a terminal that asks polkit over D-Bus still finds no agent. After going
back to a package older than 0.8.8, the diversion leaves a dangling link: remove it with `dpkg-divert --remove` by hand.

## An X11 app run as root doesn't open

Before 0.8.8.8, an X11 app started as root (`pkexec gparted`, `sudo gparted`) stopped with "Authorization required, but no
authorization protocol specified" and "cannot open display: :0" ([#107](https://github.com/lordbasex/LordOS/issues/107)).
Since 0.8.8.8 lord-server gives Xwayland a session cookie (`-auth`, a 0600 file in `$XDG_RUNTIME_DIR`) and sets
`XAUTHORITY` for every app it starts; pkexec and sudo keep `XAUTHORITY`, so root's app connects. The other side: an X11
client without the cookie is now refused, even one of your own user, so a program started outside LordOS (for example
from an SSH session) needs `XAUTHORITY` exported from the desktop session. Restricted Linux apps and isolated apps never
get the cookie ([WAYLAND.md](WAYLAND.md), [PRIVACY.md](PRIVACY.md)).

## A web app misbehaves

Each web app and profile writes its own log, `/var/log/lordos/users/<you>/web/<app>-<profile>.log` (Logs → Web apps;
`web/probe.log` for the Store's "Add from an address"). If lord-web crashes, its stack is written there too. `lordos-issue`
doesn't collect these logs yet: attach the app's log to the report yourself, after reading it. More in
[WEBAPPS.md](WEBAPPS.md).

## Typing feels slow

If keys show up late in one app (for example Chromium) but not in LordOS's own apps (Notes, the
Terminal), check where the time goes before changing anything. `tools/diag/keylag.sh` does it in
about two minutes.

### The 2-minute check

1. Get the script onto the machine (it is not part of the package):

   ```sh
   curl -fsSLO https://raw.githubusercontent.com/lordbasex/LordOS/main/tools/diag/keylag.sh
   ```

2. Run it in the LordOS Terminal: `sh keylag.sh`. It prints:
   - the version;
   - GPU or CPU composition;
   - the virtual machine and its guest tools;
   - how many times Chromium logged `The server has buggy presentation feedback` in this session.

   On LordOS 0.8.0 and the 0.8.1 pre-release ISOs, that Chromium line on the GPU path is the bug
   described below. To confirm it without the trace, reboot and add `lordos.gpu=0` to the kernel
   line for one boot. That forces CPU composition. Then type in Chromium again.

3. On 0.8.1 or later, turn the trace on for one boot. In the boot menu, press `e`, add
   `lordos.inputdebug=1` at the end of the line that starts with `linux`, and press Ctrl+X. On an
   installed system with a hidden menu, hold Shift (BIOS) or press Esc (UEFI) while it starts.
   Log in and run `sh keylag.sh` again. When it asks, click the slow app and type normally for
   30 seconds.

The script then prints p50, p95 and the maximum for each stage, in ms after the kernel's evdev
timestamp:

| Stage | What happened |
|---|---|
| `rx` | `lord-server` read the key |
| `flush` | the key was written to the app's socket (`wl_keyboard.key`) |
| `commit` | the app sent its next frame (its answer: the glyph) |
| `shown` | the page flip with that frame finished |

It also reports the share of key presses that arrived less than 15 ms after the previous one.
Real typing almost never does that. A high share means the keys were held back before the
guest's kernel and then delivered in clumps.

How to read it:

- **`rx` high:** `lord-server`'s main loop is busy. Report it with the output.
- **`commit − flush` high:** the app itself is slow.
- **`shown − commit` high:** frames reach the screen late, a compositor problem. Report it, and use
  `lordos.gpu=0` until it is fixed.
- **Everything under ~40 ms but typing still lags:** the delay is before the guest's kernel, in
  the hypervisor. On VMware, the reported fixes are on the host side (VMware's forums and
  [open-vm-tools#696](https://github.com/vmware/open-vm-tools/issues/696)):
  - turn off "Accelerate 3D graphics";
  - use fewer vCPUs;
  - add `keyboard.vusb.enable = "TRUE"` to the `.vmx`.

  None of them is a guest bug.

### The trace and your privacy

The trace measures time. It is not a key log:

- **What a line holds:** an opaque sequence number, press or release, and the stage times. No key
  code, character or modifier is ever written.
- **Which keys are traced:** only keys handed to a Linux (Wayland) app. Keys for LordOS itself are
  never traced or counted: the theme, its text fields, the Terminal, the Passwords app, the
  keyring and admin prompts, the login and lock screens, isolated LordOS apps and protected
  windows.
- **Who can turn it on:** only `lord-sessiond` (root) passes `LORD_INPUT_DEBUG=1` to user
  sessions, and only when the kernel line has `lordos.inputdebug=1` or the service sets
  `LORD_INPUT_DEBUG=1`. There is no run-time switch, and the login screen never gets it.
- **Where it goes:** its own file, `$XDG_RUNTIME_DIR/lordos-keylag.log`, created with mode 0600 in
  the session's tmpfs and gone at logout. It is never written to the session log.
- **How long it runs:** it stops by itself 120 s after the first traced key, or after 4000 lines.
  Log out and back in for a new one.

The code is in `server/src/keylag.c`.

### The 0.8.1 fix: Linux apps' frames on the GPU path

The VMware report (Fusion, UEFI, 3D on): typing lagged in Chromium but not in Notes, and Chromium
logged `buggy presentation feedback` hundreds of times. Firefox looked frozen.

**Cause.** On the GPU path, a Linux app's new frame only replaces a texture. It is not UI damage,
so `render_frame` skipped every display that had no other damage, and nothing was flipped.

- **What the user saw:** the typed character appeared only when something else on the screen
  changed: the clock, the cursor, an animation.
- **What the apps got:** frame callbacks still went out, but presentation feedback piled up
  waiting for a flip.

The bug was present in 0.8.0 as well (same code). On the CPU path, the window is painted into the
UI and damages it, so that path was never affected.

**Fix** (`server/src/main.c`):

- A Linux app's new content marks every GPU display (`wl_new`), and those displays present it in
  the next frame.
- When a frame is shown by a modeset instead of a page flip, its presentation feedback is sent
  right away.
- When nothing is drawn (screen off, the session away from the monitor), apps still get their
  frame callbacks once a second and their feedback is discarded (`wl_frame_unseen`), so none of
  them stalls.

**Measured** on Proxmox (VM 123, 4 vCPUs, GPU composition with llvmpipe). The harness typed 80
keys into a Chromium text area with `tools/diag/keylag-inject.py` and timed them with the trace.
Times are in ms after the kernel event, p50 / p95:

| Build | Chromium, static page: on screen | Chromium, page animating: on screen | Chromium "buggy presentation feedback" |
|---|---|---|---|
| 0.8.0 (46c972a) | 829 / 1840 | 903 / 1876 | 113 lines |
| main before the fix | 949 / 1866 | 1000 / 1917 | 112 lines |
| main with the fix | **18 / 25** | **28 / 47** | **0** |
| main with the fix, CPU composition | 15 / 21 | 24 / 47 | 0 |

Other results:

- **Firefox with the fix** (GPU path): on screen 31 / 39 ms.
- **The test client** (`tools/diag/keylag-client.c`, a minimal Wayland window that repaints on each
  key), CPU composition: same in 0.8.0 and main. Idle: on screen 2.5 / 6.6 ms in 0.8.0 and
  2.6 / 7.5 ms in main. With Chromium animating: 32 / 47 ms in 0.8.0 and 35 / 59 ms in main.
- **The key path itself:** reading evdev and handing the key to the app (`rx`, `flush`) stayed
  under 1 ms at p50 in every build. Nothing on that path changed between 0.8.0 and 0.8.1.

### The harness (developers)

Everything is in `tools/diag/`:

- **`keylag-inject.py`** (root) creates a uinput keyboard and types at known `CLOCK_MONOTONIC`
  times. `lord-sessiond` lends the new device to the session through inotify.
- **`keylag-client.c`** prints when `wl_keyboard.key` arrived and when its frame was presented.
  Build commands are at the top of the file.
- **`LORD_INPUT_DEBUG=1`** in a drop-in for `lordos.service`
  (`[Service] Environment=LORD_INPUT_DEBUG=1`) turns the trace on in development VMs.
- **`LORD_GPU=1`** in the same drop-in forces GPU composition (llvmpipe) on a display without 3D.

### open-vm-tools

The 0.8.1 ISO keeps `open-vm-tools`, which installs only on VMware
(`ConditionVirtualization=vmware`). It runs `vmtoolsd` with these plugins:

- power operations, guest info, time sync (only if the host enables it), backup quiescing and
  `deployPkg`;
- `resolutionKMS`, which only acts when the host asks for a new display layout.

None of these is on the input path. The kernel's VMMouse driver handles the absolute pointer by
itself, and `vmtoolsd` does not touch it. No upstream report ties `open-vm-tools` to keyboard
lag: [open-vm-tools#696](https://github.com/vmware/open-vm-tools/issues/696) was closed as a
VMware Workstation bug. The VMware report above was the GPU presentation bug, and it reproduced
on Proxmox, where `open-vm-tools` is inactive.

## Hardware

What has been run and what was found, machine by machine, is in [HARDWARE-REPORT.md](HARDWARE-REPORT.md) (22
machines). Known workarounds from it: Intel HD 620 hard lockups soon after login with `firmware-intel-graphics` →
boot with `i915.enable_dc=0` (#42); Cherry Trail tablets' sound needs the audio driver installed by hand (#137, #60;
`firmware-intel-sound`, on the images from 0.8.9.6.4);
a Wi-Fi card blocked by the laptop's wireless key is turned on with that key, not Settings (#106).

## No sound

Since 0.8.9.6.4 (in development), **Settings → Sound → Sound cards** shows each built-in or USB card's mode and
lets you change it (docs/SOUND.md, "Sound cards and their modes").

- **The card reads "Pro Audio" or "Off".** Choose "Analog stereo + microphone" (speakers and headphone jack) or the
  HDMI output your display is on. LordOS does this once by itself for a card it finds on Pro Audio (an output-only
  mode first) and says so in a notice with Undo (#332); a card that is off stays off until you choose a mode.
- **Sound goes to the wrong output.** Choose the output under **Output**; with more than one port (Speakers,
  Headphones), choose it in **Port**. On some laptops and Chromebooks the headphone jack always reads as plugged, so
  the card stays on Headphones until Speakers is chosen there (#345).
- **A Bluetooth headset plays badly or not at all.** It is in headset mode: choose it again under Output, which
  gives it its high fidelity mode (#78). If it never offers it, the headset didn't connect A2DP: remove it in
  Settings → Bluetooth and pair it again.
- **No card at all** (`cat /proc/asound/cards` is empty or lists only HDMI): Intel laptops need DSP firmware.
  `sudo apt install firmware-sof-signed firmware-intel-sound alsa-ucm-conf`, then restart. The images carry
  `firmware-sof-signed`; `firmware-intel-sound` (Bay Trail and Cherry Trail, such as the tablets of #137 and the
  Chromebooks of #345) is on the images from 0.8.9.6.4 and recommended by the `lordos` package.

For a report, `lordos-issue` lists the cards, those packages and the profile and default output WirePlumber saved.
These help too (the first needs `sudo apt install pulseaudio-utils`):

```sh
pactl list cards            # each card's profiles, the active one, and its ports
wpctl status                # outputs, inputs and the default ones
journalctl --user -u wireplumber -u pipewire -b --no-pager | tail -n 80
sudo dmesg | grep -i -E 'sof|sst|max98090|byt|snd_|firmware'
```

## The screen stays dark after it turned itself off

After the time set by "Turn display off when inactive" in Settings, the displays are turned off, and any key, click or pointer
movement turns them on again. If nothing does:

- **Is the computer alive?** Press Caps Lock: if its light still toggles, or the computer answers `ping`/`ssh`,
  the system runs and only the picture is missing. Until 0.8.9.6.3 a page flip the graphics driver never completed
  while the displays were off was never recovered after the wake, which left exactly that (#329); since 0.8.9.6.4
  (in development) lord-server drops that flip 0.3 s after the displays are back and draws again with a full
  modeset, and `/var/log/lordos/users/<you>/compositor.log` says `watchdog: … the flip is dropped`.
- **Nothing answers** (no Caps Lock light, no network): the kernel hung, outside LordOS. Known on Intel HD/UHD 620
  laptops with the display firmware loaded (#42): boot with `i915.enable_dc=0` (at the boot menu press `e`, add it to
  the line that starts with `linux`, then F10). Laptops with a second NVIDIA card on NVIDIA's own driver are not
  tested for sleep (docs/NVIDIA-PLAN.md).

For a report, after restarting: `lordos-issue` (it now includes the previous boot's last kernel lines and how the
computer sleeps), plus `sudo journalctl -k -b -1 --no-pager | tail -n 200` and
`/var/log/lordos/users/<you>/compositor.log.prev`.

## Known issues in 0.8.5

From the release notes (`CHANGELOG.md`, 0.8.5-beta, "Known issues and limitations"):

- **A black rectangle between the boot menu and the splash (legacy BIOS).** When the menu's 5 s run out
  (or Enter is pressed) GRUB loads the kernel and the initrd from the disc and shows its terminal area,
  painted black, until the kernel starts: a few seconds on BIOS, barely visible on UEFI. Harmless; 0.8.4's
  ISO does the same.
- **Remote desktop: black corners on a window being dragged.** Only in the frames sent to the browser;
  the monitor shows them right. Being looked at ([REMOTE.md](REMOTE.md)).
- **llama.cpp on a GPU** is not tested on real hardware yet; without a Vulkan device it runs on the CPU.
- **Searching "displays"** lists the Help article on touchpads and touch screens before Settings →
  Displays; **Settings → Displays** cuts the name of a small display in the arrangement without an
  ellipsis.
- **A cloud account signed in with a password and a device code may ask for the code again after a logout or
  restart** (0.8.8.7 and later; rclone's issues 9658 and 9966; `CLOUD.md`).
- **Steam** (0.8.8.9) is in Store → Commercial and Store → Games:
  its page enables 32-bit (i386) packages first and then installs it with its 32-bit libraries
  ([PACKAGES.md](PACKAGES.md), "Multiarch"). It has been tried on one LordOS system so far, the maintainer's PC with an
  AMD Radeon RX 580, where Lost Ark, a Windows game, runs through Proton. On its first start Valve's
  `steamdeps` may open a terminal asking to update apt's lists (LordOS's engine doesn't use apt's cache); Steam starts
  anyway when that is closed. A Steam installed by hand with apt before this keeps working: its i386 packages are now
  upgraded with their amd64 pairs.
