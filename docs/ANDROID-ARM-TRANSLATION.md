# Running ARM apps in LordOS's Android: a lab with Digitalis

Status 2026-12-24: **lab, in progress.** Nothing here ships, and nothing was added to the Android image or to
LordOS's code. Sections 5 and 6 (running it, measuring it) wait for free memory on the test host.

The question: can LordOS use **Digitalis**, an open translator that runs ARM64 Android apps on PCs, in its own
Android 17 image? It is built on Google's open-source **Berberis**.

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

1. **A browser's own sandbox stops working, silently.** When a translated app asks the kernel for a seccomp filter on
   itself with `seccomp()`, Digitalis answers "done" and installs nothing (`kernel_api/arm64/syscall_emulation.cc`).
   The source explains why: an ARM filter would kill the translator. Chromium and Firefox protect their page processes
   this way. Android's own filter for apps and our container stay in place, but a hostile page has one wall less.
2. **No memory that is writable and executable at the same address.** Generated code lives in a memory file mapped
   twice, once to write and once to run (Google's design). A process that can write the first can change the second.
   ARM code itself is never mapped as executable for the PC's processor.
3. **The translator is not a wall.** ARM code shares the process with it and can reach the same system calls as any
   native app. Containment is Android's per-app user and our container, as today.
4. **Debug switches.** The translator reads `berberis.tracing` and `berberis.flags`, and the names without `ro.` win.
   Tracing can write to a file of the app or to a port on localhost. Our container has no SELinux, so whether an app
   can set these for another app has to be tested.
5. **It unpacks libraries** from some APKs into the app's cache folder and loads them from there. That folder is
   writable by the app itself, not by others.
6. **Network and telemetry.** The only network call we found is that localhost trace. We found no telemetry.
7. **It presents an ARM processor** (a Cortex-A55 in `/proc/cpuinfo`, `aarch64` in `uname`), as any translator must.

### 3.3 What our container would have to allow

By reading, nothing new: `lord-droid`'s seccomp filter blocks none of the calls the translator needs for apps.
**A new exception on the host is not needed if binfmt_misc is left out.** Shipping a translator is still a new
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
17.0+b26, `lordos-bridge-android` 0.0.4), 4 virtual processors capped at 2 cores, 2.6 GB of memory plus swap, no
graphics card and no sound card. The system image was copied, enlarged by 300 MB, and given the project's prebuilt
Android 17 bundle and four properties. No file of ours was replaced. The project's binaries ran only in that VM.

Facts so far:

- b26 boots with Digitalis in LordOS's normal unprivileged container, with the released `lord-droid` unchanged.
  First boot took 138.6 s with it and 136.4 s without (one boot each, busy host).
- **binfmt_misc was not used.** The bridge loaded without it, and Android announces `x86_64,arm64-v8a`.
- Our own ARM64 command-line program ran through Digitalis's program runner. It passed the checks of threads, locks, atomics,
  thread variables, C++ exceptions, crashes caught by the program, an undefined instruction, code rewritten while
  running, and the refusal to jump into data.
- **The seccomp problem of 3.2 is real:** the ARM64 program was told its filter was set, and the filter did not apply. The
  same program built for x86_64 was filtered correctly.

## 6. Measurements

Not finished. The runs of apps, start times and speed wait for the test host to have memory free. The first timings
of our program were taken on a busy host and are not reported.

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
