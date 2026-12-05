# Dock and taskbar

In **Settings → Desktop & Dock** you choose:

- where the Dock goes (bottom, left or right);
- its size, magnification and how much it magnifies;
- whether it hides: never, only while a window covers it, or always (0.8.8.6, issue #46);
- whether it shows recent apps;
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
| `dockRecents` | `true`/`false`: the last 3 used apps that are not pinned, after a separator line | `false` |
| `taskbarPosition` | `bottom`, `top`, `left`, `right` (Classic theme) | `bottom` |
| `taskbarAlign` | `center`, `start`: where the taskbar's buttons go when it is at the bottom or top (Classic theme, 0.8.3) | `center` |
| `loginApps` | Dock item ids opened when the session starts (Options › Open at Login, 0.8.5) | `[]` |
| `appDisplays` | app → display connector (`HDMI-A-1`, `DP-2`…) its new windows open on (Options › Assign To, 0.8.5) | `{}` |

The SDK records recent apps in `dockRecentApps` every time an app opens a window
(`useDockEntries(defaults, { recents: 3 })`).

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

**Open at Login and Assign To (0.8.5).** Options › **Open at Login** (every item except the
shell's own) adds the item to `settings.loginApps`; once per session, about 3 s after it starts, each
one is opened through `launchDockItem`, the same paths as a Dock click (never in the live system's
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
already open don't move. The menu bar can give its height to a maximized window too (below).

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

Settings → Desktop & Dock → Menu Bar → **Hide the menu bar when a window is maximized** (Flow only; off unless turned
on, `settings.menuBar.autohide`, so a settings file without it keeps the bar as it was, with no migration). With it
on, a display whose bar has a maximized window in view gives that window the bar's 28 px as well: the window covers
the whole display but the Dock's side, and the bar is drawn only when the pointer brings it back.

- **Which displays.** `barReserved(display, every, mirror, hide)` in `sdk/menubarmodel.js` (tested in
  `server/tests/menubar_model_test.mjs`) decides it, next to `hasBar`: a display that has a bar reserves it unless a
  window there is maximized, not minimized, on the desktop in view, not full screen and not picture-in-picture
  (`maximizedOn`; its display is the one holding most of its own frame, the rule `wm.frame` uses). `hiddenBars` gives
  the ids of the displays whose bar is hidden now. Each display decides for itself, with "Show the menu bar on every
  display" and with mirrored displays as before.
- **The work area.** Flow's work area function (`themes/default/index.jsx` `areaFn`) asks `barReserved` with the
  window list and the desktop in view as they are when the SDK asks it (`wm.frame`, snapping, `wm.move`'s top limit,
  new windows, the Wayland side), so it needs no event of its own: it never asks for a window's frame, which is what
  depends on it. A maximized window's frame (`windowFrameKey`) changes in the same render as the window that made the
  bar hide or come back; a Linux window then gets a configure with its new size like after any resize, and its own
  answer for a maximized window is ignored (`sdk/wayland.js` `geometry`), so nothing loops. `sync()` sends the work
  areas to lord-server again on that same change (`configure_bounds`, `_NET_WORKAREA`), and after a settings change.
- **Showing it.** `useReveal` in `themes/default/components/MenuBar.jsx`, the Dock's auto-hide for one display's top
  edge: the pointer resting 120 ms on that edge (not while a window is dragged there to maximize it) shows the bar with
  a 180 ms slide, inside a box of its own size so it never shows on a display above; it goes 500 ms after the pointer
  leaves it (with an 8 px margin), and 300 ms after a window is maximized under it. It stays while one of its menus is
  open (from the keyboard too: F10 or ⌥ opens the lit bar's menu and brings it), and while its Control Center or its
  clock panel is open. Reduce motion: it appears and goes with no slide. Showing it never changes the work area, so
  no app is resized by the pointer. While hidden it isn't drawn and no pointer work is done beyond the edge test.
- **Coming back.** With the window restored, minimized, closed or moved to another desktop or display (or the switch
  turned off), the bar is reserved again at once and Flow's desktop runs `keepWindowsInWorkAreas()`, so a window left
  at the very top of that display (dragged there while the bar was hidden) moves below the bar, as when the bar is
  turned on for every display.
- **What keeps its place.** The Dock keeps its top margin (`top={MENU_H}`) and the Control Center and the clock panel
  open under the bar, which is shown while they are open. The desktop widgets lay out on `workAreaOf(d, { steady:
  true })`, the area with every bar shown, so they don't move each time a window is maximized. Notification banners
  follow the main display's work area: with the bar hidden they come down from the top of the display, over the
  window. The Overview uses the same work area, so its strip of desktops starts at the top of the display while the
  bar is hidden there. Snapping to a half or a quarter takes the work area as it is: next to a maximized window it
  starts at the top of the display. The on-screen keyboard keeps the window with the field in view in the same area.
- **Not covered.** A Linux app's own full screen is lord-server's and changes nothing here. A status item's own panel
  (from `registerStatusItem`) doesn't keep the bar: the bar may slide away while it stays open. Classic, Workspaces,
  Luna and community styles don't offer the switch (Settings shows the row on Flow's page only).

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
