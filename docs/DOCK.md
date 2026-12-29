# Dock and taskbar

In **Settings → Desktop & Dock** you choose:

- where the Dock goes (bottom, left or right);
- its size, magnification and how much it magnifies;
- whether it hides: never, only while a window covers it, or always (0.8.8.6, issue #46);
- whether it shows recent apps;
- **Minimize on click** (since 0.8.10.3, GitHub #427; off by default): a click on the app in front minimizes its
  windows and another click brings them back (see "Minimize on click" below);
- **Reset Dock to defaults** (the theme's apps, after a confirmation in the page).

Which apps are in the Dock, and in which order, is up to you: see "Customizing the Dock" below.

In the Classic theme, the same section chooses the taskbar position: bottom, top, left or right.
Everything is applied live, without restarting, and is saved in
`~/.config/lordos/settings.json`.

| | |
|---|---|
| ![settings](dock-settings.png) | ![bottom](dock-bottom.png) |
| Settings → Desktop & Dock | Bottom (as always), with magnification |
| ![left](dock-left.png) | ![right](dock-right.png) |
| On the left: magnification along the vertical axis, name to the side | On the right: the open-app dots go on the outer side |
| ![menu](dock-right-menu.png) | ![revealed](dock-hidden-revealed.png) |
| Right click with the Dock on the right: the menu opens inward | Auto-hide: it appears when the pointer reaches the edge (without the Dock: [`dock-hidden.png`](dock-hidden.png)) |
| ![classic](dock-classic-left-with-bar.png) | ![classic, start](dock-classic-left.png) |
| Classic theme with the bar on the left (only icons, and the time at the bottom) | Its start menu opens next to the bar |

## Settings (`sdk/dock.js`: `DOCK_DEFAULTS`, `dockPrefs(settings)`)

| Key | Values | Default |
|---|---|---|
| `dockPosition` | `bottom`, `left`, `right` | `bottom` |
| `dockSize` | 20–80 (px per icon; 36–80 before 0.8.8.8) | 54 |
| `dockMagnify` | `true`/`false` | `true` |
| `dockMagnifySize` | from the size up to 128 (px of the largest icon) | 86 |
| `dockAutohide` | `true`/`false`: the Dock hides | `false` |
| `dockIntellihide` | `true`/`false`: with `dockAutohide`, it hides only while a window covers it (0.8.8.6) | `false` |
| `dockRecents` | `true`/`false`: remembers the last apps used and shows them: the last 3 that are not pinned, after a separator line, and in Classic's Start menu | not chosen: `true` in Classic, `false` elsewhere |
| `dockClickMinimize` | `true`/`false`: a click on the app in front minimizes its windows, another brings them back (since 0.8.10.3, #427) | `false` |
| `taskbarPosition` | `bottom`, `top`, `left`, `right` (Classic theme) | `bottom` |
| `taskbarAlign` | `center`, `start`: where the taskbar's buttons go when it is at the bottom or top (Classic theme, 0.8.3) | `center` |
| `loginApps` | Dock item ids opened when the session starts (Options › Open at Login, 0.8.5) | `[]` |
| `appDisplays` | app → display connector (`HDMI-A-1`, `DP-2`…) its new windows open on (Options › Assign To, 0.8.5) | `{}` |

While `dockRecents` is on, the SDK records the last eight apps in `dockRecentApps` when one opens a window. Off, nothing is
recorded and the saved list is emptied, also the one earlier versions kept while the Dock didn't show it (GitHub #638;
`sdk/dockmodel.js` `recentsOn`, `nextRecents`). The switch is in Desktop & Dock and in Privacy → History; until the
person touches it, going from Classic to a style that has it off empties the list.

## Customizing the Dock (0.8.1)

Every app can go in the Dock: LordOS apps, installed `.lpk` packages and Linux apps from their
`.desktop` files (Firefox, Chromium, GTK and Qt apps). The arrangement is saved per user in
`~/.config/lordos/settings.json` → `dockPinned`.

| | |
|---|---|
| ![reorder](dock-customize-reorder-light.png) | ![reorder, dark](dock-customize-reorder-dark.png) |
| Dragging Firefox: its neighbours slide aside to show where it lands | The same in dark mode |
| ![remove](dock-customize-remove-light.png) | ![remove, dark](dock-customize-remove-dark.png) |
| Dragged out and held: the remove cue | Dark mode |
| ![poof](dock-customize-poof-dark.png) | ![reset](dock-customize-reset-dark.png) |
| Released: the «poof» | Settings → Desktop & Dock → Reset Dock to defaults, confirmed in the page |
| ![left](dock-customize-left.png) | ![rtl](dock-customize-rtl.png) |
| Reordering with the Dock on the left | Arabic: the bottom Dock reads right to left (Files on the right, the Trash on the left) |
| ![classic](dock-customize-classic.png) | |
| Classic theme: Firefox dragged from the start menu, with the drop line | |

**Adding an app:**

- drag it from the app launcher onto the Dock: the launcher steps aside as soon as the drag starts,
  and the app lands exactly where it is dropped (the neighbours open a gap);
- right click in the app launcher → **Keep in Dock**;
- right click on a running app's icon → **Options › Keep in Dock**. A running Linux app is pinned
  through its `.desktop` id (the same match that groups its windows, `sdk/wayland.js`); a window
  with no `.desktop` can't be pinned;
- drag a running app's icon into the pinned part of the Dock.

**Reordering:** drag an icon along the Dock. Neighbours slide aside in 150 ms (instantly with
Settings → Appearance → Reduce motion). A drag starts after 6 px, so a click never moves anything,
and the click that ends a drag doesn't open the app. It works at the bottom, left and right, in
right-to-left languages, with magnification on (it pauses while dragging) and with a touchpad or a
touchscreen (they drive the same pointer). Escape cancels a drag.

**Removing:** drag the icon more than about 60 px away from the Dock and hold it there for a moment
(350 ms): the icon dims and shows «Remove». Releasing it then removes it with a short «poof»;
releasing before that, or back near the Dock, puts it back. Dropping it on the Trash, or right click
→ **Options › Remove from Dock**, does the same. A running app that is removed stays in the Dock as
an unpinned running item until it quits.

### Rules

- **The Trash** is always the last item, after a separator: it can't be moved or removed.
- **Files**, **Settings** and the **app launcher** can't be removed (no «Remove from Dock»; dragging
  them out or onto the Trash puts them back) but move freely before the Trash. Files is first in the
  defaults; since 0.8.8.6 it moves like the others (issue #62: it used to be fixed in the first place).
- Every other app is added, moved and removed freely.
- Nothing lands after the Trash: a drop there goes right before it. «First» and «last» follow the
  Dock's reading order (a bottom Dock is mirrored in right-to-left languages; on the sides it reads
  top to bottom).
- **Reset Dock to defaults** keeps these rules. An older settings file that lacks Files, Settings or
  the launcher gets them back on load.

### Data model (`sdk/dockmodel.js`, `sdk/dock.js`)

`dockPinned` holds **typed ids**, so the kinds can never collide:

| Id | What | Opened with |
|---|---|---|
| `app:<id>` | a LordOS app bundled with the theme | `wm.open` (`launchApp`) |
| `lpk:<id>` | an installed `.lpk` package | `lord.apps.launchPackage(id)` |
| `desktop:<desktop id>` | a Linux app's `.desktop` | `lord.apps.launch(id)` |
| `shell:launcher` | the theme's app launcher | the theme |
| `web:<id>` | an installed web app (`docs/WEBAPPS.md`) | `lord.webapps.launch(id, its first profile)` |

Only these existing paths open a Dock item (`launchDockItem`): no new way to run anything, no
commands, no paths. Ids are validated with the server's rules (`lpk_valid_id`, `valid_id` in
`apps.c`). On load, lists written before 0.8.1 (untyped ids such as `"files"`) are migrated
(`lpk:` if a package with that id is installed, `app:` otherwise); malformed ids and windows without
a `.desktop` (`linux:…`) are dropped. An uninstalled app keeps its place hidden and comes back if it
is reinstalled; nothing broken is shown.

```js
dock.pin(id, index)     // index: position among the items the Dock shows (0: the first one)
dock.move(id, index)
dock.unpin(id)          // refused for Files, Settings and the launcher
dock.reset()            // the theme's defaults (dockPinned: null)
dock.isPinned(id) · dock.canRemove(id) · dock.canMove(id)
```

The methods take a typed id or a plain launcher id. Both themes use the same calls and the same
drag logic (`beginDockDrag`, `registerDockTarget`, `dockDrag`, `dockPoof`): the Dock draws the gap
and the poof; the Classic taskbar draws a drop line, unpins with the same drag-out-and-hold, pins
from the start menu (drag, or right click → Pin to taskbar) and keeps its Start button fixed (the
launcher item isn't shown there). The model is tested by `server/tests/dock_model_test.mjs` (in
`make test` when node is installed).

### Web apps (0.8.8.8)

A web app's windows (app id `lordos-web.<app>.<profile>`) group under its `web:<app>` item; clicking it
opens the first profile. Its menu adds **New window: <profile>** for each other profile, and its window
list shows "<title> — <profile>" with the profile's color as a dot (`sdk/dock.js`, `profileMenu` in
`sdk/webappsmodel.js`).

- **Unread badge.** A site's unread count (`org.lordos.WebApps1.SetBadge`) shows as a red badge on the
  icon: the sum of the app's profiles, the number up to 99 and then "99+" (`badgeLabel`). Its size
  follows the Dock's (`dockBadgeMetrics`: 18 px high at the usual sizes, down to 12 px on a small Dock).
  On by default, with a switch per app in Settings → Web apps (`settings.webAppPrefs[app].badge`).
- **Each profile has its own Dock icon.** Off by default (`dockPerProfile`). When on, a profile other than
  the first gets an icon of its own while it has windows (`linux:lordos-web.<app>.<profile>`, `webDockId`),
  with that profile's own unread count.

## The Dock's menu: quick actions

| | |
|---|---|
| ![settings menu](dock-menu-settings-light.png) | ![settings menu, dark](dock-menu-settings-dark.png) |
| Right click on Settings: every section, in the sidebar's order (here moved with the keyboard) | Dark mode |
| ![desktop actions](dock-menu-desktop-actions.png) | |
| A Linux app's desktop actions (`Actions=` in its `.desktop`) | |

From the top: the app's **quick actions**, its windows (when it runs), the app's own items
(`registerDockMenu`, e.g. the Terminal's New Window and New Tab) or New Window, **Options ›**
(Keep in Dock / Remove from Dock; Show in Files for a `.lpk` and for the user's own `.desktop`
files; Open at Login and, with more than one display, Assign To, see below), then Show All Windows, Hide and Quit, or Open. The menu follows `DESIGN.md`'s look, is
keyboard navigable (↑ ↓ Home End, Enter or Space, → opens a submenu and ← closes it, Escape) and
scrolls when it is taller than the screen.

**An app's own click (0.8.9).** `registerDockActivate(appId, fn)` lets an app decide what a click on its item does
while it has windows: `fn(entry)` returns true when it handled the click. Machines uses it to open its library when only
machines are open; every other app keeps the usual click. Its Window menu can start with the app's own items too
(`registerWindowMenuItems(appId, fn)` in `sdk/windowmenu.js`, Machines: "Machines Library", ❖0).

**Minimize on click (since 0.8.10.3, GitHub #427).** With Settings → Desktop & Dock → **Minimize on click** on
(`settings.dockClickMinimize`, off by default), `dockActivate` asks the pure `dockClickAction` (`sdk/dockmodel.js`)
before the usual click:

| The app's windows on the desktop in view | A click on its item |
|---|---|
| none (closed) | opens it, as always |
| one of them is the focused window | every one of them that shows minimizes (the whole app, not one window) |
| all minimized | the ones the last such click minimized come back, the most recent on top; with none of them left, only the most recent |
| showing, but another app is in front | the usual: its most recent window comes forward |
| none here, some on another desktop | the usual: it jumps to that desktop |

A window that asked for attention still comes first; picture in picture is never minimized or brought back by it;
an app's own click (`registerDockActivate`, below) comes after it, so Machines minimizes like any other app when it is in
front. It replaces the click that moved to the app's next window (❖` still does that). Only `wm.minimize` and
`wm.focus`, so LordOS apps, isolated apps and Linux windows take the same path and every guard of it still applies. What isn't a click on the item never minimizes: the menu's Open, an app's keyboard binding
(`sdk/appshortcuts.js`), Classic's ❖+number and its overflow menu call `dockActivate(entry, { toggle: false })`.
Classic's taskbar keeps minimizing a single focused window with the switch off, as it always has. Themes: Flow, Classic,
Luna and Cube; a community theme lists `dockClickMinimize` in its `theme.json` `"supports"` when its Dock or taskbar
calls `dockActivate(entry)` on a click, and its Desktop & Dock page then shows the row. A theme that doesn't list it never
minimizes on a click, even with the switch on from another style. Tests: `server/tests/dock_model_test.mjs`,
`tests/app_scene_headless.sh bar_dock_options_scene` (a LordOS window) and `dock_click_scene` (a real Wayland client in
Flow, with real presses on its Dock item, Classic and Luna); Cube, isolated and Xwayland windows not by a scene yet.

**Open at Login and Assign To (0.8.5).** Options › **Open at Login** (every item except the
shell's own) adds the item to `settings.loginApps`; once per session (not again at a theme switch or after a
crash: `SESSIONS.md`, "What starts at login"), about 3 s after it starts, each one is opened through `launchDockItem`, the same paths as a Dock click (never in the live system's
first run, in the sign-in screen or in an isolated app's process; an uninstalled one is skipped).
With more than one display, Options › **Assign To** lists them ("None" follows the pointer): the
app's new windows open on that display, kept in `settings.appDisplays` by the display's connector
(`sdk/dock.js`, `assignedDisplay`; see `DISPLAYS.md`, "Assigning an app to a display").

Quick actions are generic. An app declares them in its manifest or from its module:

```js
// manifest.json: "dockActions": [{ "id": "new", "label": "myapp.newThing", "args": { "mode": "new" } }]
registerDockActions('settings', () => [{ id: 'network', label: 'settings.section.network', args: { section: 'network' } }]);
```

`label` is an i18n key; `args` (strings, numbers, booleans) reach the app as `useAppWindow().args`
(plus `action`), the app opening or coming to the front; `new: true` opens another window. Today:
Settings (one per section, built from its own section list so it never drifts), Files (Home,
Downloads, Documents, Trash), Mail (New Message), Monitor (Network, Cooling, Disks, GPU); the Terminal keeps its
own New Window and New Tab. A `.lpk` app gets none (it starts with `launchPackage(id)` and no
arguments). A Linux app shows its `.desktop`'s desktop actions, run through the same launcher (see
`WAYLAND.md`, "Desktop actions").

## An app that is being opened (GitHub #484)

A Linux, Flatpak or web app started from LordOS has its entry in `useDockEntries` at once, pinned or not, with `entry.opening` true and its `Icon` dimmed under a turning
ring (`sdk/openingicon.js`; still with Reduce motion), until its first window or for a minute (`sdk/launchingmodel.js`). A theme that uses the entries' `Icon` shows it with
nothing to do. A LordOS app opens at once and never has it. An app opened with a file or an address (`sysopen.js`, Files' Open With) has it too.

## The Trash

| | |
|---|---|
| ![trash](dock-trash-light.png) | ![trash, dark](dock-trash-dark.png) |
| The Trash, full, and its menu | Dark mode |
| ![empty](dock-trash-confirm-light.png) | ![empty, dark](dock-trash-confirm-dark.png) |
| Empty Trash asks first, in the desktop (never `alert()`) | Dark mode |

- Always the last item, after a separator; empty or full (papers in the basket), light and dark.
  The state comes from a `stat` of `~/.local/share/Trash/files` every 2 s while the Dock shows it,
  and the full list only when that changed or every 30 s (disks' trashes too): no busy loop.
- **Click:** opens Files on the Trash (`args.place = 'trash'`).
- **Drop files from Files on it:** they go to the Trash through Files' own `fs.trash` (the node
  carries `dropTrash`), with the same rules: the home and the user's mounts only.
- **Drop a Dock icon on it:** removes it from the Dock (not Files, Settings or the launcher).
- **Right click:** Open, and Empty Trash, which asks for confirmation and says that deleting is
  permanent and can't be undone.
- **Drives:** dropping a removable drive to eject it isn't supported: Files has no draggable drive
  items, so there is nothing to drop; eject stays in Files and Disks.
- **Classic theme:** the Trash is the last button of the taskbar, with the same click, drop, menu
  and confirmation.

## Work area

Each theme calls `configureWindows({ apps, workArea })` again when the position, the size,
"auto-hide" or the screen changes. The area leaves out the side taken by the Dock or the bar. That way:

- maximized and new windows don't end up underneath it;
- notifications (`NotificationBanner`) adjust on their own.

With "auto-hide" (either hiding mode) the area is the whole screen minus the menu bar. Windows that were
already open don't move. The menu bar can hide over a maximized window too (below); both use the same hook,
`useEdgeReveal` in `sdk/barreveal.js`.

If there are many apps, the icons shrink so the Dock fits on the screen, counting how much it grows
with magnification.

## Auto-hide, at no cost

The Dock is not drawn while it is hidden. A pointer listener (`useAutohide` in
`themes/default/components/Dock.jsx`) only checks whether the pointer touched the edge of the chosen side:

1. when it does, it waits 120 ms and shows the Dock with a 180 ms animation;
2. if the pointer leaves the Dock (with an 8 px margin), it waits 500 ms and hides it;
3. with the right-click menu open or the pointer over an icon, it stays.

The state only changes when crossing those limits. Moving the mouse over the rest of the screen
doesn't redraw anything, and the animation redraws only the Dock, not the desktop. Magnification
already worked this way: its state belongs to the Dock component.

**Only on its own display.** The Dock is drawn inside a box the size of its display that cuts what falls out of it, so
while it slides nothing of it shows on a monitor beside its edge, and once out it isn't drawn at all, whatever hid it: also
with **Hide the Dock: Never**, under a window full screen in its own desktop. Only the edge of its own display brings it
back; the pointer on the other monitor doesn't. The name tooltip, a dragged icon and the «poof» are in layers of their own
and aren't cut. Cube's reef works the same way, and Classic's and Luna's taskbars do it with `FullscreenEdge`
(`sdk/fullscreenedge.jsx`). Tests: `server/tests/bars_own_display_scene.mjs` (every theme and edge, frame by frame) and
`server/tests/dock_other_display_scene` (the other monitor's pixels, in a headless session).

### Only when a window covers it (0.8.8.6, issue #46)

Settings → Desktop & Dock → **Hide the Dock** has three choices: **Never**, **When covered** and
**Always**. They are stored as two booleans (`dockAutohide`, `dockIntellihide`; `dockHideMode()` and
`dockHideSettings()` in `sdk/dockmodel.js`), so an older LordOS reading the file just hides the Dock,
and ❖⌥D (which flips `dockAutohide`) goes back to the mode that was chosen.

With **When covered** the Dock stays in view while no window is where it rests and slides away 300 ms
after one gets there. `dockCovered()` (`sdk/dockmodel.js`, tested in `server/tests/dock_model_test.mjs`)
decides it from the window list: windows on the desktop in view, not minimized, not picture-in-picture,
with the frame they are drawn at (`wm.frame`: a maximized window fills its work area), and a fullscreen
window covering its whole display. LordOS apps and Linux windows (Wayland and X11) are in the same list.
The Dock is only on the main display, so a window on another display never covers it. The pointer at
the edge still brings it over the windows, and it goes again 500 ms after the pointer leaves. A window
moved by the mouse is moved by lord-server with no JS per frame, so the Dock answers when it is dropped.

### The menu bar over a maximized window

Settings → Desktop & Dock → Menu Bar → **Hide the menu bar when a window is maximized** (Flow only). It is stored as a
mode, `settings.menuBar.hide`: `never` (the default, and what a settings file without it means: no migration) or
`maximized`; the row is a switch between the two, and the name leaves room for an `always`. With `maximized`, a
display with a maximized window in view hides its bar and that window really takes the bar's 28 px: it covers the
display to its top edge, and the bar is drawn over it only while the pointer brings it back.

- **Nothing else moves.** The work area (`workAreaOf`) is the same with the bar hidden or shown. The theme only
  declares the strip its bar gives up (`configureWindows({ barStrip })`: display → `{ edge: 'top', size: 28 }`, or
  `null` where there is no bar or the mode is `never`), and the SDK adds it to a maximized window's frame alone
  (`sdk/windows.js` `maxAreaOf`, used by `wm.frame`; `withBarStrip` in `sdk/menubarmodel.js`). So floating and snapped
  windows, new windows, the desktop widgets, the notification banners, the Overview's strip, the on-screen keyboard
  and the work areas lord-server sends Linux apps (`configure_bounds`, `_NET_WORKAREA`) never change when a bar hides
  or returns, a floating window can't be moved above the bar's place, and no window has to be pushed back down. A
  maximized Linux window gets one configure, with the taller size, when it is maximized (or when the mode changes).
- **Which bars are hidden** is the SDK's answer, not the theme's: `hiddenBarIds()` / `useHiddenBars()` in
  `sdk/windows.js` (`hiddenBars` and `maximizedOn` in `sdk/menubarmodel.js`, tested by
  `server/tests/menubar_model_test.mjs`). A display's bar is hidden while it has a strip and a window there is
  maximized, not minimized, on the desktop in view, not full screen and not picture-in-picture (its display is the
  one holding most of its own frame, the rule `wm.frame` uses). Each display decides for itself. In the Overview
  every bar is shown: the Overview is the desktop.
- **Bringing it back.** `useEdgeReveal` in `sdk/barreveal.js`, one hook for this bar and for the Dock's auto-hide. The
  pointer resting `BAR_DWELL_MS` (400 ms; the Dock keeps its 120 ms) on that display's top edge shows the bar with a
  180 ms slide, inside a box of its own size so it never shows on a display above. The top edge is where a maximized
  window has its buttons and a browser its tabs, so a press is never the dwell: with a button down (a click on a tab,
  a tab being dragged, a selection reaching the top) and while a window is dragged there to maximize it, nothing
  comes. A press that begins on the edge and is pulled 16 px away brings the bar: that is a finger on a touchscreen
  (the emulated pointer, [TRACKPAD.md](TRACKPAD.md); over a Linux app that takes touches itself the touch is the
  app's, and F10 or ⌥ brings the bar). It goes 500 ms after the pointer leaves it (8 px margin), and 300 ms after a
  window is maximized under it. Showing it resizes nothing.
- **What keeps it.** One of its menus (from the keyboard too: F10 or ⌥ opens the lit bar's first menu and brings
  it), its Control Center, its clock panel and the privacy panel show it and keep it. Once in view it also stays
  while any pop-up of the shell is open (`holdBars` / `useBarHold`: every `Overlay` drawn by the shell, so a status
  item's panel, and Flow's menus) and while the clipboard's panel is. Those hold a bar that is in view; they never
  bring a hidden one.
- **Its look.** Over a window the bar is always the style's own (never the thinned fill of "Bar opacity", #313,
  which can't be read over a window). While hidden it stays mounted (its items keep their state) but is not laid out
  or hit (`display: none`).
- **The capture indicator** (camera, microphone, screen) is a security indicator and never leaves with the bar:
  while a display's bar is hidden and not wholly back in view, the SDK draws the pill in that display's top corner,
  as over a full-screen window (`sdk/capturestatus.jsx` `CaptureCorner`). The bar's own pill is drawn only while the
  bar is in view, and the two change places in one pass (`setBarInView` / `useBarInView`), with or without Reduce
  motion. Hands' banner, pill, "Hands is paused" notice and "Your turn" card are in the agent layer and don't depend
  on the bar.
- **Not covered.** A Linux app's own full screen is lord-server's and changes nothing here. Classic, Workspaces, Luna
  and community styles don't offer the switch yet (Settings shows the row on Flow's page only; `barStrip` is not in
  the community facade).
- Tests: `server/tests/menubar_model_test.mjs`, `server/tests/menubar_test.mjs` (`menubar_autohide_scene.mjs`) and,
  in a headless session, `tests/app_scene_headless.sh menubar_autohide_headless_scene`.

## Above and below

The Dock is in the `dock` layer: above the windows and under the menu bar. Its own menus are in
`popover` (above the windows and the menu bar), its name tooltip in `tooltip` (hidden while the
icon's menu is open) and the dragged icon and the «poof» in `drag`. Every other menu, popover and
the Control Center are above it whatever its side, auto-hide or magnification. See `LAYERS.md`.

## Right to left (Arabic, Hebrew)

**Left and right are physical sides of the screen**, as on popular desktop systems: with an RTL language a Dock on the
left stays on the left.

- The Dock is laid out with `direction: 'ltr'`.
- At the bottom, the icon order is reversed in RTL, as before.
- On the sides, the order is always top to bottom.
- The Dock's menus open toward the inside of the screen with `side` (in `Menu.jsx`), without the
  flip that other menus do in RTL.
- In the Classic theme the bar is also physical; the start menu and the jump list stick to the
  side of the bar.

Settings says so below "Position on screen".

## Pending

- A genie minimize effect: the Flow theme's is a scale towards the Dock (`useMinimizing` in
  `themes/default/index.jsx`, `transform: scale` from a cached raster; `DESIGN.md`).
- Auto-hide (and hiding only when covered) for the Classic theme's bar.
- Dragging the Dock to another edge with the mouse (⇧ on the separator).
- Quick actions for `.lpk` apps (they would need to reach the isolated process through the broker).
- Ejecting a drive by dropping it on the Trash (Files has no draggable drive items yet).
- The Classic taskbar shows a drop line, without the Dock's sliding neighbours.
