# Cloud: encrypted folders (design)

Design for [#265](https://github.com/lordbasex/LordOS/issues/265): optional client-side ("zero-knowledge") encryption for
LordOS Cloud with rclone's `crypt` backend. **Status: phase 1 approved by the maintainer on 2026-11-28, with every recommended
answer of section 9, and built (in development for 0.8.9.6.3).** What was built, and where it differs from this design, is
docs/CLOUD.md section 20; the differences are listed at the end of this document. It builds on [docs/CLOUD.md](../CLOUD.md) and keeps every rule of that document
(the closed rc table, `--config ""`, secrets only in the keyring) and of AGENTS.md.

The scope the roadmap already set for 0.8.9.6.3 (docs/ROADMAP.md): *a shortcut to the existing "Encrypted folder" from an
account's menu, and a careful export of its keys; no union view of several remotes.* This document keeps to that scope and
says what else the issue asks for and why it is left out or put later.

Words as in CLOUD.md: **Measured** (run here), **Reported** (rclone's documentation or source says so), **To test**.

## 1. What exists today

LordOS Cloud has offered rclone `crypt` since 0.8.8.5 as a provider kind of its own, **Encrypted folder**, in Add Account
(group `crypt`, `cloud_pure.c` kind table; shown last among object storage, `sdk/cloudmodel.js` `GROUPS`). What it does now:

| Piece | As built | File |
|---|---|---|
| The form | rclone's generic fields for `crypt`: `remote`, `filename_encryption`, `directory_name_encryption`, `password`, `password2`, plus the advanced ones under Advanced | `apps/settings/Cloud.jsx` (`CredSheet`), note `cloud.cred.noteCrypt` |
| `remote` | Must be `<account id>:<path>` of one of this person's accounts (`cl_find`, `cloud_rel_ok`), else `cloud.badValue` | `cloud.c` `cloud_add` |
| Password and salt | rclone marks both `IsPassword`, so they go to the keyring item `cloud:<id>` (owner `cloud`) and never to `~/.config/lordos/cloud/rclone.conf` | `cloud.c`, `cloud_kr.c` |
| Handing them to rclone | `config/create` over the rc socket: plain with `obscure: true` when made, then at each start of rclone what `config/get` gave back (obscured) with `noObscure: true`. rclone holds it in memory only (`--config ""`) | `create_remote_q` |
| Mount | Like any account: `~/Cloud/<name>`, `--vfs-cache-mode full`, cache `~/.cache/lordos/cloud/vfs/<id>/` | `mount_acc`, `cloud_mount_opts` |
| Locked keyring | The account is `locked`, Files shows it dim, the keyring's `unlocked` event brings it up | `bring_up`, `cloud_kr_watch` |
| Hands | Settings → Cloud is person-only (`PERSON_ONLY_SETTINGS`), password fields are never read or typed by an agent | `sdk/handsdeny.js` |

So the core of what #265 asks for is there. What is missing or wrong, found while reading the code for this design:

1. **No way to find it.** The person has to know the account's internal id to type `c1a2b3c4d:Private` into `remote`
   (the field's example, `Work:Private`, is refused because `Work` is a name, not an id).
2. **No key export.** Lose the computer and the files are gone; there is no recovery kit and no import on a second machine.
3. **Dangerous advanced options are offered.** `show_mapping` makes rclone log every plain name next to its encrypted
   form into `cloud.log` (the Logs app, logrotate, `/var/log/lordos/users/<user>`); `no_data_encryption` turns content
   encryption off while the folder still looks encrypted; `pass_bad_blocks` hides corruption. None of the three is in
   `cloud_option_refused`.
4. **Share links are offered and useless.** `links_supported` comes from `operations/fsinfo` `PublicLink`, which a `crypt`
   remote reports when the provider under it has links (Reported: rclone's crypt backend wraps `PublicLink`). The link points
   at the encrypted object: whoever opens it downloads ciphertext.
5. **No order between an encrypted folder and its account.** `bring_up` walks the account table in slot order; nothing
   makes the parent come first, turning the parent off doesn't turn its encrypted folders off, and removing the parent
   doesn't ask about the folders built on it (the encrypted folder then fails to mount until it is removed by hand).
6. **No salt by default.** With `password2` empty rclone uses one fixed salt built into rclone (Reported, rclone docs
   "crypt"), the same for every rclone user, so one precomputed table serves every empty-salt folder in the world.
7. **"Open on Website"** for the encrypted folder opens nothing useful (the provider shows scrambled names).

## 2. Goals and non-goals

Goals:

- One click from an account to an encrypted folder in it, with a key LordOS makes, a recovery kit saved before the first
  file goes up, and the same folder opened on another LordOS computer or with plain rclone anywhere.
- The key never in a file LordOS writes by itself, never in JavaScript when LordOS makes it, never on a command line or in
  an environment.
- No new security exception (section 7).

Non-goals (and why):

- **Union or combine views** (the issue's options A and B: plain and decrypted folders merged in one tree). Ruled out by
  the roadmap. It also breaks the rule that one folder in `~/Cloud` is one rclone remote (status, Keep, Free Up Space,
  the open-file count, `fsops_cloud_path` all assume it), and `combine`/`union` are excluded kinds (`cloud_excluded`,
  tested in `cloud_integration.sh`).
- **Nested sub-mounts** (a crypt mount on top of a folder inside another mount). FUSE over FUSE in the same tree confuses
  the parent's VFS (its listing shows the folder, its cache doesn't own it) and Files' volume logic. Not offered.
- **Per-folder keys inside one account as a special mode.** Already possible by making two encrypted folders; nothing
  extra is designed for it.
- **Encrypting an existing plain folder in place.** rclone cannot; it is a copy (section 3.8).

## 3. The person's side

### 3.1 Where it is turned on

- **Settings → Cloud → an account → "New Encrypted Folder…"** (a button in the account's page, below Keep on This
  Computer), and the same item in the account's row menu in Settings and in Files' context menu on an account's root
  ("New Encrypted Folder…"). The Files item only opens Settings on that sheet (`wm.open('settings', { args })`), so the
  sheet lives in a person-only page (`PERSON_ONLY_SETTINGS` has `cloud`); Files itself gets no secret UI.
- Add Account's **Encrypted folder** tile stays and opens the same sheet with an account picker first.
- Accounts that are themselves `crypt`, and accounts turned off or paused, don't offer it.

### 3.2 The sheet

One sheet, `EncryptSheet` in `apps/settings/Cloud.jsx`:

1. **Folder in the account**: a name, default "Encrypted" (translated), made at the account's root; **Choose…** picks
   another folder through the account's own mount. LordOS checks it before going on (C, `cloud_crypt_probe`, through
   the parent's mount, reading at most the first 8 bytes of up to 3 files):
   - missing or empty: a new encrypted folder;
   - every file starts with rclone's magic `RCLONE\0\0` and the names look like rclone's encoding: **"This folder is
     already an encrypted folder"**, and the sheet switches to *Open with a recovery kit or passphrase* (3.6);
   - anything else: refused, **"This folder has ordinary files. Choose an empty folder or a new one."** Mixing plain
     files into a crypt folder gives listing errors for each of them, and the person would believe they are encrypted.
2. **Name in Files**: default "<Account> (Encrypted)", the folder `~/Cloud/<name>`, the same rules as any account name
   (`cloud_name_ok`).
3. **Key**, a two-way choice:
   - **Make a key for me** (default, recommended): `lord-server` makes it in C with `getrandom` (section 4.1). The person
     never types it; the recovery kit carries it.
   - **Use my own passphrase**: two secure fields (typed twice), at least 12 characters and a strength line; a weak one is
     allowed only after a second warning, because scrypt's cost is fixed by rclone (5.3) and the passphrase is the only
     lever against guessing. The salt is still made by LordOS, never left empty (point 6 of section 1).
4. **Names** (under *Advanced*, default first):
   - **Encrypt names** (`standard`, `directory_name_encryption = true`): names and folders unreadable on the provider.
     Costs length (3.4).
   - **Scramble names lightly** (`obfuscate`): a rotation, not encryption; hides names from a glance, not from anyone who
     tries. Keeps lengths.
   - **Leave names readable** (`off`): only contents are encrypted; files get `.bin` added.
   - **Name encoding** (`filename_encoding`): `base32` default; `base64` for providers whose names are case-sensitive (S3,
     B2, WebDAV, SFTP: LordOS suggests it from the provider kind, `cloud_crypt_encoding_for`); `base32768` only for
     providers that count UTF-16 characters (OneDrive, Box; Reported, rclone docs).
5. **The warning**, red, always shown and not closable: **"If you lose the key, the files in this folder are gone for
   good. Nobody can open them: not the provider, not LordOS. Save the recovery kit now and keep it off this computer."**
6. **Save Recovery Kit…** (the system save dialog, section 4.4). **Create** stays off until the kit was written, or, with
   an own passphrase, until the person ticks "I have the passphrase written down somewhere safe". This confirm is
   `handsDeny` like every destructive `ConfirmDialog`.

What is offered from rclone's advanced options: none of them except `filename_encoding` and `suffix` (only with names
readable). `show_mapping`, `no_data_encryption`, `pass_bad_blocks` and `strict_names` are refused by name in
`cloud_option_refused` for every kind, so they can't come from a form, a kit or a file.

### 3.3 What Files and Cloud show

- The encrypted folder is an account of its own in Files' sidebar, the Network page, the file dialogs and the menu bar
  panel, with a lock badge on its glyph and the line "Encrypted on this computer · in <Account>".
- **Inside the parent account**, its backing folder shows with a lock glyph and the name the person gave it in Files
  ("Personal (Encrypted)"), not just "Encrypted"; opening it opens the encrypted folder's mount. Files hides Keep on This
  Computer and Share there (keeping ciphertext twice helps nobody). The parent's mount still holds it: nothing is hidden
  from rclone, only from Files' menus. `cloudmodel.js` learns `cryptBacking(path, accounts)`.
- **Space**: the encrypted folder shows the parent's bar (rclone's `about` passes through) with "Space of <Account>";
  Settings doesn't count it twice in the total.
- **Get Info**: "Encrypted on this computer before it goes up. Stored in <Account> › <folder>. Names: encrypted /
  scrambled / readable."
- **Details** (`accountDetails`): provider "Encrypted folder", the parent's name, the names choice; never the key.
- **Locked keyring**: as today (dim, "Unlock the keyring to connect"), with Unlock Keyring… in the panel's row.
- **Wrong key** (a kit or passphrase for another folder): rclone can't tell, every name fails to decrypt and listings come
  back empty with errors in the log. `cloud_crypt_probe` checks it instead before mounting (3.6): it decrypts the first
  name it finds and says **"This key doesn't open this folder"**.

### 3.4 Names and path lengths

Encrypted names are longer than the originals, and providers limit name length. Measured on 2026-11-28 with lordos-rclone
1.75.2, a local crypt remote on ext4 (255 bytes per name), names of `a`×N:

| Encoding | 100 bytes becomes | Longest name that fits in 255 bytes |
|---|---|---|
| `base32` (default) | 180 | **143 bytes** (231); 144 is refused |
| `base64` | 150 | **175 bytes** (235); 176 is refused |
| `base32768` | 60 characters, 180 bytes | 143 bytes (231 bytes, 77 characters) on a byte-limited filesystem; better only where the limit is in UTF-16 characters |

The rule: the name is padded to 16-byte blocks, then encoded (Reported, rclone docs; it matches the table). A name in a
non-Latin script counts its UTF-8 bytes: 143 bytes is about 47 Chinese or Japanese characters, 71 Cyrillic or Arabic ones.

So with names encrypted:

- Before a copy or a rename into an encrypted folder, Files checks each name against the folder's limit
  (`cloudmodel.js` `cryptNameFits(name, encoding)`, the formula above) and refuses with **"This name is too long for an
  encrypted folder (at most N characters)"**, instead of rclone's error after the upload started.
- Whole-path limits multiply too (each folder's name grows): OneDrive's full path limit, S3's 1024-byte key (Reported,
  provider docs). Files shows the same message when rclone answers a path error there (`cloud_failure_code` learns it).
- With **Scramble lightly** or **Readable** names, lengths stay as they are.

### 3.5 Sharing, Open on Website, search, thumbnails

- **Share Link, Copy Link, Stop Sharing**: never offered in an encrypted folder. `lord-server` forces `links_supported = 0`
  for kind `crypt` whatever `fsinfo` says, and `cloud.link` answers `{ error: 'encrypted' }` (a new code,
  `cloud.linkEncrypted`: "Links can't be made from an encrypted folder: whoever opens the link would get scrambled data.
  Copy the file to an ordinary folder of the account to share it."). Shared Links lists none.
- **Open on Website**: not offered (the provider's page shows scrambled names). The parent's Open on Website stays.
- **Search** in Files: names are listed through the mount, so searching by name works as in any account (decrypted).
  Content search reads files and would download them; it follows the same rule as every cloud account.
- **Thumbnails and previews**: as for every account, only for files already on this computer (`ctx.cloudOnly`,
  `apps/files/views.jsx`), so browsing never downloads. Once here they are decrypted (3.7).
- **Photos, Backups, other apps**: they see `~/Cloud/<name>` as plain files, like any account.

### 3.6 Another computer, and opening an existing encrypted folder

- **On another LordOS computer**: add the same provider account, then **New Encrypted Folder…**, **Choose…** the same
  folder. The probe finds rclone's files and the sheet asks for the key: **Open Recovery Kit…** (the system open dialog;
  `lord-server` reads the fd, section 4.4) or **Type the passphrase** (own passphrase and its salt, which the kit also
  shows). The names choice comes from the kit; typed by hand it must match, and the probe checks one name to tell.
- **With plain rclone, anywhere**: the kit says how (4.4). No LordOS format is added on top of rclone's: a folder made by
  LordOS is an ordinary rclone crypt folder. That is the portability promise, and the integration test proves it (8).
- **Raspberry Pi**: the same, the same kit; only speed differs (6).

### 3.7 What stays on this computer

Files on demand means the VFS cache holds **decrypted** copies of what was opened or kept, in
`~/.cache/lordos/cloud/vfs/<id>/`, like every account's files. Encryption here protects the files from the provider, not
from someone with this computer's disk. The sheet says so in one line ("On this computer the files are kept as you see
them, like any file in your home"), and:

- the cache folder of an encrypted account is 0700 like the rest, and on `fsops_protected` already through
  `~/.cache/lordos/cloud` (check, To test);
- **Remove** of the encrypted folder deletes its cache after uploads finish (as today), so no plain copy remains;
- a later option, **"Don't keep copies on this computer"** (`--vfs-cache-mode writes` for that account, no Keep), is
  section 9's open question 5.

The parent account's own cache, when someone opens the backing folder through it, holds ciphertext only.

### 3.8 Existing files

Nothing is converted. To encrypt files already in the cloud, the person moves them in Files from the account into the
encrypted folder: rclone downloads, encrypts and uploads them (both mounts, Files' usual move; no new code). The sheet's
help and the docs say three things clearly:

- moving deletes the plain originals only after each copy finished, as any move in Files;
- **the provider's trash and version history still hold the plain originals** until they are emptied there (Empty Trash
  in Settings where rclone has it, else Open on Website);
- large folders take as long as a download plus an upload.

A dedicated "Encrypt this folder" helper (copy, verify with `cryptcheck`, delete) is not in this design: open question 4.

## 4. The key

### 4.1 Making it

**Make a key for me**: `lord-server` (cloud thread, C) reads 32 bytes from `getrandom` for the password and 16 for the
salt, and writes each as 26-character groups of Crockford base32 (`cloud_crypt_genkey` in `cloud_pure.c`, tested), e.g.
`7KQ4-M2XD-…`: readable, typeable from paper, no ambiguous letters. 256 bits make scrypt's cost irrelevant (5.3). The key
is never in JavaScript: the sheet's **Create** sends `cloud.addCrypt(parentId, folder, name, { names, encoding,
key: 'make' })`, and the kit is written from C (4.4).

**Own passphrase**: typed in Settings' secure fields, so it passes through the theme's JavaScript once, as every Cloud
password does today (`cloud.add`). JS strings can't be wiped; that is why the generated key is the default.

### 4.2 Where it is kept

- In the keyring item `cloud:<id>` with the other secrets, as today. The keyring is `lord-vault`'s: encrypted at rest with
  Monocypher under the login password, decrypted only in `lord-vault`'s `smem` arena (docs/PASSWORDS.md). `lord-server`
  asks it on its own channel (`vc_request_wait`), the reply never reaches JS.
- **Why rclone.conf can't hold it** (the issue's proposal): `rclone obscure` is reversible by design. It is AES-CTR with
  a key published in rclone's source (Reported, rclone docs "obscure": "this is not a secure way of encrypting"); `rclone
  reveal` undoes it. A `rclone.conf` with `password = <obscured>` is the key in clear for anything that reads the file:
  another program of the user, a backup of the home (Backups, a sync tool, the cloud itself if the home is synced), a
  dotfiles repository. LordOS's `rclone.conf` keeps only `remote`, the names options and the encoding.
- **Plain or obscured in the item**: the item keeps what `config/get` gives (obscured), unchanged from today, so existing
  encrypted folders need no migration and the kit's rclone section can be made from it as is. Obscuring in the keyring
  adds no protection and takes none away; the keyring's own encryption is what protects it.
- `token_check` (5-minute compare and write-back) skips kind `crypt`: nothing in it changes, and a write-back is one more
  chance to mangle the only copy of the key.

### 4.3 Giving it to rclone

Unchanged: `config/create` over the Unix socket (0700 folder, random htpasswd per start), in rclone's memory only
(`--config ""`). Not through the environment (`RCLONE_CRYPT_PASSWORD` would be readable in `/proc/<pid>/environ` by the
same user and inherited by `rclone authorize`), not on a command line, not through a file. Only these new rules:

- the parent is brought up first: `bring_up` runs in two passes, accounts that aren't `crypt`, then `crypt` whose parent is
  `configured`; a `crypt` whose parent isn't up waits with `cloud.parentDown` ("Waiting for <Account>");
- turning the parent off turns its encrypted folders off first (`offReason: 'parentOff'`), and on again with it;
- **Remove** of the parent lists its encrypted folders and removes them with it after one confirm (handsDeny), each with
  the same "pending uploads" rule; the keyring items go too. Nothing in the cloud is deleted, as always.

### 4.4 The recovery kit

**Export.** `lord.cloud.exportKit(id, fd)`: the fd comes from the system save dialog (powerbox, drawn by `lord-server`,
in the system band, out of an agent's reach), default name `<name> recovery kit.txt`. `lord-server` reads the item from
the keyring itself and writes the file in C; JS gets `{ ok }` or an error code, never the text. Settings' account page has
**Save Recovery Kit…** for every encrypted folder, also old ones, behind a confirm: "Whoever has this file can read this
folder. Keep it on paper or a USB stick, not in a cloud folder." Saving it under `~/Cloud/` is refused for the parent and
the folder itself (`fsops_cloud_path` plus the account), and warned for any other cloud folder.

Its content, plain UTF-8 text, written in the person's language with the rclone part in English (rclone's own words):

```
LordOS Cloud — recovery kit for "Personal (Encrypted)"
Made 2026-11-28 on <hostname>. Whoever has this file can read the folder.

Stored in:  Personal › Encrypted   (provider: <rclone kind>)
Names:      encrypted (standard), folders too, encoding base32
Password:   7KQ4-M2XD-…           (only for a key LordOS made, or typed at export)
Salt:       9F0C-…

With rclone on any computer, add the provider as a remote named "provider", then:
  rclone config create lordos-crypt crypt remote=provider:Encrypted \
      filename_encryption=standard directory_name_encryption=true filename_encoding=base32 \
      password=<Password> password2=<Salt> --obscure
or paste this section into rclone.conf:
[lordos-crypt]
type = crypt
remote = provider:Encrypted
filename_encryption = standard
directory_name_encryption = true
filename_encoding = base32
password = <obscured>
password2 = <obscured>
```

- The **Password/Salt lines** are there when LordOS has the plain form: at creation (it made the key, or the person just
  typed it). For an old folder the item holds only obscured values and `lord-server` has no AES to reveal them, so the
  kit has the rclone section only plus "`rclone reveal` shows the password". Adding rclone's reveal to `lord-server`
  is possible (its key is public) but adds crypto code for a cosmetic gain: not proposed.
- The `remote` line uses a placeholder remote name; the parent's own tokens are never in the kit.
- **Print**: no printing path in this phase. The person opens the text file and prints it with the usual apps.

**Import.** `lord.cloud.importKit(parentId, folder, name, fd)`: the system open dialog's fd, at most 16 KB, read and parsed
in C (`cloud_kit_parse` in `cloud_pure.c`: only the `[section]` keys listed above, values checked like any field,
obscured ones passed with `noObscure`, plain Password/Salt lines with `obscure`; everything else ignored). The kit's
`remote` is never used: the folder is the one the person chose. A kit with `no_data_encryption` or any refused option is
refused as a whole.

### 4.5 While the keyring is locked, and how long a session lasts

- **Locked** (automatic login without the keyring opened): the folder waits like any account (`locked`); nothing is
  mounted, so nothing decrypted is reachable. The `unlocked` event mounts it.
- **Session**: from mount to logout. rclone dies with the session (`PR_SET_PDEATHSIG`, the scope), and with it the key
  in its memory. A restart of rclone (Settings → Cloud → Restart, a crash) reads the key from the keyring again.
- **Lock this folder** (Settings and the panel's row): unmounts and `config/delete`s it from rclone (as turning off does,
  `acc_off`), until **Unlock** or the next session. With the key in the keyring, Unlock asks nothing; it is a privacy
  switch ("nothing of it is reachable now"), not a second password. A real second password is open question 3.

## 5. Security

### 5.1 Threat model

| Who | Protected? | How / why not |
|---|---|---|
| **The provider** (its staff, a breach, a subpoena, its scanning) | **Yes**: contents, and names unless "readable" was chosen | Encrypted before leaving the computer; the key never goes up |
| **Someone on the network** | Yes, as before (TLS to the provider) plus the above | |
| **Someone with a stolen kit** | **No** | The kit is the key: that is its purpose. Warned at every export |
| **A backup of the home or of `~/.config`** (Backups, a sync tool, dotfiles) | **Yes** | `rclone.conf` holds no secret; the keyring is encrypted under the login password |
| **Another user of the computer** | Yes | The mount, cache, socket and config are the user's, 0700; the keyring is per user |
| **Another program of the same user while the folder is mounted** | **No** | It reads `~/Cloud/<name>` in plain like any file of the home. Same as every account: encryption here is against the provider, not against the user's own programs. Isolated `.lpk` apps and Flatpak apps without home access don't reach `~/Cloud` (their own rules) |
| **The same user's programs, against the key itself** | Mostly | Not in any file, environment or command line; `kernel.yama.ptrace_scope = 1` (LordOS's sysctl, `tools/iso/mkdeb.sh`) keeps other processes from reading rclone's memory; the rc socket needs the per-start password that only `lord-server` holds. Out of reach unless the user's own programs can already ptrace their siblings (root, or a changed sysctl) |
| **Someone with the disk of a powered-off computer** | Partly | The key: no (keyring encrypted). Opened or kept files: in the VFS cache in plain (3.7), unless the disk is encrypted |
| **Hands agents** | Yes | Settings → Cloud is person-only; the passphrase fields are password fields (never typed or read by an agent); the kit's save and open dialogs are the powerbox (system band); every confirm in this flow is `handsDeny`; `exportKit`/`importKit` join `hands_native_guard`'s list, so they refuse natively when an agent's input came after the person's last real input |
| **A provider that tampers** | Partly (5.2) | Contents are authenticated per 64 KB block; whole-file swaps, rollbacks and truncation at a block boundary are not detected |

### 5.2 What crypt hides and what it doesn't

Hidden: file contents; file and folder names (with names encrypted); with names scrambled, names from a casual look only.

Not hidden (Reported, rclone docs "crypt", and Measured where noted):

- **File sizes**: exact up to a small overhead. Measured: a 1 GiB file is 1 074 004 000 bytes encrypted, 262 176 bytes more:
  a 32-byte header and 16 bytes per 64 KiB block. The size of the original can be computed exactly.
- **Modification times** (the provider stores them as for any file), **the number of files**, **the tree's shape** (how
  many folders, how deep, what is in which), **when** files change, and **which files are the same name in the same
  folder** (name encryption is deterministic, EME: same name and key, same encrypted name).
- **Name lengths**, roughly (to the 16-byte block).
- **Integrity across files**: a provider can swap two encrypted files, put back an old version, or drop the last blocks
  of a file at a block boundary; rclone sees valid blocks. Not a confidentiality problem; written down so nobody claims
  more.

### 5.3 The cryptography, and whether it meets LordOS's bar

rclone crypt (Reported, rclone docs "crypt" → "File formats" and "Key derivation"):

- **Contents**: NaCl `secretbox`, XSalsa20-Poly1305, in 64 KiB blocks; a random 24-byte nonce per file, incremented per
  block. Same class as what LordOS uses itself (Monocypher's XChaCha20-Poly1305 in the vault and Backups). Fine.
- **Names**: AES-256 in EME mode with PKCS#7 padding, then base32/base64/base32768. Deterministic and unauthenticated by
  design (that is what makes listings and lookups work); a tampered name decrypts to garbage or fails. Acceptable for names.
- **Key derivation**: scrypt with N = 16384, r = 8, p = 1 from the password and the salt (`password2`, or rclone's fixed
  salt when empty) into 80 bytes: 32 for contents, 32 for names, 16 for the names' tweak. **This is below LordOS's bar for
  human passphrases** (Backups and the vault use Argon2id with more memory and time), and rclone gives no knob. That is
  why the design (a) makes the key by default (256 bits: no guessing), (b) always sets a random salt, and (c) asks 12+
  characters and warns twice for an own passphrase.
- Implementation: Go's `golang.org/x/crypto` (secretbox, scrypt) and the standard library's AES. LordOS ships rclone's
  official release binary, unpatched (`lordos-rclone`, CLOUD.md 3.1), and updates it as such.

Verdict: content encryption meets the bar; the KDF meets it only with a high-entropy key, which is the default.

### 5.4 New security exceptions

**None of the kinds AGENTS.md lists**: no root action (`admin.c` unchanged), no new helper, no new library, no new
program run (rclone was already the cloud daemon; no `rclone obscure` or `rclone reveal` is executed), no new `lord.fs`
reach, no new rc call (`config/create`, `config/update`, `config/get`, `config/delete`, `mount/*`, `operations/fsinfo`
are in the closed table already). It stays inside `lord-server`'s cloud code and `lord-vault`'s existing keyring ops.

What does need recording in AGENTS.md (the Cloud paragraph) because it is a new way for a secret to leave the keyring:

1. `lord.cloud.exportKit(id, fd)`: `lord-server` writes an encrypted folder's key to a file the person chose in the
   powerbox; never to a path from JS, never under that folder's own account; refused while an agent owns the input
   (`hands_native_guard`).
2. `lord.cloud.importKit(…, fd)`: a kit parsed in C with a closed key list; the same guard.
3. `show_mapping`, `no_data_encryption`, `pass_bad_blocks`, `strict_names` refused for every kind.

The maintainer approves or rejects these three lines with the design.

## 6. Performance

Measured on 2026-11-28 on the development PC (Intel Core i9-10900, 20 threads), lordos-rclone 1.75.2, a 512 MiB random
file, local crypt remote on tmpfs (no disk, no network: the cost of rclone and the cipher alone), `rclone copy`:

| | One core (`taskset`) | All cores |
|---|---|---|
| Plain copy (no crypt) | 383 MB/s | 714 MB/s |
| Encrypt (upload direction) | 262 MB/s | 279 MB/s |
| Encrypt, `--ignore-checksum` | 621 MB/s | 672 MB/s |
| Decrypt (download direction) | 658 MB/s | 1 761 MB/s |

On ext4 (same PC, 1 GiB, page cache warm or not): 160–280 MB/s encrypting, 340–710 MB/s decrypting. The upload direction's
lower number is rclone's own check of the written object (an extra hash pass), not the cipher.

What it means: the cipher costs about **one core per 600 MB/s**. A 100 Mbit/s uplink (12 MB/s) uses about 2 % of one PC
core for encryption; a 1 Gbit/s line (~118 MB/s) about 20 %. The network is always the limit on a PC, and rclone runs at
`nice 10` and idle I/O in its scope, as today.

**Raspberry Pi 5**: not measured here (To test, phase 1 runs the same script there:
`tools/cloud/crypt-bench.sh`, which this design adds). Estimate: `golang.org/x/crypto` has assembly for Salsa20 and
Poly1305 on amd64 but not on arm64 (Reported, the package's source files), so the Pi runs the generic Go code: expect a
few hundred MB/s at most per core, plenty for any home uplink, with more CPU per MB than the PC. The number goes into
this document and CLOUD.md before the feature is called done on the Pi.

**Small files**: per-file cost is rclone's, not the cipher's (2000 files of 4 KiB locally: 0.09 s plain, 0.16 s encrypted,
0.14 s scrambled names; dominated by rclone's per-file work). Listings: each name is decrypted, microseconds each.

**VFS cache**: unchanged in size (it holds decrypted files, the same size as the originals); each read from the cache is a
plain file read (no decryption: the cache is already plain). Uploads encrypt while sending; downloads decrypt while
writing the cache. The parent's cache is unaffected unless someone opens the backing folder through it.

**Key derivation**: scrypt runs once per rclone start per encrypted folder (16 MiB of memory, Reported); a few tens of ms
on the PC, To test on the Pi. Not on any interactive path except creation and Unlock.

## 7. Compatibility

- **Plain rclone anywhere** (Linux, macOS, Windows, Android apps built on rclone): a LordOS encrypted folder is an ordinary
  rclone crypt folder with the options in the kit. No extra header, index or metadata file from LordOS. The integration
  test reads a LordOS-made folder with a separate, plain `rclone` and a `rclone.conf` built only from the kit.
- **Folders made elsewhere**: any rclone crypt folder opens with **Choose…** and its key, as long as its options are among
  those offered (`no_data_encryption` folders are refused: they aren't encrypted).
- **rclone versions**: the crypt format has been stable since rclone 1.33 (Reported); `base32768` needs rclone 1.59 or
  later on the other computer (Reported), the kit says so when it is chosen.
- **Several LordOS computers** at once: like any account shared by two computers (CLOUD.md 7.2's conflict rules); the
  encryption doesn't add conflicts. Each computer has the key in its own keyring.
- **Raspberry Pi**: same package, same format; the kit from the PC opens the folder on the Pi.
- **Existing "Encrypted folder" accounts** (made since 0.8.8.5): keep working unchanged; they gain the kit export (rclone
  section only, 4.4), the lock badge, no links, the parent order. If one was made with an empty salt, its page says
  "Made without a salt: a folder made now is stronger" (nothing is changed for it: changing the salt means re-encrypting).
  Migration: none needed (`accounts.json` and the keyring item keep their shape; new fields default sensibly).

## 8. Implementation plan

Phases are in agent-hours at our pace, including tests on VM 116 and the Pi and the docs.

### Phase 1 — the shortcut, the guards, the kit export (0.8.9.6.3 scope)  ≈ 10–13 h

C (`server/src/cloud/`):

- `cloud_pure.c/.h`: `cloud_option_refused` + `show_mapping`, `no_data_encryption`, `pass_bad_blocks`, `strict_names`;
  `cloud_crypt_genkey` (getrandom → Crockford groups); `cloud_crypt_name_max(encoding)`; `cloud_crypt_encoding_for(kind)`;
  `cloud_kit_write` (text, pure: in buffer out); `cloud_crypt_magic_ok`.
- `cloud.c`: `cloud_add_crypt(parent, folder, name, opts)` (makes the folder through the parent's mount, probes it, makes
  key and salt, `config/create` with `obscure`, item to the keyring); `links_supported = 0` and `cloud.linkEncrypted` for
  kind `crypt`; the two-pass `bring_up`; parent off/remove cascading; `token_check` skips `crypt`; `parent` and `names`
  in the account's state; `cloud_export_kit(id, fd)`.
- `cloud_files.c`: `cloud_crypt_probe` (empty / rclone crypt / ordinary files; one name decrypted later, phase 2).
- `ui/js_cloud.c`: `addCrypt`, `exportKit` (fd from the powerbox); `hands_native_guard` gains both.

JS:

- `sdk/cloud.js`: the two calls. `sdk/cloudmodel.js`: `cryptBacking`, `cryptNameFits`, `parentOf`, the lock badge, menus
  without links or website for `crypt`, Details rows. `sdk/cloudmock.js`: the same shape.
- `apps/settings/Cloud.jsx`: `EncryptSheet`, the account page's button and menu item, Save Recovery Kit…, Lock/Unlock,
  the empty-salt line. Add Account's tile opens `EncryptSheet`.
- `apps/files/cloud.jsx`, `index.jsx`: "New Encrypted Folder…" on an account's root (opens Settings), the backing folder's
  glyph and Open, no Share/Keep there, the name-length check before copy and rename.

Tests:

- `tests/cloud_test.c`: refused options; genkey (length, alphabet, 1 000 keys distinct); name limits against the table in
  3.4; the kit writer (golden text, no token of the parent, refused options never written); probe rules; links forced off;
  the bring-up order and cascade (pure rules).
- `tests/cloud_integration.sh`: against `rclone serve webdav`: make an encrypted folder through the harness, write files,
  check on the server side that names and contents are not plain (grep for the plain name and a marker string in the
  served directory), Free Up Space and read back, restart rclone and read again, `rclone.conf` and every file under
  `~/.config/lordos/cloud` without the key, no key in `/proc/<rclone>/environ` or cmdline, export a kit and **read the
  folder with a second, plain `rclone` using only the kit** (the portability promise), links refused, parent off turns
  the folder off.
- `tests/cloud_model_test.mjs`: model functions, the five catalogs → every new key in all 35 locales.
- `tests/hands_deny_test.mjs`: the sheet and the confirms are out of reach.
- `tools/cloud/crypt-bench.sh`: the throughput table of section 6, run on VM 116 and the Pi.
- e2e on VM 116 (screendump of the sheet, the kit dialog, Files with the lock badge) per the project's rule.

Texts: about 40 keys in `assets/locales/*/cloud.json` (sheet, warnings, errors, Get Info, kit text), **all 35 languages**
in the same piece of work (business rule 2026-11-12), `errors.json` for `cloud.linkEncrypted`, `cloud.parentDown`,
`cloud.cryptNotEmpty`, `cloud.cryptWrongKey`, `cloud.cryptNameTooLong`; `node tools/i18n-check.mjs` passes.

Docs: CLOUD.md (6.1's "section 10" pointer fixed, a new section "Encrypted folders" with this design's as-built, section 4.2's
table + `addCrypt`/`exportKit`), AGENTS.md's Cloud paragraph (5.4's three lines, after approval), CHANGELOG `[Unreleased]`,
the paper (`paper.{en,es,pt}.md`: Cloud's paragraph gains encrypted folders, the threat table's short form, the measured
numbers; `meta.json`), `web/content/features/` Cloud page and `faq.json` ("Can the provider read my files?"), site build
and deploy, labelled "in development". `docs/README.md` indexes `docs/design/`.

### Phase 2 — another computer: import and the wrong-key check  ≈ 4–6 h

`importKit` (C parser with fuzz cases in `cloud_test.c`), `cloud_crypt_probe` decrypting one name to tell a wrong key,
the "Open with a recovery kit or passphrase" branch of the sheet, the e2e on the Pi with the PC's kit.

### Phase 3 — only if the maintainer wants them (open questions)  ≈ 6–9 h

"Ask for the key each session" (question 3), "Don't keep copies on this computer" (question 5), an "Encrypt this folder"
copy-verify-delete helper (question 4).

**Total**: phases 1 and 2 ≈ 14–19 agent-hours; with phase 3 ≈ 20–28.

## 9. Open questions for the maintainer

Each with the recommended answer.

1. **Default key: made by LordOS, or the person's passphrase?** — *Recommended: made by LordOS*, the passphrase as the
   second choice. scrypt's fixed cost makes human passphrases the weak point; a made key never passes through JS.
2. **Is the recovery kit mandatory before Create?** — *Recommended: yes for a made key* (there is no other copy anywhere),
   and a ticked "I have it written down" for an own passphrase.
3. **"Ask for the key each session" (not stored in the keyring)?** — *Recommended: not now.* The keyring is already
   encrypted under the login password, and a second prompt needs a new person-only prompt in the system band plus the key
   kept in `lord-server`'s memory (mlocked, wiped) to survive rclone restarts. Lock/Unlock (4.5) covers "nothing reachable
   now". Revisit if people ask.
4. **A migration helper for existing plain folders?** — *Recommended: no helper in phase 1*; moving in Files does it, and
   the docs warn about the provider's trash and versions. A helper with `cryptcheck` verification can come later.
5. **"Don't keep copies on this computer" for encrypted folders?** — *Recommended: later, off by default.* It removes Keep
   and offline use; full-disk encryption is the right answer for the local copies, and the sheet says so.
6. **Default names: encrypted (`standard`) or scrambled (`obfuscate`)?** — *Recommended: encrypted*, with the length check
   in Files. Obfuscation is not encryption and the issue asks for zero knowledge.
7. **Several folders under one key ("unified vault")?** — *Recommended: no special mode.* One encrypted folder per key;
   subfolders inside it are as many as the person wants. Two keys = two encrypted folders.
8. **Kit format: text only, or also a QR code / printing from LordOS?** — *Recommended: text only in phase 1.* A QR would
   need a generator in `lord-server` (the vault's is in `lord-vault`); printing works from the text file.
9. **Refuse the dangerous advanced options for every kind, not only `crypt`?** — *Recommended: yes* (the names are
   crypt's; refusing them everywhere is simpler and costs nothing).
10. **Record the three AGENTS.md lines of 5.4?** — *Recommended: yes*, they are the only new ways a Cloud secret moves.

## 10. As built (phases 1 and 2), where it differs

- **Phase 2** (approved by the maintainer on 2026-11-29) is built: Import Encrypted Folder… (4.4 "Import", 3.6) and the
  wrong-key check, for imports and for a typed passphrase. Where it differs from 4.4: the kit file is picked in Settings'
  own file dialog and read by lord-server with `lord.fs`'s read rules; the key is checked by decrypting names and one
  whole file through a crypt remote in rclone's memory (`operations/hashsumfile`, a new read-only entry of the rc table)
  rather than one header; new kits carry `LordOS-Kit: 1; provider: <kind>` so the account can be matched; and the sheet
  offers to delete the kit file it read. docs/CLOUD.md section 20 has the rules.

- **The kit's file** is chosen in Settings' own file dialog (`FilePicker` in save mode, Settings is an in-process app) and
  `lord-server` opens the path itself with `lord.fs`'s write rules (`fsops_resolve_target`), `O_NOFOLLOW`, 0600, instead of
  receiving an fd from the isolated apps' powerbox. Every cloud and network folder is refused, not only the parent's.
- **Lock this folder** (4.5) is the account's existing on/off switch: off unmounts it and drops it from rclone.
- **Files' name-length check** (3.4) and the lock badge in Files (3.3) wait: another piece of work changes Files' copy dialog
  now. `cryptNameFits`/`cryptNameMax` are in `sdk/cloudmodel.js` and tested.
- **"Made without a salt"** (7) isn't shown: it needs the keyring item read for the state.
- **Opening an existing folder** works in phase 1 with its passphrase and salt typed (the kit shows both); importing the
  kit file is phase 2.
- Found while testing it, fixed with it: a wireless mouse's battery made Cloud and Backups pause on a desktop.
- After the security review: the kit's command quotes every value as one shell word and refuses folders that would add a
  line; lord-server refuses the encrypted-folder calls while Hands is injecting (`cloud.personOnly`).
