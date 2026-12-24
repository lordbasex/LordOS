# Android image b27: what goes in it

Android 17 b26 shipped on 2026-12-23. A new image has to be built, tested and signed, so changes are collected here and go
in one build. The graphics card comes first: it is a fix in LordOS, and what a real card shows may add to this list.

Order decided by the maintainer on 2026-12-24. **No image has been built with any of this.** The patches are on a local
branch of LordOS-bridge, `fix/b27-image`, not published.

## 1. First, without a new image

| # | What | Where | State |
|---|---|---|---|
| 1 | Android draws on the graphics card, with a safe way back to the processor | LordOS (`fix/android-gpu`) | in progress |
| 2 | Tried on a real AMD card, and the table in LordOS-bridge `docs/ANDROID.md` 9.3 filled in | a real computer | after 1 |
| 3 | Native OpenGL ES 1 games that show a black window with sound | the image: item 9 | cause found |
| 4 | **Android has no network on a Debian 13 with AppArmor** ([below](#no-network-on-debian-with-apparmor)) | LordOS or `lordos-bridge-android` | found, not fixed |

## 2. In the image

| # | What | Evidence | State |
|---|---|---|---|
| 5 | Settings closes on Connected devices, **Sound & vibration** and **Accessibility**, because there is no Bluetooth adapter. Any app can also close it by opening the volume panel or the pairing page | stacks below, b26 | patches written |
| 6 | "Connected devices" opens LordOS's own Bluetooth settings | the maintainer's idea; the way is in [ANDROID-BLUETOOTH.md](ANDROID-BLUETOOTH.md) | idea approved, way to be approved; hidden until then |
| 7 | Rows that do nothing in LordOS are hidden | [the sweep](#settings-page-by-page) | first group written and tried live on b26; second group to do |
| 8 | An app that crashes three times brings another app to the front | [cause](#an-app-that-crashes-raises-another), b26's only boot-check failure | patch written, tried on a test machine |
| 9 | A game whose drawing surface was made with the application's context never reaches its window (Tux Rider) | [below](#a-game-with-sound-and-a-black-window) | patch written |
| 10 | Android's sound service got stuck and kept most of a processor busy for over an hour | [below](#the-sound-service-got-stuck) | seen once, cause not known |
| 11 | Whatever the graphics card needs from the image | from 1 and 2 | open |

## 3. Design only

| # | What | State |
|---|---|---|
| 12 | A virtual Bluetooth adapter, for apps that talk to a device themselves (a watch, a scale, a sensor), with a permission for each app | designed in [ANDROID-BLUETOOTH.md](ANDROID-BLUETOOTH.md); to be approved before any code |

Game controllers don't reach Android either, by USB or by Bluetooth. That is a separate job, in no list yet.

## 4. Before it ships

- Built from the pinned sources and signed with the same keys, so apps and data stay.
- Upgraded from b26 with apps installed; the boot check; every Settings page; one round by hand on a real card.
- Publishing needs the maintainer's yes.

**What only a build can prove:**

- Items 5 and 9 on screen. The Java patches apply on the pinned lineage-24.0 tree. Compiled alone against b26's classes, they
  add no error to the ones the incomplete class list gives without them.
- What comes after the three crashes. On b26 the page closes at the first one, so a second problem behind it can't be seen.
- The hidden rows from the image itself, and that Settings' search no longer finds them. On b26 its search still lists
  Bluetooth and Battery.
- That an app opening `android.settings.BLUETOOTH_SETTINGS` gets a page and not a closed Settings.
- Item 8 inside a whole image; so far only the rebuilt composer was put into b26's.

## Settings, page by page

Test machine on 2026-12-24: Debian 13, LordOS 0.8.10.4, `lordos-android-image` 17.0+b26 and `lordos-bridge-android` 0.0.4 from
the public repository, no graphics card, Spanish (Argentina). Every entry of the first page was opened, and every row
inside each one; rows that only switch something were not pressed. The pages behind Sound, Accessibility and About, which
can't be reached or read the same way, were opened directly as root. A page that was late was opened again before it was
listed here.

### Closes Settings: fix

| Page | Stack (from the dropbox and the crash log) | Patch |
|---|---|---|
| Connected devices | `BluetoothUtils.isAudioSharingSupported` (739) ← `isAudioSharingUIAvailable` ← `ConnectedDeviceDashboardFragment.onAttach` (94): `BluetoothAdapter` is null | frameworks/base 0008 |
| Sound & vibration; also the volume panel | `LocalMediaManager.registerCallback` (120) ← `MediaOutputPreferenceController.onStart` (130): without Bluetooth, `InfoMediaManager` was never made | frameworks/base 0010, Settings 0001 |
| Accessibility | `AccessibilitySettings.onAttach` (197): `AccessibilityHearingAidPreferenceController` is null, because its constructor needs Bluetooth | Settings 0002 |
| Bluetooth pairing (only by an app's intent) | `BluetoothPairingDetail.onStart` (119) | Settings 0003: it closes itself |
| Connection preferences, Previously connected, USB (behind Connected devices) | the first as Connected devices; `SavedBluetoothDeviceUpdater.forceUpdate` (60); `UsbBackend.getCurrentFunctions` (91) | the first by 0008; the others stay hidden with their parent |

### Empty, untrue or useless: hide

First group, in the recipe. Each was switched off on the running b26 and the row went away:

| Row | Why |
|---|---|
| Safety & emergency | an empty page |
| Battery | a stand-in: "42 %" and "there was a problem reading the battery meter" |
| Internet, Airplane mode, Hotspot & tethering | the network is LordOS's; there is no radio and no USB |
| System > System update | pressing it does nothing: LordOS updates the image |
| System > Reset | erasing Android is LordOS's job (Settings > Android). What the row does wasn't tried |
| System > Users | each person in LordOS has an Android of their own |
| Display > Screen saver | no screen savers in the image |
| Connected devices | until item 6 |

Second group, to do. They have no switch of their own, so each needs a small patch:

| Row | Why |
|---|---|
| Display > Brightness | opens a loose LordOS window, "System UI", with a slider that dims nothing |
| Display > Lock screen, Screen timeout, Rotation | LordOS locks and turns off the screen, and decides the window's shape |
| Display > LiveDisplay, Night Light | screen colour is LordOS's. Whether they change anything wasn't tried |
| System > Buttons, Status bar, System profiles | LineageOS pages for a phone's buttons and bar; neither is ever seen |
| System > Gestures | a power button Android doesn't have |
| System > Backup | the page itself says no account is being backed up, and offers only to change the provider |
| Notifications > Summaries, Organizer | they promise an AI on the device. Whether the image has a model wasn't checked |
| Notifications > Lock screen | as Lock screen |
| Security & privacy > Device unlock, Private space | ask for a lock screen nobody sees. Setting one wasn't tried: first check that it can't lock the person out |
| Location services: Wi-Fi and Bluetooth scanning | no radio |

### Keep

VPN, Private DNS; Apps and its pages; Notifications (the rest); Modes; Dark theme, Text and display size, Colour contrast;
Storage and its pages (Images, Videos and the like open Android's Files); Languages, Keyboard, Mouse, Date & time; About
(name, legal, model, version); Permission manager, Privacy dashboard; Location; Passwords; Accounts; the pages of
Accessibility, which open well on their own once the first one does.

## No network on Debian with AppArmor

On the test machine Android had no `eth0`, on every start. Debian's AppArmor profile for `pasta` stops it from reading
`/run/lordos-android/<uid>/ns/{user,net}`, so it exits ("Couldn't open user namespace"). With that profile set only to
report, Android had network at once. `/etc/apparmor.d/local/usr.bin.pasta` doesn't help: the profile doesn't include it. Not
checked: a LordOS installed from its ISO, and the maintainer's computer. It isn't the image's, and it matters more than
anything else here to a person it happens to.

## An app that crashes raises another

What the log of the failing round shows, step by step:

1. The app crashes and Android removes its task. SurfaceFlinger keeps its layers.
2. The next app opens, and those old layers are drawn once more. The composer ignored a removed task for only 5 s: the
   dead app got a LordOS window again exactly 5.00 s after it was removed.
3. LordOS gives that window the focus. Android removes the task for good, the window goes, and LordOS gives the focus to
   the other app, as it should.
4. The composer passes that focus on to Android, Android says "this app has the focus", and the composer takes it for the
   app's own wish and asks LordOS to raise it.

**Fix** (hardware/waydroid 0031): a removed task stays removed until Android names it again, with no time limit. With the
processor busy, b26 made that ghost window in 4 of 4 rounds and raised the other app in 1 of them. With only the composer
replaced, there was neither in 15 rounds (45 crashes).

## A game with sound and a black window

A `SurfaceView` made with the application's context, as Tux Rider does (`new MainView(getApplicationContext())`), is named
without its `TID:<task>`, and the composer drops layers it can't put in a window. Android draws the game correctly, on the
processor too; only its window stays empty. Seen on b26 in a test machine by the graphics card work. **Fix**
(frameworks/base 0009): the task is taken from the window the view is in; a view in a popup still asks its own context.
Tux Rider hasn't been run with it.

## The sound service got stuck

Once, during the sweep, one thread of Android's sound service (`writer`) used about 90 % of a processor for more than an
hour, with nothing playing. It was inside one write that never ended (`out_write` → `snd_pcm_writei` →
`snd_pcm_wait_nocheck`), and Android's mixer said "Blocked in write: yes", 70 minutes after its last write. Ending the
service cured it. The host was very loaded at the time. Likely, not proven: the sound plugin leaves its "ready" signal on
while it says it isn't ready, so the wait returns at once, for ever. That write has no deadline either, unlike the ones
fixed in b26.
