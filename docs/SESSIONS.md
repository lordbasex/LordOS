# Sessions, login screen and fast user switching (M8)

LordOS has its own session manager, `lord-sessiond`. It does the same as GDM or any other
"display manager":

- it shows the login screen on the monitor;
- it verifies passwords;
- it opens one session per user;
- it lets several sessions live at the same time (fast user switching);
- it also serves the remote desktop on the LAN (see [REMOTE.md](REMOTE.md)).

![Login screen](login-screen.png)

## Pieces

```
lordos.service (root)
└── lord-sessiond                     main: config, session list, passwords, monitor
    ├── lord-netd (netsup.c)          the system network, from boot (NETWORK.md); restarted if it exits
    ├── web connections (conn.c)      one child per browser; becomes the user (REMOTE.md)
    └── workers                       short-lived children: verify password, create the session
lord-server --greeter --user lordos-greeter   login screen (theme themes/greeter)
lord-server --user lord               one session per user, alive in the background
lord-server --user bob
```

### One session per user

Each session is a `lord-server --headless WxH --user <u>`. It starts as root and drops privileges
right away, as before. It has two states:

- **On the monitor.** It draws straight to the card, like a regular lord-server:
  - GPU composition (Mesa: EGL, GBM, GLES2) if there's a card with 3D;
  - linux-dmabuf for apps and games, and direct fullscreen scanout;
  - cursor via the card's plane;
  - without a GPU, the usual CPU path.

  The session doesn't open devices and isn't root: lord-sessiond **lends** it the card and the
  input (see below).
- **Off the monitor.** It draws in memory, on the CPU, and is only seen from the browser. If
  nobody is watching, it doesn't draw: it uses no CPU, but its programs, terminals and Linux apps
  keep running.

A locked session is still a session that draws for anyone watching `remote.sock`, which only root can
reach. The screen-sharing API keeps its own lock state for this reason ([SCREEN-SHARING.md](SCREEN-SHARING.md)).

**The same user is the same session.** Everyone connects to its socket
`$XDG_RUNTIME_DIR/lordos/remote.sock`: lord-sessiond, which lends it the monitor, and the
browsers, which watch it (REMOTE.md). That's why the monitor and the web show the same thing, and
both drive the mouse and keyboard. Different users have different sessions, which work in
parallel.

If a browser watches the session that's on the monitor, the session composites on the CPU for as
long as that connection lasts (the image has to be in memory to send it). When nobody is left
watching, it goes back to the GPU on its own. It was like that in M7 too.

- **Who answers there is checked.** The socket is in a folder of the user's, so answering there proves nothing, and what goes through it is the
  monitor, the input devices and the password for the keyring. `lord-sessiond` connects without waiting and goes on
  only if who listens is the `lord-server` it started for that account: the socket's credentials and its pidfd, and then the kernel's process list, as when it
  starts (`sess_connect` in `remote/adopt.c`). The same for the login screen's. Somebody else there is not used and a new session is started, which
  takes the socket back; the log says so. If a session of theirs was open behind that program, it goes on running but can't be reached: nothing of the user's
  can vouch for it. One that is there and doesn't take anybody in is tried for 5 seconds before that. What `lord-sessiond` sends to a session never waits either.
- **Creation:** when creating a session, the monitor and the network take a per-user lock
  (`/run/lordos/spawn-<uid>.lock`). So two sessions of the same user are never created.
- **`/run/user/<uid>`:** if it doesn't exist, `user@<uid>.service` is started, which also starts
  its PipeWire. Since 0.8.5 `lord-sessiond` starts `user@<uid>` and waits for the user's session bus
  socket (up to 5 s) before starting the session: with automatic login the session used to start a
  few milliseconds before the bus existed, so `lord-vault` (the Secret Service) and the notification
  server never got on it (`PASSWORDS.md`).
- **GPU:**
  - by default, each session uses it while it's on the monitor;
  - with `lordos.gpu=0` on the kernel line (grub's safe mode) or `LORD_GPU=0` in the service
    (`systemctl edit lordos.service`, `Environment=LORD_GPU=0`), lord-sessiond passes `LORD_GPU=0` to
    all of them; `lordos.swcursor=1` or `LORD_SW_CURSOR=1` keeps the GPU but draws the pointer in the
    composition. A session already open keeps what it started with (the service's restart keeps it):
    log out first (`GPU.md`, "Where to set them");
  - `LORD_GPU=1` forces the GPU, even in software (llvmpipe).
- **Language:** it comes from `/etc/default/locale`. If the user has `~/.config/locale.conf`,
  that one is used, as before.

**The runtime folder is held** (after 0.8.10.5; approved by the maintainer on 2026-12-25). `lord-sessiond` starts `user@<uid>`, but
the session isn't one of logind's: logind only sees that manager, which doesn't keep the account there. So 10 s after the
account's last sign-in elsewhere ended (SSH, a text console, `su`, `sudo -iu` or `runuser -l` to it; not cron), logind stopped
`user@<uid>` and removed `/run/user/<uid>` with the session still on, unless the account had linger (the installer's, the
Raspberry Pi's first one, and the one `install.sh` was run for). Lost with it: the session bus, the keyring's service, PipeWire, the
Wayland socket (Passwords, Linux apps), `lordos-backup`'s channel, and `remote.sock`, by which `lord-sessiond` finds the session:
after a lock, signing in started a second one and nobody could reach the first.

- `sd_session_get` starts `lordos-keep@<uid>.service` each time a person's session is opened or returned to: `sleep infinity` as that
  user, with `/etc/pam.d/lordos-keep` (no `auth` line of its own; `pam_systemd` with `class=background`), so logind has a session of
  that account. The uid is the account's own number. lord-server stays in `lordos.service`'s cgroup.
- It is never stopped, and nothing starts it at boot: it ends with the restart. After signing out, `user@<uid>` and its services
  already stayed until then.
- `Restart=always` with `RestartSec=4`: whoever kills it, it is back before logind's 10 s, and later than `user-del` needs
  (it kills the account's processes, waits 0.3 s and runs `userdel`, which refuses while there are any). For an account removed
  that way it tries once and stays `activating`, with no process, until the restart; a new account with that uid gets it.
- A session from before the upgrade gets it the next time it is returned to, once the new `lord-sessiond` runs (after the restart).
  Going back to an older version: a running one stays until the restart, and only `/etc/pam.d/lordos-keep` is left, unused.
- Without the unit the session starts all the same and the log says it. Apps still tell the person when the folder is gone
  (`apps_session_gone`, `apps.sessionFolder`), e.g. if root stops `user@<uid>`.

### The monitor: the card is lent (like logind's "session devices")

`server/src/remote/monitor.c`, in the main process (root):

1. **It opens the devices:**
   - the card, `/dev/dri/card0`, again for each session, and makes it DRM master;
   - keyboards, mice, tablets, touchpads and touchscreens, `/dev/input/event*` (touchpads are
     handled by the session's own driver, `server/src/tp`; see `TRACKPAD.md`);
   - since issue #131, devices of system keys: sound or player keys and no letters or pointer buttons, such as a
     tablet's volume buttons (`gpio-keys` on a Chuwi Hi12 or a Teclast X98 Pro) or a keyboard's separate "Consumer
     Control" node (`input_is_system_keys` in `server/src/inputkind.h`). The session doesn't grab these, because
     logind reads the power key from the same `gpio-keys` node, and passes on only the keys
     `keygrab_system_key` lists (volume, mute, player, brightness, keyboard light, Print Screen), never
     `KEY_POWER`. A "Power Button" (power key only) is still left alone. Since issue #298 a laptop's ACPI "Video
     Bus" (brightness keys only) is one too, because with the panel's own backlight (`intel_backlight`,
     `amdgpu_bl0`) the kernel only reports those keys; it stays closed where the kernel's ACPI video driver steps the
     brightness itself (`video.brightness_switch_enabled=Y` and an `acpi_video*` backlight,
     `input_kernel_steps_brightness`), and the same brightness press from the keyboard and the Video Bus within
     100 ms counts once (`input_brightness_echo`). What logind does with the power key is Settings →
     Energy's choice; on a tablet (SMBIOS chassis 30 or 32) a tap sleeps and a 5 s hold shuts down by default,
     elsewhere a press shuts down (SETTINGS.md, "Power button and lid").
2. **It passes them to the session** with `RP_DISPLAY`, over its socket (`SCM_RIGHTS`). The
   session prepares the output (`kms_attach`), takes the input (`input_open_fds` and
   `EVIOCGRAB`, except devices of system keys) and resizes live to the monitor's resolution:
   - the work area and the windows adjust;
   - Wayland apps receive the new mode.
3. **To switch sessions:**
   - it tells the leaving session (`RP_UNDISPLAY`), which goes back to drawing in memory;
   - it revokes its input with `EVIOCREVOKE`: its fds stop working even if it doesn't close them;
   - it takes master away with `DROP_MASTER` on its own copy of the same open file;
   - only then does it give a new card and input to the incoming session.

   Since 0.8.5 the revoked input fds are closed on a short-lived detached thread (`close_inputs` in
   `monitor.c`): the last close of a USB mouse stops its transfers, about 0.7 s for VMware's virtual
   USB mouse, and the hand-off used to wait for it. Access is still cut at once by `EVIOCREVOKE`.
   Measured on a VMware Fusion VM: 903 ms → 141 ms from the lock to the sign-in screen. A slow
   hand-off is logged with the time of each step.

**Hot plugging and unplugging:**

- **On plug:** `lord-sessiond` watches `/dev/input` with inotify. A new keyboard, mouse or
  touchpad:
  - is opened as root;
  - passes the same filter as the others;
  - is sent **only to the session that's on the monitor** (`RP_INPUT_ADD`, with the fd).

  Background sessions get nothing; they see it when they return to the monitor, because
  `sd_mon_show` opens everything again.
- **On unplug:**
  - `lord-sessiond` closes its copy;
  - the session sees `ENODEV` or `POLLHUP` on its own and **closes only that device**.
- **Leaving the monitor:** only happens when `lord-sessiond` asks (`RP_UNDISPLAY`). It's never
  inferred from a device error; before, unplugging a USB mouse left the screen black.

Tested in VM 123 with devices simulated through uinput:

- plugging, moving and unplugging with the session on the monitor;
- plugging back in;
- a mouse with a high-resolution wheel;
- a touchpad plugged in with the screen locked: it went to the login screen and not to `lord`'s
  session.

Switching users is just this: the other session stays alive in the background. The console is
put in graphics mode once (`KD_GRAPHICS`) and goes back to text when the service stops.

The card, the input and the monitor socket are never left open in the children (web
connections, workers): `sd_mon_child()` closes them before dropping root.

### Text consoles (Ctrl+Alt+F1…F12)

The keyboard is the session's (`EVIOCGRAB`), so the kernel never sees Ctrl+Alt+F2 itself. Instead:

- **lord-server** takes Ctrl+Alt+F1…F12 before anything else (`input_vt_key` in `inputkind.h`; no app or theme gets
  the key) and asks lord-sessiond: `{"a":"vt","n":2}`. Asking also closes the Passwords vault and ends a share, as
  Lock Screen does (`mirror.c`).
- **lord-sessiond** keeps tty1 in `VT_PROCESS` mode (`monitor.c`), so the kernel asks before leaving it (SIGUSR1) and
  says when it is back (SIGUSR2); a `chvt` from a root shell goes the same way. Leaving: the session on the monitor
  is **locked** (as Lock Screen: its browsers signed out of the remote desktop, the login screen asked for in lock
  mode), the monitor is taken back (input revoked, DRM master dropped), tty1 goes back to text mode and the switch
  goes on. The login screen just leaves. While another console is in front nothing is lent: a "show" from a worker
  waits (`held_fd`).
- **Coming back** (Ctrl+Alt+F1 on a text console, the kernel's own key): tty1 is in graphics mode again and the
  login screen comes up locked for that user; the session behind it never stopped.
- **Text consoles exist as before:** `getty@tty2…6` start when they are first shown (logind's autovt).

### Text mode, and startlordos (as startx)

For those who boot to a text console and start the desktop by hand:

- **Once:** the boot menu's **LordOS (text mode)** entry, which the package adds (`/etc/grub.d/11_lordos_text`: the
  system's first entry with `lordos.text=1` and the console's cursor back; `update-grub` runs on install and remove).
  On a Raspberry Pi, add `lordos.text=1` to the line in `/boot/firmware/cmdline.txt`.
- **Every start:** Settings → Users & Login → **Start in text mode** (administrators only): the closed action
  `boot-text on|off` writes or removes `/etc/lordos/text-mode`. By hand: `sudo touch /etc/lordos/text-mode`, and
  `sudo rm /etc/lordos/text-mode` to go back.
- **What changes then:** lord-sessiond leaves the monitor alone (it says so in its log: "text mode"); the network,
  remote desktop and Sharing go on as usual. `lordos-text-login.service` puts a login prompt on tty1 (as
  `getty@tty1`, which LordOS masks).
- **startlordos:** log in on a console and type `startlordos`. With lord-sessiond running (text mode), it asks for
  the **login screen**: `lord-sessiond --start-login` connects to `/run/lordos/start.sock` (made only in text mode,
  removed once used), and lord-sessiond reads the caller from the socket itself (`SO_PEERCRED`), its controlling
  terminal from `/proc/<pid>/stat`, the console in front (`VT_GETSTATE`) and that console's owner, and accepts only
  someone logged in on the console in front, typing there (`startlogin.h`, tested by `tests/startlogin_test.c`): never
  a terminal window, ssh, a cron job or another console; and tty1 must be the caller's or nobody's, never someone
  else's console session. Then it stops `lordos-text-login.service` (its agetty,
  restarting, would reset tty1 to text; a console session on tty1 ends with it), takes the monitor, brings tty1 to the
  front and shows the login screen with that user chosen. You sign in with your password and get the whole session:
  administrator's actions, the keyring unlocked, Lock Screen, the apps' cgroups and firewall. The next boot is text
  mode again while the choice stays.
- **Without lord-sessiond** (`lordos.service` stopped or disabled), or with `startlordos --standalone`, lord-server runs
  as you on that console (log: `~/.cache/lordos/startlordos.log`); Log Out or Ctrl+Alt+Backspace brings the console
  back, and Ctrl+Alt+F1…F12 work (lord-server keeps its own console in `VT_PROCESS` mode). With no lord-sessiond behind
  it there is no Lock Screen, no Switch User, no administrator's actions and no per-app cgroups; Settings → Users says
  how to leave text mode then (`sudo rm /etc/lordos/text-mode`).
- Those who want the name `startx`: `alias startx=startlordos` in `~/.bashrc` (a `startx` from the xinit package
  would be X11's).

### No usable display driver

`sd_mon_open` (`remote/monitor.c`) waits up to 30 s for a card with KMS, a connector and a CRTC
(`drmcard.h`). A card that opens but has none of that, such as a render-only GPU, counts as no card:
lord-server could not start on it. lord-sessiond logs `no usable display driver`, creates
`/run/lordos/no-display`, writes what happened on tty1 (`tell_no_display`) and keeps running with no
monitor, so remote desktop still works if it is on. `lordos.service` stays active for that reason: read
the journal, not the unit's state. Once the driver is fixed, `systemctl restart lordos.service` picks the
display up; a driver that loads later than the wait is not picked up by itself.

### Boot splash

The boot splash (Plymouth, theme `lordos`; see `ISO.md` and `RASPBERRY.md`, "Boot splash") hands
the screen to LordOS without a black frame or a flash of the text console:

1. **`lordos.service` → `lordos-splash deactivate`**, the last `ExecStartPre` (on the Raspberry Pi
   after `wait-kms`): Plymouth stops drawing and drops DRM master, but its last frame stays on the
   screen. The unit has `TTYReset=no`: systemd's terminal reset switches tty1 back to text mode
   before every `Exec*` line, and with nobody holding DRM master the console would be drawn on top
   of the splash.
2. **lord-sessiond** opens the card, becomes DRM master (`SET_MASTER` works because Plymouth
   dropped it) and lends it to the login screen, or the autologin session, with
   **`RP_DISPLAY_KEEP`** (a flags byte after the fd count in `RP_DISPLAY`). The flag is only sent while
   `/run/lordos/first-frame` doesn't exist, that is, before the first frame of this boot: later the
   screen may hold another user's session, which must never stay visible.
3. **The session** (`kms_attach(..., keep)`) skips the black first modeset: `modeset_pending`
   makes the first `kms_flip` (CPU path) or `kms_set_fb`/`kms_flip_fb` (GPU path, direct scanout)
   do the `SETCRTC` with a real frame. Until then the splash is what the screen shows. Then it sends
   **`RP_SHOWN`** to lord-sessiond.
4. **lord-sessiond** creates `/run/lordos/first-frame` (also at once when there is no monitor).
5. **`lordos-splash-quit.service`** (wanted by `lordos.service`) waits for that file and runs
   `plymouth quit --retain-splash`: Plymouth closes its card without touching the screen, which
   already shows LordOS. Without the file after 35 s it ends Plymouth anyway. With no usable display
   (below) it ends Plymouth without `--retain-splash`, so the console shows.
6. Plymouth's own `plymouth-quit.service` (a plain `plymouth quit`) is ordered after it by
   `plymouth-quit.service.d/lordos.conf`, so it can't end the splash early. There is no
   `Conflicts=` with it (the display-manager way): starting `plymouth-quit.service` by hand would
   then stop LordOS.

lord-sessiond runs nothing new for this: Plymouth is only called from the units, with fixed
arguments (`/usr/lib/lordos/lordos-splash`). Without Plymouth installed or running, both steps do
nothing and the boot is the same as before (the first frame is then black, as always).

### The login screen (greeter)

It's a `lord-server --headless --greeter` running as `lordos-greeter`, unprivileged and without
an admin helper. Its runtime is in `/run/lordos/greeter` and its home in
`/var/lib/lordos-greeter`. It loads the special theme `themes/greeter` (React, the same engine):

- the date and a large clock;
- the chosen user's avatar with the «Password» field (→). When the screen is shown it preselects
  the locked user, otherwise the last user whose session was on the monitor (`last` in the `hello`
  reply, kept in `/var/lib/lordos/last-user` across reboots), then a user with an open session, then
  the first one. An avatar the person clicks always wins over a later `hello` reply;
- the other users below; a green dot marks those with an open session;
- bottom left, the machine's IP;
- bottom right:
  - the language (es, en, pt);
  - the keyboard, if the system has several (`/etc/default/keyboard`);
  - Restart and Shut Down. If there are open sessions, they ask for confirmation.
- A wrong password shakes the field. After many attempts, it asks you to wait.
- **Its scale (#242, since 0.8.9.6):** each display opens at its recommended scale, except the one
  an administrator chose in Settings → Displays → "Use this scale on the login screen", which opens at that scale for
  every user (`/var/lib/lordos/greeter-scale`, `LORD_MAIN_SCALE`; only an administrator's session may change it, checked
  by lord-sessiond as root; see `docs/DISPLAYS.md`, "The login screen's scale"). The lock screen is this same login
  screen, so it follows too.
- **Several displays (0.8.5):** the clock, the user and the password field go on the main display
  (the wallpaper still covers every display), instead of being laid out over the whole desktop and
  cut at the seam between two displays; they follow a display plugged in or out while the screen
  shows. Verified on VM 118 with two displays.
- **A monitor plugged in after boot (0.8.5):** the login screen follows the kernel's DRM uevents like
  a session does, without the system bus (`main.c`), so a board booted without HDMI (a Raspberry Pi 5)
  shows the login screen when a monitor is connected instead of staying without video.

To request things, the JS uses `lord.greeter.send(json)`. That function only exists in greeter
mode. The request travels like this:

```
greeter (JS) → RP_GREETER → lord-sessiond (root), over the login screen's socket
```

**Password verification is always done by the root process**, against `/etc/shadow` with
`crypt_r`. The JS never sees the hash. Requests and notices:

| Request (greeter → sessiond)       | Reply / notice (sessiond → greeter)                                       |
|------------------------------------|---------------------------------------------------------------------------|
| `{t:'hello'}`                      | `{t:'hello', mode, user, last, host, layouts, variants, lang, users:[…]}`  |
| `{t:'login', user, pass}`          | `{t:'ok'}` and the monitor switches to the session · `{t:'fail', wait}` · `{t:'error'}` |
| `{t:'power', a:'reboot'│'poweroff'│'suspend'}` | (`systemctl reboot` / `poweroff` / `suspend`, a closed list; `suspend` is the locked session's sleep time, SETTINGS.md) |
|                                    | `{t:'mode', mode:'login'│'lock'│'switch', user, dark, off, sleep, sleepLeft}` when shown (the last four: a lock's idle state, SETTINGS.md "Display off, lock, sleep") |

Failed attempts on the monitor are counted per user (`monitor:<user>`). The first two don't wait;
after that the wait is 1, 2, 4… seconds, up to 5 minutes.

### Boot time

When the first frame of a boot reaches the monitor, `lord-sessiond` logs the seconds since the kernel
started (`CLOCK_BOOTTIME`) with the LordOS version and build, and appends the same as one JSON line to
`/var/lib/lordos/boot-times.jsonl` (`record_boot_time`: root's, 0644, written whole and renamed, the last
200 boots, no user or host names). About LordOS shows this boot's line, found by the kernel's boot id
(`boot_time_load` in `ui/js_sys.c`: the file must be root's and not writable by others). The boot splash
shows its own timer (`tools/boot/plymouth/lordos/lordos.script`). How to check and compare boots:
[RESULTS.md](RESULTS.md), "Boot time: check it yourself".

**Boot time test (0.8.6, LordBench).** System Information → Performance can measure N boots in a row (2 to
10). The admin action `boot-test <n>` writes `/var/lib/lordos/boot-test` (root's, a fixed format:
`bench/boottest.c`) and the session restarts as usual. At each boot's first frame lord-sessiond records the
boot with `"test":k,"testOf":n` and, while boots are left, writes the file again and restarts 30 s later
(`boot_test_tick`). The login screen shows which boot it was and the countdown, with **Stop the test**; a login
there also stops it, and so does `boot-test-cancel`. Before restarting, lord-sessiond reads the file again and
restarts only if it still says what that boot wrote. A file older than 30 minutes (or from the future) is
discarded and `left` only goes down, so the test always ends; it is refused in the live session.

### Lock, switch user and log out

**The login screen runs only when it is shown (0.8.5).** It used to stay running behind the session
after sign-in, a whole `lord-server` (about 53 MB of its own memory, 78 MB of PSS, measured in a VMware
VM). Now `lord-sessiond` stops it 10 s after a session takes the monitor (`GREETER_LINGER_S`), and
`sd_greeter_get` starts it again for a lock, a user switch or a log out; its socket is up in 8–22 ms
and it reaches the monitor about 20 ms after it's asked for. On a lock or a switch the monitor is taken
from the session **first** (`leave_for_greeter`: input revoked, its framebuffers removed, the screen
dark), and only then is the login screen asked for, so an unlocked desktop never stays on the screen
while it starts. Taking the monitor away is the slow part on some drivers: 1.18 s on VMware's
`vmwgfx` (removing the framebuffer on the screen turns the output off), the same as before this change.
Most of that was the input close; with it moved to a thread (see "The monitor" above) the lock to the
sign-in screen measured 141 ms on a VMware Fusion VM.
The log says both: `monitor: taken from <user> in N ms` and `monitor: the login screen (lock), N ms
after the screen went dark`.

- **Lock screen:** ❖L, ❖Ctrl+Q, or the logo menu → «Lock Screen»; also "require password" after the
  display turns off, and (0.8.8.4, issue #36) before the computer sleeps: the session on the monitor
  holds a logind delay inhibitor and lets it go only once `RP_UNDISPLAY` arrives (`hw/sleeplock.c`,
  SETTINGS.md "Display off, lock, sleep"), so the computer never sleeps with the desktop on the screen.
  1. The session sends `RP_SESSION {"a":"lock"}` to all its viewers.
  2. The monitor shows the login screen with that user.
  3. Browsers connected to that session are also cut off and go back to the login
     (`/?e=3`).
- **Lock from logind (0.8.8.8; built, not yet checked on the VM):** `loginctl lock-session`, `loginctl lock-sessions` and
  any program or admin that calls logind's `LockSession` make logind emit `Lock` on the session's
  `org.freedesktop.login1.Session` object; logind allows that only to root, the session's owner or
  whoever its polkit rules let through. The session hears it on the system bus (`hw/logindlock.c`,
  believed only from the connection that owns `org.freedesktop.login1`) and locks as ❖L does (idle
  `{stage:"lock"}` for the theme). Which `Lock` counts (`hw/lockstate.c`, tested by
  `build/logindlock-test`):
  - the desktop's own logind session (`GetSessionByPID` of `lord-server`): only a `Lock` of that path,
    and its `LockedHint` follows the lock (`SetLockedHint`, which logind allows the session's owner):
    true once a lock is sent from the monitor, false when the monitor shows the session again, so
    `loginctl show-session -p LockedHint` tells;
  - in none, which is the case today (`lord-sessiond`'s sessions are not logind sessions, see "Users"
    below): a `Lock` of any session of the same user (its `User` property, asked with
    `Properties.Get`), so `loginctl lock-sessions` and `loginctl lock-session <id>` of one of the user's
    sessions (an SSH login, the user manager's) lock the desktop. There is no session to put
    `LockedHint` on;
  - **`Unlock` is never obeyed.** Only the password on the login screen gives the monitor back
    (`lord-sessiond`, root). Unlocking from logind would be a new way for root to hand the screen
    over, so it waits for the maintainer's review; the session only logs it.

  Before sleep, logind's `PrepareForSleep(true)` with "require password" set to Immediately already
  locks first under a delay inhibitor (`hw/sleeplock.c`, above).
- **Switch User…**: `{"a":"switch"}`. Shows the login screen with another user selected. The
  previous session stays alive in the background and you return to it by logging in again.

  ![Switch user](login-switch-user.png)
- **Log out:** ends that user's `lord-server` and the monitor goes back to the login screen.
  Then the process that waited for it closes the encrypted safes that person left open, also with a file in use
  (`remote/safesup.c`, docs/ENCRYPTED-DISKS.md 17.3); that person's next session starts after that. A `lord-server` that died isn't a
  log out: they are closed 15 seconds later, only if the person isn't back and nothing uses them.
- **Restarting `lord-sessiond`:**
  - sessions stay alive (`KillMode=process`), and on return you get back in through the login
    screen;
  - the new `lord-sessiond` finds them in the kernel's process list (`remote/adopt.c`): a person's process whose parent is root's, is called
    `lord-sessreap` and runs `lord-sessiond`'s own file, which is the one that waits for each session's `lord-server`. It asks nothing of the
    sessions' sockets: they are the users', and a program there could answer for a session that isn't, or never answer and keep
    everybody out. A session started by a version before 0.8.9.6.3 has no such parent: signing in doesn't return to
    it, it opens another (below), so after an update from one of those, restart the computer;
  - `lord-netd` keeps running too and the new `lord-sessiond` adopts it: the network is not cut;
  - the login screen does **not** survive: it keeps no state, so `lord-sessiond` stops every
    process of `lordos-greeter` when it stops, and any left over (after a crash) when it starts,
    and starts a fresh one on demand. Before 0.8.0-beta the old greeter stayed ("remains running
    after unit stopped") and, after a package upgrade, kept the old binary;
  - `lordos.service` has `DelegateSubgroup=supervisor`: without it, systemd couldn't start the new
    main process while live processes remained in the delegated tree ("Device or resource busy");
  - since systemd 258 that is no longer enough: the new main process is started in the unit's root
    cgroup and only then moved to `supervisor`, and a cgroup with controllers in its
    `cgroup.subtree_control` takes no process. `ExecStartPre=-…/lord-sessiond --release-cgroups`
    therefore notes the sessions' limits in `/run/lordos/cgroup-limits` and turns the controllers off
    (each session, then the root); the new `lord-sessiond` turns them on again and puts the limits back
    (`cgroup_release_at`/`cgroup_restore_at`, GitHub #140). Works the same on 257 (Debian 13);
  - autologin is applied only once per machine boot (`/run/lordos/autologin-done`), so a service
    restart doesn't unlock a locked session.
- **Linux app windows across a lock or a switch:** leaving the monitor tears the session's GPU
  context down and coming back makes a new one. Every window is imported again in the new context
  and, while the session is off the monitor, a window whose buffer the CPU can't read keeps its
  last frame. Before 0.8.1, Chromium's window came back black (`GPU.md`, "When the GPU context is
  re-created"; `tests/gpu_cycle.sh` repeats the off/on cycle).

In the SDK: `session.lock()`, `session.switchUser()` and `session.managed()`. The `default` and
`classic` themes show those items only if `managed()` is true.

### Restart and Shut Down from a session

Since 0.8.1 the crown menu ends with **Restart…** and **Shut Down…**, after Lock Screen, Switch
User… and Log Out; the Classic theme has them behind a **Power** button at the bottom of its start
menu. Before, they were only on the login screen. Sleep is not in the menu; the computer sleeps from the lid, the power
button (a tap on tablets, since 0.8.8.9) and the idle timers in Settings → Energy. A laptop that went to sleep with
the lid open has its lid's ACPI wake source off until it wakes, so the firmware can't wake it a second later
(0.8.8.10, GitHub #172; the systemd-sleep hook `lordos-lid-wake`, [SETTINGS.md](SETTINGS.md), "Power button and
lid"). Suspend and resume
is unchecked in every hardware report; the only report after waking is #14's Wi-Fi on a laptop, handled since 0.8.8.3
([HARDWARE-REPORT.md](HARDWARE-REPORT.md)).

| | |
|---|---|
| ![crown menu](session-power-menu-light.png) | ![crown menu, dark](session-power-menu-dark.png) |
| ![restart confirmation](session-power-restart-light.png) | ![restart confirmation, dark](session-power-restart-dark.png) |
| ![Classic start menu, Power](session-power-classic-light.png) | ![Classic, dark](session-power-classic-dark.png) |

- **The confirmation** (`sdk/power.jsx`, `<PowerDialog>`, in the `modal` layer; a theme renders it
  inside its `ThemeProvider`) says what will happen and counts down 60 seconds; at zero it does it,
  as if confirmed. Cancel, Escape or a click outside stops it. It lists the apps that are open
  (they are closed; there is no "unsaved changes" signal to read yet) and the other users with a
  session open. While `dpkg` is installing (`lord.pkg.installing()`: someone holds its front-end lock) it says so, and
  at zero it cancels: only the person's own click or Enter cuts an update (0.8.10.3).
- **The request:** `session.restart()` / `session.shutdown()` → `lord.session.power('reboot'|'poweroff')`
  (`js_sys.c`), which only knows those two words and sends a fixed `RP_SESSION`
  `{"a":"power","p":"reboot"|"poweroff"}`. lord-server runs nothing.
- **The decision is lord-sessiond's** (`session_power` in `sessiond.c`), and only for the session
  that is on the monitor (its connection is the only one it reads requests from):
  - the user is alone (no other user has a session): any user may restart or shut down;
  - other users have sessions open: only an administrator (`sudo`, `admin` or `wheel`, the same
    rule as the admin actions in `admin.c`). The sheet says so beforehand and hides the button; if
    it changed in between, lord-sessiond answers `{t:'power', ok:false, why:'admin'}` over the login
    screen's channel (`RP_GREETER_IN`) and the sheet shows the refusal.
  - then the same closed path as the login screen: `systemctl reboot` or `poweroff`, fixed path,
    fixed environment, logged as `reboot requested by <user> (<n> other session(s) open)`.
- **Only on the monitor's session** (0.8.5): the items appear only while the session holds
  lord-sessiond's seat connection (`lord.session.onMonitor()`, which `session.canPower()` checks). A
  session seen only through the remote desktop isn't offered them; before 0.8.5 it showed the
  sheet and nothing happened at the end of the countdown.
- **How long it takes** (#500). `lordos.service` stops first; lord-server ends later, with `systemd-shutdown`'s SIGTERM, so
  a shutdown waits for everything lord-server does on its way out. Its last line in compositor.log says how long that
  took: `the session closed in N ms (apps, cloud folders, JavaScript)`; at a shutdown the log's own process is ended at the
  same moment, so the line is only sure to be there after a log out. `js_exit()` leaves the JavaScript heap to the
  kernel instead of freeing it object by object, and `tests/exit_speed.sh` keeps it so.
- **Tested on VM 122:** the menu items, the sheet in light and dark, the countdown, Cancel and
  Escape (no restart after the minute), the Classic Power button, a real Shut Down (`qm start` back
  to the login screen) and a real Restart (back to the login screen). The refusal with other users
  logged in was checked in the code path only: it needs a second account's password on the VM.

### Session restore

Each window comes back on its desktop, with the desktop that was in view ([DESKTOPS.md](DESKTOPS.md), "What is kept").

The apps open at the end of a session come back at the next login, each window where it was.
Settings → Session → **Reopen windows when you log in**: Always (the default), Ask first or Off.

| How the session ended | Always | Ask first | Off |
|---|---|---|---|
| Log out, Restart, Shut Down, `systemctl`, a signal to `lord-server` | reopens | asks | nothing |
| Power cut, crash, `SIGKILL` | asks ("did not shut down properly") | asks | nothing |
| Everything was closed | clean desktop | clean desktop | clean desktop |

**Apps that ask first.** Terminal, Passwords, Remote Desktop, Machines, Databases, Camera and Recorder hold a live
session or private data (`ASK_FIRST` in `sdk/sessionmodel.js`). With Always, everything else reopens and the question
lists only those; with Ask first, it lists every window. Each row names the app and its desktop (its activity in
Workspaces) and has a box to leave it closed (`restoreSplit`, tested in `server/tests/session_model_test.mjs`). Until
the question is answered the saved list stays as it was, so a logout meanwhile loses nothing.

**What is saved.** `sdk/sessionrestore.jsx` keeps a debounced snapshot of the windows store (2 s, only when it
changed) in `settings.sessionSaved`, in `settings.json`, which is already on `lord.fs`'s deny list; no new file.
That write and the logout's are `lord.settings.save(text, true)`: fsynced, file and folder, because they must
survive the power cut they are for. Each entry is a typed Dock id (`dockIdOfWindow`), a frame, maximized,
minimized and the snap zone; never an Exec line, argv, environment, pid, title or a Linux app's document. A
LordOS app's `args` are kept only for the fields listed per app in `sdk/sessionmodel.js`, without `nonce`. Left
out: windows with no `.desktop`, hidden apps, Force Quit, About This App, the installer, the sandbox probe,
Screenshots' editor, picture-in-picture. The file can be written by any program the user runs, so the list is
validated again when it is read, the same rules (`server/tests/session_model_test.mjs`).

**The marker.** `sessionSaved.clean` is false from the moment a session starts. It turns true in `flushSession()`
(`session.quit`, Search's Log Out, the power dialog before it asks lord-sessiond; a refusal undoes it) or in
`__lordBeforeExit`, which `main.c` calls after the main loop. A session that never gets there leaves it false,
and that is what "unclean" means. Switching theme is not an end, and never logs out (it happens live in the same
session, `docs/THEMES-GUIDE.md` "Switching"): the marker says `'theme'` and `themeReopen` does the work; a switch
that `lord.themes.use` refuses puts the marker back to false (`unmarkThemeSwitch`) and the session goes on.

Worker threads start before `main.c` blocks `SIGTERM`, so a signal used to end the process on one of them
without leaving the loop (seen on VM 125: gone in under 300 ms, nothing written). A handler now forwards it to
the main thread's signalfd, so every signal stop runs the normal end of a session, including `term_shutdown`.

**Coming back.** Up to 12 windows, 450 ms apart, through the Dock's own path (`launchDockItem`: `launchApp`,
`lord.apps.launchPackage`, `lord.apps.launch(desktop id)`). A LordOS app opens with `wm.open` and its frame. A
Linux window is a new process, so its saved frame waits by Dock id and the first new window of that app takes it
(90 s at most). What is already open is not opened twice (Open at Login, the Terminal's live sessions). The
window that was in front ends in front. Nothing runs on a live system, the login screen or in an isolated app.

**At the end of a session** `wl_close_all()` sends every window `xdg_toplevel.close` (or `WM_DELETE_WINDOW`) and
waits up to 3 s for those apps to leave, before `wl_stop()`. Without it a browser records a crash. An app that
doesn't answer (seen with a stopped one: 3.4 s in all) or asks something back is cut as before.

**Browsers.** Settings → Session → **Browser tabs** runs the closed action `browser-restore on|off`
(`hw_admin.c`), which writes fixed text only: `/etc/chromium/policies/recommended/lordos-session.json`
(`RestoreOnStartup: 1`, recommended, so the user can still change it in the browser) and
`/etc/firefox-esr/lordos-session.js` (`browser.startup.page` 3); `off` removes both, and so does `postrm`.
These are machine-wide: the last session to apply its setting wins. On VM 125, Chromium and Firefox ESR
brought their pages back after a logout and a reboot with no crash notice. After a forced power-off Firefox
came back alone; Chromium shows its own "Restore pages?" and its button brought the tab back: LordOS can't
answer that for it, and an app with no such feature loses what it had open (only the window returns).

What doesn't come back: the state inside a Linux app, a Files window's current folder when it wasn't the one it
opened with (only `args` are saved), a Terminal's shells after a reboot (a new one opens in its window).

### What starts at login

The Dock's Open at Login apps (`settings.loginApps`, `sdk/dock.js`) and the machines that start with the session
(`settings.machinesAtLogin`, `apps/machines/ties.js`) start **once per session**. The interface's JavaScript asks each
time it starts, and that is not only the login: a theme switch discards it and starts it again. Until 0.8.10.3 every
theme switch therefore opened the login apps again, and started a machine the person had just turned off.

- **Who remembers.** lord-server (`server/src/loginonce.c`, `lord.login`): per kind, the ids still to start.
  `lord.login.begin(kind, ids)` takes the list only the first time in the session, `lord.login.next(kind)` gives the next
  id and takes it off before it starts. `sdk/loginonce.js` is the SDK's side. An empty list counts as begun, so an app or a
  machine turned on in the middle of a session waits for the next login. Two kinds have no ids and are only
  "already done in this session": `kvm`, Machines' quiet request for `/dev/kvm` (`apps/machines/kvmready.js`), and
  `firewall`, the notification about saved rules that aren't in force (`sdk/firewallnotice.js`, FIREWALL.md).
- **What it survives.** A theme switch, a language change and a restart of the interface in the same process: the list is
  in lord-server's memory. lord-server dying: it is also in `$XDG_RUNTIME_DIR/lordos/login-started` (0600, replaced by a
  rename, never through a link), so the session signed in after a crash doesn't start them again; what was open is
  Session restore's question.
- **When it ends.** `login_end()`, first thing after the main loop: a log out, Restart, Shut Down or a signal. A power cut
  or a reset empties the folder, which is in memory.
- **Who can touch it.** The list says what is left to start, never what may start: an id is started only if the
  person's own list in `settings.json` still has it, through the same path as a Dock click. `lord.fs` neither reads nor
  writes `/run`, an isolated app's sandbox and a Flatpak don't have the folder, the broker has no `lord.login`, and a
  community theme is refused it (`jst_policy` has no rule for it).
- **Session restore.** An app that comes back with its windows isn't opened by Open at Login too, also when its turn (one
  window every 450 ms) comes after Open at Login's 3 s.

Tests: `build/loginonce-test`; `tests/loginonce_headless.sh` (the real Flow and Classic: the login, a theme switch, a
language change, lord-server killed, the next session, eight windows that come back).

## cgroups: one subtree per session

Each app in a session goes into its own cgroup v2 (a «scope») so monitoring can attribute traffic
and hardware and so limits can be applied (see [PRIVACY.md](PRIVACY.md)). `lord-server` runs
without root, so `lord-sessiond` **delegates** a subtree to it:

- `lordos.service` has `Delegate=yes`. At startup, `lord-sessiond` moves itself to the
  `supervisor` leaf (`cgroup_service_init`, `server/src/sec/cgroup.c`), so the service root has
  no processes and can enable `cpu memory pids` for its children.
- When a user's session is created (`spawn` in `sess.c`), the child —still root, before
  `lord-server`'s `execve`— calls `cgroup_delegate_session(uid, gid)`: it creates
  `lordos-session-<uid>/server`, moves itself there and hands the subtree to the user (`chown`).
- `lord-server` creates its apps' scopes as siblings of `server`, without root:
  `app-lordos-lpk-<id>.scope` (isolated `.lpk` apps) and `app-lordos-<id>.scope` (Linux apps).
- **Update (root-owned scopes):** the subtree is no longer chowned to the user. The scopes are
  created by `lord-sessiond` (a root child on `/run/lordos/cgroup.sock`, `remote/cgsup.c`) when
  `lord-server`, or a child it forked right before exec, asks to be placed; all of them, and
  every `cgroup.procs`, are root's. After a restart the new `lord-sessiond` hardens the subtrees
  of the sessions that survived. The same socket takes one more request, `reclaim <scope>` (approved 2026-12-06): a
  long-hidden web app's or Linux app's scope of the asking session gives memory back to fast swap. See `PRIVACY.md`,
  «Root-owned app scopes».
- The login screen and the web connections stay in `supervisor`.
- **Restarts on systemd 258 and later** (GitHub #140): systemd 258 (commit f8f67eab) starts a delegated
  unit's new main process in the unit's root cgroup and applies `DelegateSubgroup=` afterwards; 257 started
  it in `supervisor` directly. The root enables `cpu memory pids` for the sessions, and each surviving
  session enables them for its scopes, so the start failed with "Failed to spawn executor: Device or
  resource busy" (`clone3(CLONE_INTO_CGROUP)` into a cgroup with controllers on). systemd 261's own
  clean-up at stop can't help while a session's subtree uses them. The unit's first `ExecStartPre`
  (a control process, in the unit's `.control` subgroup) runs `lord-sessiond --release-cgroups`: it notes
  every non-default `memory.high`, `memory.max`, `cpu.max` and `cpu.weight` of the sessions' leaves and
  scopes, turns the controllers off in each session and then in the root (the kernel refuses the root
  first; disabling them in a session with live leaves is allowed), and the new `lord-sessiond` turns them
  on again in `cgroup_service_init` and writes the noted limits back. A release merges into notes not yet put back (`cgroup_merge_notes`: the fresh value wins, notes for gone leaves drop), since after a failed start the limits are no longer readable; the file is removed only when every limit took. The sessions run on throughout, their
  scopes unlimited for about a second. Checked on cgroup v2 in a delegated scope (the order, the lost
  limit, a process entering the root once the controllers are off) and in `build/cgroup-restart-test`; the
  unit itself not yet on systemd 258 or later.

```
lordos.service
├─supervisor                 lord-sessiond, login screen, web connections
├─lordos-session-1000        (lord's)
│ ├─server                   its lord-server and its helper (memory.low, see "Memory" below)
│ ├─app-lordos-lpk-evil.scope
│ └─app-lordos-featherpad.scope
└─lordos-session-1001        (bob's)
  └─server
```

Tested in VM 122: `lord` on the monitor, `bob` logging in through the browser (new session in
`lordos-session-1001`) and `lord` through the browser (the same session as the monitor); fast
user switching from `lord` to `bob` and back, with `lord`'s apps (FeatherPad and an isolated app)
alive. With `KillMode=process`, a service restart leaves the sessions in their subtrees.

Without `Delegate=yes` (or `lord-server` run standalone with sudo, as in development) everything
works as before: apps run without a scope and a warning goes to the log.

## Memory: the desktop is reclaimed last, a runaway app first

QA of 0.8.10 (VM 146: 5.7 GB, no swap): GNOME Web opening a 20000x20000 PNG grew its web process past 4 GB, the whole
system went into reclaim, and lord-server's main thread waited in page faults (the stall watchdog's "waiting
(uninterruptible)") until the kernel's global OOM killer ended the web process. Linux apps had no memory limit and
nothing protected the compositor. Three fixed rules now (`server/src/sec/cgroup.h`, "Memory protection of the
desktop"); none takes a value from a user or an app:

- **memory.low for the compositor and the login screen.** `cgroup_delegate_session` writes memory.low on the session
  folder and its `server` leaf: RAM/12, from 128 MB to 512 MB (`cgroup_server_low_mb`). `cgroup_service_init` writes
  RAM/24, from 64 MB to 256 MB, on `supervisor`, where the login and lock screen runs beside lord-sessiond
  (`cgroup_supervisor_low_mb`), and writes the sessions' values again after a restart (#140 turns the memory
  controller off for a moment, which drops them). The kernel honours memory.low only as far as every parent carries
  as much, so `lordos.service` has `MemoryLow=12.5%` and the package adds
  `/usr/lib/systemd/system/system.slice.d/lordos-memory.conf` with the same. memory.low only keeps the kernel from
  reclaiming those pages while others can be reclaimed; nothing is set aside, and with `memory_recursiveprot` (Debian's
  default) what the leaves don't use goes to their siblings.
- **The OOM score.** lord-sessiond starts each lord-server, the session's and the login screen's, with
  `oom_score_adj` -800 (`CG_SERVER_OOM_ADJ`, `cgroup_oom_protect_self` in `sess.c`), so the global OOM killer takes an
  app first. A write by a process with `CAP_SYS_RESOURCE` also sets the target's floor (`oom_score_adj_min`), and the
  value and the floor are inherited by everything lord-server starts, whatever the path (fork, posix_spawn, vfork,
  clone): any child could otherwise put itself back to -800 after raising it. Only root can lift that floor, so root
  does it, and nothing relies on the child resetting itself:
  - lord-sessiond writes 0 for every process it places in a scope and reads it back before it answers; if that fails
    the placement is refused (`cgroup_place_serve`, `cgroup_oom_zero`). Linux and Flatpak apps, the Terminal's shell,
    the helpers with a scope, Xwayland, web apps and machines all go through it.
  - For whatever is never placed (lord-server's log writer and administration helper, a helper started without a
    scope, a Terminal whose placement failed), lord-sessiond's placement child sweeps the whole `lordos.service` tree
    after each request and every second, and puts back to 0 every process with a negative score besides the
    lord-server pids it started itself (`rd_shared` sessions and `greeter_pid`, and only while that pid still runs
    lord-server or, before its exec, lord-sessiond's binary; `cgroup_oom_sweep`, `remote/cgsup.c`). No process can
    leave the tree (its `cgroup.procs` are root's), so nothing is missed; a child keeps the inherited value for at most
    about a second.
  - `build/cgmem-test` (as root) starts children of a stand-in compositor by fork, posix_spawn, vfork + exec and a
    shell on a pseudo-terminal: before the sweep each can put itself back to -800, after it each is at 0 and refused
    -1, and the stand-in keeps -800.
- **Limits for Linux apps and the Terminal.** `app_scope_enter` (Linux and Flatpak apps) and the Terminal's
  `lordos-net-terminal.scope` ask for memory.max = RAM less a reserve of a third (1.5 GB to 4 GB), never under half the
  RAM (`cgroup_app_mem_limits`): 3.8 GB on 5.7 GB, 5.1 GB on 8 GB, 11.4 GB on 16 GB. At memory.max the kernel's OOM
  killer ends a process of that scope only (GNOME Web's web process, not the browser), while the rest of the desktop
  still has memory. memory.high (a tenth under memory.max) is set only when the machine has swap, where it sends the
  app's pages to swap first. Without swap an app's anonymous memory can't be reclaimed, so memory.high only throttles
  it: on VM 146 GNOME Web sat frozen for more than 8 minutes between memory.high and memory.max (a memory.high 1/32
  under memory.max), and a test app for over 5 minutes (a tenth under). Each app has its own scope, so two large apps
  together can still fill the RAM; then the OOM score above decides. lord-sessiond's largest accepted value went from
  64 GB to 4 TB (`CG_LIMIT_MAX_MB`) so a large machine's limit is not dropped.

- **Compressed swap in RAM (zram), on by default since 0.8.10.1** (approved by the maintainer on 2026-12-07). The
  `lordos` package Depends on Debian's `systemd-zram-generator` and ships
  `/usr/lib/systemd/zram-generator.conf.d/50-lordos.conf` (`packaging/systemd/zram-generator-lordos.conf`): at every
  boot `/dev/zram0` becomes a swap of half the RAM, at most 8 GB of pages before compression (`min(ram / 2, 8192)`),
  compressed with zstd, at priority 100. The device holds only what is in it, compressed; nothing is set aside. The
  installer's swap file (priority -2, sized by `apps/installer/templates.js`) stays behind it and takes what doesn't
  fit; fstab and the swap file are never changed, so a system someone set up to hibernate to its disk swap still
  resumes from it (a zram device can't hold a hibernation image, and LordOS itself doesn't set up hibernation). The
  Raspberry Pi image, which has no swap file, gets the same device (2 GB on a 4 GB board, 8 GB on 16 GB; LordOS's
  kernel has zram as a module with zstd); the live ISO session too. Consequences: every machine now "has swap", so
  Linux apps get the memory.high above, whose pages go to zram first; and the reclaim of web and Linux apps out of
  sight for 15 minutes (`reclaim <scope>`, [WEBAPPS.md](WEBAPPS.md) "Out of sight: memory") now runs by default,
  root writing no more than the zram has room for (`cgroup_reclaim_fit`: what didn't fit would go to the disk). Turning
  it off: a symlink to `/dev/null` at `/etc/systemd/zram-generator.conf.d/50-lordos.conf` gives Debian's own smaller
  device back (`min(ram / 2, 4096)`, the kernel's compressor); `systemd.zram=0` on the kernel's command line makes
  none. Existing installs get it from migration `016-0.8.10.1-zram` ([UPDATES.md](UPDATES.md), "Migrations"), without
  a restart.
  **At a shutdown it is turned off last** (since 0.8.10.3, #500). Before, systemd turned it off while the
  session's programs were still running (they outlive `lordos.service`, `KillMode=process`), so everything in it was
  decompressed first: 0.6 s for 1.2 GB on a test VM. Two things stopped it: the slice systemd makes for
  `systemd-zram-setup@.service`, and the swap units it derives from `/dev/disk/by-diskseq`, `by-label` and `by-uuid`.
  The drop-in `systemd-zram-setup@.service.d/50-lordos.conf` puts the unit in `system.slice` and
  `61-lordos-zram.rules` gives zram devices no such links; `systemd-shutdown` then turns the swap off after every
  process has ended. Disk swap is not touched. An installed system gets both with the package, from its next boot.

### Memory pressure guard (on by default since 0.8.10.1)

The limits above end a single runaway app. Several large apps together can still fill the RAM while each stays under
its own memory.max, and then the compositor waits in reclaim until the kernel's global OOM killer runs. Measured on
VM 146 (5.7 GB, no swap) with two test apps holding 2.7 GB each: the compositor's main loop was away **59.6 s**, the
kernel killed one of them, and the stall watchdog had stopped the JavaScript task that was running after 10 s, which
left the desktop showing the same frame until the session was restarted.

The guard (`server/src/sec/memguard.h`, run by lord-sessiond's placement child, `remote/cgsup.c`) acts on what the
person sees, the compositor's own memory pressure:

- **On by default** (the maintainer's decision of 2026-12-07). Migration `017-0.8.10.1-memory-guard`
  ([UPDATES.md](UPDATES.md), "Migrations") writes `/etc/lordos/memory-guard` once, on the update to 0.8.10.1 and on
  every new install (the ISO, the Raspberry Pi image and `install.sh` configure the `lordos` package, whose postinst
  runs the migrations); it is recorded as done, so it never runs again and a guard someone turned off stays off.
  Settings → General → Memory → "Close an app when memory runs out" runs the closed admin action `memory-guard on|off`
  (administrators only), which writes or removes that file (root, 0644). The guard reads it each second and does
  nothing without it (a file of another owner, writable by others or a link counts as off).
  `lord.power.memoryGuard()` reads it back for Settings.
- **The signal.** A PSI trigger on each session's `server` leaf (`memory.pressure`, "some 500000 2000000": the
  compositor waited half a second within two). It acts only when MemAvailable is under an eighth of the RAM (at most
  512 MB).
- **Whose memory.** The session that uses the most (`memory.current` of each `lordos-session-<uid>` folder), whoever's
  compositor stalled: another user's hog never costs this user an app (`mg_pick_session`). Each session has its own
  10 s cooldown after a kill there; while the largest session is cooling down nothing is done (a smaller session is
  never taken instead), and a pass that finds no app to end records no kill time.
- **The victim.** The process with the most resident memory, at least 256 MB, in that session's Linux and Flatpak app
  scopes (`app-lordos-<id>.scope`, `app-lordos-fp-<id>.scope`) and the Terminal's (`lordos-net-terminal.scope`), as
  the kernel would choose but before the freeze: GNOME Web's web process, not the browser. Never lord-server, a
  LordOS helper, an `.lpk` app (`app-lordos-lpk-`), LordOS's own scopes (`app-lordos-lordos-`, `app-lordos-media`) or
  a machine. The kill opens a pidfd first, then requires the process's whole cgroup (`0::/…/lordos-session-<uid>/<scope>`)
  to be exactly the one it was picked from, and sends `SIGKILL` to that pidfd only: a reused pid, or another user's
  scope of the same name, is refused (`mg_kill`). Nothing from a user, an app or a request picks it.
- **Telling the person.** lord-sessiond appends `<epoch> <pid> <app> <process> <MB>` to `/run/lordos/memguard/<uid>`
  (root, 0644); the session's lord-server reads new lines once a second (root-owned regular file only) and sends the
  hw event `memory-guard`, which the theme shows as a notification with the app's own name ("An app was closed to free
  memory: GNOME Web was using 3100 MB …"). lord-sessiond's log has the same line.
- The placement child locks its memory (`mlockall`) while the guard is on, so it doesn't wait in reclaim itself.

Measured on VM 146 with the same two test apps and the guard on: the guard ended the first one (2760 MB) when the
compositor stalled, the longest compositor round trip was **799 ms**, no watchdog, no kernel OOM kill, and the
notification named the app. `build/memguard-test` covers the scopes it may touch, when it acts, the victim on a
stand-in session, the whole-path check (another session's scope of the same name refused, the picked one killed),
the session choice with its cooldowns, the notes and the switch file.

Measured on VM 146 (`build/cgmem-test` checks the numbers; the runs are in the CHANGELOG entry).

## Autologin

It's configured in `/etc/lordos/session.conf`: `AUTOLOGIN=user`, or empty to use the login
screen. lord-sessiond, the `user-*` actions and Settings read it with the same code (`server/src/conffile.h`,
`build/conffile-test`): the key starts its line (a comment or `AUTOLOGIN = user` isn't it), quotes are allowed, and the
last line with it wins, also when it is empty. There is no drop-in folder.

- **Installed system:** the installer writes an empty `AUTOLOGIN=`. You log in through the login
  screen.
- **Settings → Users → «Automatic login»:** off by default; it's changed by the
  `user-autologin` action.
- **Live ISO:** `AUTOLOGIN=lordos`. The `lordos` user has no password, so after locking you get
  back in with the field empty. This only applies:
  - on the monitor;
  - to the autologin user;
  - never from the network.

## Settings → Users

![Users](login-settings-users.png)

The list comes from `lord.users.list()`, read-only: accounts with uid 1000–59999 and a real
shell. It shows the avatar, whether the user is an administrator and whether they have an open
session. Everything that changes something goes through closed `admin.c` actions
(`server/src/users/users_admin.c`), validated on the root side:

| Action            | Argument (lines)                           | Who                                           |
|-------------------|--------------------------------------------|-----------------------------------------------|
| `user-add`        | name, full name, password, admin           | administrator                                 |
| `user-del`        | name, keep folder (0/1)                    | administrator; not one's own nor the last admin |
| `user-passwd`     | name, new, current                         | one's own, with the current one; someone else's, an administrator |
| `user-admin`      | name, 0/1 (see "Who is an administrator")  | administrator; not the last admin             |
| `user-avatar`     | name, color `#rrggbb`, image               | one's own, or an administrator                |
| `user-autologin`  | name or empty                              | administrator                                 |

- **Who is an administrator:** a member of `sudo`, `admin` or `wheel`, as the primary group or a
  supplementary one, by the system's files right now. It's one closed list, fixed in
  `server/src/users/admingroups.h` and never configurable from JS or any input, used by every
  root-side check: `admin.c` (who may run the administrator actions), `user-add`, `user-del`,
  `user-admin`, the admin rescue, `lordos-firstrun`, `lord-sessiond` (the login screen's list and
  who may restart or shut down with other sessions open) and `lord-fand` (who may change the fans);
  lord-server's `lord.users.list()` and `lord.sys.info().admin` show it from the same list (the
  latter by the session's own groups). No other file keeps its own copy of the list.
  - Making someone an administrator (`user-add` with admin, `user-admin name 1`, the rescue,
    the Raspberry Pi first run) adds them to `sudo`, or to `wheel` where there is no `sudo` group
    (Arch, Fedora); never to `admin`. With neither group it fails with `users.groupFailed` and, for
    `user-add`, creates nothing.
  - Removing it (`user-admin name 0`) takes the user out of **every** group of the list they are in
    (`/usr/bin/gpasswd --delete`, one per group) and then checks that they no longer are one;
    otherwise `users.groupFailed`. A user whose **primary** group is one of them can't be taken out
    with `gpasswd`: it's refused before anything changes (`users.adminPrimaryGroup`); as root,
    change their primary group (`usermod -g`) first.
  - "The last administrator" (`user-del`, `user-admin name 0`) counts people's accounts (uid
    1000–59999) by the same rule, so someone only in `wheel` or `admin` counts too.
- **Passwords:**
  - they're written with `chpasswd` through standard input, never in argv;
  - the helper wipes the argument from memory after using it;
  - the SDK doesn't keep it in the "in progress" notice (`quiet`).
- **Avatar image:**
  - it must be a path in the requester's home folder;
  - it's read with their permissions (`setfsuid`), so root reads nothing the user couldn't read;
  - PNG or JPEG only, up to 4 MB.
- **Avatars:** they're kept in `/var/lib/lordos/users/<u>.json` (the color) and `<u>.png` (the
  image). The login screen can read them; each user's home, it can't.
- **New user:**
  - it is created with the common folders in the system language (Escritorio, Documentos,
    Descargas, Música, Imágenes and Videos; in English or Portuguese if that is the language), its
    `~/.config/user-dirs.dirs` and `user-dirs.locale` (xdg-user-dirs), plus `settings.json` and
    `locale.conf`. The list lives in one place, `server/src/users/homedirs.c`, which the installer
    uses too; it matches `lordos-live-prep`. Test: `build/homedirs-test`;
    ![new user ana, created with her folders](system-new-user.png)
  - the username is suggested from the full name;
  - it joins `pipewire` and `plugdev`, and `audio`, `video` and `render` when those groups exist:
    `lord-sessiond` sessions have no logind seat, so there are no `uaccess` ACLs, and without
    them a new user only got PipeWire's dummy output (integration QA, VM 122). `input` is not
    added: `lord-sessiond` lends the input devices to the session on the monitor.
  - it joins `scanner` too (0.8.10.3, GitHub #370): libsane1's udev rule gives a USB scanner SANE knows to that
    group (`setfacl g:scanner:rw`), the only way a scanner reaches a session without `uaccess`. The group normally
    comes with `sane-utils`; migration `019-0.8.10.3-scanner-group` makes it where it is missing and, on an update,
    adds every person's account (uid 1000–59999) to it; the installer, `install.sh` and the first-run setup add the
    first user. It takes effect after a restart (the person's services keep their old groups across a sign-out). It gives the scanner's device node only; finding USB scanners in the
    Scanner app (SANE) is a separate piece of work, not done.

## Security

| Process                           | Runs as         | What it can do                                                   |
|-----------------------------------|-----------------|------------------------------------------------------------------|
| `lord-sessiond` (main)            | root            | reads shadow, opens and lends the card and input, creates sessions, reboots or shuts down (login screen, or the monitor's session under the rule above); doesn't read pixels |
| `lord-netd`                       | root            | only the `net-*` actions of `admin.c` (NETWORK.md); talks only to the sessions' root helpers (`netd.sock` 0600) |
| login screen                      | `lordos-greeter` | draw and request; no admin helper and no access to homes        |
| session                           | the user        | the usual (the `admin.c` helper with its closed list); the card and input only while it's on the monitor |
| web connection                    | root → user     | drops root as soon as it knows whose session it is (REMOTE.md)   |

- **Messages from the sessions:** lord-sessiond's connection (`RP_SEAT`) doesn't receive the
  screen. It only reads short JSON of up to 4 KB and skips everything else without interpreting
  it. Screen rectangles are processed by the web bridge, which already runs as the user.
- **Binaries:** sessions are only created with a `lord-server` owned by root that nobody else can
  write. `insecure_dev=1` in `/etc/lordos/remote/config` allows it in a development VM.
- **Locking really takes the session off the monitor:** it isn't a layer on top of the desktop.
  If the user's session hangs, the login screen keeps working.

## Files

| Path                                   | What it is                                                |
|----------------------------------------|-----------------------------------------------------------|
| `server/src/remote/sessiond.c`         | the main process                                          |
| `server/src/remote/monitor.c`          | the monitor: lend and revoke the card and input           |
| `server/src/remote/sess.c`             | accounts, passwords, waits, creating and finding sessions |
| `server/src/remote/mirror.c`           | session side: viewers, lent monitor, size, requests       |
| `server/src/remote/proto.h`            | the local protocol                                        |
| `server/src/users/users_admin.c`       | `user-*` actions                                          |
| `server/src/users/homedirs.c`          | common folders and `user-dirs.dirs` (Users and the installer) |
| `server/src/remote/netsup.c`           | starts, supervises and adopts `lord-netd` (NETWORK.md)       |
| `/run/lordos/netd.sock`, `netd.pid`, `netd.enabled` | the system network (NETWORK.md)                 |
| `server/src/sec/cgroup.c`              | per-session cgroup subtree and per-app scopes (`Delegate=yes`) |
| `themes/greeter/`                      | the login screen                                          |
| `apps/settings/Users.jsx`              | Settings → Users                                          |
| `/run/lordos/status.json`              | sessions, who's on the monitor and who's connected over the network |
| `/run/lordos/first-frame`              | the first session frame of this boot is on the monitor (boot splash hand-off) |
| `/run/lordos/no-display`               | no usable display: the boot splash ends without keeping its frame |
| `tools/boot/lordos-splash`, `tools/boot/systemd/` | the boot splash hand-off: `deactivate`, `quit` and the units |
| `/etc/lordos/session.conf`             | `AUTOLOGIN=`                                              |
| `server/src/lordlog.c`                 | the log folders and the `lord-log` child that stamps lord-sessiond's lines (0.8.8.8) |
| `/var/log/lordos/lord-sessiond.log`    | lord-sessiond's log (root, 0640; also still in the journal)  |
| `/var/log/lordos/users/<user>/`        | each user's log folder, made by lord-sessiond at each login before the session starts (SYSTEM.md, "Log files") |

## Screenshots

- ![session on the monitor compositing on the GPU (llvmpipe, LORD_GPU=1) after going through the login screen](login-session-gpu.png)
- ![wrong password](login-error.png)
- ![locked screen](login-locked.png)
- ![logo menu: lock and switch user](login-menu.png)
- ![bob on the monitor while lord's session stays open](login-session-second-user.png)
- ![restart with open sessions](login-restart.png)
- ![new user](login-new-user.png)
- ![delete a user](login-delete-user.png)

## Pending

- **Multiple monitors:** since 0.8.0 the session drives every display of the lent card
  (`display_attach` → `outputs_apply` in `main.c`, see [DISPLAYS.md](DISPLAYS.md)). The lend/revoke
  cycle with several real monitors was exercised on one PC with a Radeon RX 580 (amdgpu) and three monitors:
  it brought 0.8.8.6's login screen on the chosen main display and 0.8.8.7's hand-off with a black frame and
  CLOSEFB, so DisplayPort monitors keep their signal across lock, logout and login. Sessions on real hardware are
  known from 32 machines ([HARDWARE-REPORT.md](HARDWARE-REPORT.md)): Intel graphics from Ironlake to Whiskey Lake,
  Skylake, Tiger Lake (one of them a hybrid laptop with an NVIDIA card), a Raptor Lake Iris Xe, Cherry Trail, Braswell and Gemini Lake, five AMD generations (TeraScale 2 to RDNA 4), laptop panels, four laptops
  with an external monitor, two monitors at 120 Hz (RX 7800 XT), an NVIDIA RTX 3060 on the proprietary driver, drawn
  with the CPU, a GTX 1070 on the proprietary driver, composed on the GPU, and an RTX 5070 Ti on NVIDIA's open kernel modules. Untested: nouveau and NVK, AMD integrated graphics,
  Intel between Whiskey Lake and Raptor Lake and newer, DisplayPort MST hubs.
- **Text consoles:** Ctrl+Alt+F2 doesn't switch consoles while LordOS is running, as before.
- **Choosing the avatar image:** today it's a hand-typed path; the file picker is missing.
- **Testing with more real cards:** in the VMs the GPU is tested only with `LORD_GPU=1` and llvmpipe; on
  real hardware see [HARDWARE-REPORT.md](HARDWARE-REPORT.md) (14 Intel, 4 AMD, 0 NVIDIA; a live USB on one laptop).
  NVIDIA cards, AMD APUs and Intel graphics newer than Whiskey Lake are untested.
