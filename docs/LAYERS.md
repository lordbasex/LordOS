# Layers: what is drawn above what

One stacking order for the whole desktop (0.8.1). Menus, popovers, select lists, the Control
Center, notifications, tooltips and prompts are always above the Dock, the menu bar and the
windows, whatever the Dock's position (bottom, left, right), auto-hide, magnification, light or
dark mode, and in right-to-left languages. Clicks follow the same order: a click on a menu that
covers the Dock goes to the menu.

| | |
|---|---|
| ![crown menu, Dock on the left](layers-crown-dock-left-light.png) | ![dark](layers-crown-dock-left-dark.png) |
| The crown menu over the Dock on the left (it used to open underneath it) | Dark mode |
| ![Dock menu over a window](layers-dock-menu-left-dark.png) | ![Dock menu over the menu bar](layers-dock-menu-bottom-light.png) |
| A Dock menu over the windows | A tall Dock menu over the menu bar |
| ![Dock on the right](layers-dock-menu-right-dark.png) | ![Control Center](layers-control-center-dock-right.png) |
| Dock on the right: its menu over the window and the menu bar | The Control Center over the Dock on the right |
| ![select list](layers-select-passwords-light.png) | ![select list, dark](layers-select-passwords-dark.png) |
| Passwords → New item → Category: the list covers the form (the fields used to show through it) | Dark mode |
| ![Classic](layers-classic-left-menu.png) | ![RTL](layers-crown-dock-right-rtl.png) |
| Classic theme, taskbar on the left: its menu over the windows | Arabic, Dock on the right: the crown menu over the Dock |

## Why it broke

The engine's `zIndex` only orders **siblings** (`node_children_ordered` in `server/src/ui/node.c`),
and hit testing walks the same order (`hit` in `paint.c`). The theme drew the menu bar, then the
Dock, and each menu bar menu was a child of the menu bar: with the Dock on the left, the Dock came
later in the tree and covered the crown menu, and also took its clicks. Inside apps, a select
list drawn inside a form row sat under the rows that came after it, whatever its `zIndex`.

## The order

Each layer is a root node of the screen's size with a fixed `zIndex`, above the theme's tree;
content enters it through a React portal (`runtime/index.js`: `layerContainer`, `createPortal`).
A layer node is `pointerEvents: 'box-none'`: lord-server never hits the layer itself, only what is
in it, so an empty part of a layer lets the click through to whatever is below.

| Layer | zIndex | What goes there |
|---|---|---|
| base | 0 | the theme's own tree: wallpaper, desktop widgets, windows (in tree order: kept below, normal, always on top; `WINDOWS.md`, "Always on top") |
| `fullscreen` | 5 | (0.8.10) a window full screen in its own desktop (docs/DESKTOPS.md): over the windows, under the Dock and the bars, which come back over it at their edge |
| `dock` | 10 | the Dock; the Classic taskbar |
| `menubar` | 20 | the top menu bar |
| `floating` | 30 | fullscreen and picture-in-picture windows |
| `overlay` | 40 | the app launcher, search |
| `popover` | 50 | menus, context menus, the Dock's menus, the Control Center, select lists, popovers, the clipboard and emoji panels, the Classic start menu, quick settings, notification panel and snap layouts |
| `modal` | 60 | shell sheets and confirmations (Empty Trash, Restart…, Shut Down…), the print dialog |
| `tooltip` | 80 | tooltips (the Dock's and the Classic taskbar's names) |
| `drag` | 90 | drag images, the Dock's «poof» |
| `notification` | 95 | notification banners, the clipboard toast, the remote desktop badge, the displays' Identify numbers (0.8.5, they never take clicks), the privacy pill in each display's corner (always with a community theme). Since 0.8.9.6.2 above `tooltip` and `drag`: no layer a theme draws in covers them |
| `system` | 100 | permission prompts, Passwords' questions for a browser (`PASSWORDS-BROWSER.md`), the keyring password prompt, the administrator password prompt, Bluetooth pairing, «Keep this display?», the file chooser |
| `agent` | 105 | what says that an AI agent is at work; and two cards of Passwords for a browser (the six digits, and who asks to open it), which must leave the keyboard to the window below |
| `input` | 110 | the input method's candidate window, the on-screen keyboard (`ON-SCREEN-KEYBOARD.md`) |
| `capture` | 120 | Screenshots' area selection (❖⇧4, `wm.setFullscreen(id, true, { capture: true })`): a still of the whole screen, so it covers every other layer and takes the pointer even with a sheet, menu, prompt or Live Speech open. A press on it is `keepFocus`: what was open under the still stays as it was |

Inside one layer, what opened last is on top. The lock screen and the login screen are another
session (`lord-sessiond`, see `SESSIONS.md`), above all of this. Menus of Wayland apps
(`xdg_popup`) are painted by the compositor above everything (`wl_paint_popups`).

### The safety band over a Linux app's own full screen

A Linux window in its own full screen (Chromium's F11, a video player) is presented by the compositor over the whole
scene (`wl.c` `wl_paint_fullscreen`, the GPU's layer 1, or straight to the card). Until 0.8.10 that copy was the last
thing drawn, so the privacy pill, Hands' banner and a system prompt were under it. Now every layer at `notification`
(95) and above, the **safety band** (`server/src/ui/ui.h` `PAINT_SAFETY_Z`: notification, Hands' agent cursor at 99.5,
`system`, `agent`, `input`, `capture`), is painted again over the full-screen window and its menus, on the display it
covers (`paint.c` `paint_safety`; on the GPU path into a transparent picture of the band's box alone, uploaded and drawn
last). Direct scanout of the full-screen window is used only while the band draws nothing there (`wl_try_scanout`):
the pill, a banner or a prompt compose the frame, and when they go the window is scanned out again. Only what draws
counts (a fill, a border, a shadow, a blur, text, an image), so the band's empty layers and full-screen wrappers never
stop scanout. Over that window the band also keeps its input: a click on a node of the band (Stop, a prompt's buttons)
is LordOS's, not the app's (`on_fs_hit`), a node that takes no clicks (the pill) leaves them to the app, and while a
`system` prompt or the `capture` selection shows, the full-screen window never takes the keys back (`fs_takes_keys`):
a password typed into the prompt never reaches the app. A LordOS window in full screen is in `floating` (30), below the
band, as before.

**Full screen in its own desktop** (0.8.10, phase C; docs/DESKTOPS.md): while a Linux window's full screen has a desktop
of its own (`lord.wayland.fullscreenDesktop`, wl.c `wl_set_fs_desktop`), the band starts at the Dock's layer instead
(`ui.h` `PAINT_BAR_Z`, 10; `paint_safety_from`): the menu bar, Dock and taskbars the theme brings back at their edge,
their menus, search and the launcher are painted over the window and are the shell's to click. The base tree and layer 5
stay under it, everything from 95 up is in it either way, and a hidden bar draws nothing there, so scanout is as above.
The keys a LordOS surface takes there stay with it (`fsfocus.h` `fsf_take_own`). Parked (its desktop not in view, the
Overview) or minimized, such a window keeps its full screen and is only not presented (`fs_put_away`). While the bar is wholly
in view there with its own capture indicator (`setBarInView`), the corner pill steps aside (`cornerDisplays` `barShown`,
kept mounted), so one indicator shows; a bar that doesn't say so keeps it. Tests: `engine-test`
`test_fullscreen_safety`, `fsfocus-test`, `fullscreen_linux_scene.mjs`, `fullscreen_linux_headless_scene`.

**The capture pill over a Linux full screen** (maintainer's decision, 2026-12-06): it is not kept there, so the window
keeps going straight to the card. The SDK draws it on the display the window covers for 3 s (`FS_PILL_MS`) when a
capture starts during the full screen (any new app-and-kind pair: a second app's microphone, the camera after the microphone, a cast while a screenshot is listed) or when the full screen begins with
a capture running, and while the person rests the pointer at that display's top edge (`useEdgeReveal`, as a hidden bar
comes back: 400 ms on the edge, gone 500 ms after leaving the top 40 px); leaving the full screen brings the bar and its
pill back. In between nothing of it is in the tree, the band draws nothing and scanout resumes (`sdk/capturemodel.js`
`cornerDisplays`, `fsPillFlashes`; `sdk/capturestatus.jsx` `FsPill`). A LordOS window in full screen, a hidden bar and a
community theme keep the steady corner pill elsewhere. Hands' banner and turn card, notification banners and the system
prompts are unchanged: always drawn over the window. Tests: `engine-test` `test_fullscreen_safety`,
`capture_model_test.mjs`, `capture_fspill_scene.mjs`.

## Using it

```js
import { Layer, Overlay, LAYERS } from '@lordos/sdk';

// a shell surface (themes): drawn in its layer wherever it is rendered from
<Layer name="popover"><ControlCenter … /></Layer>

// a list, popover or menu opened from a control (apps and the SDK)
<Overlay anchor={buttonRef} onClose={() => setOpen(false)}>
  <View style={{ position: 'absolute', top: 32, insetInlineStart: 0, … }}>…</View>
</Overlay>
```

- **Themes:** put every surface above the windows in its layer. The Flow theme's `Menu.jsx`
  does it by itself, so any menu built with it is in `popover`. `startShell` places the SDK's own
  surfaces (search, notifications, prompts, fullscreen windows) in theirs.
- **`Overlay`:** its children are positioned against the anchor's box, so `top: h + 4, left: 0`
  still means «below the button». It is not clipped by a scroll view or the rows below it.
  `onClose` is called on a click outside (the anchor included toggles itself) and on Escape. In
  the desktop's process it goes to the `popover` layer, above the Dock and the other windows; a
  protected window's list stays black in screenshots. In an isolated app's process (`.lpk`
  apps and the system apps with `"process": "isolated"`: Passwords and, since 0.8.2, Mail, Calendar,
  Contacts and Reminders) it goes to the window's own overlay host, above all
  of the window's content (the app's surface is the window, so it can't leave it).
- Used today by: the shell's menus, the SDK's `MenuButton`, `Dropdown`, `Popover` and `Tooltip` (0.8.8.8), the
  «fill from Passwords» button (`AutofillButton`), Settings' pop-up buttons and Passwords' pop-up menus. Reminders'
  popovers are the SDK's `Popover` since 0.8.8.8; Calendar and Contacts keep their own per-window popover host; the
  Terminal's preferences use an inline list.
- **The keyboard (0.8.2).** While anything shows in the `overlay`, `modal`, `system` or `capture` layers (search,
  the launcher, sheets, system prompts, the screenshot selection), no Linux app (Wayland or X11) gets the keys: `runtime/index.js` counts each
  layer's children after every commit and `sdk/wayland.js` gives the compositor keyboard focus 0
  ([PRIVACY.md](PRIVACY.md#system-prompts-take-the-keyboard-082)). `popover` (desktop widgets, snap targets) keeps the app's keyboard, except for a shell menu (the menu bar's, the
  Dock's, a right-click's: the themes' `Menu.jsx`), which holds it while it shows (`holdKeyboard()` in
  `@lordos/runtime`, since 0.8.9.6): its keys, Escape included, are the menu's and never reach the app or a machine's
  guest behind it (`server/tests/vm_keys_scene.mjs`). The emoji and clipboard panels hold it too (E-1, 2026-12-14: their
  search typed into the isolated app or Linux app behind them), and give it back in the same call that closes them,
  before their paste into the app in front (`sdk/emoji.jsx`, `sdk/clipboard.js`, `server/tests/emojikbd_headless.sh`).
- **A window's sheets (0.8.9.6.2).** A dialog over one app window (Settings' file dialogs, a model's or a wallpaper's
  details, its confirmations) is a `<WindowSheet>` (`sdk/layers.js`): drawn in the window's own overlay host (the node
  `AppHost` puts over the window's content), so it moves, stacks and is captured with its window, and a window, the
  launcher or a menu opened later is drawn above it. Never `<Layer name="modal">` for that: the modal layer is above
  every window, and while it shows anything no Linux app gets the keys (above), so Settings → AI's model sheet stayed
  over Thunderbird and the launcher (QA, BUG-D; `server/tests/window_sheet_scene.mjs` also checks that no app under
  `apps/` uses it). `children` may be a function of the sheet's area `{ x: 0, y: 0, w, h }` (`useWindowSheetArea()`).
- **A sheet over one pane of a window.** `<Portal host={view}>` (`sdk/layers.js`) draws its children inside another
  View of the same window: Mail's Settings window gives its pages a host of the size of the whole pane, so a page's
  sheet (New Rule, a signature with Alma) dims the pane and stands over it whatever the height of the page it was
  opened from (`apps/mail/Setup.jsx` `Sheet`, `SheetHostContext`). The host's ancestors still decide what holds there
  (`handsDeny`, `protected`).
- **A modal layer inside a window (0.8.8.7).** A `<Layer name="modal">` still rendered inside an app's window is drawn
  in a box of the layer's size registered as that window's (`wm.addSheet`, `wm.sheetNodes`). Screenshots' window
  capture paints those boxes over the window (`media.screenshot`'s `also`, `paint_capture_until`), so a window with
  such a dialog open comes out with it, and the other windows' sheets and every other layer are still left out (#58).
- **Don't** fight the order with large `zIndex` values: they only order siblings. A new kind of
  surface gets a row in the table above (and in `sdk/layers.js`) instead.

## Blurred surfaces and partial repaints

The menu bar, the Dock, menus and the Control Center blur what is behind them
(`backdropFilter`). The blur reads the screen around the surface, a margin of twice its radius
(`canvas_backdrop_blur`). lord-server only repaints the area that changed, and outside it the
screen still holds the last frame, with the surface's own tint already on it: before 0.8.1, closing
a menu or the Control Center left a lighter band in the menu bar where the repainted area met it.
Now `paint_damage` (`paint.c`, `blur_walk`) grows the damaged area to the whole surface whenever a
change touches a blurred surface or the margin its blur reads, so the blur only sees this frame.
The GPU path composites that same canvas, so it gets the same fix (tested on VM 122 on the CPU
path).

Since 0.8.2 the damage can be several rectangles painted one by one (`paint.c`, "Several damaged
rectangles"; the Monitor's moving map dots; off by default in the 0.8.2 release, `LORD_DAMAGE=multi`
turns it on, see [MONITOR.md](MONITOR.md#082-several-damaged-rectangles-vm-119)). The rule holds for each of them: a rectangle that
touches a blurred surface or its margin grows to the whole surface, and every other rectangle
touching that margin joins it, so a blur never reads a neighbour rectangle half painted
(`test_multi_damage` in `build/engine-test`, against a full repaint).

Since 0.8.6 the margin is repainted together with the surface (`blur_near` in `paint.c`, used by
`blur_walk` and by the several-rectangles rule). Outside the repainted area the screen holds the
last frame's *final* pixels, so whatever is painted above the blurred surface and reaches into its
margin (a sibling's shadow, a menu, the window's own border over a translucent Terminal) was
blurred into the surface's edges, while a full repaint blurs only what lies below it; the
difference stayed until the next full repaint. `test_damage_fuzz` in `build/engine-test` found it
(random trees through lord-server's whole damage pipeline, every painted frame compared with a full
repaint). The cost: a repaint that touches the Dock or the menu bar also repaints the band of twice
the blur radius around it (about 41 px for a 20 px blur; the screen edges cut it). On VM 116 with
Monitor's moving map, with and without a blurred Terminal over it, layout and paint per frame stayed
the same within 0.1 ms (MONITOR.md, "The 0.8.2 integration test, repeated").
The copy of what is below a dragged window (`paint.c`, [WINDOWS.md](WINDOWS.md)) follows the same
rule: since 0.8.6 it is painted again only where it changed, and a part that touches a
blurred surface below the window grows to everything that surface's blur reads. A frame that the
old rule paints whole (what is below changed twice within 8 frames) may use the copy instead, but not
when its damaged box meets a blurred surface below the window: painted whole, that blur reads the last
frame outside the box, and the copy would not give the same pixels.

A blurred surface that an opaque node painted after it covers whole (a translucent Terminal behind
Monitor's window) shows nothing of its blur, so the rule leaves it out (`blur_hidden` in `paint.c`,
0.8.6): before, every change near it repainted the hidden surface and its margin, 45 % of the screen
per frame with Monitor's moving dots over a hidden Terminal (MONITOR.md, "A blurred window hidden
behind Monitor"). The test is the opaque-cover skip's (opaque background, opacity 1 down the tree, no
transform, away from rounded corners, clipped by its ancestors), in paint order; when the window on
top moves, turns translucent or closes, the change reaches the blurred surface and the rule applies
again (`test_hidden_blur_damage`). Since 0.8.9.6.2 the rule and the opaque-cover skip hold on the GPU path too: what
the cover leaves out is only noted for the GPU's list of app windows (`test_gpu_cover`, MONITOR.md).

| | |
|---|---|
| ![before](menubar-band-before.png) | ![after](menubar-band-after.png) |
| Before: the Control Center has just closed, a lighter band from «Help» to «US» | After: the same steps, the bar is even |

## Tests

- `build/engine-test` (`make -C server test`), `test_layers`: layers created in the «wrong» tree
  order still paint and hit in `zIndex` order; an empty layer lets the click through; a `zIndex`
  inside the base can't climb above a layer; `pointerEvents: 'none'` still hides a subtree.
  `test_backdrop_band`: after a menu closes, the blurred bar is repainted whole and matches a full
  repaint (37 levels lighter without the fix).
- On the VM: the screenshots above (VM 122), clicking the crown menu's items over the Dock (they
  open their item, not the Dock's app) and the Passwords category list (picking «Licenses» changes
  the form).
