# Desktop extensions: a feasibility study and a design proposal

Status: **a study, written on 2026-12-03. Nothing here is built.** It is **not planned for 0.8.9.6.4** and has no
release assigned. Whether and when a first stage is built is decided after a small prototype and the community's
proposals (see [Recommendation](#recommendation)). Every step that lets third-party code do something new goes through
the maintainer's review and an AGENTS.md entry before it is built.

An extension, as meant here, is a package that adds one capability to one part of the desktop. It follows a closed set
of rules, like a community style does ([THEMES-GUIDE.md](THEMES-GUIDE.md), "Community themes"). Only the people who
want it install it, it changes nothing for anyone else, and an update of LordOS doesn't overwrite it. When LordOS
changes something an extension depends on, its author adjusts it.

The study started from pull request #319, which showed the menus of X11 Linux apps in the menu bar. The project had
already decided that Linux apps keep their own menus (issue #318), so the pull request was closed, with a promise to
study whether such a capability could be an extension.

## Verdict

- **A safe JS-only extension mechanism is feasible, but it is not small:** about 60 to 75 hours of work at the
  project's pace for stage 1, plus the maintainer's review of the new security exceptions.
- **It would not deliver pull request #319.** That feature is C code inside the display server and can't honestly be
  an extension.
- **Of the five community pull requests looked at, only #320 fits, and only in part.** Its trigger fits; its substance
  is a focus rule of the core.
- **Recommendation: don't build it for 0.8.9.6.4.** Publish the result, try the core idea in a prototype of 4 to 6
  hours, and schedule stage 1 for a later release if the community's proposals fit it.
- **Stage 1 doesn't need to wait for 1.0.** Anything with native code or a process of its own does, like apps from
  other authors ([ROADMAP.md](ROADMAP.md), "Before 1.0").

Not measured yet, and left for the prototype: the memory one QuickJS runtime per extension costs, and the time limits
per call proposed below.

## Which extension points are realistic

### What the code already has

The SDK already has registries that LordOS's own code uses. An extension point would be one of them, opened through a
closed API.

| Point | Where | Today | Realistic for stage 1? |
|---|---|---|---|
| Menu bar (status) item | `sdk/statusitems.js` `registerStatusItem(id, Component, order)`, drawn by `<StatusItems>` | Follows Settings → Desktop & Dock → Menu Bar. `sdk/appstatus.jsx` and `server/src/sec/statusitem.c` already draw a third-party item from data only: an icon, a title, an alert mark and a menu of at most 12 plain rows. | **Yes. The best first point.** |
| Window menu entry | `sdk/windowmenu.js` `registerWindowMenuItems`, `windowMenuItems(id)` | The SDK's own menu in every style that declares `supports: windowMenu`. | **Yes, cheap.** |
| Keyboard shortcut | `sdk/shortcuts.js` `addShortcuts`, `shortcutTaken`, `shortcutReserved` | Community styles already have the rule: each key needs ❖, ⌃ or ⌥ and never shadows a key every style shares. | **Yes, cheap.** |
| Settings | `theme.json` `options`, drawn by `apps/settings/ThemeExtras.jsx` | Declared choices and switches. No third-party code runs inside Settings. | **Yes, as declared options only.** A page of its own: no. |
| Desktop hook (a click on the wallpaper, the desktop menu) | `themes/default/index.jsx` (the wallpaper and its context menu) | Each style owns it, not the SDK. | **Yes, with work:** the SDK must own the hook, and a style opts in with a new `supports` word. |
| Desktop widget | `sdk/deskwidgets.jsx` `registerWidgetKind` | Kinds register, but their bodies are internal and need drawing of their own. | Stage 2. |
| Dock item | `sdk/dock.js` `registerDockMenu`, `registerDockActions`, `registerDockActivate` | Menu providers per app only. Each style draws its own Dock or taskbar; there is no generic item. | Later. |
| Files context action | `apps/files/index.jsx` `itemMenu`, `bgMenu` | Inside the Files app. It would hand the person's file names and paths to third-party code. | Later, and only as declared data. |
| Search source | `sdk/spotlight.js` `registerSpotlightSource` | The source's function receives every query typed. | Later: it is a stream of keystrokes. |

### What needs native code

Anything that speaks a protocol to other programs (a D-Bus service, X11 properties, a Wayland protocol), touches KMS,
DRM, input devices or sessions, or needs a new `lord.*` native is LordOS's own code under AGENTS.md. It is never an
extension.

### The community pull requests so far

| Pull request | What it changes | Would it fit a JS-only extension? |
|---|---|---|
| #319, app menus in the menu bar | 339 lines in `server/src/ui/sni.c` (a D-Bus registrar), hooks in `server/src/wl/xwm.c`, two natives in `server/src/ui/js_hw.c` | **No.** C code in lord-server. |
| #320, the desktop in front on a wallpaper click | `sdk/windows.js` (a new focus state), the keyboard rule in `sdk/wayland.js`, Flow's wallpaper | **In part.** The trigger (a click on the wallpaper) fits. The substance (no window holds the keyboard) is a focus rule of the core. LordOS builds it itself; with an option there, no extension is needed. |
| #321, the backlight event | A bug fix in `hw.c`, `display.c` and `kms.c` | **No.** A fix belongs in the core. |
| #322, scaled sizes for built-in panels | `kms.c`, mode setting | **No.** |
| #324, a session through logind | `hw/logind.c`, `hw/sysbus.c`, `main.c` | **No.** |

So the mechanism would not have taken in these contributions. Its value is for ideas still to come: bar items, menu
entries, shortcuts, small behaviours.

## Pull request #319: could it be an extension?

Four ways were looked at.

| Option | Assessment |
|---|---|
| 1. A generic capability: "an extension owns a D-Bus name" | **No.** It breaks the rule against generic actions. With any name allowed, an extension could pose as the notification service, the keyring or a portal to every app, Flatpak apps included. Every program on the session bus could then drive third-party code inside the shell. It isn't enough either: the feature also needs the map from an X window to its LordOS window, which only `xwm.c` has. A list of allowed names is option 2 under another name. |
| 2. lord-server ships the registrar asleep, and a switch wakes it | The only technically sound shape. But it is then LordOS's C code, LordOS's parser of untrusted menu data, LordOS's tests and LordOS's security duty, in everyone's binary. That is an option in Settings that starts off, not an extension, and it reopens the decision of issue #318. |
| 3. A helper program the extension ships | **No, for now.** AGENTS.md forbids `socket`, `connect` and `bind` in sandboxed helpers, and a registrar must connect to the session bus and own a name. It would be third-party native code, which exists only as a packaged app's companion ([PACKAGED-APPS.md](PACKAGED-APPS.md)) and is on hold until 1.0. It would also need a filtered bus and new broker requests that let a third party fill the menu bar for another app's window. |
| 4. Not possible | **True for stages 1 and 2.** |

**Conclusion: option 4.** The feature can't be an extension, because it lives inside the display server.

The only route left is option 2, which is a product decision. The study advises against taking it now:

- It works only on X11. By the pull request's own list of limits, Electron and Chromium need
  `--ozone-platform=x11`.
- Qt apps need `QT_QPA_PLATFORMTHEME` changed, which loses their dark palette.
- Electron needs `libdbusmenu-glib4`, which is not installed by default.
- No extension could change those launch settings either.

It is worth another look if a Wayland protocol for app menus becomes common. Until then such a change stays a patch
on a fork: "not overwritten by updates" can't be promised for C code.

## Stage 1 design: extensions compute, LordOS draws

### Isolation: one QuickJS runtime per extension

The proposal is not to reuse the community style's realm, and not to add one realm per extension inside the shell's
runtime.

- **That boundary is built for one untrusted realm.** `server/src/ui/js_theme.c` keeps a single realm and one set of
  capabilities, and the QuickJS patch is `JS_SetUntrustedRealm(rt, realm)`, for one.
- **Its lockdown exists only with a community style.** The lockdown, React's host guard and the record of elements
  LordOS made are in the theme host (`runtime/theme-host.js`). LordOS's own styles run without it, with the whole
  `lord`.
- **Widening it is the wrong trade.** Several realms that share objects with LordOS's heap, in every style, would
  mean reworking the most delicate security code of the project.

Proposed instead:

- **One `JSRuntime` per extension**, inside lord-server, with a heap of its own. No object can cross, so there is no
  taint to track, LordOS's realm needs no lockdown and there is no host guard. LordOS's styles and community styles
  stay as they are.
- **Its globals:** a message port (`post` and `onmessage`, JSON text only), timers made by the host, and `log`. No
  `lord`, no React, no object of the SDK.
- **The extension sends data and LordOS draws it.** It posts descriptions; LordOS's SDK draws them with its own
  components. This is the model `sdk/appstatus.jsx` and `statusitem_clean` already use. Right-to-left, light and
  dark, every style and the Hands tree then come with no work from the extension.
- **Limits by construction:** `JS_SetMemoryLimit` and the stack size are per runtime, and the interrupt handler
  (`server/src/ui/js.c` already installs one) gets a deadline per call.
- **It can move out later.** In stage 1 the runtime runs on the main thread. Since nothing is shared, it can move to
  a thread or a process of its own without a change in an extension's source.

An extension never reaches:

- a native, or `lord.fs`;
- the clipboard, the network or the terminal;
- what a window shows (`surface`, `pixels`, `session`);
- the keys or the pointer as a stream;
- Hands, beyond whether the input being handled is an agent's;
- the vault, mail or administrator actions;
- permission answers, or settings other than its own options;
- other extensions, or switching styles.

### Package and manifest

A source `.zip` like a style's, built by lord-themec in a new "extension" mode: the same archive checks and static
checks, and LordOS builds `ext.js` itself, never a bundle from the archive. It is installed in
`~/.local/share/lordos/extensions/<id>/` (0700, on `lord.fs`'s deny list), written only by lord-server, with an
`install.json` that keeps the hash, the author, the person's confirmation, a failure and the crash count, as
`server/src/ui/themestore.c` does for a style.

```json
{ "id": "win-tools", "name": "…", "description": "…", "author": "…", "email": "…", "license": "MIT",
  "version": "1.0.0", "extension": true, "api": 1, "minLordOS": "<the release that ships stage 1>",
  "points": ["statusItem", "windowMenu", "shortcuts", "desktop"],
  "permissions": ["windows:list", "windows:titles", "windows:manage", "apps:launch", "notify"],
  "capabilities": ["battery"],
  "options": [{ "key": "side", "label": "ext-win-tools.side", "choices": [["l", "…"], ["r", "…"]], "default": "l" }] }
```

### The API

`@lordos/ext` is LordOS's own library over the message port.

```js
defineExtension({ activate(ctx) { …; return () => {} } })

ctx.statusItem({ id, icon: 'assets/x.png', text?, tooltip?, alert?,
                 menu: () => [{ id, label, checked?, disabled?, line? }], onPick(id) })   // ≤ 12 rows, ≤ 64 characters
ctx.windowMenu((win) => [{ id, label, checked?, disabled? }], onPick(win, id))             // ≤ 6, under the extension's name
ctx.shortcuts([{ id, keys: ['Meta+Alt+K'], label }], onKey(id))                            // ≤ 16; ❖, ⌃ or ⌥ required
ctx.desktop.on('click' | 'doubleClick' | 'middleClick', ({ display }) => {})               // told afterwards, no veto
ctx.desktop.menu(() => [{ id, label }], onPick(id))
ctx.windows.list()      // [{ id, appId, kind, desktop, minimized, title? }]; title only with windows:titles
ctx.windows.focus(id) / minimize(id) / restore(id) / close(id) / moveToDesktop(id, n) / showDesktop()
ctx.apps.launch(appId)  // the shell's list; no arguments, files or URIs
ctx.notify({ title, body })      // rate limited, shown under the extension's name
ctx.options.get(key) / ctx.options.onChange(fn)
ctx.state.get() / ctx.state.set(obj)     // ≤ 16 KB of its own JSON
ctx.t(key)                               // its own namespace, ext-<id>
```

- Every action is a closed command, checked against the manifest's permissions and carried out by LordOS's code.
- Everything is asynchronous: a hook never blocks an input event and never vetoes it.
- Stage 1 has no text fields and no drawing of its own, so an extension can't build a look-alike of a password
  prompt.

### Signing, catalog and review

The styles' path is reused ([design/THEMES-CATALOG.md](design/THEMES-CATALOG.md)):

- a community repository for extensions;
- a catalog signed with Ed25519, with `sequence`, `expires` and `revoked`, as `server/src/ui/themecat.c` checks
  today;
- a review by the maintainers before an extension is listed;
- JavaScript passes only an id to install one;
- Install from a File stays the person's own action.

### Settings → Extensions

- A list, with a switch per extension, Remove, and Update from the catalog.
- A trust sheet before the first run: the author, the points used and each permission in plain words.
- The declared options.
- "Couldn't start", with Report, Try Again and Remove.
- A line that says whether the style in use shows each point.
- Install, Update, Remove, Trust and the switch are final buttons, and Hands is refused them.

### Failure containment

- **Errors.** An extension that throws in `activate`, or three times in a session, is turned off, with the reason.
- **Time.** A deadline per call through the interrupt handler. Proposed: 50 ms is logged; 250 ms stops the call and
  counts as a strike; three strikes turn the extension off.
- **Limits.** A memory limit per runtime (proposed: 16 MB); at most 8 timers, none faster than 1 s; limits on the
  size and rate of messages.
- **Crashes.** After two sessions in a row that ended abnormally with extensions on, the next one starts in safe mode:
  all off, with a notice. This is what `community_watch` does for a style.
- **The rescue key.** Ctrl+Alt+Shift+Backspace also turns every extension off for the session, before any
  JavaScript.

### Update compatibility

- `api` is a number and `points` are words.
- Within one API version, changes only add. A change that breaks gets a new word or a new `api`.
- An extension that names a point or an API this LordOS doesn't know is not started, and Settings says it needs an
  update. It never runs by halves.
- The folder is in the home, so a package update doesn't touch it.
- Before each release the catalog's extensions run in a headless fixture, as `tests/community_theme_headless.sh`
  does for styles.

### Styles, Hands and performance

- **Styles.** The points are in the SDK, so they work in every style (the rule for per-display features too). Where
  a style must cooperate it declares a `supports` word: `windowMenu`, which exists, and a new `desktopHooks`. A
  community style that doesn't draw `<StatusItems>` shows no items, and Settings says so.
- **Hands.** Rows drawn for an extension carry the origin `ext:<id>` in the interface tree and in the Hands log.
  Their text is third-party text, which an agent must not take as an instruction. An extension learns only whether
  the input being handled is an agent's.
- **Performance.** An extension starts after the shell's first frame, with 50 ms each. There are no animation
  frames, and nothing runs while it is idle. A bar item updates at most once a second.

## Security analysis

### What each point adds

| Point | New surface |
|---|---|
| Status item | Third-party text and an icon in the bar. The item must name its extension, or it could pass for a system item. |
| Window menu | Third-party entries next to Close, grouped under the extension's name. It reads window ids and app ids. Titles are private (the names of documents and pages), so they have a permission of their own, `windows:titles`. |
| Shortcuts | Shadowing or taking over a key. The styles' rule and the reserved keys answer it. Never a stream of keys. |
| Desktop hook | Moving the focus, and loops of `close(id)`. Actions are rate limited. |
| All of them | A new message parser in lord-server (it needs a fuzz test), one more signed catalog, and one more protected folder. |

### What the AGENTS.md entry would have to say

- **The folder** is on the deny list.
- **Only source archives** are taken, and lord-themec builds them.
- **A runtime of its own**, with no `lord`, no shared object, JSON only.
- **The closed lists** of points, commands and permissions.
- **The limits:** memory, deadline, timers, messages.
- **The natives** `lord.extensions.*` exist only in the desktop's own context: never the greeter, the broker or a
  style's realm.
- **Hands is refused** install and trust.
- **The catalog's address** is compiled in.
- **Tests:** a probe fixture in which every way around is refused, and the parser's fuzz.
- **The closing rule, as always:** never add a point, a command, a permission or a global without the same review.

### Never, in any stage

- Native code or libraries in an extension.
- A generic D-Bus, socket or exec capability.
- `lord.fs` or the network.
- A window's pixels, or screenshots.
- The keys or the pointer as a stream, and the clipboard.
- The vault, the keyring and passwords.
- Permission, administrator or keyring prompts, and the `system` layer.
- Control of Hands.
- Changing another app's interface.
- Bundles built elsewhere.
- Fetches in the background.

### How other projects handle it

These comparisons were written from knowledge and were **not checked against sources**. Check them before they are
quoted anywhere else.

- **GNOME Shell.** An extension is JavaScript loaded into the shell's process, which is also the Wayland compositor.
  It patches the shell's internals; there is no permission model and no stable API. Each one declares the shell
  versions it supports, and GNOME 45's move to ES modules broke every extension. Uploads to the extensions site are
  reviewed by hand. A faulty extension can hang or end the session. *To avoid:* an internal API without versions, and
  third-party code in the same heap.
- **KDE Plasma.** Applets (QML and JavaScript, optionally C++) run without a sandbox in plasmashell. As that is a
  separate process from KWin, a broken applet doesn't end the session. KWin scripts run inside the compositor with a
  narrower API. Uploads to the KDE Store are not reviewed first; in 2024 a global theme from the store deleted a
  user's files. Plasma 6 refuses applets made for Plasma 5 that were not ported. *To avoid:* a store without review,
  and the user's full rights.
- **Firefox.** The old XUL add-ons had full access and broke often. WebExtensions (Firefox 57, 2017) brought
  permissions in the manifest, a documented API, a process for extensions that talks by messages, mandatory signing,
  review and a blocklist. In May 2019 an expired signing certificate turned off every add-on at once, and wide host
  permissions were abused by extensions that changed hands. *To take:* messages, permissions and revocation. *To
  avoid:* an expiry that turns off what is installed. LordOS's catalog already keeps working when it has expired,
  and installed code is checked by a local hash.

## Effort and stages

Hours at the project's pace:

| Piece | Hours |
|---|---|
| The runtime host in C (limits, deadline, message port, timers), with its fuzz | 8–10 |
| The message schema and the SDK's drawing for 4 points | 13–16 |
| `@lordos/ext`, lord-themec's extension mode and the kit | 6–8 |
| The folder and the natives | 5–7 |
| The Settings page and the trust sheet, in every language | 6–8 |
| The watchdog and safe mode | 3–4 |
| The catalog | 6–8 |
| Hands' labels | 2–3 |
| The probe fixture and the end-to-end test on a VM, with screenshots | 5–6 |
| The security scan and its fixes | 5–8 |
| Docs, AGENTS.md, changelog, paper and site in English, Spanish and Portuguese | 4–5 |
| **Total** | **about 60–75** |

Without the catalog and the desktop hook it is about 45 to 55 hours. The maintainer's review of the new exceptions
comes on top.

- **Stage 1:** a status item, window menu entries, shortcuts, the desktop hook (menu entries and a click), and
  declared options.
- **Stage 2:** widgets and panels through a declared tree of views, Files actions as data, a Dock item.
- **Stage 3, with 1.0:** anything with a process of its own or native code, decided together with apps from other
  authors.

## Recommendation

**Schedule it; don't build it for 0.8.9.6.4.**

- **It doesn't serve the case that started this.** None of the five pull requests would have become an extension;
  only #320 fits, and only in part.
- **It adds security surface for good.** About 65 hours is real work that deserves a review cycle of its own, not a
  slot inside a release with other scope.
- **The demand is unknown.** One contributor has asked so far.

The three steps proposed:

1. Publish the result and ask what people would build with these extension points.
2. Build a prototype of 4 to 6 hours of the host with a runtime of its own: the memory per runtime, how the deadline
   behaves, and one status item from end to end.
3. If the prototype holds and the proposals fit, build stage 1 in a release after 0.8.9.6.4.

Stage 1 need not follow the date of apps from other authors. It is source that LordOS builds, with no natives and
with limits, which is stricter than the community styles that already ship before 1.0. Stage 3 follows the decision
for 1.0.
