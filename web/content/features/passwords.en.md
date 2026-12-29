## The short version

Passwords is LordOS's password manager, and the same machinery is the **system keyring**: the place where apps keep secrets such as Wi-Fi passwords, VPN credentials and mail account passwords. Everything is stored in an encrypted vault file, and everything that touches your secrets in plain form runs in one small locked-in process, `lord-vault`.

[[shot:0]]

Think of a safe-deposit room in a bank. The Passwords window is the counter where you talk; `lord-vault` is the vault behind the wall. The clerk (`lord-server`) passes documents through a slot, but never holds the key. Only what you ask to see is brought out, one item at a time.

[[diagram:vault]]

## What it does

- **Items for everything:** websites, cards, Wi-Fi (with a QR code to join from a phone), servers and SSH keys, licences with their files, identity documents with photos, crypto wallets with an extra warning, secure notes. Sixteen built-in categories, plus your own, in a tree, with tags.
- **2FA codes** (TOTP and HOTP) with a live countdown. You can add one from a QR image; the secret never leaves `lord-vault`, and the window only receives the current code.
- **A generator** for passwords and passphrases from a 7,776-word list.
- **A security report** with weak, reused, old and breached passwords. "Breached" is checked **offline only**: against a bundled list of 10,000 common passwords and, if you provide one, a local file of breached-password hashes. Nothing is ever looked up online; `lord-vault` has no network at all.
- **Import** from KDBX files (versions 3.1 and 4), from browser CSV exports and from other managers' CSV and JSON exports, with LordOS's own readers. **Export** to an encrypted copy, or to CSV after a red warning.

[[shot:3]]

## How you unlock it

The vault has one random 32-byte key. It is never derived from your password. Instead, each way of unlocking wraps that same key:

- **a master password**, stretched with Argon2id, with its cost measured on your machine to take about 0.7 s;
- **a FIDO2 security key** with the `hmac-secret` extension, through LordOS's own CTAP2 client;
- **a key file**, for example on a USB stick;
- **a password plus a key file**, as two factors;
- **a printable recovery key** of 40 characters.

Several methods can live side by side. The vault locks itself after 5 minutes of inactivity by default, when you lock the screen and when you switch users.

[[shot:1]]

## How it protects your secrets

**The file.** A single `.lvault` file, encrypted with XChaCha20-Poly1305. The header is authenticated together with the body, so changing any byte, swapping an unlock slot or truncating the file is detected. The test suite flips every byte of a vault and checks that each one is caught: 1,165 of 1,165. Saving is atomic, with a `.bak` of the previous version.

**The process.** `lord-vault` is started by `lord-server` with a fixed path and no arguments, and locks itself in before reading anything: no network, no new sockets, no running programs, no files except the vault folder it receives already open. It can't be debugged or dumped by other processes of your user, and secrets live in locked memory (`mlock`) that is excluded from core dumps and wiped when freed.

**The window.** The Passwords window itself runs as its own sandboxed process (`lord-server --app passwords`), not in the desktop's JavaScript. Revealed values never enter the desktop's memory. Lists show titles and user names, never secrets; a value travels only when you click reveal, copy or edit.

**The screen.** The Passwords window is protected: it comes out as a gray box with a lock (black up to 0.8.9.5) in screenshots, screen recordings, the remote desktop and, since 0.8.8.8, a screen or window shared with a Linux app.

**The clipboard.** A copied secret stays out of the clipboard history, is marked as sensitive for Linux apps that honour that convention, and is cleared after 30 seconds (configurable) if it is still there.

[[shot:2]]

## Your vault as a file of yours (since 0.8.10.5)

Passwords can keep the vault in a standard `.kdbx` file, in the folder you choose, instead of LordOS's own folder.

- **Other password managers open it** with your password. A security key, a key file and the recovery key go on opening it in LordOS.
- **Changes from another program or another computer are joined,** at once if Passwords is open and when you unlock it if it was locked. If both sides changed the same item, you choose, and the other version stays in its history. No clock decides, so a computer with the wrong date doesn't undo anything.
- **A second copy left by a synchronising service** can be joined when you pick it. The copy isn't changed or deleted.
- **Today's vault stays as it is until you convert it.** The new file is compared item by item before it is used, and you can go back.
- **A disk that isn't connected** is said, and your changes wait here, encrypted.
- **No other LordOS app can touch the file,** and Flatpak apps can't open the folder it is in, so one that synchronises it leaves it out. A folder for the vault alone is best. Other Linux programs that you run can read or delete it, as any file of yours; without your password they can't open it.

New files are KDBX 4.1 with AES-256 and Argon2id. In our tests four other programs and libraries opened them, changed them and saved them. No phone app and no real security key has been tried yet.

**A file you already have stays as it is** (0.8.10.6, in development). It keeps its version, its encryption and what other programs put in it; changing one thing in an item leaves the rest untouched, two-factor codes included. In 0.8.10.5 any change to an item could leave its code in a form that some programs don't show; 0.8.10.6 puts it back by itself. [What works with each program, and what doesn't](https://github.com/lordbasex/LordOS/blob/main/docs/PASSWORDS-COMPAT.md).

Mail's private keys stay in a small vault of LordOS's own, so they aren't in the `.kdbx`: if you take only that file to another computer, export those keys apart.

## Several vaults (in development)

One for you, one for work, one for the family: each is a file of its own, with its own password and its own keys.

- **Each opens and locks by itself,** and up to eight can be open at once. *Lock All* locks them together.
- **Add one you already have.** A `.kdbx` made with another program is opened where it is, and adding it doesn't change a byte of it.
- **If you have one vault, nothing changes:** you see the others only when you add one.
- **Name, colour and icon** are chosen in *Settings of the Vaults…*, in the menu over the search. With the vault open they go in its file, so other programs show the name and your other computers follow. Just adding a vault or looking at it writes nothing.
- **Kept apart inside too.** Each open vault is a process of its own that can't reach another's folder or the session's keyring.
- **Removing one from the list never deletes its file.**
- **Double-click a `.kdbx`** and Passwords opens: with that vault if it is in the list, or asking whether to add it, and with what name. Adding it changes nothing in the file. Settings → Default Apps can give these files to another program.
- **Move an item to another vault,** or copy it, with its attachments, history, one-time codes and passkeys. It leaves the first vault only after the other has saved it and read it back, so an interruption can leave it in both, never in none.
- **Keep one in an account too,** to open the same vault on another computer or on your phone. You choose the account, and for each vault on its own. The service gets the encrypted file and doesn't see what is in it. You always use the file on your computer, also without internet, and if it changed on both sides the changes are joined. A key file is never sent. Tried with a pretend service and with rclone over local folders; no real account has been tried yet.

A real security key in two vaults hasn't been tried yet.

## A password and a security key together (in development)

A vault in a `.kdbx` can ask for both, every time: the password, and a touch of one of your security keys. With only one of them it doesn't open.

- **What it costs, said before you choose:** no other password program knows this way of LordOS's, so they, and phones, open that vault only with the recovery key. Keep it well. It is never what is offered first.
- **If a vault stops asking for both,** or a key you never added shows up, a computer that knew it says so before you type anything. Until you say that it was you, you can look and nothing is saved in it.
- **The sheets know your key:** whether it is plugged in, has a PIN or has none, with a button to give it one. They read no serial number.
- **A key you keep somewhere else goes on working** after you change the password, the recovery key or your keys: you aren't asked to touch it. If one was lost or stolen, *Remove this key* leaves it out.
- **The recovery key can be replaced** whenever you want, and what the old one still opens is said.
- **What nobody can prevent:** a copy of the file from before still opens with what opened it then.

It was tried with a software key only: a real one hasn't been used yet.

## The system keyring

- **Opened at login.** `lord-sessiond` checks your login password, then hands it once to `lord-vault` to open the session keyring, and wipes its copy.
- **LordOS apps** keep their secrets with the SDK's `keyring`. Each app sees only its own items. For installed `.lpk` apps, `lord-server` sets the owner from the app's verified identity, so an app can't claim to be another. If an app asks for another app's item, the system asks you first.
- **Linux apps** use the standard freedesktop Secret Service over D-Bus, served by LordOS's own code. Chromium was tested end to end: it saved a login, restarted, fetched its key from LordOS's keyring and filled the login in. Since 0.8.5 a session started at boot waits for its session bus, so with automatic login LordOS's keyring holds the Secret Service from the start, and if an app pulls in gnome-keyring, only its PKCS#11 part runs; on the test VM Chrome then asked through LordOS's own keyring prompt.

[[shot:4]]

## In the Terminal (0.8.8.6)

- **Fill a password the program asks for.** When ssh, sudo, git or gpg asks for a password, a bar under the prompt offers your Passwords logins (the ones for that host first) or **Type It**. The password you pick goes from `lord-vault` to the terminal in `lord-server`'s C code, on a private channel: it never passes through JavaScript, the screen or the session log, and it is written only while the program is still asking. The bar appears when the terminal is in password mode (echo off) and the prompt names a password, and it says which program is asking, so a script that prints a fake prompt shows as itself.
- **Save a password you typed.** When you type or paste a password for ssh, sftp, scp, rsync, mysql, psql, redis-cli, mongosh or git and the program accepts it, LordOS offers to save it, with its host, port and user, in the matching category. Until you answer, it waits in one locked page of memory that is wiped on every way out (rejected, Ctrl+C, declined, saved, closed, or after 60 seconds). Your own login password (sudo, su, passwd, pkexec) is never captured, and nothing is captured while the program is being traced.

Both are exceptions approved in the project's rulebook (`AGENTS.md`), tested on a real pseudo-terminal (`build/term-secret-test`, `build/term-capture-test` with 28 checks, also under ASan and UBSan).

## Across LordOS (0.8.8.7)

- **Fill and save sign-ins in other apps.** The password fields of Settings → Cloud, Files' shared-folder sign-in and Connect to Server, Remote Desk and Databases have the 🔑 of Passwords, as Wi-Fi already did. For a server it lists only entries whose host field or site is exactly the address the password goes to, never a guess from a title and never the name a machine announces on the local network, so a device can't take a kept server's name and be offered its password. The password leaves Passwords only when you pick one.
- **Save what a server accepted.** When a server accepts a password you typed in the form, the app asks whether to save it in Passwords; nothing is saved until you choose Save, and the password never goes to a file or a log.
- **Copy anything, and know what became of it.** Titles and notes have a copy button too, a right click on an item copies any field or its 2FA code, and a copied password shows the seconds before it is cleared, with Keep. LordOS tells Passwords only whether its own copy is still on the clipboard, never what the clipboard holds.
- **Paste works in the isolated apps.** Mail, Calendar, Contacts, Reminders and Passwords can read the clipboard once, within 2 seconds, after a paste you ask for in their window; any other read still needs the permission.
- **A new icon:** a gold key on graphite.
- **Since 0.8.8.8, every password field in LordOS has an eye and a Caps Lock warning:** the login and lock screen, Wi-Fi and VPN, the vault and keyring unlock, Users, Mail, Databases, Files and the remote desktop, among others. The eye shows the text, which is hidden again when the field loses focus and on Enter; while the field has focus with Caps Lock on, it says so. Since 0.8.10 the secret fields below have no eye.

## Secret fields (0.8.10)

Since 0.8.10, most of LordOS's password fields are *secret fields*: what you type goes into a locked page of `lord-server`'s own memory, in C, and never exists in JavaScript, not even in the window's own code. The window only gets a handle and how many characters there are; `lord-server` builds the request the app used to send and hands the password straight to where it goes, so nothing new can be reached with it.

- **Where:** the login and lock screen, the installer and the first start's account, Settings → Users and Sharing, the keyring's unlock prompt, Backups' passphrase, `sudo` in the Terminal's Files mode, Wi-Fi, VPN and Files' network sign-ins, Mail and Passwords, Cloud, Remote Desk, Databases, network streams, a protected PDF, a machine's passwords and recovery key, the Imager, and Hands' own password prompt.
- **A saved password stays out of sight too:** a form lists your keyring entries by name, and `lord-server` reads the one you pick straight into the request, never back into the form.
- **Paste** (Ctrl+V or the menu) is done by `lord-server` from its own copy of what was copied: an app can't pull the clipboard into a field by itself, nothing secret is pasted while an AI agent is connected, and an agent's keys never reach a secret field.
- **No eye:** showing the text would need it in JavaScript, so a secret field can't show what was typed; the repeat field catches a typo. A few password fields stay ordinary on purpose and keep their eye: a PDF form's own password field, the Passwords editor's fields and a password that came inside a pasted stream address.
- **Honest limit:** when a secret field can't be typed into (the on-screen keyboard, someone at the remote desktop or a shared screen, no keyboard of this computer), the field falls back to an ordinary password field, which sends what it always sent.

## The skeptical reader's questions

**Who can read the session keyring?** Inside LordOS, each app only its own items, unless you share one. Through the Secret Service, the access rule is the freedesktop one: any Linux app of your session that can reach the session bus can read the unlocked collection, as with other desktop keyrings. Isolated `.lpk` apps can't reach the bus.

**Can the Passwords app read the security key directly?** No. Using a security key goes through the `usb` permission prompt; then `lord-server` opens the device and passes it straight to `lord-vault`. Neither the app window nor its JavaScript ever holds it.

## Honest limits

- **Real security keys haven't been tested.** The FIDO2 path was tested only against a software authenticator. Keys that verify only with a built-in fingerprint reader, and the newer PIN protocol 2, aren't supported.
- **The Secret Service is minimal:** one collection, no per-app access rules, no delete prompts.
- **The large Argon2 work area can't be locked in memory** under Debian's default limit; it is excluded from dumps and wiped after each use.
- **Some KDBX variants aren't supported:** Argon2 version 0x10, the older `.kdb` format, and files that need a security key set up by another password manager. Twofish works from 0.8.10.6, in development.

## Read the source

- [server/src/vault/vault.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/vault.c): the `lord-vault` process and its sandbox
- [server/src/vault/vfile.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/vfile.c): the `.lvault` format and unlock slots
- [server/src/vault/smem.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/smem.c): the locked, wiped memory arena
- [server/src/vault/keyring.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/keyring.c) and [server/src/vault/secretsvc.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/secretsvc.c): the keyring and the Secret Service
- [server/src/vault/ctap2.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/ctap2.c): the FIDO2 client
- [server/src/sec/brokerkr.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/brokerkr.c): the keyring for isolated apps
- [apps/passwords](https://github.com/lordbasex/LordOS/tree/main/apps/passwords): the app
- [docs/PASSWORDS.md](https://github.com/lordbasex/LordOS/blob/main/docs/PASSWORDS.md)
