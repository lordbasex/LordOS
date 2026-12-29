# Several displays and sharp HiDPI

LordOS drives every connected display at once, as one desktop (**extend**) or showing the same
picture (**mirror**), and draws each display at its own scale — 100 to 300 % in 25 % steps (the recommended one at most 200 %),
and 75 or 80 % for more space on a small screen (0.8.8.10, GitHub #158; see "Below 100 %") — with
text, vectors and images rasterized at the display's real resolution. A 4K panel at 150 % next to
a 1080p one at 100 % is sharp on both. Tested on VM 118 (`lordos-notes`) with two virtio-gpu heads
(1280×800 and 2560×1600), on the CPU path and on the GPU path (Mesa llvmpipe forced).

| | |
|---|---|
| ![extend](displays-extend.png) | ![mixed](displays-mixed-dpi.png) |
| Two displays extended: the About window spans both (100 % + 100 %) | Mixed DPI: Settings spans a 100 % display and a 150 % one; each half is drawn at its display's resolution |
| ![arrangement](displays-arrangement.png) | ![mirror](displays-mirror.png) |
| Settings → Displays: the arrangement (drag a display; it snaps next to the other) | Mirror: the 2560×1600 display shows the main one at 200 % (fitted), sharp |
| ![150](displays-150.png) | ![gtk](displays-gtk-150.png) |
| 100 % (left) and 150 % (right) at native pixels: same UI, both sharp | GTK 4 on the 150 % display: it renders 1242×944 for 828×629 logical (fractional-scale-v1 + viewporter), copied 1:1 |
| ![terminal](displays-terminal-150.png) | ![rotated](displays-rotated.png) |
| The Terminal at 150 %: same 105×24 grid, glyphs rasterized at 1.5× | Per-display rotation: the second display at 90° (portrait, 150 %) |
| ![gpu](displays-gpu.png) | ![unplugged](displays-unplugged.png) |
| GPU path (llvmpipe, `LORD_GPU=1`): two EGL surfaces on one context, GTK at 150 % | The second display unplugged: its window came back to the main one |
| ![classic](displays-classic.png) | |
| The Classic theme: its bar on the main display, the second one is all work area | |

The cursor plane is not in `screendump`; on the CPU path the cursor is drawn into the frame and
shows in the captures.

## The model

- **One logical space.** Layout, styles, the pointer, window frames, `getLayout`, hit testing and
  Wayland surface coordinates are in **logical px**. Every display shows a rectangle of that space
  (`x, y, w, h`) at its scale `k` (physical px per logical px). Its logical size is its mode
  (after rotation) divided by `k`: a 2560×1600 display at 150 % is 1707×1067 logical.
- **The arrangement** is saved by EDID identity, relative to the main display's top-left corner,
  and normalized so the space starts at (0, 0) (`ui.width × ui.height` is its bounding box; the
  theme's root covers it). Two monitors with the same EDID identity (no serial, or two virtual
  heads) get the connector appended (`RHT-1234-QEMU_Monitor@Virtual-2`).
- **Mirror**: every display shows the main display's logical rect, each one fitted at its own
  scale (`k = min(pw / w, ph / h)`) and centered (letterbox). Each is rendered, not copied, so a
  bigger mirror is sharp.
- The **main display** gets the Dock, and it is never drawn on another one, not even while it hides at an edge with a
  monitor past it ([DOCK.md](DOCK.md#auto-hide-at-no-cost)). Since 0.8.8.6 Flow draws a full menu bar on **every**
  display (on by default; Settings → Desktop & Dock → Menu Bar → "Show the menu bar on every display",
  the same switch as Displays → "Show menu bar on all displays", `settings.menuBarAllDisplays`, absent =
  on). Each bar has its own clock, status items, search, Control Center and notifications panel,
  which open on that display under the clicked item; the app's menus are lit on the display with the
  focused window and dimmed on the others (a click there lights that bar and opens the menu there).
  One timer serves every clock (`sdk/ticker.js`); which bar is lit, the panels' placement and the
  bars per display are `sdk/menubarmodel.js` (`server/tests/menubar_model_test.mjs`,
  `menubar_test.mjs`). Mirrored displays get the main display's bar only. The work area is per
  display and reserves the bar's height on each display that has one. With Menu Bar → "Hide the menu bar when a
  window is maximized" on, the work area stays the same; a maximized window alone takes its display's bar strip, and
  that display's bar comes back at its own top edge ([DOCK.md](DOCK.md#the-menu-bar-over-a-maximized-window)).
- Classic does the same with its **taskbar** (0.8.8.6, the same setting; Settings → Desktop & Dock →
  Taskbar → "Show the taskbar on every display"): every display gets a whole taskbar (start button,
  pinned and running apps, Trash, tray and clock). Every bar shows every app (the window list is
  global). The start menu, quick settings, notifications and the calendar open on the display whose
  bar was clicked; ❖, ❖A and ❖N open them on the display under the pointer. The clocks share one
  timer and the tray's network glyph one 5 s poll; each bar takes pins dropped on it
  (`registerDockTarget` accepts several bars). Menus stay inside the display they open on.
  `themes/classic/placement.js`, `server/tests/classic_taskbar_test.mjs` (three monitors).

The math is in `server/src/outputs.c` (pure functions, `build/outputs-test`, 131 checks): scale
rounding and the recommended scale, logical ↔ physical, damage rectangles, mirrored views,
snapping, checking a dropped position (`out_fits`) and a whole arrangement (`out_valid`), fixing overlaps after a change, normalizing, the pointer across displays and the
display with most of a window.

## Below 100 % (0.8.8.10, GitHub #158)

A scale below 100 % gives a display more logical pixels than it has: a 1280 × 800 laptop at 75 % is a 1707 × 1067
desktop, at 80 % 1600 × 1000. Only **75 and 80 %** are accepted (`OUT_SCALE_SMALL_A`/`_B` in `server/src/outputs.h`,
`out_scale_valid`); 50–70 % and 85–90 % are not, nothing rounds to them (`out_scale_round` stays at 100 and above) and
the recommended scale never goes there. Settings → Displays offers them while the desktop stays within 2560 × 1600
logical (`scaleChoices` in `sdk/displaylayout.js`: a 1080p, 1200p, 1366 × 768 or 1280 × 800 display, also rotated; not
1440p or 4K, whose desktop would be larger than the UI engine is measured for) and shows one of them as an extra tile
before the others (the current one, else 75 %), with a note under the tiles when one is chosen.

What it takes in lord-server: nothing new in the drawing. The transform (`physical = (logical − origin) × k`) was
already used with k < 1 by a mirrored display smaller than the main one; layout, text, images, blurs and damage use the
same `k` (`paint_view.k`). What stays at 100 %:

- **Wayland clients** are asked for 100 % (`wp_fractional_scale_v1` 120, `preferred_buffer_scale` 1; `client_pct` in
  `wl.c`) and LordOS draws their buffers smaller (bilinear), since several toolkits don't handle a preferred scale below
  1. They look a little softer than LordOS's own UI, which is rasterized at the display's pixels.
- **X11 apps** get 100 % (`xws_pick` clamps to `XWS_MIN`, no `Xft.dpi`) and are drawn smaller the same way.
- **The pointer** keeps its 32 px size (`cursor_effective_pct` never goes below 100).
- `wl_output.scale` is 1 and `xdg_output`'s logical size is the larger desktop size.

Tests: `build/outputs-test` (75 and 80 valid, 50/70/85/90 not, the logical sizes, a 75 % view covering its whole frame
and one logical pixel still covering a physical one), `build/engine-test` `test_scale_below_100` (75 and 80 %: the first
frame reaches the last row and column, and 40 partial repaints with moving shadowed windows, text, a blurred bar and
hidden boxes match a full repaint), `server/tests/display_layout_test.mjs` (the choices and tiles). Not yet checked on
the VM or real hardware with a screenshot.

## Numbers, identify and snapping (Settings → Displays)

Like macOS's "Arrange Displays", with more than one display (extend mode):

- **Numbers.** Every active display gets a number: the main display is **1**, the others follow in
  the order `lord.display.list()` gives them (connector order). `displayNumbers(outputs)` in
  `sdk/displaylayout.js` computes them; the arrangement's tiles show the number in a small circle
  next to the name, and the selected display's header shows "Display 2" next to its name. Making
  another display the main one renumbers them (the main one is always 1). No numbers in mirror mode
  or with a single display.
- **Identify.** Clicking a tile (without dragging it) or the **Identify** button under the
  arrangement calls `identifyDisplays(ids?)` (`sdk/displaysui.jsx`, exported by `@lordos/sdk`): the
  number is drawn big (a 120–240 px rounded badge, 30 % of the display's short side) centered on
  the real display for 1.5 s, fading in (120 ms) and out (the last 450 ms) with `lord.setStyle`
  on the overlay's opacity (no React render per frame; no fade with "Reduce motion"). The clicked
  tile flashes (lighter fill, accent ring) for the same time. The badges are `<DisplayIdentify />`,
  mounted by `startShell` in the `notification` layer (`sdk/index.js`, see `LAYERS.md`), so both
  themes get it without code of their own. Each badge sits at its display's global logical
  rectangle (`lord.screen.displays`, matched by connector), since the desktop is one space across
  displays; it takes no clicks (`pointerEvents: 'none'`).
- **Magnetic arrangement.** While a tile is dragged, `snapDisplay(rects, i, x, y, threshold)`
  moves each axis independently to the nearest of these targets within 12 preview px (converted
  to logical px with the preview's scale): edge to edge (its left on the other's right, its right
  on the other's left, the same for top/bottom), starts aligned (tops or lefts), ends aligned
  (bottoms or rights) and centers aligned. Only displays near on the other axis (no further than
  the threshold) attract an axis, so a display far below another doesn't stick to its side. The
  preview's scale is frozen during the drag, so the tile follows the pointer; it is dimmed while
  its position would not be valid.
- **On drop**, `resolveDrop(...)` returns the snapped position when it is valid (it overlaps no
  display and shares an edge, at least one pixel and not just a corner, with one of them); otherwise
  the nearest valid position: beside, above or below each display, with the position along that
  edge kept (clamped so the edges share a pixel), aligned to the start, end or center when within
  the threshold, or slid just past a display that is in the way. Any relative position is allowed:
  side by side, stacked, or offset diagonally as long as edges touch.
- **lord-server keeps it exactly.** `lord.display.arrange(conn, x, y, true)` (`display_arrange`)
  checks the position with `out_fits` (the same rule as `placementOk` in the SDK); a fitting
  position is kept as is (`out_snap` with no alignment), anything else is still snapped next to a
  display with the old 24 px alignment. `out_fix`, run on every plan, leaves a valid arrangement
  alone (`out_valid`: no overlaps and every display joined through shared edges), so a chain such as
  main ← display 3 ← display 2 is no longer re-snapped onto the main display; only an arrangement
  that overlaps or has floating displays (after a scale or resolution change, an unplug, or dragging
  away the display in the middle of a chain) is re-snapped in order.
- Tests: `server/tests/display_layout_test.mjs` (numbers, touching, the snap targets, drops on top,
  in empty space, corner-only, three displays, and a sweep of about 25,000 drops that must all touch and
  never overlap; run by `make -C server test` through `run_suites.sh` when node exists) and the
  `out_fits`/`out_valid`/chain checks in `build/outputs-test`.
- **Not recorded on real hardware:** no check of the identify badges and the drag on real monitors is
  written down yet, though the maintainer's three-monitor RX 580 PC and community machines with two
  displays exist (`HARDWARE-REPORT.md`); VM 118's two virtio-gpu heads are the recorded check.

## How it is drawn

```
 layout (once, logical) ─ paint_damage (once, logical damage)
        │
        ├─ display 0 (its flip done?) ── paint_out: damage → physical rect, paint_root with
        │                                  paint_view {x, y, k, dx, dy} into its own frame
        ├─ display 1 …                    (a display whose flip is pending keeps the damage)
        └─ capture view (only for "all displays" in remote desktop / recording)
```

- **`paint_view`** (`ui/paint.c`): every coordinate, radius, border width, shadow offset and
  blur, backdrop blur, padding and font size goes through `(logical − origin) · k`. Text is
  rasterized at `font_size · k`; line breaks and glyph positions come from the logical metrics
  (`text_paint_scale`, in `text.c` and `textlayout.c`), so text wraps exactly where layout
  measured it. Images are drawn from their source pixels into the physical box (a high-resolution
  icon is sharp at 200 %).
- **The Terminal** keeps its rows and columns from the logical cell; a scaled display draws its
  glyphs at `font_size · k` and places each cell at `round(col · cw · k)`, so rows land where
  the logical damage and the mouse expect them (`term/term_paint.c`, `COLX`/`ROWY`).
- **Per-display frames and flips.** Each display has its frame (`Out.scene`, physical size), its
  dumb buffers or GBM surface, its page flips (events routed by CRTC in `kms_dispatch_heads`) and
  its own vblank pacing: a frame is painted for a display only when its previous flip is done;
  until then its damage accumulates (`Out.pend`). Wayland frame callbacks and `wp_presentation`
  follow the main display.
- **CPU path, presenting**: unchanged per display — each KMS buffer gets only what changed since
  it was last drawn into (`stale`/`curs`), plus the cursor at that display's scale
  (`cursor_image_pct`: the vector shapes rasterized at 32 px × k).
- **GPU path**: one EGL context, one GBM/EGL window surface and one UI texture per display
  (`gpu_add_output`); app textures (shm and dmabuf) are shared and drawn per display at its scale
  (`wl_gpu_draw_layer` converts with `paint_view`). Direct scanout only with one display. The
  hardware cursor goes on the plane of the display under the pointer; the others hide theirs.
- **Rotation** is per display (the frame is composed upright and copied rotated). A rotated
  display turns the GPU path off, as before. With an accelerometer, the built-in panel can also
  turn by itself ("Rotate automatically", `hw/accel.c`, docs/SETTINGS.md): the orientation is
  added to the chosen rotation, and a touchscreen turns with its panel.
- **The window-drag layer** (`docs/WINDOWS.md`) belongs to the display with most of the window:
  its layer and "what is below" are in that display's physical pixels. On the other displays the
  window is painted normally while it crosses.

## Displays come and go

- **Hotplug**: a DRM uevent queues a resync; `main.c` builds the plan (`display_plan`) between
  frames, keeps `out[0]` (it owns the card's fd), opens a head on a free CRTC for a new display
  (`kms_head_open`), modesets the ones that changed and closes the ones that left. A plan
  identical to the current one does nothing.
- **Probing**: `kms_outputs` reads the connectors' current state, as libdrm's
  `drmModeGetConnectorCurrent` does, and makes the kernel probe them again only when asked
  (`kms_request_probe`). A probe reads each monitor's EDID over DDC, hundreds of ms on HDMI, and
  `kms_outputs` runs for every display list sent to the theme. A probe is asked for:
  - at the start, and whenever the session comes back to the screen (`display_attach` in `main.c`:
    after another session or a text console, and when lord-sessiond lends the monitor again after a
    sleep), since the uevent of a monitor plugged in or out meanwhile went to nobody;
  - on a DRM uevent of the card driven (`display_hotplug`);
  - when the computer wakes (`display_resumed`, from logind's `PrepareForSleep(false)` in
    `hw/sleeplock.c`): a monitor plugged in or out while it slept may come with no uevent at all;
  - on a lid change (`display_set_lid`).
- **Which uevents count** (`uevent_displays` in `hw/uevent.c`, `build/uevent-test`): any `drm` uevent
  of the card driven probes and makes a new plan: `HOTPLUG=1`, a connector's own `change` or `add`,
  and also a `drm` change that says nothing more or is cut short, because nothing proves the monitors
  are the same and a probe too many costs less than a stale list. A `backlight` change alone only
  sends the list. The battery, the lid's ACPI button and everything else don't touch the displays
  (the lid comes from logind, below).
- **Backlight uevents** (every brightness change: a key, the slider, another program) only send the
  list again for its backlight value (`display_backlight_changed`): no probe, no resync. They used to
  go through `display_hotplug`, and on a laptop with an HDMI monitor each step of the brightness
  slider probed both displays several times and held the main loop for about 2 s; the slider
  missed the button's release and followed the pointer until the next key (pull request #321, by
  zdienos).
- **Unplugging**: the theme gets the new `lord.screen.displays`; the SDK moves windows that are no
  longer on any display to the main one (centered) and keeps the others inside their display's
  work area.
- **The login screen** follows the same DRM uevents since 0.8.5 (without the system bus), so a monitor
  plugged in after boot shows it (a Raspberry Pi 5 booted without HDMI used to stay without video until
  restarted), and it lays out its clock, users and buttons again on the main display.
- **The lid** (`hw/lid.c`, issue #97): lord-server reads logind's `LidClosed` on the system bus
  (Properties.Get, then PropertiesChanged from logind's own connection; nothing grabbed, nothing
  polled, logind keeps its own lid handling). While the lid is closed and another display is
  connected, `display_plan` leaves the built-in panel (eDP, LVDS, DSI) out: its head is closed as on
  an unplug, the windows move to the other displays, and an external display becomes the main one
  if the panel was. With only the panel connected it is kept: the only display is never turned off.
  It comes back when the lid opens. Never saved; Settings lists it as off because of the lid
  (`lidClosed`). The login screen has no system bus and does not follow the lid.
- **Turned off by the person** (#406; Settings → Displays, "Use this display"; `setDisplayOn(conn, on)` in the SDK, so every
  theme has it): `display_plan` leaves the display out, as on an unplug: its head is closed, the windows move and another one
  stands in as the main display. Turning it off is live until "Keep" and undone by the 15 s countdown; turning it on is applied
  and saved at once. Kept in `displays.json` by connector, `"off": ["HDMI-A-1"]`, not by monitor: the same monitor on another
  port shows. The chosen main display stays chosen, and is the main one again when it is back on.
  - Never the last one: `display_set_off` refuses the only active display, and `off_hides` ignores the list while no connected
    display is free of it (the only one plugged in, or every one marked). Nothing is erased, so it applies again as soon as
    another display is there.
  - A display left out of the plan can be lit when the session takes the card: the lock screen uses every display, and
    lord-sessiond keeps them lit with a black frame when the monitor changes hands. `outputs_apply` turns off the connected ones
    that nobody uses (`kms_off_unused`), the panel under a closed lid too.
  - With the lid closed, a display turned off counts as unplugged: if nothing else is on, the panel stays on.
  - Settings lists it with `off: true` in `lord.display.list()`. The login screen, which is also the lock screen, has no
    `displays.json` and shows on every display.
  - Tests: `build/lid-test`, `build/kms-recover-test` (`kms_unused_crtc`), `tests/display_layout_test.mjs`, `tests/display_off_scene.mjs`.
- **No free CRTC** (the card drives fewer displays than are connected): the display is listed as
  connected but not active, and Settings says so.
- **Settings** changes are live with the 15 s "Keep these display settings?" countdown (mode,
  rotation, scale, a display turned off); arrangement, mirror, main display and capture apply and are saved at once.

## The theme and the SDK

- `lord.screen.displays`: `[{ id, name, connector, x, y, w, h, pw, ph, scale, main }]`, and
  `lord.screen.mirror`; `__lordScreen` when they change. The runtime exports `displays()`,
  `mainDisplay()`, `displayAt(x, y)`, `displayFor(rect)` and `mainBox()` (the SDK re-exports them;
  `displays` as `screenDisplays`).
- `configureWindows({ workArea })` accepts a function `display → rect` (menu bar and Dock margins
  per display); an object is still the main display's area.
- New windows (LordOS and Linux) open on the display under the pointer; maximize uses the work
  area of the display with most of the window; `wm.beginMove` passes each display's top limit, so
  a window never goes under a menu bar but can go up to the top of a display without one.
- System dialogs (permission prompts, Search, clipboard, keyring, print dialog, the display
  confirmation) go on the main display (`mainBox()`); fullscreen SDK windows cover their display.
- Both themes: wallpaper per display, a menu bar (Flow) or a taskbar (Classic) on every display
  (the main one alone with the setting off), the Dock on the main display, the app launcher on the main
  display and Control Center on the display of the menu bar it was opened from.
- **Window menu → Move to <display>** (0.8.5, both themes, `sdk/windowmenu.js`): one item for every
  other display; `wm.moveToDisplay(id, displayId)` (`sdk/windows.js`) keeps a snapped window in its zone
  on the new display and keeps any other window's place relative to the work area, shrunk to fit.

## Wayland

| Protocol | Version | What it does |
|---|---|---|
| `wl_output` | 4 | one global per display: geometry with the logical position, physical mode, `scale` = the scale rounded up (legacy clients render at 2 for 150 % and LordOS downscales), name (connector) and description (EDID name); updated live, removed on unplug |
| `zxdg_output_manager_v1` | 3 | logical position and size of each output |
| `wp_fractional_scale_v1` | 1 | `preferred_scale` per surface (×120): the densest display it touches |
| `wl_surface` 6 | — | `enter`/`leave` per display, `preferred_buffer_scale`; `set_buffer_scale` is honored |
| `wp_viewporter` | 1 | now also on the CPU path: crop and scale with a bilinear blit (`canvas_blit_scaled`) |

A client's buffer is drawn into its logical box at the display's resolution: 1:1 when it rendered
at exactly that size (fractional-scale clients), scaled otherwise. lord-server logs how each app
renders, once per change:

```
wayland: org.gtk.Demo4: buffer 1242x944 for 828x629 logical (1.50x; buffer_scale 1, viewport yes, fractional yes, preferred 150%)
```

A fullscreen app covers the display its window was on, at that display's logical size; menus stay
inside their parent's display.

## Capture

Settings → Displays → "Screenshots and sharing": **main display** (default) or **all displays**.

- Main display: screenshots are painted at the main display's physical resolution (sharp at
  150 %); screen recording and the remote desktop get the main display's frame, and remote pointer
  coordinates are mapped back through its view.
- All displays: a capture view of the whole logical space at 100 % is painted only while someone
  watches or records (`Out cap` in `main.c`).
- Screenshots captures each display on its own whatever this setting says (0.8.8.6): ❖⇧3 saves a file per display and ❖⇧4 selects on any of them, each capture at its display's physical resolution (`media.screenshot(app, { display: id })`, the display's `lord.screen.displays[].id`).
- A window or area picked in Screenshots is in logical pixels; `apps/screenshots/geometry.js`
  turns it into the capture's pixels (× the main display's scale, from its origin), so at 200 % a
  window comes out whole (tests: `server/tests/screenshots_model_test.mjs`).
- On the GPU path a window whose content is only a GPU buffer (dmabuf: a browser, a game) is read
  back from its texture for a screenshot (`capture_readback` in `wl/wl.c`); before, the capture
  showed its frame and shadow with nothing inside.

## Measurements (VM 118, CPU path, 4 vCPU)

Window drag (the About window, 6 s circles at 125 events/s with a uinput tablet; lord-server's
`drag:` line). "Work" is lord-server's time per rendered frame (JS of the pointer + layout +
paint + present).

| Setup | Work per frame | Paint | Present | Frames/s |
|---|---|---|---|---|
| One display 1280×800, the build before this change | 6.38–6.51 ms | 5.60–5.74 ms | 0.32 ms | 123 |
| One display 1280×800, this build | 6.73–6.94 ms | 5.89–6.02 ms | 0.38–0.43 ms | 120–121 |
| Two displays (1280×800 + 2560×1600 at 100 %), drag on the main one | 5.72–5.83 ms | 4.90–5.01 ms | 0.35 ms | 147 renders (700 moves) |
| Drag on the 2560×1600 display at **100 %** | 3.16–3.41 ms | 2.17–2.39 ms | 0.43–0.45 ms | 126 |
| Same window on the 2560×1600 display at **150 %** | 5.09–5.13 ms | 3.93–3.95 ms | 0.70 ms | 142–144 renders |
| Window spanning 100 % + 150 % | 5.98 ms | 4.52 ms | 0.66 ms | 60 (1.5 s line drag) |
| GPU path, two displays, llvmpipe (`LORD_GPU=1`) | 28.6 ms | 3.89 ms | 23.9 ms | 33 |

- With two displays a frame is rendered each time *either* display finishes its flip, so there
  are more (cheaper) renders than pointer moves; CPU per second of dragging went from ~822 ms/s
  (one display) to ~855 ms/s (two displays), about +4 %.
- 150 % paints 2.25× the pixels of 100 % for the same window; the paint time grew ×1.7.
- One display, this build vs. before: about +0.3–0.4 ms per frame (+5 %), from the per-display
  bookkeeping (damage per display, view transform, cursor per display). The drag layer keeps its
  behavior: one layer render at the start, then only copies (`capa: 1005 pintadas` = one "below"
  build + 5 layer renders, ~720 copies).
- llvmpipe composes two displays (one of them 2560×1600) in software: on a real GPU "present" is
  close to 0. This is why the GPU path stays off by default without 3D acceleration.

Scripts (scratchpad, one per VM): `uinput-monitors-118.py` (tablet; `move`, `drag`, `line`,
`wheel`, `size`), `measure-monitors-118.sh`, `head-monitors-118.sh` (plug or unplug the second
virtual monitor: an RFB `SetDesktopSize` to QEMU's VNC server of head 1), `shot-monitors-118.sh`.

## VM 118 setup for two displays

```
qm set 118 --args "-global virtio-vga.max_outputs=2 -vnc unix:/run/lord-vm118-head1.vnc,id=head1,display=vga,head=1"
```

(Proxmox has no `vga` option for it; `args` adds the QEMU flags.) The second head starts
disconnected; a VNC client asking for a desktop size (ExtendedDesktopSize) plugs it in with that
preferred mode, and size 0×0 unplugs it — real DRM hotplug events in the guest. Screendumps per
head: `screendump file.ppm vga 1` in `qm monitor 118`.

## Not done or untested

- **Real monitors and GPUs**: tested with virtio-gpu (two virtual heads) and llvmpipe, and on one PC
  with a Radeon RX 580 (amdgpu) and three monitors, DisplayPort among them. That PC brought 0.8.8.6's
  fixes (the login screen on the chosen main display, the cursor plane at the driver's size, `GPU.md`) and
  0.8.8.7's hand-off with a black frame and CLOSEFB, so the displays keep their signal across lock,
  logout and login (`SESSIONS.md`). That PC has been the author's daily LordOS machine since 2026-11-07.
  The community's machines (`HARDWARE-REPORT.md`) add laptop panels, a 15.3" 4K panel at 300 %, three
  laptops with an external monitor (lid closing since 0.8.8.8, #97; a screenshot selection offset on one,
  #98), two 120 Hz monitors on a Radeon RX 7800 XT (window dragging sometimes uneven, #159) and one HDMI
  monitor on an RX 9060 XT. Other cards, laptop panels with EDID sizes (the recommended scale),
  DisplayPort MST and cards with fewer CRTCs than connectors are untested.
- **Mirror with one CRTC driving two connectors** (hardware cloning) is not used: each mirrored
  display has its own CRTC and frame.
- **Screenshot and recording files** were not produced on VM 118 (its build has no `lord-media`);
  the capture paths ran (the permission prompt appeared on the main display). The remote desktop
  with two displays was not tested with a browser.
- **Legacy Wayland clients at 125/150/175 %** get `scale = 2` and are downscaled (bilinear): not
  pixel-exact. X11 apps (Xwayland) scale themselves since 0.8.8.8 (built, not yet checked on the VM): their pixels are
  device pixels on the densest display and `Xft.dpi` tells them the scale; «Scaled by LordOS» in
  Settings → Displays brings back the enlarged (blurry) way (`WAYLAND.md`, "X11 apps on HiDPI displays").
- Apps' own cursor images (`wl_pointer.set_cursor`) are not scaled.
- Different refresh rates: each display flips on its own vblank, but `wp_presentation` and frame
  callbacks follow the main display.
- Per-display Night Light: the temperature is the same for all; if any display lacks a gamma LUT
  the software tint is used for all of them.

## Assigning an app to a display (0.8.5)

Dock → Options → Assign To lists the displays when there is more than one: an app assigned to one opens
its new windows there, wherever the pointer is; "None" follows the pointer. The assignment is kept in
`settings.appDisplays` by the display's connector (`HDMI-A-1`, `DP-2`, from `lord.screen.displays[].connector`),
not its name, because two monitors of the same model share a name; a value saved by name before still
works while it names a single display (`sdk/dock.js`, `assignedDisplay`). The sign-in and lock screen
shows its clock, users and buttons on the main display and its wallpaper on every display
(`themes/greeter`).

Its main display is the one last chosen in the session shown on the monitor: that session sends the
connector to `lord-sessiond` (`{"a":"display","main":"DP-2"}`) when it changes, `lord-sessiond` keeps
it in `/var/lib/lordos/main-display` and starts the login screen with `LORD_MAIN_DISPLAY=<connector>`.
If that connector isn't connected, the first connected one is the main display, as before. It goes by
connector because identical monitors can report the same EDID serial.

### The login screen's scale (#242, since 0.8.9.6)

The login screen has no `displays.json`, so each display opened at its recommended scale: a 15.6" 1080p panel at
125 % while its desktop was set to 100 %, a jump on every login and every lock. Settings → Displays now has **Use this
scale on the login screen** under the scale of the display shown. It is a setting of the computer, not of the person:
**only an administrator can change it**, and its hint says that it applies to every user of this computer. For anyone
else the switch shows what is set, dimmed, with "Only an administrator can change it". When the login screen already uses
another display's or another scale, the hint says which ("Now: 150 % on HDMI-A-1"). Two administrators who want
different scales overwrite each other: the last one wins.

- **The request.** The switch calls `lord.display.setLoginScale(connector, scale)` (0: back to the recommended scale),
  which sends `{"a":"display","scaleOn":"eDP-1","scale":125}` to `lord-sessiond` on the monitor channel, like the main
  display above. It is only a request: lord-server can't write the file, and the greeter (`--greeter`) refuses to send
  it.
- **The root side.** `lord-sessiond` takes it only from the session being shown on the monitor (`from_shown`), parses
  the whole message strictly (`gscale_from_msg`, `server/src/remote/greeterscale.c`: that exact shape, nothing before or
  after, a connector of `[A-Za-z0-9-]` up to 31 characters, a scale `out_scale_valid` accepts or 0, no sign, no leading
  zero, at most 3 digits), and then decides, as root, from the user it started that session for (`shown_user`), never
  from the message, whether that user is an administrator: the same check as for Restart with other sessions open
  (`is_admin`, `admin_membership_is_admin` in `server/src/users/admingroups.c`: the sudo, admin or wheel group). A
  refusal is logged and nothing changes. It takes one request every 2 s at most (the others are dropped before
  they are parsed or logged), and writes only a change.
- **The file.** `/var/lib/lordos/greeter-scale`, one line `<connector> <scale>`, root's, 0644, written to a `.new` with
  `O_EXCL | O_NOFOLLOW` and renamed; `/var/lib/lordos` itself must be a directory of root's that no one else can
  write, or nothing is saved. 0 removes it. At start `lord-sessiond` reads it back only if it is a regular file of
  root's, not group- or world-writable, shorter than 48 bytes, that parses (`gscale_parse_file`).
- **The login screen.** `lord-sessiond` starts the login screen (and so the lock screen, which is the same login
  screen started in lock mode) with `LORD_MAIN_SCALE=<connector>:<scale>`. lord-server uses it only with `--greeter`,
  only for the display on that connector, and only when the display has no saved scale of its own
  (`greeter_scale` in `server/src/hw/display.c`); a value that doesn't parse is ignored. Every other display keeps its
  recommended scale. A desktop session never reads it. A login screen still running when the scale changes keeps the
  old one until it starts again (it is stopped a few seconds after a session takes the monitor, so the next lock or
  login gets the new one).
- **Settings reads it back.** `lord.display.loginScale()` → `{ connector, scale } | null` reads the same file (the
  same parser); Settings reads it 0.5 s and 2.5 s after the switch, so a refused request just leaves the switch off.
  `loginScaleState` in `sdk/displaylayout.js` decides the switch (`display_layout_test.mjs`).
- **Tests.** `build/greeterscale-test` (in `make test`, under ASan and UBSan): good and bad messages (scales out of
  range or off the steps, signs, leading zeros, huge numbers, decimals, strings; connectors with spaces, slashes,
  quotes, new lines, UTF-8, 32 characters; extra fields such as a forged user, another order, spaces, trailing data,
  truncation), the file and environment forms, every scale from -5 to 1000 against `out_scale_valid`, and 200,000
  random and mutated inputs (everything accepted is valid and is exactly what lord-server would send).
  `build/lid-test` checks `display_plan` with `LORD_MAIN_SCALE`: ignored by a desktop session, applied only to its
  connector on the login screen, ignored when it doesn't parse or names another connector.
