# Settings: Displays, Bluetooth, Energy, Cooling, Notifications, Date & Time, Default Apps

Eight Settings pages laid out like the system settings of popular desktop systems, with the hardware side in
`server/src/hw/` (C, libc only) and the session side in `sdk/hardware.jsx`, `sdk/defaults.js` and
`sdk/notify.js`. Tested on VM 118 (`lordos-notes`) with `lord-sessiond`, virtio-gpu and a virtual
Bluetooth controller (`btvirt`). Screenshots: `docs/settings-*.png`.

Screenshots, dark and light: Displays (`settings-displays-dark.png`, `-light.png`), Bluetooth
(`settings-bluetooth-*`), Energy (`settings-power-*`), Notifications (`settings-notifications-*`,
plus `settings-notifications-app-light.png`), Date & Time (`settings-date-time-*`), Default Apps
(`settings-default-apps-*`); the revert countdown in both modes (`settings-displays-revert.png`,
`settings-displays-revert-light.png`), 200 % before sharp HiDPI (`settings-displays-200-percent.png`; now see `DISPLAYS.md`), rotation, Night Light,
pairing, Sound with a Bluetooth headset, a Linux app's notification and Files' "Open With".

| Page | Sidebar group | Code |
|---|---|---|
| Appearance (0.8.9.6.3) | with Wallpaper, Desktop & Dock | `apps/settings/Appearance.jsx` (the gallery: the hero, search and filters, Install from a File's panel, categories as stacks, a category's grid, each style's page with General, Windows, "<Style> Options" and About; every former Appearance setting is in those tabs), `sdk/themecatalog.js` (merge with the verified catalog, actions, categories, Automatic mode), `sdk/automode.js` (`settings.modeAuto`), `server/src/ui/themecat.c` and `server/src/fetch/tcsvc.c` (the catalog checked in C); see `THEMES-GUIDE.md` §7 and `design/THEMES-CATALOG.md` |
| Displays | with Appearance, Wallpaper, Desktop & Dock | `apps/settings/Displays.jsx`, `hw/display.c`, `hw/edid.c`, `hw/modes.c`, `hw/night.c`, `kms.c` |
| Bluetooth | with Network and Sound | `apps/settings/Bluetooth.jsx`, `hw/bt.c`, `hw/sysbus.c` |
| Notifications | with Sound | `apps/settings/Notifications.jsx`, `sdk/notify.js`, `hw/notifyd.c` |
| Date & Time | with Language & Region | `apps/settings/DateTime.jsx`, `hw/hw.c` (timedated) |
| Wallpaper → Your pictures (0.8.8) | with Appearance, Desktop & Dock | `apps/settings/index.jsx` (`Wallpapers`; a PNG or JPEG of your own for the desktop or the login screen, picked with the system file dialog), `sdk/settings.js` (`addWallpaperImage`, `removeWallpaperImage`); see `WALLPAPERS.md` |
| Desktop & Dock → Desktops (0.8.8) | with Appearance, Wallpaper | `apps/settings/Desktops.jsx` (`DesktopsSection`, in `Dock.jsx`): number of desktops, the Ctrl arrows switch (Flow and themes that declare `desktopArrows`, such as Workspaces; off by default since 0.8.9.1, #201), the four finger swipe and each desktop's name (0.8.8.3); see `DESKTOPS.md` |
| Desktop & Dock → Menu Bar / Taskbar and Control Center (0.8.8.6, issue #58) | with Appearance, Wallpaper | `apps/settings/Dock.jsx` (`MenuBarSection`, `ControlCenterSection`), `sdk/menubarmodel.js` (`settings.menuBar`; everything on unless turned off, so no migration): Flow's "Show the menu bar on every display" and Classic's "Show the taskbar on every display" (one key, `settings.menuBarAllDisplays`, absent = on since 0.8.8.6; the same switch as Displays → "Show menu bar on all displays"), Cleaner's item (its own `cleaner.menuItem`), the keyboard layout, the on-screen keyboard's item, the notifications bell and the clock panel's calendar in both themes, and (GitHub #288, 0.8.9.6.3) the clipboard history's icon (`menuBar.clipboard`, the one item OFF until turned on; the same switch is in Settings → Clipboard; `sdk/clipstatus.jsx`); in Flow only, "Hide the menu bar when a window is maximized" (`menuBar.hide`, a mode: `never`, the default, or `maximized`: a maximized window takes the bar's strip and the bar comes back at the top edge; nothing else moves; `sdk/menubarmodel.js` `barHideMode`, `sdk/barreveal.js`, [DOCK.md](DOCK.md#the-menu-bar-over-a-maximized-window)); Flow's Control Center tiles (processor and memory, network and VPN, Wi-Fi, Bluetooth; since issue #114 also Do Not Disturb, Night Light, the brightness slider and Log Out, all on by default: no migration). The volume's output list is `sdk/soundoutputs.js`; Wallpaper → Thumbnail size is `settings.wallpaperThumbs` |
| Desktop & Dock → Menu Bar: Bar opacity, more items to hide, Order of the items; Dock: minimized windows in their own section (0.8.10, GitHub #313, #311, #314); Minimize on click (since 0.8.10.3, GitHub #427) | with Appearance, Wallpaper | `apps/settings/Dock.jsx` (`BarLookSection`, `BarOrderSection`, `DockSections`), `sdk/menubarmodel.js` (`settings.menuBar.opacity`, `.solidCovered`, `.text`, `.order`, `.search`, `.battery`, `.network`; `barSurface`, `barOrder`, `BAR_PROTECTED`), `sdk/dockmodel.js` (`settings.dockMinimized`, `minimizedSection`; `settings.dockClickMinimize`, `dockClickAction`, used by `sdk/dock.js` `dockActivate`). All optional: the defaults are the bar and the Dock as they were. The privacy indicators, the Control Center and the clock are never hidden or moved |
| Appearance → a style's page: Accent color "+" (a colour of one's own), Widgets color (General) and Accent border on the active window (Windows) (0.8.10.3, GitHub #481) | with Appearance | `apps/settings/Appearance.jsx` (`AccentRows`, `WidgetColorRow`), `apps/settings/WindowPrefs.jsx` (`FocusBorderRows`), `sdk/colorgrid.jsx` (`ColorGridPicker`), `sdk/stylecolorsmodel.js` (`settings.accentCustom`, `settings.focusBorder`, `settings.widgetColor`, a widget's `opts.color`). Each one only for a style whose theme.json "supports" lists `accentCustom`, `focusBorder` or `widgetColor` (Flow, Classic); all off by default, new keys, no migration |
| Desktop & Dock → Title bars (0.8.8.7, issue #58) | with Appearance, Wallpaper | `apps/settings/Dock.jsx` (`WindowsSection`), `sdk/windowbuttons.js` (`settings.windowButtons`: `auto`, `left`, `right`; a new key with `auto` the old behavior, so no migration): the side of the close, minimize and maximize buttons in both themes' frames (`useWindowButtons` in `sdk/windowshell.jsx`), Cleaner's own frame and the `button-layout` Linux apps read |
| Appearance → Window options (since 0.8.9.5, #151, #219) | with Desktop & Dock | `apps/settings/WindowPrefs.jsx` (`WindowPrefs`, in `index.jsx`'s Appearance): **Window buttons** Small (0.8.10) / Normal / Large / Extra large with a preview of the four sizes side by side and each one's height in pixels (`settings.windowButtonSize`, `sdk/windowbuttons.js`), (0.8.10) **Title bar height**, a − / + row in pixels with **Default** for the style in use (`settings.titleBarHeightByTheme[<theme id>]`, `titleBarRange` / `titleBarHeight`: the button size picks the buttons and the default height, this row sets the height alone, held to the size's range), **Move and resize with** Off / ❖ + drag / Alt + drag (`settings.windowDragModifier`, `sdk/moddrag.js`, lord-server's `main.c`) **Show tiling options in the window menu** (`settings.windowMenuTiling`, `sdk/windowmenu.js`) and (0.8.10) **Tiling menu on the maximize button** (`settings.windowMaximizeMenu`, on by default, `sdk/maximizemenu.jsx`); new keys whose defaults are today's behavior (Normal, Default height, Off, shown, on), so no migration (an older LordOS reads `windowButtonSize: "small"` as Normal); see `WINDOWS.md`, "Settings → Appearance → Window options" |
| Keyboard → App switcher (0.8.8) | with Language & Region, Date & Time | `apps/settings/Switcher.jsx`: the keys, which apps show, size and look; see `SHORTCUTS.md` |
| Mouse & Trackpad (0.8.8: always shown) | with Keyboard | `apps/settings/Trackpad.jsx`: since 0.8.8.4 one section per device: Pointer (size), Mouse (speed, natural scrolling, primary button) and Trackpad (its rows apply when there is one); see `TRACKPAD.md` |
| Default Apps | with Keyboard and Mouse & Trackpad | `apps/settings/DefaultApps.jsx`, `sdk/defaults.js`, `hw/defaults.c`, `hw/mimeapps.c` |
| Energy (Battery) | with Privacy | `apps/settings/Power.jsx`, `hw/power.c`, `hw/ppd.c` |
| Cooling | after Energy | `apps/settings/Cooling.jsx`, `sdk/cooling.jsx`, `ui/js_fan.c` → `lord-fand` (`server/src/fan/`); see `FANS.md` |
| Board firmware | after Cooling, only on a Raspberry Pi 5 (BCM2712: Pi 5, Pi 500, CM5) | `apps/settings/Firmware.jsx`, `hw/hw_admin.c` (`rpi-eeprom-status`, `rpi-eeprom-update`) |

Shared pieces: `apps/settings/ui.jsx` (a row with a hint, a pop-up button, the page header) on top of
the SDK's `GroupBox` (`docs/DESIGN.md`). All text goes through `t()` in the `prefs` namespace
(`assets/locales/<lang>/prefs.json`, in all 35 languages); `node tools/i18n-check.mjs` passes with every language complete. Pages use
`textAlign: 'start'` and leading/trailing layout, so they mirror in Arabic and Hebrew; sliders and
the time fields keep `direction: 'ltr'`.

## How it fits together

```
 apps/settings/*.jsx ── sdk/hardware.jsx (stores, Night Light timer, idle, system dialogs)
        │                    ▲ __lordHw(kind, data): "display" "idle" "power" "bt" "bt-prompt"
        ▼                    │  "bt-result" "ppd" "ppd-result" "timedate" "notify" "notify-close"
 lord.display / power / bt / mime / timedate / notifyd   (server/src/ui/js_hw.c, validated)
        │
        ▼
 server/src/hw/   display.c ─ kms.c (modeset, gamma LUT, DPMS)        uevent.c (netlink: drm,
                  bt.c, ppd.c ─ sysbus.c ─ vault/dbus.c (system bus)     power_supply, backlight)
                  notifyd.c ─ vault/dbus.c (session bus)              power.c (sysfs)
                  defaults.c, mimeapps.c (~/.config/mimeapps.list)
        │
        ▼  root work: closed admin actions (hw/hw_admin.c)
 admin.c ─ display-brightness, power-profile, power-suspend, power-buttons, time-ntp, memory-guard, time-set,
           bt-unblock, rpi-case, video-optimize, browser-restore, hw-firmware-missing (the Store's suggestions,
           read-only), hw-memory-modules (System Information, read-only),
           rpi-eeprom-status (read-only), rpi-eeprom-update, boot-test, boot-test-cancel (LordBench's
           boot time test, docs/BENCHMARK.md)

 Cooling: lord.fan (ui/js_fan.c) ── /run/lordos/fand.sock ── lord-fand (root service, src/fan)
```

Nothing polls. Hotplugged displays, batteries and chargers arrive as kernel uevents (one
`NETLINK_KOBJECT_UEVENT` socket in the main loop), Bluetooth and power profiles as D-Bus signals,
idle deadlines go into the main loop's poll timeout, and the Night Light schedule is a JavaScript
timer that sleeps until the next change (30 s steps only during the 30-minute fade).

## Displays

![Displays](settings-displays-dark.png)

- **Outputs and modes.** `kms_outputs()` reads every connector with its modes and EDID blob.
  `hw/edid.c` parses the base block (vendor, product, serial, name descriptor, size, native
  timing) and `hw/modes.c` computes exact refresh rates (`clock·1000/(htotal·vtotal)`, interlace
  and double-scan aware), the list of resolutions (largest first, highest rate per size) and the
  best mode for a size and rate (progressive before interlaced; ties go to the preferred mode).
- **Applying.** `lord.display.apply(conn, w, h, mHz, rotation, scale)` changes that display's live
  configuration and `main.c` applies the whole display plan between frames (never with a page flip
  pending): the GPU path stops, heads are modeset, opened or closed (`outputs_apply`, see
  `DISPLAYS.md`), the session takes the new logical space (work areas, windows and Wayland outputs
  follow) and the GPU starts again. If the driver refuses a mode, the previous configuration is
  restored. A 7th argument turns the display off (`true`) or on again (`false`) instead, and the mode is ignored (#406,
  `DISPLAYS.md`, "Displays come and go").
- **"Keep these display settings?"** The system draws the dialog (`DisplayConfirm`, mounted by
  `startShell`, so it works even if Settings is closed) and goes back to the previous mode after
  15 seconds without an answer, as popular desktop systems do.

  ![Keep these display settings](settings-displays-revert.png)
  ![The same in light mode](settings-displays-revert-light.png)
- **Saved per display.** "Keep" writes `~/.config/lordos/displays.json`:

  ```json
  { "main": "RHT-1234-QEMU_Monitor", "mirror": false, "captureAll": false,
    "displays": {
      "RHT-1234-QEMU_Monitor": { "w": 1280, "h": 800, "refresh": 74994, "rotation": 0, "scale": 100, "x": 0, "y": 0 },
      "RHT-1234-QEMU_Monitor@Virtual-2": { "w": 2560, "h": 1600, "refresh": 74999, "rotation": 0, "scale": 150, "x": 1280, "y": 0 } } }
  ```

  The key is the EDID identity (`vendor-product-serial`, or the name when there is no serial); two
  connected monitors with the same identity get the connector appended. `scale` is in percent (0 =
  follow the recommended one; files with 1 or 2 are read as 100 and 200 %); `x`, `y` place the display
  relative to the main one. `kms.c` asks `display_pick()` (registered with `kms_set_picker`) every
  time `lord-sessiond` lends the monitor to the session, so the main display's saved mode is used
  from the first frame; the other displays open right after. The greeter (and a display with nothing saved) uses the
  display's native mode (`mode_native`, `server/src/hw/modes.c`): the EDID's preferred mode, unless its shape is more
  than 8 % off the panel's physical one (the EDID size in mm, both sides at least 10 cm) and a progressive mode within
  3 % of that shape exists; then the largest such mode. A 34" 3440 × 1440 ultrawide whose EDID prefers 3840 × 2160
  opens at 3440 × 1440 instead of being stretched to 16:9 (GitHub #173). Settings → Displays names that mode "native".
  The login screen draws its picture once per display, each covering its own display (`themes/greeter`).
- **Main display.** "Use as Main Display" moves the Dock (and the menu bar, when it is not on every display) to another display (no
  modeset; the arrangement stays). A plugged display is added and an unplugged one removed (DRM
  uevent → `display_hotplug()` → resync); its windows go to the main display.
- **Rotation (90°, 180°, 270°)**, per display. Done by software: the display's frame is composed
  upright and copied rotated into the card's buffer, only the damaged rectangles. The cursor is
  composited apart so the frame stays clean. Tablets and touch screens report physical positions,
  which are mapped back (`display_unrotate_point`) when there is one display; a touchscreen
  (`tp/tp.c`, `tp_set_rotation`) follows the built-in panel's rotation, or the only display's, and
  takes a new one between touches. A rotated display turns the GPU path off.
- **Rotate automatically** (issue #60), shown only for the built-in panel (eDP, LVDS, DSI) when
  there is an accelerometer. `hw/accel.c` finds the screen's IIO accelerometer in sysfs
  (`/sys/bus/iio/devices/iio:deviceN/in_accel_{x,y,z}_raw`, its scale and offset; no library),
  applies the mount matrix (udev's `ACCEL_MOUNT_MATRIX` from the systemd hwdb first, then the
  driver's `in_mount_matrix`) and skips a sensor in a convertible's keyboard base
  (`ACCEL_LOCATION=base`, label `accel-base`). A small thread reads it every 0.4 s, only while the
  option is on, the session is on the monitor and the screen is lit. An edge counts as up past 35°
  of tilt and stays up until it falls under 20° (lying flat or on a corner changes nothing); a new
  orientation must hold 0.9 s, and readings far from 1 g (shaking) are ignored. The orientation is
  added to the rotation chosen in the menu (which says where "up" is when the device is held
  normally), without the "Keep these display settings?" countdown, and is never saved. The switch is
  saved at once as `"autoRotate"` in `displays.json`; unset, it is on when the SMBIOS chassis type
  is a tablet, convertible or detachable (30, 31, 32). `lord.display.setAutoRotate(on)`;
  `lord.display.list()` has `accelerometer`, `autoRotate` and, per output, `rotation` (the chosen
  one) and `autoRotation` (what the accelerometer adds). `build/accel-test --live` prints what the
  machine's sensor reads and the rotation it gives.

  ![Rotated 90°](settings-displays-rotated.png)
- **Scale** (100, 125, 150, 175, 200 %), per display, sharp: the UI is laid out in logical px and
  rasterized at the display's resolution (text, vectors, images, the Terminal, the cursor). The
  menu marks the **recommended** one, from the EDID size (about 110 logical px per inch, never
  less than 1024×600 logical). Linux apps get the exact scale through fractional-scale-v1 (GTK 4,
  Qt 6, Chromium render at it) and legacy ones `wl_output.scale`. See `DISPLAYS.md`.

  ![100 % and 150 % side by side](displays-150.png)
- **Brightness.** Read from `/sys/class/backlight` (anyone can), written through the closed admin
  action `display-brightness <name> <value>`: the name must be a real backlight under `/sys/devices`
  and the value within `0..max_brightness`. External monitors (DDC/CI) and virtual machines have
  none; the row says so. Untested on hardware (the VM has no backlight). A keyboard's brightness keys
  go the same way (`sdk/hwkeys.js`), and so does the brightness slider in Flow's Control Center and
  Classic's Quick Settings (issue #114, `useBacklight`/`setBacklight`: at most one request per 120 ms, the last
  position; shown only when there is a backlight), and its light keys through `keyboard-light <name> <value>`
  (`*::kbd_backlight` LEDs); neither has run on hardware.
- **Night Light.** A color temperature from 6500 K (off) down to 1900 K, from a blackbody fit
  (`night_temp_rgb`) normalized so that 6500 K is neutral. It goes into the CRTC's gamma LUT
  (`DRM_IOCTL_MODE_SETGAMMA`) when the card has one: free, and the cursor and direct scanout are
  tinted too. Without a LUT (virtio-gpu, some ARM boards) a 3×256 table is applied by software to
  each damaged rectangle while copying the frame, and the page says so; the cursor is not tinted
  then, and the GPU path is not tinted (pending: a multiply pass in `gpu.c`).

  ![Night Light applied](settings-night-light.png)

  Schedule: off, **sunset to sunrise** or **custom hours**, with a 30-minute fade, plus "Turn on
  now" (until the end of tonight's schedule, or 07:00). Sunrise and sunset come from the Almanac
  for Computers algorithm (`night_sun_times`, within ±4 min of NOAA in the tests) at the
  coordinates of the **chosen time zone** in `/usr/share/zoneinfo/zone1970.tab`. The location is
  never looked up on the network.
- **Video in the browser.** "Optimize video for this computer" (Automatic, Always, Never) and
  "Lower quality automatically when video stutters": when the hardware can't decode VP9 or AV1,
  the browsers are asked for H.264 (`Video.jsx`, `sdk/video.js`, the closed admin action
  `video-optimize`). See [VIDEO.md](VIDEO.md).
- **Multiple displays** (`DISPLAYS.md`): extend or mirror, the arrangement edited by dragging the
  displays (they snap next to each other), "Show menu bar on all displays", and what screenshots,
  recording and the remote desktop see (main display or all). Each display has its own CRTC,
  frame, page flips and scale. Since 0.8.5 each display has a number (the main one is 1); a click on
  a display in the arrangement, or **Identify**, shows that number big on the monitor for a moment;
  a dragged display snaps edge to edge and aligns with the others, and a drop never leaves two
  displays overlapping or apart (`DISPLAYS.md`, "Numbers, identify and snapping"). "Use this display" turns one off, kept by
  connector; those off are listed below with their switch, and the last one on can't be turned off.

  ![Arrangement](displays-arrangement.png)

## Bluetooth

![Bluetooth](settings-bluetooth-dark.png)

`hw/bt.c` talks to BlueZ (`bluetoothd`, Debian package `bluez`) on the system bus with our own D-Bus
client (`vault/dbus.c`, plus `dbus_connect_system()`). One connection for Settings
(`hw/sysbus.c`) carries Bluetooth, power profiles and timedated, with replies matched by serial
and signals dispatched to handlers.

- **State.** `ObjectManager.GetManagedObjects` once, then `InterfacesAdded`, `InterfacesRemoved`
  and `PropertiesChanged` (matched with `AddMatch`, only from org.bluez's unique name).
  `Adapter1`, `Device1` and `Battery1` properties are parsed into a small model
  (`bt_apply_props`); changes are sent to the theme once per main-loop turn.
- **Actions.** Power (`Properties.Set Powered`), discovery while the page is open
  (`StartDiscovery`/`StopDiscovery`), pair (then `Trusted = true` and `Connect`, as other desktop systems do),
  connect, disconnect and forget (`Adapter1.RemoveDevice`). A soft rfkill block is lifted with the
  closed action `bt-unblock`.
- **Reconnecting at boot (0.8.8.6, issue #75).** A paired mouse or keyboard (an Apple Magic Mouse,
  for one) comes back by itself: the device pages the computer and bluetoothd accepts it. Each link
  of that chain, checked against BlueZ 5.82 (Debian 13):
  - *The adapter is on from boot.* `bluetooth.service` is enabled (bluez's postinst, and made sure
    by `tools/iso/build.sh` and `tools/rpi/build-img.sh`), and BlueZ's `[Policy] AutoEnable`
    defaults to `true` (`plugins/policy.c`), so every adapter is powered when bluetoothd finds it,
    before the login screen. LordOS ships no `/etc/bluetooth/main.conf` changes: that file is
    bluez's conffile and BlueZ 5.82 reads no `main.conf.d`.
  - *It listens for the device.* With the kernel's connection control, BlueZ leaves the adapter's
    `Connectable` off for strangers and puts every stored (paired) BR/EDR device in the kernel's
    accept list (`btd_device_set_temporary` → `MGMT_OP_ADD_DEVICE`), which keeps page scan on for
    them while the adapter is neither discoverable nor pairable. LordOS never sets `Connectable`,
    `Discoverable` or `Pairable`.
  - *The device is trusted.* bluetoothd lets a returning HID device in without asking only if it
    is `Trusted`; otherwise it asks the default agent, and at the login screen no session (no agent)
    is running, so the device is rejected ("Authentication attempt without agent") until someone
    logs in. Pairing from Settings trusts the device. Since 0.8.8.6 a paired device that isn't
    trusted (a `Pair` call that failed after the bond was made or answered `AlreadyExists`, a
    device paired with other tools) becomes trusted when the user connects it or when our agent
    lets it use a service, which it already did for any paired device (`bt_should_trust`, tested
    in `build/bt-test`).
  - *The input device appears late.* The mouse's evdev node shows up when it connects; lord-sessiond
    watches `/dev/input` (inotify) and hands the new device to whoever is on the monitor, the login
    screen or a session (`remote/monitor.c`, `RP_INPUT_ADD`). The Magic Mouse is driven by the
    kernel's `hid-magicmouse` and is read as a relative mouse (it reports no `BTN_TOOL_FINGER`, so
    it is not taken for a touchpad).
  - *ClassicBondedOnly* (`/etc/bluetooth/input.conf`, default `true`) only refuses HID devices that
    connect without a bond; a Magic Mouse (1 or 2) bonds when it pairs, so it is not affected. It
    stays at the default. `ClassicBondedOnly=false` is only for old mice that can't pair at all, and
    it lets a device that merely uses a known keyboard's or mouse's address connect unencrypted and
    type into the computer (CVE-2020-0556), so LordOS never sets it.
- **On or off across restarts.** BlueZ doesn't keep an adapter's power: with AutoEnable it is on
  after every boot, which is what lets a mouse reconnect at the login screen. The switch (Settings,
  Flow's Control Center, Classic's Quick Settings) goes through `setBluetoothPower`, which
  keeps the choice in `settings.json` (`bluetoothOff`); when the user's last choice was off, the
  session turns the adapter off again at login, once per appearance of the adapter (a dongle
  plugged in again, bluetoothd restarted), and leaves it on if it is turned on later by other means
  (`sdk/btpowermodel.js`, tested by `tests/bt_power_model_test.mjs`). A soft rfkill block (the
  laptop's airplane key, the Imager's "Bluetooth off") is kept across boots by systemd-rfkill and
  lifted with `bt-unblock`.
- **Pairing agent.** lord-server exports `org.bluez.Agent1` at `/org/lordos/BluetoothAgent` with
  the `KeyboardDisplay` capability and becomes the default agent. PIN, passkey, numeric comparison
  and authorization requests are drawn by the system (`BluetoothPrompt`, outside any app) and
  answered with `lord.bt.answer`; PINs are 1–16 alphanumerics and passkeys 0–999999, validated in C.
  Calls to the agent from anyone but bluetoothd are refused. A device that went through pairing may
  use its services without asking again.

  ![Pairing request](settings-bluetooth-pairing.png)
- **Audio.** Headphones and speakers become PipeWire devices through WirePlumber's BlueZ monitor
  (Debian `libspa-0.2-bluetooth`) and appear in Settings → Sound. WirePlumber 0.5 only enables
  Bluetooth for a user whose session is active **on a logind seat**; sessions started by
  `lord-sessiond` are not logind sessions, so LordOS needs this drop-in
  (`/etc/wireplumber/wireplumber.conf.d/lordos-bluez.conf` on the ISO):

  ```
  wireplumber.profiles = {
    main = {
      monitor.bluez.seat-monitoring = disabled
    }
  }
  ```

  A headset plays in high fidelity (A2DP) and switches to headset mode (HSP/HFP) only when its
  microphone is chosen in Settings → Sound: WirePlumber's automatic switch is off
  (`lordos-bluez-profiles.conf`) and LordOS sets the profile itself. See [SOUND.md](SOUND.md),
  "Bluetooth headsets" (issue #78).

  ![A Bluetooth headset in Sound](settings-sound-bluetooth-output.png)
- **Low-energy sides.** Some headsets are also a second, low-energy device named "LE-<name>" or
  "LE_<name>", which only carries the maker's service for its phone app: it can't be paired and plays
  nothing. bt.c passes BlueZ's `AddressType` and the 16-bit service UUIDs (`services`) to JS, and
  `sdk/btlistmodel.js` (tested by `tests/bt_list_model_test.mjs`) recognizes such a device by what
  BlueZ reports: that name, no Class of Device (never seen over classic Bluetooth) and no audio
  service (classic or LE Audio, so LE Audio devices and hearing aids are never hidden). It is not
  listed under Nearby when the classic device of that name is listed (nearby or paired); listed alone
  it goes last, with "Low-energy side of <name>: wait for <name> to appear and pair that one", and if
  pairing it fails the message says so instead of "the code did not match".

Tested with `btvirt -l2` (bluez-test-tools) on VM 118: two virtual controllers on one virtual
radio. hci1 plays a headset (class 0x240404, discoverable, a `bluetoothctl` agent fed through a
FIFO); from Settings on hci0: discovery, pairing with the numeric-comparison prompt, connection,
the HFP output and input in Sound, disconnect and forget. Unit tests: `build/bt-test` (managed
objects, property dictionaries, battery, truncated input, removal, paths, state JSON). **Not tested by us
with real hardware** (no controller in the VMs); on real laptops a Bluetooth headset pairs and plays on three machines (#78, confirmed on 0.8.8.7; [HARDWARE-REPORT.md](HARDWARE-REPORT.md)). The reconnection at boot (issue #75) is checked
against BlueZ 5.82's source and the unit tests above; **not yet with a real Magic Mouse**.

## Energy (Battery)

![Energy](settings-power-dark.png)

- **Battery.** `hw/power.c` reads `/sys/class/power_supply` (`energy_*`/`power_now` or
  `charge_*`/`current_now`/`voltage_now`): percentage, time to empty or to full (the kernel's
  `time_to_*_now` when present), health (`full / full_design`), cycles, watts, model and
  technology. Device batteries (mice, keyboards: `scope = Device`) are listed but not counted.
  Refreshed on `power_supply` uevents and, since many batteries send none while they discharge, read again
  every 30 s while there is a battery (`hw_timeout` in the poll timeout; sent only when it changed). Unit-tested over a fake sysfs tree (the VMs have no battery and the Debian kernel has no
  `test_power` module); on real laptops the percentage and health are read in the hardware reports (#25 led to the
  30 s re-read; #42, #129 and #149 show a worn battery; [HARDWARE-REPORT.md](HARDWARE-REPORT.md)).
- **Low battery.** A notification at 20 %, 10 % and 5 % (sticky at 5 %) while discharging.
- **Menu bar.** A battery item with the percentage (optional) through `registerStatusItem`, so
  every theme that draws `<StatusItems />` shows it; hidden without a system battery.
- **Energy mode.** power-profiles-daemon over D-Bus (`org.freedesktop.UPower.PowerProfiles`, or the
  older `net.hadess.PowerProfiles`), following its `PropertiesChanged`. Setting it as the user goes
  to the daemon; if polkit refuses (the session is not a logind session) the page falls back to the
  closed action `power-profile`, which runs `/usr/bin/powerprofilesctl set <p>` or, without the
  daemon, writes the cpufreq governor (`performance`, `schedutil`/`ondemand`, `powersave`) and the
  energy/performance preference of every policy.
- **Display off, lock, sleep.** Seconds of inactivity (keyboard, mouse, touchpad, remote input),
  different on battery and on power. lord-server keeps the deadlines (`display_timeout` in the
  poll timeout): screen off is the connector's DPMS (`kms_dpms`; nothing is drawn while it is off),
  "require password" locks the session through `lord-sessiond` N seconds after the screen goes off,
  and sleep runs the closed action `power-suspend` (`systemctl suspend`). A locked session no longer
  has the monitor, so its lock message (`{"a":"lock","dark","off","sleep","sleepLeft"}`, from
  `display_idle_state`) hands the deadlines to the login screen: when the screen was already off
  (`dark`) the login screen keeps it off (`lord.display.blank()`) until a key, the mouse or the
  trackpad, or until the computer wakes from sleep (#534: the login screen has no system bus, so
  `hw/resumewatch.c` sees the wake from `CLOCK_BOOTTIME` growing over `CLOCK_MONOTONIC`, woken right away by a
  `CLOCK_REALTIME` timerfd with `TFD_TIMER_CANCEL_ON_SET`, or from the kernel's count of finished sleeps,
  `/sys/power/suspend_stats/success`, where the clocks go on during s2idle; and a "stay dark" in the 10 s after a wake is not taken; a
  lock the theme asks for on waking is never handed on `dark`, `display_waking`; a lock sent just before a sleep
  holds the sleep until the monitor is taken; and `lord-sessiond` drops a lock's `dark` when the computer slept
  before the login screen got it); it turns the screen off again after the same `off` time, and when the sleep time is up
  (`sleepLeft` after the lock, then `sleep` after the last input) it asks `lord-sessiond` to suspend
  (`{t:'power', a:'suspend'}`, the login screen having no admin helper). The login screen applies those
  deadlines as the `mode` notice arrives, before its React tree has mounted (`themes/greeter/inbox.js`): a
  login screen started for the lock used to drop a notice that came first and stay lit and awake (#172).
  If sleep comes before the lock
  deadline, the session locks first. Sleep choices: 10, 15, 20, 30 min, 1, 2 and 3 h on the power
  adapter; 5, 10, 15, 30 min, 1, 2 and 3 h on battery. The VM is never put to
  sleep in the tests. Since 0.8.5 a Linux app that holds a Wayland idle inhibitor
  (`zwp_idle_inhibit_manager_v1`, `wl.c`) on a shown surface, such as a video player, counts as
  activity (`wl_idle_inhibited` in `main.c`), so the screen stays on.
  **The lock and the computer's sleep** (0.8.8.4, issue #36): closing the lid, the power or sleep
  button and every sleep timer end in systemd-logind's sleep, and the idle deadlines run on
  `CLOCK_MONOTONIC`, which stops while the computer sleeps, so "require password" never fired for
  them. A session that `lord-sessiond` shows takes a logind "delay" sleep inhibitor
  (`Inhibit("sleep", "LordOS", …, "delay")`, allowed to anyone by logind's polkit policy) on the system
  bus (`hw/sleeplock.c`; `hw/sysbus.c` negotiates fds for it, `vault/dbus.c` accepts them only on such a
  connection and only in replies) and listens for `PrepareForSleep`, believed only from logind's own
  connection. On `PrepareForSleep(true)` the theme hears idle `{stage:"suspend"}` and, with
  "Immediately" (`lockDelay` 0), locks (`sdk/idlemodel.js`); the inhibitor is kept until `lord-sessiond`
  takes the monitor (`RP_UNDISPLAY`) or 4 s pass (logind's own limit is 5 s), so the computer sleeps,
  and wakes, without the desktop on the screen. Without a lock (Never, a delay) it is let go at once.
  After waking, `{stage:"resume", slept}` (seconds asleep plus the time the display was already off)
  locks when that reaches a longer delay. Only the session on the screen is told. Local input that
  arrives when the lock is already due no longer cancels it (`display_input`: the lock goes first).
  Tested by `build/sleeplock-test`, `build/dbus-test` (fds), `tests/idle_model_test.mjs` and, end to end,
  `tests/lock_e2e.sh idle|sleep` on VM 116: a real session and login screen, `build/lock-seat` playing
  `lord-sessiond`'s monitor part and `tests/fake_logind.py` playing logind on a private bus. That VM's
  one card belongs to its running desktop and Debian's kernel has no `vkms`, so the run was headless,
  with the development-only `LORD_IDLE_HEADLESS=1` (the idle deadlines of a session without a monitor,
  its frame in memory standing for the screen; `lord-sessiond` never sets it). A real lid on a laptop
  hasn't been tried.
- **Power button and lid.** What systemd-logind does (sleep, hibernate, shut down, do nothing). The
  admin action `power-buttons <power> <lid> <lid-on-ac> [<hold>]` writes
  `/etc/systemd/logind.conf.d/lordos.conf` (a short list of values, validated on the root side,
  `hw_buttons_conf`) and runs `systemctl reload systemd-logind`. Since issue #131 a second row, "When
  the power button is held for 5 seconds", writes `HandlePowerKeyLongPress=` (logind's fixed 5 s;
  unset or `ignore` by default). With a hold action set, logind runs the short-press action when the
  key is released before 5 s; so a tablet can sleep on a tap and shut down cleanly on a hold. On some
  tablets (Cherry Trail) the power chip cuts the power by itself after a longer hold; that hasn't been
  checked on one. The three-value form still works and leaves the hold unset.
  **Defaults on a tablet** (maintainer's decision, 2026-11-15): a tap sleeps and a 5 s hold shuts down
  (`HandlePowerKey=suspend`, `HandlePowerKeyLongPress=poweroff`); everywhere else a press shuts down and a hold
  does nothing (logind's defaults). A tablet is SMBIOS chassis type 30 (Tablet) or 32 (Detachable) in
  `/sys/class/dmi/id/chassis_type` (`tablet_chassis`, `server/src/hw/tabletpower.c`); 31 (Convertible) keeps a
  laptop's defaults, and a missing or odd value means "not a tablet". The disk installer writes those values into
  the new system's `lordos.conf` (`tablet_power_install`), and migration `008-0.8.8.9-tablet-power` writes them on
  systems installed before ([UPDATES.md](UPDATES.md)) where nobody chose: no `lordos.conf`, or an older Settings'
  file with the short press on shut down and no hold line. Neither ever replaces a choice: a file with a hold line,
  another short press, or an administrator's `HandlePowerKey`/`HandlePowerKeyLongPress` in `logind.conf` (or, for
  the migration, another `/etc` drop-in) stays. Since both write the same file as the action, the rows above show
  the values in effect. The live session keeps logind's defaults. Tested in `build/settings-hw-test` and
  `tests/migration_tablet_power_test.sh`. LordOS never grabs the
  power button: the ACPI "Power Button" isn't opened, and a tablet's `gpio-keys` node is opened for
  its volume keys without a grab and with `KEY_POWER` dropped (`server/src/inputkind.h`), so logind
  sees every press and the desktop none. Lid rows only show with a battery.
- **A laptop that wakes right after it sleeps with the lid open** (GitHub #172, a MacBookPro12,1): the
  firmware's lid device (`LID0` in `/proc/acpi/wakeup`) is a wake source and fires a second after the
  computer goes to sleep, although the lid never moved. Since 0.8.8.10 the systemd-sleep hook
  `/usr/lib/systemd/system-sleep/lordos-lid-wake` (`server/src/hw/lidwake_tool.c`, a root program that is not a
  service: systemd-sleep runs it as root only before and after a sleep, with `pre`|`post` and
  `suspend`|`hibernate`|`hybrid-sleep`|`suspend-then-hibernate`, and it refuses any other argument) handles it.
  Before sleeping, and only when all of this holds, it writes the lid device's name to `/proc/acpi/wakeup`
  (writing a name toggles that device) and keeps the name in `/run/lordos/lid-wake` (root, `0600`) first:
  - the computer is portable: SMBIOS chassis type 8, 9, 10, 14, 31 or 32 in `/sys/class/dmi/id/chassis_type`, the
    on-screen keyboard's list (`server/src/hw/chassis.h`). A desktop, a server, a tablet or a computer without DMI
    is never touched;
  - `/proc/acpi/wakeup` lists a `LID*` device that is enabled and able to wake (`*enabled`);
  - every lid in `/proc/acpi/button/lid/*/state` says `open`. A closed lid, or one that can't be read, keeps its
    wake source, so opening the lid still wakes the computer.

  After waking it writes back only the names in its note that are now disabled (one turned back on by someone else
  is left alone) and removes the note. Inputs are kernel files only, at fixed paths, parsed strictly
  (`server/src/hw/lidwake.h`): anything unexpected means nothing is changed, and the only name ever written is one
  read from `/proc/acpi/wakeup` itself, `[A-Z0-9_]{1,8}`. What it did goes to the journal
  (`journalctl -b -u systemd-suspend`, `lordos-lid-wake: LID0 off as a wake source while the lid is open`). No
  setting and no text in the desktop. Tested in `build/lidwake-test` (the parsers against a MacBookPro12,1's list
  and malformed ones, the desktop/closed/unknown cases, the note, the arguments); not yet checked on the reporter's
  MacBook.

## Cooling

![Cooling](fans-settings.png)

Fans by temperature, from the first boot, by the root service `lord-fand` (all the details in
`FANS.md`). The page draws the detected hardware (the fan turns with the real duty and the fins warm
with the temperature), the profile (System, Quiet, Balanced, Performance, Always on, Custom), the
curve with its hysteresis bands and the live point (the custom curve's points are dragged on it),
**Heavy work** (full speed for 30 min, 1 h, 2 h or until turned off) and, on a Raspberry Pi 5, the
**Case** (`rpi-case`). Without controllable fans it says so ("No controllable fans", or "Fans
managed by the firmware" with their RPM). Only administrators change anything: `lord-fand` checks
the peer and reports `canChange`. Monitor has the same view read-only, with a history and a
"Full speed for 30 min" button.

## Board firmware (Raspberry Pi 5)

| | | |
|---|---|---|
| ![Update available](settings-board-firmware-available.png) | ![Update ready](settings-board-firmware-pending.png) | ![Up to date](settings-board-firmware-uptodate.png) |
| An update is available | Updated: restart to finish | After the restart |

LordOS's own page for the bootloader in the board's EEPROM, instead of `raspi-config`. It is in the
sidebar only on a BCM2712 board (`lord.system.info().board === 'pi5'`, from the device tree's
`compatible` list: Raspberry Pi 5, Pi 500, Compute Module 5). It shows:

- the **status**: *Up to date*, *Update available*, or *Update ready: restart to finish*;
- the **installed** bootloader (its build date) and the **latest available**, which is the newest
  image in the installed `rpi-eeprom` package for the configured release;
- the **release** (*Default*, Raspberry Pi's recommended one, or *Latest*);
- **Update** (administrators), and after it **Restart…** (the session's Restart dialog) with a note
  to keep the power connected. Without `rpi-eeprom` it offers to install it with the package engine.

New bootloader images arrive as updates of the `rpi-eeprom` package, from the LordOS repository
([UPDATES.md](UPDATES.md), "Raspberry Pi firmware packages") or Raspberry Pi's archive that the
image also configures. The work is two closed admin actions:

- **`rpi-eeprom-status`** (anyone, no argument, read-only) runs `/usr/bin/rpi-eeprom-update` with no
  options and parses its report strictly (`hw_eeprom_parse`): only the bootloader block, its
  `BOOTLOADER: update available|up to date` verdict, the time stamps in `CURRENT:` and `LATEST:`
  (between 2001 and 2096) and a lowercase release name; the verdict has to agree with the numbers,
  and anything else is `hw.eepromFailed`. The program's own text never reaches the UI (its hint to
  run `raspi-config` included: on LordOS this page is the way). "Pending" means
  `/run/rpi-eeprom-update-pending` exists (the program's root-owned marker on tmpfs: an update was
  written or staged during this boot). The reply is `OK <uptodate|available|pending> <current>
  <latest> <release>`, checked again by the page.
- **`rpi-eeprom-update`** (administrators, no argument) runs `/usr/bin/rpi-eeprom-update -A
  bootloader` (fixed argument list, no shell, no file, the bootloader only) and answers with the
  same report. Exit status 3 is `hw.eepromFrozen` (`FREEZE_VERSION=1` in the bootloader's
  configuration), any other failure `hw.eepromUpdateFailed`.

Both check the board first (`hw.notRaspberryPi5`) and that the program is root-owned and not
writable by others (`hw.noEeprom`). How the update is applied is `rpi-eeprom-update`'s decision: on
the LordOS image (no `flashrom`, no `rpieepromab`) it stages the image and `recovery.bin` on the boot
partition and the bootloader flashes itself at the next boot, keeping its recovery path; with
`rpieepromab` or `flashrom` installed it writes the EEPROM at once. Either way the new version runs
after a restart.

**Not exposed:** editing the bootloader's configuration (`rpi-eeprom-config`) and the release
choice. The release lives in `/etc/default/rpi-eeprom-update`, a conffile of `rpi-eeprom`: writing
it from LordOS would make dpkg ask about it on every package update (or drop the choice), so it stays
`default` unless an administrator edits the file. Tested on the Raspberry Pi 5 (ISO.md, "Release test
(0.8.4.1 Beta)").

## Notifications

![Notifications](settings-notifications-dark.png)

`sdk/notify.js` gained a policy, applied to every `notify()`:

- **Per app:** allow, style (none / banners / alerts: alerts stay until dismissed), sound, and
  "show on lock screen" (stored, shown disabled: the lock screen is the greeter and does not show
  notifications yet). Apps appear after their first notification, plus LordOS apps that notify
  (Backup, Clock, Settings…) and packages that declare the `notifications` permission. For `.lpk`
  packages "allow" **is** the sandbox's `notifications` permission (`perms.set`), the same switch as
  Privacy & Security.
- **Sound per app (0.8.8.8):** Default, None, Pop, Chime, Ping or Drop (`sdk/notifytones.js`), heard
  when chosen. The stored value stays `true` (the default sound), `false` (none) or the sound's name, so
  older files keep their meaning and no migration is needed.
- **Web apps:** each installed web app has a row (key `lordos-web.<app>`) with its icon. Its
  Notification sound (Automatic / The app's / LordOS's / None) is the registry's `notifySound`, the same
  choice as in Settings → Web apps, and when LordOS's sound plays the row also picks which one
  (`docs/WEBAPPS.md`).
- **All apps at once (GitHub #690, in development):** `AllApps` in `Notifications.jsx`, over the pure
  `apps/settings/notifyallmodel.js`. One setting at a time (allow, style or sound) for every app in the list. A choice is
  first said (the apps that change, by name and number) and applied only with **Change**; then **Undo** puts each app's own
  entry back, "no entry" included, unless the app was changed again since. The last change can be undone until the next one
  or the end of the session.
  - An app that has the value already isn't touched, and no other setting of any app is. The defaults don't change, so an app
    that notifies later starts with them.
  - Deny and the style None say, before they are applied, that LordOS's own warnings won't show up either (`WARNERS` in the model: `settings`,
    `store`, `backup`, `files`, `about`), and that Clock's alarms go on.
  - Change and Undo of those two are the person's to press (`final`, `docs/HANDS.md`): with one press an AI agent could silence every
    warning. So are the switch and the style (its three options) in the row of each of those apps, and "allow" when the list has a package,
    whose "allow" is its permission.
  - Sound: a web app set to "The app's" keeps it and is said apart; None sets it to None in the registry, and a sound chosen
    for all sets one that was None back to Automatic.
  - "Default" is always LordOS's usual sound (`notifytones.js` `DEFAULT_TONE`); there is no setting for which sound that is.
- **Do Not Disturb:** manual, and every day on a schedule. Notifications are kept in the history
  without a banner or sound.
- **What rings is always shown:** while an alarm or the timer sounds (`sdk/alarms.js`, `notifyRinging`), its banner with Stop is on the
  screen whatever Clock's settings, Do Not Disturb or the firewall's "no notifications" say, and newer banners don't push it out. Denied, it
  isn't kept in the centre; and when the minute of sound ends, what those settings hide goes from the screen. It is only for the alarms
  and the timer of LordOS's own Clock: `notify()` has no option for it, the SDK doesn't export it, a Linux, Flatpak or web app's notice is
  always filed under its own `linux:` or `lordos-web.` name, and an isolated app or a community theme has neither it nor the alarms
  (`tests/alarms_ring_scene.mjs`, `tests/cube_community_scene.mjs`, `tests/notify_all_test.mjs`).
- **Grouping:** several banners from the same app collapse into one with "+N".
- **Linux apps:** `hw/notifyd.c` serves `org.freedesktop.Notifications` on the session bus
  (spec 1.2: `Notify`, `CloseNotification`, `GetCapabilities`, `GetServerInformation`,
  `NotificationClosed`, `ActionInvoked`), so GTK, Qt, Electron and `notify-send` notifications
  become LordOS banners with the app's icon and actions, and follow the same per-app settings (the
  key is `linux:<desktop id>`, from the `desktop-entry` hint). Body markup is reduced to text.
  Capabilities: `body`, `body-markup`, `actions` (Chromium and Electron need `body` and `actions`, or
  they draw their own popups); image hints (`image-data`, `image-path`) are read past, not shown.
  The apps reach the service through `DBUS_SESSION_BUS_ADDRESS`, which lord-server sets for the
  session since 0.8.8.8: without it Google Chrome had no bus and drew its notifications as windows
  of its own. Such popups, when a browser still draws them, float in the top corner and never take
  the keyboard (`docs/WAYLAND.md`, "Notifications of Linux apps").

  ![A notification banner (the test button in Settings; a Linux app's notifications look the same)](settings-notifications-linux-app.png)

## Date & Time

![Date & Time](settings-date-time-dark.png)

- **Automatic time:** systemd-timesyncd, switched with the closed action `time-ntp on|off`
  (`timedatectl set-ntp`); its state (NTP on, synchronized, available) is read from timedated over
  D-Bus.
- **Manual:** `time-set YYYY-MM-DD HH:MM:SS` (`timedatectl set-time`; a real date from 2000 to 2099,
  only with automatic time off).
- **Time zone:** a searchable list with the UTC offset of each zone (our TZif reader), applied with
  the existing `timezone` action. **Never guessed from the network**: no IP leaves the computer.
- **12/24 hours:** "like the region" (Language & Region), or forced; `formatTime` honors it
  everywhere.
- **Menu bar clock:** weekday and date, weekday only or time only, with or without seconds
  (`menuClock()`; the default theme uses it, the classic one honors the seconds).

## Default Apps

![Default Apps](settings-default-apps-dark.png)

Browser, mail, music, video, images, PDF, text editor, terminal, calendar and Passwords (`.kdbx`, 0.8.10.6: opening one only asks
whether to add it, docs/PASSWORDS-VAULTS.md V7). Candidates are LordOS's own apps
and the Linux apps whose `.desktop` `MimeType` covers the category (terminals: `Categories` with
`TerminalEmulator`; calendar (0.8.8.6, issue #58): `text/calendar` itself, not `text/*`). The calendar is the
app a day in the clock's panel opens, in both themes (`sdk/sysopen.js` `openCalendarApp`): LordOS Calendar on
that day, or the chosen app (Thunderbird…) as it starts.

- Saved in `~/.config/mimeapps.list` (freedesktop spec: the `[Default Applications]` line is
  replaced and the app goes first in `[Added Associations]`, as GLib does; every other line is
  kept), so `xdg-open` and GNOME/KDE apps agree. LordOS apps are written as `lordos-<app>.desktop`.
  The terminal goes in `~/.config/xdg-terminals.list`.
- Lookup follows the spec's order (`$XDG_CONFIG_HOME`, `/etc/xdg`, `~/.local/share/applications`,
  `/usr/local/share/applications`, `/usr/share/applications`, `defaults.list`), with the user's
  `[Removed Associations]` applied. File types come from shared-mime-info's `globs2` (highest
  weight, longest pattern, case-sensitive patterns first).
- **Automatic default (0.8.6).** When the user never chose an app for a type,
  `apps_default_for()` (`server/src/apps.c`) still finds one, using only apps the launcher itself
  would run (a `.desktop` in `/usr/share/applications` or `~/.local/share/applications` that
  `apps_list` lists: not `Hidden`/`NoDisplay`/`Terminal`, `TryExec` found, `OnlyShowIn`/`NotShowIn`
  honoured, a `MimeType`, and an `Exec` with `%f`/`%F`/`%u`/`%U` naming a program that exists).
  The order:
  1. `[Default Applications]` of the files above, file by file and entry by entry, skipping entries
     that are not installed: the user's own files first (an *explicit* choice; there a
     `lordos-<app>.desktop` counts too, and the theme opens it), then what the system marks as
     default (`/etc/xdg/mimeapps.list`, `/usr/local/share/applications/mimeapps.list`,
     `/usr/share/applications/mimeapps.list`, `defaults.list`);
  2. their `[Added Associations]`, in the same file order;
  3. the installed apps whose `MimeType` declares the type, in `mimeinfo.cache` order
     (`~/.local/share/applications`, then `/usr/share/applications`), then the rest sorted by
     desktop id (strcmp), so the choice is the same on every run.

  `[Removed Associations]` of a file apply to it and to every file after it (and to steps 2–3).
  No MIME subclasses or aliases are followed (`text/html` does not match an app that only lists
  `application/xhtml+xml`). No app → nothing opens, as before. No path or argument was added:
  the folders are the launcher's, the file still goes through `launchWith`'s checks.
- **The JS side.** `lord.mime.resolve(mime)` returns `{ id, explicit, source }` (`source`:
  `user`, `system` for a system default or added association, `declared` for the first app that
  declares the type) or `null`; `lord.mime.unset(mime)` removes the user's line for that type
  from `[Default Applications]` and `[Added Associations]` of `~/.config/mimeapps.list` (as
  GLib's reset does; `[Removed Associations]` and every other line are kept). `lord.mime.get`
  still returns the first `[Default Applications]` entry without checking it is installed.
- **What Settings shows.** A category the user never chose shows **Automatic (<app>)**: the
  system's default if there is one, else LordOS's own app for the category (Photos, Player, PDF
  Viewer, Text Editor, Mail), else the first installed app that declares the type (the web
  browser on a fresh account). Choosing an app writes it as before; an explicit choice can go
  back with **Automatic**, which calls `lord.mime.unset` for every type of the category. The
  terminal is unchanged (`~/.config/xdg-terminals.list`).
- **Files** lists the default app first in "Open With", marked "(default)", and double-click opens
  it (`defaultOpenerId`: the user's choice or the system's default if installed, else the
  category's LordOS app, else the first declaring app; on a fresh account an `.html` file now
  opens in the installed browser instead of the Text Editor). **`lord.apps.launchWith('', path)`**
  opens a file with the default Linux app for its type, the automatic one included (the same
  rules as `launchWith`: a real path in the home or `/media/$USER`, one argument, no shell); it
  returns false when the default is a LordOS app, which the theme opens itself, or when no
  installed app opens the type.
- Tests: `build/defaults-test` (`tests/defaults_test.c`, in `make -C server test`) builds a fake
  XDG tree (`defaults_set_root`, tests only) and checks the user's choice, the system lists and
  their order, the first declaring app (by id and by `mimeinfo.cache`), the skipped apps
  (Hidden, NoDisplay, Terminal, OnlyShowIn, a missing TryExec, an Exec without a file code or with
  a missing program), ids outside the launcher's folders, `[Removed]`/`[Added Associations]`,
  going back to automatic, and that `launchWith('')` really opens the chosen app.

  ![Open With](files-open-with-menu.png)

## Keyboard: On-Screen Keyboard

**Show Keyboard**, and how to open it: the button next to the clock or ❖⌃K. It never opens by itself. See
[ON-SCREEN-KEYBOARD.md](ON-SCREEN-KEYBOARD.md).

## First start: choose your desktop (0.8.9)

The first session of a new account on an installed system opens a three-step chooser over the desktop, in the
language chosen in the installer. It never appears on the live system, on the OVA image's first boot (the installer
runs there), on the login screen, or for anyone who has already used LordOS.

1. **Choose your desktop**: a panel over the dimmed desktop with the crown, and three cards, Flow, Classic and
   Workspaces (a real picture of each, its name and the theme's own description). Their order is random every
   time it starts; none is chosen and none is marked as recommended, so **See it live** waits for a choice.
2. **Live**: the chosen desktop is applied for real with the same live switch as Settings → Appearance → Desktop style
   (`themes.use`, which discards the JS context). The panel becomes a small box (330 px) on the end side of the work
   area, about mid-height, never over the Dock, the Classic taskbar or the Workspaces spine and band. Its grip drags it
   anywhere inside the work area of the display under it. It lists the three names with a ✓ on the current one (a click
   switches live) and has **Back** and **Use this**.
3. **Change it whenever you like**: names the chosen desktop and shows a drawn replica of Settings → Appearance in the
   person's language, with Desktop style ringed in amber and the chosen one selected, and the path Settings →
   Appearance → Desktop style. **Back** and **Start**.

**Back** works on every step; going from 2 to 1 keeps the pick and the theme already applied (nothing is switched
back), and a new pick switches again when the person goes on. Keys: Tab goes round the controls (the chooser is in the
modal layer, so it has the keyboard), Space and Enter press the focused one, Enter alone presses the main button and
Escape is Back. "Welcome to LordOS" (`SYSTEM.md`) and Workspaces' activity onboarding wait until it is done.

How it works:

- `sdk/firststartmodel.js` (pure, `server/tests/firststart_model_test.mjs`) decides who sees it and the steps;
  `sdk/firststart.jsx` draws it. `startShell` calls `startFirstStart()`, and `<FirstStart>` is mounted in the modal
  layer by the SDK for every theme. Once it is done it draws nothing and leaves no listener or timer.
- **Who sees it**: `settings.desktopChosen` is `false` and `lord.system.info()` is neither `live` nor `firstAccount`. A
  new account has no settings file, or the small one the installer, the OVA's first boot or Settings → Users write
  (language, keyboard). Settings migration 5 (`sdk/settings.js` `MIGRATIONS`, `markExistingUser`) sets
  `desktopChosen: true` on a file that shows an earlier session: the welcome tour was shown (`welcomeShown`), a
  session saved its windows (`sessionSaved`), or a desktop style was chosen (`theme`). So nobody who upgrades sees it,
  and neither does an unattended first boot that already named a theme.
- **Across the live switch**: the step, the pick, the cards' order and where the box was left are kept in
  `settings.firstStart` and saved before `themes.use` (which writes the settings synchronously); the new theme's
  `startShell` resumes from there. The saved state is checked (`cleanState`): a desktop uninstalled since, an order
  that isn't the three desktops or an odd step starts the chooser over. If the switch fails the theme stays and the
  chooser goes back to step 1. **Start** sets `desktopChosen: true` and clears `firstStart`; the theme is already the
  chosen one, so it is never left half switched.
- The card pictures are `assets/desktops/<theme id>.jpg` (640 × 400, about 40 KB each, captures of the three desktops
  on the test VM), installed by `tools/iso/mkdeb.sh` with the other assets. The crown is
  `assets/icons/lordos-crown-512.png`. Desktop style's drawn pictures moved from Settings to
  `sdk/stylethumb.jsx` (`DesktopStyleThumb`) so the replica and Settings draw the same ones.
- Tests: `server/tests/firststart_model_test.mjs`, and `firststart_scene.mjs` over each theme
  (`node tests/workspaces_test.mjs firststart_scene.mjs <default|classic|workspaces>`): the whole wizard, the switch
  and the resume, the drag kept inside the work area, Escape and Enter, and nothing left once it is done.

## Appearance: «Browsers: tabs in the title bar»

Not a hardware page, but its native side lives here too: `hw/brframe.c`, exposed as
`lord.browserFrame.apply(on, 'all'|'chromium'|'firefox')`, `.state()`, `.tidy()` and
`.chromiumRunning()` in `ui/js_hw.c`; the page is `apps/settings/BrowserFrame.jsx` (strings in
`settings.json`, `browserTabs.*`) and the logic `sdk/browserframe.js`. It writes one preference in the
user's own Chromium, Brave (0.8.8.4) and Firefox profiles; see `WAYLAND.md`, "The switch in Settings".

## Other pages that changed in 0.8.5

Not hardware pages, listed here so this document points to them:

- **Appearance → Desktop style** lists every installed theme and is the only place to choose one; the
  separate Themes page is gone (an old link to it opens Appearance). The two LordOS themes are now
  called **Flow** (menu bar and Dock) and **Classic** (taskbar and start menu); the choice
  is kept (`THEMES-GUIDE.md`).
- **Sharing → Administrator → Advanced: root over SSH**, off by default, administrators only, every change confirmed
  with the administrator's own password (`REMOTE.md`, "Root over SSH").
- **Privacy → Blocklists** and the **Deny silently** firewall mode, plus the optional network item in
  the menu bar (`FIREWALL.md`, "Blocklists" and "The modes"; `MONITOR.md`).

## Admin actions

All in `server/src/hw/hw_admin.c`, in the `actions` table through `HW_ADMIN_ACTIONS`:

| Action | Argument | Who | Does |
|---|---|---|---|
| `display-brightness` | `<backlight> <value>` | anyone | writes `/sys/class/backlight/<name>/brightness` (real device under `/sys/devices`, `0..max`) |
| `keyboard-light` | `<led> <value>` | anyone | writes `/sys/class/leds/<name>/brightness`, only for a `*::kbd_backlight` under `/sys/devices` (`0..max`) |
| `power-profile` | `performance` \| `balanced` \| `power-saver` | anyone | `/usr/bin/powerprofilesctl set`, or the cpufreq governor and EPP |
| `power-suspend` | — | anyone | `/usr/bin/systemctl suspend` |
| `power-buttons` | `<power> <lid> <lid-on-ac> [<hold>]` (`suspend`, `hibernate`, `poweroff`, `ignore`; `<hold>`: the power button held 5 s, #131) | admin | generates `/etc/systemd/logind.conf.d/lordos.conf` (`HandlePowerKey`, `HandlePowerKeyLongPress` with a fourth value, `HandleLidSwitch`, `HandleLidSwitchExternalPower`), `systemctl reload systemd-logind` |
| `time-ntp` | `on` \| `off` | admin | `/usr/bin/timedatectl set-ntp` |
| `memory-guard` | `on` \| `off` | admin | writes `/etc/lordos/memory-guard` (`on`, root 0644, through a temporary file and a rename) or removes it: lord-sessiond's memory pressure guard (Settings → General → Memory; docs/SESSIONS.md, "Memory pressure guard") |
| `time-set` | `YYYY-MM-DD HH:MM:SS` | admin | `/usr/bin/timedatectl set-time` |
| `bt-unblock` | — | anyone | rfkill "unblock all Bluetooth" on `/dev/rfkill` |
| `rpi-case` | `none` \| `argon-one-v5` | admin | Raspberry Pi 5 only: writes `/boot/firmware/lordos-case.txt` (fixed text, included from `config.txt`; see `FANS.md`) |
| `rpi-pmic` | — | anyone | BCM2712 boards only, read-only: `/usr/bin/vcgencmd pmic_read_adc`, parsed strictly, and the under-voltage lines of the kernel log counted; `OK uv <count> <last_s> <RAIL>=<uV>,<uA> ...` (Monitor → Voltage, `docs/MONITOR.md`) |
| `rpi-eeprom-status` | — | anyone | BCM2712 boards only, read-only: `/usr/bin/rpi-eeprom-update` (no options), report parsed strictly; `OK <uptodate\|available\|pending> <current> <latest> <release>` (see "Board firmware") |
| `rpi-eeprom-update` | — | admin | BCM2712 boards only: `/usr/bin/rpi-eeprom-update -A bootloader`, then the same report; the update is finished by the next restart |
| `hw-firmware-missing` | — | anyone | read-only: reads `/dev/kmsg` and returns only the validated names of firmware files a driver asked for and that are still missing (`LOG fw <file> <driver>`), for Store → Discover's suggestions (`hw/hwscan.c`, see `PACKAGES.md`) |
| `hw-memory-modules` | — | anyone | read-only: parses the firmware's SMBIOS memory devices (`/sys/firmware/dmi/entries/17-<n>/raw`, root only) strictly in C (`sysreport/smbios.c`) and returns one `LOG mem <size_mb>\|<type>\|<speed>\|<configured>\|<slot>\|<bank>\|<maker>` line per slot; serials, asset tags and part numbers are never read (System Information → Hardware → Memory, see `BENCHMARK.md`) |

| `hw-serial-numbers` | — | admin | read-only, for the Show button in System Information → Hardware → Computer: reads only `/sys/class/dmi/id/product_serial`, `/sys/class/dmi/id/board_serial` (root only) and `/proc/device-tree/serial-number`, passes each through `hw_serial_clean` (a closed character set, firmware placeholders dropped) and answers one `LOG serial <system\|board\|device> <value>` line to the request that asked. It writes nothing, logs nothing, and nothing in `sysreport/` can see it (see `BENCHMARK.md`, "Serial numbers") |

The validators are unit-tested in `build/settings-hw-test`.

## Tests

- `build/settings-hw-test` (`make test`): EDID (QEMU's real block, serial/name identities, broken
  checksums), mode selection and refresh rates, Night Light math (temperature, ramp, sunrise and
  sunset in London, Buenos Aires, Tokyo and Svalbard, schedule across midnight, zone1970.tab),
  mimeapps.list editing and globs2, the power_supply reader, the admin validators and the
  `rpi-eeprom-update` report parser (the real report from a Pi 5, verdicts that disagree with the
  numbers, repeated or missing lines, bad time stamps and release names, the Pi 4's VL805 block, the
  BCM2712 check).
- `build/bt-test` (`make test`): BlueZ parsing. 32 checks.
- `build/brframe-test` (`make test`): the browsers' title bar switch (Chromium `Preferences`,
  Firefox `user.js`, running browsers, hostile profile folders). 90 checks.
- `build/fan-test` (`make test`): curves, hysteresis, `fan.json`, the socket requests and the fan
  driver on fake sysfs trees (see `FANS.md`).
- On VM 118: live mode changes with revert and keep, persistence across a session restart,
  rotation, software Night Light, Bluetooth with `btvirt`, power profiles with
  power-profiles-daemon (placeholder driver), the logind drop-in, NTP and manual time, Linux
  notifications with `busctl`, default apps with `xdg-mime` and Files.

## Not done or untested

- Several displays and HiDPI on real monitors (tested with two virtio-gpu heads; see `DISPLAYS.md`).
- Night Light on the GPU path when the card has no gamma LUT.
- Power profiles on real laptops. Battery, brightness keys, the lid and Bluetooth have been confirmed on real laptops by
  hardware reports (the battery percentage #25, the brightness and keyboard-light keys #12, the lid with an external
  monitor #97, a Bluetooth headset on three laptops #78; [HARDWARE-REPORT.md](HARDWARE-REPORT.md)); suspend and resume
  is still unchecked in every report.
- Notifications on the lock screen; a notification center listing the history.

## ISO packages

`bluez`, `libspa-0.2-bluetooth`, `power-profiles-daemon`, `systemd-timesyncd` and
`shared-mime-info`, plus the WirePlumber drop-in above (see the final report for the exact lines).
