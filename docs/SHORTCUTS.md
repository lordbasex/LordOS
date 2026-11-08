# Keyboard shortcuts

The desktop's shortcuts live in one place. A key goes first to `wl_key` (`server/src/wl/wl.c`), which
decides whether a focused Wayland app gets it, then to one dispatcher in the session
(`sdk/shortcuts.js`), which runs before every listener. A key it takes reaches nobody else, so one key
never fires twice.

## The dispatcher

`runtime/events.js` calls the filter set with `setKeyFilter` before any `addListener('keydown')`, and only
`startShell` sets it: an isolated app's process has no dispatcher. The tables:

- `BASE` in `sdk/shortcuts.js`: search, keyboard layout, clipboard, emoji, lock, quit, the media keys, and volume, mute, screen brightness and keyboard light (`sdk/hwkeys.js`), which `keygrab_system_key` keeps from apps (the other special keys: [below](#special-keys-and-buttons)). Each
  of those presses shows the new level in a brief indicator (`sdk/levelhud.js`): a rounded translucent panel near the
  bottom of the main display with a drawn icon (speaker or muted speaker, sun, keyboard light) and a bar of 16 segments.
  It stays 1.5 s after the last press, so a held key keeps it up, then fades out in 0.2 s, or just goes with Reduce motion.
  Both themes mount `<LevelHud />` next to `<DesktopHud />`; the login and lock screens don't.
  ❖Esc reads the selection of the window in front aloud and, pressed while reading, stops (`sdk/voice.js`,
  [VOICE.md](VOICE.md)); Settings → AI can turn it off. Linux apps never get a ❖ combination and Esc is a system ❖
  key, so it always reaches the desktop.
- A theme's table, given to `useShortcuts({ grabs, table, onSuperTap, appsPaste })` from its root component
  (`flowTable` in `themes/default/index.jsx`, `classicTable` in `themes/classic/index.jsx`).
- `addShortcuts(entries)` from a module: Screenshots and the Terminal's drop-down window. `runShortcut(id)`
  runs one of those from a table: Lord Classic's ❖⇧S is Screenshots' area capture.

Lookup order is modules, theme, base, and the first entry whose `when(e)` allows it wins. When none does the
key goes on to the listeners, so `when` is how a key stays with an app (⌃Space in the Terminal).

```js
{ id: 'minimize', keys: ['Meta+M'], run: minimizeFront, label: 'shell.shortcuts.minimize', group: 'windows' }
```

`run` is a function, never a command string. `keys` uses `Meta`, `Ctrl`, `Alt`, `Shift` and a key name. Letters
match what the layout produces, or the US position on a layout without Latin letters; other keys match
their position. `label` lists the entry in Settings → Keyboard (`shortcutList()`, read only), and `show`
replaces its keys there; an entry with no `label` is not listed. A held key runs once unless the entry says
`repeat: true`, and its repeats and its release are taken as well.

❖ pressed and released alone calls the theme's `onSuperTap`: Lord Flow's launcher, Lord Classic's start menu.

## The keys kept from apps

`server/src/wl/keygrab.c` holds fixed tables, one per theme, written at build time: keyboard keys only, each
a modifier set plus a letter or an evdev code. `wl_key` compares modifiers exactly, so ⌃Tab and plain ⌃Q
always stay with the app. The shell picks a table by name, `lord.wayland.grabKeys('flow' | 'flow-desktops' | 'classic' | '')`:
any other name is refused, and nothing can add a key. `lord.wayland` does not exist in an isolated app's
process (`js_broker_register`), which has no compositor to change either. `startShell` clears the table,
so a theme that asks for none keeps none.

| Table | Keys |
|---|---|
| `flow` | ❖Tab, ❖⇧Tab (hold), ❖M, ❖H, ❖⌥H, ❖⌥D, ❖,, ❖⌃← ❖⌃→ |
| `flow-desktops` | The same plus ⌃ ← → ↑ ↓: Lord Flow with Settings → Keyboard's Desktops arrows on |
| `classic` | ⌥Tab, ⌥⇧Tab (hold), ⌥F4, ⌃⇧Esc, ❖A, N, D, E, I, R, ❖⇧S, ❖ arrows, ❖1…9, ❖⌃D, ❖⌃F4, ❖⌃← ❖⌃→ |

A Linux app never gets a ❖ combination, so for ❖ the table matters to isolated LordOS apps: without it those
would receive the key and the theme would act as well. `system_meta_key` in `wl.c` still lists the ❖ keys
every theme keeps.

**Hold.** The switcher needs the modifier's release. After a *hold* key, every other key goes to the shell
until the modifier that started it is up, while modifier keys go to both, so an app keeps a correct
state whichever window ends up in front. A key pressed before the switcher opened still gets its release
in the app. With a fullscreen Linux app the switcher does not open and ⌥Tab stays with the app: a
fullscreen surface is presented above every layer.

## Special keys and buttons

(0.8.8.6, in development) A keyboard's media, sound, light, emoji, dictation, lock and app keys and a mouse's back,
forward and task buttons all work with no setup, and each one can be given another action per device in Settings →
Keyboard and Settings → Mouse & Trackpad, **Devices**. Phase 1 reads evdev only: no HID++, no hidraw, no new root
access ([drafts/HIDPP.md](drafts/HIDPP.md) is the design for phase 2).

**What lord-server does.** `on_input` (`server/src/main.c`) sends every key code to `js_key`: those below
`BTN_MISC` as before and, since 0.8.8.6, those from `KEY_OK` up (`KEY_EMOJI_PICKER` 0x249, `KEY_DICTATE` 0x24a,
`KEY_DO_NOT_DISTURB` 0x24f, `KEY_SELECTIVE_SCREENSHOT` 0x27a…), except a game pad's (`input_key_code`,
`server/src/inputkind.h`). Codes from `BTN_MISC` up never reach a Wayland app: no keymap has them. A mouse's
`BTN_SIDE`/`BTN_BACK` is button 3 (back), `BTN_EXTRA`/`BTN_FORWARD` button 4 (forward) and `BTN_TASK` button 5
(`input_aux_button`); a Wayland app under the pointer gets `BTN_SIDE`, `BTN_EXTRA` or `BTN_TASK`
(`wl_pointer`), whichever of each pair the mouse sent. Over LordOS's own UI they are no click: `runtime/events.js`
gives them only to `addListener('auxbutton')`, so a thumb button never presses, drags, focuses or closes a menu.
`keygrab_system_key` keeps the keys that name a desktop function from apps: the media row, mute, volume,
`KEY_MICMUTE`, screen and keyboard light (`KEY_KBDILLUMTOGGLE` too), `KEY_SYSRQ` and `KEY_PRINT`, `KEY_SCREENLOCK`,
`KEY_ALL_APPLICATIONS`, `KEY_SCALE`, `KEY_SEARCH`, `KEY_CALC`, `KEY_FILE`, `KEY_COMPUTER`, `KEY_MAIL`, `KEY_WWW`.
`KEY_BACK`, `KEY_FORWARD`, `KEY_HOMEPAGE` and F13–F24 stay the app's.

**Per device.** lord-server records each device's vendor and product (`InputDevice`) and, while it hands a key to
JavaScript, which device sent it: `lord.input.keySource()` → `'046d:408a'` (`''` for an on-screen tap, the remote
desktop or an input method). `lord.input.hidDevices()` lists the keyboards and mice with their `EV_KEY` and `EV_REL`
capabilities as `/proc/bus/input/devices` prints them (`input_list_json`, from what `add_device` read: no device is
opened again). `lord.wayland.claimKeys([{ vendor, product, code }])` (at most 64) names the keys the person gave an
action: such a key from that device is LordOS's even with an app in front (`keygrab_claimed`, set per key by
`keygrab_set_source`), and the same key from another device is not. A claimed mouse button goes to the shell alone,
as a key with its code (`js_button_key`). `keygrab_assignable` refuses every key that types or edits text, the
modifiers, Esc, the arrows and F1–F12; `lord.wayland` does not exist in an isolated app's process.

**What a key does** (`sdk/hiddevices.js`, rules in `sdk/hiddevicemodel.js`). The dispatcher asks, in order: Settings'
"Press a key…" capture; the person's choice for this key on this device; the tables above; and, for a special key
no entry took and pressed without modifiers, its default. The defaults (`SPECIAL_KEYS`):

| Key or button | Default |
|---|---|
| Play/Pause, Next, Previous, Stop | the player (`BASE`, when something plays) |
| Mute, Volume down/up, Brightness down/up, Keyboard light down/up | as before (`BASE`, with the level indicator) |
| `KEY_MICMUTE` | mutes or unmutes the default microphone, with a brief message |
| `KEY_KBDILLUMTOGGLE` | keyboard light off, or back to its last level |
| `KEY_SYSRQ`, `KEY_PRINT` | screenshot of the whole screen (❖⇧3) |
| `KEY_SELECTIVE_SCREENSHOT` | screenshot of an area (❖⇧4) |
| `KEY_EMOJI_PICKER` | Emoji & Symbols (❖.) |
| `KEY_DO_NOT_DISTURB` | Do Not Disturb on or off, with a brief message |
| `KEY_SCREENLOCK` | lock the screen |
| `KEY_ALL_APPLICATIONS` (`KEY_DASHBOARD`) | the apps: Lord Flow's launcher, Lord Classic's Start menu |
| `KEY_SCALE` | the Overview |
| `KEY_SEARCH` | Search |
| `KEY_CALC`, `KEY_FILE`/`KEY_COMPUTER`, `KEY_MAIL`, `KEY_CONTROLPANEL` | Calculator, Files, Mail, Settings |
| `KEY_WWW` | the default web browser |
| `KEY_DICTATE`, `KEY_VOICECOMMAND`, `KEY_ASSISTANT` | nothing: LordOS has no dictation (reading aloud and Live Speech are the opposite), but they can be given an action |
| `KEY_BACK`, `KEY_FORWARD`, `KEY_HOMEPAGE`, F13–F24 | the app's (Files goes back and forward with `KEY_BACK`/`KEY_FORWARD`) |
| Mouse back, forward | the Linux app under the pointer gets them; over LordOS, the app in front gets its Back or Forward key (Files) |
| Mouse task button | the Linux app's |

**Choices.** `settings.inputDevices = { 'vvvv:pppp': { keys: { code: action } } }` (no migration: a new key,
cleaned on every read by `cleanPrefs`, at most 32 devices and 64 keys each). An action is one of a closed list
(`ACTIONS`: the player, volume, microphone, brightness, keyboard light, screenshots, emoji, search, the apps, the
Overview, lock, Do Not Disturb, the clipboard, read the selection aloud, Live Speech, Back, Forward, the browser,
nothing), `app:<id>` (a LordOS app) or `shortcut:<id>` (an entry of these tables). There is no action that runs a
command or opens a path. Back and Forward given to a key or button are sent with `lord.input.tap`, so they reach
whatever has the keyboard (the on-screen keyboard's closed list takes `KEY_BACK` and `KEY_FORWARD`).

**Device profiles** (`assets/devices/profiles.json`, data only): which special keys a known device has, its icon,
notes for what LordOS cannot see without the maker's protocol, and a default that differs from the generic one
(an MX Keys' F20 is its microphone key, so it is claimed from the start). A profile matches by bus, vendor and
product first, then by a pattern over the evdev name. Only ids checked on a real device or in systemd's hwdb are
listed: MX Keys 046d:408a (receiver), MX Master 3 046d:4082 (receiver), MX Master 3S 046d:b035 (Bluetooth); the
names cover MX Keys S, Mini, Mechanical and MX Master 3 over Bluetooth. A device with no profile shows the catalog's
keys it declares (a keyboard) or its back, forward and task buttons (a mouse); "Press a key…" adds any other.

**What the Logitech pair declares** (decoded from `/proc/bus/input/devices` on the maintainer's machine, 6.12):
the MX Keys (`KEY=3f00033fff 0 0 483ffff17aff32d …`, 295 codes) declares the media and volume keys, screen and
keyboard light, `KEY_SYSRQ`, `KEY_CALC`, `KEY_COFFEE` (lock), `KEY_ALL_APPLICATIONS`, `KEY_SEARCH`, `KEY_SCALE`,
F13–F24, `KEY_EMOJI_PICKER` and `KEY_DICTATE`, but not `KEY_MICMUTE`, `KEY_DO_NOT_DISTURB` or
`KEY_SELECTIVE_SCREENSHOT`; hid-logitech-hidpp declares far more than the keyboard has. The MX Master 3
(`KEY=ffff0000 1000000000007 …`) declares `BTN_LEFT`…`BTN_TASK` and 0x118–0x11f, and `REL=1943`: X, Y,
`REL_HWHEEL`, `REL_WHEEL` and both high-resolution wheels. Its thumb wheel is `REL_HWHEEL_HI_RES`: lord-server sends
it to Wayland apps as the horizontal axis with `axis_value120` (positive is right) and to LordOS as `onWheel` with
`deltaX`. The gesture and wheel-mode buttons send nothing without HID++ (phase 2).

`build/keygrab-test` checks the system keys, `keygrab_assignable` and the claims; `build/inputkind-test` the
buttons, key codes and the bitmap text against the MX Master 3's line; `tests/hiddevice_test.mjs` the model with
both devices' real bitmaps; `server/tests/hidkeys_test.mjs` the dispatcher end to end over a stub `lord`.

## The app switcher

`sdk/appswitcher.jsx`, the same in both themes, with its rules in `sdk/switchermodel.js`, mounted by each theme inside its
`ThemeProvider`, in the overlay layer. Apps are grouped as the Dock groups them (`runningApps`), most recently used first. It
opens on the previous app, and the dispatcher gives it every key while open. While the modifier is held: Tab or → and ← move, ⇧Tab goes back, **1 to 9** go straight to an app,
**Z, the key under Esc, or ↓** move through the selected app's windows in a row below it (↑ goes back), Enter or letting go switches, Esc cancels. The keys go by position, so they're the same in every layout.
A Linux or isolated app's window in that row is its real surface, drawn smaller and live; a window the shell draws itself shows its app's icon.
Switching brings the app's top window, on this desktop if it has one. Listing apps from every desktop shows each one's desktop
name, and choosing one elsewhere jumps there. ❖\` and ❖⇧\` in Lord Flow go through the visible windows of the app in front on this
desktop.

Settings → Keyboard (`settings.switcher`): which keys open it (the theme's, ❖Tab, ⌥Tab or both; the grab profile gets `+tab-meta`, `+tab-alt` or `+tab-both`), apps from everywhere, this desktop or this display,
leaving out apps with everything minimized, numbers, the windows row, size, a look (System, Glass, Solid, High contrast, Custom colors) and apps that never show. In Lord Classic, when ❖Tab opens the switcher, the Overview moves to ❖W.

## Stopping a screen share

⌃⌥⇧Esc ends a share of the screen-sharing API ([SCREEN-SHARING.md](SCREEN-SHARING.md)). `on_input` in `server/src/main.c` handles it
in C, before any JavaScript, so it works with the shell hung. Only a physical key gets there: what the API, the remote desktop or the
on-screen keyboard injects takes another path and can't press it. With no share running the key goes on as usual.

## ❖ as Ctrl in Linux apps (Lord Flow)

With the `flow` table, ❖C, V, X, A, Z, F, T, W, N, L, R, P and S with no other modifier reach the focused Linux
app as Ctrl+key, or Ctrl+Shift+key if its `.desktop` lists the `TerminalEmulator` category (`sdk/wayland.js`
passes that with `lord.wayland.focus`). `send_remapped` follows `wl_send_paste`: only that client, with
Super taken out of the modifiers it sees, and the real press and release, so the app repeats on its own.
`wl_key` returns 2, which the shell receives as `forwarded`: nothing runs, but ❖ no longer counts as pressed
alone. So with a Linux app in front ❖L is that app's, and the screen locks with ❖⌃Q; ❖V pastes and the
clipboard is ❖⇧V. Isolated LordOS apps keep their real ❖ keys.

With `appsPaste` (Lord Flow) ❖V also goes to a LordOS app inside the session, where it pastes, and opens the
clipboard panel only with no window in front. Isolated apps never receive ❖V, so there it stays the panel.

## Desktops

`flowDesktopKeys` and `classicDesktopKeys` in `sdk/desktops.js` are part of each theme's table; [DESKTOPS.md](DESKTOPS.md)
has the keys. In Lord Flow ⌃ arrows are word movement in apps, so they are an option, on by default: off, their
entries stop applying and leave Settings → Keyboard's list (`listed`), and `useShortcuts` asks for the `flow` table
(its `grabs` can change while the theme runs), so the keys reach the apps. ⌃⇧ arrows always stay with the app.

A key pressed with no Linux app in front and released with one (the key that switched to its desktop) has its
release delivered to that app, and the dispatcher never sees it: a new press of a key still marked counts as a press.

## Testing

`build/keygrab-test` (`make -C server test`) checks the tables. Keys were tried on a VM with real key events
over a Linux app (Mousepad, foot), an app inside the session (Terminal) and an isolated app (Calendar).
