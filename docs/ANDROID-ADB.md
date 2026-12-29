# Debugging Android with adb

Settings → Android → Debugging (adb). In development: it needs a lord-droid whose capability line says `adb`.

The switch lets the person use Debian's `adb` program with LordOS's Android from a terminal: `adb install`, `logcat`,
`shell`, `push`, `pull`. It is off by default, asks for the person's password, works only inside this computer and never
outlives the session. It isn't a way for Hands or Alma to control Android.

## Design

```
adb (terminal) → the person's own adb server      → /run/lordos-android/<uid>/adb.sock → /dev/lordos-adb/adbd
                 $XDG_RUNTIME_DIR/lordos-adb/       lord-droid's relay (root's)          Android's adbd (uid shell)
                 server, a unix socket, 0600        0600, only while it is on            a unix socket, 0700 folder
```

**No network.** adb's usual transports are USB and TCP. Debian's adb 34 can also connect to a unix socket
(`adb connect localfilesystem:<path>`) and Android 17's adbd can listen on one (`service.adb.listen_addrs`), so nothing
listens on a TCP port or on vsock, in Android or outside it, and there is nothing for the firewall to see. Left alone,
adbd listens on `tcp:5555` and `vsock:5555`; lord-droid therefore writes `service.adb.listen_addrs` at every start of
Android, switch on or off. Any app can change a `service.*` property in LordOS's Android, so lord-droid doesn't rely on
it: after starting adbd, and twice a second while something is connected, it looks at the sockets adbd really listens on,
and turns debugging off when one is TCP or vsock. That includes `adb reverse tcp:...`: adbd opens that port on every
address of Android's network, so LordOS's `adb` command refuses it. Its seccomp filter refuses vsock sockets.

**Why not TCP on 127.0.0.1, or vsock.** Any account of the computer, and any Flatpak with network access, can connect to
a loopback port. vsock isn't separated by network namespaces, so virtual machines could reach it.

**The relay** (lord-droid's supervisor) accepts a connection only from a process that
- has the person's uid (`SO_PEERCRED`),
- is in the computer's own user, mount and network namespaces, so not in a Flatpak or an isolated app, and
- listens on `/run/user/<uid>/lordos-adb/server` and on no other socket, with both folders the person's and closed to
  everyone else. An ordinary adb server answers on 127.0.0.1:5037 without asking who is there, so any other account could
  use it to reach Android with this person's key; one on an abstract socket is the same. Both are refused. Each socket is
  asked itself (`pidfd_getfd`), not looked up in `/proc/net`.

These are asked again twice a second while the connection lasts. So `adb forward`, which opens a port on 127.0.0.1 that every
account can use, ends the connection; LordOS's `adb` command refuses it and says why.

LordOS doesn't start the adb server itself. It would still run as the person, so the person's other programs could use it
just the same, and LordOS would be running a program that holds their private key.

Each connection is served by a process of its own, which drops to an unprivileged uid before it copies the first byte.

**The `adb` command.** `/usr/lib/lordos/android-bin/adb`, first in a login shell's `PATH`, runs Debian's `/usr/bin/adb`.
While the switch is on it uses an adb server on a private unix socket and connects it to Android first; otherwise, or when
the command names another device or server (`-s`, `-d`, `-e`, `-t`, `-H`, `-P`, `-L`, or `ADB_SERVER_SOCKET` is set), it
runs `/usr/bin/adb` untouched. A phone on USB: `adb -d …`. Android Studio starts its own server on port 5037 and is
refused.

**Authentication** stays Android's own (`ro.adb.secure=1`; lord-droid refuses to start adbd when it isn't, or when
`ro.debuggable` isn't 0). adb makes the person's key (`~/.android/adbkey`, 0600) the first time. LordOS never opens the
private key. When the relay accepts a connection it reads `~/.android/adbkey.pub` with the person's permissions, checks
that it is one RSA-2048 key, and authorises that key in Android's `/data/misc/adb/adb_keys`. The file is deleted when
debugging is turned off and again at every start of Android, so no key stays authorised after a crash either. Android's
own "Allow USB debugging?" dialog is not used: a connection with another key stays "unauthorized".

**On and off.**

| When | What happens |
|---|---|
| Switch on | password checked by root, with the limit on wrong attempts of `user-verify`; an account without a password can't turn it on. Installing the `adb` package the first time needs an administrator |
| Switch off | the socket is removed, live connections end, the key is deleted; every process of Android's shell user is killed, adbd stops and Android's own USB and wireless debugging are turned off, then the processes are killed again. All of it is looked at afterwards: if something is still on, the switch says so and that stopping Android ends it |
| Android stops or restarts, sign-out | off; it isn't remembered |
| Screen locked | stays on: nothing on the lock screen reaches it, and a long test or `logcat` goes on like any other program |
| While on | Android isn't paused or stopped for being idle; Settings and the menu bar's Android item say it is on |

## What it can do

`adb shell` is Android's `shell` user (uid 2000), never root. It can take screenshots and record the screen, send touches
and keys, install and remove apps, grant them permissions, change Android's settings, read the notifications and the log,
and read and write Android's shared storage, `~/Android` included. It can't read other apps' private data. Windows
marked secure stay black in its screenshots, and Android's lock works as always.

**What stays after it is off:** what was changed. An installed or removed app, a permission, a setting, a file, an app that
was opened. What doesn't: programs left running with `setsid`, `nohup` or in namespaces of their own.

**Any program running with the person's account can use it while it is on, an AI agent with a terminal included.** Hands'
question for each app, its Stop button and its log don't cover adb. Asking for each program can't be enforced: the relay
only sees the adb server, and programs of one account can use each other's files and processes. So LordOS doesn't offer
it, and says so in the switch's warning. Hands and Alma can't turn it on (`handsDeny: 'never'`, and the native
refuses an agent's input).

**Flatpak apps and adb's server.** The relay refuses a sandboxed program, but not one that goes through the person's own adb
server. A Flatpak app LordOS starts can't see that server, whatever folders it was granted: its `/run/user/<uid>` is a private
one with only the app's own sockets. LordOS also passes `--nofilesystem=xdg-run/lordos-adb`. An app the person starts by hand
with `flatpak run` and that was granted `xdg-run/lordos-adb` does reach it. An isolated LordOS app can't make a unix socket.

**Android's own Developer options** can still start adbd with LordOS's switch off. Nothing outside Android can reach it: the
person's socket doesn't exist, no key is authorised, and adbd listens on the unix socket only its own user can open.
Wireless debugging turned on inside Android opens no port. Both are turned off at every start of Android and whenever
LordOS's switch is turned off.

**The key folder.** `~/.android` is an ordinary folder of the home, not one LordOS's file API refuses to write. A program that
could replace `adbkey.pub` there would only authorise a key for a connection that the relay still has to accept, and
sandboxed programs are refused by the relay whatever key they have.

## Apps installed with adb

They skip the Store's checks. They show in the launcher like any other; the Store offers Open for them, never Update.
Android's signature rule stops an app from being replaced by one signed with another key, and the system image is read-only.
Android refuses its shell user the removal of a system app. It doesn't refuse disabling one, or removing microG.

Two patches in LordOS-bridge are for the next Android image; no released image has them:
- `frameworks/base/0012` refuses the shell user the removal, the disabling and a first install of `com.android.*`,
  `org.lineageos.*`, `org.lordos.*`, `com.google.android.gms` and `com.android.vending`. A first install of any app with
  such a name is refused too: `com.android.chrome`, for example.
- `packages/modules/adb/0001` makes adbd listen only where a read-only property says, with no wireless debugging.
