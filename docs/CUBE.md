# The desktop cube

The cube is a way to see and switch desktops: each desktop is a face of a glass prism, drawn by lord-server on the GPU,
with an aquarium inside. It can be the switch effect (❖⌃← / → turns the prism one face) or a free view you rotate with
the pointer, the touchpad or the keys and close on the desktop you want.

**Status: in development.** The engine, the SDK pieces and every guard are in the 0.8.10 line **off and inert**: nothing
is allocated, compiled or drawn until a style that lists `"cube"` in its `supports` asks for it, so Flow,
Classic, Luna and Workspaces look and behave exactly as before. The **Cube** style itself (LordOS-themes-official) and
the fish package publish after 0.8.10. The latest release is 0.8.9.6.3-beta.

The rules it must keep are in AGENTS.md, "The desktop cube". The design study it comes from is kept with the
maintainer's notes; this document describes what was built.

## How it is made

```
lord.cube.open (the SDK; any style that supports the cube; only right after the person's own press)
  → src/cube/input.c   the state machine: guards, input grab, physics, quality, events (no GL)
  → src/cube/view.c    one display's frame: gpu_frame_custom draws it instead of the normal composition
       background → back faces (glass) → the interior scene (aquarium*.c, depth on) → front faces → edges and rim
       → the scene framebuffer scaled to the display → the system band (privacy pill, Hands banner) on top
  → __lordCube('closed', { id, why }) → the SDK switches desktops only when why is 'select'
```

### Faces

| Face | Source |
|---|---|
| The desktop shown now | live: this display's composition (app windows and video live, no cursor) drawn into a texture every frame; its UI part (shell, native apps) as it was when the cube opened (below) |
| A desktop seen this session | its **snapshot**: the last frame before you left it, kept on the GPU (`lord.cube.snapshot`, below) |
| A desktop never seen this session | an Overview-style **miniature**: its windows' frames as rounded glass shapes over a dark gradient, each display its own (the windows that display shows, keyed by connector) |

A snapshot shows the desktop **as you left it**. Video and terminals on other desktops do not move on their faces.

### Snapshots and what they never contain

Right before every switch the SDK calls `lord.cube.snapshot(id)` for the desktop you are leaving (also when the cube is
closed, so the faces are ready). lord-server draws each GPU display's newest frame once, smaller (at most 1920 px wide,
1280 on a Raspberry Pi), into a texture of its own. Before it is kept, these boxes are **filled** on the GPU:

- protected windows (`wm.setProtected`), secret fields and password surfaces;
- every `handsDeny` node, never-for-agents and person-only alike;
- protected machine pictures;
- the system band (privacy pill, Hands banner, prompts, notifications).

So the faces never show a password or a protected window, even on your own screen. When lord-server cannot be sure
(more than 256 such boxes, a frame not yet shown, a Linux menu or popup over the desktop, a direct-scanout frame, any
guard holding) it keeps nothing and that face gets the miniature.

Snapshot textures are **no-readback**: no read-back function, no capture, no Hands path, no broker verb and no
`lord.*` call can get their pixels. They use at most 128 MB together (64 MB on a Pi; least recently used go first, then
smaller ones) and are freed on lock, logout, user switch, style change, GPU loss and when a desktop is removed.

### The aquarium

The interior is one scene registered with the engine (`cube_scene_set`). Fish are Quaternius' "Animated Cute Fish
Pack" (CC0), converted offline to GLB and read by LordOS's own minimal glTF reader (`src/cube/gltf.c`) **only from
signed official assets** (`codesig_load`). The 52 models (35 fish, 17 props, ≈ 6.4 MB, ≈ 0.85 MB compressed) ship
inside the Cube style, `themes/cube/assets/aquarium/*.glb` in the `lordos-themes` package, listed with their size and
SHA-256 in `code-manifest.d/lordos-themes.json` (tools/code-manifest.mjs lists only that folder and only `.glb`), with
`CREDITS.md` and `LICENSE` next to them: our converted files are CC0 1.0 like the pack, credited to Quaternius. Without
the package, or with a model refused, the scene draws procedural stand-in fish. Their motion is ours: schooling per species, avoiding the glass, the floor
and the surface, banking, a tail beat from speed, feeding. The rest (sand, rocks, plants, bubbles, caustics, light
rays, fog) is procedural.

| Quality | Fish | Interior resolution |
|---|---|---|
| High | up to 60 | the display's |
| Medium | up to 35 | 0.75 |
| Low | up to 20 | 0.5 |

`auto` starts at medium on an integrated GPU or a Pi, high otherwise. If the p95 of 30 frame times is above 1.2 × the
refresh period the quality steps down one level; still slow at low, the cube closes and is not offered for 30 s
(`available().why` is `cooldown`), then 2 min after a second time; the third time in a session it stays off until the
session ends (`slow`; Settings explains either). The first 10 frames after it opens or steps down, and any frame that
compiled programs, built the tank, loaded or uploaded models or made a render target, are warm-up and never counted.
When it steps down or closes, compositor.log says where the frames' time went (UI paint, layout and JavaScript, the
cube's own GL pass, UI upload, swap and flip, the rest), mean and slowest frame of the window.

**While the cube shows, the UI is not painted on the CPU.** The person sees the prism; the live face takes the UI
texture as it was when the cube opened (each display sends its whole UI texture once, in its first cube frame), and the
UI's damage waits until the cube closes, when everything is painted again. Linux windows, video and machines are GPU
layers and stay live on the face. Before this (0.8.10~ws229) every frame also painted the UI's damage: on the
maintainer's three 1080p displays with the Cube style's blurred glass that was 50–85 ms per display painted, and the
guard turned the cube off for the session in four seconds (p95 151, then 104 and 115 ms) although the cube's own work
was about 1.3 ms a frame for the three displays.

### Input while it shows

lord-server takes every key and pointer event while the cube is open; apps get none, and none has the keyboard.

| Input | Does |
|---|---|
| Esc | closes, back to the desktop you opened it from — always, first |
| ← / → | one face (mirrored right to left) |
| ↑ / ↓ | tilt (±35°) |
| Enter, Space, a click on the front face | choose that desktop |
| a click on the water surface (tilt up to see it) | a pinch of food: the fish come to eat |
| a click on another face's glass | a tap: the fish nearby dart away |
| 1 – 9 | go to that face and choose it |
| drag, touchpad swipe | rotate; on release it coasts and settles on a face |
| wheel, pinch | zoom |

It also closes by itself (back to where it was opened) when an AI agent's or the remote desktop's input arrives (that
input is dropped), a capture starts, a system prompt shows, the screen locks, the GPU is lost, the displays change, or
after 60 s without input.

## The JavaScript API (`server/src/ui/js_cube.c`)

Main realm only (isolated apps have no `lord.cube`); official and community styles alike; `open` refused to anything
an AI agent's input started. **The cube opens only right after the person's own press, checked in C:** its shortcuts
(❖⇧↑ free rotation, ❖⌃←/→ a switch, matched before any JavaScript), a primary press on a node the style marked
`cubeTrigger` (never inside an app, a terminal or a video), or Enter, keypad Enter or Space with no modifier while
exactly one shown node is marked `cubeTrigger: 'key'` and no Linux app has the keyboard (a menu's highlighted "Turn
the cube" row); one open per press within 1 s, a switch shortcut opens only
a switch, at most 12 opens a minute, 400 ms apart (`open` then returns `no-activation` or `rate`). Snapshots are kept
only right after such a press too. No call sets a guard, the kill switch or the budget. Nothing takes pixels, shaders, meshes, paths
or URLs.

| Call | Returns |
|---|---|
| `lord.cube.available()` | `{ ok, why }`; `why` ∈ `off`, `cpu`, `software`, `capture`, `slow`, `cooldown`, `display`, `prompt`, `locked`, `agent` |
| `lord.cube.open({ mode: 'rotate'\|'switch', faces: [{ id, mini?: { frames, displays?: [{ connector, frames }] } }], current, to, dir })` | `''` or `bad-args`, `busy`, `unavailable:<why>`, `refused` |
| `lord.cube.close()` | `true` if it was open |
| `lord.cube.state()` | `{ open, mode, face, faces, quality, why }` |
| `lord.cube.snapshot(id)` | `true` when kept on at least one display |
| `lord.cube.forget(id \| '*')` | — |
| `lord.cube.config({ quality, glass, fish, reduceMotion })` | `''` or `bad-args` (numbers are clamped) |
| `lord.cube.background({ connector, faces? })` / `(null)` | the media id of that display's live background, `0` none (above) |

Events: `__lordCube('open' | 'face' | 'closed', data)`. Only `closed` with `why: 'select'` means "switch to `id`".

## The SDK and the styles

- `sdk/cubemodel.js`: the faces from the desktop list (with transient full-screen desktops), angle ↔ face, right to
  left, where a drag settles, and which effect a switch uses: `cube`, `squeeze` (the CPU path), `slide` or `none`
  (Reduce motion).
- `sdk/cube.js`: the bridge to `lord.cube`, the snapshot before each switch, the Settings rows.
- Settings → Desktop & Dock → Desktops: **Switch effect** (Slide / Cube), the cube's glass, fish and quality. The rows
  show only for a style whose `supports` lists `cube`; the glass, fish, quality and "Open the cube" rows hide while the
  cube can't open this session (`off`, `cpu`, `software`, `slow`), and the footer explains why (`available().why`),
  in every language.
- `"cube"` is a `supports` name any style may list, community styles included (the maintainer's decision of
  2026-12-06): the engine's guards, not the style's origin, are the protection. A community style may ship its own
  models; they are parsed only by the sandboxed helper `lord-model` (an fd in, a validated compact blob out), never
  inside lord-server.

### The live background

A style may have no wallpaper: with `"background": "aquarium"` in its theme.json (and `"cube"` in `supports`; official
and community styles alike) the desktop's background **is** the cube's tank, live, behind the windows — you are in
front of its glass watching the fish, and ❖⇧↑ or ❖⌃← / → turns the cube to see its other faces. The Cube style is
made this way (the maintainer's decision of 2026-12-06).

- The style draws `<CubeBackground display={d} />` (the SDK) over its still picture of the tank on each display. It asks
  `lord.cube.background({ connector, faces })` for that display and gets a media id, which it shows as a
  `<MediaView>`; 0 (no GPU composition, the kill switch) leaves the still picture. `lord.cube.background(null)` closes
  them; a style change closes them too.
- lord-server owns the picture (`src/media/cubebg.c`): a GPU render target per display that `src/cube/view.c`
  `cube_view_background` draws the tank into — the same tank the cube holds (the main display's prism, the cube's face
  count and start quality), seen from just in front of face 0 — and that the compositor shows below the UI like a
  moving wallpaper: a new picture is a present of the displays that show it, never a UI repaint.
- **Read-back only of the aquarium, by construction.** Its texture is made by `gpu_scene_target` and marked
  scene-only (`src/gpu/gpuext.h`): `gpu_target`, `gpu_compose_to` and the snapshots refuse a scene-only texture, a
  no-readback texture (a face, a snapshot, the live face) can never become one, and `gpu_tex_noread` clears the mark.
  So nothing that holds a desktop, a window or a face is ever drawn into it, and only then may it be read back
  (screenshots, a recording, frosted glass on the CPU). The read into the CPU's copy (`cubebg.c` `cpu_read`) also
  requires the texture to be scene-only and its real size to be the copy's (`bgpace_read_ok`); a texture remade at
  another size, by a draw that worked or one that failed, is not shown or read until its copy matches. Tests:
  `cube-test` (the size rule), `cube-bench background` (the refusals, a size change, a refused draw).
- Its pace (`src/cube/bgpace.c`, tested by `cube-test`): nothing while no view of it shows (opaque windows over it, a
  full-screen app, the screen off), on the lock screen or the greeter, or while the cube itself shows; nothing for the
  session with the kill switch, on the CPU path, with a software renderer or once the cube was turned off as too slow;
  at most 24 pictures a second and never faster than the display; 12 on battery (a system battery, no charger:
  `hw/power.c`) or after a minute without input; 5 after five minutes; Reduce motion: one picture, then still.
- The picture is half the display's size on a GPU without memory of its own (an iGPU, an APU, a Pi), three quarters
  otherwise; the compositor scales it up.
- Settings → Wallpaper says the style has no wallpaper and chooses only the login screen's; Settings → Appearance shows
  "a live aquarium" for it, with a still of the same tank (`assets/cube/aquarium-thumb.jpg`, rendered by
  `tools/cube-wallpaper.mjs`). Without a GPU the style's own still picture of the tank is the background.

Measured with `build/cube-bench background --hw` (offscreen on each render node of the maintainer's PC, with his OK;
1920×1080 display, 34 fish asked, the pack's models, each picture drawn and finished, 300 pictures; p50 / p95):

| GPU | Quality | Picture ½ (960×540) | ¾ (1440×810) | whole (1920×1080) |
|---|---|---|---|---|
| Radeon RX 580 | low / medium / high | 0.16 / 0.19 / 0.20 ms (p95 ≤ 0.25) | 0.18 / 0.23 / 0.25 ms | 0.24 / 0.29 / 0.31 ms |
| Intel UHD 630 | low / medium / high | 1.37 / 1.15 / 2.17 ms (p95 1.5 / 2.8 / 3.0) | 2.43 / 4.10 / 3.00 ms | 1.95 / 4.88 / 3.11 ms |

At 24 pictures a second on a 60 Hz display that is, on average per display frame, about 0.1 ms on the RX 580 (¾) and
0.9 ms on the UHD 630 (½, high): under the 1 ms budget. On llvmpipe (correctness only) a picture takes 7–30 ms.
**Not yet proven:** a live session (page flips, the compositor's own load around it), a Raspberry Pi.

### Ready before it opens

The cube's programs, the aquarium's programs for every quality and the models are prepared between frames from the
moment a style that supports the cube asks for it (`lord.cube.available`, `config` or `open`; the SDK asks a few
seconds after the shell starts while Cube is the switch effect): at most 4 ms of work every 16 ms, one shader compile
or link a step. The models come through `codesig_load` and are parsed by the sandboxed `lord-model`, two at a time,
read without blocking (without the helper, the signed bytes are parsed in lord-server, one a step). From then on a
frame never reads a model or compiles: what is not ready yet is left out and comes in a later frame. Before this the
first open did all of it inside one frame (3.4 s on a VM). Nothing is prepared with the kill switch, on the CPU path,
with a software renderer (any case: a VM's `virgl (LLVMPIPE …)` is one) or after the cube was turned off as too slow.
The one longer step: with a community style that ships its own models, the step that first needs one reads them
all through `lord-model` in one blocking pass of at most 1 s (Community models, below).

### Community models

(In development for 0.8.10.1.) A community style whose `theme.json`
`"supports"` lists `"cube"` may ship the aquarium's models as `assets/aquarium/<name>.glb` (`<name>`: 1 to 64 letters,
digits, `_` or `-`; the aquarium reads the names in `aquaspecies.c`).

- **Installing stores bytes only.** lord-themec (sandboxed) keeps only that folder and name, checks the 12-byte header
  (`glTF`, version 2, the file's length) and its limits: each at most 5 MB (its zip reader's cap), at most 52, 16 MB
  together, and `"cube"` in `"supports"` (`tools/themec/themec.js` `checkFiles`/`checkModels`). lord-server checks the
  same again on its answer (`ui/themestore.c` `ts_model_name`, `ts_glb_header_ok`, `ts_stream_parse`) and writes the
  files like any other (`O_EXCL | O_NOFOLLOW` in a staging folder). Nothing in lord-server parses a model.
- **Reading goes through `lord-model` only** (`cube/aquacomm.c`). When a community style starts, the aquarium is told
  its id (`ui/js.c` `run_theme`) and checks its `theme.json` lists `"cube"`. The first time the cube needs a model, every
  model the style ships is opened under `~/.local/share/lordos/themes/<id>/assets/aquarium/` (the folder the person's,
  not writable by others; no link followed at any level; a regular file of at most 5 MB) and handed read-only to
  `lord-model`, at most four at once, all of them within 1 s (one pass, below the stall watchdog's 2 s; while
  the cube is being prepared it waits until no signed model is in `lord-model`, then reads them before the rest). Its answer is the same re-validated blob as for any
  community model (`modelhost.c`, `modelblob_decode`).
- **A bad model is skipped, never fatal.** One that is missing, refused by `lord-model`, too slow or past the 1 s budget
  is skipped with a line in the log, and the aquarium draws LordOS's own signed model of that kind (or its stand-in). A
  style change empties what was read; the next opening reads the new style's models.

### Without a GPU

On the CPU path (`LORD_GPU=0`, no 3D driver, a software renderer, the GPU lost) the 3D cube is not offered. The switch
uses a 2D "squeeze": the leaving desktop's windows narrow while the arriving desktop's widen, with shading — the 2D
transforms the window rasters already use, in the same time as the slide. The Cube style's wallpaper is a still,
rendered from the same scene.

## Turning it off

`LORD_CUBE=0` in lord-server's environment, or `lordos.cube=0` on the kernel command line: the cube is off for the
session (`available()` says `off`) and every switch uses the slide or the squeeze.

## Tests and measurements

| Test | What it proves | Where it runs |
|---|---|---|
| `build/cube-test` | matrices, the prism, physics, the state machine, the snapshot budget | `make test` |
| `build/cube-qa-test` | 200 000 random steps (and clicks in the tank: the front face chooses, elsewhere water or glass inside the prism) (keys, buttons, motion, wheel, swipes, foreign input, guards, frame times, hostile numbers) with the invariants: input grabbed only while open, Esc closes, foreign input closes and is dropped, any guard closes at the tick, only `select` names another desktop, events name real faces, the state stays finite, quality only steps down, then `slow`; the watchdog; the kill switch's parser | `make test` |
| `build/cube-snap-test` | which nodes are filled, the mapping to snapshot pixels, fail closed | `make test` |
| `build/gltf-test`, `build/gltf-fuzz` | the fish reader's refusals and promises under ASan/UBSan | `make test` |
| `build/aquacomm-test` | a community style's models through the real `lord-model`: good ones equal to the in-process parse; garbage behind a valid header, a lying JSON, a truncated file, a link, a FIFO, a folder, an oversize file, linked `assets/` or `aquarium/` folders skipped; no `"cube"`, a bad id, a folder others can write: nothing read; a hung helper costs at most the budget for all | `make test` |
| `build/themestore-test` (models) | names, header, count, size and total caps, `"cube"`, links and `..` in the `.zip`, refused by lord-themec and again by themestore.c on forged answers; a good model installed byte for byte | `make test` |
| `tests/cube_gating_test.mjs` | what a style can reach: at most the seven closed calls, the press checked in C, no guard setters, no pixels, nothing in the broker, app mode or Hands naming the cube, texture readers refusing no-readback | `make test` |
| `tests/cube_community_headless.sh` | a community style (fixture `cubeprobe`) flooding `open` and `snapshot` with no press: nothing opens, nothing is kept; the switch still works with the cube effect chosen | `make test-full` |
| `build/cube-bench secure` | on a GPU context: a snapshot's protected pixels never reach the face (a magenta "secret" under each guarded box, counted on the drawn cube: 0), a control with nothing guarded shows them (the detector works), the texture refuses read-back, guards keep it closed, free-all leaves nothing | `make test-full` (llvmpipe) |
| `build/cube-bench scene` | a scripted scene (`tests/cube_scenes/*.txt`) with expectations and PPM stills | `make test-full` (llvmpipe) |
| `build/cube-bench perf` | frame times per quality level while rotating | by hand |
| `build/cube-bench background` | the live background: prepared in small steps, a picture with content at every quality and scale, readable (never no-readback), none while the cube shows; times per picture | by hand (`--hw` with the maintainer's OK) |
| `build/cube-bench live` | the frame every display draws while the cube shows (N displays, 3 by default): UI upload, live face, prism and aquarium, each finished and timed apart, warm-up apart, the intervals fed to the quality guard; `--ui-damage` and `--paint-ms` stand for the UI painted every frame (before 0.8.10~ws230) | by hand |

`cube-bench` runs on a surfaceless context of a render node and never touches a display. By default it forces Mesa's
**llvmpipe** (`LIBGL_ALWAYS_SOFTWARE=1`, `GBM_ALWAYS_SOFTWARE=1`) and refuses a hardware renderer without `--hw`:
llvmpipe proves the code draws correctly, **its times say nothing about a real GPU**.

On real hardware, `tools/cube/bench-real-gpu.sh [OUTDIR]` runs `perf` at 1080p, 1440p and 4K and a scene, and writes
`frames.csv`, `perf.txt` and stills. It is for the maintainer to run on his own machines (it never runs in CI).

### Measured

<!-- QA fills this table from the integration runs; real-GPU rows only from tools/cube/bench-real-gpu.sh -->

| Machine | Renderer | Size | Quality | p50 | p95 | Notes |
|---|---|---|---|---|---|---|
| Development PC (i9-10900), 2 llvmpipe threads | llvmpipe (LLVM 19) | 1280×720, 4 faces, 34 stand-in fish | low | 7.7 ms | 10.1 ms | correctness only |
| same | same | same | medium | 12.3 ms | 13.5 ms | same |
| same | same | same | high | 18.9 ms | 21.0 ms | same |
| same, prism and faces only (no interior) | same | 1280×720, 4 faces | low / medium / high | 5.6 / 8.5 / 12.2 ms | 6.4 / 9.3 / 13.4 ms | the interior's share |

`cube-bench secure` on the same context: 0 protected pixels on the drawn face (66 712 in the control with nothing
guarded), the snapshot refused by every read-back function.

Measured on the maintainer's PC with his OK (offscreen on each render node, never his display; `build/cube-bench perf
--hw`: each frame drawn into a kept render target and finished with `glFinish`, the CPU's work and the GPU's together;
4 faces, 60 fish asked — 20/35/60 drawn by quality —, the pack's real models; 300 frames each):

| GPU | Size | Low p50 / p95 | Medium p50 / p95 | High p50 / p95 |
|---|---|---|---|---|
| Intel UHD 630 (Mesa iris) | 1920×1080 | 2.97 / 3.38 ms | 4.47 / 4.94 ms | 6.74 / 7.92 ms |
| Intel UHD 630 (Mesa iris) | 3840×2160 | 5.40 / 6.26 ms | 6.25 / 8.39 ms | 4.62 / 10.50 ms |
| Radeon RX 580 (radeonsi) | 1920×1080 | 0.26 / 0.60 ms | 0.31 / 0.39 ms | 0.42 / 0.53 ms |
| Radeon RX 580 (radeonsi) | 3840×2160 | 0.57 / 1.22 ms | 0.58 / 0.68 ms | 0.60 / 1.09 ms |

At 60 Hz (16.7 ms) every level fits on both, the iGPU at 4K high included (p95 10.5 ms; the scene's framebuffer is
capped at 1920 px wide, so 4K costs the iGPU mostly the final scale and the faces). The aquarium alone on the RX 580
(`aquarium-render --hw`): 0.1 / 0.2 / 0.3 ms average at 1080p, 0.1 / 0.3 / 0.5 ms at 4K. Snapshots of scanout buffers
(`build/cube-modifier-probe`): every layout the drivers offer imports, is drawn into the snapshot and gets its
protected box filled — UHD 630: linear, X-tiled, Y-tiled and Y-tiled with CCS (two planes), ARGB and XRGB; RX 580
(Polaris, no modifiers): the implicit layout.

`build/cube-bench live --hw` on the RX 580 (offscreen, 3 displays of 1920×1080, 4 faces, 34 fish asked, high, the
pack's models; 400 frames; the maintainer's PC under a build load, so CPU times are high): the first frame after the
open 14.6 ms (programs, the tank, the models: warm-up, not counted); then p50 1.31 ms, p95 1.74 ms for the three
displays together (live face 0.31, prism and aquarium 1.09 ms a frame on average). With the whole UI uploaded every
frame: p50 7.8, p95 11.9 ms (the upload 5.6 ms). With that and a 25 ms CPU paint per display standing for the paint the
live log showed: p50 93, p95 105 ms, and the guard steps 2 → 1 → 0 and closes, as it did live.

**Not yet proven on real hardware:** a Raspberry Pi 5 (1080p and 4K), the cube on a live session with three displays
after the UI paint was taken out of its frames (the numbers above are offscreen: no page flip, no compositor load
around them).

## Files

| Path | What |
|---|---|
| `server/src/cube/input.c`, `physics.c`, `prism.c` | state machine, input, rotation physics, math (no GL) |
| `server/src/cube/view.c` | the GL pass (and the live background's picture) |
| `server/src/media/cubebg.c`, `server/src/cube/bgpace.c` | the live background: its media sources, visibility and pace |
| `server/src/cube/snap.c`, `guard.c` | snapshots with the protected fill and their budget; the guards and the kill switch |
| `server/src/cube/aquarium*.c`, `gltf.c` | the interior and the fish reader |
| `server/src/gpu/gpuext.h` | render targets, no-readback, compose-to-texture, custom frames |
| `server/src/ui/js_cube.c` | `lord.cube.*` |
| `sdk/cubemodel.js`, `sdk/cube.js`, `sdk/cubeflat*.js` | the SDK and the CPU squeeze |
| `server/tests/cube_*`, `server/mk/cube*.mk`, `tools/cube/` | tests, harness, the real-GPU script |
