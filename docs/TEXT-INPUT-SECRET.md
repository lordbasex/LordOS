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
| `lord.secret`: `open`, `add`, `focus`, `close`, `chars`, `same`, `check`, `paste`, `caps`, `usable` | `server/src/ui/js_secfield.c` (the desktop's own context) |
| The same for an isolated system app, through the broker (`BOP_SECRET`) | `server/src/sec/brokersecret.c` (the session), `server/src/ui/js_brokersecret.c` (the app) |
| The closed table of what an app's fields may be used for | `server/src/secret/secuse_app.{c,h}` (pure; `build/secuse-test`) |
| The requests built from a field's text | `server/src/secret/secuse.{c,h}` (pure; `build/secuse-test`) |
| The closed rules a form may ask about a field's text | `server/src/secret/seccheck.{c,h}` (pure; `build/secuse-test`) |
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
5. A form that checked the text as it was typed asks lord-server instead: `lord.secret.check(handle, rule)` runs a
   rule of a **closed table** (`seccheck.c`) on the buffer and answers a closed word or a number, never text. Nothing
   is consumed: the field stays as it is (`secfield_check`). The rules: `hex64` (is it 64 hex digits, spaces and
   dashes aside: a machine's recovery key), answered yes or no; `strength` (how strong is it: lord-vault's own
   estimate, asked from the buffer by `secret/secstrength.c`), answered with three numbers: a score from 0 to 4, the
   bits, and whether it is one of the common passwords.

## Who uses one

| Field | The native that is given the handle | Where the text goes (as the string did before) |
|---|---|---|
| Hands' password prompt (`sdk/hands.jsx` `HandsConfirm`) | `lord.hands.confirmPassword(handle)` | the root helper's `user-verify` |
| Settings → Users, change password | `lord.users.setPassword(name, new, repeat, current)` | the root helper's `user-passwd` (`name \n new \n current`) |
| Settings → Users, a new user | `lord.users.create(name, fullName, password, repeat, admin)` | the root helper's `user-add` (`name \n full name \n password \n 0\|1`) |
| The keyring's unlock prompt (`sdk/vault.js` `KeyringPrompt`) | `lord.vault.unlockLogin(handle)` | lord-vault's `{"op":"unlock","v":"login","method":"session","password":…}` request |
| Backups, the passphrase (turn on, unlock) | `lord.backup.unlockSecret(handle, repeat, create)` | `backup_unlock` (the key is derived in the backup thread) |
| The login screen and the lock screen (`themes/greeter`; the lock screen is the same screen) | `lord.greeter.login(user, handle)` (the login screen's context only) | lord-sessiond's `{"t":"login","user":…,"pass":…}`, as `lord.greeter.send` sent it |
| The Store, administrator rescue: root's password (`apps/store/rescue.js`) | `lord.users.rescue(handle)` | the root helper's `admin-rescue` (the password alone) |
| Settings → Sharing, root over SSH: the administrator's password | `lord.sshroot.set(mode, handle)`, `lord.sshroot.key(op, handle, text)` | `ssh-root` (`mode \n password`), `ssh-root-key` (`add\|remove \n password \n key line or fingerprint`) |
| Settings → Sharing, root's new password and its repeat | `lord.sshroot.password(admin, new, repeat)` | `ssh-root-password` (`password \n new password`) |
| Settings → Sharing, the TURN password | `lord.remote.setIce(lines, handle)` | `remote-ice`: the lines JavaScript built without it, then `turn_pass=<the field>` |
| The installer and the first start's account: the password and its repeat (`apps/installer`) | `lord.install.start(action, job, password, repeat)` | `install-run` / `install-account`: the job JavaScript built without it, with `"password"` added as its first member |
| A machine's recovery key (`apps/machines/vmkey.jsx`) | `lord.vm.keyEnterSecret(id, handle, name)`; `lord.secret.check(handle, 'hex64')` enables the button | `vmkey_enter` (the session keyring, as `lord.vm.keyEnter`) |
| Terminal's Files mode, sudo's password (`apps/terminal/FilesMode.jsx`) | `lord.sftp.openRoot(sid, handle)` | `sftp_request`'s `{"op":"open","sid":…,"root":true,"password":…}` |
| Passwords (isolated): unlock (password, security key's PIN, recovery key), a new vault, its settings (change the password, add a way to unlock), importing a vault or a .kdbx file, Mail keys' passphrases | `lord.vault.requestSecret(verb, fields, json, { fds })` | lord-vault, as the app's own request ("Isolated apps") |
| Mail (isolated): an account's password, when it is added and when it is asked again | `lord.secret.use('mail.auth', …)` | the keyring item and lord-maild's `auth` ("Isolated apps") |

Each of these natives builds the same request the shell used to build with the string in it, from the field's
buffer, and sends it where it went before: the same closed root actions with the same argument (validated on the
root side as ever), the same vault request with a JavaScript request's rights, the same `backup_unlock`, the same
login request, the same `vmkey_enter` and `sftp_request`. Nothing new is reachable. The natives that send a root action or a vault request are the person's only, as
`lord.admin.request` and `lord.vault.request` are (`hands_native_guard`). All of them are refused on an AI agent's input
(the ones added in stage 1 were not person-only as string natives: `lord.vm.keyEnter`, `lord.sftp.request` and
`lord.greeter.send` are as they were). The repeat is compared again in the native, where the text is. The installer's
job must be one JSON object without a `password` member of its own (the root side would take the last one), and the
TURN lines may not carry a `turn_pass` line: `secuse.c` refuses both. The request's answer arrives as any other (`admin.sent(id)` in `sdk/admin.js`,
`lord.vault.poll`).

## Isolated apps (stage 2)

Passwords and Mail run in their own processes and reach lord-server only through the broker. Their password fields
are secret fields all the same, **for the system apps only** (never a third-party or packaged app):

- **The field is the session's.** The keys of this computer reach the session's lord-server before any Wayland
  client, so a field with the keys takes exactly the keys that type and the app is sent none of them. The app's
  process never holds a buffer: it has a **handle**.
- **A handle is its owner's alone.** A field belongs to the connection that added it (its process). The functions the
  shell's natives call see only the shell's fields, and an app's requests see only that app's (`secfield.c` `*_as`): a
  number guessed names nothing. At most 6 fields for one app, 16 in all.
- **The keys follow the app's window.** An app's field has the keys only while one of its windows has the
  compositor's keyboard (`wl.c` → `brokersecret_wl_focus`): they are taken back the moment another window, or the
  shell, gets it, and given again when the app's window does. An AI agent's input never gives a field the keys.
- **What the app is told** is what the shell is told of its own fields: a handle, a closed word and a count (the
  `secret` event). `lord.secret` in the app has no `open` (the prompt's field that wipes every other).
- **Paste** from the app is refused unless the person just pasted into that app's window (the same one-time grant an
  app's clipboard read takes, used up by it: the compositor saw Ctrl+V or Shift+Insert reach the window, or the
  clipboard panel pasted into it). An app can't pull the clipboard into a field by itself, nor learn its length. Ctrl+V
  typed into a field that has the keys is lord-server's own paste, as in the desktop. What is pasted follows the one
  rule of every field: a secret on the clipboard is pasted (a password copied to be typed), and nothing is while an AI
  agent is connected and the clipboard holds a secret. An app's field has no menu.
- **Every field of an app is wiped** when its connection closes, besides the usual (five minutes, the lock, a use).
- **The one use is a verb of a closed table** (`secuse_app.c`): the verb, the one app that may use it, which field
  becomes which member of the request, and which plain members the app may add (each with a kind and a size;
  anything else refuses the request). The app never builds the request.

| Verb | App | Fields → members | Plain members | Where it goes (as before) |
|---|---|---|---|---|
| `vault.unlock` | Passwords | `password`, `recovery`, `pin` | `method`, `v` | lord-vault's `unlock` |
| `vault.create` | Passwords | `password`, `repeat` (compared, not sent), `pin` | `method`, `newkey` | `create` |
| `vault.password-change` | Passwords | `old`, `password`, `repeat` | | `password-change` |
| `vault.slot-add` | Passwords | `password`, `repeat`, `pin` | `method`, `label`, `newkey` | `slot-add` |
| `vault.import`, `vault.import-vault` | Passwords | `password` | `name` | `import`, `import-vault` |
| `vault.mailkey-backup`, `vault.mailkey-import` | Passwords | `pass`, `repeat` | `eid` / `kind` | the same requests |
| `mail.auth` | Mail | `password` | `acct`, `user`, `label`, `strip` (`spaces`), `alsoAcct`, `alsoUser`, `alsoLabel` | the keyring item (owner `mail`, service `mail:<acct>`) and lord-maild's `auth`; with `also`, the same for the provider's other account |
| `mail.reauth` | Mail | none | `acct`, `user`, `toAcct`, `toUser`, `toLabel` | the password already kept for the account, read by lord-server and given to lord-maild (and kept for `to`); never to the app |

Passwords talks to lord-vault on its own channel, which lord-server does not read. A vault verb is therefore handed
to lord-vault on lord-server's control channel (`app-req`, with the tag of that app's channel) and **handled there as
that app's own request**: the app's role, the same checks, and the answer goes to the app on its own channel under
the id the app chose (`lord.vault.requestSecret` → `lord.vault.poll`). Nothing of the system channel's is reachable
that way. Mail's verbs do what `sdk/mail.js` did: the same keyring item and the same `auth` request.

`add`, `focus` of a field, `paste` and `use` are refused on an AI agent's input (except `mail.reauth` for the same
account, which decides and shows nothing: it is what the session itself does when lord-maild asks).

What does not move in Passwords, on purpose: its entries, the generator, reveal, the codes and the recovery kit.
Showing and copying those is that app's purpose, and lord-vault gives them to it by design.

## A form's password field (`PasswordField`)

`sdk/passwordfield.jsx` draws a secret field as a `TextInput` with `secure` looks, and the form keeps a holder per
field (`usePassword()`): `chars`, `filled`, `take()` (the handle for the native; the field is empty afterwards),
`clear()`, `check(rule)` (lord-server's answer to a closed rule) and `samePasswords(a, b)`. A holder belongs to
whoever called `usePassword()`, not to the field drawn: the installer's are its wizard's, so the password typed on the
account's step is still there when Install is pressed two steps later. A field that goes away with nothing typed
holds nothing natively. `hold` (the login screen) makes the field take the keys back by itself when lord-server
closed it under it (the time limit), so the mouse is never needed there.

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
- **The time limit reaches a form that waits.** A field is wiped five minutes after it was opened. The installer's
  password typed and left for longer than that before Install is pressed is gone: Install then goes back to the
  account's step to type it again (it never sends a job without one). The same after a failed installation.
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
- in a community theme's restricted context and in an app that is not a system app, where there is no `lord.secret`;
- in a form whose native is not there where it runs (`usePassword({ plain: true })`: Passwords and Mail outside
  their isolated process);
- for ten minutes after lord-server had no field to give (no locked memory to be had, or every field taken): a
  password can always be typed.

Which kind is asked again when a password field appears, when one is pressed or given the keys, and when the
on-screen keyboard comes or goes; the login screen asks every second (a keyboard plugged in after it started, or
someone arriving at the remote desktop, whose keys never reach a secret field). Every password field of the desktop is of the same kind at any moment, and a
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
| Mail's kept password read by the **session's** shell when lord-maild asks (`sdk/mail.js` `answerNeedAuth`) | The shell reads the keyring item and sends `auth` itself (in the isolated Mail this is `mail.reauth`, and nothing is read) | A desktop native that does what `mail.reauth` does (stage 3, with the other "the saved one" sources) |
| Wi-Fi password (Settings → Network) | It goes to two places (the keyring through `keyring.set`, and `net-wifi-connect`), it can be filled from Passwords (`AutofillButton`: the vault's text arrives in JavaScript), its length is checked in JavaScript, and it has the eye | A native that sends one field to both; a fill from lord-vault into a field in C; the length rule in C; a decision about the eye |
| VPN credentials and secrets (Settings → Network) | Secrets are fields of a multi-line configuration built in JavaScript (`net-vpn-import`, `-edit`, `-credentials`), with the same autofill | A C builder per VPN type's configuration, and the autofill above |
| Machines' guest passwords (`assistant.jsx`: an imported disk's root password, an unattended installation's) | Members of the object `lord.vm.create` takes | Handles beside the object (stage 4) |
| Cloud accounts (`apps/settings/Cloud.jsx`) | Any number of secret members per provider, a question's answer, an encrypted folder's passphrase with its strength | Handles per member and the `strength` rule (stage 4) |
| Files' network sign-in, remote desktop and RDP sign-ins, Databases | Each is used more than once (list then mount, reconnect, kept after it worked), is filled from Passwords and is offered to it | A password kept in C under a token, and the fill in C (stage 3) |
| A PDF's password (`apps/pdf`) | Kept for the window's life and sent again on every reopen | The same kept password (stage 4) |
| The Imager (`apps/imager`) | Its own Show, a strength meter and rules as it is typed | The `strength` and length rules, and handle variants of `lord.imager.hashPassword` / `wifiPsk` (stage 4) |
| A network stream's password (the Player, the video widget; `sdk/streamfields.jsx`) | An ordinary hidden field since 0.8.9.6.4 (it was typed in sight inside the address); it goes to the keyring from JavaScript, and comes back to it to open the stream | A keyring write from a field and the address joined in C (stage 3) |

Not password fields, and left as text on purpose: a Bluetooth pairing code (`sdk/hardware.jsx`: short-lived and
shown on the other device) and a Windows product key (`apps/machines/assistant.jsx`).

Terminal's password bar (`SecretBar`) and "Save to Passwords" (`SaveBar`) have no text field: the password goes
from lord-vault to the pty, and from the pty to lord-vault, in C (`termfill.c`).
