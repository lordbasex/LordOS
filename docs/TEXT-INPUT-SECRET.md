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
| The fields: buffers, keys, wipe | `server/src/secret/secfield.{c,h}` (each locked page is `hw/pkfield.c`'s) |
| `lord.secret`: `open`, `add`, `focus`, `close`, `chars`, `same`, `paste`, `caps`, `usable` | `server/src/ui/js_secfield.c` (the desktop's own context only) |
| The requests built from a field's text | `server/src/secret/secuse.{c,h}` (pure; `build/secuse-test`) |
| A prompt's field, drawn | `sdk/secretfield.jsx` (`SecretField`, `openSecret`, `closeSecret`) |
| A form's field, drawn | `sdk/passwordfield.jsx` (`PasswordField`, `usePassword`, `samePasswords`) |

1. The shell asks for a field and gets a **handle**, a number. `lord.secret.open()` is a **prompt's field**: every
   other field is wiped and closed and this one has the keys at once (Hands' prompt). `lord.secret.add()` is a
   **form's field**: it stays beside the ones already open (a current password, a new one and its repeat; at most
   8 in all) and takes no key until `lord.secret.focus(handle)` gives it the keys; `focus(0)` gives the keyboard
   back and the fields keep what they hold. Taking the keyboard is the person's doing: `open` and `focus` of a
   field are refused while an AI agent's input is the last input (`hands_native_guard`, and in the natives).
2. While a field has the keys lord-server takes the keys of **this computer's keyboards** itself, in `on_input`,
   before JavaScript, an input method or a Wayland client sees them (`secfield_key`, right after the
   authentication agent's own check). Text goes into the buffer as the layout types it: dead keys, Compose and
   AltGr levels are applied by `keyboard.c` (xkbcommon) before the field gets the character. Backspace removes one
   whole character. In a prompt's field every other key does nothing. In a form's field the keys that can never
   type stay the shell's, so the desktop keeps working with the caret in a password field: Ctrl, the left Alt and
   the logo key and whatever is pressed with them (the window switcher, every shortcut), the function keys and the
   media keys. Shift, AltGr, Caps Lock and every key that types are never passed on.
3. The shell is told `__lordSecret(handle, what, chars)`: `change` with the **number of characters** (it draws
   that many dots; also sent when Caps Lock changes, for the hint), `submit` (Enter), `tab` and `backtab` (Tab and
   Shift+Tab: the shell moves the focus), `cancel` (Escape: already wiped and closed) and `closed` (wiped and
   closed by lord-server: the time limit, the lock, a stop, a prompt's field opening). Never any text. **No native
   returns what was typed.**
4. The text is used **once, in C**, by the native the field was opened for, which is given the handle:
   `secfield_take(handle, use, ctx)` calls `use` with the buffer and then wipes and closes the field whatever
   happened; `secfield_take_all` does the same for the fields of one request. A password and its repeat are
   compared in C (`secfield_same`, `lord.secret.same(a, b)`): the shell learns yes or no.

## Who uses one

| Field | The native that is given the handle | Where the text goes (as the string did before) |
|---|---|---|
| Hands' password prompt (`sdk/hands.jsx` `HandsConfirm`) | `lord.hands.confirmPassword(handle)` | the root helper's `user-verify` |
| Settings → Users, change password | `lord.users.setPassword(name, new, repeat, current)` | the root helper's `user-passwd` (`name \n new \n current`) |
| Settings → Users, a new user | `lord.users.create(name, fullName, password, repeat, admin)` | the root helper's `user-add` (`name \n full name \n password \n 0\|1`) |
| The keyring's unlock prompt (`sdk/vault.js` `KeyringPrompt`) | `lord.vault.unlockLogin(handle)` | lord-vault's `{"op":"unlock","v":"login","method":"session","password":…}` request |
| Backups, the passphrase (turn on, unlock) | `lord.backup.unlockSecret(handle, repeat, create)` | `backup_unlock` (the key is derived in the backup thread) |

Each of these natives builds the same request the shell used to build with the string in it, from the field's
buffer, and sends it where it went before: the same closed root actions with the same argument (validated on the
root side as ever), the same vault request with a JavaScript request's rights, the same `backup_unlock`. Nothing
new is reachable. The natives that send a root action or a vault request are the person's only, as
`lord.admin.request` and `lord.vault.request` are (`hands_native_guard`). The repeat is compared again in the
native, where the text is. The request's answer arrives as any other (`admin.sent(id)` in `sdk/admin.js`,
`lord.vault.poll`).

## A form's password field (`PasswordField`)

`sdk/passwordfield.jsx` draws a secret field as a `TextInput` with `secure` looks, and the form keeps a holder per
field (`usePassword()`): `chars`, `filled`, `take()` (the handle for the native; the field is empty afterwards),
`clear()`, and `samePasswords(a, b)`.

What it does: typing with dead keys, Compose and AltGr; Backspace; Enter (`onSubmit`); Escape (the field is
emptied, `onCancel`); Tab and Shift+Tab (the form's order inside `FormFields`, else the window's next control);
the "Caps Lock is on" hint (`lord.secret.caps()`); **paste** with Ctrl+V, Shift+Insert and the menu's Paste;
shortcuts and media keys while it has the keys. It is `protected` (the protected fill in every capture) and a
text field with no value to assistive technology and to an AI agent, which is refused every click and key on it.

What it does not do, and a `TextInput` with `secure` does:

- **No eye.** Showing the text would need it in JavaScript. A converted field can't show what was typed; the
  repeat field (Users, Backups) is what catches a typo.
- **No caret movement, selection, undo or middle-click paste.** There is no text on the shell's side to act on;
  typing and Backspace work at the end.
- **A failed request empties the fields.** The native wipes a field when it uses it, so after a wrong current
  password or a wrong passphrase they are typed again (before, the text stayed).
- Backups counts **characters** for its 8-character minimum; before it counted UTF-16 units (the same for every
  character of the Basic Multilingual Plane).

### When it is an ordinary field

Only this computer's keyboards type into a secret field. Where that would make a password impossible to type,
`PasswordField` is a `TextInput` with `secure`, exactly as before, and the form sends the text as before
(`pass.native` is false, `pass.text` holds it). `lord.secret.usable()` answers in C (`main.c`
`secfield_usable`); the field is an ordinary one:

- without a keyboard of this computer (a tablet, a session reached only through the remote desktop);
- while someone is connected to the remote desktop, or the screen is shared through the API (their keys are never
  typed into a secret field, so they could not type the password at all);
- while the on-screen keyboard is open (its taps are the shell's);
- in an isolated app and in a community theme's restricted context, where `lord.secret` does not exist.

Which kind is asked again when a password field appears, when one is pressed or given the keys, and when the
on-screen keyboard comes or goes. Every password field of the desktop is of the same kind at any moment, and a
change of kind empties them all.

## What it guarantees, and what it doesn't

- **The buffer** of each field is one page, locked in memory (never swapped), marked `MADV_DONTDUMP` (not in a
  core dump whatever the core limit is) and `MADV_DONTFORK` (not inherited by a child). 512 bytes are used; a text
  that doesn't fit is refused whole, never cut inside a character. The requests of "Who uses one" are put
  together in a buffer on lord-server's stack, wiped (`explicit_bzero`) as soon as they are sent.
- **Wiped** (`explicit_bzero`) and closed: when it is consumed; on Escape; on `close` (the shell's Cancel, the field
  unmounting); 5 minutes after it was opened; when the screen locks, the user is switched or the session leaves the
  monitor (every field); when the shell's JavaScript context goes away; and when a prompt's field is opened. A
  handle is never reused in a session.
- **Only real keys.** Keys from a remote-desktop viewer, the screen-sharing API, the test hooks and an AI agent
  are dropped while a field has the keys, as for the authentication prompt, and never reach a field's buffer
  whether it has the keys or not (only `on_input` feeds it).
- **Paste comes from lord-server's own copy** of what was copied (`term_clipboard`, the same text
  `lord.clipboard.get` gives the shell), added in C: one line (a line end after it is dropped), no control
  characters, whole or not at all. It never passes through the shell because of the field. As for
  `lord.clipboard.get`, nothing is pasted while an AI agent is connected and the clipboard holds a secret; the
  menu's Paste (`lord.secret.paste`) is the person's only.
- **No selection, copy, cut, drag or primary selection**: there is no text in JavaScript or on a surface to act
  on. **No input method** composes into it, as into no password field.
- **Not encrypted, on purpose.** "Encrypting" the buffer with a key kept in the same process would protect nothing
  and only look like protection. What protects the password is that it is short-lived, wiped, never copied into
  JavaScript, and that other programs of the session can't read lord-server's memory (below).
- **What it does not stop**: a program in the `input` group can read `/dev/input` itself, as with any password typed
  in the session (docs/PRIVACY.md); root can read anything. The number of characters is known to the shell (it draws
  the dots), and so is whether two fields hold the same text. The shell is LordOS's own signed code: a secret
  field keeps a password out of JavaScript's memory, it is not a wall against the shell itself (which could paste a
  guess into a second field and ask whether it is the same). The helpers the text is sent to (the root helper,
  lord-vault) handle it as they always did.

## lord-server and core dumps

In a session lord-server starts as root and drops to the user. The kernel then marks the process **not dumpable**
(`fs.suid_dumpable` is 0 on LordOS): no core file, and `/proc/<pid>/mem`, `environ` and `ptrace` are closed to the
user's other programs. This is the kernel's doing, not a `prctl` of ours, so a lord-server started by hand without
root (a developer's build, the headless test desktop) is dumpable. The secret field's page is `MADV_DONTDUMP` either
way. Setting `PR_SET_DUMPABLE 0` explicitly would cost nothing in a session, where it is already so; in a developer's
run it would remove core files and `gdb -p` as the same user, which is what those runs are for. It was left as it is.

## Password fields that have not moved

Each still uses `TextInput` with `secure` (hidden, protected in captures, off the input method, never an AI
agent's), with the value a JavaScript string. What each would need:

| Field | Why not yet | What it needs |
|---|---|---|
| Passwords' vault unlock, new vault, entries (`apps/passwords`) | An isolated app: `lord.secret` is the desktop's own context only | A decision to offer secret fields to isolated system apps: the app's keys taken by the session, a handle crossing the broker (`server/src/sec/broker*.c`) |
| Mail's account password (`apps/mail` Setup) | Isolated app, as above; the password also travels inside a larger account request | The same decision, and a C builder for the account request |
| Wi-Fi password (Settings → Network) | It goes to two places (the keyring through `keyring.set`, and `net-wifi-connect`), it can be filled from Passwords (`AutofillButton`: the vault's text arrives in JavaScript), its length is checked in JavaScript, and it has the eye | A native that sends one field to both; a fill from lord-vault into a field in C; the length rule in C; a decision about the eye |
| VPN credentials and secrets (Settings → Network) | Secrets are fields of a multi-line configuration built in JavaScript (`net-vpn-import`, `-edit`, `-credentials`), with the same autofill | A C builder per VPN type's configuration, and the autofill above |
| A machine's recovery key (`apps/machines/vmkey.jsx`) | Its format is checked in JavaScript as it is typed (`normalizeRecoveryKey`: 64 hex digits, spaces and dashes allowed) to enable the button | The check in C behind `lord.vm.keyEnter` (yes or no), then a handle variant of it |
| Machines' guest passwords (`configure.jsx`, `assistant.jsx`), Settings → Sharing (TURN password, root's password), Cloud accounts, Files' network sign-in, remote desktop and RDP sign-ins, Terminal's SFTP password, the Imager, Databases, PDF passwords | Not looked at in this pass; several are parts of larger requests | A consumer each, as above |
| The login screen (`themes/greeter`) | The greeter's password goes to lord-sessiond through its own native | A handle variant of the greeter's sign-in native |

Terminal's password bar (`SecretBar`) and "Save to Passwords" (`SaveBar`) have no text field: the password goes
from lord-vault to the pty, and from the pty to lord-vault, in C (`termfill.c`).
