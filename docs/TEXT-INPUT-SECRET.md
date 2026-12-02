# Secret fields: a password that never reaches JavaScript

LordOS's text fields (`TextInput`, `TextArea`; `sdk/components.jsx`) live in the shell's JavaScript: lord-server sends
every key as an event and the field's value is a string. A JavaScript string can't be wiped. The engine may copy it, it
may be shared with other references, and it stays in memory until the collector frees it. `secure` on a `TextInput`
hides the characters, keeps the field out of captures, input methods and the Hands tree, but the value is still a
string.

A **secret field** is for the passwords where that is not good enough. It was approved by the maintainer on 2026-12-02
for Hands' password prompt (docs/HANDS.md "Staying on"), and it is the same idea the authentication agent has always
used for a Linux app's administrator prompt (`server/src/hw/pkagent.c`), made reusable.

## How it works

| Piece | Where |
|---|---|
| The field: buffer, keys, wipe | `server/src/secret/secfield.{c,h}` (the locked page is `hw/pkfield.c`'s) |
| `lord.secret.open()`, `close(handle)`, `chars(handle)` | `server/src/ui/js_secfield.c` (the desktop's own context only) |
| The drawn field | `sdk/secretfield.jsx` (`SecretField`, `openSecret`, `closeSecret`) |
| Its first user | `sdk/hands.jsx` `HandsConfirm` → `lord.hands.confirmPassword(handle)` |

1. The shell calls `lord.secret.open()` and gets a **handle**, a number. Opening is the person's doing: it is refused
   while an AI agent's input is the last input (`hands_native_guard` `secret.open`, and in the native).
2. From then on lord-server takes the keys of **this computer's keyboards** itself, in `on_input`, before JavaScript,
   an input method or a Wayland client sees them (`secfield_key`, right after the authentication agent's own check).
   Text goes into the buffer as the layout types it: dead keys, Compose and AltGr levels are applied by
   `keyboard.c` (xkbcommon) before the field gets the character. Backspace removes one whole character. Keys with Ctrl,
   Alt or the logo key, arrows, Tab and function keys do nothing.
3. The shell is told `__lordSecret(handle, what, chars)`: `change` with the **number of characters** (it draws that many
   dots), `submit` (Enter), `cancel` (Escape: already wiped and closed) and `closed` (wiped and closed by lord-server:
   the time limit, the lock, a stop). Never any text. **No native returns what was typed.**
4. The text is used **once, in C**, by the native the field was opened for, which is given the handle:
   `secfield_take(handle, use, ctx)` calls `use` with the buffer and then wipes and closes the field whatever happened.
   Hands' `confirmPassword` hands it to the root helper's `user-verify`.

## What it guarantees, and what it doesn't

- **The buffer** is one page, locked in memory (never swapped), marked `MADV_DONTDUMP` (not in a core dump whatever the
  core limit is) and `MADV_DONTFORK` (not inherited by a child). 512 bytes are used; a text that doesn't fit is refused
  whole, never cut inside a character.
- **Wiped** (`explicit_bzero`) and closed: when it is consumed; on Escape; on `close` (the shell's Cancel, the field
  unmounting); after 5 minutes open; when the screen locks, the user is switched or the session leaves the monitor; when
  the shell's JavaScript context goes away; and when another field is opened. **One field at a time**; a handle is
  never reused in a session.
- **Only real keys.** Keys from a remote-desktop viewer, the screen-sharing API, the test hooks and an AI agent are
  dropped while a field is open, as for the authentication prompt. Someone working only through the remote desktop
  can't type into a secret field.
- **No selection, copy, cut, drag or primary selection**: there is no text in JavaScript or on a surface to act on.
  **Paste is off**: the clipboard's text would have to pass through the shell. **No input method** composes into it,
  as into no password field.
- **Not encrypted, on purpose.** "Encrypting" the buffer with a key kept in the same process would protect nothing
  and only look like protection. What protects the password is that it is short-lived, wiped, never copied into
  JavaScript, and that other programs of the session can't read lord-server's memory (below).
- **What it does not stop**: a program in the `input` group can read `/dev/input` itself, as with any password typed
  in the session (docs/PRIVACY.md); root can read anything. The number of characters is known to the shell (it draws
  the dots), and so to a screen capture's timing, though the prompt itself is protected (black in captures).

## lord-server and core dumps

In a session lord-server starts as root and drops to the user. The kernel then marks the process **not dumpable**
(`fs.suid_dumpable` is 0 on LordOS): no core file, and `/proc/<pid>/mem`, `environ` and `ptrace` are closed to the
user's other programs. This is the kernel's doing, not a `prctl` of ours, so a lord-server started by hand without
root (a developer's build, the headless test desktop) is dumpable. The secret field's page is `MADV_DONTDUMP` either
way. Setting `PR_SET_DUMPABLE 0` explicitly would cost nothing in a session, where it is already so; in a developer's
run it would remove core files and `gdb -p` as the same user, which is what those runs are for. It was left as it is.

## Other password fields

Only Hands' prompt uses a secret field so far. The others still use `TextInput secure`: Wi-Fi and VPN passwords
(Settings → Network), the vault's and the keyring's unlock (Passwords, `KeyringPrompt`), a mail account's password
(Mail's setup), a user's password (Settings → Users), Backups' passphrase, a machine's recovery key, remote desktop and
SSH sign-ins. Each needs a native consumer for its secret (a C path from the buffer to the helper that uses it) before
it can move; several pass the secret inside a larger request built in JavaScript today.
