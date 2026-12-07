# Desktops

Several desktops, each with its own windows, in Flow and Classic. All displays switch together.
There is always at least one, and at most nine. Most of this is SDK work: `lord-server` knows only that a
window is *parked*.

| Code | Role |
|---|---|
| `sdk/desktopmodel.js` | The rules as plain data, no runtime: what shows, what is in front, who has the keyboard, the Overview's layout. `server/tests/desktop_model_test.mjs` |
| `sdk/windows.js` | `w.desktop`, the stores `activeDesktop`, `desktopList` and `desktopNames`, `desktopName`, `renameDesktop`, `moveDesktop`, `wm.moveToDesktop`, `wm.raise`, `useWindows`, `useWindowHidden` |
| `sdk/desktops.js` | Switching, the keys, the saved count and names, the indicator, the animation |
| `sdk/overview.jsx` | The Overview, the same in both themes (it replaced Classic's task view) |
| `sdk/windowshell.jsx` | `display: none` on a hidden desktop, the window's place in the Overview |
| `sdk/wayland.js`, `server/src/wl/wl.c` | The keyboard and the parked state of Linux windows |

## What each window is on

A window opens on the desktop in view and stays on its desktop until it is moved. `wm.focus(id)` and
`wm.open` of an open window bring its desktop into view, so the Dock, the app switcher, a notification and
Search all jump. `wm.raise(id)` brings a window forward on its own desktop without switching.

Picture-in-picture is sticky: it shows on every desktop, and it is never the front window, so it never holds
the keyboard. Back from it, the window stays on the desktop in view. Fullscreen belongs to its desktop.

`useWindows()` gives `windows` (all), `visible` and `focused` (this desktop, and `wm.focused()` agrees), and
`mounted`, what a theme draws. A LordOS app on a hidden desktop stays mounted with `display: none`, because
its state lives in React: an Editor's text, a Help search and a tour step are still there on the way back. It
costs no paint or layout. A Linux window has its state in its own process and its node goes away, as when it is
minimized. Something that animates inside an app asks `useWindowHidden(id)`.

A window a user quits from the Dock while it is on another desktop may refuse with a close guard (unsaved
changes): its desktop then comes into view, so the question is seen.

## The keyboard, a security rule

**A window on a hidden desktop never has the keyboard.** A hidden password field must not collect what
is typed on another desktop, and an app the user can't see must not be able to bring itself forward.

- `keyboardSurface` in `desktopmodel.js` is the only decision, and `sync()` in `sdk/wayland.js` follows it on
  every change of the windows or the desktop. A regression test goes through every order of a set of windows.
- `move`, `resize` and `menu` requests from a Linux app are refused unless its window is on the desktop in view
  (`acceptsAppRequest`). Otherwise an app could switch the desktop with `xdg_toplevel.move`.
- Fullscreen is presented above everything and keeps the keyboard in `wl.c`, whatever the shell says, so the
  rule needs the compositor: `lord.wayland.state(id, max, 0, iconic, parked, covered)` → `wl_set_parked`. A parked window
  loses the keyboard, `wl_set_focus` refuses it, its menus close, and it leaves fullscreen and gets it back when
  its desktop returns. A fullscreen request while parked waits for that. C also slows down a window that is
  minimized, parked or wholly covered (`wl_set_covered`, 0.8.8.8): its frames are paced once a second and it is
  told `suspended` ([WAYLAND.md](WAYLAND.md), "Hidden windows").
- A text field of a mounted LordOS app loses the focus when its window leaves the desktop in view
  (`checkFront` in `sdk/components.jsx`).
- The Overview is in the `overlay` layer, so with it open the keys are the shell's.

## X11 windows

A parked X11 window goes iconic and to the bottom of X's stack through the path a minimized window takes
(`surfaceState().iconic` → `wl_set_minimized` → `xwm_set_state`), so a stale stacking can't catch the pointer.

## The Overview

Ctrl+Up in Flow (with its Ctrl arrows on, below), Super+Tab or the taskbar button in Classic, the Window menu or the desktop's menu in
both, and a four-finger swipe up. The windows of the desktop in a grid, drawn smaller by a transform on their
real frame (lord-server paints a raster of it, so no app redraws; on the GPU path a Linux window's quad is drawn
at the scaled box, with its hole opened there, so it stays live and can't overflow or reach the Dock), with
minimized ones too: a minimized Linux window that has nothing to draw, such as an iconic X11 window, shows its app
icon and title (`OverviewPlaceholder`, behind the body, so a last buffer covers it; a LordOS app gets none, its body is translucent). Along the top, a strip with every desktop: a miniature of its windows' frames and icons
over the wallpaper, since the other desktops' windows aren't drawn. There is no capture of those.

- Click a window to go to it; Esc, a click on the wallpaper or the same key closes. Tab, the arrows and Enter work.
- Click a desktop to show it there; click the one in view to leave. The button at the end adds one; × on a
  hovered desktop closes it.
- Drag a window to a desktop, or to the add button, to move it.
- Drag a desktop along the strip to change the order: the others make room, and its windows go with it.
- Double-click a desktop's name to rename it (Enter or a click elsewhere keeps it, Esc cancels). Right-click a
  desktop for **Rename…**, **Move Left**, **Move Right** and **Close Desktop**.

## Names and order

A desktop is called "Desktop 2" by its position until it is given a name: in the Overview, or in
**Settings → Desktop & Dock → Names**. An empty name goes back to the default. The name is used everywhere a
desktop is named: the indicator, the Overview, **Move to Desktop**, and the " · Work" after a window of another
desktop in the Dock menu, the Window menu and the app switcher. A name is one line of at most 32 characters.

The order is `desktopList`; windows carry the desktop's id, so moving a desktop moves its windows, and a desktop
with no name of its own takes the default name of its new position. The rules are `cleanName`, `withName`,
`namesByPosition`, `moveDesktopTo` and `stripSlot` in `desktopmodel.js`.

Ctrl+Down shows the windows of the app in front on this desktop, with no strip. A fullscreen Linux app is presented
above every layer, so the Overview doesn't open over it.

A theme mounts `<OverviewBackdrop />` under its windows, `<OverviewChrome />` and `<DesktopHud />` above them,
inside its `ThemeProvider`, and draws `mounted` through `WindowShell`.

## Closing a desktop

Its windows move to the next one, or to the previous for the last, and that desktop comes into view if it was
showing. The last desktop can't be closed.

## Keys and gestures

| | Flow | Classic |
|---|---|---|
| Overview | ⌃↑ (option) | ❖Tab |
| App windows | ⌃↓ (option) | |
| Previous, next desktop | ❖⌃← ❖⌃→ · ⌃← ⌃→ (option) | ❖⌃← ❖⌃→ |
| New desktop | Overview | ❖⌃D |
| Close desktop | Overview | ❖⌃F4 |

⌃ arrows are word movement in apps, in Linux apps and in the Terminal, so in Flow (and Workspaces) they are
the Desktops keys only when **Settings → Desktop & Dock → Desktops → Use Ctrl + arrow keys for Desktops**
(`apps/settings/Desktops.jsx`) turns them on (`settings.desktopArrows === true`). Off, the default since 0.8.9.1
(#201; settings migration 8 turns off the `true` that every user had saved since 0.8.7), the entries don't apply and
the theme asks for the `flow` key table instead of `flow-desktops` (`server/src/wl/keygrab.c`), so the keys reach
apps. ❖⌃ arrows always switch desktops. See [SHORTCUTS.md](SHORTCUTS.md).

Left and Right follow the layout: in a right-to-left language the strip is mirrored, and ⌃← goes to the next
desktop. There is no wrap at the ends: the indicator shows where you are.

A sideways swipe switches desktops; with only one it switches windows as before ([TRACKPAD.md](TRACKPAD.md)). The
themes register `desktopSwipe` with `registerGestureActions`. Swiping left brings the next desktop. Up with three
fingers stays the launcher or the start menu, and with four it is the Overview, when four-finger swipes
are on: **Settings → Desktop & Dock → Desktops → Four finger swipe switches desktops** (`trackpad.swipe4`, also in
Settings → Mouse & Trackpad).

## The switch

The windows arriving slide 56 px and fade in over 170 ms, on their cached raster: `lord.setStyle` on each one's
node, no React render per frame. The windows leaving are gone at once. A small indicator shows the desktop's name for
800 ms. With Reduce motion there is no animation, and when nothing is switching, no timer runs. In a session left
alone, `lord-server` used 0 CPU ticks in 10 s with three desktops and windows open (VM 116).

## What is kept

- `settings.desktopCount`: the number of desktops, across sessions.
- `settings.desktopNames`: their names by position (`''` for the default, unnamed ones at the end left out, `null`
  for none). Desktops are numbered again at each start, so the order is kept by everything naming a position:
  these names and each window's `desk` below. Reordering schedules a session save.
- Session restore ([SESSIONS.md](SESSIONS.md)): each entry has `desk`, its position in the list, left out for the
  first, and `sessionSaved.active` is the desktop in view. A window that comes back opens directly on its desktop,
  so it takes neither the front nor the keyboard of the desktop in view. Only a sane position is read back.
  LordOS apps reopen directly; Linux apps (`desktop:`) and web apps (`web:`, since 0.8.8.10: before, they were saved
  but never relaunched) are launched as a Dock click, and their window takes its saved frame, desktop and state as it
  arrives (`setLinuxPlacement`).
- A theme switch keeps the desktops, the desktop in view and each window's place, Linux windows included.

## Full screen in its own desktop

(0.8.10) With Settings → Desktop & Dock → Desktops → "Full screen in its own desktop" on (the default) in a theme
that declares `fullscreenDesktops` (Flow, Classic, Luna), a LordOS window going full screen (`wm.setFullscreen`, from
the app, the Window menu's Enter Full Screen, ❖⌃F or the maximize button's menu) gets a **transient desktop**:

- It goes right after the desktop the window was on (its *home*), is named after the window's app, comes into view and
  holds that window only. Its id is negative (`sdk/desktopmodel.js` `isTransient`), so it never meets a kept id.
- `desktopList` holds the kept desktops only; `desktopStrip` is the order on screen (each transient desktop after its
  home, `stripOrder`). Everything that counts or names desktops by position reads `desktopList`: Settings' count and
  names, `settings.desktopCount` and `desktopNames`, session restore (`indexOfDesktop`, `activeIndex`: a transient
  desktop is saved as its home's position), a theme switch (`desktopsForThemeSwitch`), `desktopAt`, Move to Desktop and
  Workspaces' activities. The switching keys, the swipe, the brief indicator and the Overview's strip read
  `desktopStrip`.
- It is removed when its window leaves full screen, closes, is minimized, goes picture-in-picture or is sent to another
  desktop (a subscriber of the window list, `sdk/windows.js`); the window goes back to its home with the frame it kept.
  Closing its home moves it along with the home's windows (`rehome`). ❖⌃F4 (Classic) on it leaves full screen.
- A window opened while it is in view opens on its home, which comes into view unless the window is already in view on
  another display; `wm.moveToDesktop` to it sends to its home.
- **Other displays.** Desktops are global, so while a transient desktop is in view only its window's display shows it;
  every other display keeps showing its home's windows (`setTransientViews`, read by `onDesktop`). They stay mounted,
  unparked, clickable and can take the keyboard. This is the least surprising choice in a global model: the person
  keeps working beside a full-screen video, as with separate spaces per display on macOS.
  A press on a Linux window's own full screen reaches no node of the shell, so lord-server tells the shell (`pressed`,
  `wl.c` `fs_pressed`) and the window comes forward; and every `wm.focus` tells lord-server the keyboard's window again,
  even one already in front (`focusAsked`, `sdk/wayland.js`), so a click into a window on another display always takes
  the keys from the full-screen one (`tests/fskbd_headless.sh`, three displays).
- **Bars.** `useFullscreenBars()` names the display a transient desktop in view covers (none in the Overview). There the
  menu bar and Dock (Flow) or taskbar (Classic, Luna: `<FullscreenEdge>`) slide out and come back over the window when
  the pointer rests at their edge (`useEdgeReveal`). The window is drawn in the `fullscreen` layer, under them; the
  capture indicator's pill (`notification`), Hands' banner (`agent`) and system prompts stay above.
- In the Overview its card is black with the app's icon and name; it can't be renamed or dragged, and its × or its menu's
  Exit Full Screen leave full screen. Windows can't be dropped on it.
- **Linux and Xwayland apps** (phase C). When lord-server shows a Linux window full screen (the app's own request: F11,
  a video; its "fullscreen" event, `sdk/wayland.js`), the window gets a transient desktop the same way
  (`linuxFullscreenDesktop`, a record with `linux: true`). Its full screen stays lord-server's: the record only moves
  the window and tells lord-server (`lord.wayland.fullscreenDesktop(id, true)`) to draw the shell's bars, Dock, menus,
  search and launcher over it from the Dock's layer up and to leave the keys a LordOS surface takes there (docs/LAYERS.md
  "The safety band over a Linux app's own full screen"). Switching away parks the window as any window on a hidden
  desktop, but its full screen is kept: lord-server only stops presenting it (wl.c `fs_put_away`), the app never hears
  of a full screen it didn't ask to leave (Chromium's F11 lost count when it did), and the shell hears "unfullscreen"
  with `away`, so the desktop stays (`args.fsAway`); back on it, it is presented again. The Overview parks it too while it shows. A plain
  "unfullscreen" (the app left full screen) removes the desktop; the Overview card's × asks lord-server to end its full
  screen (`lord.wayland.exitFullscreen`). The window and the record enter and leave in an order that never parks the
  window on the way, which would take its full screen away and give it back. The capture pill keeps fs-pill's rule (3 s
  when a capture starts or the full screen begins, and at the top edge).
- Off (the setting, Workspaces, a community theme, a capture, an isolated app's window): full screen stays in place, a
  LordOS window in the `floating` layer above the bars and a Linux window over the whole scene, as before.

## Checked

`server/tests/desktop_model_test.mjs` and `build/keygrab-test`. On VM 116, an isolated headless session driven
over `remote.sock`, with a small Wayland client that logs keys, focus and `configure` states (2026-10-31):

- Keys reach only the window of the desktop in view, in both directions, with both themes.
- A window on a hidden desktop asked for fullscreen and for a move with a stale serial: nothing on screen changed,
  the desktop didn't switch, the keys stayed on the desktop in view, and `configure` said `fs=0`. On its return
  the request took effect (`fs=1`, keyboard). Switching away parked it again (`fs=0`, `leave`).
- The Overview in both themes with a live Linux window, adding, closing, dragging a window to another desktop.
- ⌃↑ ⌃← ⌃→ with the option off: all reached the app, and nothing switched.
- A Help search and tour step survived switching away and back, with no keys reaching the hidden field.
- Dock click and app switcher jumping desktops, Move to Desktop, session restore after a stop, a live theme switch.

| ![Flow](desktops-overview-flow.png) | ![Classic](desktops-overview-classic.png) |
|---|---|
| The Overview in Flow | The Overview in Classic |

![Move to Desktop](desktops-move-menu.png)

**Not checked yet:** X11 windows (VM 116 has no Xwayland), a real monitor or GPU (these sessions compose on the CPU in
memory), the animation's look (the capture only delivers still frames), a right-to-left language on screen, real trackpad swipes,
picture-in-picture across desktops.
