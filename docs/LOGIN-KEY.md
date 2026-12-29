# Signing in with a security key (design)

**Status: approved by the maintainer on 2026-12-28 with its exceptions (section 12) and the recommended answers of section 16, for the version
after 0.8.10.6. Nothing is built.** Where this file and `AGENTS.md` differ, `AGENTS.md` wins. The words are those of
`docs/UNLOCK-METHODS.md` (safes, Passwords, Backups), which leaves the sign-in screen out on purpose. This is that missing part.

How sure each statement is: **Read** (in our code on `main`, or in a public document), **To test** (believed, not tried). Nothing was run on any computer.

## 1. Summary

| Question | Recommendation |
|---|---|
| Where it is set | Settings → Users, in each account: **Cómo iniciás sesión**, three choices. Each person sets their own |
| What the key does | It signs a fresh random challenge. The computer keeps a **public** key, never a secret |
| Where that is kept | `/var/lib/lordos/signin/`, root only. Never in the home |
| Who says yes | One new root program, `lord-signin`, for the login screen, Settings and the text consoles alike |
| Who talks to the USB device | A new sandboxed helper without root, `lord-fidokey`, built from the CTAP2 client we have. It can't say yes: root checks the signature |
| Password **and** key | Password and touch. The key's PIN too, if the person wants it (off at first) |
| Password **or** key | The password, or the key **with its PIN**, always. A key without a PIN isn't accepted |
| Losing the key | A second key, a recovery code, or another administrator. "And" can't be turned on without a recovery code |
| Text consoles, `su`, polkit | They ask for the key too, through Debian's PAM and `lord-signin`. No new Debian package |
| Remote desktop, SSH with a password | Refused for "password and key". Nobody can touch a key from afar |
| `sudo` | Stays with the password, and the screen says so |
| Disk read from another computer | **Not protected.** Only disk encryption does that, and LordOS doesn't offer it for the system disk yet |

## 2. What there is today (Read)

- **The login and lock screens** are one program. `lord-sessiond` checks the password with `getspnam` and `crypt_r` (`sd_check_password`, `remote/sess.c`), without PAM.
- **The remote desktop** uses the same function with `remote = 1` (`remote/conn.c`). It hands over the whole session, so it is a bigger way around the key than any text console.
- **Administrator actions ask for no password.** `admin.c` looks only at the group (sudo, admin or wheel). There is no prompt to extend. It also means that
  an administrator's open session can already change anybody's password.
- **A few actions ask for the person's own password:** `user-verify` (Hands), `user-passwd`, and `ssh-root*`. The first two share one limit on guesses
  (`verify_own`). Those run inside a session that is already open.
- **PAM** is used by the text consoles, `su`, `sudo`, `sshd` and polkit. All include `common-auth`. LordOS's polkit window sends exactly one password and doesn't show PAM's messages (`hw/pkagent.c`).
- **Our CTAP2 client can't sign people in yet.** `fido_make_credential` throws the public key away, `fido_hmac_secret` makes up its own challenge and returns no
  signature, and `p256.c` has no signature check. The software key used in tests signs with a **fake** signature. All of that is new work.
- **Our client joins two PIN errors in one:** "unplug it and plug it in again" (0x34) and "blocked until the key is reset" (0x32). The screen needs them apart.
- **Settings → Users can be lent to Hands** (`LENDABLE_SETTINGS`). The new section must not be.

From Yubico: their Windows tool is a second factor for local accounts only, and tells people to note their password first. `pam-u2f` takes several keys and warns
about being locked out and about a mapping file in an encrypted home. Their advisory YSA-2025-01 is about `nouserok`: an error counted as "no answer", and the key was skipped. Here, an error is always a no.

## 3. What is kept

`/var/lib/lordos/signin/` (root, 0700), one `<user>` file per account (root, 0600), written whole, synced, renamed, with the previous one as `.bak`.

| Field | Notes |
|---|---|
| version, uid, mode | The uid must match the account's, so a new account with an old name inherits nothing |
| each key: random id, credential id, public key (P-256), name typed by the person, date | At most 8. Not the maker, the model or the serial number |
| options | ask for the PIN too; lock when the key is taken out |
| recovery code | Only its yescrypt hash, and its date |

The signature counter and the last use go in a second file, `<user>.use`, so that signing in never rewrites the first.

- **Not a secret, but not public:** whoever *reads* it can't sign in with it. Whoever *writes* it can, so only root does.
- **Not in the home:** the person's own programs could change it there, and an encrypted home couldn't be read before signing in.
- **A second witness:** accounts in "and" are also in a system group, `lordos-signin-key`. If either says "and", it is "and". A lost or damaged file with the
  group still there is a refusal that says what happened, never a quiet return to the password.
- `user-del` removes both files; `user-add` sweeps what an old account left. Backups copies homes, so none of this travels to another computer.

## 4. Who does what

```
login screen ──▶ lord-sessiond (root) ──┐
Settings ──▶ lord-server ──▶ admin.c ───┼──▶ lord-signin (root) ──▶ lord-fidokey (own user, sandboxed) ──▶ /dev/hidrawN
text console, su, polkit ──▶ pam_exec ──┘     challenge, decision      CTAP2, CBOR, the PIN
```

- **`lord-signin`** is started by its fixed path, isn't setuid and has a closed list of verbs. It opens the key, gives the open device to `lord-fidokey`, makes the challenge, checks the answer and keeps the
  files. It never reads what the key sends except 37 fixed bytes and one signature. It uses OpenSSL's `libcrypto` for the signature, because `p256.c` has none and a home-made one isn't worth the risk.
- **`lord-fidokey`** runs as a system user of its own, with `sandbox_apply_helper`, no extra system calls, the device and one pipe. A hostile USB device that
  breaks it gets a process with no files, no network and no say: it can't make a signature that root accepts. It does see the PIN while it is typed.
- **Not `lord-vault`:** that is the session's, with the person's passwords inside. Nothing of the sign-in should share its memory.
- **Not Debian's `libpam-u2f` with `libfido2`:** section 8.

One function decides what an account needs in each place. `sd_check_password`'s two callers, the auto sign-in and `lord-signin` all ask it, so a new way in can't forget.

## 5. The check

1. `lord-signin` takes 32 random bytes. What the key signs is `SHA-256("lordos-signin-v1", what it is for, uid, the 32 bytes)`. "What it is for" is `login`, `console`, `add` or `change`, so an answer for one is useless for another.
2. **Origin:** a fixed relying party, `login.lordos`. Never the computer's name, which can change. Not the one of Passwords or of safes.
3. The key is given only the credentials of the chosen account. With several keys plugged in, each is first asked in silence whether it knows one, and only that one blinks.
4. Root checks, in this order: the relying party, **touched** (always), **PIN used** (always for "or"; for "and" if the option is on), the signature, the counter.
5. The challenge is used once and lasts 30 seconds. One request at a time talks to a key.

**The counter.** If it goes backwards, somebody may have copied the key. In "or" the key is refused and the password asked for. In "and" the person gets in and is
told, because the password was right as well. Keys that always say 0 are accepted. If the new number can't be saved, the person still gets in and the log says so.

**Which first, in "and".** The person types the password and then touches. Root checks **the key first** and the password after. So someone without the key learns nothing about the
password, and someone who has it can be told plainly: "La contraseña no es correcta (tu llave sí)". Wrong passwords keep today's growing wait. A missing key doesn't count as a failure.

**The PIN.** It travels like the password: a secret field, never in JavaScript, wiped after use. It is only ever given to the key.

- In "or", what was typed is first tried as the password. If it is, the person gets in and no try of the PIN is spent. If not, it goes to the key. It counts as a wrong password too, with the same growing wait.
- In "and", a PIN equal to the password just typed isn't sent: "Eso es tu contraseña".
- The field never changes from password to PIN while there is something typed in it.

## 6. The three modes, case by case

| | Password **and** key | Password **or** key |
|---|---|---|
| No key plugged in | "Enchufá tu llave". The password isn't sent until there is one. **No tengo la llave** is below | The password field, as today |
| Key plugged in | Password, Enter, touch | **PIN de la llave**, Enter, touch. **Usar la contraseña** is below |
| Another person's key | "Esta llave no es de esta cuenta" | The same, and the password |
| Nobody touches it | After 30 s it stops; Enter starts again | The same |
| Wrong PIN | Only with the option on: "Te quedan N intentos" | The same |
| 3 wrong in a row | "Sacá la llave y volvé a enchufarla" (the standard asks for it, Read) | The same, or the password |
| Few tries left | – | With 3 left the login screen stops asking for the PIN and asks for the password, so that a passer-by can't block the key there |
| PIN blocked | Without the option, nothing changes: a touch is enough. With it, the recovery code | The password |
| Key that always wants its PIN | It is asked for even with the option off | Already so |

**The PIN in "and" is optional** because the password is already the thing one knows, and because it leaves a way in when the PIN gets blocked. Unlike in safes, the same enrolment serves with and without it, so changing the option doesn't mean adding the key again.

**The PIN in "or" isn't optional.** Without it, whoever picks the key up from the desk is in. A key that has none can be given one there (question 4).

- **Lock screen:** the same as signing in.
- **Lock when the key is taken out:** off at first. It is for the session that was opened with that key. `lord-sessiond` sees the device go, waits 3 seconds in case the USB port only blinked, and locks as Lock Screen does. Plugging it back in unlocks nothing. Sleep doesn't count. It says "bloquear", not "cerrar sesión": nothing open is lost.
- **Auto sign-in:** can't go with "and". Turning "and" on turns it off and says so; root refuses it afterwards and `lord-sessiond` ignores it. With "or" it stays as today.
- **The same key in several accounts:** yes. Each account has its own credential, and LordOS never tells one account about another. The person is always chosen first: the key doesn't say who it is.
- **Raspberry Pi:** the same. To test on arm64. Its card is easier to take out and read than a disk (section 11).
- **Live ISO:** the account has no password and nothing is kept, so the section isn't shown. An installed account without a password is asked to set one first.
- **Several displays, on-screen keyboard:** as today. A PIN can be typed with the on-screen keyboard, in the ordinary field, as passwords are.

## 7. Adding, changing, losing

### 7.1 Rules

1. **Prove who you are.** The current password, under the same limit on guesses as today. If the account already has keys in use, also one of them, or the recovery code. An open session left alone isn't enough.
2. **A new key is tried at once:** one touch to make it, another to sign. If the second fails, it isn't added.
3. **A change of mode is rehearsed first.** The new way is run whole, with the same code as the login screen, while the old one is still in force. Only a yes writes the change, in one write.
4. **"And" needs a key and a recovery code that was written down** (its last group is typed back). A second key is suggested each time and isn't required.
5. The last key can't be removed in "and" or "or": the mode is changed first.
6. Changes are made at this computer, by the person: `handsDeny: 'never'` inside a page that can otherwise be lent, and refused while somebody watches remotely.
7. Cutting the power at any step leaves the old way in force.

### 7.2 The recovery code

20 characters in 4 groups (100 bits), shown once, printed or written down. Safes use 40, because a file can be attacked without limit; here every try goes through `lord-sessiond`'s waits.

- It replaces **the key, never the password**. A photo of the paper isn't enough.
- **It works once, but it isn't spent until there is something else.** After using it, a window asks (picture 15): add another key in place of the lost one, keep the key because it turned up, or go back to the password alone. The old code dies when one of those is done; the first two give a new one. If it died at the login screen, a power cut right then would lock out the person for good.
- Each use is written in the log and shown at the next sign-in.
- Only on the login screen, not on text consoles.

### 7.3 Who can help

| Who is left | The way back |
|---|---|
| A second key | Sign in, remove the lost one |
| The recovery code and the password | 7.2 |
| Another administrator | Users → the account → **Volver a solo contraseña…**. They never see the keys. The person is told at the next sign-in. It gives an administrator nothing new: today they can already change that password |
| A forgotten password, in "and" | Another administrator sets a new one; the key stays |
| Nobody and nothing | From Debian's recovery start or another system: `lord-signin reset <user>` as root. The Help page explains it. A thief with the computer can do the same (section 11) |

**The only administrator is never locked out by LordOS:** rule 4 always leaves a second way. Losing the key *and* the paper is the case that is left, and the screen says it before turning "and" on.

An administrator can't force "and" on somebody: a key has to be touched by its owner.

## 8. Every other way in

For an account in **"and"**. In "or", all of these stay with the password, as today.

| Way in | What happens | Why |
|---|---|---|
| Text consoles, Ctrl+Alt+F1…F12, text mode | **Asks for the key**, then the password | Otherwise the password alone gets in |
| `startlordos` | Nothing more: whoever types it already signed in on a console, and the login screen asks again | |
| `su` to that account, `pkexec` and other polkit windows | **Ask for the key** | Otherwise somebody in another account, with an administrator's password, becomes root |
| `sudo` | **Password only**, said on screen | `sudo` asks the account that is already in. It isn't a way *in*. A switch for it can come later (question 3) |
| Remote desktop | **Refused**, answered like a wrong password. Settings → Sharing and Users say why. Turning "and" on ends its open browsers | A key can't be touched from afar, and a browser won't use one with a numeric address (To test) |
| SSH with a password | **Refused** | The same |
| SSH with an SSH key | As today | It never asks for the password. Whoever wants the same strength can make an SSH key that lives in the security key |
| Any other PAM program | Asks for the key if it is local; refused if it says it comes from the network | A no by default |
| `cron`, services, `runuser` | As today | They ask nobody for anything |
| root, if it has a password | **Not covered.** Users says so when root has one | It isn't a person's account |
| Android, machines, folder sharing | As today | They have their own passwords, or none |

**The PIN isn't asked on text consoles**, `su` or polkit, even with the option on: `pam_exec` can show a message but not ask a question. Password and touch are still two things, and the option's text says it. A key that always wants its PIN doesn't work there; adding one says so. If the screen has a problem and the key is lost, a console doesn't take the recovery code: another administrator, or the recovery start.

### 8.1 How PAM gets there

A profile for Debian's own tool, `/usr/share/pam-configs/lordos-signin-key`, before the password:

```
auth  [success=1 default=ignore]  pam_succeed_if.so quiet user notingroup lordos-signin-key
auth  [success=ok default=die]    pam_exec.so quiet stdout seteuid /usr/lib/lordos/bin/lord-signin pam
```

- Accounts outside the group skip the second line, so a fault in our program can't lock out anybody else.
- `default=die`: an error is a no. That is what `nouserok` got wrong.
- It is turned on (`pam-auth-update --enable`) by the first account that chooses "and", and off with the last. A computer that doesn't use this never has its PAM touched.
- `pam-auth-update` doesn't touch files somebody edited by hand. So LordOS **reads back** that the line is there, and before the password. If it isn't, the last step says: "Las consolas de texto van a seguir pidiendo solo la contraseña", and lets the person choose. The page keeps saying it.
- Both modules come with `libpam-modules`, already on every Debian.
- To test: that `login`, `su`, `sshd` and polkit show the message *Tocá tu llave de seguridad*. Our polkit window has to learn to show it.

| | Own check through `pam_exec` | Debian's `libpam-u2f` | No password at all on consoles |
|---|---|---|---|
| New packages | none | `libpam-u2f`, `libfido2` | none |
| Who reads the USB device | our sandbox | the root process itself | nobody |
| One place that decides and one list of keys | yes | no, a second list to keep equal | yes |
| Asks for the PIN on a console | no | yes | – |
| Way in when the desktop doesn't start | yes, with the key | yes, with the key | **no** |
| | **Recommended** | | |

### 8.2 The keyring and Passwords

- **"And"** and **"or" with the password:** as today, the password opens the session's keyring.
- **"Or" with the key:** there is no password to open it with. As with auto sign-in today, the first app that needs it asks for the password, once per session. The choice says so beforehand. An account whose keyring was never made gets it the first time it signs in with the password.
- **Opening it with the same touch** is possible: the key can return a secret along with the signature, and `lord-vault` would keep one more way to open the keyring. It would be a new way for a secret to leave `lord-sessiond`, so it isn't in the first version (question 5).
- **Passwords** (the app) has its own keys and its own question. Signing in with a key never opens it.

## 9. Where else it should appear

It belongs to **Users**. Elsewhere only what touches it:

| Place | What |
|---|---|
| Login and lock screens | The whole of section 6 |
| Settings → Sharing → Remote desktop | One line: which accounts can't come in this way |
| Passwords, Safes, Backups | Nothing shared: each has its own keys and its own question. The Help page explains that one key works for all |
| **Store** | **No.** It asks for no password today, so there is nothing to add a key to. "Touch the key before an administrator's action" (installing, changing the network, deleting accounts) is another feature, for all of `admin.c` and not only the Store |
| Installer, first start | No. The recovery code and a second key need calm, and Users is one click away. The installer is the place for **disk encryption**, which isn't approved (S7 of ENCRYPTED-DISKS.md) |

## 10. Upgrading, going back, removing

- **Upgrade:** nothing changes for anybody. No file means "password", as today. A new group and a new system user; no migration.
- **Going back to an older LordOS:** the older `lord-sessiond` knows nothing of keys and would let the password in. The new package's `prerm` **can't forbid it**: when it refuses, dpkg runs the older package's `prerm failed-upgrade`, and ours ends well for any argument (Read, in `mkdeb.sh` and Debian's policy). What it can do is make it neither silent nor a trap:
  1. it sees that the version coming is older than the first with keys;
  2. it takes our lines out of PAM, because `lord-signin` is about to go and the consoles would refuse everybody in the group;
  3. it marks each account "suspended by going back to X" and says it in the terminal, by name: from now on the password alone gets in.
  When the new version returns, the mode **doesn't come back by itself**: the person is told, and a touch turns it on again. Going back takes root, who could remove all this anyway. The package engine never goes back by itself (Read).
- **Removing LordOS:** the same as 2, first of all. Purging deletes the files and the group.
- **An update cut halfway:** `lord-signin` is replaced in one rename, like any file.

## 11. What it protects, and what it doesn't

| Somebody who… | "And" | "Or" | Password only |
|---|---|---|---|
| saw or guessed the password | stopped | gets in | gets in |
| has the key, not the PIN or the password | stopped | stopped | – |
| has the key and saw its PIN | stopped | **gets in** | – |
| has the password and the key | gets in (with the option on, also needs the PIN) | gets in | gets in |
| guesses passwords over the network | stopped: no way in with a password | as today | as today |
| brings a hostile USB device | reaches a sandbox, and can't say yes | the same | nothing to reach |
| **takes the disk out, or starts another system** | **reads everything** | **reads everything** | **reads everything** |
| **edits the start menu (GRUB)** | **becomes root** | the same | the same |
| runs a program as the person | already in; can also wait for a touch meant for something else | the same | the same |
| is an administrator, or uses one's open session | can turn it off for the others | the same | the same |

- **"Or" is for comfort, not strength:** it adds a way in and takes none away. The choice's text says so.
- **Programs in open sessions can talk to the key** while the login screen is up, because the device belongs to `plugdev`. They can't use what is signed for the login. They can annoy, or try to get their own request touched. That is so today with Passwords and browsers.
- **Without disk encryption this protects the door, not what is inside.** The page says it in one sentence.
- The choice of each account can be seen on the login screen, by anybody in front of it.

## 12. New exceptions for AGENTS.md

Approved by the maintainer on 2026-12-28; `AGENTS.md` has them.

- **K-1, files:** `/var/lib/lordos/signin/<user>`, `.bak` and `.use`, root 0600 in a 0700 folder, and the system group `lordos-signin-key`. Written only by `lord-signin`. They hold public keys, credential ids, names, options, a counter and the yescrypt hash of a recovery code: never a password, a PIN, a code or a serial number. If the file or the group says "password and key", it is so; a file that can't be read is a refusal.
- **K-2, `lord-signin`:** a root program with a fixed path, not setuid, with closed verbs, started only by `lord-sessiond`, `admin.c`, `pam_exec` and root. It links `libcrypto` (P-256 signature check only) and `libcrypt`; `docs/ARCHITECTURE.md`'s OpenSSL row gains it. It finds FIDO devices with `fidodev.c`, opens one, and gives the descriptor to `lord-fidokey`. It never parses CTAP or CBOR. Any error is a no.
- **K-3, `lord-fidokey`:** instead of "the FIDO2/CTAP2 exchange happens only in `lord-vault`": also here, for signing in only. It runs as the system user `lordos-fidokey`, with `sandbox_apply_helper`, 16 MB, no extra system calls; it gets one `/dev/hidrawN` descriptor and a pipe. It links only `ctap2.c`, `cbor.c`, `p256.c` and their hashes. It returns authenticator data and a signature, or a public key, and decides nothing.
- **K-4, actions of `admin.c`:** `signin-status`, `signin-key-add`, `signin-key-remove`, `signin-key-rename`, `signin-code-new`, `signin-mode`, `signin-options` (own account only, anyone; the account is always the session's, never an argument) and `signin-reset <user>` (administrators, never on oneself; it only goes back to the password). Every change needs the current password through `verify_own`, and a key in use or the recovery code when there is one. Passwords and PINs come from secret fields. Turning "and" on also clears auto sign-in for that account.
- **K-5, `lord-sessiond`:** it asks `lord-signin` before the password, watches `/dev` for `hidraw` nodes while the login screen shows (and, for the option, while a session opened with a key is on), tells the login screen only "a key is plugged in", and locks when that device goes. The login screen's requests gain a PIN, a recovery code and cancel. Accounts in "password and key" are refused from the network, their cookies end, and auto sign-in ignores them.
- **K-6, PAM:** the profile of section 8.1, only by `pam-auth-update --enable` or `--disable` with that one name. LordOS never writes in `/etc/pam.d` itself and never uses `--force`. `sudo` is let through without the key.
- **K-7, Hands and remote viewers:** the section is `handsDeny: 'never'` although Users can be lent; its calls are in `hands_native_guard` and refused while somebody watches remotely.
- **K-8, giving a key a PIN from here:** the sheet approved for safes (W10), also from Users. Never a reset.
- **Not asked for now:** opening the keyring with the key (question 5), a key for `sudo`, a key before administrator's actions, attestation, NFC, fingerprints, keys that say who the person is, smart cards.

## 13. Tests

**Without a key, in `make test`**
- The decision as a table: mode × place × what was given. Every row not listed is a no.
- The file: each field cut, repeated, too long, of another uid; file and group that disagree; a fuzzer.
- Signatures: known vectors; one bit changed in each part; not touched; no PIN; another origin, purpose, account or challenge; a point off the curve; the counter back, equal and 0.
- The two PIN errors apart. A key that answers with garbage, and a fuzzer on `lord-fidokey`.
- `tests/hands_deny_test.mjs` and `build/hands-test`: every new call refused.

**In a virtual machine with the software key (it has to learn to sign for real first)**
- The three modes at the login and lock screens, and all of section 6.
- Text console, `su`, `pkexec`, `sudo`, `sshd` with a password and with a key, remote desktop, auto sign-in: each as section 8 says.
- **Nobody else affected:** with `lord-signin` deleted, or crashing, an account outside the group still gets in everywhere.
- Power cut at every write of 7.1. The recovery code used, and the power cut before the window is answered: it still works.
- `common-auth` edited by hand: LordOS notices and says it.
- Real `dpkg`: upgrade, going back to the last released version, upgrade again, remove, purge. After each, who gets in and how.
- `lord-sessiond` stopped: the consoles still ask for the key.
- Nothing in any log: passwords, PINs, codes.

**With real keys, on a spare computer or a virtual machine with a snapshot, never first on the maintainer's**
- A YubiKey 5 and one of another brand; one without a PIN; one that always asks for its PIN.
- A test key that may be erased: 3 wrong, plugging in again, 8 wrong and blocked. **Never with a key somebody uses.**
- The same key in two accounts; two keys plugged in; through a hub; at the first start; after sleep; taken out at each step, and with the option on.
- One Raspberry Pi. Someone who hasn't seen it before adds a key with only what the screen says.

## 14. Order of the work

1. The answers to section 16 and the approvals of section 12.
2. The pure parts with their tests: the decision, the file, the signature check. The new calls of the CTAP2 client, and a software key that signs.
3. `lord-fidokey` and `lord-signin`.
4. The actions of `admin.c` and the page in Users.
5. The login and lock screens, with the recovery code and what follows it.
6. Remote desktop and auto sign-in.
7. PAM, and polkit's window.
8. Packages: upgrade, going back, removing.
9. Locking when the key is taken out.
10. Help, documents, every language, the site and the paper. A security review of its own.
11. Real keys, and only then the maintainer's computer.

**"And" doesn't ship without 6, 7 and 8.** Before that it would be a promise that a text console breaks. "Or" needs none of them and could go first, but both share one page, so one release is clearer.

## 15. The pictures

Twenty-four mock-ups, seen by the maintainer on 2026-12-28. They are not in the repository; the real screens will be, once they exist.

## 16. Questions, answered on 2026-12-28 with what was recommended

1. **Remote desktop, for an account in "and".** Refuse it, or a switch "allow it with the password alone" that says what it opens? *Recommended: refuse.* Whoever needs both can use a second account.
2. **Text consoles, `su` and polkit.** Our own check through PAM (K-6), Debian's `libpam-u2f`, or no password there at all? *Recommended: our own.*
3. **`sudo`.** Password only for now, and said on screen? *Recommended: yes.* A switch "Pedir la llave también para sudo" can come later with little work.
4. **A key without a PIN, for "or".** Offer to give it one there (K-8), or only say that it needs one? *Recommended: offer it*, saying that it is the key's PIN in every site and program.
5. **The keyring after signing in with the key alone.** Ask for the password once, or open it with the same touch? *Recommended: ask, in the first version*, and decide with use.
