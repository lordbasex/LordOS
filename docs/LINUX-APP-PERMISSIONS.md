# Permissions for Linux programs: screen, microphone and camera

Status: **approved by the maintainer on 2026-12-29 for 0.8.10.6 (in development). The screen's part (stages 1 and 2) is built and was tried in a
virtual machine; the microphone's and the camera's aren't built yet** (the binding text is AGENTS.md's, under the ScreenCast portal's *Consent*). Written against `main` at `aa9d41d7f`;
file and line numbers are that commit's. Three kinds of statement are kept apart: what the code does today, what was
*measured* (with where), and what is *proposed*. "Not tried" means not tried.

The wish: a program such as Google Chrome is asked about **once** ("Allow Google Chrome to share your screen?"), and from
then on the person only chooses what to show, as on a Mac. The same for the microphone and the camera.

## In short

1. **The screen can work like that now.** Every request already passes through LordOS and waits for an answer. Proposed: one
   first question, yes or no, with no list and no picture; then one chooser per share, with one click.
2. **The microphone can, after one more piece** (PipeWire clients that start without permissions, `FIREWALL.md`).
3. **The camera can be refused, but not kept waiting.** Linux gives no way we found to hold a program's `open()` of a camera
   while the person thinks. The first try fails, the question appears, and the person turns the camera on again.
4. **The permission is a courtesy between honest programs, not a wall.** Any program of the same person can run the real
   Chrome and drive it. What protects the screen is the chooser and the indicator, so the first question must not replace them.
5. "Allow the whole screen without asking" (macOS's way) exists, **off**, and only the person turns it on, in Privacy. It works with
   one display and only for a program LordOS started itself (2.3). It saves one click and gives away part of that protection.

## 1. What exists today

### 1.1 The pieces

| Piece | Where | What it does |
|---|---|---|
| Saved decisions | `server/src/sec/perms.h:13-37`, `perms.c` | 15 permissions, each *ask*, *allow* or *deny* per app, in `~/.config/lordos/permisos.json`; no app can write it (`fsops_protected`, `server/src/fsops.c:557`) |
| Settings → Privacy | `apps/settings/Privacy.jsx` | lists them. Some rows already list Linux programs (`BY_IDENTITY`) |
| Restrictions | `server/src/fw/rules.h:54-67`, `sec/restrict.c` | per app switches that only take away: internet, LAN, all network, incoming, camera, microphone, screen, USB, Bluetooth, files, notifications, clipboard |
| Camera and microphone of Linux programs | `server/src/netperm/` (kernel, cgroup), `sec/pwguard.c` (PipeWire) | the kernel refuses `open()` of a camera or an ALSA capture device to a restricted app; the guard hides PipeWire's microphones and cameras from it and closes its capture streams |
| Files of Linux programs | `server/src/apps.c:1870` | a restricted app is started in a view without the home folder, with Landlock |
| Screen | `server/src/ui/portal.c:1753-1790`, `cast/castsm.c`, `sdk/screencast.jsx` | the ScreenCast portal: LordOS draws the chooser; no Wayland protocol gives out pixels or the list of windows |
| "In use" | `sdk/capturestatus.jsx`, `hw/camuse.c`, `sec/pwguard.c` | the green item by the clock, with Stop |
| Web apps | `server/src/web/webreg.h:43`, `webreg.c:226`, `webengine.c:402-486` | notifications, camera, microphone, screen: *ask*; location: *deny* |
| Portals served | `ui/portal.c` | Settings, FileChooser, OpenURI, Inhibit, GlobalShortcuts, ScreenCast, Screenshot, Notification; Flatpak's Spawn. **No Camera, no Location, no RemoteDesktop** |

### 1.2 Who is asked, today

*asks* = LordOS asks and remembers. *each time* = LordOS asks every time. *open* = works without asking, and there is a switch
to block it. *—* = the program can't have it at all.

| | LordOS's own apps | `.lpk` apps | Web apps | Flatpak | Linux programs |
|---|---|---|---|---|---|
| Screen | asks (Screenshots starts allowed) | asks; no capture API yet | asks | each time; can be blocked | each time; can be blocked |
| Camera | asks | asks | asks | open if its manifest has devices; can be blocked | **open**; can be blocked |
| Microphone | asks | asks | asks | open if its manifest has sound; can be blocked | **open**; can be blocked |
| Files | the person's own apps | only what the person picks | only what the person picks | what its manifest says, inside a home folder it can't write; picks | **open: the whole home folder**; can be blocked whole |
| Shortcuts, away from the computer, VR | asks | — | — | asks | asks |

The Flatpak column is read from the code and from `FLATPAK.md`; not every refusal was tried with a real app for this document.

### 1.3 Why Chrome asks more than once

*Measured*, in a VM with 0.8.10.5, LordOS's own launcher, two monitors and Google Chrome 159, and with a **real Google Meet
call** on a real computer:

- Chrome opens one portal session to show the picture in its own dialog. On *Share* it closes it and opens another, 34 to 48 ms
  later. 0.8.10.5 gave a token to repeat the choice only to programs it could name; Chrome leaves the scope LordOS starts it in,
  so it had none and the chooser came up again: **2 choosers**.
- Each tab of Chrome's dialog (*Window*, *Entire Screen*) opens its own session when the person looks at it. Going through
  *Window* first makes **3**.

The fix (`fix/screencast-asks-once`) gives every program a token for the same connection, once, for 30 s from the choice and at
most 5 s after it closes that session. *Measured* in the same VM: **1**, and **2** when passing by *Window* (two different things
really chosen). This design is about the rest: the wording, the first question, and the detour by *Window*.

## 2. Who is the program?

### 2.1 The three names LordOS has

| Name | How it is known | Chrome |
|---|---|---|
| `desktop:<id>` | the root-owned scope the launcher started it in (`sec/appid.c`) | lost: Chrome asks the user's systemd to move it to `app-com.google.Chrome-<pid>.scope` (*measured*: all its processes) |
| name by descent | `appid_of_lineage` | right, but only for showing: `AGENTS.md` forbids deciding with it |
| the program's file | `/proc/<pid>/exe` | `/opt/google/chrome/chrome` |

**For the screen, the third isn't enough**, for two reasons:

- a path isn't always a program: one yes to `/usr/bin/python3.13` would be for every Python program, a file in the home folder can be
  replaced by any program, and a program updated while it runs has no file any more;
- it names a file, not who started it nor with which options (2.2).

### 2.2 What a hostile program can do

Said plainly: a program that already runs as the person **can pass for Chrome**.

- It can start the real `/opt/google/chrome/chrome` with its own profile, its own extension or a debugging pipe, and ask through
  it. The file is the true one, so the identity is true, and the will behind it isn't the person's.
- It can load its own code into it (`LD_PRELOAD`), or change Chrome's profile, or Chrome's shortcut in the person's menu.
- `kernel.yama.ptrace_scope = 1` (LordOS sets it) stops it from entering a Chrome that is already running. It doesn't stop the rest.

It is the same on macOS without its app signatures and protected folders, and Linux has neither. So:

- the first question is worth something against **programs that ask openly**: a program one didn't expect, a site that insists;
- it is worth nothing against a program made to deceive. Against that one, what helps is that **the person chooses what is seen,
  each time**, that nobody can press for them, and that the indicator can't be hidden;
- for a program LordOS started itself, 2.3 closes most of these ways.

This is why "allowed" must never mean "sees the screen when it likes".

### 2.3 The identity for the screen: the process LordOS started

lord-server starts every program opened from the Dock, the launcher or a link. It keeps a **pidfd** of that very process with its app id.
A request is that app's only if the bus's own pidfd of the connection (`GetConnectionCredentials`, `ProcessFD`) names the same process,
still alive before and after the check. The same goes for a scope, a Flatpak's too: it is read by the process's number, so it counts only while the
pidfd still names that number.

- Leaving the scope doesn't matter: the process is the same. Chrome's start script becomes Chrome with `exec`, in the same process
  (read in the script, and confirmed in the VM).
- The process is LordOS's own from its first moment. `ptrace_scope = 1` keeps the others out after.
- An update while it runs changes nothing.
- It says who the program is, not that nobody prepared it before (the table below).

**Conditions**, all of them:

- the entry is the system's (`/usr/share/applications`), not one in the home folder, which today wins over it;
- what it starts, by its resolved path, belongs to root, in folders only root can write. An entry that starts through `env`, a shell
  (`sh -c`), `flatpak`, `pkexec` or `xdg-open` isn't recognised;
- if that is a script, only a **plain shell script**: its first line names `sh`, `dash` or `bash` by a path of root's, with no option but `-e`, `-u` and `-x`. Google
  Chrome's (`#!/bin/bash`) and Debian's Chromium's (`#!/bin/sh`) are. One that goes by `env`, or of another interpreter (Python, Perl, Node), isn't recognised;
- the environment of the launch has no variable that loads code or changes what is run: `LD_*`, `GCONV_PATH`, `LOCPATH`, `GLIBC_TUNABLES`, `SHELLOPTS`, `BASH_ENV`, `ENV`,
  `GTK_MODULES`, `GTK_PATH`, `GTK_EXE_PREFIX`, `GIO_EXTRA_MODULES`, `GIO_MODULE_DIR`, `GI_TYPELIB_PATH`, `NODE_*`, `ELECTRON_*`, `CHROME_*`, `CHROMIUM_*`, `PYTHON*`,
  `PERL*`, `VK_*`, `LIBVA_DRIVER*`, `SPA_*`, `GST_PLUGIN*`, the folders of sound and video plugins, `MOZ_*` except the session's own `MOZ_ENABLE_WAYLAND=1`, and others (the
  list is in `server/src/sec/launchid.c`), and its `PATH` has only folders of root's. It is checked, not cleaned: a launch that has one works as always and isn't recognised.
  A LordOS session has none of them: `lord-sessiond` writes its environment from nothing (`server/src/remote/sess.c`);
- when it asks, the process runs **the very program the entry started** or, if that was a script, a program of root's that **the entry's own Debian package brought** and that isn't an
  interpreter. Chrome and Chromium pass. A script that becomes a program of another package, or a file of the home folder, isn't recognised: asked each time.

A Flatpak program the launcher started passes by its root-owned scope. An ordinary program's scope alone doesn't say who it is: the chooser calls it "an unknown
program". The one exception is a web app of LordOS's own, whose scope no other entry can take (`lordos-web-…`, `app_scope_reserved`); it is named in the chooser, and nothing is kept for it.

**If anything fails**, the program is unknown: today's chooser, nothing remembered. It happens with a Chrome started from a terminal, or
one that restarted itself after an update.

**Refusing is looser than allowing.** *Don't allow* also applies to the same program started another way, by its file: the program of the
refused app's entry, or one its Debian package brought. Every entry that starts the same program counts as one (Chrome's package installs
two). Blocking by mistake costs a click; allowing by mistake costs the screen. A program whose package leaves the running file to another
package isn't found that way when it is started from a terminal: it gets the chooser with the warning.

**What it costs.** To know what a package brought, `dpkg`'s lists are read: 16 MB in 2185 files on a PC with an NVMe disk, 0.3 s when none is in memory, 14 ms when they are, and
nothing afterwards (kept until a package changes). The desktop never waits for it: a thread reads them with a low disk priority, when a program that starts with a script is opened and when one asks for the
screen while there is a *Don't allow*. A request that needs them and comes before they are there waits for its answer, up to 15 s, and nothing else does; if it is closed or the session is locked meanwhile, no chooser
appears. Not measured on a Raspberry Pi.

#### Ways around it that were looked at

| Way | Answer |
|---|---|
| Entering the running Chrome, or taking its descriptors | **Refused**, *measured* with `ptrace_scope = 1` on a process that isn't one's child: `ptrace`, `pidfd_getfd` and writing `/proc/<pid>/mem` all fail. LordOS's launches are nobody's children. `PR_SET_DUMPABLE` isn't something LordOS can set for another program: `execve` sets it again |
| Reading the memory Chrome shares with other processes | **Open.** *Measured*: the shared-memory files in `/proc/<chrome>/fd` can be opened by any program of the account. While Chrome is sharing, its frames may be read there. True today, with the chooser too |
| A second `google-chrome --something` with the same profile | The new process hands its command line to the running one and ends. The running one takes the address from it, not the switches. *Tried* in the VM with Chrome 159 (`--remote-debugging-port`, `--load-extension`, `--auto-select-desktop-capture-source`): a tab opened, no port, no extension in the profile, and Chrome's own dialog asked as always |
| The other way round: a Chrome of someone else's already running | LordOS's process hands over and ends. The running one isn't the process LordOS started: unknown |
| Files of the person that add options | Google's script reads none. Debian's Chromium reads only `/etc/chromium.d`, root's; `~/.config/chromium-flags.conf` belongs to other distributions |
| **Files of the person that load code** | **Open.** *Measured* with Google Chrome 159 and a temporary home: a library named in `~/.pki/nssdb/pkcs11.txt` was loaded into Chrome's main process at its start. GTK's and Vulkan's per-person settings are of the same kind (not tried) |
| Changing Chrome's profile (an extension, a setting) | **Open** |

**What this means.** The identity is true: it *is* the Chrome that LordOS started, and nobody got into it since. It doesn't say that nobody
**prepared** it. A program of the same account can leave a file today, and the Chrome of tomorrow comes with its code. Closing that
would need Chrome's settings out of reach of the other programs, which is what Flatpak does. With *Ask what to show* the chooser is still
there. With "without asking" it isn't, so the text beside that value says it:

> Google Chrome can see your whole screen without asking you. Turn it on only if you trust all your programs.

#### Tests, one for each

All were tried on 2026-12-29. "VM" is a virtual machine with two monitors, LordOS with this branch, Google Chrome 159 and a page that shares.

| Test | Where | Result |
|---|---|---|
| Chrome opened from the Dock is recognised after it leaves its scope; from a terminal it isn't | VM | as written |
| Only the process LordOS started is recognised: the same program started by another process isn't | `launchid-test` | passes |
| A process that isn't its child can't trace it, write its memory or take a descriptor | by hand, `ptrace_scope` 1 | refused |
| The running Chrome gets a second `google-chrome` with those switches | VM | no port, no extension, no share |
| An entry in the home folder, one with `env`, one with `sh -c`, a program in the home folder, a script that stays a script: unknown | `launchid-test` | passes |
| A plain shell script that becomes a program of its own package: recognised. Of another package, through `env`, of another interpreter, with other options: unknown | `launchid-test`, `portal-id-test` | passes |
| The rule and the portal together, over a bus, with real processes that ask: recognised once, unknown when someone else started the same program, a refusal reaches both | `portal-id-test` | passes |
| The process ended before its scope is read, or while it is being read: unknown, and nothing is lent to it | `portal-cast-test` | passes |
| A thousand requests, shares and screenshots: the same open files before and after | `portal-id-test` | passes |
| Each variable of the list, and a `PATH` with a folder that isn't root's: unknown. What the session itself sets: recognised | `launchid-test` | passes. The first VM run found that the list refused the session's own variable, and so every program |
| Chrome's file replaced while it runs, as an update does: still recognised | VM | as written |
| *Don't allow* while it shares: the share ends, the next request is refused with a notice, also for a Chrome started from a terminal | VM, `castperm-test`, `portal-cast-test` | as written. The VM found that the terminal's Chrome wasn't reached at first |
| A viewer of the remote desktop clicks *Allow*: nothing is allowed and the question says why; the person then allows | VM (`remote.sock`), `screencast_browser.py`, `hands-deny-test` | as written |
| Three choosers cancelled: the fourth request is answered with nothing on screen, and a notice | VM, `castsm-test`, `portal-cast-test` | as written |
| The screen locks with the question up: it is gone after signing in, nothing is kept | VM, `portal-cast-test` | as written |
| A second display plugged in while sharing: only the first is still shared; the shared one unplugged: the share ends | VM | as written |

## 3. How it works

Pictures (in Spanish, dark and light) are kept outside the repository; the names below are theirs. They were taken with LordOS's own
components, changed only in a throwaway copy, and a real Google Chrome over a made-up call. Today's question is drawn always dark; the
light pictures show it following the person's choice, which is part of the proposal.

### 3.1 The screen

```
Chrome: Share screen ─► first time only ─► "Allow Google Chrome to share your screen?"   Don't Allow / Allow
                                                     │ Allow
                        every share ────────► "Which window do you want to show?"  one click, and it is shared
```

**The first question** (`01-pregunta-pantalla`) is a yes or no. No list, no preview, no technical word. One permission for
screens, windows and their sound. Today LordOS's portal gives pictures only; if sharing ever carries sound, this same
permission covers it.

**The chooser** (`04-elegir-ventana`, `06-elegir-pantalla`) comes after, in one place, once:

- it shows only what was asked for: windows, or screens;
- **one click shares.** No second button. A click counts only after 600 ms on screen without any other click, counted from when it is drawn with its pictures, so one meant for
  Chrome's dialog, or the second of a double click, can't choose by accident. *Allow* and *Don't Allow* have the same guard;
- **what it lists doesn't move.** The windows and screens are those of the moment it opened. One that closes stays in its place, dimmed, and can't be picked; one that opens later isn't added;
- Chrome is named, with its icon (2.3), instead of "An unknown program". For a program without an identity, today's text and warning stay;
- then Chrome shows the picture in its own dialog, and its *Share* starts the call (`05-elegida-en-chrome`, `07-compartiendo`).

**Don't Allow** answers the program "cancelled", and LordOS says so once, with a button to change it (`09-no-permitido`,
`13-cambiar-lo-no-permitido`). Without that note the person sees a Chrome that "doesn't work". If it can't be written down (a full disk), it holds until the session ends, what
the program was sharing ends all the same, and a notice says so.

### 3.2 Could Chrome show the list itself, as on a Mac?

**Not on Wayland, and it isn't something LordOS can turn on.** From Chromium's source (read on 2026-12-29):

- WebRTC marks this kind of capturer as one of those "that require showing their own source list and managing user selection there"
  (`modules/desktop_capture/delegated_source_list_controller.h`);
- its list has one invented entry: "List of available screens is already presented by the xdg-desktop-portal, so we just need a
  (valid) source id" (`linux/wayland/base_capturer_pipewire.cc`, `GetSourceList`);
- in a Wayland session that capturer is the one used (`screen_capturer_linux.cc`, `window_capturer_linux.cc`); there is no code for
  another protocol.

On X11 Chrome does draw its list, because X11 lets every program read every window. Wayland has protocols that would hand out
the list (`ext-foreign-toplevel-list-v1`: title and program of every window) and the pixels (`ext-image-copy-capture-v1`). Chrome uses
neither here. Offering them would tell **every** program the titles of the person's windows (documents, chats, sites), with no
question in the protocol. Proposed: never.

So LordOS's chooser is the list, and it should feel like the next step of Chrome's dialog. One thing is about to change on Chrome's
side: its development version adds a button to that dialog and stops opening the portal just by looking at a tab
(`kDesktopMediaPickerPortalButton`). When it arrives, the detour by *Window* disappears by itself. Chrome 159, the one tried, still
opens on the tab.

### 3.3 "macOS's model": the whole screen without choosing

On macOS a program that was allowed captures what it likes, and its own dialog is the only confirmation. The closest thing here:

| | One chooser per share (the default) | Whole screen without asking |
|---|---|---|
| First time | question, then chooser | question, then chooser |
| Later, whole screen, one monitor | 1 click in the chooser | nothing but a notice: `08-sin-preguntar` |
| Later, several monitors, or a window | 1 click | 1 click: something must be chosen |
| Going through *Window* first | 2 | 1 |

**The price.** Chrome receives the picture **as soon as the person looks at the *Entire Screen* tab**, before pressing *Share*
in Chrome. And whoever passes for that program (2.2), or takes over that program later (a bad extension, a hole in it), can look at
the whole screen without a question: mail, passwords being typed, bank. The indicator says it is happening; it doesn't say it before.
The page of the call gets it only after *Share* in Chrome.

Its limits, as built (`csm_whole`, `castperm_whole`, `portal_cast_alone`):

- only with the session unlocked and in front, and never while an AI agent (Hands) is connected, whoever pressed last, or with a remote viewer connected or an app sharing the session through the API: the chooser then;
- it is for what was installed when the person turned it on, not for a name: the Debian package that brought the program's entry, or the Flatpak app's ref, its origin and which installation
  it is in, are written with it. When the program is uninstalled it ends (`castperm_sweep`), and another package's program, or a Flatpak from another origin, under the same id doesn't have it. An entry no
  package brought can't have it. What says it for a Flatpak app in the person's own installation is in files of the home folder;
- the displays are counted at every request: exactly one, and a request for the whole screen. More displays (mirrored ones too), a window or
  remote control still show the chooser;
- a display plugged in while sharing doesn't widen it: the share is tied to the connector of the display it began with, and its area is
  worked out from that one alone (`server/src/cast/cast.c`, `geometry`); if that display goes, the share ends. Unplugging the *other*
  display moves its windows to the shared one, and there they are seen;
- a session with no monitor at all shows the chooser;
- proposed, not in the approved text: only within 5 s of a real click or key of the person in that program's own window (lord-server knows it from the hardware, and
  injected input doesn't count);
- the green indicator, plus a notice each time it is used, "Google Chrome sees your whole screen", with *Stop sharing*. It stays 10 seconds, or until the share ends but 5 at least, and then in the notification
  centre, without the button once the share is over. Other programs' notifications never take its place, on screen or there; on screen there is one for each program, and always a place for the others'. The centre has one entry for each share going on, and one for a program's shares that are over, with how many. With Do Not Disturb it goes straight to the centre, and the indicator is what is left on screen; protected windows (Passwords, prompts) stay covered, as today;
- proposed, not in the approved text: a reminder every 30 days, "Google Chrome can see your screen without asking. Keep it?"; no answer returns it to asking;
- only for a program recognised as in 2.3. Never one that can't be told apart, nor a web app;
- choosing it in Privacy opens what it means under the row, and only *Allow* there turns it on. Changing the row to anything else turns it off: the next share shows the chooser, and one already running goes on (*Don't allow* ends it).

They stop a program acting alone in the background. They don't stop one that waits for the person to click in it.

**The three values** (`10-privacidad-pantalla`), only for the screen:

| Value | Meaning |
|---|---|
| Ask what to show (**default**) | what *Allow* gives: the chooser each time |
| Allow the whole screen without asking | the table above; never offered in the first question, only here |
| Don't allow | refused, with the note |

**The first is the default.** It costs one click per call and keeps the protection that works against a program that lies. The maintainer
chose, with the picture, that the second exists too: off, turned on only by the person in Privacy, with a notice at every use. It is a permission of its own, `screen-whole`, kept by root (section 4), that
means nothing without the *allow* of `screen`; an isolated app can't ask for it or declare it.

### 3.4 The microphone

Almost every program reaches it through PipeWire, directly or through its PulseAudio door. There a program doesn't fail when there is
no microphone for it yet: its stream waits, silent. So it **can** be held: the guard keeps the stream unlinked, LordOS asks, *Allow* links
it. (`02-pregunta-microfono`.)

What is missing is that a program starts with no permission. Today it has them for the first milliseconds, until the guard takes them
away; `FIREWALL.md` already names that as the next step. **A question that comes after the sound isn't a question**, so the microphone
waits for it. A program that opens the sound card itself (ALSA) can only be refused, like the camera. How each program bears a
silent stream while the person thinks has to be tried one by one (Chrome, Firefox, Zoom, OBS, Audacity).

### 3.5 The camera

Programs open `/dev/video0` directly. Three ways to make that wait were looked at:

| Way | Result |
|---|---|
| The rule LordOS uses today (`cgroup/dev`) | it can say no; it can't wait |
| fanotify permission events, which exist to hold an `open()` | **don't work on devices.** *Measured* on Debian's 6.12.122 with a virtual camera: the watch is accepted and the camera opens at once. The kernel's source says why: only files and folders give these events (`fs/notify/fanotify/fanotify.c`, `fanotify_group_event_mask`) |
| Holding the system call (seccomp) | every file the program opens would pass through LordOS; it breaks Chrome's own sandbox helper, and doesn't reach a program started another way. Not proposed |

So: the first try is refused at once and the question appears. After *Allow*, the person turns the camera on again; the question says it
(`03-pregunta-camara`). macOS also asks to quit and reopen some programs. A Camera portal would make the wait possible for the programs
that use it (Firefox and Chrome have code for it, behind a setting as far as we know; not checked); it is worth serving later, and doesn't replace the rule for the rest.

A second problem is bigger: the kernel's rule is **per scope**, and Chrome leaves its scope into the user's own, together with
everything else. Asking about Chrome alone needs the rule to know the program by its file and not by its scope. That is new kernel-side
work with its own review.

### 3.6 Nobody's call stops working after the update

- **Screen:** nothing stops. Everybody is asked already; the first question comes once, before the next share.
- **Microphone and camera:** today they are open, so on updating, every installed Linux and Flatpak program is written as *allowed*,
  and only programs installed afterwards are asked about. The page says so (`11-privacidad-camara`). A program already restricted
  becomes *Don't allow*. Programs in the home folder aren't installed anywhere, so they are asked about on their first use; that is
  one refused camera for them, said in the release notes.
- It is a migration per person (`MIGRATIONS` in `sdk/settings.js`), done by lord-server because the file is protected.

## 4. Security

- **What is stored:** the same file, `permisos.json`, under the app id the restrictions already use. No list of windows, titles or pictures. The
  file is already in `fsops_protected` and hidden from Flatpak and restricted programs. A Linux program without restrictions **can**
  write it, today as well as after this (section 5, Full Disk Access). It could then write the *allow* of the screen, and all
  that gives is the chooser. "Without asking" isn't there: root keeps it in `/var/lib/lordos/share/<uid>.json`, with what it is tied to, and what `permisos.json` says of it is ignored and dropped. Only `lord.perms.set`
  asks root for it (`share-grant <id> screen-whole allow|ask`), after refusing an agent and a remote viewer; root finds the Debian package by itself. Turned off, it is off from that moment, even if root couldn't write it; the row says so then.
- **Precedence:** a restriction always wins over an *allow*. *Don't allow* is checked before anything is drawn.
- **Agents:** the first question, the chooser and Privacy's values are the person's only (`handsFinal`, and the shell's dialogs already
  refuse injected input). An agent's click never counts as the recent click of 3.3.
- **Locked, or the login screen:** refused at once, never kept for later. Locking ends the shares, closes a question or a chooser that was up, and forgets the tokens.
- **Remote viewers:** they see the question and the chooser and can't answer them (`server/src/sec/viewerinput.h`: whose each press is comes from where it entered). Their click leaves
  everything as it is, with a line that says why. They can cancel, which keeps nothing.
- **A session used only from another computer can't share its screen through a program, nor give it a screenshot or a colour.** With nobody at the computer there is no one who may answer, so the chooser stays up until it is cancelled. After its screen locks,
  not even the chooser appears: every request is refused until the person signs in at the computer itself.
- **A text console** (Ctrl+Alt+F2 and the like) ends what is shared when it is asked for, and requests are refused from the moment the monitor leaves the session until it comes back. If the console doesn't come (Ctrl+Alt+F1 is the desktop
  itself), what was shared has ended and a program can ask again.
- **Insisting:** one question at a time; after *Don't Allow* there are no more. After three choosers cancelled in a minute (screenshots count too) LordOS answers "cancelled" alone for
  a minute, and says so once. The count is each program's own; all the ones that can't be told apart share one: after three choosers of one of them are cancelled, another one has to wait that minute too, because LordOS can't tell that
  it is another. Only a cancel on the chooser counts there (the person's, a remote viewer's or an agent's), and choosing something starts it again.
  A chooser the person opened with their own press in that program's window weighs a third: nine in a minute, not three. Chrome opens one for each tab of its dialog that is clicked, so passing over them and
  cancelling isn't insisting. One press is good for one chooser, at most 3 seconds later, and only in a program told apart for sure; an agent's press isn't one. A program that takes its own request away
  while the chooser is up, or leaves the bus with it, doesn't add to that count, or it could shut the others out; it alone waits, 2 seconds, and a minute after the third time in a minute, said with the same notice.
- **In line:** the answer to who asks may need the packages' lists. A thread reads them (0.3 s at most on that PC); the thread that draws never does. Meanwhile the request waits, up to 15 seconds, and whoever
  asks next waits behind it, first come, first served (four screenshots, and as many shares as there are sessions). Only once a chooser is on screen is a new request told that another app is asking. If the lists don't
  come in those 15 seconds, what only they could say is taken for the worst: a program that starts with a script isn't told apart, and while some program has a *Don't Allow*, one that can't be told apart is refused.
  A *Don't Allow* given without them ends that program's shares by its name at once, and those of an unknown program when the lists say it is the one, or when the 15 seconds are over.
- **Names:** the name and the icon come from the system's entry of exactly the app LordOS started (a Flatpak's, from the entry it exports), never from the program, a window class, a
  similar id or an entry of the home folder.

### Text for AGENTS.md (proposed, to add to the approved entry)

> - **How the program is told apart (LINUX-APP-PERMISSIONS.md 2.3).** Only the process `lord-server` itself started, kept as a pidfd with
>   its app id and compared with the bus's own pidfd of the caller (`GetConnectionCredentials`, `ProcessFD`): the same process, alive before
>   and after the check. All of these too: a system entry (`/usr/share/applications`); a program and folders only root can write; not through
>   `env`, a shell, `flatpak`, `pkexec` or `xdg-open`; a script only if it is a plain shell one (`sh`, `dash` or `bash` by a path of root's); no variable in the
>   launch that loads code (`LD_*`, `GTK_MODULES`, `NODE_*`, `CHROME_*` and the rest of that list) and a `PATH` with only root's folders; and, when it asks, the
>   very program the entry started or, after a script, one of root's that the entry's own Debian package brought and that isn't an interpreter. Or a Flatpak app's
>   root-owned scope, read with the pidfd checked before and after.
>   If any fails, it is an unknown program: the chooser with its warning, no question, nothing remembered (a LordOS web app, by its reserved scope, is named). Never allow by the path of `/proc/<pid>/exe`
>   alone (it names a file, not who started it), a scope name chosen by the program, `appid_of_lineage`, an app_id, a title or a
>   process name.
>   *Allow* means only that the chooser may open. *Deny* and every restriction win, and *deny* also matches the same program started another
>   way, by its file; one that couldn't be saved holds for the session.
>   The question, the chooser and Privacy's values are answered only by the person at the computer: not an agent (`HANDS_GUARD`), not a remote viewer
>   (`viewer_owns_input`), not a click in the first 600 ms. Locked or away: refused, never kept. Three choosers cancelled in a minute: a minute of "cancelled". **Its limit, said beside the value and in the docs:** it doesn't see a program that was prepared before it started
>   (its profile, a library named in a file of the home folder).
> - **The whole screen without asking** (`screen-whole`, LINUX-APP-PERMISSIONS.md 3.3). Off, never offered by the question or the chooser. Only the person turns it on, in Settings → Privacy, after reading
>   there what it gives away; `lord.perms.set` refuses it to an agent (`HANDS_GUARD`) and to a remote viewer. A `Start` goes on with no chooser only if all of this holds at that moment: a program told apart for
>   sure, allowed, with it on; a request for monitors and nothing else; exactly one display lit, not a mirror; nobody watching from another place, no agent connected and no viewer with the input. In every other case, the chooser.
>   It is tied to what was installed when it was turned on (the Debian package of the entry, or the Flatpak ref with its origin), never to the id alone, and ends when that is uninstalled. It gives no restore token. Each use is said in a notice with *Stop sharing*, 5 s on screen at least, which other programs' notifications can't push out, besides the indicator, and protected windows stay covered. Any new answer for the program turns it off.

## 5. macOS 26's list, one by one

Order and names as in Apple's *Change Privacy & Security settings on Mac*. "Can be enforced for": **L** LordOS's own apps, **P** `.lpk`
apps, **W** web apps, **F** Flatpak, **X** ordinary Linux programs.

### The honest line about ordinary Linux programs

An ordinary Linux program **reads the whole home folder today, with no question and no limit** unless the person blocks its files. Mail,
photos, keys, browser profiles, all. Contacts, calendars, photos or reminders as separate permissions would be a drawing for them:
the program reads the file. To make it true LordOS would have to start **every** program without the home folder, as it already
can with one (`server/src/apps.c:1870`), and give each what it needs. What would break, seen when it was tried on programs one by one
(`FIREWALL.md`): programs that need the session's bus or settings of the desktop don't start or lose their preferences; "Open", "Save"
and recent files work only for those that use the portal; editors, terminals, development tools, backup and sync programs stop being
useful; and a program not started from the launcher escapes. It is a different desktop, not a switch. The sensible way there is
Flatpak, which has it from the start.

| macOS | LordOS today | Can be enforced for | Does it make sense here? |
|---|---|---|---|
| **Location Services** | only web apps, *deny* unless changed (`server/src/web/webreg.c:226`); nothing in LordOS computes a position | W; F and X can guess it from the network anyway | the web's, yes. A system service: no |
| **Calendars** | only LordOS's own Calendar, through lord-server (`BOP_MAIL`, `server/src/sec/broker.h:45`); the store is encrypted (`MAIL.md`, "The cache, encrypted") | L P W; F and X get no way to ask, and find it encrypted | not until another app can ask for it |
| **Contacts** | the same | the same | the same |
| **Files & Folders** | `.lpk`: only what the person picks (`server/src/sec/perms.h:15`). Flatpak: folders per app (`FLATPAK.md`, "Folders an app may change"). Linux: all or nothing (`server/src/fw/rules.h:64`) | P W F; X only whole | yes: F's folders in the same page |
| **Full Disk Access** | the reverse: every Linux program has it, *Block files* takes it away | X, only at its next start | say it in the page, in those words; not a switch that promises more |
| **HomeKit** | no | — | no |
| **Media & Apple Music** | no | — | no |
| **Passkeys Access for Web Browsers** | no: the browser's own, or a security key. A `.lpk` needs `usb` (`PASSWORDS.md:94`) | — | with Passwords' browser extension, perhaps |
| **Photos** | no: they are files in Pictures | P W F through files | no, it is Files & Folders |
| **Reminders** | as Calendars | as Calendars | as Calendars |
| **Accessibility** (control the computer) | no protocol lets a program press keys or click: only LordOS's Hands, with its own page and rules (`HANDS.md`); remote control has *Remote control* (`server/src/sec/pkgapp.h:18`). The Wayland ones are hidden from sandboxes (`server/src/wl/secctx.c:41`) | L P W F X | it exists: *Remote control* and *Artificial intelligence* |
| **App Management** | programs are installed by `admin.c` with the person's password; root owns them | L P W F X | nothing to add |
| **Automation** (one app drives another) | *Open other apps* for `.lpk` (`server/src/sec/perms.h:25`) | P; X can talk to any program on the bus | no: between Linux programs it can't be kept |
| **Bluetooth** | *ask* for `.lpk` (`perms.h:24`); a switch for Linux programs (`rules.h:63`) that closes sockets, not BlueZ on the bus | P; F and X in part | as it is |
| **Camera** | section 1.2 | L P W; F X by scope today | **yes: 3.5** |
| **Developer Tools** | `ptrace_scope = 1` for everybody (`tools/iso/mkdeb.sh:528`) | X | no switch: whoever needs it knows |
| **Focus** | Do Not Disturb is LordOS's own (`sdk/notify.js:63`); no program is told | — | no |
| **Input Monitoring** | no Wayland program sees another's keys. *Keyboard shortcuts* asks (`server/src/wl/kbinhibit.h`). X11 programs see each other's (`PRIVACY.md`, "X11 apps") | L P W F; X on Wayland | it exists; say the X11 limit |
| **Local Network** | a switch, not a question (`rules.h:56`, kernel) | L P F X | later: the firewall's own "ask" (`FIREWALL.md`, "The ask mode") |
| **Microphone** | section 1.2 | L P W; F X by scope today | **yes: 3.4** |
| **Motion & Fitness** | no | — | no |
| **Remote Desktop** | *Screen sharing* and *Remote control*, in a root-owned file (`Privacy.jsx`, ShareSection) | P F, and Linux programs that use LordOS's API | it exists |
| **Screen & System Audio Recording** | the chooser each time; pictures only. Sound: any program can record what the computer plays unless the microphone is blocked for it (it is PipeWire) | L P W F X for the picture | **yes: 3.1** |
| **Speech Recognition** | dictation happens in this computer (`VOICE.md`); no program can use it | — | no |
| **Sensitive Content Warning** | no | — | no |
| **Blocked Contacts** | Mail's own rules | — | in Mail, not here |
| **Analytics & Improvements** | LordOS sends nothing | — | one line saying it |
| **Apple Advertising** | no advertising | — | no |
| **Apple Intelligence Report** | Hands' log of what each assistant did (`HANDS.md`) | L | it exists |
| *Security:* **Allow applications from** | the signatures of LordOS's and Debian's repositories, Flathub's verified apps; `.lpk` of others are not installed until 1.0 (`ROADMAP.md`) | — | it exists; not a menu |
| **Allow accessories to connect** | no: any USB device works when plugged, also with the screen locked | needs a kernel rule and a root action | **yes, on its own**: refusing new USB devices while locked is worth a design |
| **FileVault** | safes, encrypted disks and backups (`ENCRYPTED-DISKS.md`); encrypting the whole system disk from the installer is part C of that design | — | separate work |
| **Lockdown Mode** | no | — | not now; section 3's *Don't allow* for everything is most of it |

What LordOS has and macOS doesn't list: *Away from the computer*, *VR headsets*, *Item by the clock*, *Clipboard* and *USB* for `.lpk`,
and the network rules per program.

The arrangement of the page (its own menu, groups and icons) is `SETTINGS-MENUS.md`'s, on another branch; the names here are the ones agreed
with it. If this is approved, *Screen*, *Camera* and *Microphone* change from a *Block* switch to these values.

## 6. Stages

Sizes are by what they touch: **S** one or two files and their tests; **M** several modules, one stored decision; **L** kernel or sound
system, a migration and its own security review.

| Stage | What | Size | When |
|---|---|---|---|
| 0 | One chooser per choice (`fix/screencast-asks-once`) | done | 0.8.10.6 |
| 1 | The identity of 2.3; the first question; the chooser with the name and one click; *Don't allow* with its note; Privacy's rows | done | 0.8.10.6 |
| 2 | The whole screen without asking, off | done | 0.8.10.6 |
| 3 | The microphone's question | L | needs PipeWire clients that start without permissions |
| 4 | The camera's question: the kernel's rule by program, the migration | L | after 3; a Camera portal later |
| — | USB devices while locked | M, its own design | not decided |

Stage 1 stands on the identity, so that is what a security review should look at first. For 3 and 4 no switch may promise more than the
table of 1.2 and sections 3.4 and 3.5 say it does.

## 7. Not checked

- That the process LordOS starts is the one that asks, for programs other than Chrome: one whose start script doesn't use `exec` will be
  unknown.
- A Chrome already running from a terminal and then opened from the Dock: read in the code, not tried.
- Any program's behaviour with a held microphone (3.4), and which programs use the Camera portal by default.
- Flatpak refusals one by one (1.2).
- A Raspberry Pi: nothing here was run on one.
- Zoom. Chromium 156, Firefox ESR 153 and OBS 30.2.3 were tried in the VM (2026-12-29), started from the launcher: each is told apart, the
  first question comes once, and after that one click shares. OBS asks for a choice that lasts (`persist_mode` 2) and gets the
  same token as the others (30 s, at most 5 s after it closes the session), so opening it again shows the chooser, never the
  first question.
- A LordOS web app, tried in the same VM, **can't share the screen, with or without this change**: `docs/WEBAPPS.md`.
