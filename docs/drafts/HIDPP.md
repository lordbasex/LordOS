# HID++ for Logitech devices (phase 2, design only)

Status: **draft, not approved, no code.** Phase 1 (0.8.8.6, in development) gives a keyboard's and a mouse's special
keys and buttons a default action and lets the person change it per device, from evdev alone
([SHORTCUTS.md](../SHORTCUTS.md#special-keys-and-buttons)). What evdev cannot show needs Logitech's own protocol,
HID++ 2.0, spoken over `/dev/hidrawN`. Doing that means a new sandboxed helper and a new device access, which
**need the maintainer's approval in AGENTS.md** before any code is written, like every other exception there.

## What it would add

| Feature | HID++ 2.0 feature (page) | What the person sees |
|---|---|---|
| Battery | `UNIFIED_BATTERY` 0x1004 (or `BATTERY_STATUS` 0x1000, `BATTERY_VOLTAGE` 0x1001) | level and charging in Settings → Devices, Bluetooth and the menu bar; a low-battery notification |
| DPI | `ADJUSTABLE_DPI` 0x2201 | a pointer resolution slider per mouse (on top of Mouse speed) |
| SmartShift | `SMART_SHIFT` 0x2110 / `SMART_SHIFT_ENHANCED` 0x2111 | ratchet / free spin, the threshold, the wheel-mode button's action |
| Gesture button and the other buttons | `REPROG_CONTROLS_V4` 0x1b04 (divert a control, then read its events and, for the gesture button, the raw XY while it is held) | the gesture button as a key LordOS can assign (and press-and-move gestures: desktops, Overview, Mission-like views) |
| Thumb wheel modes | `THUMB_WHEEL` 0x2150 | diverting it (zoom, volume, switch tabs) instead of horizontal scrolling; its resolution and direction |
| Hi-res wheel | `HIRES_WHEEL` 0x2121 | already handled by the kernel (`REL_WHEEL_HI_RES`); only its "invert" and resolution bits |
| Easy-Switch | `CHANGE_HOST` 0x1814, `HOSTS_INFO` 0x1815 | which host each of 1, 2, 3 is, and a "switch to host N" action |
| Keyboard F-row | `FN_INVERSION` 0x40a0/0x40a2/0x40a3, `K375S_FN_INVERSION` 0x40a3 | "use F1–F12 as standard function keys" |
| Backlight | `BACKLIGHT2` 0x1982 | the MX Keys' light level and its auto-dim (today evdev only sees the up/down keys) |
| Names, firmware | `DEVICE_NAME` 0x0005, `DEVICE_FW_VERSION` 0x0003 | the model name even on a receiver, and its firmware version |

Out of scope: firmware updates (DFU, 0x00d0), pairing new devices to a Bolt/Unifying receiver (a receiver register
write; it can pair a keyboard someone else controls), and any on-device macro or profile storage.

## Shape

- **`lord-hidpp`**, a new helper under `server/src/hidpp/`, built like `lord-vault`: spawned by `lord-server` with a
  fixed path (`<lord-server dir>/lord-hidpp`), no arguments, minimal environment, a control channel on fd 3, and
  `sandbox_apply_helper()` before it reads any byte from a device. It **receives fds, never paths**: lord-server
  opens the `/dev/hidrawN` of a device it already knows (same physical device as an `InputDevice`, matched through
  `/sys/class/hidraw/hidrawN/device` → the HID id `0003:046D:C548`/`0005:046D:B035`) and passes the fd over the
  channel. No `socket`, `connect`, `bind`, `exec`, `clone` or generic `ioctl` in its filter: only `read`, `write`,
  `poll` and the two `HIDIOCGRAWINFO`/`HIDIOCGRAWNAME` ioctls if needed (they can also be done by lord-server before
  passing the fd). No libraries beyond libc: the protocol is short fixed-size reports (7, 20 or 64 bytes) and we parse
  them ourselves, with a fuzz target like `remote-fuzz` and a case for every parser bug.
- **What it accepts from lord-server** is a closed set of messages, each validated in the helper: list the features
  of device index N; read battery; read/set DPI (from the device's own list); read/set SmartShift; divert/undivert a
  control id the device listed; read/set thumb-wheel mode; read host info; change host. Nothing generic: no "send
  these bytes", so a compromised session cannot reflash or re-pair a device through it.
- **What it gives back:** parsed values and events (a diverted control pressed or released, gesture XY deltas,
  battery changed). lord-server turns diverted buttons into the same per-device key path as phase 1
  (`keygrab_claimed`, `js_button_key`), so Settings → Devices and the actions stay as they are; the profile file gains
  the HID++ control ids of each model as data.
- **JS API:** `lord.input.hidpp.*` in the session only (`js_input.c`; absent in an isolated app's process, like
  `lord.wayland`), every call checked in C. Settings shows the extra rows only when the helper answered for that
  device.

## Threat model

- **A malicious or broken device** sends crafted reports: the parser runs in the sandboxed helper, with no files,
  network or exec; a crash loses battery and DPI readings, nothing else, and lord-server restarts it with backoff.
- **A compromised session JS** (or a theme bug) tries to abuse the device: it can only use the closed messages above;
  writes are limited to settings a person can also change on the device itself (DPI, wheel mode, host). Changing
  host disconnects the keyboard from this computer: Settings asks first, and it is never bound to a key by default.
- **Another local user or process** must not reach the device: the hidraw node stays root-owned; only lord-server
  (the session user's process) gets it, through `uaccess` on the seat (below), and only for vendor 046d devices it
  already holds as input devices.
- **Keylogging through hidraw:** a keyboard's hidraw node carries its key reports too. The helper reads only HID++
  report ids (0x10 short, 0x11 long, 0x12 very long) and drops everything else unread; lord-server never exposes raw
  reports to JS. Still, opening a keyboard's hidraw at all is the risk the maintainer has to weigh.
- **Firewall and privacy:** lord-netperm already reads the hidraw major (`/proc/devices`) to deny hidraw to restricted
  apps; that stays as it is. The FIDO2 path (`lord-vault`, `usb` permission) is unrelated and keeps its own rules.

## Permissions it would need

- A udev rule shipped by the package, e.g. `/usr/lib/udev/rules.d/70-lordos-hidpp.rules`:
  `KERNEL=="hidraw*", SUBSYSTEM=="hidraw", ATTRS{idVendor}=="046d", TAG+="uaccess"` (Bluetooth devices have no
  `idVendor` on the USB parent: match `KERNELS=="0005:046D:*"` on the HID parent instead). `uaccess` gives the active
  seat's user an ACL, which lord-sessiond already relies on for input devices, and removes it on a user switch.
  Alternative without a udev rule: lord-sessiond (root) opens the node and passes the fd like it passes evdev fds
  (`RP_INPUT_ADD`), restricted to 046d devices that are also input devices of the seat; this is the narrower option
  and avoids a new ACL.
- No new root action in `admin.c`, no new capability for lord-server, no network.
- A Debian package change: only the udev rule (or nothing, with the lord-sessiond option), recorded in
  `docs/VM-SETUP.md` when tried.

## Before writing code

1. Maintainer approval of the helper, its syscalls and the hidraw access, added to AGENTS.md's exceptions.
2. Device fixtures: HID++ report captures from the MX Keys (046d:408a) and MX Master 3 (046d:4082) through the
   receiver, and an MX Master 3S over Bluetooth, for the parser tests (no device needed to run them).
3. Check with the kernel's `hid-logitech-hidpp`: it already talks HID++ to these devices (battery to
   `power_supply`, hi-res wheel). Battery may be readable from `/sys/class/power_supply/hidpp_battery_*` with **no**
   hidraw at all: do that first (it is read-only sysfs, the same kind of read Settings already does for batteries).
