# Privacy: app isolation and permissions (M8)

LordOS isolates installed native apps (`.lpk`) and controls what each one can use (camera,
microphone, files, network…) with per-app permissions and system-drawn prompts: the system asks the
first time and the user decides. See also [SIGNING.md](SIGNING.md) (signed packages) and
[NATIVE-APPS.md](NATIVE-APPS.md). For now only LordOS's own `.lpk` packages can be installed; apps from other authors
are planned for 1.0, and the isolation below is what they will run under.

## Status

| Piece | Status |
|---|---|
| Every `.lpk` app runs as **its own process** (`lord-server --app <id>`), a Wayland client of the compositor | **done**, tested on VM 122 |
| **Broker**: a single socket between the app and `lord-server`, which checks the permission of every call | **done** (fs, clipboard, permissions, indicators) |
| Our own sandbox (`server/src/sec/sandbox.c`): Landlock + seccomp (TSYNC) + cgroup + no capabilities | **done** (`build/sandbox-test`: 13/13 app, 13/13 with network) |
| Hardened variant for decoding helpers (`sandbox_apply_helper`, lord-media and lord-doc) | **done** (`build/sandbox-test helper`: 17/17) |
| Sandbox (`build/sandbox-test`) | **13/13→14/14 app**, 14/14 with network, 17/17 helper |
| Per-app permissions with system-drawn prompts, stored where the app can't write (`server/src/sec/perms.c`) | **done** |
| Prompts drawn by the system (including those an isolated app requests through the broker), Settings → Privacy, the capture indicator by the clock | **done** |
| Per-app cgroup (`app-lordos-lpk-<id>.scope`, `app-lordos-<id>.scope`) with limits, in the session's delegated subtree | **done**, tested with `lord-sessiond` and `Delegate=yes` |
| **Root-owned app scopes**: an app can't move itself to another cgroup (`lord-sessiond` places each process, see [Root-owned app scopes](#root-owned-app-scopes)) | **done**, tested on VM 122 (the `systemd-run --user` escape is now closed by the `user@` union, see there and `docs/FIREWALL.md`) |
| Package signing and trust levels | **done**, see [SIGNING.md](SIGNING.md) |
| Theme tokens, language and direction (RTL) **live** inside the app process | **done** (light/dark, accent, language; tested with Arabic) |
| Live revocation: when a permission is denied, the app releases the camera/microphone at once | **done** |
| Powerbox: open/save dialog **drawn by lord-server** that hands over only the fd of the chosen file | **done** (`fs.openFile`/`fs.saveFile`) |
| App menus in the system menu bar | **done** (through the broker) |
| **Microphone** as data (audio) through a read-only ring, after consent | **done** (lord-server opens the PipeWire stream; the app reads the level with its own cursor; revoking closes it) |
| Camera as decoded frames through a ring (via lord-media), after consent | **done**, tested on VM 122 with v4l2loopback (see [Camera for isolated apps](#camera-for-isolated-apps)) |
| Several windows per isolated app | **done**, tested on VM 122 (see [Several windows per isolated app](#several-windows-per-isolated-app)) |
| **Mail, Calendar, Contacts and Reminders** run as their own sandboxed process (0.8.2) | **done**, tested on VM 118 (see [System apps in their own process](#system-apps-in-their-own-process-082)) |
| Store and Photos in their own process | **not yet**: they stay in the session's process, see [what stays in-process and why](#what-stays-in-process-and-why) |

## What is isolated today

Not every program on LordOS is sandboxed. This is exactly what applies to each kind:

| Kind | Process | Landlock + seccomp | cgroup scope | Broker and permissions | Firewall |
|---|---|---|---|---|---|
| `.lpk` apps, Passwords, Mail, Calendar, Contacts, Reminders | own process (`lord-server --app <id>`) | yes | own (`app-lordos-lpk-<id>.scope`) | yes: every call is checked in `lord-server` | per app (`lpk:<id>`): network rules and every non-network restriction (broker) |
| Other built-in apps | inside `lord-server` | no | `lord-server`'s | no broker: camera, microphone and screen are checked in C (`js_media.c`), notifications in `sdk/notify.js` | as "LordOS" (`lordos`): network rules; camera, microphone, screen and notifications restrictions |
| Linux apps from the launcher | own process | no by default; with "no access to your files", or restricted from the microphone, camera, USB or Bluetooth, their own user, mount, PID and IPC namespaces plus Landlock (no seccomp), from the next launch | own (`app-lordos-<id>.scope`) | no | per app (`desktop:<id>`), when the owner sets them: network rules; camera, USB and screen (`/dev/fb*`) devices and Bluetooth sockets in the kernel (`lord-netperm`); microphone and PipeWire cameras (our PipeWire guard, plus ALSA capture nodes in the kernel); files (the launcher); notifications (our notification server). Not the clipboard, and not BlueZ over D-Bus |
| Terminal programs | children of the Terminal's shell | no | `lordos-net-terminal.scope` (0.8.5; best effort, `lord-server`'s if it can't be placed) | no | as "Terminal" (`lordos:terminal`, 0.8.5): network rules, each program listed by name |
| LordOS's network components (0.8.5): Mail's sync, the Store's downloads, printers and scanners, the blocklist downloads, the weather widget's forecasts (0.8.8.10, off until turned on; only `api.open-meteo.com`, the time zone's coordinates), the Store's rankings from Flathub (E10: only `flathub.org`, a fixed request, app ids back, at most once a day per list; on unless turned off in the Store) | a connector (`lord-server --net-connector <name>`) or the package engine's download child | the connectors: no (fixed requests only, `no_new_privs`); `lord-fetch` and `lord-tls`: the helpers' sandbox | own, root-owned `lordos-net-<name>.scope` | no | per component (`lordos:mail`, `lordos:store`, `lordos:print`, `lordos:lists`, `lordos:weather`, `lordos:flathub`): network rules ([FIREWALL.md](FIREWALL.md), "LordOS components in their own scopes") |
| Web apps (`lord-web`, 0.8.8.8, with the optional `lordos-web` package) | own process per app and profile, started only by `lord-server` | not LordOS's seccomp: `lord-web` has Landlock's scoping (no abstract unix socket, no signal outside its own processes) and `no_new_privs`; WebKit's web content and network processes run under WebKit's own bubblewrap + seccomp sandbox, never turned off | own, root-owned `app-lordos-lordos-web-<app>.scope`, with memory and CPU limits shared by the app's profiles | no broker: camera, microphone, screen, location and notifications are asked by `lord-server` once per app and kept in the app's registry ([WEBAPPS.md](WEBAPPS.md), "Permissions") | per app (`desktop:lordos-web-<app>`): network rules ([WEBAPPS.md](WEBAPPS.md), "Isolation") |

Built-in apps reach files through `lord.fs`: since 0.8.5 its reading calls (`list`, `read`, `stat`,
`du`, `free`, `search`) reach the whole tree as the session user (`fsops_readable`; the system's own
permissions decide), except `/proc`, `/sys`, `/dev` and `/run` (Files → This Computer); writing is
unchanged (the home folder and the user's mounts, with the deny list), there is no root mode, and an
isolated app's broker keeps only its data folder.

Flatpak and bubblewrap are not used. Namespaces are used in two places: a Linux app restricted
with "no access to your files", or from the microphone, camera, USB or Bluetooth, starts in its own
unprivileged user, mount, PID and IPC namespaces (its own view: a runtime folder with only the
Wayland and PipeWire sockets, private `/tmp`, `/dev/shm` and devpts; only "no access to your files"
also hides the home), built by our own code in the launcher (`sec/sandbox.c`,
`sandbox_files_isolate`), so it can't reach the session's sockets; and Xwayland (0.8.3) runs in an
empty network namespace (see [X11 apps](#x11-apps-083)). The firewall's restrictions, where each one is enforced and what each
one doesn't cover are in [FIREWALL.md](FIREWALL.md#non-network-restrictions) and, for Linux apps,
[FIREWALL.md, "Linux apps"](FIREWALL.md#linux-apps).

## The per-app process

When a `.lpk` app is opened (app launcher, Dock, Store), `lord-server` launches it as its own
process: **the same binary in "app mode"**, `lord-server --app <id>` (`server/src/app/`).

```
lord-server (session, compositor)                    lord-server --app evil (isolated)
├── Wayland compositor (wl.c)   ◀── Wayland client ── window (wl_shm, xdg_toplevel)
├── broker (sec/brokersrv.c)    ◀── socket (SEQPACKET) ── lord.fs / clipboard / permissions…
└── system prompts (sdk/privacy.js)                     QuickJS + React + SDK + app.js
```

- **Launch** (`app/appspawn.c`): only with a **validated** id of an installed package
  (`lpk_valid_id` and the folder exists); never caller arguments. It is the third narrow
  exception to "the server doesn't run commands" (see `AGENTS.md`). A `socketpair` is created for
  the broker and passed to the child (`LORD_BROKER_FD`). From JS: `lord.apps.launchPackage(id)`;
  the SDK uses it in `launchApp()` and, if something opens an in-process window for a package
  (`wm.open`, the Dock's "New window"), that window launches the process and closes without
  evaluating `app.js` (`sdk/packages.js`).
- **The app process** (`app/appclient.c`):
  1. connects to the compositor as a Wayland client (`libwayland-client`), asks for **server-side
     decoration** (like Qt apps), so the theme draws **the same frame** for it as for native apps,
     and sets its `app_id` = the package id;
  2. applies the sandbox (below) **before** loading any app code;
  3. runs its own QuickJS, React and engine (`ui/`), and draws into a `wl_shm` buffer that it
     hands to the compositor.
- **On the desktop** it arrives like any Wayland window: the SDK shows it with the theme's frame,
  the **package's name** and **icon** (`sdk/wayland.js`, `windowIcon`), in the Dock, Mission
  Control and the remote desktop.
- **The app's SDK doesn't change** for whoever writes it: the "app host" (`runtime/app-host.js`,
  `assets/app-host.bundle.js`) brings React, the runtime and `@lordos/sdk`; drawing `lord.*` is
  local and the rest goes through the broker (`ui/js_broker.c`).

![The malicious app in its own process: every attempt blocked](privacy-rogue-process.png)

| | |
|---|---|
| ![light mode, violet accent, live](privacy-app-light.png) | ![the same app in Arabic (RTL), live](privacy-app-arabic.png) |
| The theme switched to light and to the user's accent: the isolated app follows at once | Switching the session to Arabic mirrors the app and retranslates it, without restarting it |
| ![powerbox: dialog drawn by the system](privacy-file-picker.png) | ![app menus in the system bar](privacy-app-menu.png) |
| Opening a file: lord-server draws the dialog; the app gets only the fd | The isolated app's menus in the system menu bar |
| ![revoking closes the microphone](privacy-revoke.png) | ![app stopped: the compositor doesn't change](privacy-app-stopped.png) |
| Denying the microphone turns it off at once (recording stopped, the dot went away) | With the app hung (SIGSTOP) the desktop responds just the same |

### The broker (`sec/broker.h`, `sec/brokersrv.c`, `ui/js_broker.c`)

`SOCK_SEQPACKET` messages: header (`reqid`, `op`, `status`, `len`) + data. Every request is
checked in `lord-server`:

| Request | What `lord-server` does |
|---|---|
| `fs.home/read/write/list` | only inside `~/.local/share/lordos/appdata/<id>`; everything else is **denied** |
| `clipboard.get` | with the `clipboard` permission granted, or, while it has not been decided (never once denied), once within 2 s of a paste the person asked for in that app's window: the compositor saw Ctrl+V or Shift+Insert reach it, or the clipboard panel pasted into it (0.8.8.7, `sec/brokerclip.c`; before, Mail, Calendar, Contacts, Reminders and Passwords could not paste at all, GitHub #64); `clipboard.set` always |
| `broker.request(perm)` | allowed/denied according to what is stored; if "ask", it queues a **system prompt** and replies when the user decides (the app waits) |
| `broker.device(kind, on)` | turns the camera/microphone indicator on/off, only if that permission is granted |
| `broker.pick(save, name)` | **powerbox**: lord-server draws the open/save dialog and passes the app **only the fd** of the chosen file (SCM_RIGHTS); the app doesn't see the folder |
| `broker.menus(json)` | publishes the app's menus for the system menu bar; clicks come back as an event |
| `keyring.request(op, …)` | the session keyring (`BOP_KEYRING`, `sec/brokerkr.c`): lord-server sets the owner to `app.<id>` from the verified app id; another app's item only after a **system prompt** (docs/PASSWORDS.md, "Keyring for isolated .lpk apps") |

In addition, lord-server sends the app, unrequested, the **live state** (`BOP_EVENT`): the theme
tokens (light/dark, accent, background), the language and direction (RTL), the keyboard layout,
the **revocation** of a permission (so it releases the device) and the menu item the user chose.
The server never waits for an app: it reads and writes the socket without blocking
(`MSG_DONTWAIT`) in the same `poll` of the main loop; if an app hangs, only that app hangs (the
compositor's frames don't change, see "Performance"). When the socket closes, its indicators are
turned off.

### Live theme, language and RTL

The theme publishes its tokens with `lord.broker.publish('theme', …)` and the language with
`publish('locale', …)` (`sdk/theme.js`, `sdk/privacy.js`); lord-server forwards them to every
isolated app and keeps them for the ones that start later (`lord.broker.state()` at startup). The
"app host" (`runtime/app-host.js`) applies the tokens and, when the language changes, remounts the
app (like the theme). Tested: switching to light mode and the accent show up at once in the app,
and switching the session to Arabic mirrors it (RTL) and retranslates it.

### Powerbox

The app can't open the home folder (`sandbox-test`: opening `~/Documentos` directly fails). To
open or save, it calls `fs.openFile()` / `fs.saveFile(name, data)`; lord-server draws the dialog
(`sdk/powerbox.jsx`, in the shell), opens the chosen file with the user's permissions and passes
the app **only that fd** over SCM_RIGHTS. The app reads/writes the fd (`broker.fdRead/fdWrite`) and
never sees the rest of the disk.

The other system file dialog, `sdk/filepicker.jsx` (0.8.8), serves apps in the theme's context (Mail attachments,
Settings → Wallpaper) and Linux apps through the `org.freedesktop.portal.FileChooser` portal. It looks and works like
Files: Home, the user's folders and the local disks mounted for the user under `/media` and `/run/media` in the
sidebar, network disks left out, a double click or Enter to open, Esc to cancel (`FILES.md`, "The system file
dialog"). A portal answer goes only to the app that asked, and only for a path the person picked. Since 0.8.8.1 the powerbox
above draws this same dialog too (its title names the app); what the app receives is unchanged: only the fd.

### Menus and revocation

- **Menus:** `wm.setMenus(id, menus)` in an isolated app serializes the menus (with an id per item)
  and sends them through the broker; lord-server puts them on that app's window and the theme shows
  them in its menu bar. When an item is chosen, lord-server notifies the app, which runs its
  `onClick`.
- **Live revocation:** when a permission is set to "Ask" or "Deny" in Settings → Privacy,
  lord-server notifies the app (which releases the camera/microphone with `onPermissionRevoked`)
  and turns the indicator off on the spot, without closing the app. For the microphone, it also
  closes the PipeWire stream (`maudio_close`) in the server: the `source-output` disappears at
  once.

### Microphone (read-only broadcast ring)

The microphone is opened by **lord-server**, not the app: with the permission at ALLOW, the broker
calls `maudio_open(1, …)` (`server/src/media/maudio.c`), which creates a PipeWire capture stream
and a ring in a sealed `memfd`. The broker passes the app a **read-only duplicate** of the fd
(`/proc/self/fd/N` opened `O_RDONLY`, over SCM_RIGHTS): the app can only map it `PROT_READ`.

It is a **broadcast** ring: lord-server writes (`wpos`) and, since the only consumer (the app)
reads with its own cursor and **never touches `rpos`**, the server frees the space itself
(`maudio_mic_drain`, advances `rpos` up to `wpos`) so the ring doesn't jam. The app follows `wpos`,
detects overruns (`wpos - cursor > size`) and reads only the most recent data. The app never opens
PipeWire nor sees the device fd. `lord.broker.micLevel()` returns the RMS (0..1).

![live microphone level in the isolated app](privacy-microphone-level.png)

Tested on VM 122: with real audio coming in through the capture, the recorder's level bar moves;
on pressing "Stop" or on **Denying** the permission in Settings, lord-server's `source-output`
disappears and the bar and the orange dot go off.

![denying the microphone closes the capture](privacy-microphone-revoked.png)

## The sandbox (`server/src/sec/sandbox.c`)

Our own code, without bubblewrap, flatpak or firejail. It uses kernel 6.12 features directly:

- **Landlock** (ABI up to 6): read-only access to the package folder, the "app host", the fonts
  (LordOS and `/usr/share/fonts`) and the libraries; read and write only to
  `~/.local/share/lordos/appdata/<id>`; nothing else from `$HOME`. TCP rules and scoping of
  abstract unix sockets and signals (`LANDLOCK_SCOPE_*`).
- **seccomp-bpf**: an **allow list** of syscalls, applied to every thread (`TSYNC`). The dangerous
  ones are left out by definition: `ptrace`, `mount`, `kexec`, `bpf`, `perf_event_open`,
  `keyctl`/`add_key`, `init_module`/`finit_module`, `execve`…
- **Sockets**: Wayland and the broker are already connected before the sandbox, so the app **can't
  open new unix sockets** nor `socketpair` (Landlock ≤ 6 doesn't filter `connect` to named unix
  sockets: this way it can't reach the session bus, `cups.sock` or `wayland-0`).
- **The network**: `lord-server` runs without root, so it **can't** create a network namespace
  (`unshare(CLONE_NEWNET)` needs `CAP_SYS_ADMIN`). Decision: the app stays in the machine's netns,
  and **without the `network` permission** seccomp rejects `socket(AF_INET/AF_INET6)` and Landlock
  (ABI ≥ 4) denies it TCP `bind`/`connect`. With the permission (declared **and** granted, decided
  at launch), they are allowed. On top of that, `lord-netperm`'s cgroup BPF programs enforce the
  app's firewall rules in the kernel (defense in depth, see `FIREWALL.md`), and traffic is
  attributed by the scope's name.
- **`no_new_privs`**, all capabilities dropped (empty `capset` + `PR_CAPBSET_DROP`).
- Its own **cgroup v2**, `app-lordos-lpk-<id>.scope`: `memory.high` 192 MB, `memory.max` 512 MB,
  `cpu.max` one core.

If something is missing in the kernel (old Landlock, missing controller, no delegation), it is
reported in the log and the sandbox goes on without that part; the app starts anyway.

A packaged app's companion has a sandbox of its own, `sandbox_exec_companion`, which unlike this one fails closed as a whole: [PACKAGED-APPS.md](PACKAGED-APPS.md).

### The malicious app test (`tests/lpk-evil`, in its own process)

The app declares **zero** permissions and tries everything when it opens. Session log (VM 122,
with `lord-sessiond`):

```
lord-server: app 'evil' lanzada como proceso aislado
sandbox[evil]: cgroup=1 landlock-fs=1 landlock-net=1 seccomp=1 nopriv=1 nocaps=1 net=no
```

| Attempt | Result |
|---|---|
| read `~/.ssh/id_rsa` | blocked (the broker only serves the app's folder; Landlock hides it anyway) |
| read `~/.config/lordos/settings.json` | blocked |
| write outside its folder | blocked |
| silently read the clipboard | blocked (no `clipboard` permission; a paste needs the person's keys, seen by the compositor, not by the app) |
| open `/etc/shadow` | blocked |
| open a network socket, `exec /bin/sh`, `ptrace`, new unix sockets | blocked by seccomp (see `sandbox-test`) |
| open a device (`/dev/dri/card0`, `/dev/video0`) | blocked by Landlock (the app doesn't see `/dev`; the camera will arrive as an fd after consent). The VM has no `/dev/video0`: tested with the graphics card |
| the microphone without consent | without new unix sockets it can't reach PipeWire; through the broker, only with the `microphone` permission |

By contrast, the same app opened **in process** (the M7 mode) read `settings.json` and wrote
`~/.config/lordos/robado.txt`. That's why a package is now never evaluated in the theme's context
when app mode exists.

### The Sandbox Probe, on the user's own computer (0.8.5)

`build/sandbox-test` and the malicious app run on development machines. System Information → Checks →
**Run tests** does the same kind of check on any installed system: it starts the system package
`sysprobe` the way any isolated app starts, and in app mode `server/src/app/probe.c` (that package only)
takes the same sandbox and tries what must fail (the home folder, system files, the root cgroup, sockets,
`ptrace`, a user namespace, `mount`, `exec`), forks a child before the sandbox that takes the decoding
helpers' profile and tries what must fail there, and asks the broker for what it must refuse. The result
goes to lord-server as `BOP_PROBE` (only from that system package), which adds the process's
`NoNewPrivs`, `Seccomp`, `CapEff` and cgroup. It never gets a permission or a network grant; see
`BENCHMARK.md`, "Checks, part 2".

### `build/sandbox-test` (VM)

```
sandbox-test app: 14/14      appdata is writable; ~/.ssh, settings.json and $HOME are not; no network;
                             new unix socket and socketpair fail; the fd opened earlier works;
                             ptrace (also of another process), exec of /bin/sh and opening
                             /dev/dri/card0 fail (even if the user is in the video group)
sandbox-test net: 14/14      the same, but an AF_INET socket opens (network permission)
sandbox-test helper: 17/17   see "Helpers" below
```

## Cleaner's delete

Cleaner is the only place in LordOS that deletes a file outside the Trash (approved by the maintainer on 2026-10-30;
`CLEANER-SECURITY.md`). It runs in `lord-server` as the session user, only for a file a scan found under a `regenerable`
rule's fixed root, from a plan the user confirmed, with a confirmation that says it can't be undone. JS can't name a path,
`lord.fs` gained nothing, and the scans stay on this machine. Its history keeps counts and sizes, never a path. Three closed
admin actions clean the operating system's own files, for administrators (`clean-journal`, `clean-apt-cache`, `clean-var-tmp`).

## Authentication for Linux apps (0.8.8)

A Linux app that needs root usually runs `pkexec`, whatever desktop it is on, and an update of a launcher
installed from a `.deb` is the common case. pkexec needs polkit and an **authentication agent**: the
program that asks for the password. Without one it stops with error 127. Since 0.8.8 `lordos` depends on
`polkitd` and `pkexec`, both are on the images, and `lord-server` is the session's agent. It adds no
admin action and nothing of it runs as root: the admin helper's closed list is not involved, `lord-server`
stays the session user, and the only privileged program is polkit's own setuid helper.

| Step | What happens |
|---|---|
| The app runs `pkexec` | `/usr/bin/pkexec` is `lord-pkexec`, no privilege and no secret (the real one, diverted, is `/usr/bin/pkexec.distrib`) |
| | With no terminal, or with `--disable-internal-agent` among pkexec's own options (0.8.9.6.3), it asks `lord-server`, on `$XDG_RUNTIME_DIR/lordos-pkagent.sock` (mode 0600, `SO_PEERCRED`), to answer for its parent, then becomes the real pkexec with the same pid, arguments and environment. From a terminal without that option it asks nothing: pkexec's own text prompt answers |
| | `lord-server` accepts only the caller itself or the caller's parent, of the same user and of this desktop session (`pk_ask_ok`), and calls polkit's `RegisterAuthenticationAgent` for that process and start time. This registration ends 5 s after its request does (2 minutes if none came) |
| An app the launcher starts | Right before the exec, the launcher's child asks the same socket for itself (`keep <pid>`, `hw/pkclient.c`): registered for that process's life, so an app that asks polkit over D-Bus gets this prompt too (0.8.9.6.3) |
| polkit calls `BeginAuthentication` | Only from the bus name that owns `org.freedesktop.PolicyKit1`, and only for a process registered here (pid and start time, `pk_reg_find`) with an action id. The session draws the prompt in the `system` layer |
| The password is typed | See below |
| Enter | `lord-server` starts `/usr/lib/polkit-1/polkit-agent-helper-1`, writes the cookie and, when PAM asks, the password, once, to its stdin. The helper checks it and tells polkitd by itself |

**Why per process.** polkit finds a session's agent by asking logind which session a process belongs to, and
that answer comes from the cgroup: LordOS's apps live under `lordos.service`
([Root-owned app scopes](#root-owned-app-scopes)), so for them `sd_pid_get_session` and `sd_pid_get_owner_uid` both fail.
A logind session of the user doesn't help while the apps stay there, and moving the tree under
`user.slice` would move the firewall's BPF attachment, the Monitor and every scope. The process-scoped registration is polkit's
own (`pkttyagent --process` uses it). It has one effect worth knowing: such a process is not "active" for
polkit, so `allow_active` actions still ask, as they did. Nothing changes for what didn't use an agent.

**Who gets it (approved on 2026-11-29, [#293](https://github.com/lordbasex/LordOS/issues/293)).** Three kinds of process,
all of this user and of this desktop session (lord-server's cgroup tree: the apps' scopes, the Terminal's, its own; or the
user's own service manager, where some apps move themselves). A login that isn't this desktop, such as ssh or a text
console, is refused: its commands are no business of the screen.

- pkexec's caller when there is no terminal (an app's menu item).
- pkexec's caller in a terminal when pkexec was told `--disable-internal-agent`: that option turns its own text prompt
  off, so before 0.8.9.6.3 nothing answered ("No authentication agent found"). The options are read as pkexec reads
  them (`pkexecargs.c`): only before the program, never the program's own arguments.
- A Linux app the launcher starts (not a restricted one, whose view has no session sockets, nor a Flatpak app): udisks2,
  NetworkManager, PackageKit and the rest see a D-Bus caller, and polkit finds the agent for it by that caller's process.
  So the process the launcher started is covered; what it starts in turn is not, unless it goes through pkexec. polkit's
  other kind of registration, an agent for a logind session, can't help: LordOS's processes are in no session logind knows.

Nothing else changed: the same prompt, the same keys, the same refusals. No admin action, D-Bus policy or root helper was
added. When polkitd restarts, the apps' registrations are made again; lord-pkexec's are dropped (their pkexec already failed).

**What the prompt says.** The app's name comes from the root-owned scope of the process that asked
(`appid_of_pid`), which an app can't claim; a process outside any app scope shows its command name, which it chose itself. The message,
with the command and the target user, and the action id come from polkitd. All of it passes through `pk_clean`, which removes
control, bidi and invisible characters, so a command line can't reorder itself.

**The password.**

- Keys from this computer's input devices (the evdev fds `lord-sessiond` lends only while the session is on the monitor) reach
  `pkagent_key` in `main.c` before JavaScript, any input method or a Wayland client. While a prompt is open
  nothing else receives them, and a key held down before it opened still gets its release.
- They are stored in one page that is `mlock`ed, `MADV_DONTDUMP` and `MADV_DONTFORK`, wiped right after the single write to the
  helper, on a wrong password and on cancel. Nothing is logged. PAM's messages are not shown.
- JavaScript receives a character count to draw dots, and `lord.polkit` has one function, `cancel`. It has no way
  to read the field or to submit it: only a physical Enter does.
- Keys from the remote desktop, screen sharing and the on-screen keyboard are dropped while a prompt is open. A session that doesn't hold
  this computer's input devices (one not on the monitor) says so and can only be cancelled.
- A one-time code or any second PAM question is treated as a failure: there is no second question in this prompt.
- An account with no password (the live system, the OVA's setup session) answers with Enter. An Enter on an empty field costs no try.
- Three wrong passwords end the request; Esc or Cancel at any time.

**What it doesn't cover.** A process of the session that keeps group `input` can read `/dev/input` itself, so this prompt keeps keys away from Wayland clients and JavaScript, not from such a process. A program that asks polkit directly over D-Bus
finds this agent only when the launcher started that very process (above); a program started from a terminal, a child an
app starts, a D-Bus-activated service or a Flatpak app still finds none. An app with the
"no access to your files" or a device restriction runs in a user namespace, where setuid programs have no effect, so
pkexec fails there as it always did. A remote viewer sees the prompt and the number of dots. `pkexec` in a terminal is
left alone unless told `--disable-internal-agent`: it finds the terminal and uses its own text prompt. As on any desktop, an app running as you
can draw a window that looks like a prompt: this one is above every window, and the password belongs in it only when you
asked for what it names.

Size: `polkitd`, `pkexec` and their polkit and duktape libraries come to about 1.1 MB installed on Debian 13 (1122 KB by the packages' `Installed-Size`); the images already had `polkitd` through `rtkit`, so there they add `pkexec` and its agent library, 132 KB.

## Decoding helpers: `sandbox_apply_helper`

A single sandbox for all of LordOS, no copies: the helpers that decode untrusted data
(`lord-media`: video, photos, camera; `lord-doc`: Poppler and libarchive; and the other helpers:
`lord-maild`, `lord-vault`, since 0.8.7 the network reader `lord-lan`, since 0.8.5 the blocklist downloader `lord-fetch` and the package
engine's TLS relay `lord-tls`, since 0.8.6 LordBench's `lord-bench`, and since 0.8.7 Cleaner's
scanner `lord-clean` and Remote Desk's `lord-rdesk`, since 0.8.8.5 Machines' display helper `lord-vmdisplay` (QEMU's D-Bus display protocol), since
0.8.8.7 `lord-sftp` (the Terminal's Files mode) and `lord-sql` (Databases), and since 0.8.8.8 `lord-screencast`, the PipeWire stream of a screen or a
window shared with a Linux app, which gets its PipeWire connections already connected and adds only the `timerfd_*` calls) use
`sandbox_apply_helper(const SandboxHelperCfg *cfg)` from `server/src/sec/sandbox.h`:

```c
SandboxHelperCfg cfg = {
    .name = "lord-doc",                     /* cgroup scope */
    .ro_paths = (const char *[]){ "/usr/share/fonts", NULL },
    .ro_dir_fds = NULL,                     /* already-open folders, read-only (-1 at the end) */
    .rw_dir_fds = (int[]){ workfd, -1 },    /* already-open folders, read and write */
    .extra_syscalls = (int[]){ SYS_kcmp, -1 },
    .allow_ioctl_classes = SANDBOX_IOCTL_DRM | SANDBOX_IOCTL_DMABUF,
    .mem_max_mb = 512,
};
sandbox_apply_helper(&cfg);                 /* SANDBOX_HELPER_DIR_FDS says the fds exist */
```

- **No network and no new sockets**: `socket`, `socketpair`, `connect`, `bind`, `listen` and
  `accept` fail with EPERM; the channel to `lord-server` arrives inherited (`sendmsg`/`recvmsg`
  still work).
- **No `execve`/`execveat`**. **Threads only**: `clone` only with `CLONE_THREAD`; `clone3` → ENOSYS
  (glibc falls back to `clone`, which can be filtered by flags).
- **TSYNC**: the filter also reaches threads that already existed (VA-API, drivers). If seccomp
  can't be applied, the helper exits (`_exit(70)`): it **fails closed**. If Landlock is missing
  (Raspberry Pi's own kernel; the LordOS Pi image ships its own build with Landlock, see
  `RASPBERRY.md`, "The LordOS kernel"), it goes on with seccomp and warns.
- **Files**: nothing except `ro_paths` and the folders that arrive as fds (`rw_dir_fds`: write,
  create files, folders and links, and delete files, **without truncating**).
- **ioctl by class** (`allow_ioctl_classes`): only types `'d'` (DRM/VA-API), `'V'` (V4L2, Pi 5)
  and `'b'` (DMA-BUF sync), filtering the `_IOC_TYPE` byte of the ioctl number; never a generic
  ioctl nor `TIOCSTI`. The helper can't open `/dev`: it receives the fds of the devices
  `lord-server` opens.
- **`kcmp`**: only if requested in `extra_syscalls`, and only to compare fds **of its own process**
  (`pid1 == pid2 == getpid()`, the pid is known when the filter is built). Mesa needs it
  (`os_same_file_description` dedups DRM fds); with another process it gives EPERM.
- The base list also includes `mkdirat`, `symlinkat`, `linkat`, `unlinkat`, `fchmod`,
  `utimensat`, `fstatfs`, `eventfd2`, `pipe2`, `getcwd`, `umask`, `fadvise64`, `memfd_create` and
  `ftruncate`; the ones that only exist on x86-64 go under `#ifdef`. Whatever extra a helper needs
  (`getcpu`, `membarrier`, `sched_getparam`, `futex_waitv`…) goes in `extra_syscalls`, which can
  never re-enable `clone`, `socket`, `connect`, `bind`, `execve` or `ioctl`.

`sandbox-test helper` (17/17): new socket, `connect` to `/run/user/1000/wayland-0`, `bind` and
`socketpair` fail; `execve` and `fork` fail; `clone3` = ENOSYS; a new thread works; a thread
created **before** the filter can't `exec` or `fork` either (TSYNC); writing inside `rw_dir_fds`
works, truncating there and writing outside fail; `/etc` can't be read; the fonts can; `kcmp` with
itself works and with the parent gives EPERM; `ptrace` fails.

## Per-app cgroup and delegation (`server/src/sec/cgroup.c`)

`lord-server` runs without root; to create the apps' scopes it needs a **delegated cgroup
subtree**. `lord-sessiond` prepares it (see [SESSIONS.md](SESSIONS.md)):

1. `lordos.service` has `Delegate=yes`.
2. At startup, `lord-sessiond` moves itself to the `supervisor` leaf (`cgroup_service_init`): the
   service root is left without processes and can enable `cpu memory pids` for its children
   (cgroup v2's "no internal processes" rule).
3. For each session, `cgroup_delegate_session(uid, gid)` creates `lordos-session-<uid>/server` and
   puts the user's `lord-server` there. **Update:** the subtree is no longer chowned to the user;
   it stays root's.
4. **Update:** the app scopes (`app-lordos-lpk-<id>.scope`, `app-lordos-<id>.scope`,
   `app-lordos-media.scope`…) are created by `lord-sessiond` on request and are root-owned, so an
   app can't leave its scope. See [Root-owned app scopes](#root-owned-app-scopes).

Measured on VM 122 (two users, `lord` on the monitor and `bob` from the browser):

```
Unit lordos.service (/system.slice/lordos.service):
├─supervisor
│ ├─16249 lord-sessiond
│ └─16570 lord-server --headless 1280x800 --greeter …
├─lordos-session-1000
│ ├─app-lordos-lpk-evil.scope
│ │ └─16366 lord-server --app evil
│ ├─server
│ │ ├─16254 lord-server --headless 1280x800 --user lord …
│ │ └─16256 lord-server --headless 1280x800 --user lord …
│ └─app-lordos-featherpad.scope
│   └─16401 featherpad
└─lordos-session-1001
  └─server
    ├─16520 lord-server --headless 1280x800 --user bob …
    └─16524 lord-server --headless 1280x800 --user bob …
```

`app-lordos-lpk-evil.scope`: `memory.high` 201326592, `memory.max` 536870912, `cpu.max`
`100000 100000`. Without delegation (for example a standalone `lord-server` run with sudo, during
development) the apps run without a scope, with a warning.

## Permissions (per-app prompts)

- **First-time prompts**, drawn by the system, never by the app:
  "**"App" wants to use the microphone — Allow / Don't Allow**". For an isolated app, the request
  arrives through the broker and the session draws the prompt (`sdk/privacy.js`, `__lordBroker` →
  `PermissionPrompt` → `lord.broker.resolve`).
- **Where they are stored:** per user, in `~/.config/lordos/permisos.json`, a file the app **can't
  write**: it is on the `lord.fs` deny list (`js_sys.c` `resolve_target` and `fsops.c`
  `fsops_protected`), like `settings.json`, and outside what Landlock lets the app process see.
  The state is handled by `server/src/sec/perms.c`; the lookup is O(1).
- **Manifest:** an app declares `permissions`. The installer and the Store show them, and an app
  can't obtain a permission it didn't declare (for example, `network` is only granted if it is
  declared **and** allowed).
- **Revoking** in Settings → Privacy applies at once to the camera and the microphone: the app is
  told (`revoke`), `lord-server` kills the camera's `lord-media` and closes the microphone stream,
  and a camera video that records sound stops (see [Menus and revocation](#menus-and-revocation)).
  Other permissions apply to the next request. The network permission is applied when the app
  starts (its scope's rules), so a change reaches a running app the next time it is opened.
- **Firewall restrictions** (Settings → Privacy → App network access) are stronger than any
  permission: a restricted app is refused without a prompt even if it was allowed before, and
  restricting a running app takes its camera and microphone away at once, like revoking. See
  [FIREWALL.md](FIREWALL.md#non-network-restrictions).
- **Network rules by app** (Settings → Privacy, or "Allow / Block this domain" in Monitor →
  Network): allow or block an exact domain, `*.domain`, an address or a network, optionally with a
  port and protocol, and an app default of "allow all" or "block all except the rules". The most
  specific rule wins. Domains are matched with the names the **system resolver** returned: an app
  that resolves names with its own encrypted DNS (DNS over HTTPS inside a browser, for example)
  can't be matched by name, so for it only address and network rules, its default and its
  restrictions apply. See [FIREWALL.md](FIREWALL.md#rules-by-app-settings-and-monitor).

Permissions: `files`, `clipboard`, `notifications`, `network`, `camera`, `microphone`, `screen`,
`listen`, `usb`, `bluetooth`, `apps`. Not for a manifest or the broker: `shortcuts` (0.8.8.8), a Linux app
(known by what lord-server checks it is, never by the app_id it sets: `flatpak:<app id>` or `program:<path>`) or
Machines' VM window taking ❖, ⌥Tab and the rest while in front, asked once and listed under Keyboard shortcuts with
that identity under its name; ❖Esc always gives them back ([WAYLAND.md](WAYLAND.md), "Keyboard shortcuts inhibit").
Also not for a manifest or the broker: `idle` (0.8.9.5, approved by the maintainer 2026-11-22), an app that wants to be
told when the person is away from the computer (`ext-idle-notify-v1`): a Linux app by the same checked identity, an
isolated LordOS app by its id, asked once by lord-server's own prompt, never granted without it, listed under Away from
the computer; a denied app is never told ([WAYLAND.md](WAYLAND.md), "Idle notifications").
Nor `vr` (0.8.9.5, approved by the maintainer 2026-11-22): a Linux app that wants to drive a VR headset's display through
a DRM lease (`drm-lease-v1`): only by the identity lord-server checked, never for a sandboxed or isolated app or
Xwayland, and only for connectors the kernel marks non-desktop (never a monitor). lord-server's prompt offers Don't
allow, Allow once (not saved) and Always allow; listed under VR headsets. The lease is revoked when the app lets it go,
the decision is taken back, the headset is unplugged or the screen locks ([WAYLAND.md](WAYLAND.md), "DRM leases").

**One permission starts allowed** (since 0.8.9.5, approved by the maintainer 2026-11-22, GitHub #219): the built-in
Screenshots app's `screen`. Pressing Print Screen, ❖⇧3, ❖⇧4 or ❖⇧5 is the person asking for the capture, so it is not asked
again. It is a default under the saved decisions, not a decision written for anyone (`perm_builtin_default` and
`perm_get_builtin` in `server/src/sec/perms.c`): only for the id `screenshots` (no package may take it) and only the
`screen` permission (its microphone is still asked), read only by the desktop's own contexts (`js_media.c`'s check and
`lord.perms.get`), never by the broker. Settings → Privacy → Screen lists Screenshots with **Allow** and **Don't Allow**;
a "Don't Allow" saved there wins and stays, and the "no screen capture" restriction of LordOS's built-in apps still
refuses it before any permission. Settings → Privacy also lists every built-in app whose manifest declares a permission,
before it ever asked.

The default changes nothing for **protected windows**: they are painted as the protected fill (black up to 0.8.9.5; see "Protected windows" below) by lord-server itself in every capture
of the screen or of an area, in screen recordings, in a shared screen or window and on the remote desktop, and
Screenshots never captures a protected window alone (its window capture is refused, `media.protectedWindow`). Passwords' window, the
on-screen keyboard, a window marked with "Protect the front window" and a Linux window marked so are protected; the lock
screen is another process that a capture of the desktop never sees.

**A password is never captured** (the maintainer's rule, 2026-11-22). Every password surface LordOS draws is protected:
every password field (`TextInput secure`, `sdk/components.jsx`: Wi-Fi, VPN, SSH and Terminal servers, Cloud, Mail,
Users, Sharing, the remote desktop, Databases, Backup, Passwords and the login and lock screens), the keyring's unlock
prompt (`sdk/vault.js`) and the administrator prompt a Linux app asks for through polkit (`sdk/hardware.jsx`, whose dots
count the keys), these two whole. LordOS's own administrator actions ask for no password (`admin.c` checks the session
user's group). A field is the protected fill in every capture of the screen or an area, in recordings, on the remote desktop and in
shared screens, and the window that holds it is refused captured alone while it does. While anything protected is on
screen, a remote desktop viewer is composed on the CPU and a visitor of the screen-sharing API can't type into LordOS's
own windows (`share_key_protected`), as for any protected window. See "Protected windows" below and [MEDIA.md](MEDIA.md).

| | |
|---|---|
| ![prompt requested by an isolated app](privacy-prompt-broker.png) | ![microphone in use](privacy-indicator-broker.png) |
| The legitimate test app (`tests/lpk-legit`), in its own process, asks for the microphone: the system draws the prompt | After "Allow": it records and the orange dot appears; the decision stays in `permisos.json` |

### Settings → Privacy

A menu with a row per thing an app can reach (docs/SETTINGS-MENUS.md): Screen, Camera, Microphone, Files and folders,
Clipboard, Remote control, Keyboard shortcuts, Open other apps, USB devices, Bluetooth, Virtual reality (once a program
asked), Network, Network rules, Blocklists, Network activity, Notifications, Icon by the clock, When you're away and
History. A row says how many apps it lists, and has an orange dot while the camera or the microphone is in use; its page
lists those apps with an Allow / Ask / Deny control (`apps/settings/Privacy.jsx`). Another app or notice opens a row with
`wm.open('settings', { args: { section: 'privacy', page: 'camera' } })`. The **Monitor** puts its sections in Network,
Network rules, Blocklists and Network activity through `registerPrivacySection({ id, row, Component })` from
`@lordos/sdk`, without touching the page; without `row`, a section gets a row of its own (`group`, `icon`, `label`).

![Settings → Privacy](privacy-settings.png)

### What is captured now: the capture indicator

(Since 0.8.9.5, 2026-11-22; before it, a green dot for the camera, an orange one for the microphone and a red pill per screen
share.) While anything captures the screen, the camera or the microphone, a **green pill** stays by the clock in every
theme (where `<PrivacyIndicators />` is: Flow's menu bar, the Classic taskbar — also on the side, where the
other status items are left out — Workspaces' status cluster and Luna's taskbar). A community theme can't hide it: with one, the pill is always in
each display's corner. Its glyph says what, system-wide:

| Captured now | Glyph |
|---|---|
| the screen (a share, a window, a screenshot just taken) | a display |
| the microphone | a microphone |
| the camera | a video camera |
| the screen and the microphone | a display with a microphone badge |
| the camera and the microphone | a camera with a microphone badge |
| the screen and the camera (with or without the microphone) | a display with a camera badge |

Clicking it opens a panel with **one row per app**: its icon, its name and what it captures (screen, a window, screens and
windows, camera, microphone; "may use your mouse and keyboard" for a share with input). **Stop sharing** ends a screen
share by its own path (`lord.share.stop`, `lord.portal.castStop`). **Turn off for this app** turns off the camera and the
microphone: for a native or `.lpk` app its permission (`perms.set(app, perm, 'deny')`: an isolated app loses the device at
once, a native app's `lord.media` sources close), for a Linux or Flatpak app the firewall's restriction (`no-camera`,
`no-mic`, `no-screen`: lord-server's PipeWire guard closes its streams within a second and keeps them closed). A native
app's camera shows a live preview from its own `lord.media` source. The footer opens Settings → Privacy. The screen
reader reads the item as "Screen and microphone in use" and so on.

It is a security indicator: **there is no setting to hide it**. A screen share's frames wait for it (`lord.share.shown`,
`lord.portal.castShown`), and a share of the screen-sharing API ends if every indicator leaves. While a window is full
screen, a small copy of the pill stays in the top right corner of each display, in the `notification` layer.

Where it knows from (`sdk/capturemodel.js`, `sdk/capturestatus.jsx`, `server/tests/capture_model_test.mjs`):

| Source | Screen | Camera | Microphone |
|---|---|---|---|
| The screen-sharing API (`sdk/share.js`) | per app | — | — |
| The ScreenCast and Screenshot portals (`sdk/screencast.jsx`; lord-server tells screens from windows) | per app, or "an unknown program" | — | — |
| `lord.media` in native apps (`sdk/media.js` → `markDeviceUse`) | — | per app, with a preview | per app |
| The broker, for isolated `.lpk` apps (`device` events) | — | per app | per app |
| The PipeWire guard (`server/src/sec/pwguard.c`, hw event `capture-use`) | a stream linked to a shared screen | a stream linked to a camera | a stream linked to a microphone |
| A camera opened directly (`server/src/hw/camuse.c`, hw event `camera-use`; since 0.8.9.6.2, looked up off the drawing thread since 0.8.10.6) | — | a process holding a `/dev/video*` device: a web app's web process, a V4L2 Linux app | — |

The PipeWire guard follows every link from a capture node (a microphone, a camera, lord-screencast's screen) into a
capture stream, and names the stream's owner as it does for the restrictions: the PID's cgroup and the launcher's scope,
a Flatpak app by its sandbox, and a PulseAudio client's own word (`application.process.id`) always checked against the
connections it really holds. lord-server's own streams are left out: they are the recordings and calls it makes for an
app, already shown under that app.

LordOS Studio's Noise Reduction is a filter inside PipeWire with a capture stream of its own, linked to the microphone
all the time but idle: the microphone opens only while something records "LordOS Noise Reduction", and that app is the one
shown. Up to 0.8.10.4 any sound played opened the microphone too (GitHub #403), and the indicator left that link out
always, so nothing said so; the sound reached only the local filter. The filter's file is fixed
(`server/tests/studio_voice_test.mjs` refuses the old one), and the guard now asks PipeWire whether that stream runs: if it
does for a second with nobody shown reading the filter, the microphone is shown in use by "The sound system (PipeWire)".
A PipeWire that was running before the update keeps the old file until the computer restarts, also over a sign-out (linger):
until then any sound played still opens the microphone. The Store asks for that restart; the update never restarts the
sound by itself, which would cut a call or a recording.

A camera opened directly (since 0.8.9.6.2): WebKit's web process opens the camera
itself (docs/WEBAPPS.md, "Cameras"), and so does a Linux app using V4L2, so neither passes the PipeWire guard. lord-server
watches every `/dev/video*` node with inotify (`IN_OPEN`, `IN_CLOSE`: a watch is on the inode, so an open inside WebKit's
sandbox counts too; no privileges, no device opened) and 300 ms after a change, and every 3 s while one is held, lists
the session user's processes with an fd on a video4linux device (`camera_scan_holders`; never lord-server itself or its
own helpers, already shown under their app), named by their cgroup as above. The row has no Turn off: nothing in LordOS
stands between such a program and the device, apart from the firewall's device rules.

Android's apps (in development; docs/ANDROID-CAMERA.md): the camera reaches them through lord-media, so the row "Android apps"
comes from lord-server's own hw event `android-camera` and is there exactly while the real camera is open for them. It has a
Turn off. Which Android app it is LordOS doesn't know.

When there is no verified app, the indicator (and only the indicator: never the restrictions, the portals' gates or the
restore token) still names it from what the kernel says (`sec/appid.h`, "only to show it"; since 2026-11-22):

- **A process that left its app's scope.** Chrome and Chromium move their browser process into a unit of the user's own
  service manager, and the audio service it starts afterwards is created there too. A process is created in its
  parent's cgroup and only root puts one into the session's scopes, so a process under `user@` with a child in an app's
  scope, or whose parent is in one, is that app's: "Google Chrome", its share and its microphone on one row. A unit's
  name under `user@` is never trusted; a process whose parent is lord-server is never called LordOS.
- **A pulse client in a sandbox of its own** (WebKit's in LordOS's web apps): the one app whose scope holds a process
  with the pid it claims, in another PID namespace, holding enough connections to pipewire-pulse; two candidates name
  neither.
- **The sound system's own processes** (pipewire, pipewire-pulse's modules, filter-chain, WirePlumber, by their exact
  unit and root-owned executable): "The sound system (PipeWire)".
- **The Terminal, a running machine:** "Terminal", "Machines — <the machine's name>".
- **Anything else:** "An unknown program (<executable>)", from `/proc/<pid>/exe`, or "an unknown program" when not
  even that is known; shown and never hidden, with nothing to turn off from the panel.

A program that opens an ALSA capture device itself, without PipeWire, is shown since 0.8.10.5 (`sec/alsacap.c`), as one that
opens `/dev/video*` itself is since 0.8.9.6.2 ("A camera opened directly" above). A capture stream that is linked but paused counts as in use. The remote desktop's viewers keep their
own notice (`RemoteBadge`, docs/REMOTE.md).

| | |
|---|---|
| ![prompt](privacy-prompt.png) | ![indicator](privacy-indicator-microphone.png) |
| System prompt (camera) | Before the capture indicator: the orange dot with the app recording |

## Protected windows

**Since 0.8.9.6** (approved by the maintainer on 2026-11-23, isolation layer 8 of the Whonix group, VIRTUALIZATION.md
§19; useful for any window). A protected window never appears in anything that captures the screen. On the physical
display it shows normally; in a capture it is an **opaque neutral fill** (`PAINT_PROTECT_FILL`, r = g = b) with a small
lock and the label "Protected window" in the person's language (`privacy.protectedCapture`, set by the shell through
`lord.media.setProtectedLabel`), in the window's exact box and corners: partly covered (what covers it still shows),
moved, scaled (the overview) or rotated, on any display of a capture of them all, on the CPU and the GPU paint paths.
Up to 0.8.9.5 the fill was plain black and the theme's title bar stayed visible; now the whole window is the fill.

### Who sets it

| Who | How | Can it be turned off? |
|---|---|---|
| A native app | `wm.open(app, { protected: true })`, or `"protected": true` in its manifest (Passwords) | No: locked (`protectLocked`, `sdk/protectmodel.js`) |
| A native app, later | `wm.setProtected(id, true)` (System Information while serial numbers show; Screenshots' "Protect the front window") | Yes, `wm.setProtected(id, false)`, unless locked (`{ lock: true }` locks it) |
| Machines | a machine with the anonymity profile (`isProtectedMachine` in `apps/machines/meta.js`, the one question every call site asks: machine.json `profile_lock: "anonymity"` from `lord.vm.list()`, app.json `profile`, a Whonix group, or its own window already protected): its window and its apps-mode windows open protected and locked, and `lord.vm.protect(session)` | No |
| A built-in isolated app | its manifest's `"protected"` (`sdk/wayland.js`) | No |
| A Linux app (Wayland or X11) | never by itself: no Wayland or X11 protocol asks for capture exclusion, and LordOS adds no trust in a client's word | — |

The SDK puts the flag on the window's frame node (`WindowShell`'s visible box, `wm.frameNode`) and on its content node
(`AppHost`, which also covers full screen and picture-in-picture); the engine keeps it in `Node.protect`
(`lord.setProp(id, 'protected', bool)`). Password fields and the keyring and polkit prompts are protected nodes too.

### Every path where pixels leave the compositor

The rule is enforced at the lowest common point, so a new path can't forget it: **every picture of the screen that
leaves lord-server is painted in capture mode, or is a copy of one that was.** Capture mode (`paint_capture_mode`,
`server/src/ui/paint.c`) is the one place where a protected node becomes the fill (`paint_node_body`, and `tf_paint` for
a transformed one); a transformed subtree that holds a protected node is always painted again in a capture, never taken
from the raster the screen's frames cached (that raster has the real pixels: before 2026-11-23 a capture during the
overview reused it).

| Path | Where | How it is covered |
|---|---|---|
| Screenshots, `lord.media.screenshot` (whole screen, a display, an area) | `media/capture.c` `media_screenshot` | `paint_capture` (and `wl_paint_fullscreen` in capture mode: a protected full screen is the fill on its own display only) |
| A window alone (Screenshots' window capture, `until`) | `paint_capture_until` | refused with nothing painted when the window is, holds or is inside a protected node (`media.protectedWindow`) |
| Screen recording, the remote desktop (`mirror_frame`), the screen-sharing API (`share.c` takes the mirror's frame) | `main.c` `present_cpu`/`present_memory` → `media_composed` | while any protected node exists, a second canvas painted in capture mode (repainted where the frame changed) is what leaves; with none, the frame itself (no cost) |
| The GPU's read-back for remote viewers | `main.c` `out_present` | never sent while a protected node exists (`!media_protected_count()`); `cpu_switch` moves the session to the CPU path at the next frame |
| ScreenCast portal, a screen or a window (`lord-screencast`), and the chooser's thumbnails | `cast/cast.c` `paint_source`, `cast_thumb` | `paint_capture` / `paint_capture_node`: a protected window shared alone is the fill only |
| Screenshot and PickColor portals | `ui/portalshot.c` → `cast_still` | the same painting as a share |
| Wayland popups and full screen of a protected Linux window | `wl/wl.c` `wl_paint_popups`, `wl_paint_fullscreen` | the fill (`paint_protected_fill`) in capture mode |
| A media source's own pixels: `lord.media.saveImage`, `copyImage`, `pixels`, `ocr`, `crop`, `resize`, `rotate` | `ui/js_media.c` | `media_src_exportable`: refused (`media.protectedWindow`) for a source shown in a NODE_MEDIA inside a protected node (minimized too), or marked by its owner; once found, it stays marked |
| A machine's picture: the card picture (`lord.vm.snapshot` → `thumb.png`), `lord.vm.screenshot`, `lord.vm.record` (and a recording already running), a snapshot's picture (`lord.vm.snapTake`) | `ui/js_vm.c` `pic_out_ok` | refused for a protected session (`lord.vm.protect`, one way; it also removes the old `thumb.png`) or a picture shown in a protected window; the Machines window doesn't ask, and the library card never shows a protected machine's `thumb.png` |
| Remote Desk's card picture (`lord.rdesk.snapshot`) | `ui/js_rdesk.c` | `media_src_exportable` |
| Window switcher, overview and Dock previews | painted live on the local screen | shown normally on the display, the fill in any capture of it (they are nodes of the same tree) |
| A protected source's picture in any window (defense in depth) | `ui/paint.c` | in capture mode a NODE_MEDIA whose source is marked protected (`media_id_protected`: `lord.vm.protect`, or found in a protected window) is the fill whatever window holds it; it counts as protected for the remote desktop's CPU path (`media_protected_count`) and its window is refused alone |

Not a capture path of the compositor: `lord-rdesk` shows *another* computer's screen; X11 apps under Xwayland can read
each other's windows (never a Wayland or LordOS window); the DRM device is the session's alone and a restricted app is
denied the framebuffer device.

### Tests

- `build/engine-test`: `test_capture_protected` (the fill, what covers it, the window refused alone),
  `test_protected_transform_cache` (a protected window under the overview's cached scale and its own cached rotation),
  `test_protected_label` (the lock and label inside the box, never outside; the label cut and cleaned),
  `test_protected_media` (a protected machine's picture inside an unprotected window: the fill, through a cached
  transform too, its window refused alone) and
  `test_protected_fuzz` (300 random scenes: places, overlaps, radii, a protected frame or only its content, its own scale,
  rotation and opacity, the overview's scale, a blurred panel over it, the drag layer, the CPU and GPU paths with their
  caches filled first; each captured whole at 100, 125, 150 and 200 % and at an offset, each window as Screenshots'
  `until` and shared alone: no capture may hold one protected pixel). `test_damage_fuzz` and `test_damage_pipeline`
  unchanged.
- `tests/protected_headless.sh` (run by `make test`): a headless `lord-server-test` with the real Flow opens
  Calculator protected and Notes beside it; the test hooks (`frame`, `testhooks.h`) write the display's picture, a
  screenshot, the remote desktop's frame, the Screenshot portal's still and each window shared alone, and
  `tests/protected_check.py` wants Calculator drawn on the display and the fill everywhere else, Notes identical.
- `tests/protect_model_test.mjs`: the flag (`sdk/protectmodel.js`: open, reopen, lock, the label) and Machines'
  `machineProtected` and `machineProtectedOf` (the list entry and app.json together, the home window).

| On the display | In a screenshot | What the remote desktop gets |
|---|---|---|
| ![screen](protected-window-screen.png) | ![screenshot](protected-window-capture.png) | ![remote](protected-window-remote.png) |

## Performance (VM 122, 4 vCPU, CPU without GPU)

| | In process (M7) | Isolated process (`--app`) |
|---|---|---|
| RSS | whatever its JS weighs: it shares React, SDK and engine with the session (~54 MB the whole session) | **13.7 MB** per app (5 measurements: 13.7–13.9 MB) |
| Startup until the app is loaded | evaluating `app.js` (milliseconds; not measured separately) | **76–194 ms**, median 106 ms (of which ~60 ms is React + SDK + app) |
| `sandbox_apply()` | — | 0.89 ms |
| Compositor frames with the app hung (`kill -STOP`) | — | unchanged: layout 0.56 → 0.54 ms, paint 52.7 → 49.3 ms, same frames |

- The compositor never waits for an app or the broker: the broker socket and the Wayland
  connection are served in the main `poll` only when there is data. With the app stopped, the
  window keeps its last frame and the rest of the desktop responds normally
  (![app stopped](privacy-app-stopped.png)).
- Permission checks are O(1) (`perm_get`, in-memory table).
- The high paint time (≈50 ms) comes from this VM's CPU path when moving the mouse with QMP; it is
  the same with or without isolated apps.

## Files

| Path | What it is |
|---|---|
| `server/src/app/appclient.c` | `lord-server --app <id>`: Wayland client, sandbox, engine |
| `server/src/app/appspawn.c` | launch the isolated app with its broker (validated id) |
| `server/src/sec/brokersrv.c`, `broker.h` | broker, server side |
| `server/src/ui/js_broker.c` | broker, app side (`lord.fs/clipboard/broker` of the app process) |
| `runtime/app-host.js` | the "app host" (React + SDK + `app.js` loader); applies theme/language live |
| `sdk/powerbox.jsx` | the open/save dialog (powerbox) and `fs.openFile`/`fs.saveFile` |
| `server/src/sec/sandbox.c` | Landlock + seccomp + network + no_new_privs + capabilities; `sandbox_apply_helper` |
| `server/src/sec/cgroup.c` | per-app scopes and delegation of the session subtree |
| `server/src/sec/perms.c` | per-app permissions, `permisos.json` |
| `server/src/ui/js_sec.c` | `lord.perms`, `lord.sign` and `lord.broker.resolve` |
| `sdk/privacy.js` | prompts, what camera and microphone are in use, `registerPrivacySection`, `requestPermission` |
| `sdk/capturestatus.jsx`, `sdk/capturemodel.js` | the capture indicator by the clock (screen, camera, microphone) |
| `server/src/remote/cgsup.c` | the root placement service on `/run/lordos/cgroup.sock` (child of `lord-sessiond`) |
| `server/src/sec/brokercam.c`, `broker_int.h` | the camera of isolated apps, server side (ring, ACK validation, powerbox saves, revoke) |
| `server/src/ui/js_brokercam.c` | `lord.media` (camera) inside the app process |
| `tests/lpk-legit` | also: camera, photo/video through the powerbox, «New window» |
| `apps/settings/Privacy.jsx` | Settings → Privacy |
| `tests/lpk-evil`, `tests/lpk-legit` | test apps (malicious and legitimate) |
| `server/tests/sandbox_test.c` | sandbox tests (app, network, helper) |
| `server/src/sec/brokermail.c`, `server/src/ui/js_brokermail.c` | lord-maild for the isolated Mail, Calendar, Contacts and Reminders (`BOP_MAIL`, `BOP_SYS_OPEN`) |
| `server/src/app/apphost_bc.c` | the app host compiled to bytecode once per session |
| `server/src/hw/pkagent.c`, `pkfield.c`, `lord_pkexec.c` | the polkit authentication agent, its field and the pkexec front |
| `sdk/sysopen.js` | the session opens attachments and apps for the isolated system apps |
| `server/tests/brokermail_test.c` | `build/brokermail-test` |

## System prompts take the keyboard (0.8.2)

Until 0.8.1, keys typed into LordOS's search, the app launcher, a sheet or a system prompt (the
keyring/password prompt, a permission prompt, the file chooser) were also delivered to the Linux
(Wayland) app in front: the compositor's keyboard focus followed the top window, not what LordOS
drew above it, so a Linux app could read a password typed into the keyring prompt. Now, while
anything shows in the `overlay`, `modal` or `system` layers ([LAYERS.md](LAYERS.md)),
`runtime/index.js` reports it after each React commit and `sdk/wayland.js` sets the compositor's
keyboard focus to no surface (`lord.wayland.focus(0)`); when the last of them closes, the top window
gets the keyboard back. Shell menus and, since E-1 (QA Round 7, 2026-12-14), the emoji and clipboard panels
(`popover`) hold it while they show (`holdKeyboard()`): before that, the two panels left it with the app in front so
they could paste into it, and what the person typed into their search over an isolated app or a Linux app went to that
app. Each panel gives the keyboard back in the same call that closes it, so its paste of the pick (a synthetic Ctrl+V
for that window only, with Ctrl's own key down and up around the V: an isolated app and Android's windows follow Ctrl
from its key, and saw a bare "v" before, E-2, QA Round 9) still reaches the app in front
(`server/tests/emojikbd_headless.sh`; an isolated Mail in `server/tests/hands_e2e.py` case 14c). Over a password field
typed outside JavaScript ([TEXT-INPUT-SECRET.md](TEXT-INPUT-SECRET.md)) neither can type or paste: the pick is copied,
a notice says to paste it with Ctrl+V, and the field has the keys back (`server/tests/panel_secret_scene.mjs`).

Check: `server/tests/keyfocus/shellkeys.sh` runs `tools/diag/keylag-client` (a Wayland window that
counts `wl_keyboard.key` presses) while keys are typed; with the search open it must count 0 (see
[ISO.md](ISO.md), release test 0.8.2).

## System apps in their own process (0.8.2)

Mail parses mail from anyone; Calendar, Contacts and Reminders show invitations, `.ics` and
`.vcf` files and synced data. Since 0.8.2 their windows are no longer drawn by the session's
JavaScript: like Passwords, each one is a system package (`"process": "isolated"` in its manifest,
built into `assets/sysapps/<id>/`) that runs as `lord-server --app <id>`, with the same sandbox as an
`.lpk` app. If a message ever exploited a bug in Mail's interface code, it would be locked in that
process: it could not read your files, your SSH keys, Passwords' data or the other apps' data, open
a socket, or hang the desktop. Parsing itself (IMAP, MIME, HTML, iCalendar, vCard, images) was
already done in `lord-maild` ([MAIL.md](MAIL.md)) and still is.

| | Mail | Calendar | Contacts | Reminders |
|---|---|---|---|---|
| Process, scope | `lord-server --app mail`, `app-lordos-lpk-mail.scope` | `… --app calendar`, `app-lordos-lpk-calendar.scope` | `… --app contacts`, `app-lordos-lpk-contacts.scope` | `… --app reminders`, `app-lordos-lpk-reminders.scope` |
| Files it can open itself | its data folder `~/.local/share/lordos/appdata/mail` and read-only system data (its package, the app host, fonts, language packs) | the same, for `calendar` | the same, for `contacts` | the same, for `reminders` |
| Your files | only what you pick in the system's open/save dialog (attachments to send, saving an attachment) | — (no file use) | only the `.vcf` to import and a contact's photo, picked in the system dialog | — |
| Network | **none** (no sockets: Landlock + seccomp, `net=no`). lord-maild's connections are made by `lord-server` exactly as before, only to the configured servers | none | none | none |
| lord-maild requests (`BOP_MAIL`) | all of them | `cal-*`, `ev-*`, `todo-*`, `alarms`, `status` | `book-*`, `contact-*`, `autocomplete`, `status` | `cal-*`, `todo-*`, `alarms`, `status` |
| lord-maild events | all (new mail, status, certificates, PIM changes) | only "PIM data changed" | only "PIM data changed" | only "PIM data changed" |
| Accounts file, remote images | through `lord-server` (`mail_save_config`, same validation; no passwords) | no | no | no |
| Keyring (`BOP_KEYRING`) | its own items, owner `mail` (the owner Mail always had: the session's need-auth handler reads the same items); another app's only after the system prompt | own items (unused) | own items (unused) | own items (unused) |
| Mail's cache (`~/.local/share/lordos/mail`) | not readable; one cached attachment as a read-only fd (to save it), or the session opens it with your apps | no | no | no |
| Opening another app | Calendar (an invitation), through the session (`BOP_SYS_OPEN`) | Mail, Contacts, Reminders likewise | Mail (a new message to a contact) | likewise |

What did not change: new-mail notifications, calendar and reminder alarms, passwords on demand
and the unread count are the session's services (`startMail`, `startReminders`), so they work
with the apps closed. Notifications, Dock grouping and quick actions (Mail's **New Message**),
several windows (a compose window is a second window of the same process), the system menu bar,
theme, language and RTL, and Monitor and the firewall all work as for any isolated app.

| ![Mail in its own process](isolated-apps-mail.png) | ![Saving an attachment: the system's dialog](isolated-apps-powerbox.png) |
|---|---|
| Mail in its own process: remote images held back, a deceptive link flagged, an attachment | Saving an attachment: the system draws the dialog; Mail gets one fd |
| ![Monitor: each app is its own process](isolated-apps-monitor.png) | ![Monitor: scope and restrictions of Calendar](isolated-apps-monitor-detail.png) |
| Monitor lists Mail, Calendar and Contacts as their own processes, with their names and icons | Calendar's scope and its restrictions (Landlock, seccomp, own cgroup) |
| ![A firewall restriction on Mail](isolated-apps-firewall.png) | ![The notification opens the message](isolated-apps-notification.png) |
| Settings → Privacy → Restricted apps → Mail (`lpk:mail`) "no access to your files": attaching is refused | With Mail closed, the new-mail notification's **Open** starts Mail on that message |
| ![Contacts opens a new message in Mail](isolated-apps-contacts-to-mail.png) | |
| Contacts → an email address: the session opens Mail's new message (`BOP_SYS_OPEN`) | |

### How it works

- **lord-maild through lord-server** (`sec/brokermail.c`, app side `ui/js_brokermail.c`). The app
  process has the same `lord.mail` API as the session (so `sdk/mail.js`, `calendar.js` and
  `contacts.js` are unchanged), but every call is a `BOP_MAIL` broker request, only for a system
  package (`brokersrv_conn_system`, set by `app_spawn` for `assets/sysapps`) named `mail`,
  `calendar`, `contacts` or `reminders`. `lord-server` checks the request JSON as `js_mail.c` does,
  then the per-app allow list above, then the files: only fds the app already holds (from the
  system dialog), only readable regular files of at most 64 MB, only for `send`, `draft`,
  `contact-save`, `contact-import` and `ev-import`. Other fds that arrive with any broker request
  are closed. Large requests travel in a memfd (`reqm`).
- **Replies and events are per app.** `mailc.c` keeps one owner queue per app process: a reply goes
  only to the process that asked (an app cannot read another app's results or images), broadcast
  events go to the session and to each app by its mask. They reach the app as `mail` events in
  chunks of 60 KB; `lord-server` never blocks on a full socket (it resumes on `POLLOUT`).
- **Images** (remote images, inline images, contact photos) stay owned by the app that asked:
  `lord.mail.bind` receives a sealed memfd with the pixels.
- **Attachments.** *Open* → `lord-server` resolves the cached file (`att/…` inside the cache, no
  `..`, no links out) and the session opens it with your apps (`sdk/sysopen.js`, the same rules as
  Files). *Save* → a read-only fd of that one file, then the system's save dialog.
- **Args for an isolated app.** `wm.open('mail', { args })` in the session (a notification's
  *Open*, a Dock quick action, a link from another app) reaches the process as an `open` broker event
  (`lord.broker.openArgs`, `brokersrv_open_args`): now if it runs, or right after it starts. Args are a
  JSON object of at most 16 KiB; `BOP_SYS_OPEN` from an app only reaches Mail, Calendar, Contacts
  and Reminders, with at most 1.5 KiB and never a `path`. (0.8.10.4) From Mail only, also Passwords: its one window, with no
  argument at all, and never with an AI agent's input. (0.8.9.6.3) A launch to Mail whose args carry `guidePage`
  is Mail's app-password guide: the session opens that key's fixed address from its own table
  (`sdk/mailguidemodel.js`) in the default browser, or nothing; the app never names an address (docs/MAIL.md).
- **Time zone and text.** The app reads the local time zone before the sandbox (`tzset()`), so
  dates are local; `lord.measureText` is available in app processes (Mail's body editor).
- **Process name.** The app process is named after its id (`PR_SET_NAME`), so `ps` and Monitor
  show `mail`, not `exe`; Monitor draws it with the app's name and icon.

### Proof from inside the Mail process (VM 118)

`gdb -p <pid of lord-server --app mail>` calling `open()` and `socket()` inside the running,
sandboxed Mail process (root attaches with `ptrace`; the calls run as the app):

```
open ~/.ssh/authorized_keys = -1                  errno = 13 (EACCES)
open ~/.config/lordos/mail/accounts.json = -1     errno = 13
open ~/.local/share/lordos/mail (cache) = -1      errno = 13
open appdata/passwords (another app) = -1         errno = 13
open ~/Documents/inmut2-budget.txt = -1           errno = 13
open appdata/mail (its own) = 6                   allowed
socket(AF_INET, SOCK_STREAM) = -1                 errno = 13
```

`kill -9` of the Mail process, six times in a row while it was open: each time only its windows
went away; the desktop, lord-maild (and its sync), the notifications and the other apps kept
running, and Mail opened again normally. `build/brokermail-test` (47 checks) runs the real
`brokermail.c`: who may ask, each app's allow list, malformed requests, sockets/folders/write-only
fds refused, the memfd path, the Mail-only verbs, attachment paths (`..`, outside `att/`, a symlink
out of the cache) and `BOP_SYS_OPEN` targets and args. `build/brokerkr-e2e` checks that a system
package keeps its plain owner while a user `.lpk` with the same id does not reach it.

### Startup and memory (VM 118: Xeon Silver 4108 @ 1.8 GHz, 4 vCPU on a shared host, CPU composition)

| | In-process (0.8.1) | Isolated (0.8.2) |
|---|---|---|
| Mail: Dock click → first frame of the window | ~72 ms (React render in the session) | **~145 ms** (launch → the app's first frame, 6 runs: 135–152 ms) + the frame the session draws around it (~70 ms, the same work an in-process window does) |
| Calendar / Contacts: launch → first frame | — | 128 ms / 97 ms |
| App host JavaScript in the app | — | **23 ms** (bytecode) instead of 110 ms (parsing 430 KB) |
| Memory | the session grows ~5 MB when Mail opens | Mail 26 MB RSS / 18 MB PSS; Calendar 22 / 15 MB; Contacts 20 / 13.5 MB; Reminders ~21 MB RSS |

- **The app host as bytecode** (`app/apphost_bc.c`): three seconds after the session starts, a
  thread of `lord-server` with its own QuickJS runtime reads `assets/app-host.bundle.js` once
  through the verified-code check (`codesig_load`, see [SIGNING.md](SIGNING.md), "Verified system
  code"; the check's state is set up on the main thread before, and only its counters change
  under a lock) and compiles exactly those verified bytes into a sealed memfd (1.7 MB), so the
  read and the hash (~15 ms cold) stay off the main thread; if the check
  refuses the file nothing is compiled. Each app process gets a read-only fd of it
  (`LORD_APPHOST_BC_FD`), loads and verifies the source itself as before, and uses the bytecode only
  if its header carries the size and SHA-256 of those same bytes; otherwise it parses the source.
  This took Mail from ~225 ms to ~145 ms.
- Painting the window early (before the JavaScript) was tried and dropped: on this VM the session's
  frame drawing then competed with the app's start-up and the content arrived ~55 ms later.
- With `"debugTiming": true` in `~/.config/lordos/settings.json` (no UI), opening an app logs
  `timing:` lines to the session log; each isolated app always logs its first frame.

### What stays in-process and why

- **Store** stays in the session's process for now. It drives the package engine (`lord.pkg`:
  plans, installs and removals through the root helper), signature checks and trust
  (`lord.sign`), reads `.lpk`/`.deb` files you pick, lists every installed app and drives updates
  of LordOS itself. Isolating it means a broker op for each of those powers with its own checks —
  a set of new privileged operations, not a move — and the Store is being changed by another
  0.8.2 item ("Suggested for your computer"). It is not shipped half-isolated.
- **Photos** stays in-process: it is a library over your picture folders (it lists them and
  saves edits as copies next to the originals) and prints. The system dialog hands over one file,
  not a folder, and isolated apps cannot print yet, so isolating it needs a folder grant and
  printing over the broker first. The untrusted part, decoding images, already happens in the
  sandboxed `lord-media` helper (`media.image`, `media.edit`), not in the window's process.
- **Not covered for the isolated four:** printing (none of them prints today) and drag and drop
  (none of them accepts drops today). Links in mail are shown and copied (Mail doesn't render web content),
  as before.
- **Limits.** A firewall *network* rule for `lpk:mail` does not stop mail syncing: the connections
  are opened by `lord-server` for `lord-maild` (firewall id `lordos`), as in 0.8.1; the Mail window
  process itself has no network at all. Certificate warnings that happened while Mail was closed are
  shown again on the next connection attempt (the account shows its error meanwhile).

## X11 apps (0.8.3)

X11 apps run through Xwayland (`WAYLAND.md`, "X11 apps (Xwayland)"). X11 was designed for programs
that trust each other, and LordOS doesn't pretend otherwise:

**What X11 apps can do to each other (inherent, not fixed).** All X11 apps of a session share one X
display. Any of them can read the others' windows (`XGetImage` on another app's window), their
window titles and properties, the X keyboard state while an X window has the keyboard (a keylogger
polling `XQueryKeymap` sees what is typed into xterm), and the X selections (any X client can ask
for the CLIPBOARD and PRIMARY while they are in X, and read the property they are pasted into).
The window manager refuses paste requests that come from a window of a client other than the
focused one, unless the X server's X-Resource extension says both clients are one process (the pid
it takes from the socket's credentials, never a property the client sets: some toolkits open a
second X connection just for the clipboard). That is only a hint: X11 doesn't authenticate who sends
a request, so it is not a boundary between X apps. **If two programs must not see each other, at least one of them should be
a Wayland app.**

**What LordOS controls: the border between X11 and the rest.**

- **Screen and windows.** Xwayland is a Wayland client like any other: it only ever gets the
  buffers of its own windows, never another app's surface or LordOS's screen (there is no
  screen-copy protocol; an X app may ask through the ScreenCast portal, which shares only what the person
  picks, see [Sharing a screen with a Linux app](#sharing-a-screen-with-a-linux-app-0888)). `xwd -root` fails (`BadMatch`: rootless Xwayland has no root picture) and
  the X window tree only holds X windows, so **Passwords, the keyring prompt and every other
  Wayland or LordOS window are invisible to X11 apps** (`xwayland-protected.png`).
- **Keyboard.** Xwayland receives keys only while one of its windows has the keyboard. Global X
  grabs and keyloggers inside X see nothing typed into a LordOS or Wayland window: with Passwords
  focused, `tests/xwayland/keysnoop.sh` sampled the X keyboard 958 times while a passphrase was typed
  and saw no key down (the same run with xterm focused saw them). Search, the app launcher, shell
  sheets and system prompts (keyring, permissions, the file chooser) also take the keyboard from
  any Linux app while they are open (they are in the overlay, modal and system layers;
  `runtime/index.js`, `sdk/wayland.js`) — this also fixed keys reaching a Wayland app behind the
  search panel. The compositor doesn't offer Xwayland's keyboard-grab protocol.
- **Clipboard.** What is copied in LordOS or a Wayland app enters X only while an X window has the
  keyboard, and leaves when the keyboard goes back (the window manager gives the selection up), so
  an X app in the background never reads it. What Passwords copies (marked sensitive) **never**
  enters X. In the other direction, an X app's copy is read once, when it is made, and becomes
  LordOS's.
- **Drag and drop** (XDND, 0.8.8.8). A drag from Files or a Wayland app is offered to the X
  window under the pointer only while it is there, and its data is given only to a window of that
  window's client. An X app's drag of files reaches Files only if the X server ties its selection's
  owner to a process that isn't sandboxed and no X client of the display is sandboxed (X-Resource
  pids, `WAYLAND.md`, "Drag and drop"): since any X client can stand in for another's selection, a
  sandboxed X client (a Flatpak app with the X11 socket) would otherwise hand Files paths it can't read.
  The data is taken only from the X server's own answer to the conversion (never an event another X
  client sent), and only while the selection is still owned by the window and client that started the
  drag, checked again right before every read.
- **Synthetic input.** Xwayland starts with XTEST disabled, so an X app can't type or click into
  another X app (e.g. a terminal) with synthetic events.
- **Xwayland itself** runs in `lordos-xwayland.scope` (not lord-server's), without network (its own
  empty network namespace) and with `no_new_privs`; it is started only by a connection to the
  session's X socket (mode 0600, no abstract socket, no TCP) and stopped 10 s after the last X app.
- **The X cookie (0.8.8.8).** Xwayland requires the session's random `MIT-MAGIC-COOKIE-1`
  (`-auth $XDG_RUNTIME_DIR/lord-xauth.<n>`, 0600), so a program run as root through pkexec or sudo can
  open its window (GitHub #107) while a client without the cookie is refused. The apps LordOS starts
  get it through `XAUTHORITY`; restricted Linux apps and isolated apps don't (both `DISPLAY` and
  `XAUTHORITY` are removed and a restricted app's runtime folder is an empty one), and `lord.fs`
  can't read or write the file.

**Per-app identity.** An X11 app launched from LordOS is placed in its app scope
(`app-lordos-<desktop id>.scope`) before it runs, exactly like a Wayland app, so the per-app
firewall and the Monitor apply to it (tested: XTerm with "no internet" can't connect;
`xwayland-firewall.png`). Its window is grouped in the Dock by `WM_CLASS`.

**Restricted apps get no X display.** A Linux app with a device or "no files" restriction runs in
its own view (private `/tmp`, see `FIREWALL.md`), and LordOS doesn't put the X socket there and
removes `DISPLAY`: given the shared display above, a restricted X11 app could watch or drive the
other X apps. Such an app must speak Wayland (most GTK/Qt apps do); an X11-only app with one of
those restrictions doesn't open. Isolated `.lpk` apps never get X either (their seccomp filter
refuses new unix sockets, and `DISPLAY` and `XAUTHORITY` are removed). *Not done:* a separate Xwayland per restricted
app, or "untrusted" X connections (the SECURITY extension), which would let such apps run with X
isolated from the rest; tracked for a later version.

| |
|---|
| ![protected](xwayland-protected.png) |
| From XTerm, with Passwords open behind it: `xwd -root` fails, the X window tree holds only XTerm, and the keylogger test run while typing into Passwords saw 0 keys |

## Sharing a screen with a Linux app (0.8.8.8)

No Linux app can copy the screen on its own: the compositor offers no capture protocol. Since 0.8.8.8 an app can
*ask* through `org.freedesktop.portal.ScreenCast`, which lord-server serves itself (`server/src/ui/portal.c`, no
`xdg-desktop-portal`). The consent rules:

- **One question about the program, once** (0.8.10.6, in development): "Allow Google Chrome to share your screen?". It is kept under
  Settings → Privacy, Screen Recording, as "Choose each time", "Without asking" or "Don't allow". Only for a program LordOS can tell for sure
  ([LINUX-APP-PERMISSIONS.md](LINUX-APP-PERMISSIONS.md) 2.3). Yes shows nothing by itself. No holds for the program however it was started, for
  screenshots too, and ends what it shares.
- **Without asking** (0.8.10.6, in development) is off until the person turns it on there, and says what it gives away: that program sees the whole screen with no chooser. Only with one display, only for the whole
  screen, never with a remote viewer connected or an agent at work; a notice with *Stop sharing* says it each time.
- **Only the person at the computer answers.** Someone who looks at the session from another place, or an AI agent, sees the question and the chooser and can't
  answer (0.8.10.6, in development). While the session is locked every request is refused. A program that was cancelled three times in a minute, or that took its own request away three times, waits a minute.
- **A chooser for every share.** `Start` shows LordOS's own chooser (the displays and the open windows, each with a live
  picture); nothing is shared until the person clicks one (and presses Share when the app asked for several), and Cancel answers 1. A choice is never written down. It is
  remembered for seconds and once, in memory, because browsers ask twice for one share: for the app LordOS verified, or,
  for a program it can't tell (since 0.8.10.6, in development), for the very connection the person answered and no other
  program. Stop, a lock or a user switch forget it (docs/WAYLAND.md, "One question for one share").
- **Only a checked name.** The chooser names the app asking only by an identity LordOS checked (the app id of its
  launcher's scope, or the very process the launcher started), never `/proc/<pid>/comm`; a process it can't identify is "An unknown program", with a warning.
- **The indicator first.** The screen-sharing indicator shows a pill with Stop for each session, and no frame is sent
  until that pill is on screen. Stop, a lock, a user switch, the shared window closing or the app leaving ends it.
- **Protected windows stay hidden** (the protected fill), as in Screenshots: the frames are painted again in capture mode.
- **"No screen capture" is refused without a question** (answer 2), and an unknown sender is refused too while any
  app with that restriction runs (`csm_gate`). The PipeWire guard (`sec/pwguard.c`) hides every shared screen's node
  from a restricted app, so it can't read another app's share.
- **The frames go through a sandboxed helper.** `lord-screencast` is the only binary that links libpipewire. It gets
  its PipeWire connections already opened by lord-server, calls `sandbox_apply_helper`, and the app's connection sees
  only the session's streams.

The full design is in [WAYLAND.md](WAYLAND.md), "Sharing a screen or a window", and the screen-sharing API for
packaged apps is in [SCREEN-SHARING.md](SCREEN-SHARING.md).

## Root-owned app scopes

The session's cgroup subtree used to be delegated to the user (`chown`), so a Linux app without a
sandbox, running as the user, could write its pid into another cgroup's `cgroup.procs` (another
app's scope, `server`, or a new cgroup it created) and leave its per-app firewall rules and its
accounting behind. `.lpk` apps never could (Landlock hides `/sys`).

Now the subtree stays **root-owned** and the scopes are created by root:

- `cgroup_delegate_session()` (`server/src/sec/cgroup.c`) creates `lordos-session-<uid>/server`
  and moves the session's `lord-server` there, but no longer chowns anything to the user
  (`cgroup_harden_session`). Since 0.8.6 it also gives `server` `cpu.weight` 1000
  against 100 for every scope, so a busy app can't take half of the compositor's CPU (nice values
  don't count between cgroups; `BENCHMARK.md`, "The desktop under load"). lord-sessiond also starts the
  session's lord-server with `RLIMIT_RTPRIO` 2 (and `RLIMIT_RTTIME` 5 s): lord-server puts its main and paint threads
  at `SCHED_RR` 2 (`SCHED_RESET_ON_FORK` on the thread that starts things) and lowers the limit to 0, soft and hard,
  before it starts any process, so no app, helper or shell can ask for real time (`par.c`; the root admin helper,
  forked earlier, lowers its own to 0 too). At startup, `cgroup_service_init()` hardens the subtrees left by an
  older `lord-sessiond` (sessions survive a restart).
- `lord-sessiond` forks a small root child (`server/src/remote/cgsup.c`) that listens on
  `/run/lordos/cgroup.sock` (`SOCK_SEQPACKET`, mode 0666; `SO_PEERCRED` decides). It serves two
  requests: `enter <scope> <memory.high MB> <memory.max MB> <cpu %>`, and (in development for the release after
  0.8.10, approved by the maintainer on 2026-12-06) `reclaim <scope>`, below. It dies with its parent
  (`PR_SET_PDEATHSIG`) and is restarted if it ends.
- `cgroup_enter()` (used by the Linux app launcher, `sandbox_apply` and `sandbox_apply_helper`)
  asks that socket to place **the calling process itself**, right before `execve` (or before the
  sandbox). Without `lord-sessiond` (development) it falls back to the old self-migration.
- `cgroup_place_serve()` (root) only places a peer that:
  - is in its own session's `server` leaf (`/proc/<pid>/cgroup`): `lord-server` or a child it
    forked right before exec. A process already in an app scope can never ask;
  - runs a binary from `lord-server`'s directory (root-owned, not writable by others;
    `insecure_dev` relaxes it on development VMs). A binary replaced while running
    (`(deleted)`) is still accepted;
  - asks for a valid name: `app-lordos-<id>.scope` or `lordos-<helper>.scope`, never
    `lordos-session-…`.

  It creates the scope (root-owned, its control files too), writes the limits, and writes the
  peer's pid into `cgroup.procs`. The peer is blocked waiting for the reply, so its pid can't be
  reused meanwhile.
- `reclaim <scope>` (`cgroup_place_serve` → `reclaim_serve`, `sec/cgroup.c`; WEBAPPS.md "Out of sight: memory"): the
  same peer checks (the session's `server` leaf, a binary from lord-server's directory, a person's uid), then:
  - exactly one word after `reclaim`, a name `cgroup_reclaim_scope_ok` accepts: a web app's
    `app-lordos-lordos-web-<app>.scope` (the app id as the registry has it), a Linux app's `app-lordos-<id>.scope` or a
    Flatpak's `app-lordos-fp-<id>.scope`; never the `server` leaf, the supervisor, the machines' slice or a machine's
    scope, a `.lpk`'s, a helper's (`lordos-*.scope`, `app-lordos-lordos-*` other than a web app's), a path;
  - a folder that already exists directly in **the peer's own** session folder, opened with `O_NOFOLLOW` (never made:
    "err no such scope"); another session's scope is out of reach;
  - only when swap is fast: an active `/dev/zram<N>` swap in `/proc/swaps` whose priority is above every other swap's
    with at least 80 MB free, or zswap enabled (`err no fast swap` otherwise). LordOS turns such a zram swap on by
    default since 0.8.10.1 ([SESSIONS.md](SESSIONS.md), "Memory"), so reclaim runs on every install unless the zram is
    turned off;
  - the amount is root's: half of the scope's `memory.current`, at most 2 GB, nothing under 32 MB of use ("ok 0"), and
    without zswap no more than the zram's free room less 64 MB (`cgroup_reclaim_fit`; what didn't fit would go to the
    disk swap behind it; "err fast swap full");
  - each scope of a session at most once every 10 minutes, one reclaim of any scope every 20 s ("err too soon"), one
    write at a time ("err busy").

  The write to the scope's `memory.reclaim` (the kernel's proactive reclaim: cold pages to swap, clean page cache
  dropped; nothing killed, frozen or limited) runs in a child of the placement process, after the answer, so an app's
  launch never waits behind it; the child keeps no descriptor but the scope's folder, is reaped with the next request
  and ended if its write runs past 60 s. For both requests (since this change) the peer is also checked through its
  pidfd (`SO_PEERPIDFD`): the process whose `/proc` entries were read must still be the one that connected, never a
  later process that got its pid ("err peer gone"). lord-server asks once (again only after it was in sight) for a web app's or Linux app's
  scope whose Wayland windows have all been out of sight for 15 minutes, or that has no window left (a web app closed
  into the background, a tray app), and that neither holds a camera or sound device nor has a sound stream under one
  of its pids (a WebKit web process's stream holds every web app; a Flatpak's stream carries its own namespace's pid
  and isn't recognized, so a Flatpak playing out of sight may be reclaimed: only its coldest pages move)
  (`wl/wlreclaim.c`, `wl/rcplan.c`). Tests: `build/cgreclaim-test` (the rules; as root, the placement code on a
  throwaway tree with honest and hostile requests) and `build/rcplan-test`.

Result: in the session subtree every `cgroup.procs` (the session's, `server`'s and each scope's)
and every directory is root's. Moving a process between two cgroups needs write access to the
`cgroup.procs` of their common ancestor, so a user process can't leave its scope, enter another
one or create a cgroup.

Tested on VM 122, from inside a Linux app (`foot` in `app-lordos-aisla.scope`, with the firewall
restriction «no internet»):

```
$ echo $$ > server/cgroup.procs                 Permission denied
$ echo $$ > ./cgroup.procs        (session)     Permission denied
$ mkdir lordos-session-1000/escape              Permission denied
$ mkdir <own scope>/sub                         Permission denied
== my cgroup now: lordos-session-1000/app-lordos-aisla.scope
== net after: curl: (7) Failed to connect to example.com port 443   (the rule still applies)
```

![The scope escape attempts fail](isolation-scope.png)

Also tested: the `.lpk` app, `lord-media` (`app-lordos-media.scope`) and Linux apps are placed
by `lord-sessiond`; `systemctl restart lordos` twice with the session alive (the new
`lord-sessiond` hardens the old subtree, starts a new placement service, and an app launched
afterwards still lands in its scope); `DelegateSubgroup=supervisor` in the unit.

**`systemd-run --user --scope`: closed (M8, the `user@` union).** A process can still ask the
user's systemd manager for a new scope or service. The manager has PID 1 do the move
(`AttachProcessesToUnit`), which runs as root and only checks that the process and the target unit
belong to the same UID; it does not look at the source cgroup. The process then runs in
`user@<uid>.service/app.slice/…`, outside `lordos.service`. This is closed by `lord-netperm`:
it attaches its cgroup programs to each LordOS session user's `user@<uid>.service` too, and holds a
process that escapes there to the strictest **union** of that user's running restricted apps'
restrictions (restriction-only, so never less restrictive than the app's own policy). Tested on
VM 122 with `systemd-run --user --scope`, `systemd-run --user` (service) and `setsid` — all denied,
normal processes unaffected, and the union never leaks between users. See `docs/FIREWALL.md`,
«Escape via `systemd-run --user`», and `docs/firewall-escape-blocked.png`. `.lpk` apps couldn't
do it anyway (no D-Bus, no new sockets).

Not tested this round: a second user over fast user switching and the remote desktop (no test
password at hand). Their code path is the same `cgroup_delegate_session()` per uid.

## LordOS Studio's camera (since 0.8.9.5)

"LordOS Studio" (docs/CAMERA-STUDIO-PLAN.md, section 8) is one more camera in the list apps see. It is a camera like
any other for permissions: opening it needs the app's `camera` permission and is refused by the "no camera"
restriction, both checked by lord-server before anything starts (`js_media.c`, `sec/brokercam.c`), and revoking or
restricting ends it at once. The real camera's fd goes only to the sandboxed `lord-studio` helper (no network, no
PipeWire, no paths); an isolated app gets the same read-only ring as with a device. Apps never control the effects:
`lord.studio` exists only in the desktop's own context. The popover's own preview is shown by the capture indicator
like any camera ("LordOS Studio"), and it closes with the popover. Nothing leaves the computer: the models ship in the
package and the effects run locally.

**For every app (phase 2, with the optional `lordos-studio-camera` package).** The "LordOS Studio" V4L2 device
(`/dev/video50`, v4l2loopback) is what Linux apps read. Its only writer is the session's `lord-studio`, which gets the
device's fd from lord-server and, while nobody reads, shows a still card with the **real camera closed**; lord-server
hands it the real camera only while an app streams from the device (v4l2loopback's client-usage event) or the popover's
preview is open, so the camera's light means somebody is watching. The capture indicator names the app reading it
(lord-server looks at its own user's processes' open files, `appid_of_pid`), for example "Chromium · Camera via LordOS
Studio (the real camera) · effects on", and its Turn off sets that app's "no camera" restriction, which blocks the
device like any camera (major 81, `lord-netperm`'s `cgroup/dev`). Turned off while an app reads it, the device shows a
"camera off" card, never the raw camera. Known limit (plan 8.4): an unsandboxed program of the same user could open the
device as a writer before lord-studio does; lord-studio then stays off, as any program of the user can already open
the real camera. The package's second device, `/dev/video49` "OBS Virtual Camera", is there for OBS Studio's own virtual
camera (OBS takes the first idle loopback, so it sits before ours); LordOS never writes it (lord-studio refuses any
loopback whose card isn't "LordOS Studio"), and the "no camera" restriction blocks it like any V4L2 device.

## Camera for isolated apps

Consent, the green dot and revocation already existed. The frames now reach the app without the
app ever touching the device:

```
/dev/video10 ──open (after consent)──▶ lord-server ──fd──▶ lord-media (MK_CAMERA, sandbox_apply_helper)
                                                              │ decodes into MM_RING (3 BGRA slots,
                                                              │ sealed memfd), MM_FRAME per frame
lord-server (sec/brokercam.c) ◀──────────────────────────────┘
   │ read-only reopen of the ring (/proc/self/fd/N, O_RDONLY) + "frame <sid> <id>" events
   ▼
lord-server --app (ui/js_brokercam.c) — maps it PROT_READ, draws it with <MediaView> (media/mview.c),
   answers "ack <sid> <id>"; lord-server validates it and only then sends MM_ACK to lord-media
```

- **Broker op `BOP_CAMERA`** (`sec/broker.h`): `list`, `open dev w h`, `ring sid` (→ the read-only
  fd), `ack sid id` and `size sid w h` (no reply), `photo sid mirror name`,
  `record sid mirror mic name`, `recstop sid`, `close sid`. Each one checks the `camera`
  permission again in `lord-server`.
- **The device:** `lord-server` validates `/dev/videoN`, opens it and passes it only to
  `lord-media`. The app process never sees it (Landlock hides `/dev` anyway).
- **The ring:** `lord-server` checks the memfd from `lord-media` (sealed against shrinking, big
  enough) and keeps it. The app gets a new **read-only** open file description, so it can only map
  it `PROT_READ` (verified: the mapping is `r--s` in `/proc/<pid>/maps`) and can't write a frame
  that another reader would see.
- **ACK validation** (`brokercam.c`): an ACK is forwarded to `lord-media` only if its generation
  is the current ring's, its slot exists and holds a frame `lord-server` forwarded and nobody
  acknowledged yet, and the app has tokens left (120 ACKs/s, burst 30). Anything else is dropped
  and counted. `lord-media` frees slots only on a valid ACK, so an app that never acknowledges, or
  acknowledges garbage, only stops its own preview. If the app's socket is full, `lord-server`
  acknowledges the frame itself so the ring never jams. After a resize the app may acknowledge a
  frame of the previous generation once: that's logged as `invalid camera ACK ignored (1)`.
- **Photo and video:** the app asks `photo`/`record` with a suggested name. `lord-server` opens
  the **system's save dialog** (the powerbox, reqids with the high bit set), opens the chosen
  file itself (`O_NOFOLLOW`, regular file only) and gives that fd to `lord-media` (`MM_PHOTO`,
  `MM_RECORD`). The app only gets the file's name back (event `photo`/`video`). Recording with
  sound also needs the `microphone` permission; the PipeWire stream is `lord-server`'s.
- **Revoke:** Settings → Privacy → Camera → Deny calls `brokersrv_revoke`, which sends `revoke`
  to the app, kills its `lord-media` (`SIGKILL`) and closes the source: the stream stops at once
  and the green dot goes off. The app gets `closed` (`revoked: true`) and blanks its view.
- **Same SDK:** an isolated app uses `media.cameras()`, `media.camera()`, `<MediaView>`,
  `media.photo()` and `media.cameraRecord()` as in the session; in the app process `lord.media`
  is the camera subset above (`js_brokercam.c`).

Tested on VM 122 with `v4l2loopback` (`/dev/video10`) fed by `ffmpeg` (`testsrc2` 1280×720 YUYV,
service `lordos-test-camfeed`) and `tests/lpk-legit`: live preview, `foto.jpg` (1280×720 JPEG)
and `video.mp4` (H.264, 4.5 s) saved through the powerbox, and revocation (the `lord-media`
process is gone within 0.5 s). While previewing, the app process uses ~1–2 % CPU and
`lord-media` ~9 %.

| | |
|---|---|
| ![camera preview inside the isolated app](isolation-camera.png) | ![camera revoked](isolation-camera-revoked.png) |
| The preview in `tests/lpk-legit` (its own process), with the green dot | After «Deny» in Settings: the stream stopped, the dot is gone |

Not tested: a hostile app sending forged or flooded ACKs (the JS API only acknowledges frames it
received; it would take native code inside the sandbox). The validation is in
`brokercam_handle` (`"ack"`).

## Several windows per isolated app

`server/src/app/appclient.c` keeps one `AppWin` per toplevel (surface, `xdg_surface`,
`xdg_toplevel`, decoration, its two `wl_shm` buffers, size, frame callback and the root node it
draws). The app host (`runtime/app-host.js`) registers the app in the SDK's window store of its
own process, so the app opens and closes windows with the usual SDK:

- `wm.open(appId, { new: true })` opens another window; `wm.close(id)`, `wm.setTitle(id, t)` and
  `useAppWindow()` work per window. The app host renders every window as a child of the React root
  and binds it to its surface with `lord.appWindows` (`open`, `attach`, `close`, `setTitle`).
- Each window is laid out and painted on its own surface from its root node (`layout_root`,
  `paint_root`), and the pointer is hit-tested in the window it is over (`wl_pointer.enter`).
  Keyboard focus follows `wl_keyboard.enter`; the app host raises that window (`wm.focus`).
- The frame's close button sends `xdg_toplevel.close` for that surface; the app host runs
  `wm.close(id)` (close guards still apply). Closing the last window ends the process.
- In the session, every surface is its own `linux#<surface>` window with the theme frame
  (`sdk/wayland.js`); the Dock groups all of them under the app's entry (`launcherIdOf`), the app's
  menus go to every window of the app, and «New window» in the Dock reaches the running process
  through the broker (`window` event) instead of launching a second process.

![two windows of one isolated app, the Dock menu lists both](isolation-windows.png)

Tested on VM 122 with `tests/lpk-legit`: «New window» from the app and from the Dock menu, the Dock
menu listing every window, closing a window, focus and input in each one.

Also fixed while testing: the app's event loop now drains broker events that arrived during a
synchronous RPC (`js_broker_pending`), events are NUL-terminated before `JS_ParseJSON` (a
`revoke` could be dropped), and an isolated app no longer inherits `lord-server`'s blocked
`SIGTERM`/`SIGINT`.

### Quitting, shortcuts and the keyboard layout

- **Quit** (❖Q, or Dock → Quit): the session sends a `quit` event through the broker
  (`brokersrv_quit`, `lord.broker.quit(app)`); the app host closes every window with `wm.close`, so
  close guards still apply, and the process ends when the last window is gone. Other apps quit the
  same way, by closing every window of their Dock entry (`quitApp` in `sdk/dock.js`).
- **❖ shortcuts:** `appspawn.c` records the app process's real pid (the intermediate child reports
  it through a pipe), so the compositor knows which Wayland client is an isolated LordOS app
  (`brokersrv_app_of_pid`). That client also receives ❖ combinations (❖N, ❖C, ❖A, ❖W…) together
  with the ❖ key itself, as an app inside the theme would. The system keeps ❖L, ❖⌃Q, ❖Q,
  ❖Space, ❖⌥Space, ❖V, ❖., ❖Tab, ❖`, ❖Esc, ❖⇧3/4/5 and ❖F1–F12 (`system_meta_key` in
  `wl/wl.c`) and those of the theme's fixed table (`wl/keygrab.c`, [SHORTCUTS.md](SHORTCUTS.md)), which
  isolated apps cannot change: `lord.wayland` does not exist in their process. A Linux app still gets no ❖
  combination, except Flow's ❖ as Ctrl, sent as Ctrl to that client only.
- **Keyboard layout:** the app compiles the keymap that the compositor sends over
  `wl_keyboard.keymap` (`kb_set_keymap_string`), which is already expanded and reads no files.
  `kb_set()` inside the sandbox failed, because Landlock hides `/usr/share/X11/xkb`
  (`xkbcommon: ERROR … rules 'evdev'`); the broker now only moves the active group.
- **Held keys:** the compositor sends a Wayland client only the press and the release, so the app
  repeats a held key itself, at the rate and delay of `wl_keyboard.repeat_info`, and hands the repeats
  to the JS keymap as an in-process app gets them (`app/keyrepeat.h`, `appclient.c`). Modifiers don't
  repeat (`kb_key_repeats`); a release, another press or the keyboard leaving the window ends it.

![an isolated app's menu open in the system menu bar](appmode-menu.png)

Tested in headless sessions on VM 116 (`lord-server --headless` as `lord`, real pointer and keys
through the remote desktop socket): the app's menu opens from the menu bar and its
items run in the app (File → New entry), ❖N/❖A/❖C/❖W reach the app while ❖V opens the clipboard
history, and ❖Q and Dock → Quit end the process.

## Files → Network (0.8.7)

The page sends nothing until it is opened, and stops when it closes. A pass stays on the local network: private
IPv4 addresses on this computer's own links, never the internet, at most 30 connections a second. What it learns
(names, addresses, shares) stays in lord-server's memory and is written nowhere. What other machines see: mDNS
questions, TCP connections to ports 445, 2049 and 22, and on an SMB server one anonymous session attempt, which a
server may log as a failed logon; an intrusion detector on the LAN may notice the sweep. Passwords go to the
kernel and, only if asked, to the keyring. See `FILES.md`, "Network".
