# Windows: moving, resizing and cursors

Moving a window has to look smooth even on a small machine and on the CPU path, which is the default
in the VMs and on the live ISO. Also, every window can be resized from its 4 sides and 4 corners,
and the cursor shows the arrow for each direction.

| | |
|---|---|
| ![edges](windows-resize-edges.png) | ![resize](windows-resize.png) |
| The 8 invisible edges of a window (Chromium with the theme's frame): ↖ ↕ ↗ ↔ ↔ ↙ ↕ ↘ | Resizing from the corner: Chromium redraws at the new size while dragging |
| ![move](windows-move.png) | ![gtk](windows-gtk-move.png) |
| Moving a window: move cursor, the Dock stays on top | GTK Demo (own frame, CSD) moved from its bar: lord-server follows `xdg_toplevel.move` in C |
| ![cursors](windows-resize-cursors.png) | ![app](windows-app-cursor.png) |
| LordOS cursors (`server/src/cursor.c`) at 2x over light and dark backgrounds; the red dot is the hotspot | The I-beam in Chromium's address bar: it asks for it via `cursor-shape-v1` and LordOS draws it |

The screenshots are from VM 118 on the CPU path (on the GPU path the cursor goes through the cursor
plane and `screendump` doesn't show it).

## Why it wasn't smooth (before)

Every mouse event called into JS and JS moved the window with React:

1. `pointermove` → `wm.move` → the window store changes → **the whole shell was re-rendered**: the
   desktop, every window, the Dock and the menu bar (about 38 ms per event in QuickJS);
2. then, layout and repaint of everything below and above the window in the old and new regions:
   background, other windows, the window's content, the terminal, shadows and the Dock's blur
   (about 17 ms);
3. with a 125 Hz or faster mouse an event arrived every 8 ms: events piled up in evdev (they got
   lost, sometimes the "release" too) and the screen updated at 15–18 frames per second.

## What was done

### One motion per frame (`main.c`)

Pointer motion is no longer sent on every evdev `SYN`: it is coalesced and sent **once per frame**,
when the page flip completes (`motion_pending`). Buttons and the wheel are sent immediately (with
whatever motion has accumulated up to that moment). That way a 1000 Hz mouse doesn't call JS or the
Linux apps a thousand times per second. Raw motion for games (`relative-pointer`) and the cursor
plane are still per event.

### C does the dragging (`ui/grab.c`, `lord.wm`)

The theme starts the drag and lord-server follows it on its own:

```js
wm.beginMove(id)              // in the title bar's onMouseDown
wm.beginResize(id, edges)     // edges as in xdg_toplevel.resize: 1 top, 2 bottom, 4 left, 8 right
```

- Per frame, C shifts the window's node (`left`/`top`, and `width`/`height` when resizing) and redoes
  the layout. **JS is not called and React doesn't re-render.**
- While it lasts, Linux apps don't receive the pointer (`wl_pointer_grab`: `leave`), as in Weston.
- On release, JS receives `__lordWm('end', { node, dx, dy, dw, dh })` and the SDK stores the geometry
  in the window manager. React sets the same value the node already had, and `lord.setStyle` no
  longer invalidates anything if the style didn't change (`js.c`).
- Limits: the minimum size is the manifest's `minSize` (Linux apps, 160×100). The frame doesn't go
  above the work area (the menu bar) and 48 px always remain visible.
- `xdg_toplevel.move` and `xdg_toplevel.resize` from apps that draw their own frame (GTK, Chromium
  with CSD) use the same thing (`sdk/wayland.js`). Since 0.8.3 X11 apps under Xwayland that draw
  their own frame ask with `_NET_WM_MOVERESIZE`, which the window manager for X (`wl/xwm.c`) turns
  into the same request.
- If the theme didn't mark the window's node (`wm.frameRef`), or the window is maximized,
  `beginMove` returns `false` and the theme can fall back to its old JS dragging. A maximized
  window only leaves its place once the pointer moved 6 px with the button held (both themes and
  `sdk/wayland.js`): a click on its bar to bring it forward (a trackpad jitters a pixel or two) keeps
  it maximized. Dragged out, it takes its own size under the pointer where it was grabbed.

### The moving window is a layer (`ui/paint.c`)

- **The layer.** When a move starts, the window's tree (with its shadow) is painted once into a
  separate buffer. Each frame it is just copied to the new position: text, terminal, images and
  shadow are not repainted.
  - It is painted in its screen coordinates (a canvas with a shifted origin). That way the terminal
    and Linux apps keep recording where they are.
  - Its rounded corners stay transparent outside the curve (0.8.6). A rounded
    `overflow: hidden` window saves its corner squares before its children paint and restores them
    after (`canvas_corners_restore`/`canvas_corners_restore4` in `canvas.c`). The restore used to mix
    the saved pixel in with `blend()`, which takes its source as opaque, so on the layer's transparent
    canvas the shadow saved there came back opaque and nearly black: black squares at the corners of
    every dragged window, on the CPU and GPU paths (0.8.5 and before). It now mixes both premultiplied
    pixels alpha included (`mix_px`); on an opaque canvas that is `blend()`'s pixel exactly, so nothing
    else changes. `test_drag_corners` (`engine-test`) drags a rounded window with a shadow over a light
    box on both paths, with one radius and with per-corner radii, and each corner square must equal a
    full repaint within 2 levels (before the fix: 217–221 levels off).
- **If something inside changes,** like a terminal line or the blinking cursor, only that part of
  the layer is repainted.
- **If a node inside changes** (a style, a text, a transform such as LordBench's turning square, or a
  child moving inside the window), only its old box (moved with the window) and its new one are
  repainted in the layer, with a 4 px margin (`layer_tree_part`; 0.8.6). The window's
  own style or size, a part outside the layer or bigger than half of it still repaint the whole layer.
  That gives the same pixels as repainting it whole, and the layer is repainted whole whenever that
  can't be shown (`layer_part_exact`, `layer_note_exact`):
  - the window moved by whole physical pixels since the layer was painted whole, the layer's box and
    offsets are the ones a full render would give, the display scale is whole, and positions, sizes,
    paddings and borders are in sixteenths of a pixel within ±4096 px, so every coordinate the paint
    derives from them is exact at both places;
  - text uses whole font sizes and was drawn by `text.c`'s own path in a font whose em is a power of
    two of at most 2048 units, as Inter's is (`text_drew_inexact`): glyph advances and kerning are then
    exact too. Text through `textlayout.c` (shaping, other scripts' fonts) or in another font (Plus
    Jakarta Sans and JetBrains Mono have 1000-unit ems) repaints the layer whole;
  - a transformed node that didn't change, an app window or a video inside makes it repaint whole (a
    transform composites through its matrix, which rounds differently at another place; painting an
    app window registers it);
  - a transformed node's image steps its bilinear weights along each row from its first pixel, so a
    part whose left edge cuts that image would change them: `canvas_affine_watch` reports it and the
    layer is painted whole instead (the margin keeps that from happening in LordBench's scene).
- **What's below** (everything painted before the window: background, desktop, the other windows)
  is also saved once. Per frame:
  1. the region that changed is copied;
  2. the layer goes on top;
  3. what is above (menu bar, Dock) is painted normally, because its blur depends on what lies
     beneath it.

  The walk to the window paints nothing before it. Only the window's ancestors are walked
  (`skip_stamp` in `paint_root` notes them), because they clip it and restore their corners around it;
  any other node before the window returns at once (0.8.6). Before, those nodes still
  saved and restored their rounded corners over the copy, which left those corners one level darker
  than a full repaint: the one pixel change of the drag-frame work, approved on 2026-10-28.
- **If something below changes** (a clock, a video), the below part is rebuilt. If it changes very
  often, it stops being used. Since 0.8.6 both of those go further, with the same
  pixels (`below_ready` in `ui/paint.c`, "The copy of what is below the dragged window"):
  - **Only what changed is painted again** (`below_update`): the boxes of the nodes painted before the
    window that changed, and damage from outside the tree (a terminal, an app window), as up to four
    rectangles. `damage_walk` knows the paint order around the window (`below_order`: its ancestors'
    children, stable by `zIndex`), so a change painted after it (the menu bar's clock, the Dock) no
    longer touches the copy; when that order changes (a window raised), the copy is built whole. A
    rectangle grows to the whole reach of a backdrop blur it touches (the blur reads around its box
    and starts its grid at the clip) and to the whole image of a turned or scaled node (its rows step
    their source position from the first painted pixel), so a part gives what a whole build gives.
  - **The copy is used where the old rule painted everything**: when a frame's box meets no
    blurred node painted before the window, no turned or scaled node before it whose image starts left
    of the box, and no border or rounded-corner square of one of the window's ancestors (painted after
    the window, over the copy they would be painted twice), the last build reached the window, and the
    stale part is smaller than the frame's box. Otherwise the frame is painted whole, as before.
    `paint_below_switch = 0` turns this off.
  - The old rule still decides, as a shadow, when the copy is rebuilt, so the pixels are the same as
    before: outside damage inside the window's boxes (a Linux app under the window's shadow) keeps the
    old copy until that rule rebuilds it. The copy is used only while the window is drawn without a
    transform, its builds walk every node, and a hidden window's copy is built whole.
- **When resizing** the window is repainted every frame (its content reflows), but what's below is
  still saved.
- **The damage** is the window's old region plus its new one.
- **On the GPU path:**
  - the below part records its app windows again every frame (`wl_paint_keep`/`wl_paint_kept`);
  - the layer remembers where the app holes are: exact alpha 0, distinguished from an empty
    background thanks to a sentinel value. They are reopened over the blend and the app is recorded
    at its new place (`wl_paint_layer(WL_LAYER_NOTE, dx, dy)`): the pixels its hole had when the layer was
    painted whole, moved as the layer moved, by whole physical pixels. Rounding the window's place again
    could be a pixel off that hole (docs/GPU.md, GitHub #691).
  - a window with no app surface skips that work (0.8.6): `layer.has_holes` is 0
    only while the hole map stands for all zeros, so `layer_holes` just turns the sentinel back into
    0 and `layer_paint` doesn't walk the map. A part that brings the first hole into such a map zeroes
    the rest of it first, so what is read is always what the full walk would have written. The
    sentinel fill writes one row and copies it.
  - **the GPU composites the window itself** (GPU drag, 0.8.6; `docs/GPU.md`, "The dragged
    window on the GPU"): on a frame that uses the copy of what is below, the CPU paints only the strips
    of the damaged box around the window's rectangle, and the GPU writes the rectangle from the layer
    and the copy (two textures uploaded only where they changed) with `blit_row`'s own arithmetic, so
    the pixels are the same. Not when an ancestor paints over the window, an app window is under it,
    or the layer has an app window, would be painted whole or is past the self-test's size; then the frame is
    painted as before. A node painted after it (the menu bar, the Dock) only shortens the rectangle. On by default
    since the Pi 5 run of 2026-10-31; `LORD_GPU_DRAG=0` turns it off,
    `LORD_GPU_VERIFY=N` compares it with the CPU every N-th frame. `engine-test`'s `gpu-drag` path checks it
    against the GPU path's golden hashes.
- **There's no layer** if there is a backdrop blur inside (`backdropFilter`), or a video on the GPU
  path.
- **A `canvas_blit` detail:** opaque pixels are copied directly (same result as blending, without
  the math).

### Checking it (0.8.6)

- **`test_drag_exact`** (`server/tests/engine_test.c`, run by `make -C server test`) drags LordBench's
  desktop scene along its figure of eight for 480 frames, plus seven short runs (a text that resizes a
  child, a child moving inside the window, a terminal's blinking cursor, a square turning across the
  window's edge, the window crossing x = 0 and y = 0 while the square turns, a child removed after
  frames that only copy the layer and then the square turning again, and the drag on a display at
  200 %; the last three with boxes and text at half pixels), on the CPU path and on the GPU path's
  canvas. Every frame's hash must match
  `server/tests/drag_golden_cpu.txt` and `drag_golden_gpu.txt`, written from the code before any change
  to this path and written again at the corner change above (from 001633b plus that change alone) and at
  the black-corner fix (only the dragged window's corner squares and the Dock's and menu bar's backdrop
  blur within reach of them changed, compared pixel by pixel first: 498,743 and 445,199 pixels in 2,386
  of 2,417 frames on the CPU path), and once more, on the GPU path only, when `main`'s partial-repaint fixes
  were merged under this work (0.8.6, `docs/LAYERS.md`: a blurred surface is repainted with the margin its blur
  samples): frame 0 of three runs (`neg`, `mix`, `k2mix`), where the first dragged frame's damage reaches the
  menu bar's or the blurred panel's margin, changed and nothing else; with that one rule reverted (`blur_near`)
  all 2,417 hashes match the old file again, the CPU path's file is unchanged, and those three frames differ
  from a full repaint by at most 2 levels (in 1,596, 8,778 and 40,180 pixels; 1,532, 8,400 and 38,099 before).
  A faster frame has to give exactly the same pixels. Before that rewrite every frame was compared pixel
  by pixel with the earlier code's: 178,634 pixels in 1,686 of 1,816 frames differed, all by one
  level, inside a rounded `overflow: hidden` node's corner squares (`ceil(r) + 1` px) or within the
  Dock's and menu bar's backdrop blur reach of one, and none moved away from a full repaint. The hashes
  are per architecture (x86_64 so far); `make -C server drag-golden` writes them, only on the reference
  code. A run added
  later gets its hashes the same way: the new test built against 001633b's code (with the few test entry
  points it lacks added beside it, which must leave the earlier runs' hashes identical), never against
  the code being checked.
- **The copy of what is below** has nine more runs (1,500 frames): a progress bar in the window below
  that changes width every 3 frames (as LordBench's Performance view does) with its title every 30,
  an app window and a blinking terminal in it; the menu bar's text every 2 frames; a square turning on
  the desktop and one turned and still; a blurred panel whose text changes every 40 frames; the
  window below raised above the dragged one and back; all of them at 100 % and at 200 %; the windows
  inside a rounded container with a border; and a dot changing color on the still square. Their
  hashes come from the code before this part (e24af69 plus the corner change), and the GPU path's
  list of app windows is hashed with each frame. Every frame that uses the copy where the old rule
  painted everything is painted that old way too, on a copy of the canvas (`paint_below_verify`), and
  the test fails if one pixel differs. `LORD_BELOW_SWITCH=0 build/engine-test` runs it without that.
- **Against a full repaint** the test prints a second number, which may only go down: today a drag
  frame differs from a full repaint in at most 248 pixels on the CPU path (the largest at the Dock's
  rounded corners, under its backdrop blur, while the window is near it) and 70,864 on the GPU path
  (one level darker in its shadow); before the corners' restore on the drag layer was fixed (black
  squares outside the dragged window's rounded corners), 2,217 and 70,882; before the corner change,
  2,265 and 70,940.
- **`test_drag_corners`** checks the corners of a dragged rounded window against a full repaint (above).
- **On the Raspberry Pi 5** with its monitor, LordBench's desktop test (its square turning) went from 53–58
  to 59.8–60 fps alone and from 24–25 to 30 fps under load with this work and GPU drag off
  (`docs/BENCHMARK.md`, "The drag frame's cost"). The final run (2026-10-29, GPU drag and the frame pipeline off,
  the defaults now): 59.9 fps alone and 30.5–31.1 fps under load, the pointer on screen 25.7–25.9 ms after it moved
  alone (p50) and 48.5–49.0 ms under load; with GPU drag on 30.8–31.6 fps, with the frame pipeline 33.0–36.2 fps
  but 17–29 ms more pointer latency, so both stay off. Under load the frames are late on the GPU's side
  (`docs/GPU.md`, "The frame pipeline"). Screenshots of the monitor during the scripted drag (crops of the dragged
  window's lower corners, over another window and over the wallpaper): the rounded corners are clean, no black
  squares.

  ![A dragged window's lower-left corner over another window, Raspberry Pi 5 monitor](drag-corner-pi5-over-window.png)
  ![A dragged window's lower-right corner over the wallpaper, Raspberry Pi 5 monitor](drag-corner-pi5-over-wallpaper.png)
- **`LORD_PAINT_VERIFY=N`** in lord-server's environment repaints the whole tree every N-th frame of a
  display into a scratch canvas, without the layer, and writes to stderr how many pixels differ from
  the frame. Use N > 1 to check the partial repaints of the layer: the check repaint also notes where
  the terminals are, so on the next frame a terminal's change repaints the whole layer.

### Resize edges (`sdk/windowshell.jsx`)

`<WindowShell>` is the window's node: the frame goes inside and around it there are 8 invisible
zones. They are 6 px outside the frame and 3 px inside. The sides carry
`ns-resize`/`ew-resize` and the corners (16 px) `nwse-resize`/`nesw-resize`. Both themes use it,
also for Linux apps with their own frame (CSD): their resize edge is in the shadow, which LordOS
crops.

```jsx
<WindowShell win={w} onMouseDown={() => wm.focus(w.id)} style={{ borderRadius: 12, overflow: 'hidden', boxShadow }}>
  <View onMouseDown={() => wm.beginMove(w.id)}>…title bar…</View>
  <AppHost id={w.id} focused={focused} />
</WindowShell>
```

### Cursors (`server/src/cursor.c`)

- **Own cursor set, drawn by LordOS.** They are vector shapes (polygons, capsules, rings with signed
  distance), rasterized with 4×4 samples per pixel at 1x (32 px) and 2x (64 px, on screens from
  2560×1440). Black fill, white outline and a soft shadow.
- **No system theme is read.** Debian doesn't install Adwaita or DMZ on the ISO, so there's no new
  dependency.
- **Shapes:** `default`, `pointer` (hand), `text`, `move`, `grab`, `grabbing`, `not-allowed`, `wait`,
  `progress`, `crosshair` and the 8 resize directions, plus `ew`, `ns`, `nesw` and `nwse`.
- **`cursor` style (CSS) on any node:** the one from the first node upward that has it applies.
  Example: `style={{ cursor: 'pointer' }}`.
- **Which cursor is shown:**
  1. during a drag, the drag's cursor: `move` or the edge arrow;
  2. over a Linux app, whatever it asks for: `wl_pointer.set_cursor` (image or hidden) or
     **`wp_cursor_shape_manager_v1`** (shape by name, used by Chromium, GTK 4 and Qt 6), drawn with
     these same shapes;
  3. otherwise, the node's.
- **Where it is drawn:** on the CPU path over the frame; on the GPU path through the KMS cursor
  plane (or as a texture if the driver has no plane). Remote desktop and recordings receive the
  image (`mirror_cursor`, `media_composed`).

### Presenting on the CPU: only what changed

Each KMS buffer receives only what changed since the last time it was drawn into. That's the region
repainted in this frame and in the previous one (double buffering), plus where the cursor was;
before, it was the whole scene (4 MB at 1280×800). They copy everything:

- the two frames after a resize or after coming back from the GPU;
- a fullscreen app.

With the Terminal being dragged, "present" went down from 0.66 to 0.35 ms per frame (and dragging
reached 95–103 frames per second: virtio-gpu completes the flip before the refresh).

## Measurements (VM 118, 1280×800 at 75 Hz, 4 vCPU)

Continuous 6 s drag in circles with a virtual tablet (uinput, 125 events/s). lord-server writes one
line per drag to `/var/log/lordos/users/$USER/compositor.log`:

```
drag: 464 frames in 6011 ms = 77.2 FPS (464 moves); per frame: work 12.80 ms (max 36.83;
JS 0.20, layout 0.56, paint 11.43, present 0.61), max gap 36.9 ms; layer: 1023 painted, 467 copied (CPU)
```

"work" is what lord-server spends per frame: the pointer and timer JS, layout, painting
("paint") and presentation ("present"). Since 0.8.6 the line ends with what the copy
of what is below did during the drag: `below: B built whole, P in part, S frames switched to it (not:
… ancestor, … blur, … transform, … unreached, … cost)`, the last part counting the frames where the old
rule painted everything and the copy could not be used, by reason. LordBench's scripted move (no
button held) writes the layer's counters and the same text in a `drag (scripted): …` line when it ends.

| Path | Window | Before | After |
|---|---|---|---|
| CPU | Terminal | 17.9 FPS, 55.6 ms per frame (JS 38.2) | **77.2 FPS** (the cap is the 75 Hz refresh), 12.8 ms (JS 0.2) |
| CPU | Chromium (SSD, 900×600) | 17.1 FPS, 58.2 ms (JS 35.9) | **50.7–67 FPS**, 15–20 ms (JS 0.3) |
| GPU (`LORD_GPU=1`, llvmpipe) | Terminal | 15.3 FPS, 64.5 ms (JS 38.3) | **40 FPS**, 24 ms (JS 0.4; present with llvmpipe 10 ms) |
| GPU (`LORD_GPU=1`, llvmpipe) | Chromium | 11.5 FPS, 85.9 ms (JS 47.0) | **30 FPS**, 32 ms (JS 0.4; present with llvmpipe 12.7 ms) |
| CPU | Chromium, resizing | — | 19.5 FPS: set by Chromium, which redraws at every size |

- **"Before"** is the same tree, but with uncoalesced motion and the original themes (dragging in
  JS). The "before" lost events: out of 720 motions about 110 arrived.
- **What remains in "painting"** is mostly what's above the window: the Dock's blur and icons
  (about 4–7 ms when the window passes underneath) and copying the layer.
- **With a real GPU** (AMD), "present" is almost 0. In the VM it's llvmpipe in software.
- **Spikes of about 35 ms:**
  - the first frame (it builds the below part, which means painting the whole screen once);
  - an occasional rebuild if something below changed.

**How it was measured** (scratchpad scripts, one per VM):
- `uinput-ventanas-118.py`: runs in the VM as root and creates the tablet «LordOS prueba tableta». It
  is driven through `/run/uinput-ventanas`.
- The QMP mouse (`input-send-event`) is no good for measuring: QEMU's USB tablet has a 16-event queue
  and at 120 Hz it loses motions and even the "release".

## Several displays and HiDPI (2026-10-18)

With several displays (`DISPLAYS.md`) the layer and "what is below" belong to the display with
most of the window (`paint_layer_view`) and are in that display's physical pixels; the other
displays paint the window normally while it crosses. Dragging uses each display's work-area top
(`lord.wm.grab(…, { areas })`), so a window never goes under a menu bar. Re-measured on VM 118
(About window, 6 s circles at 125 events/s, one 1280×800 display, CPU): 6.38–6.51 ms of work per
frame before, 6.73–6.94 ms after (≈ +5 %, the per-display bookkeeping); the layer still renders
once and is then only copied. Numbers with two displays and at 150 %: `DISPLAYS.md`.

## The UI engine pass (2026-10-18)

Adding per-side borders, logical edges, ellipsis and transforms (`docs/DESIGN.md`, "Engine notes")
was checked against this path:

- **Layout of what didn't change is skipped.** A node whose subtree had no change (`node_invalidate`
  clears `layout_ok` up to the root) and that gets the same box keeps its children's layout. Moving a
  window only changes its `left`/`top` (`grab.c` calls `node_moved`), so a frame of a drag lays out the
  desktop's top level and places the rest (`place()`), instead of laying out every window.
- **A transform-only setStyle keeps the node's layout** (0.8.6; `node_restyled` in
  `ui/node.c`). A change of only `rotate`, `scaleX`, `scaleY` or `transformOriginX/Y` on a node that
  already has its `StyleExt`, with no text node above it and no text or image in its subtree, marks
  it for repaint and has its parent place it again (`node_moved`) instead of `node_invalidate`.
  Layout never reads the transform and `place()` recomputes every matrix, so the result is the same;
  only that node's own layout pass is saved (its ancestors are laid out as before).
  `test_transform_restyle` compares every node's layout and every pixel with the `node_invalidate`
  path. `'transform'` itself is not a key `lord.setStyle` takes and changes nothing.
- **A main-loop pass with no timer due doesn't walk the timers** (0.8.6;
  `ui/js_prelude.h`). `__lordTick` keeps the earliest deadline and returns at once when it hasn't
  come; when it has, one pass fires the due timers by deadline, then by id, as before. Clearing the
  earliest timer marks that deadline stale and it is computed again before use, so the wait returned
  to the main loop is the same number as before. lord-server makes the atoms of the three globals it
  calls on every pass once per runtime. `build/timer-order-test` runs 400 random timer scripts on this
  prelude and on the one before it and requires the same trace (callbacks, order, arguments, every
  returned wait, logs). A tick with 200 timers pending and none due went from 158.75 µs to 0.30 µs
  (VM 116).
- **Text outside the clip is not laid out** (a list row scrolled away), and a cut "…" is remembered
  like a measurement.
- **The node stays small:** the rare styles (per-side edges, per-corner radii, scale/rotate,
  `transformOrigin`) live in a separate `StyleExt`, so every walk over the tree touches the same
  memory as before (a node 240 bytes larger made the benchmark's drag about 40 % slower).
- **Transforms:** a scaled or rotated subtree is painted into its own raster and composited (since 0.8.9.1 a raster
  unused for 30 s is freed by the idle trim, `paint_release_idle`, and a slot holding a small raster gives back a
  buffer more than four times too big: before, a desktop at rest kept them for the whole session); inside
  a dragged window it goes into the drag layer like anything else. A transformed window is not put in
  the drag layer. The raster is kept while only the transform changes, and painted again when a node
  inside it, or the transformed node's own style (background, border, radius, gradient), changes:
  `damage_walk` keeps the node's own `paint_dirty` for `tf_check`, which runs after the children
  (`engine-test`'s `test_transform_self_restyle`).

`build/engine-test bench` (`server/tests/engine_test.c`, in the `debian:trixie` build container, i9-10900,
medians of 3 interleaved runs; "before" is the same benchmark built against the tree of checkpoint
03c2569): a 900 × 600 window with a 2000-row list (icon, name with ellipsis, size, date), a 520 × 360
dialog dragged over it for 240 frames, and a Dock with a backdrop blur.

| | Before | After |
|---|---|---|
| Layout of the list, cold / warm | 18.5 / 0.9 ms | 18.8 / 0.62 ms |
| Full-screen paint | 12.5 ms | 4.8 ms |
| Scroll frame (layout + damage + paint) | 11.9 ms | 3.8 ms |
| Drag, one display (1280×800) | 1.74 ms per frame (layout 1.0) | 1.0 ms (layout 0.17) |
| Drag, two displays (1280×800 + 1920×1200 at 150 %) | 11.3 ms | 2.5 ms |

On VM 120 (live ISO, CPU path, 1280 × 800, the Terminal dragged in circles for 6 s with a uinput
tablet, lord-server's `drag:` line), switching only `lord-server`: before 7.88–7.99 ms of work per
frame (paint 7.30–7.41, layout 0.02, 104.7–105.8 FPS), after 7.98–8.37 ms (paint 7.41–7.76, layout
0.01–0.02, 101.5–105.4 FPS). The difference is within the run-to-run spread; most of that frame is
still the Dock's blur.

## Snapping (0.8.3)

A theme turns it on with `configureWindows({ snap: true })` (Classic and Workspaces do, and Flow since
0.8.8.10, GitHub #182). The person can turn dragging to the edges off in **Settings → Desktop & Dock → Snap windows to
the screen edges** (`settings.windowSnap`, on by default; `snapAllowed` in `snap.js`, `snapEnabled()` and
`snapZoneAt()` in `windows.js` return false and null then); `wm.snap`, `wm.snapKey` and the menus' layouts keep
working. In Flow a maximized window dragged out by its bar (the JS drag in its `Window.jsx`) snaps on release too,
as in Classic; Flow has no Super+arrows for it (❖ is ⌘ there, and ❖← / ❖→ move the text cursor).
The geometry is in `sdk/snap.js` (no runtime imports, tested by `server/tests/snap_test.mjs`), the
window side in `sdk/windows.js`.

- **Dropping at an edge:** within 8 px of the left or right side of a display's work area (or past
  it, over a taskbar on that side) a window takes that half; in the top or bottom fifth of the side,
  a quarter; at the top edge it is maximized. Halves, thirds and quarters round to whole pixels and
  share their middle line, so two snapped windows never overlap or leave a gap.
- **The preview** while dragging: the window still moves in C (no JS per frame). Only while a move
  is going on, the SDK reads `lord.wm.pointer()` (`ui/js_wm.c`: the pointer and the drag's edges,
  no arguments, read only) every 90 ms and sets `snapPreview` when the zone changes; the theme draws
  it under the moving window. Crossing into a zone costs one rebuild of what is below the window.
- **A scripted move (0.8.6, LordBench):** `wm.scriptMove(id, { rx, ry, periodMs })` asks lord-server to move
  the window along a figure of eight through this same path (`lord.wm.script`, `grab_script_begin` in
  `ui/grab.c`: the window painted once into a layer, one step per frame from the main loop, no button held
  and no JS per frame). The positions come from LordBench's synthetic pointer (`bench/lbinput.c`, a 125 Hz
  thread on an eventfd the main loop polls like a device; taken once per frame like a real mouse's motion), so
  the test also measures pointer-to-screen latency; without that thread the path follows the clock. Pointer
  input or `wm.stopScript()` stops it. Only System Information's desktop
  scene uses it (`apps/sysinfo/scene.jsx`), to measure the compositor ([BENCHMARK.md](BENCHMARK.md)).
- **On release** (`__lordWm('end')`) the SDK reads the pointer once more and snaps; the size from
  before the first snap is kept in `w.restore`. Dragging a snapped window away gives it that size
  back under the pointer, where it was grabbed. Resizing a snapped window keeps its new size.
- **API:** `wm.snap(id, zone)` (`left`, `right`, `top-left`, `top-right`, `bottom-left`,
  `bottom-right`, `max`, `left-third`, `center-third`, `right-third`, `left-two-thirds`,
  `right-two-thirds`, or `restore`), `wm.snapKey(id, 'left' | 'right' | 'up' | 'down')` for
  Super+arrows (`snapNext` in `snap.js`), and `w.snapped` (the zone) for a theme that squares the
  corners of a snapped window.
- **Measured** (VM 119, 1280×800, CPU path, a 960 × 600 Files window dragged in circles for 6 s
  three times through QMP, about 52 moves per second): Classic 7.5–7.7 ms of work per frame (JS
  0.35, paint 6.4–6.7) and Flow 13.1–13.4 ms (paint 12.1–12.3, its Dock's blur), both at
  the rate of the input. A drag that keeps crossing the top edge (the preview appearing and going)
  costs 9 ms per frame (JS 1.6). Without the preview polling, 6.3–6.6 ms.

## Remembered places (0.8.7)

Each app reopens where it was: size, position, maximized and display, per app, in `settings.windowPlaces` (`sdk/windowmemory.js`, the rules in `sdk/placemodel.js`, tests in `tests/place_model_test.mjs`). Flow and Classic share this, for LordOS apps and for Linux apps, whose position the compositor decides.

- **Which display:** a place is kept relative to its display, and a display is known by its name from the EDID plus its connector, never by index. The same monitor on another port still matches, unless two identical monitors make that ambiguous. Monitors with the same name on the same connector can't be told apart.
- **Display gone, or the place off screen:** the window goes to a visible area of a display that exists, sized to fit.
- **What wins:** session restore's frames first, then this; a Dock assignment chooses the display and keeps the size. What a Linux app asks for doesn't override a remembered place, except a dialog (a transient or dialog window, or an `xdg_toplevel` with a parent), which isn't remembered at all.
- **Snapped, keyboard-lifted:** the normal frame is saved, not the snapped or lifted one. Fullscreen and picture-in-picture save nothing.
- **Fixed size:** a Linux window with equal minimum and maximum keeps the size it asks for, and only its position is remembered. A second window of an app opens 30 px along from the first.
- Up to 200 apps are kept, oldest out first. Not on a live system.
- **Never for the toolkit audit's windows** (`lordos-toolkit-audit*` app ids and X classes, any case; `sdk/shellxmodel.js` `remembersPlace`): they ask for 600x400 and check that they get it, so a size remembered from one run must not come back in the next (docs/TOOLKIT-AUDIT.md).
- **Android apps** (app id `waydroid.<package>`, since 0.8.10.3; `sdk/placemodel.js` `personPlacesOnly`): a window opens at the size Android gives it, centred and cascaded inside the work area. Its place is remembered only after the person moved or resized one of its windows: a drag or resize with the pointer that the person started (on the theme's frame or the app's own bar) or Super+arrow (`sdk/windows.js` `onPersonMove`). The frame saved is the one at that moment (`personFrame`), with `person: true`; whether it was a move at all is decided then too, against the frame the window had right before it (`personMove`), so Android's answer to the resize (a buffer of the new size a moment later, noted as the app's own) doesn't undo it. An AI agent's drag, resize or Super+arrow is never the person's (`lord.hands.injecting`). Where LordOS, the theme or a tiler put it, or a size the app took by itself, is never saved, and a place saved without that mark is ignored.
- **When the app hears it:** the size the theme gives a Linux window is sent to the app right after the layout that gave it (`wl_sync_sizes` in `server/src/wl/wl.c`), in the same pass of the main loop, also when nothing is drawn (a headless session nobody watches, the displays off after idle, a window still transparent as it opens). It used to go only when the window was painted. A `<Surface preview>` (the app switcher's live card of a window, as large as the whole frame) is painted but never sizes or places the window: Alt+Tab told an app with the theme's frame the frame's size.

## The Window menu, the app menu and Force Quit (0.8.5)

The same menus in both themes, built by the SDK (`sdk/windowmenu.js`, `sdk/appcontrol.js`); Flow
shows them in its menu bar (Window, the app's name, the crown menu), Classic in each window's own
Window and Help menus (its in-window menu strip, since it has no menu bar).

- **Window menu** (`windowMenuItems`): Minimize, Zoom, Fill, Center, Always on Top (see below); **Move & Resize** with the halves
  (left, right, top, bottom), the quarters and thirds (the zones of `wm.snap`, see "Snapping"), the
  arrangements of two windows (left and right, right and left, top and bottom, bottom and top) or four
  (quarters) with the windows behind it (`wm.arrange`), and Return to Previous Size (`wm.snap(id,
  'restore')`); **Move to <display>** for every other display (`wm.moveToDisplay`: a snapped window
  keeps its zone, the rest keep their place relative to the screen); Bring All to Front; and the open
  windows, the one in front checked.
- **App menu** (`appMenuItems`, Flow: a click on the app's name in the menu bar): About <app> (its
  icon, name, own version and where it comes from; a system window, `apps/appabout`), Settings… (the
  app's own, ❖,), Hide <app>, Hide Others, Show All and Quit <app> (❖Q). In Classic, About <app>
  is in each window's Help menu.
- **Force Quit…** (the crown menu, a system window `apps/forcequit`) lists the open apps and ends the
  chosen one without asking it (`forceQuit`): a Linux or isolated app's own process gets SIGKILL from
  lord-server through `lord.wayland.kill(surface)` (`js_sys.c`), only that client of the same user and
  never lord-server itself; an X11 window is only asked to close (every X11 app shares Xwayland); a
  built-in app that runs in the session closes without its close guard.

## The window menu: Linux apps, one menu bar (0.8.9.6.3)

A Linux app (GTK/GNOME, Qt/KDE, Electron, XWayland, Flatpak or .deb: every window LordOS frames that isn't one of its
own, `ownMenusWindow` in `sdk/windowmenumodel.js`) has its own menus. Until 0.8.9.6.3 every theme with menus in its
windows added LordOS's own row under its title bar (Edit with Speech, Window, Help), so LibreOffice showed two rows of
menus. In a theme that declares `windowMenu` (theme.json `supports`; every official theme, Celeste and Meridian) that
row is gone for Linux apps, and what it offered is in one **window menu** (`systemMenuItems`, `sdk/windowmenu.js`):

- Classic, Luna, Workspaces, Celeste, Meridian (`flavor: 'windows'`, Windows' system menu): Restore, Move, Size,
  Minimize, Maximize; Snap › (the zones and arrangements of the Window menu's Move & Resize, while Settings →
  Appearance → Window options shows tiling options); Move to another display › (with several); Move to Desktop ›
  (Workspaces: Move to another activity ›, Move to group ›, Snap window…, Pin to this activity, Tile or Float); Always
  on Top; Speech › (a Linux app's selection, while reading aloud is on and the row is hidden); **Show LordOS's menu row
  in this app**; Close Alt+F4.
- Flow (`flavor: 'mac'`): its menu bar shows the app's name and one **Window** menu, without Help: Minimize, Zoom,
  Move, Size, Tiling ›, Move to ‹display›, Move to Desktop ›, Always on Top, Speech ›, the row checkbox, Close Window.

**Move** and **Size** work from the keyboard, as a system menu's do: the arrows move the window, or its end and bottom
edges, 24 px a press (4 with Shift), inside the work area and never under the app's minimum; Enter or a click keeps it
and Escape puts it back (`startKeyMove`, `sdk/windowmenuui.jsx` `KeyMoveOverlay`, `keyStep`). The checkbox is
remembered per app (`settings.linuxMenuRow`, by the app's launcher key, `linuxRowPatch`; a new key, no migration): an
app that needs LordOS's row gets it back, and only that app.

**Openers.** The app's icon in the title bar (Classic, Luna, Workspaces and Celeste; a Linux app's shows a small ▾, and a
double click on Luna's closes the window), a right click on the title bar, Workspaces' ⋯ beside the window buttons (a
Linux app's window), Meridian's ≡, Flow's menu bar, **Alt+Space** in every theme (`sdk/shortcuts.js`; lord-server keeps
it from a Linux app in every key table, `server/src/wl/keygrab.c`; the Terminal keeps it, as it keeps Ctrl+Space), and
a client-side title bar's `xdg_toplevel.show_window_menu` (a GNOME header bar, Chrome's tab strip: `wl.c` `top_menu`
→ `sdk/wayland.js` `'menu'` → `wm.showWindowMenu`), at the point it asks. Every opener sets `w.windowMenu` (`{ x, y,
keys }`, `openWindowMenu`); the theme draws it with its own menu (Classic's, Workspaces' and Luna's open real
submenus beside their row, `nested`), keyboard navigable (`sdk/menunav.js`), opened from the keyboard with its first
row lit, and mirrored in right-to-left languages. A theme that doesn't declare `windowMenu` keeps LordOS's row as
before; Alt+Space on one of its framed windows opens the SDK's own menu (`WindowMenuFallback`, `windowMenuRoute`).
LordOS's own apps (and web apps, whose only menus are LordOS's) keep their menus unchanged.

Tests: `server/tests/window_menu_model_test.mjs` (the rule, the entries, the checkbox, the routing, the anchor, the
keyboard Move and Size, each official theme.json and frame), `build/keygrab-test` (Alt+Space), and the headless scene
`tests/app_scene_headless.sh linux_window_menu_scene OUT <theme>` (an office window drawing its own menu bar,
`build/deco-client office`: one row of menus, Alt+Space, Snap's submenu from the keyboard, the checkbox, and a header
bar's `show_window_menu`).

## Always on top (since 0.8.9.5)

A window can be kept over every normal window, in every theme (Flow, Classic, Workspaces, Luna),
because the rule is in the SDK (`sdk/desktopmodel.js`, `stackOrder`):

- **Stacking and focus are apart.** The window list (`windows` in `sdk/windows.js`) is the order the windows were
  brought forward: the last one has the keyboard (`focusedOn`, `wm.hasKeyboard`). What is drawn over what is that order
  split into layers, `w.layer`: `'below'` (kept below), normal, `'above'` (always on top); inside a layer, the most
  recent is on top. `useWindows().mounted`, the list every theme draws, is already in that order, so the theme's tree,
  lord-server's painting and its hit testing follow it with no change in the themes.
- So the keyboard can be on a normal window under an always-on-top one, a click on a normal window brings it forward
  within the normal layer only, and a click on the always-on-top window gives it the keyboard.
- A dialog (`args.parent`) is in the highest layer of its own and its owners' (at most 8 up): the dialog of an
  always-on-top window stays over it.
- **Over the windows**, in order (`docs/LAYERS.md`): picture-in-picture windows and a Linux app's own notification
  popups (`floating`, never the front window), then a fullscreen window (also `floating`, drawn after
  picture-in-picture), the shell's layers (Dock, menu bar, menus, sheets, prompts) and Screenshots' area selection
  (`capture`); Screenshots' toolbar is a bare picture-in-picture window. A fullscreen Linux app is presented above all
  of it, and the menus of Linux apps (`xdg_popup`, X override-redirect windows) are painted above everything. An
  always-on-top window is over every normal window, never over a fullscreen one or the shell. Their behaviour didn't
  change.
- **The person** turns it on and off with **Always on Top** (`shell.window.alwaysOnTop`, `alwaysOnTopItem`,
  `wm.toggleAbove`): in the Window menu (`windowMenuItems`: Flow's menu bar, Classic's and Luna's
  in-window menus, Workspaces' window strip) and in every theme's title-bar menu (the right click on the bar, or on
  an app's own bar, `w.windowMenu`), checked while it is on. Turning it on also brings the window forward.
- **Apps**: `wm.setLayer(id, 'above' | 'below' | null)`, `wm.layer(id)`, `wm.isAbove(id)`.
- **X11 apps** (`server/src/wl/xwm.c`): `_NET_WM_STATE_ABOVE` and `_NET_WM_STATE_BELOW` (one excludes the other), asked
  for before the map or later with add, remove or toggle, reach the theme as the window's layer (the `layer` field of
  the map, a `layer` event later) and never move the keyboard. The other way, the menu's choice is written in the
  window's `_NET_WM_STATE` (`lord.wayland.state`'s 9th argument, `wl_set_layer`). X's own stacking and
  `_NET_CLIENT_LIST_STACKING` follow the layers (`restack_layers`: minimized at the bottom, then below, normal and
  always on top). `_NET_WM_STATE_SKIP_PAGER` leaves the window out of the Overview and its desktop miniatures
  (`inPager`). All three are in `_NET_SUPPORTED`.
- **Wayland apps** have no standard protocol to ask for it; the person's choice is kept for a theme switch
  (lord-server remembers the layer and the map carries it).
- Not saved between sessions.

Checked by `tests/desktop_model_test.mjs` (stacking against focus, dialogs, covered windows, the pager),
`tests/always_on_top_scene.mjs` over each of the four themes (the real tree's drawing order, the title-bar menu's item,
checked, turned off, a dialog, the Overview), `x11-conformance-client` (the property at map, staying on top while
another window has the keyboard, toggles, `_NET_WM_STATE_BELOW`) and `docs/wayland-proofs/x11-always-on-top.png`.

## Settings → Appearance → Window options (since 0.8.9.5)

Three personal choices about every window, the same in all four themes because they live in the SDK (GitHub #151 and
#219). Each default is how LordOS always behaved, so nothing changes for anyone who doesn't choose them. They are saved
per user in `settings.json` (new keys with defaults, no migration) and apply at once to the open windows.

### Window buttons: Small, Normal, Large, Extra large (`windowButtonSize`)

`sdk/windowbuttons.js` (`windowButtonSizePref`, `buttonSizeScale`: 1, 1.25, 1.5; `scaledBar`) and `useWindowButtons()`
(`sdk/windowshell.jsx`), which now also returns `size` and `px(n)`. Every theme's `Window.jsx` draws its title bar's
height, its buttons, their glyphs and their hit areas through `px`: Flow's bar 40 → 50 → 60 px and lights 13 → 16 →
20 px, Classic's bar 34 → 43 → 51 px and buttons 44 × 34 → 55 × 43 → 66 × 51 px, Workspaces' bar 36 → 45 → 54
px and buttons 28 → 35 → 42 px. Normal returns each
length exactly as the theme wrote it, so nothing is redrawn differently: `tests/window_requests_scene.mjs` compares a
fingerprint of every title bar node's style, with nothing saved, against the one taken from the frames before the
setting existed, in each theme. The window manager learns the new frame through `configureWindows({ chrome })`, which
now also takes a function (`titleBarPx`), so a Linux window drawn with the theme's frame is configured to the content
size that is left. The row is mirrored right to left as before (the buttons' side is still Title bars' setting,
Desktop & Dock). Settings shows a small live preview of a title bar's buttons at the chosen size.

### Move and resize with: Off, ❖ + drag, Alt + drag (`windowDragModifier`, "Modifier drag")

Off by default. With ❖ (or Alt) chosen and held, a left drag anywhere in a window moves it and a right (or middle) drag
resizes it from the corner nearest the pointer, in LordOS's windows and in Linux apps, Wayland and X11 (Xwayland) alike.

- **lord-server** (`main.c` `dispatch_pointer`): a press with the chosen modifier held alone (`grab_mod_held` in
  `ui/grab.c`; Shift may join, Ctrl never) is offered to the shell before `wl_pointer` sends it to the app, through
  `js_pointer_modgrab` → `__lordEvent('modgrab', node, x, y, button)`. Never while a client has the pointer locked or
  confined (a game), while the window with the keyboard holds the shortcuts (`zwp_keyboard_shortcuts_inhibitor_v1`
  active: a virtual machine, a remote desktop), over a fullscreen window or an app's popup, during a drag and drop
  (`wl_moddrag_allowed` in `wl/wl.c`), or while LordOS's own pointer lock runs. ❖ and Alt are tracked from every
  keyboard and a release can be lost, so before a press becomes a drag the kernel is asked whether a keyboard really
  holds the modifier (`EVIOCGKEY`, `drag_mod_really_held`); what the remote desktop types is taken as it is. Once the
  shell took a press, every button stays the drag's until all are released: the app gets neither the press nor its
  release (`wl_pointer_grab`), and the theme only the moves and the releases. With Off (`GRAB_MOD_OFF`, also before the
  shell says anything and on the login screen) nothing is offered at all. The shell sets it with
  `lord.wm.dragModifier('off' | 'super' | 'alt')` (`ui/js_wm.c`).
- **The runtime** (`runtime/events.js` `setModGrab`) finds the window under the press (WindowShell's `lordWin`) and asks
  `sdk/moddrag.js`; a taken press reaches no node's handlers and is no click, while the global `pointerdown` listeners
  still hear it (a menu closes, ❖ held for it is not a tap that opens the launcher).
- **The rules** (`sdk/moddragmodel.js` `modGrabAction`): a fullscreen, minimized or picture-in-picture window, the
  Overview, a shell panel and the back and forward buttons are left to the app; a window the theme locks (
  Workspaces' padlock) and a maximized one asked to resize take the press and do nothing; a maximized window comes out
  of its place once the pointer moves 6 px, at its own size and under the pointer where it was grabbed, and snaps where
  it is dropped, as from its title bar; any other window starts `wm.beginMove` or `wm.beginResize` with the nearest
  corner, the same path as its title bar and borders, so lord-server follows it in C, snapping applies and
  Workspaces' tiler keeps its own rules for a tiled window.
- Alt is offered, not proposed: some drawing and 3D programs and terminals use Alt with a click for their own tools.
  With ❖ chosen, Alt + click stays the app's, and Ctrl + click still opens the Terminal's links.

### Small, and Title bar height (0.8.10: `windowButtonSize: "small"`, `titleBarHeightByTheme`)

**Small** is a fourth, first choice of Window buttons: Small, Normal, Large, Extra large. The buttons, their glyphs and
gaps scale by 0.85 (`buttonSizeScale`), and the bar gets slim rather than scaled: `titleBarDefault(own, 'small')` is
24 px in every official theme (`SMALL_BAR`, never taller than the theme's own bar), so the buttons almost touch its
edges, and the title's font steps down one notch (`titleFontSize`, `useWindowButtons().font`). What takes the click
stays comfortable while what is drawn shrinks:

| Theme | Bar (Normal → Small) | Drawn at Small | Clickable box at Small | Title font |
|---|---|---|---|---|
| Flow | 40 → 24 px | 11 px lights, 7 px apart | 18 × 24 px each (the bar's height, half the gap on each side; at Normal it is the 13 px circle) | 13 → 12 |
| Classic | 34 → 24 px | glyphs at 0.85 | 37 × 24 px (as tall as the bar) | 12 → 11 |
| Workspaces | 36 → 24 px | 22 px round buttons | 22 × 22 px | 12.5 → 11.5 |
| Luna | 30 → 24 px | 18 px squares | 20 × 24 px (the bar's height) | 13 → 12 |

**Title bar height** (Style settings → Windows, for the style in use) sets the bar's height alone, in pixels, per style
(`settings.titleBarHeightByTheme[<theme id>]`; nothing saved is Default). The button size picks the buttons and the
default height; this row overrides the height only. Its range follows the button size (`titleBarRange(own, size)`):
the minimum is 20 px at Small and Normal (a 12 px title's line, and a pointer target as tall as the bar), 25 px at
Large and 30 px at Extra large; the maximum is twice the theme's own bar (Flow 80, Classic 68, Workspaces 72, Luna
60 px). What is saved is held to the range each time it is read (`titleBarHeight`), so changing the button size never
leaves a bar its buttons don't fit in, and going back gives the saved height again. Each theme holds its buttons'
boxes inside the bar (`useWindowButtons().fit`).

Every consumer reads one number: `titleBarPx(TITLE_H)` in each theme's `configureWindows` chrome (the window manager,
work areas, snapping, maximized frames, Linux windows' content size, the on-screen keyboard's lift, ❖ + drag out of a
maximized window, the window menu's anchor all go through `windowChrome()`), and `useWindowButtons().px(TITLE_H)` /
`.bar` in its frame: `px(n)` of the theme's own bar height is the bar's height now, so a theme written before
0.8.10 follows Small and Title bar height with no change. Browsers with their tabs in the title bar draw their own
bar (client-side decorations): its height is the browser's, not ours.
`server/tests/moddrag_model_test.mjs` (the size table, the ranges), `tests/window_buttons_scene.mjs` (each official
theme) and `tests/window_buttons_headless_scene` (screenshots).

### The tiling menu on the maximize button (0.8.10: `windowMaximizeMenu`)

Resting the pointer on a title bar's maximize button for about half a second, holding it down as long, or a right
click on it opens a small panel under the button (`sdk/maximizemenu.jsx`, the same in every official theme; what it
offers is `sdk/maximizemenumodel.js`): **Move & Resize** (the halves, the four corners, the thirds) and **Fill &
Arrange** (Fill, and the arrangements of two or four windows, greyed until there are enough windows) as small pictures
of the screen, then **Full Screen** and, for a maximized or snapped window, **Return to Previous Size**. The actions
are the Window menu's own (`wm.snap`'s zones, `wm.arrange`'s layouts through `arrangeWith`); nothing new is tiled.

- A plain click on the button is the theme's own and unchanged, with the panel open too (the click closes it). Only
  the release of a long press is not a click.
- It never opens while a window is moved or resized or a mouse button is held, nor for a locked, picture-in-picture or
  full screen window. It closes when the pointer leaves the button and the panel, on Escape, on a press elsewhere, and
  when the window moves.
- It goes under the button on the button's side of the display (`maximizeMenuPlace`), so it follows Button side and
  right-to-left languages; the pictures are always left to right, as the screen is.
- Opened with a right click or a long press it takes the keyboard like a menu (arrows, Home, End, Enter, Escape);
  opened by resting the pointer it doesn't. From the keyboard alone the same choices are in the window menu
  (Alt+Space → Tiling ›). It appears at once, with no animation, so Reduce motion has nothing to turn off.
- Each entry is a `menuitem` with the Window menu's own name (Hands reads them); the button keeps its name, and what
  watches the pointer over it has no role of its own.
- **Full Screen** is offered for a LordOS app's window only (`wm.setFullscreen(id, true, { shell: true })`): resting
  the pointer on the top edge of the display then shows **Exit Full Screen**, besides Esc. A Linux app goes full
  screen by itself (the shell has no way to ask it), so its menu has no such row, and Alt + click on the button does
  nothing special for the same reason.
- Classic's own snap layouts and Workspaces' layout flyout no longer open by resting on the button: Classic's stay in
  the window menu of an app that draws its own bar, Workspaces' is the panel's last row and in its window menu.
- A Linux app that draws its own title bar draws its own button: nothing changes there.
- **Tiling menu on the maximize button** (Style settings → Windows, next to the tiling switch) turns it off; then the
  button's tree is exactly what it was.

`server/tests/maximize_menu_model_test.mjs`, `tests/window_buttons_scene.mjs`.

### Show tiling options in the window menu (`windowMenuTiling`)

On by default. Off, the Window menu (`sdk/windowmenu.js`: Flow's menu bar, the in-window menus of Classic,
Workspaces and Luna) leaves out **Move & Resize** (halves, quarters, thirds, arrangements, previous size),
Classic's title bar menu leaves out Snap Left, Snap Right and Snap Layouts, and Workspaces' leaves out its
layout flyout. Dragging a window to an edge is still Desktop & Dock → Windows' own switch, and Classic's maximize
button still opens its layouts on hover.

Checked by `tests/moddrag_model_test.mjs` (the choices, the corners, the rules, the sizes), `tests/window_requests_scene.mjs`
over each of the four themes (the default title bar unchanged, the sizes and hit areas, the chrome, the modifier told to
lord-server, Off never taking a press, move and resize from each corner, full screen left to the app, a maximized window
dragged out, the tiling switch in the Window menu and the theme's own menu) and `tests/moddrag_headless.sh` against a
headless `build/lord-server-test` (its test hooks now also hold a modifier key, `key C 1|0`): with nothing saved a ❖ +
drag, ❖ + right click and Alt + click are a Wayland app's and nothing moves; with ❖ chosen a Wayland app
(`moddrag_client.c`) and an X11 app under Xwayland (`moddrag_x11.c`) get no press for a ❖ + drag, the window moves with
the pointer and a ❖ + right drag resizes it by the drag, Alt + click stays the app's, and a pointer lock or held
shortcuts keep ❖ + click the app's.

Not done: moving or resizing with the keyboard (Alt+F7 / Alt+F8 style). A Linux app with the keyboard gets the arrow
keys before the shell, so it needs new entries in lord-server's fixed key tables (`wl/keygrab.c`) and a keyboard mode;
left for a later version.

## Pending

- A real GPU layer (the window as its own texture that is only shifted), so nothing is painted on the
  CPU when moving with a real graphics card.
- The Dock's blur is recomputed when a window passes underneath.
- The first frame of a drag builds the below part (about 35 ms).
- `xdg_toplevel.resize` requested by a GTK app from its edge: the edge is in the shadow that LordOS
  crops, so in practice it is resized with the theme's edges (tested with Chromium; GTK Demo was
  tested by moving it).
- System cursor themes (Xcursor) and the cursor size in Settings.
