# Running ARM apps in LordOS's Android: a lab with Digitalis

Status 2026-12-24: **lab finished.** Nothing here ships, and nothing was added to the Android image or to LordOS's code.

The question: can LordOS use **Digitalis**, an open translator that runs ARM64 Android apps on PCs, in its own
Android 17 image? It is built on Google's open-source **Berberis**.

**The answer: technically yes, but not yet for people.**

- **First, a doubt the maintainer has to decide on:** the author looked at Google's closed translator (section 1).
- LordOS's released Android 17 image (b26) boots with it, in the normal closed container and with no new permission on the PC.
- Apps that have no version for our Android today opened, among them a 3D shooter we could play and a PDF reader. No app crashed.
- **Firefox hangs** (its native version doesn't).
- Processor work was mostly 2.5 to 5 times slower than native, and calls between Java and native code much slower than that.
- It would add about 7.6 % of F-Droid's apps. 32-bit ARM stays out.
- There are two security points to fix (3.2).

Each statement is one of three kinds: a **fact** was read in the source or measured, a **claim** is what the project
says about itself and we did not check, and a **guess** is ours.

## 1. The main doubt

**The author did look at Google's closed `libndk_translation`:** the README cites its symbol table and config file
names. The release notes also claim JIT coverage "parity with, and in places ahead of" it. They don't say how that was
compared. We found no text saying they disassembled it, and no copied tables that we could identify.

We did not download Google's or Intel's translator to compare: our clean-room rule forbids it (LordOS-bridge
`docs/ANDROID.md` 5.2). So "no evidence of copying" is not proof that there was none. We are not lawyers.

## 2. Origin and licence

Facts, read on 2026-12-24 (translator branch `android17` at `29380704`, prebuilt bundle at `5d66dd11`):

| Part | Licence and origin |
|---|---|
| Berberis, the base | Apache-2.0, Google, public in AOSP |
| Digitalis's ARM64 part | Apache-2.0 in the file headers; the translator repository has no `LICENSE` file at its root |
| Documentation, prebuilt recipe, website | Apache-2.0 |
| Android's own ARM64 libraries in the bundle | built from AOSP, except ICU, crypto, ssl and sqlite, which come from Google's public AOSP build server |
| Sample apps (separate repository) | mixed, with AGPL and LGPL libraries; not needed by us |

- **What is new.** Google's public Android 17 code has the ARM64 guest plumbing (registers, calls, system calls,
  loader), but no ARM64 decoder, interpreter or compiler. Digitalis adds those: 266 files and about 215,000 lines,
  of which about 136,000 are tests and test data and 68,000 are the translator core.
- **GPL.** A text search of the translator found no GPL or LGPL licence text.
- **Authors.** One person has most of the commits. Five other contributors appear on the Android 16 branch.

Doubts, besides section 1:

- The first public commit is a finished block of about 17,000 lines ("19 sessions"). Its earlier history can't be checked.
- The repository carries instructions for a Claude agent, so it was probably written with AI help. It has no
  statement about provenance.
- **Attribution.** Several plumbing files are close adaptations of Google's public RISC-V files. For example, 67 of the
  70 distinct lines of the first `kernel_api/arm64/epoll_emulation.cc` are in Google's version once the architecture's
  name is swapped. Their header names only the new author. The code is under the same licence, but a fork should put
  Google's notice back.
- On the Android 16 branch, 27 added files have no licence header.
- `arm64_decoder_encodings.txt` holds 48,032 instruction encodings taken from app and system libraries with mixed
  licences. It is test data. Anything we build leaves it out.

**Rebuilding.** The build scripts and pinned commits are public, and 67 of the bundle's 74 files are built from
source. We have not rebuilt it. LordOS's own Android 17 tree already contains Google's Berberis.

## 3. Security, by reading

### 3.1 How it enters Android

- Android has an official slot for this, the **native bridge**. The system loads `libberberis_arm64.so` when the
  property `ro.dalvik.vm.native.bridge` names it, and the ABI list must include `arm64-v8a`.
- In our image those settings can come from `/vendor/waydroid.prop`: init reads that file last, and `lord-droid`
  already writes it on every start.
- Apps with ARM libraries need nothing else. **binfmt_misc** (the kernel's table of "which program opens this kind of
  file") is only for ARM programs that are started as separate processes. It is registered only when
  `ro.enable.native.bridge.exec=1`.
- No extra device, mount or capability is asked of the host for the native bridge.

### 3.2 Findings

1. **An app's own seccomp filter is silently ignored.** When a translated app asks the kernel for a filter on itself
   with `seccomp()`, Digitalis answers "done" and installs nothing (`kernel_api/arm64/syscall_emulation.cc`; measured
   in section 5). The source says why: an ARM filter would kill the translator, and Chromium's page processes use one.
   Android's own filter for apps and our container stay in place, but such an app has one wall less and isn't told.
   Firefox (Fennec 162) loses nothing here: its native version showed only Android's filter too. We did not test
   Chromium.
2. **No memory that is writable and executable at the same address.** Generated code lives in a memory file mapped
   twice, once to write and once to run (Google's design). A process that can write the first can change the second.
   ARM code itself is never mapped as executable for the PC's processor.
3. **The translator is not a wall.** ARM code shares the process with it and can reach the same system calls as any
   native app. Containment is Android's per-app user and our container, as today.
4. **Any app can turn on tracing of another translated app (measured in parts).** The translator reads `berberis.tracing`
   when an app starts, and the name without `ro.` wins. Our container has no SELinux to refuse the change: our test app
   could set it for another app's name. With it set (by root, in our test), a listener on Android's localhost received 66 KB of the
   test app's trace, which is about the program's inner working. We did not do both steps from one hostile app.
   `berberis.flags` can be set too, but it changed nothing in apps started afterwards. A build of ours has to remove both switches.
5. **It unpacks libraries** from some APKs into the app's cache folder and loads them from there. That folder is
   writable by the app itself, not by others.
6. **Network and telemetry.** The only network call we found is that localhost trace. We found no telemetry.
7. **It presents an ARM processor** (a Cortex-A55 in `/proc/cpuinfo`, `aarch64` in `uname`), as any translator must.

### 3.3 What our container would have to allow

By reading, nothing new: `lord-droid`'s seccomp filter blocks none of the calls the translator needs for apps.
**No new exception on the host is needed**, with binfmt_misc or without it (section 5). Shipping a translator is still a new
component that opens untrusted code, so it needs the maintainer's review and an entry in `AGENTS.md`.

## 4. Does it fit the released image (b26)?

- **Yes as a modified copy, not as loose files.** The system image has 7 MB and 101 file entries free, and the bundle
  is 22 MB. The copy has to be enlarged first.
- **The versions match on paper.** Every system library the bundle links to exists in b26, and every function it
  imports was found there.
- The packaged `lord-droid` mounts the image without checking a signature, so a test copy can be used in a VM.
- b26 is a release image: a product would carry the translator inside a newly signed image, built from source.

## 5. Trying it

In a throw-away VM: Debian 13, kernel 6.12.122, LordOS's packages from the public APT (`lordos-android-image`
17.0+b26, `lordos-bridge-android` 0.0.4), 4 virtual processors, 2.6 to 3 GB of memory plus swap, no
graphics card and no sound card. The system image was copied, enlarged by 300 MB, and given the project's prebuilt
Android 17 bundle and five property lines. Apart from the property file, no file of ours was replaced. The project's binaries ran only in that VM.

Also installed in that VM: Debian's `linux-image-amd64` (its cloud kernel has no binder module), `weston` as a test screen,
`pipewire`, `wireplumber`, `passt`, `e2fsprogs` and `bc`.

Facts:

- b26 boots with Digitalis in LordOS's normal unprivileged container, with the released `lord-droid` unchanged.
  A first boot took 138.6 s with it and 136.4 s without (one boot each, on a busy host).
- **binfmt_misc is not needed for apps.** The bridge loaded without it, and Android announces `x86_64,arm64-v8a`. What
  fails without it is an ARM helper program that an app starts as a separate process.
- **Turned on, binfmt_misc stays inside Android.** On kernel 6.12 the container gets its own private table: the two ARM entries
  appeared there, the app's helper ran, and the VM's own table did not change. So helpers need no exception on the host either.
- Our own ARM64 command-line program ran through Digitalis's program runner. It passed the checks of threads, locks, atomics,
  thread variables, C++ exceptions, crashes caught by the program, an undefined instruction, code rewritten while
  running, and the refusal to jump into data.
- **The seccomp problem of 3.2 is real:** the ARM64 program was told its filter was set, and the filter did not apply. The
  same program built for x86_64 was filtered correctly.

## 6. Measurements

### 6.1 Our own test app, the same code for both processors

Two sets on 2026-12-24, in the order native, translated, translated, native. The memory guard cut the last native run of the first
set, so there are 3 native runs and 4 translated ones. Each time is the best of three passes inside the app. The PC's
processor was a Xeon Silver 4108. The host's load was about 3 to 6 in the first set (64 to 91 % idle) and about 2.5 to 4 in the second (idle time not recorded). The second set ran
with binfmt_misc on and after our security test had changed the debug switches; a later check showed that this doesn't change the speed.
Every whole-number result was identical on both sides.

| Work | Native, range | Translated, range | Times slower (medians) |
|---|---|---|---|
| Copying memory | 205-214 ms | 201-309 ms | 1.0 |
| Mandelbrot (floating point) | 100-104 ms | 228-264 ms | 2.5 |
| Virtual calls | 529-562 ms | 1147-1700 ms | 2.6 |
| Sorting | 143-153 ms | 393-576 ms | 2.9 |
| Hashing | 130-134 ms | 409-481 ms | 3.4 |
| Maths library | 93-99 ms | 296-458 ms | 3.8 |
| Matrices (vector instructions) | 29-35 ms | 159-183 ms | 5.3 |
| Native code calling Java, 300,000 times | 27-68 ms | 412-516 ms | 9 |
| **Java calling native code, 5 million times** | 358-596 ms | 24.5-29.7 s | **58** |
| App start (second and third) | 0.7-1.4 s | 1.1-1.5 s, once 4.8 s | about 1.2 |
| Memory of the app (PSS) | 121-125 MB | 151-154 MB | about +29 MB |

- **One Java-to-native call costs about 5 microseconds** instead of about 0.1. Apps that make many tiny calls will feel it.
- **Four threads:** 2.1 times slower in the first set, about 3 in the second. The numbers varied too much to give one figure.
- **OpenGL ES** through the software renderer: the same speed on both sides (2.6-2.9 s against 3.1 s; 6.5-6.6 s against 7.7-7.8 s).
- **Sound** (AAudio): in the first set, 3 s played with no gaps on both sides. In the second it failed **on both sides**, with
  Android's own sound service busy at 41 % of a core. That is not the translator; we did not look into it.
- Threads, locks, atomics, exceptions in both directions between Java and native code, caught crashes and rewritten code
  all passed. The only failure of the translator is the seccomp filter of 3.2.

### 6.2 Free apps from F-Droid

2026-12-24. Every app was installed as ARM64, and translated code was seen in its process. "Start" is Android's own
`TotalTime` for the second and third starts, with the host's load between 3 and 14, so it is rough.

| App | Translated ARM64 | Start, translated | Start, native | Memory, translated / native |
|---|---|---|---|---|
| Freedoom 0.4.3 (ARM only) | **works:** a level was played, it turned and fired | 2.9, 3.0 s | no build | 108 MB (its launcher) |
| MuPDF 1.28.5a (no x86_64 build) | **works:** opened our PDF | not measured | no build | 126 MB |
| SuperTuxKart 1.4 | draws its menu, identical to the native picture; no race run | 1.5, 1.4 s | 1.4, 1.3 s | 450 / 354 MB |
| Shattered Pixel Dungeon 4.0.4 | draws its title and hero screen, like the native one | 1.2, 1.4 s | 1.3, 1.3 s | 177 / 155 MB |
| Ball2Box 4.1.9 (Godot, ARM only) | draws the game; not played | 3.6, 3.2 s | no build | 457 MB |
| TIC-80 1.0 | draws its console | 1.9, 1.9 s | 1.3, 1.6 s | 133 / 94 MB |
| Wesnoth 1.19.29 (ARM only) | opens; only "Tap to Start" seen | 1.3, 1.4 s | no build | 97 MB |
| FinalBenchmark 2 0.5.1 | opens; only its welcome seen, benchmark not run | 2.2, 2.2 s | 1.9, 1.9 s | 153 / 151 MB |
| VLC 3.7.2 | opens; a video gave a black picture, **and natively too**: no conclusion | 1.2, 1.5 s | 0.9, 0.9 s | 197 / 159 MB |
| Luanti 5.18.1 | empty screen, **and natively too**: no conclusion | 1.6, 1.6 s | 1.5, 1.4 s | 83 / 70 MB |
| **Fennec (Firefox) 162** | **fails:** the welcome card appears, but the browser engine never gets ready | 3.0, 3.2 s (first starts) | 2.2, 1.7 s (first starts) | 309 / 281 MB |

No app crashed. **Firefox** was tried three times, the last one on a clean boot. Each time its engine began to start and then used one
full core without getting ready (up to five minutes), while the native version was ready within the first minute. We never saw a web
page on either side: we did not get past the welcome card. We did not find the cause. The project says Firefox works, on
its own emulator image; we ran its bundle of 2026-11-23, and its source has changed since.

**The project's own claims** (Android Emulator, not our container, not checked by us): translated code is 1.3 to 6.4
times slower than native in its benchmarks, and Geekbench 6 gives 18 % of native on one core. It lists commercial
games as working, Subway Surfers among them.

## 7. 32-bit ARM, and how much a translator would add

Digitalis is ARM64 only (fact, from its own design and file list). LordOS's Android is 64-bit only too.

F-Droid's index of 2026-12-23, 5,169 apps, newest version of each:

| Kind of app | Apps |
|---|---|
| No processor-specific code: run today | 2,096 |
| Have an x86_64 build: run today | 2,663 |
| **ARM64 but no x86_64: what this would add** | **392 (7.6 %)** |
| 32-bit ARM only: still left out | 13 |
| 32-bit ARM and 32-bit x86 only: still left out | 4 |
| Not Android processor types | 1 |

20 of the 392 have an older version in the index that would run today, 17 of them with an x86_64 build, so the count
is 372 if any version is accepted. F-Droid says nothing about commercial games, where ARM-only is far more common (guess).

## 8. The free alternatives

Read, not run. Speeds are not compared, because we measured only Digitalis.

| Option | Licence | What it gives | What is missing for Android |
|---|---|---|---|
| **Digitalis** | Apache-2.0 | the translator and the bridge to Android's libraries (graphics, sound, JNI, camera) | 32-bit ARM, and the fixes of section 9 |
| **Berberis**, Google's public code | Apache-2.0 | the same frame, already in our Android 17 tree | an ARM64 decoder, interpreter and compiler |
| **Dynarmic** | 0BSD | an ARM processor as a library, 32 and 64 bits | everything about Android: system calls, loader, JNI, graphics, sound, signals |
| **QEMU, user mode** | GPL-2.0 for the program | runs whole ARM programs, correct and well known | apps load ARM libraries inside Android's own x86_64 process, which QEMU doesn't do |
| **box64, FEX-Emu** | MIT | mature designs to learn from | they translate the other way (PC programs on ARM) |
| **Our own from zero** | ours | full control and a clean origin | everything (LordOS-bridge `docs/ANDROID.md` 5.2) |

### If a piece raises a legal doubt, can we write it ourselves?

Yes, piece by piece. The base and the slot in Android are Google's public code, so only Digitalis's own parts are in question:

| Piece | Lines, about | How hard to replace |
|---|---|---|
| Licence headers, debug switches, the 48,032 encodings | few | easy: restore, remove, make our own list from the ARM manual |
| Bridges to Android's libraries | 4,000 | medium: Google's RISC-V ones are public and show how |
| System calls, loader, signals | 6,700 | medium: Google published ARM64 versions for Android 17 |
| Decoder, interpreter and compiler | 68,000 | **hard: this is the heart, and the part doubt 1 is about** |

To replace the heart cleanly, whoever writes it must work from ARM's public manual and Google's public RISC-V
translator, without reading Digitalis's version. The agent that did this lab has read parts of it and should not write that piece.

## 9. Recommendation

**Keep it as the first candidate, as our own fork built from source, but don't put it in the image yet.** It is the
only free option we found that already joins an ARM64 translator to Android 17, and it ran in our container without
weakening it. Three things decide whether it goes on:

1. The maintainer accepts doubt 1, with a lawyer's opinion if it matters to them.
2. Firefox's hang is found and fixed, or shown to be fixed in their newer source.
3. A security review of the fork passes.

If 1 fails, drop Digitalis and use Google's Berberis with a heart of our own. Contributing fixes to the project is worth
doing later. It means public contact, so it is the maintainer's decision.

**What the fork must change:** remove the debug switches, restore Google's notices, leave out the
48,032 encodings, tell the person when an app's own filter can't work, and pin every version.

### Work left, in agent hours

These are guesses. The basis is what is known: a full Android build takes 2 to 4 h, an incremental one 10 to 40 min, and the
same plan's stage for downloaded translators was estimated at 25 h.

| Work | Hours |
|---|---|
| Fork, notices, build inside our Android 17 tree | 8-14 |
| Remove the debug switches, the filter notice, tests | 4-8 |
| Find Firefox's hang | 4-20, the least certain |
| Security review of the fork | 6-10 |
| 30 to 40 F-Droid apps, with and without a graphics card | 10-16 |
| Store labels ("needs ARM translation"), on/off setting, documents | 8-12 |
| **Total** | **40-80** |

Afterwards, each new Android version needs the fork moved and tested again (guess: 8-20 h a year, plus fixes). Writing
the heart ourselves is several hundred hours (a weak guess: this project needed more than 700 commits over nine months).

### What the maintainer would have to approve

In plain words:

1. **Using code by one independent author**, who says they looked at how Google's closed version is put together. We found
   nothing copied, but nobody can promise it.
2. **Keeping a copy of our own.** If the author stops, we look after it.
3. **A new piece inside Android that runs programs made for phones.** It stays inside the same closed box as today. The PC
   itself gives no new permission, so no exception is needed there. The rule book (`AGENTS.md`) would still get an entry.
4. **That some apps lose one of their own protections** (the filter of 3.2), or that we block or mark those apps.
5. **Off or on by default.** We suggest off, with a button that says some apps will be slower or won't open.

## 10. Commercial games worth trying, by the maintainer

We downloaded none. The project says some work; we checked none. In this order:

1. Simple 2D or 3D games made with Unity, such as endless runners and puzzles (Subway Surfers is this kind).
2. Games with their own engine, such as Angry Birds or Cut the Rope. Old versions may be 32-bit only and won't open.
3. Heavy 3D games: only with the graphics card working in Android.

Expect trouble with games that need Google Play services, that check for an emulator, or that use anti-cheat. A translator doesn't solve those.

## 11. What was not tried

- Building from source: it must not run on the maintainer's PC, and the test host had no memory for it.
- The newest source (2026-12-21): we ran the published bundle of 2026-11-23.
- A real graphics card, Vulkan games, a real sound card, the camera, and real hardware. Everything ran in a VM with software graphics.
- LordOS's own windows: Android drew on a test screen, not in a LordOS session.
- Chromium, apps with anti-cheat, and any commercial app.
- Long use: no app ran for more than about five minutes.
- Comparing speed with Dynarmic, QEMU or the closed translators.
