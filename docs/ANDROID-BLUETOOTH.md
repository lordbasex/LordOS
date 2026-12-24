# Bluetooth for Android apps

**Design only, nothing here is built.** Two parts, for Android image b27 and after ([ANDROID-B27.md](ANDROID-B27.md)):

1. [The "Connected devices" entry opens LordOS's Bluetooth settings](#1-connected-devices-opens-lordoss-bluetooth-settings).
   The idea is approved; the way described here isn't yet.
2. [A virtual Bluetooth adapter](#2-a-virtual-bluetooth-adapter), for apps that talk to a device themselves: a watch, a
   scale, a sensor. Not approved.

What the maintainer has to decide is at the end, [in plain words](#3-what-has-to-be-approved).

## What already works without any of this

LordOS owns the Bluetooth adapter. Android has none, and apps are told so. Whatever LordOS turns into sound or into
input reaches Android as the computer's own.

| Device | Reaches Android? | How | How it was checked |
|---|---|---|---|
| Headphones and speakers | Yes, as the computer's output | Android's sound goes to LordOS's *default* output through lord-droid's sound filter, which never lets Android pick a device | test machine, b26: with a second, stand-in output made the default, Android's sound moved to it by itself. No Bluetooth headset |
| A headset's microphone | Yes, if it is LordOS's input and Android's microphone is on | the same filter | by code only |
| Keyboard, mouse | Yes | LordOS reads them from the kernel like any other and sends their keys and clicks to the window in front | test machine, b26: a keyboard and a mouse simulated as Bluetooth ones; the click and the typed text reached Android's Settings |
| Game controller | **No** | lord-server doesn't pass controllers on, and Android's screen program (hwcomposer) has only touch, keyboard, pointer and tablet channels | test machine, b26: a simulated controller was ignored by lord-server, and Android lists no controller |
| Watch, scale, sensor, printer, car reader (an app that talks to the device) | **No** | there is no adapter: `BluetoothAdapter.getDefaultAdapter()` is null | the crash below, on b26 |

No real Bluetooth device was used for any of these rows. Two limits follow from the design: an app can't see that the
output is a Bluetooth headset, and the headset's own buttons go to LordOS, not to the app. **Controllers are a separate
job**: a virtual Bluetooth adapter wouldn't solve it, because a controller must never be handed over (it is an input
device); it needs a gamepad channel from LordOS to Android, which would also serve USB controllers.

## 1. "Connected devices" opens LordOS's Bluetooth settings

### Which way the request can travel

| Existing channel, Android → LordOS | Fits? |
|---|---|
| **The window connection** (`xdg_activation_v1`, which Android's composer already uses to ask for a window to come forward) | **Yes.** A token request already carries the window that asks, the serial of the input behind it and an app id, and lord-server already remembers the serials it sent to each client (`wl.c` `tok_commit`, `xdgact.c`) |
| "Share → LordOS" folder, moved by lord-droid | No: looked at every 2 s, no link to a click, and it would make root read one more thing Android writes |
| lord-droid's state file | No: the same delay, and it says nothing about who clicked |
| The person's control socket (`ctl.sock`) | No: it goes the other way, LordOS → Android |
| A new Wayland or root channel | Not needed |

### The design

1. **Settings (image).** Only the click on the home page's row makes the request. The row no longer opens Android's page,
   and nothing else asks: not the page itself, not `ACTION_BLUETOOTH_SETTINGS`, not Settings' search. So an app that
   opens Android's Settings by an intent gets Android's page and nothing in LordOS moves.
2. **Settings → composer (image).** One new method with no arguments, `openHostBluetooth()`, in a new version of the
   window service the composer already offers. It answers only Android's `system` user, which Settings runs as
   (`android.uid.system`); the clipboard service has the same check (hardware/waydroid 0030). It has to be checked there
   because the container has no SELinux: any Android process can reach that service.
3. **Composer → lord-server.** An activation token request with the fixed app id `org.lordos.open.bluetooth`, the
   Settings window as its surface, and the serial of the last button release, touch end or Enter. The composer keeps only
   *enter* serials today, so it has to start keeping that one.
4. **lord-server** opens Settings → Bluetooth when all of this holds, and otherwise does nothing except one line in
   `compositor.log`:
   - the client came through the security context whose engine is `lordos.android`, never recognised by an app id alone;
   - the surface is a visible window whose app id is `waydroid.com.android.settings`, and it has the keyboard;
   - the serial is one lord-server gave that client for a **release or Enter by the person**, on that window, in the last
     3 s. Focus and pointer-enter serials don't count (`xact_serial_recent` accepts those today, for 10 s, so this needs
     a stricter list of its own), and each serial works once;
   - it wasn't an AI agent's input (`hands_injecting`): an agent that needs the page opens it in LordOS itself;
   - at most one opening every 3 s and five a minute, counted in lord-server.

   The page is compiled in: `wm.open('settings', { args: { section: 'bluetooth' } })`. Nothing Android sends is shown,
   stored or used as a page name. The answer to Android is always the same token `none`, so Android can't learn whether
   it worked.
5. **Older LordOS.** lord-droid sets a read-only property when the LordOS it runs on knows the request. Without it,
   Settings hides the row. Until this design is approved and built, b27's recipe hides it always.

### What an Android app could still do

- **Send the request itself:** refused by the composer, which only answers `system`.
- **Press the row through Android's accessibility service:** without a click by the person there is no serial. If the
  person clicked anywhere in Android's Settings in the last 3 s, that click can be used, once: lord-server knows that there
  was a real click in that window, not on which row. The result is still that one page.
- **Trick the person into clicking the row** (a window drawn over Settings): LordOS's Bluetooth page opens. It changes
  nothing by itself; that is the most this channel can do.
- **Take over Android completely (its root):** it can forge everything except a real click in the Settings window. After a real click in
  Android's Settings, it could open that one page, at most five times a minute.

### Size

About 60 lines in lord-server with a unit test for the gate, about 120 in the image (Settings, the service, the
composer), one line in lord-droid. About 6 agent-hours with its tests, not counting the image build.

Text proposed for `AGENTS.md`, for the maintainer to approve:

> **Android may ask for one LordOS page (Settings → Bluetooth).** An `xdg_activation_v1` token request with the app id
> `org.lordos.open.bluetooth`, from the `lordos.android` security context only, naming the mapped, focused window of
> `com.android.settings` and a serial lord-server sent it for a person's release or Enter at most 3 s before (once per
> serial, never an agent's input), opens Settings → Bluetooth; one every 3 s, five a minute. No argument, no other page, no
> answer. A second page is a new exception.

## 2. A virtual Bluetooth adapter

### What it must keep

- An app never sees or uses a device the person didn't allow **for that app**.
- Keyboards, mice, controllers, headphones, speakers and security keys are never offered, whoever asks. LordOS refuses
  them on its side, by service (HID `0x1812` and `0x1124`, the audio and LE Audio services, FIDO `0xFFFD`), by device
  class and by appearance; a device that offers several services is refused if one of them is on the list.
- Android's root is not trusted. What LordOS enforces on its side must hold even if Android is taken over.

### Three ways

**A. An emulated controller.** Android keeps its own Bluetooth stack, already in the image
(`/apex/com.android.bt`), and talks to a pretend Bluetooth chip. A program of ours answers as the chip *and* as each
device's radio, and turns it into BlueZ calls.

**B. A Bluetooth service of ours in the image.** Android's Bluetooth app is replaced by a small one that gives apps the
same interface (`IBluetooth`, `IBluetoothGatt`, `IBluetoothScan`) and forwards each operation to LordOS, which does it
with BlueZ.

**C. A second USB adapter given whole to Android.** Android's own stack drives a real, separate adapter.

| | A. Emulated controller | B. Our service over BlueZ | C. Second USB adapter |
|---|---|---|---|
| **Works** | BLE devices (GATT) and scanning. Classic serial only with a lot more work. Being a device for others, and LE Audio: no | BLE devices and scanning; classic serial (car readers, receipt printers) as a second step through BlueZ's `ProfileManager1`. Being a device for others: no | Nearly everything Android can do, audio included |
| **Needs from the person** | nothing | nothing | buying an adapter |
| **Who can tell which app asks** | nobody at this level: the chip sees devices, never apps. A permission per app would need changes in Android's stack too | the service: Binder gives it each caller's uid | nobody in LordOS |
| **The device rule** | LordOS can enforce the list for *Android as a whole*. The permission for each app is only Android's own | LordOS enforces a list of device **and** app. The app's name comes from our service in the image, so a taken-over Android could use every device lent to any Android app, and no other | **Can't be kept**: the radio hears everything around and can pair with headphones and keyboards. Switching those profiles off is only a setting inside Android |
| **What Android can attack in LordOS** | the largest surface: a parser for HCI, L2CAP, ATT and pairing | small: about 20 fixed messages | the kernel's USB or HCI socket layer |
| **Effort** (agent-hours, the unit of LordOS-bridge `docs/PHASES.md`; estimates) | 90–120 | 45–65, and 15 more for classic serial | 20–30 |
| **Licences** | our code; RootCanal, Android's own chip emulator (Apache-2.0, in the tree at `tools/rootcanal`), could be a base. BlueZ's emulator is GPL/LGPL: not copied | our code; BlueZ is used over D-Bus, never linked | Android's own service for a kernel adapter (Apache-2.0, `hardware/interfaces/bluetooth/aidl/default`) |
| **Upkeep with each Android** | lowest: the interface to the chip (`IBluetoothHci`) didn't change between the 16 and 17 trees | medium, see below | low |

**How much B's interface moves.** Measured between our two pinned trees, LineageOS 23.2 and 24.0:

| | 23.2 | 24.0 |
|---|---|---|
| Methods in `IBluetooth` | 115 | 116 |
| `IBluetoothGatt` | 35 | 39 |
| `IBluetoothScan` | 12 | 11 |
| `IBluetoothGattCallback` | 16 | 17 |

A service of ours has to answer all of them, but most answers are "not supported"; about 50 do something. The inside of
Android's Bluetooth app moves much more: between the two trees the `gatt` folder (9,083 lines in 23.2) differs in 4,015 lines
and `le_scan` (7,791) in 4,262, with parts rewritten in Kotlin. So a variant of B that keeps Android's app and replaces
only its native layer was left out: it would be redone with every Android version.

**What B doesn't give.** Apps that must see *every* device around (beacon scanners, contact tracing, "find my tag") won't
work, on purpose. Neither will apps that make the phone act as a device, nor battery-saving scans that wake an app when
Android is paused.

### Recommendation: B, starting with BLE

It is the only one of the three where LordOS can keep a permission **for each app** on its side, and the one with the
least to attack. A is cheaper to maintain, but it is twice the work, it puts a radio-protocol parser in front of Android,
and it still can't tell apps apart. C is the quickest and breaks the main rule; it could be offered some day as an expert
option with its own warning, never as the answer.

### How B would work

1. An app starts to look for devices. LordOS shows a chooser: "*App* wants to use a Bluetooth device", with the devices
   nearby that may be offered. The person picks one or cancels. Only a chooser LordOS draws counts; an agent can't answer
   it.
2. From then on, that app's search finds that device and no other. An app with nothing allowed finds nothing, as if the
   room were empty; it isn't told that others exist.
3. The permission is remembered as *app + device* and shown in Settings → Android with a "Take back" button. Taking it
   back closes the connection at once. Removing the app forgets it.
4. The microphone's pattern is followed: off by default, a sign in the bar while an app is connected.

Pieces, each with one job:

- **In the image:** `LordOSBluetooth`, in the place of `Bluetooth` in the `com.android.bt` module, signed with the image's
  `bluetooth` key. It checks Android's own "Nearby devices" permission, takes the caller's uid from Binder, and keeps
  the services Android itself hides from apps (HID, FIDO, LE Audio) hidden. Android's native stack leaves the image.
- **Between them:** one socket, bound into the container as the sound one is, reachable only by Android's `bluetooth`
  user. Fixed messages with length limits: search on and off, connect, disconnect, list services, read, write,
  subscribe, set packet size, signal strength.
- **On LordOS's side, a small helper** that only checks and passes on those messages: no D-Bus, no files, no network,
  sandboxed like the sound filter. A bug in it reaches nothing else. The gate that decides (allowed app and device, the
  never-list, rate and number of connections) is in **lord-server**, which already talks to BlueZ (`hw/bt.c`) and holds the
  pairing prompts. The helper must never get BlueZ's bus: any program on it can use every paired device.

Order: (1) the gate, the list and the chooser, tested against BlueZ's virtual controller as Settings → Bluetooth was;
(2) the service in the image, with reading, writing and notifications; (3) a round with real devices: a heart-rate band, a
scale, a watch; (4) classic serial, only if somebody needs it.

Not known until it is tried: whether popular watch and scale apps accept a search that finds a single device; whether
they insist on Android's own pairing; whether BlueZ's cached list of services is enough for devices that update their
firmware over Bluetooth.

## 3. What has to be approved

For image b27:

1. **Clicking "Connected devices" in Android's Settings opens LordOS's Bluetooth page.** Only after your own click there,
   only that page, a few times a minute at most. Nothing from Android is shown or saved.

For later, the virtual Bluetooth (B):

2. **Android apps may use a Bluetooth device that you pick**, one app and one device at a time, from a LordOS window. Off
   until you pick. You can take it back at any moment.
3. **Never offered:** keyboards, mice, controllers, headphones, speakers and security keys. There is no switch to change
   that.
4. **An app sees only the devices you gave it**, so apps that need to see everything around won't work.
5. **If Android itself were hacked**, it could reach the devices you gave to *any* Android app, and none of the others. This
   is the risk you'd accept.
6. **A new small program** in LordOS that carries those messages, closed off from everything else, and **a new Bluetooth
   piece in the Android image** in place of Android's.
7. **The time:** about 45–65 agent-hours, plus a round with real devices that you'd have to have at hand.

Not part of this, to be decided apart: game controllers for Android apps and games.
