# Game controllers for Android games

**Approved on 2026-12-24 as option (c). LordOS's side and the launcher's are built, and the Android image's is written and tried; no image has it yet**
([section 11](#11-what-is-built)), so no controller reaches Android today, by USB or Bluetooth. This document compares the ways to do it
and says why this one.

Each statement says where it comes from: **measured** (on a throw-away virtual machine, [section 3](#3-what-was-tried)), **read** (in
the source, Android 17's pinned tree or Linux 6.12) or **guess**. No real controller was used, and the recommended way
hasn't been built: what was measured is (a), part of (b), and what they have in common with it.

## 1. The short answer

- **Recommended: (c)**, a private line from LordOS to Android's own input reader. LordOS reads the controller and passes on
  only what it does while an Android window is in front. Android sees a normal controller with its real model. No device
  enters the container and root makes none.
- **Not (a)**, handing over the real device: Android read it with a LordOS window in front and with the screen locked
  (measured), and LordOS couldn't take it back.
- **(b)**, a virtual controller made in the kernel, gives games nearly the same. It is the plan B: it needs root to create
  input devices, and it puts a device node in the container. **In the test, a leftover node let Android's root type into a
  LordOS window.**
- **(d)**, buttons that press the screen, is a later addition for games with no controller support. It replaces nothing.

- **A DualSense makes b26's Android crash over and over**, by any way that shows it as what it is, because of one line
  in a file. Removing that line fixed it in the test. This goes first, whatever else is decided.

## 2. How things are today

### Linux games, Flatpak, Steam and Machines

LordOS has no rule or permission of its own for controllers. **Read:**

| Who | How a controller reaches it | Permission |
|---|---|---|
| Linux games | they open `/dev/input/event*` themselves | the person's Unix group `input`, and nothing else |
| Flatpak games, Steam | the same, if the app's own metadata asks for all devices or input | the same group. The firewall's "no USB" covers `hidraw` and raw USB, not these nodes |
| Machines | the whole USB device goes into the machine (`vm-usb-allow`) | the person picks it. A Bluetooth controller can't go this way |
| Web apps | not at all: our web engine is built without controllers | none |
| lord-server | ignores them: `lord-sessiond` lends keyboards, mice, touchpads and tablets, not controllers | none |

Two things follow, and neither is Android's:

- **The first user is in group `input`; people added later in Settings are not** (`users_admin.c` says so on purpose). So
  controllers don't work in Linux games for them (measured with an account made by `useradd`, which isn't in the group: it can't open a controller). The design below
  doesn't use that group.
- **`hidraw` stays closed** for controllers (measured: root only), because LordOS's sessions aren't logind seats. Steam therefore gets the
  kernel's view of a DualSense, without what only `hidraw` gives (adaptive triggers).

### Android

The container has no input device. Its screen program receives Wayland touch, keys, pointer and pen, and writes them into
four pipes in Android's private `/dev/input`. Android's input reader (`EventHub`) has a Waydroid patch that treats those
pipes as devices. There is no fifth pipe for controllers.

## 3. What was tried

On a throw-away virtual machine: Debian 13 with LordOS 0.8.10.4 and Android image 17.0+b26 from the public packages, no
graphics card. Both controllers were imitated below the kernel's drivers (`/dev/uhid`), so **the real `hid-playstation` and
`hid-nintendo` made their devices**, with their names and ids. The Xbox and the generic one were plain `uinput` devices. By hand and as root,
their nodes were put into the running container, as (a) would do. A small test app wrote down what Android gave it.

| Question | Result |
|---|---|
| Does an Android app get a controller once its node is there? | **Yes**, with no change in the image for the Pro Controller: every button pressed (all but the right stick's click), both sticks, the d-pad, battery, and rumble back to the driver. Plugging in and out was seen at once |
| Two at the same time | yes, numbered 1 and 2 |
| Xbox Series by Bluetooth (`045e:0b13`) | a full gamepad, with the buttons and axes we gave it. The generic joystick (`0079:0006`), the same way, is a joystick with buttons "1, 2, 3…" |
| DualSense | **Android's main process died again and again**, for as long as the node was there: `Kernel configs could not be fetched`, in `KeyLayoutMap::load`. Without that line in the file: the buttons, the sticks, L2 and R2 by degrees, and rumble. The touchpad's click and the mute button reach no game |
| A LordOS window in front, (a) | Android's app went on getting the presses |
| Screen locked, (a) | the d-pad reached the app; the button pressed just before it wasn't seen |
| Android paused, (a) | nothing then, and **the press arrived 3 s late**, when it woke up |
| Can an app open the node? | no, permission denied |
| Can Android's root? | yes: it pressed a button that a Linux program then read, and it took the controller for itself: the Linux program then printed no presses |
| **A node left behind** after unplugging, and a keyboard plugged in | the keyboard got the same number. Android's root **typed "xxxxx" into LordOS's Help search**. It read none of the keys, because LordOS holds the keyboard for itself. We left both the node and the filter's permission on purpose: this shows what a failed clean-up costs, not that cleaning up can't work |
| Two Android windows | buttons and the d-pad (which Android handles like a stick) went to the one in front, 7 times of 7 |
| (b), a copy made with `uinput` | works, rumble too. The person's programs could read both the real one and the copy |
| (b), and nobody answers a rumble | the app hung inside `vibrate`, and Android closed both test apps as "not responding" after 5 and 10 s |
| (b), closing the gate with the stick held | the app saw it centred |
| An injected button (`input gamepad`) | arrives from device **-1**, which is in no list |

**Delay.** Inside the kernel, a press read directly took 9 µs (half of 4,000), and through a copying program 43 µs, 262 µs at the
99th percentile and 4.2 ms at worst. The test app got its presses about 1 to 5 ms after they were made, direct or copied alike. A
game drawing 60 pictures a second has 16.7 ms for each, so the extra step doesn't decide anything.

## 4. The maintainer's two controllers

What the kernel makes of each (**read**, `hid-playstation.c` and `hid-nintendo.c`):

| | DualSense (PS5) | Switch Pro Controller |
|---|---|---|
| Ids | `054c:0ce6`; the driver adds `0x8000` to the version | `057e:2009`; the same |
| Input devices | three: the controller, `… Motion Sensors`, `… Touchpad` | two: the controller and `… (IMU)`, its motion sensors |
| Buttons | Cross is the bottom one, Circle the right one | the bottom one is **B** and the right one **A**; the left one is **Y** and the top one **X** |
| Triggers | L2 and R2 measure how far they are pressed | ZL and ZR are only on or off, as on the real console |
| Rumble | yes, the simple two-motor kind. The adaptive triggers and fine haptics aren't in the kernel's input device | yes |
| Battery and lights | battery in steps of about 10 %; light bar and player lights | battery in five steps; player lights |
| USB and Bluetooth | the same three devices either way | the same two; the name the controller gives itself can differ |

What Android expects (**read**, its key layout files):

- **Android goes by position, not by the letter printed.** The bottom button is `BUTTON_A` on every controller. So on the
  Pro Controller, the button that says **B** acts as A and the one that says **A** acts as B; the same with X and Y.
  Phones do this too. A "swap A/B and X/Y" switch, per controller, belongs in LordOS's Settings; off by default.
- **The Pro Controller's file fits** what the kernel sends: buttons, sticks, `BUTTON_L2`/`R2` as buttons, the capture
  button as `BUTTON_C`.
- **The DualSense's file has a trap.** Its first line asks for a kernel built with `CONFIG_HID_PLAYSTATION`, and
  Android looks for that in `/proc/config.gz`, which Debian's kernel doesn't have. The code doesn't answer "no" then: it
  calls `LOG_ALWAYS_FATAL`, inside Android's main process. The DualSense Edge (`0df2`) has the same line; no other file
  does. **Measured: Android restarts in a loop.** It touches (a), (b) and (c) alike, so the image has to change those two files. The
  fallback file Android has is no way out: it is for another numbering, where Cross would be read as Square.
- **The DualSense's touchpad already works as LordOS's touchpad** (`input.c` takes any device with a touchpad's
  features), so it moves the pointer, over Android too (measured). Nothing more is planned for it.

Other controllers (**read**): Android has files for the wired Xbox ones (360, One, Series: `045e:028e`, `02ea`, `0b12`…) and
for PlayStation 3 and 4. A Series controller over Bluetooth (`0b13`) and most generic ones have none and use Android's
general file, which follows Linux's standard numbering. Old generic joysticks number their buttons "1, 2, 3…", and games
often ask the person to assign them, as on a phone.

## 5. The four ways

**(a) The real device's node** in the container. **(b) A virtual controller** made with the kernel's `uinput` by a small
part of `lord-droid`; lord-server feeds it and its node goes into the container. **(c) A line to the input reader**: a
private socket between lord-server and Android's `EventHub`, which already takes four pipes the same way. **(d) Buttons
to touches**, done in lord-server.

(c) has a cheaper-looking variant, a service in the image that *injects* events with Android's `injectInputEvent`. It was
left out: injected events come from no listed controller (measured), and games usually look for one in the list first (a guess: no
game was tried). Android's own way of making a virtual gamepad (`VirtualGamepad`) uses `uinput`, which the container must
never have.

**Why not the Wayland connection Android already has?** It would need nothing at all from root. But the controller would go through
one more program, Android's screen composer, which today only writes one way into pipes with fixed identities. It would need a
protocol of our own, a pipe per controller, their descriptions, and a way back for the rumble. The socket has one
step, both ways. If the new verb on root's side were not wanted, this is the way to go, for about 8 hours more (a guess).

| | (a) Real node | (b) Virtual, `uinput` | (c) Line to the input reader | (d) Touches |
|---|---|---|---|---|
| **Buttons, sticks, triggers** | all | all | all | only what the person maps |
| **Model the game sees** | the real one | the real one | the real one | none: a finger |
| **Rumble** | yes | yes, but Android *waits* for the answer: if ours hung, games would be closed (measured) | yes, a small message back, never waited for | no |
| **Battery, lights** | yes, from `/sys` | no | battery possible later; lights no | no |
| **Motion sensors** | yes | possible later, a second device | possible later, a second device | no |
| **Several players, plugging in and out** | yes | yes; each one changes the device filter and the node | yes, a message | one |
| **USB and Bluetooth** | equal: the kernel gives both the same way | equal | equal | equal |
| **Extra delay** | none | about 0.03 ms (measured) | one socket: about the same (a guess) | none to speak of |
| **Focus and lock** | not respected (measured) | the gate of section 7 | the gate of section 7 | only the window in front, as a finger |
| **An agent's input** | no part of LordOS to stop or count it | the gate counts it as the person's | the same | must be marked as the person's, never an agent's |
| **Root** | opens the filter and makes a node each time | the same, **and** may create input devices | one closed verb on the control socket that exists | nothing |
| **Kernel, device filter** | the filter lets `/dev/input/eventN` in | the same | nothing | nothing |
| **Image** | the DualSense files | the same | the same, and about 250 lines in `EventHub` | nothing |
| **Upkeep with each Android** | small | small | medium, below | none |
| **Licences** | none new | ours | ours; the patch is Apache-2.0, as Android | ours |
| **Effort** | 12–16 h | 35–45 h | 40–55 h | 25–35 h more |

Hours are agent-hours, the unit of LordOS-bridge's `docs/PHASES.md`, without image builds. They are **guesses** from the
size of like work: the virtual Bluetooth's estimate, and the four pipes' patch (about 150 lines).

**Sticks with two Android windows.** Android's image sends *keys* to the app whose LordOS window is in front, but leaves
*sticks* to Android's own idea of the focus (**read**, Waydroid's patch 0033 is for keys only). In the test they always agreed, about a
second after changing windows; sooner wasn't tried. If they ever don't, the same patch can cover sticks in a few lines; it goes in the test plan.

**Upkeep of (c), measured between our two pinned trees.** `EventHub.cpp` changed in 218 of its 3,300 lines from Android 16
to 17. The existing pipes' patch changed in 14 lines over the same step, and in 83 since Android 13. Ours would sit next
to it.

## 6. What a hostile app could do

| | (a) | (b) | (c) | (d) |
|---|---|---|---|---|
| **An app reads the controller without focus** | an app can't open the node, but Android itself gives the presses to its last app, **with LordOS in front too** (measured) | no: nothing is sent then | no, and there is nothing to open | no |
| **An app fakes a controller for another app** | no, needs Android's system | the same | the same | no |
| **Android taken over (its root): reads with LordOS or another app in front** | **yes, always, locked too** | no: nothing is sent then | no | no |
| **… gives itself the controller alone, or fakes its buttons for Linux games** | **yes, both** (measured) | only on the virtual one | no | no |
| **… reaches another device** | **yes**, below | **yes**, below | no | no |
| **LordOS can take it back** | **no**: an open device stays open | yes, by removing the virtual one | yes, by closing the line | yes |
| **Who else sees the virtual one** | – | any program in group `input` (measured): Steam would see two controllers, unless a rule hides one | nobody | – |

- **Reaching another device.** The filter and the node know a device by a number, and the kernel gives a freed number to
  the next device plugged in. Unplug the controller, plug in a keyboard, and a node left behind is the keyboard.
  **Measured:
  Android's root then typed into LordOS.** Whoever can type into LordOS can do nearly anything the person can. (b) can avoid it by never leaving a number free while the filter allows it, but it has to be right every
  time, also when something crashes.
- **The serial number.** A Bluetooth controller's serial is its address. LordOS wouldn't send it on the line.

## 7. The recommended design

### The path

```
controller → kernel → lord-sessiond (lends it) → lord-server (the gate) → socket → EventHub → the game in front
                                                        ↑ rumble only ←───────────┘
```

1. **`lord-sessiond`** also lends controllers to the session in front, when it asks, marked as such, and takes them back on a session
   switch or a text console with `EVIOCREVOKE`, as it does with keyboards. This is what makes it work for people who
   aren't in group `input`.
2. **lord-server** never grabs a controller, so Linux games and Steam go on as today. It asks for them only while an
   Android window is open, and passes it on only through the gate below. At most 4 controllers.
3. **The socket.** `lord-droid` makes it at start in Android's private `/dev`, for Android's `system` user only, and gives
   lord-server its listening end through a new closed verb, `pads`, on the person's control socket. No path, argument
   or device number travels.
4. **EventHub** connects, and gets one description per controller: model, name, buttons and ranges, plus a made-up serial
   (`lordos-pad-1`…`4`). From there Android's own code decides what it is and which layout to use.

### The messages

Fixed sizes, checked on both sides. To Android: *controller here*, *controller gone*, *event* (type, code, value, time).
From Android only one: *rumble* (which one, two strengths, up to 5 s). lord-server drops anything else, takes at most 50
a second, and stops the rumble itself when its time ends or the gate closes. Only gamepad buttons and axes can be
described or sent: never a letter, a volume key or a pointer.

### The gate

All of this must hold, or nothing is sent:

- the window with the keyboard belongs to the `lordos.android` security context (`droid_client`), never known by its name;
- the screen isn't locked, no LordOS password prompt or menu has the keyboard, and the session is the one on the monitor;
- the switch in Settings → Android is on, and the community themes and apps have no way to read or change any of it.

**When the gate closes**, Android gets every button up and every stick centred, and the rumble stops. **When it opens**, a
button already held doesn't count until it is pressed again. Android paused or stopped has no window, so nothing is sent.

**Agents.** Hands, Alma, `lordos-mcp` and the remote desktop get no way to press a controller's button. **What this doesn't
stop:** a program running as a person in group `input`, an agent with a terminal included, can write into a controller's
node, as it can for any Linux game today, and LordOS would take it for the controller. So a controller's press is never
proof that a person is there: it makes an agent wait 3 s and keeps the screen awake, and never answers a question, unlocks
or allows anything.

**Machines.** A USB device can't be given to a machine while any program holds its input node (`vm.usbInputInUse`, **read**).
So LordOS asks `lord-sessiond` for the controllers only while an Android window is open, and gives them back when the last
one closes. With one open, Machines says that the controller is in use. A DualSense by USB should already be refused today,
because its touchpad is LordOS's (**read**, not tried).

**A known limit.** A Linux game or Steam open behind Android sees the same presses, as it does today behind any app.
Taking the controller for Android alone would leave the other game with a button stuck, so it isn't done. For Steam the
answer is its own setting, "Desktop layout".

### Settings

Settings → Android → **Game controllers**: a switch, **on** by default (the keyboard needs no permission either, and only
the window in front gets it), the controllers connected, and "Swap A/B and X/Y" for each. A person-only page, as today.

### Order of the work

| # | Step | Agent-hours |
|---|---|---|
| 1 | Image: the two DualSense files, and no crash if a layout asks for the kernel's list | 3–4 |
| 2 | `lord-sessiond` lends controllers; lord-server reads them behind the gate; tests of the gate with fake devices | 12–16 |
| 3 | The messages: one C file used by both ends, with a unit test and a fuzzer; the `pads` verb | 7–10 |
| 4 | `EventHub`: controllers from the socket, and rumble back | 9–13 |
| 5 | Settings page, all languages, docs, end-to-end test with simulated controllers, security review | 8–11 |

About **40–55 hours** (the steps add up to 39–54), one image build and then the maintainer's test. Later, each on its own: battery (4–6 h), motion
sensors (5–8 h), (d) for games with touch only (25–35 h: the editor that places the buttons is most of it).

If step 4 goes badly, (b) reuses steps 1, 2 and 5.

### Text proposed for `AGENTS.md`

> **Game controllers for Android (option (c), docs/ANDROID-CONTROLLERS.md).** `lord-sessiond` also lends the session in
> front, while it has an Android window open, its game controllers (`input_is_gamepad`: `BTN_SOUTH` or `BTN_JOYSTICK` with a stick or a hat, and no letters,
> pointer buttons or touch), revoked like the rest. lord-server never grabs them, never passes them to JavaScript, an app, Hands or
> the remote desktop, and forwards them only to Android's input reader, over the socket `lord-droid` makes for Android's
> `system` uid and hands over with the control socket's closed verb `pads` (no argument). Forwarded only while the window with
> the keyboard is a client of the `lordos.android` security context, unlocked, on the monitor, with no system prompt, and with the
> person's switch on; on closing, everything is released and centred. At most 4; only gamepad keys and axes; a made-up
> serial, never the real one. From Android it takes one fixed message, rumble (magnitudes and at most 5 s, 50 a second).
> The container still gets **no** input device node, no `uinput`, no `hidraw` and no change of its device filter. Hands,
> Alma, `lordos-mcp` and the remote desktop have no way to press one, and a controller's press never counts as proof of a
> person: it answers no prompt and allows nothing. A touch mapping, motion sensors or battery are new entries.

## 8. Test plan for the maintainer, with the DualSense and the Pro Controller

For when there is something to try. Nothing before that. About 20 minutes for each controller.

Before: install **Gamepad Tester** or a similar app from Settings → Android's store, and one Android game with controller
support. LordOS will say which versions are needed.

1. **Cable.** Connect the DualSense by USB. Settings → Android → Game controllers shows its name.
2. Open the tester. Press each button once, then move each stick in a circle. Each should light up **once**. L2 and R2 should
   fill little by little on the DualSense, and only go on or off on the Pro Controller.
3. On the **Pro Controller**, press the button that says **B**: the tester should say **A**. That is right. Now turn on
   "Swap A/B and X/Y" and try again: B should say B.
4. **Rumble.** Use the tester's vibration button. It should shake, and stop by itself.
5. **Focus.** Hold a button, and click a LordOS window. The tester should show the button released. Press more buttons:
   nothing should move in Android. Go back: it works again.
6. **Lock.** Lock the screen, press buttons, unlock. Nothing should have happened in the game.
7. **Unplug** in the middle of a game and plug in again. The game should notice both.
8. **Bluetooth.** Remove the cable, pair it in Settings → Bluetooth (DualSense: hold PS and Create until the light blinks;
   Pro Controller: hold the small button next to its USB socket) and repeat 2, 4 and 5. Say if it feels slower than by cable.
9. **Two Android windows.** Open two apps side by side and go from one to the other: buttons *and* sticks should always go to
   the one in front.
10. **Both at once.** Connect the two. In a game for two, each should move its own player.
11. **Linux too.** With Android closed, open a Linux game or Steam: both controllers should work as they do today.
12. Play your game for ten minutes. Say if anything felt late, stuck or doubled.

For anything that fails: which controller, cable or Bluetooth, the step's number, and what you saw.

## 9. What has to be approved

**Recommended: LordOS reads the controller and tells Android what you press, only while an Android window is in front.**
Android never gets the controller itself. To approve:

1. **Android games may use your game controllers.** Only the Android window you have in front gets them, and nothing while the
   screen is locked. On from the start, with a switch to turn it off.
2. **LordOS reads the controllers itself** and passes on the presses. Until now it ignored them. Your Linux games and Steam
   keep working as they do. While an Android window is open, a USB controller can't be given to a virtual machine.
3. **A private line between LordOS and Android** just for this. Android never touches the controller, and all it can ask
   for is to make it shake for a few seconds.
4. **A change in the Android image**: a piece in its input reader, to be kept up with each new Android version. So it can't come
   before the next image.
5. **LordOS's own tools for agents can't press a controller's buttons.** A program you run yourself, or an agent with a terminal,
   could still pretend to be one, as with any Linux game today. So a controller will never be able to answer a LordOS question.
6. **The time:** about 40–55 agent-hours, one image build, and your test with the two controllers.

To decide apart, whenever you like: buttons that touch the screen, for games without controller support; and whether people
added in Settings should also get controllers in Linux games.

## 10. What wasn't tried

- **The recommended line itself.** Android's side of it hasn't been written or compiled. What speaks for it is that keyboard,
  mouse, touch and pen already come in through the same reader, by pipes, in the same patch.
- A real controller, by cable or Bluetooth, and real Bluetooth delay. The imitated "Bluetooth" Pro Controller only had the
  Bluetooth id; the DualSense was imitated as USB only.
- A real game, and any game with anti-cheat. Only our test app was used.
- Xbox controllers with their own driver (`xpad`), the DualSense Edge, PlayStation 4, and Joy-Cons (a pair is two
  devices, and nothing here joins them).
- Giving a controller to a virtual machine, before or after this.
- Motion sensors in Android, the lights, and more than two controllers.
- Steam or a Flatpak game: their row in section 2 is from the code, and from a program of the person's opening the node.
- (d), beyond thinking it through.

## 11. What is built

| Part | Where | Checked |
|---|---|---|
| The messages, one file for both ends | `server/src/droid/padproto.h` | `build/padproto-test`: every refusal, and 3 million random messages |
| lord-server's end: the gate, release and centring, rumble, the swap | `server/src/droid/pads.c` | `build/pads-test`, against an imitation of Android's reader |
| Which device is a controller | `server/src/inputkind.h` (`input_is_gamepad`, `input_is_made_up`) | `build/inputkind-test` |
| Lending them | `server/src/remote/monitor.c` (`sd_mon_pads`), `RP_PAD_ADD` | in the virtual machine |
| Settings → Android → Game controllers | `apps/settings/Android.jsx`, `sdk/androidsys.js` | the model's test, and in the virtual machine |
| `lord-droid`'s socket and the verb `pads` | LordOS-bridge | `build/ctl-test`, and in the virtual machine |
| Android's end | `server/src/droid/android/LordPads.h`, the image's own file | `build/lordpads-test`: this file and `pads.c` together, over a real socket |
| Its few lines in `EventHub` | a patch of the image, for the one after build 27 | compiled alone with build 27's own commands, and in the virtual machine, below. **In no image yet** |

**First, without the image's part.** In the virtual machine, with Android build 26 running, a small program inside its container
(`server/tests/padreader.c`) stood in for Android's reader. The DualSense and the Pro Controller, imitated below the kernel's drivers as in section 3, reached it with everything section 7 says: nothing with
a LordOS window or menu in front or the screen locked, all released on leaving, given back with the last Android window. An Android app, another
person's program and a second reader were refused, and so was a controller made with `uinput`. The line took 0.04 ms (the middle of 40 presses).

**Then with real Android.** Android's input library, built with the patch, was put over build 26's in the running container, with the DualSense's layout file
corrected as in build 27. A real app saw both controllers as gamepads, numbered 1 and 2, with `/dev/input` holding only the four pipes it had
before. Buttons, sticks, L2 and R2 by degrees, the d-pad, the swap and both rumbles worked; so did unplugging, another window in front, a text console
and coming back. From the press to the app it took 1.2 ms (the middle of 51), 4.2 at worst, and Android's main process never restarted.

Not tried: a real controller, a real game, a whole image, an Xbox controller through the line, more than two at once outside the unit tests.

Differences from the design:

- **Controllers made with `uinput` are never lent.** Asking one for a rumble can stop lord-server for as long as the program behind it
  wants, up to 30 seconds. A tool that remaps controllers that way won't reach Android.
- **The name Android sees is LordOS's own for that model** ("DualSense Wireless Controller", "Xbox Controller", or "Game controller"), never
  the one the device gives itself.
- **A stick that trembles is no activity.** Only a button or a clear movement keeps the screen on and makes an agent wait.
- **The controllers are asked for once Android's reader is on the line**, not at the first window, so with an older image Machines can always have them.
- A program run by the person can ask for the same line and stand in LordOS's place. It is the limit section 7 already names:
  a press is never proof that a person is there.
