# The main thread: pauses, how they are found, and how to avoid them

lord-server draws the desktop and runs the theme and every native app in one QuickJS runtime, on its main
thread (`docs/ARCHITECTURE.md`, "How a frame is made"). The pointer is drawn by that thread too. A JavaScript
task that runs for 200 ms stops the pointer for 200 ms; ten of them in a row make the whole desktop feel slow.
This document covers the stall detector (0.8.9.5), the tools around it, the design rules that keep the main
thread free, and what was measured and fixed with them.

## The stall detector

Always on, in every session (`server/src/ui/js.c`):

- Every entry from C into JavaScript is timed with two clock reads: pointer and key events, gestures, timer
  ticks (`__lordTick`, where React's scheduled work runs), animation frames, replies from helpers
  (`__lordFsReply`, `__lordAdmin`, …), the end of a window move (`__lordWm`). The promise jobs right after a
  call belong to its run: React's synchronous render after a click is one.
- A run longer than 50 ms (`LORD_STALL_MS` overrides it) is written to the session's log:

  ```
  lord-server: stall: 132.4 ms js __lordEvent up [window store; react made 908, changed 81] at xo (theme.bundle.js:26:8524) < …
  ```

  what ran, whose it was (the window of the node the event was for, or of the last node React touched;
  `shell` for the theme's own bars and panels), how many nodes React made and changed, and where the
  JavaScript was when it passed the limit: a stack sampled from QuickJS's interrupt handler.
  An isolated app (`lord-server --app mail`) has its own detector and its own log (`apps/mail.log`): its lines
  say `app mail` there. Until QA ws219 they said `shell` too (an app's tree has no window frame of its own), and
  Mail redrawing its whole window at every event of lord-maild was read as the desktop's bars doing it; which log
  a stall line is in says whose thread stalled.
- Every native `lord.<namespace>.<function>()` call is timed too; one longer than 20 ms is logged by name
  (`stall: 63.1 ms call media.hwDecode`). The core drawing calls (`lord.setStyle`, `lord.appendChild`, …) are
  not wrapped.
- Layout and paint longer than 50 ms are logged too (`stall: 52.3 ms paint display`).
- At most 30 lines per 10 s; the rest are counted (`stall: 12 more not logged`).
- `lord.stats()` carries `stalls`, `stallWorstMs` and `slowCalls`; About shows "Pauses over 50 ms" with the
  count and the longest.

The watchdog (`server/src/wdog.h`) is still what stops a task that runs for seconds; the stall detector is about
the pauses people feel, from 50 ms up.

The main loop watches the page flips too: a display whose flip has not completed for 2 s is logged
(`watchdog: Virtual-1: its page flip has not completed for 2.4 s`) and, since 0.8.9.6.2 (BUG-B of the ws171 QA:
virtio-gpu never completed one after an s2idle suspend and the login screen never showed), recovered: the flip is
taken as done (`kms_flip_abandon`, `server/src/kms.c`), everything is painted again and the next frame is a full
modeset (`SETCRTC`) instead of a page flip (`... the flip is dropped and the next frame is a full modeset (1 of 3)`).
At most three times until one of that display's flips completes again (then `still no page flip after 3 full
modesets: left as it is`), and never while the displays are off after idle, which a modeset would light. A late
event for the dropped flip completes nothing. Test: `build/kms-recover-test`.

### Busy for long (0.8.10.5)

A pause under 50 ms leaves no line, but sixty repaints a second of 10 ms each are two thirds of a core. So every 10 s the
main loop looks at its thread's CPU time (`busy_watch` in `server/src/main.c`, `server/src/busywatch.h`): over 40 % of a core, one line, at most
every five minutes, says how it was split and what asked for the repaints:

```
busy: the main thread took 72 % of a core for 10 s: JavaScript 18, layout 1, paint 48; a second: 60 frames, 59 repainting the desktop (118.2 Mpx), 0 animation frames, 0 terminal changes, 58 app changes that repaint: org.example.App 580 (its shape changed)
```

The reason after an app: `its frames` (the CPU path, where an app's picture is part of the canvas), `its shape changed` (its
window isn't painted with the size or the geometry it has now) or `a subsurface changed`. On the GPU path an app that only
shows a new frame repaints nothing, so an app named there is worth a look. Test: `build/busywatch-test`.

### Reading a stack

The bundles are minified, so a stack names places like `theme.bundle.js:26:8524`. A source map made from the
same sources turns them into files and lines; the bundle's bytes do not change when the map is made, so it fits
a bundle already installed from those sources:

```sh
LORD_SOURCEMAP=1 node tools/build-theme.mjs default
grep 'stall:' ~/.cache/lordos/compositor.log | node tools/stall-where.mjs
#   … at xo (sdk/collate.js:8) < <anonymous> (sdk/apps.js:144) < sort (native) < hs (sdk/apps.js:144) < … (apps/store/debian.js:206)
```

(`/var/log/lordos/users/<user>/compositor.log` in an installed session.) `LORD_NOMINIFY=1` builds bundles
with readable names, for a diagnosis.

## Measuring: `server/tests/perf_headless.sh`

A headless lord-server (`LORD_HEADLESS_DRAW=1`: it lays out and paints with nobody watching) runs a theme with
`server/tests/perf/driver.js` after it. The driver opens apps, clicks their sidebars by label, changes a
setting, focuses windows in turn, and logs per step (one every 1.5 s) the main thread's JavaScript, layout and
paint time, its longest single run, how many nodes React changed, and the JS heap after a full collection per
scenario (`lord.stats(1)`, `lord.stats(2)`).

```sh
cd server
tests/perf_headless.sh default settingsSet,mixed,store,settings,files,idleMonitor,launcher
PERF_STEPS=1 tests/perf_headless.sh classic mixed          # every step
PERF_BUNDLE=/other/checkout/themes/default/theme.bundle.js tests/perf_headless.sh default mixed   # compare a build
PERF_OUT=/tmp/stalls.txt tests/perf_headless.sh …           # the stall lines too
```

Plans: `idle`, `settingsSet` (one setting changed six times, no window open), `mixed` (Store, Settings and
Files open: a setting changed six times, then each window focused in turn, then idle), `store`, `settings`,
`files` (the app alone, every sidebar item clicked), `idle<App>` (the app alone for 30 s: its background work and
heap), `natives` (the native calls apps make while rendering, each timed alone), `launcher`, `terminal` and
`terminalBg` (`yes | head -c 50M`, then titles changed in a loop, with the Terminal in front or behind a window; the
`__lordTerm` events per step are logged), `titles` (a window's title set four times a step), `settingsPanes` (every
Settings page opened by its id, each followed by a quiet step), `flatpak` (Settings → Flatpak opened twice, with
`PERF_FLATPAK_FILES` files, 200 000 by default, put in the test home's Flatpak folders first), `settingsNatives`
(the native calls Settings makes, each timed alone), `filesInfo` (Files → Get Info on the home folder twice, with the
same seeded files), `cameraNatives` (the camera list from a worker and from the main thread, each after the camera
suspended) and `appsOpen` (each native app opened alone, then two quiet steps; `PERF_APPS=files,store,…` picks them).
`PERF_MARK=1` logs a line before each step, so the stall lines of `PERF_OUT` can be put under the step they happened
in.

`ticks` (0.8.10.5) is for what the main thread does by itself: the desktop alone, each tab of Monitor (its charts full, then
behind another window and minimized) and a dozen apps, each left alone for 15 seconds after it settled. A line per scene says, per
second, the CPU of the main thread and of the whole process (`tests/perf/cpu.mjs` reads them from `/proc`), the
JavaScript, layout and paint time, how many runs of timers and frames took over 0.5 ms with their median, 95th percentile
and longest, the nodes React changed and the styles, texts and properties sent to lord-server. `PERF_SCENES=monitor-cpu,store`
picks scenes, `PERF_PROCS=300` starts that many idle processes for Monitor's lists, `PERF_SIZE` the screen's size and
`PERF_SERVER` another build's binary (with `PERF_BUNDLE`, to compare). It takes about eight minutes.

## Rules

1. **A store change re-renders every subscriber, synchronously.** `useStore` is `useSyncExternalStore`, whose
   updates are never time-sliced: whatever re-renders because of a store runs in one go while the pointer
   waits. Subscribe to what the component shows: `useStore(settings, (s) => s.key)`, never the whole settings
   object in a component that holds much (a theme's root: `useTrackedSettings()`, which re-renders only for
   the keys read from it). A selector must return the same value for the same state (a string, a number, an
   object kept in the store), never a new object.
2. **An app renders for its own reasons only.** `AppHost` is memoized and so is the app's element, so a
   theme's root rendering again (a window moved, the notifications changed) stops at each window. The window's
   context (`useAppWindow()`) changes only with its id, args, mode and overlay host; `focused` is followed only by
   the components that read it while rendering (`useAppFocused()` too).
3. **The theme's tokens keep their identity** while they are equal (`ThemeProvider`): a theme makes them again
   on every render of its root, and a new object made every `useTheme()` reader render again.
4. **Expensive work is done once per input**, not per render or per card: lists sorted by name use
   `sortByName` (`sdk/collate.js`, the name's pieces made once per item and kept), `useLauncherApps()` makes and
   sorts the list once for what it depends on and shares it.
5. **An action that may take a while answers the press first.** `afterPaint(fn)` runs `fn` once the frame that
   shows the press is on the screen; `usePending(fn)` gives `[run, busy, error]`; `<Toggle pending>` flips at
   once, shows a spinner on its knob while `onChange` (a promise, or a call that blocks) runs, follows `on`
   when it ends, and flips back with `onError` when it fails; `<Button pending>` and `<Button busy>` show a
   spinner and ignore presses. `<Spinner>` is the ring they use (still with Reduce motion).
6. **No disk, network, device or process wait on the main thread** when an asynchronous call exists (`lord.fs.*Async`,
   `lord.media.camerasAsync`, the admin calls, the helpers' replies). A folder's size is `fs.duAsync(path, ms)` (`lord.fs.duAsync`, 2026-11-23:
   `lord.fs.du`'s checks and walk on an `fsasync.c` worker, at most 10 s), never `lord.fs.du` on a folder that can
   hold many files; a page shows "calculating…" until it answers, may keep the answer a little while, and drops an answer
   for something it no longer shows. The cameras come from `useCameras()` (`sdk/cameras.js`: listed on a worker, again
   when one is plugged in or out), never `media.cameras()` while rendering or on a timer. A native call of lord-server's
   own that waits on the disk or a device and touches no shared state can run on the same workers with
   `fsasync_submit_fn` (`server/src/fsasync.h`). Anything in
   a cloud or network folder (`fs.isRemote`) goes through the Async calls or a copy job (`lord.fs.copy`), reads and
   writes included. A file whose place the person chose is saved with `fs.useWrite()` or `fs.writeAsync`, and other changes on a
   disk that can be taken out (`fs.isSlow`) with their Async calls. A file a helper fills is made with `fs.intoNewFile`
   (docs/FILES.md, "A file that a helper fills").
7. **Code that runs on every settings change does nothing costly** unless its own settings changed: a subscriber to
   `settings` runs on every write anywhere (each switch, a window moved), so it compares its own part first.

## Measurements (0.8.9.5, development PC, headless 1920 × 1080, CPU path)

Longest single run of the main thread per scenario (ms), before the fixes (commit 795da6cd: the detector only)
and after. The numbers vary by a few ms between runs (other work on the machine); the Store's sidebar and its
categories had been fixed already (0efdde63).

| Scenario | Flow | Classic | Workspaces |
|---|---|---|---|
| A setting changed, Store, Settings and Files open | 161 → 20 | 163 → 18 | 171 → 27 |
| A setting changed, no window open | 29 → 31 (noise) | 51 → 13 | 43 → 4 |
| Focusing a window (Store, Settings, Files open) | 241 → 31 | 173 → 40 | 174 → 39 |
| Opening the Store with two apps open | 509 → 197 | 469 → 232 | 521 → 210 |
| Opening the Store alone | 468 → 152 | | |
| The Store's sidebar (categories, pages) | 168 → 91 | | |
| Files: a folder of 2220 entries (`/usr/share/doc`) | 1986 → 229 (heap +69 MB → +9 MB, 20 497 → 3217 nodes) | | |
| Files: Recents | 662 → 151 | | |
| Settings: every pane | 50 → 69 (noise) | | |
| Monitor alone, 30 s | 12 → 44 (noise: its charts) | | |
| The app launcher (F4) | 62 → 63 | 22 → 11 | 35 → 27 |

Before, the run that changed a setting with three apps open re-rendered all three apps; after, only the
components that read that setting. The heap stays flat over repeated actions (Store, Settings, focus, idle: a
few tens of KB up and down); Monitor's grows by ~600 KB in its first minute (its 60-second sample history) and
then stays.

## The Terminal's titles (0.8.9.5)

A program that animates its title (Claude Code's spinner) re-rendered the whole Terminal window and the theme's root for
every change: 1310 `__lordTerm` pauses in two hours of the maintainer's session, the longest 329 ms. The window now
subscribes only to its active session's profile and title, titles are applied once per frame, and the window manager
gets the title at most four times a second (`apps/terminal/index.jsx`, `state.js`). `tests/perf_headless.sh default
terminal`, title changed about 60 times a second: 1043–1162 ms of JavaScript per 1.5 s step before, 140–160 ms after;
longest run 47 → 19 ms. A window title still costs the theme about 240 React updates (its root follows `useWindows()`);
moving the title out of the root's subscription is left for the themes.

## Settings, page by page (2026-11-23)

The maintainer's report: opening Settings → Flatpak froze the pointer for about 2 seconds. Every page was then opened
by its id in a headless session (`PERF_MARK=1 PERF_FLATPAK_FILES=200000 tests/perf_headless.sh default settingsPanes`:
200 000 small files in the test home's `~/.local/share/flatpak` and `~/.var/app`, each page followed by 1.5 s of
nothing), and the native calls Settings makes were timed alone (`settingsNatives`). Longest single run of the main
thread, ms; "before" is the code of 0.8.9.5-beta, "after" two runs of the fixed code (the machine was shared with
other builds, so a few tens of ms move between runs; the second run was the busier one):

| Page | Opening: before | after | Next 1.5 s: before | after | What it was |
|---|---|---|---|---|---|
| General | 13.8 | 14.7 / 13.8 | 2.3 | 2.2 | |
| Appearance | 14.2 | 19.1 / 17.5 | 12.4 | 11.8 | |
| Wallpaper | 48.9 | 48.2 / 50.7 | 15.2 | 14.4 | rendering (386 nodes made) |
| Desktop & Dock | 22.1 | 21.1 / 20.4 | 14.9 | 15 | |
| Displays | 37.4 | 36.6 / 42.5 | 9.5 | 48 | rendering |
| Network | 13.5 | 14.4 / 42 | 8.5 | 7.7 | |
| Bluetooth | 16.7 | 15 / 35.1 | 7.9 | 7.9 | |
| Sound | 13.3 | 13.2 / 13.6 | 8.4 | 11.8 | |
| Notifications | 14.9 | 14.9 / 14.7 | 12.4 | 44.1 | |
| Printers | 16.7 | 16.6 / 35.4 | 9.1 | 11.2 | |
| Clipboard | 12.7 | 14.2 / 34 | 10.8 | 43.7 | |
| Sharing | 21 | 16.5 / 54.5 | 7.6 | 36.6 | rendering (177 nodes made) |
| Cloud | 35.7 | 21.4 / 24.1 | 8.2 | 7.5 | rendering (the account mock) |
| Language & Region | 17.9 | 15.5 / 53.8 | 13.7 | 31.1 | rendering; the language-pack lookup listed Downloads on every render (now `fs.listAsync`, once) |
| Date & Time | 25.7 | 18.5 / 58.7 | 46.3 | 9.5 | rendering |
| Keyboard | 22.8 | 36.3 / 20.6 | 17.2 | 19.3 | |
| Mouse & Trackpad | 21.2 | 45.9 / 46 | 16.5 | 49.2 | rendering |
| Default apps | 54.3 | 29.1 / 50.5 | 8 | 33.3 | rendering (592 nodes changed) |
| Web apps | 17.1 | 24.3 / 55.3 | 8.1 | 11.6 | rendering; each profile's size was `lord.fs.du` (up to 300 ms each, every 30 s), now `fs.duAsync` |
| **Flatpak** | **147.9** | **13.5 / 37.5** | 78.9 | 31.1 | **`lord.fs.du` of `~/.local/share/flatpak` and `~/.var/app` (133–155 ms here, up to 2 s allowed): now `fs.duAsync`** |
| AI | 34.8 | 30.3 / 29.6 | **125.9** | 19.2 | **a settings write listed the cameras (below)** |
| Battery | 32.3 | 32.5 / 35.4 | **100.5** | 38.1 | the same |
| Power | 14.1 | 13.5 / 47.6 | **73.4** | 13.6 | the same |
| Cooling | 53.2 | 16 / 27.2 | 13.6 | 7.4 | rendering |
| Board firmware | 20.4 | 18.2 / 29.5 | 7.5 | 11.9 | |
| Graphics cards | 53.7 | 81.6 / 87.4 | 7.7 | 35.8 | rendering and layout (21 ms of layout): not a native call (`vm.gpus` 0.4 ms, `sysinfo.gpuReport` 1.5 ms) |
| Privacy & Security | 29.1 | 31 / 68.2 | 9.8 | 39.1 | rendering (436 nodes made) |
| Users | 24.2 | 29.2 / 49 | 8.3 | 34.7 | |
| Software Update | 14.3 | 14 / 51.7 | 12.5 | 14 | |
| Session | 14.1 | 14.3 / 18.8 | 8.8 | 12.9 | |

- **Every settings write cost 60–70 ms on a computer with webcams.** LordOS Studio (`sdk/studio.jsx`) subscribes to the
  settings and called `lord.media.cameras()` (it opens every `/dev/video*`) on each write, whoever made it: a switch
  in any page, a window moved, the session saved. In the run above the session was saved every 3 s, which is the
  "next 1.5 s" column of AI to Software Update before. It now returns at once when its own settings are as last
  applied (rule 7) and lists the cameras only when one was chosen: `settings.set` of one key 65.1 → 0.3 ms.
- **Native calls Settings makes, timed alone** (`settingsNatives`, this PC): `pkg.plan` remove flatpak 14–17 ms (only
  on "Remove Flatpak completely"), `time.zoneOffset` for 313 zones 2–7 ms, `locale.available` 1.9 ms,
  `sysinfo.gpuReport` 1.5 ms, `pkg.upgrades` 1.6 ms, the rest under 1 ms; `lord.fs.du` of the seeded Flatpak folder
  134–155 ms and `media.cameras` 64–67 ms were the two over the line.
- **Actions not run headless:** Cloud → Check This Account (needs a real account) moved off the main thread by
  reading the code: its listings, folder, file write and read-back (a download once the file is freed) all touched the
  FUSE mount on the main thread; they are now `fs.*Async` and copy jobs (`apps/settings/Cloud.jsx`, `sdk/cloudcheck.js`).
  Network → VPN → Add listed seven folders when the sheet opened; now `fs.listAsync`. Bluetooth, power profiles, the
  time zone, printers and the admin actions already answer later (D-Bus replies, `admin.run`).
- What is left over 50 ms on opening a page is React building it (Wallpaper, Sharing, Privacy, Graphics cards, Default
  apps: 200–600 nodes in one run); no Settings page waits on a disk, a device or a process any more.
- Test: `tests/settings_nofreeze.sh` (in `make test`) opens Settings → Flatpak twice with the 200 000 files and fails
  on a `call fs.du` stall line, a page that never shows a size, or an opening over 250 ms.

## Other apps (2026-11-23)

The rest of the audit, outside Settings. Longest single run of the main thread, ms, headless on this PC (the home
seeded with 200 000 small files for Get Info; one USB webcam); "before" is the code of 0.8.9.5-beta.

| What | Before | After | What it was |
|---|---|---|---|
| Files → Get Info on a folder of 200 000 files (`filesInfo`) | 146 / 189 | 11 / 8 | `lord.fs.du` (up to 900 ms on a big folder, cold cache): now `fs.duAsync` |
| The Camera app's camera list, every 3 s while open (`cameraNatives`) | 62–68 per listing | 0.3 (the call; the answer 62 ms later from a worker) | `lord.media.cameras` opens every `/dev/video*`, and a USB camera suspended after 2 s wakes up to answer: now `lord.media.camerasAsync`, when a picker shows and on a `video4linux` uevent, never on a timer |
| LordOS Studio's panel and window | 62–68 on every render with the camera asleep | 0.3 | the same list, now `useCameras()` |
| The Store's page of an installed web app | up to 300 per profile (audit) | — (not measured: needs an installed web app) | `lord.fs.du` per profile: now `fs.duAsync` |
| Imager → Options, the cache size | up to 200 (audit) | — (not measured: needs a downloaded image) | `lord.fs.du`: now `fs.duAsync` |
| A copy or move on a Cloud account or a network share | one `lstat` per name, as long as the server takes | 0 (on the job's thread) | `fsjob_start`'s checks: on those mounts, now the job's first step |

Each native app opened alone (`appsOpen`; nothing in the test home, so no mail account, photo library or machine), the
longest run on opening it or in the 3 s after, two runs (before, after; a few tens of ms move between runs, the machine
was shared with builds). No native call over 50 ms in any of them; the only native call over 20 ms was
`sysinfo.report` (30–34 ms):

| App | Run 1 | Run 2 | What it is |
|---|---|---|---|
| Files | 36.8 | 33 | rendering |
| Store | 199 | 194 | rendering its first page (1006 nodes made, 3168 changed): "What remains" |
| Mail | 26.6 | 21.2 | |
| Photos | 28.6 | 28.4 | |
| Player | 34.9 | 35 | |
| Notes | 57.1 | 22.6 | rendering (60 nodes made, 348 changed) |
| Terminal | 26 | 36.8 | |
| Machines | 21 | 38.6 | |
| Monitor | 16.2 | 38.9 | its charts |
| Voice Recorder | 11 | 39.7 | |
| Imager | 14.8 | 21.4 | |
| Settings | 30.5 | 34 | |
| Calendar | 21.3 | 35.9 | |
| Contacts | 21.2 | 36.3 | |
| Editor | 19.4 | 45.1 | |
| Databases | 21.2 | 20.6 | |
| Passwords | 33.7 | 22.6 | |
| Logs | 47.7 | 20.9 | rendering |
| System Information | 78.5 | 45.5 | rendering and `sysinfo.report` (30–34 ms) |
| Disks | 36.1 | 36.8 | |

- Camera and LordOS Studio were not opened headless: both would turn a real webcam on (Studio's preview, the Camera's
  viewfinder). Their list is what `cameraNatives` times; their other calls open the camera through lord-media, which
  already answers later (`media.camera` is a promise).
- The stall lines of `appsOpen` between steps (`__lordTick [shell; react made 0, changed 0]`, 50–67 ms) are the driver's
  own full garbage collection at each scenario's start and end (`lord.stats(2)`), not an app.
- At the session's start, `media.hwDecode` costs ~65 ms once per boot and user: the first call probes the render nodes
  and every `/dev/video*` for a hardware decoder (`server/src/media/hwdec.c` `start`, `v4l2_probe`; the webcam wakes up
  for it), then caches the answer in `~/.cache/lordos/video-hw.json` for the rest of the boot. Not moved: it writes
  the probe's shared state, and it happens once, before anything is open.
- The Cloud copy's destination folder is still resolved (`realpath`) on the main thread before the job starts (the
  security check needs the real path); the existing check for a share that stopped answering guards it.
- Test: `tests/files_info_nofreeze.sh` (in `make test`, about 30 s) opens Get Info twice on a home folder of 100 000
  files and fails on a `call fs.du` stall line, a card that never shows the size, or an opening over 250 ms.

## The Raspberry Pi's session start (0.8.9.6.2)

The ws171 QA on a Raspberry Pi 5 (SD card) logged a 1095 ms first `__lordTick` of the shell. Slow native calls' stall
lines now carry their JavaScript caller (the stall detector above), which named the work inside it:

| What | Before | After | What it was |
|---|---|---|---|
| The shell's first `__lordTick` | 1095 | 92–100 (two boots) | `fs.recent` (1006 ms; now `recentCached` on the workers), then `pkg.upgrades` (655 ms) |
| `pkg.available` while the theme loads (`sdk/updates.js`) | 640 | under 0.1 | it opened the index; now only its header is read |
| The crown menu's update count (`storeUpdates`) | 648 once, on the main thread | the call only | `lord.pkg.upgradeCountAsync` on a worker, 15 s after the start, then at most once a minute (`sdk/lazycount.js`) |

## A session start on a cold, busy disk (0.8.10, QA of ws229)

The first session after an upgrade, on a test VM whose host was overloaded, spent 17 s of the main thread in
uninterruptible disk waits (`portal.set`, `layout tree`, two watchdog stops of the JavaScript). Reproduced headless with
`server/tests/coldstart_slowdisk.sh` (sudo): a fresh ext4 image on a loop device (mounted again before each run, so nothing on it is cached) holding the
LordOS tree, the session's home and copies of `/usr/share/{fonts,themes,applications,icons}` (bind-mounted in a private
mount namespace), the session in a cgroup with `io.max` `riops=40 rbps=4194304 wiops=40 wbps=4194304` on that loop
device. What the main thread waited for, and what does it now:

| What | Read on the main thread | Now |
|---|---|---|
| `lord.locale.languages` | every language's `meta.json` | read first by `startwarm.c`'s thread |
| `lord.apps.linux` | every `.desktop` file and the icon it names | read first by `startwarm.c`'s thread |
| The first text Inter lacks (`layout tree`) | the font catalog: a few pages of each of 339 font files | `fonts.c`: a per-folder cache (files only `stat()`ed), and the first catalog built on its own thread; layout doesn't wait for it |
| `portal.set` | the GTK themes in `/usr/share/themes` | read first by `startwarm.c`'s thread |
| Log out (`settings.save`, durable) | `fsync` of `settings.json` on the click | queued on bgsave's worker; `main.c` waits for it before the session ends |

Two runs each (stalls over 100 ms in the first 40 s; the stall detector's lines):

| Build | Total | Longest | Watchdog stops |
|---|---|---|---|
| Before | 22.1–22.2 s | `layout tree` 12.6–12.7 s, `locale.languages` 5.7 s, `apps.linux` 3.1 s | 1 (main loop away 13.5 s) |
| After, first session (no catalog cache yet) | 2.6–3.2 s | `apps.linux` 1.4–1.6 s; the catalog arrives at 18.7 s and the text is laid out again | 0 |
| After, the sessions that follow | 1.3–1.4 s | the shell's first `__lordTick` 0.6 s | 0 |

The rule it follows: work whose result the session needs soon is either done on a thread and handed over (the font
catalog), or, when the main thread must keep deciding it itself, read once first by a thread that throws it away, so
the main thread finds the kernel's caches full. Never an `fsync` on the main thread for something the end of the
session already waits for.

## Backups and a slow disk (since 0.8.10.5)

The maintainer's desktop stood still for 15.8 s and 27.7 s right after signing in: `stall: 27660.2 ms call backup.status`,
the first call of the session. Backups go to a mechanical disk with 39 snapshots of about 587,000 hard-linked files, and
other programs were reading it. Two things together:

- the backup thread held its mutex while it read that disk (`encryption.json`, then the list of snapshots, one `lstat`
  each), at nice 19 and with idle I/O, so everybody else's reads went first; `backup_status_json`, on the main thread,
  waited for the mutex: a priority inversion on the thread that draws the desktop;
- `backup_status_json` itself called `stat` and `statvfs` on the destination, and so did the list, a folder's listing, a
  new destination and a restore's target: a sleeping disk or a dead mount holds those as long as it likes.

`sdk/backup.js` asks for the status while the theme loads, so with a destination chosen it could happen at any sign-in
since the first release (0.8.0). Now nothing of Backups reads a disk on the main thread and the mutex is never held across
one (docs/SYSTEM.md, "Scheduling, priority and battery"); until the disk answers, Backups says "Checking the disk…".

A whole headless session on a disk that takes 4 s for every read and write (dm-delay, nothing of it cached;
`tests/backup_slowdisk_vm.sh` in a virtual machine), while a client keeps asking lord-server's main thread for something that
needs no disk. The slowest answer is how long the desktop stood still:

| | Before | After |
|---|---|---|
| Sign-in: the first answer after lord-server starts | 16.7 s | 1.0 s (the session starting) |
| Sign-in, the seconds after it | 23 ms | 15 ms |
| A backup | 1.4 s | 0.29 s |
| A restore | 20.4 s | 0.12 s |
| A disk that never answers | still stopped after 4 minutes | 85 ms |
| The disk pulled out | not reached | 17 ms |

Each answer includes starting the client's process, on a computer that was busy with other work (load 22 to 26 on 20 threads); the
stall detector logged nothing over 100 ms in the runs after the change.

The rule it leaves: **a mutex the main thread takes guards memory, and nobody holds it while waiting** for a disk, a bus, the
network or the log. A lowest-priority thread makes it worse: whoever it keeps waiting inherits its place in the queue.
`tests/backup_disk_test.c` checks that rule on every call instead of measuring time, and can be copied for another module.

## A share that doesn't answer (since 0.8.10.6)

A path on another computer (an SMB or NFS share, a folder of Connect to Server, a Cloud account) can hold whoever touches it for as long as
that computer stays silent: the kernel's own SMB and NFS clients for many seconds, though they are mounted soft, and a FUSE mount whose program
is stuck for ever. GitHub #698 was that: Files draws the last listing of a share at once, for each picture in it lord-server looked at the
path (`realpath`, to refuse Android's private icons, `media/droidicon.c`), and with the other computer asleep the whole desktop waited there. In a
headless session with a share that sleeps for 10 s (`tests/files_deadshare.sh`) the desktop stood still 10,643 ms.

So the main thread doesn't touch such a path by itself (what is left: "What remains"). `server/src/fsops.c` has the calls that do (`fsfar_*`):

- **Which paths are far is known without asking.** The mount table (`/proc/self/mountinfo`, read again only when the kernel says that it
  changed) and the links on the way, followed by hand and stopping before the first name on a far mount (`fsfar_mount`).
- **What touches one runs on a thread of its own** (`fsfar_call`; `fsfar_stat`, `fsfar_open`, `fsfar_realpath`, `fsfar_pread` and the others).
  The main thread waits 400 ms for it at the most, one of `fsasync.c`'s workers for as long as the server lives. On this computer's own disks nothing
  changes: the call is made in place.
- **A mount that doesn't answer is remembered.** A call that lasts 1.5 s has the server asked; with no answer in 4 s the mount is down:
  everybody who waited is let go, and whoever asks for something on it is refused at once (`share.notResponding`), with no thread made. It is
  asked again every 3 s at most, when somebody wants something, so it comes back by itself.
- **What was given up on changes nothing later.** The thread left behind goes on when the other computer wakes up. Right before it
  creates, empties, replaces, renames or deletes something it looks whether somebody still waits (`fsfar_given_up`), and a file is emptied last,
  once it is open, never by opening it. What the server had already been asked for can't be called back.
- **No answer is never a yes.** A check of a path (is it protected, is it in a shared folder, does it exist) that gets no answer refuses. Only
  "there is nothing by that name" (`fsfar_nothing_there`) lets a path go on as it was given.
- **Whose press it was is decided before the wait.** An answer that comes later comes outside its event: `lord.hands.injecting()` is
  false then, whoever pressed. A question moved off the event reads it first and carries it to the end (`sdk/filepicker.jsx` `save`), an
  unknown counts as an AI agent's, and an agent's press is answered inside its event (400 ms at the most), so that every check after it still
  sees whose it is (`tests/hands_filepicker_scene.mjs`).
- **The Passwords vaults** are looked at in the same way: a place on another disk by a thread, 400 ms for all of them on the main thread. What was
  known of a place goes on counting, and of one never seen there everything on its disk is refused until it answers.
- **Ending the session** doesn't wait for them (`fsfar_end`). A process with a thread inside a FUSE request can't end, not even killed, so for a
  mount of the person's own the request is aborted first.

Files says "Trying to reach…" after a moment, with Cancel, and then that it can't be reached, with Try Again; it asks again every 5 s while that is
on the screen. The Open and Save dialogs say the same.

New code: a path that a person gives, or that comes from a listing, goes through `fsfar_*` or an Async call. Tests: `build/fsfar-test` and
the others of `tests/fsfar.sh`, on a FUSE file system that goes to sleep (`tests/stuckfs.c`, in a namespace of its own), and
`tests/files_deadshare.sh`, the steps of the report in a headless session.

## Saving on a slow disk (since 0.8.10.5)

`lord.fs.write` and the other changes an app asks for (a new folder, a rename, the Trash) ran on the main thread. On a stick that a big copy
is filling, the kernel makes whoever writes wait for the disk's turn, so the desktop waited too. Measured in a virtual machine
with `tests/fs_slowdisk_vm.sh`: a removable disk held to 14 MB/s for writing and 35 MB/s for reading, a 900 MB file being copied to it, each
call made for 12 s, and a 20 ms timer that says how long the main thread was away. Longest pause:

| | exFAT, before | exFAT, after | ext4, before | ext4, after |
|---|---|---|---|---|
| Saving a small file | 3578 ms | 19 ms | 3904 ms | 2 ms |
| A new folder | 2 ms | 17 ms | 1183 ms | 2 ms |
| A rename | 4 ms | 2 ms | 3557 ms | 3 ms |
| To the Trash | 2 ms | 2 ms | 5851 ms | 4 ms |
| `stat`, a listing of a small folder | 4, 39 ms | (their Async forms) 4, 3 ms | 6, 14 ms | 2, 2 ms |

The copy there is another program's (`OUTSIDE=1`). "Before" is the worst of a run with the disk's data in memory and one that drops
it every 0.2 s (`COLD=1`); "after" is the same on ext4, and one run with it in memory on exFAT. LordOS's own copy keeps close behind a disk that can be taken out, and
with it a save held the desktop 3 ms; on a disk that doesn't say it is removable, 7226 ms. (The new build on such a disk, another program copying, 40 s each: `write` 4186 ms,
`writeAsync` 20 ms.) Emptying a 900 MB file from the Trash held it
4372 ms, a small file read with nothing in memory 3079 ms once.

These run on `fsasync.c`'s workers now, with what `lord.fs.write` gave kept (docs/FILES.md, "Saving"). The disk isn't faster: the save itself
took up to 18 s on exFAT and 23 s on ext4, and "saved" is said then.

**The file that a helper then fills** (an edited picture, a recording, a PDF, an archive, a mail or Passwords export) is made on the workers too:
the same virtual machine and disk, another program copying, each call made for 20 s. Longest pause:

| | exFAT, before | exFAT, after | ext4, before | ext4, after |
|---|---|---|---|---|
| A picture exported (`media.edit`) | 18 ms | 39 ms | 4463 ms | 38 ms |
| A PDF saved (`blobSave`: its `fsync` too) | 15093 ms | 42 ms | 13945 ms | 36 ms |
| An archive made (`arcCreate`) | 30 ms | 45 ms | 5540 ms | 41 ms |
| A small file read | 3 ms | 41 ms | 1065 ms | 36 ms |
| A picture opened (`media.image`) | 33 ms | 32 ms | 33 ms | 34 ms |

"Before" is the build without this change; ext4 is the worst of a run with the disk's data in memory and one with `COLD=1`, exFAT one run in
memory. Pauses of 20 to 45 ms are in every row of the new build's runs, whatever the call, and come from the machine: with nothing to do, three runs of 30 s
of each build in turn gave 1 to 3 ms as the usual longest delay, the same for both (single ones up to 56 ms before and 584 ms after, on a busy computer). The export
itself takes as long as the disk: a PDF of a few KB, up to 13 s.

What stays on the main thread, on purpose: an app's own small files in the home folder; an isolated app's `lord.fs` (its private folder in the
home folder, 1 MB at most, through the broker, which answers in order); small text files read in the home folder (`lord.fs.read`,
above; what the Text Editor, Photos and Files' preview open is read with `fs.readAsync`, `media.imageAsync` and `media.playAsync`); `lord.fs.write` itself, for themes and code that needs the answer at once.

## What remains

- (0.8.10.6) On another computer that stops answering, the main thread would still wait for a machine whose library folder is there
  (`js_vm.c` reads its files directly), and for the copy that is kept of a LordOS package installed from there, if it stops answering between the two.
- Creating or opening a file still happens on the main thread in a few places: the portal's screenshots (`ui/portalshot.c`, in Pictures) and a
  machine's recording (`js_vm.c`), both in the home folder; what an isolated app saves through a file it picked (`brokersrv_open_picked`: Mail
  and Passwords when they run isolated); the folder an archive is extracted to; and opening a file with the Player, a thumbnail, a poster or
  Spotlight's preview.
- Opening the Store builds its first page (about 1000 nodes) in one run of about 200 ms.
- The first `media.hwDecode` of a boot (~65 ms, once, at the session's start; "Other apps" above; 305 ms on the
  maintainer's PC, in three sign-ins of December 2026).
- (0.8.10.5) QuickJS's garbage collection of the whole heap stops the main thread: in a session with a heap of 117 MB it is the
  likely cause of the lines with no JavaScript stack (994 of the 6,394 JavaScript lines of eight hours, 116 ms each in the median); not measured apart yet.
- (0.8.10.5) The Store reads the Android apps' catalog in one run once per session: 110 to 280 ms in `lord.android.store.catalog`
  and about 700 ms of `adaptRow` over some thousands of rows (`sdk/androidstore.js`).
- Components that read `settings.get()` while rendering and rely on a parent's re-render to see a change keep
  `useSettings()` (every change); moving them to selectors is done one component at a time.
