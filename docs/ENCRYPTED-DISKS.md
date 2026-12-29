# Encrypted disks and safes (design)

**Status: part A (safes) goes first, decided by the maintainer on 2026-12-23, and is in
LordOS since 0.8.10.5: section 17 says how it is built, with what was tried. Parts B and C are a proposal, in no release.** Where this file and `AGENTS.md` differ, `AGENTS.md` wins; none of the exceptions of
section 12 exists until it is approved and recorded there. Stage 0 was run on 2026-12-23: section 16 has the numbers.

Three things, in this order, on one engine:

| Part | What the person gets |
|---|---|
| **A. Safes** | One encrypted file that opens as a disk in Files, like an encrypted disk image on macOS. It asks for a password or a security key each time |
| **B. Encrypted drives** | Disks formats a USB stick or a whole disk encrypted, and opens the ones made here |
| **C. Encrypt this computer** | A choice in the installer: the whole system is encrypted and the password is asked at start |

## 1. Summary

| Question | Proposal |
|---|---|
| Format | **LUKS2**, the Linux standard, for all three. A safe is an ordinary LUKS2 image: any Linux with `cryptsetup` opens it with its password |
| Cipher | AES-256-XTS (`aes-xts-plain64`, 512-bit key), done by the kernel (`dm-crypt`) |
| Password to key | Argon2id, in a LUKS2 key slot |
| Ways to open | Password, FIDO2 security key (YubiKey 5C NFC and others), recovery key. Each is its own slot, as in Passwords |
| Who reads the header and the password | `lord-vault`, already sandboxed. **Root never parses the header and never sees a password** |
| What root does | Attaches the encrypted part of the file (not its header) to a loop device, sets up `dm-crypt` with a finished key, mounts; and the reverse. The exact calls are in section 16.12 |
| Inside | ext4, checked (`e2fsck`) in the existing tool sandbox before every mount |
| Where it appears | `/media/<user>/<name>`, so Files' sidebar and the desktop show it as one more disk, with a lock |
| New libraries | None for A and B. C installs Debian's `cryptsetup-initramfs` in the new system |

## 2. How macOS does it, and what changes here

In macOS, Disk Utility makes an *encrypted disk image*. Opening it asks for the password and offers to keep it in the
keychain; it mounts like a disk; ejecting closes it. A *sparse* image takes only the space it uses, and a *sparse
bundle* splits it in many small files so that backups copy only what changed.

| macOS | LordOS |
|---|---|
| Made in Disk Utility | Made in Files (**New → Safe…**) or in Disks |
| `.dmg`, `.sparseimage`, opened by macOS | `.safe`, a LUKS2 image opened by any Linux |
| Password, or kept in the keychain | Password, security key or recovery key; keeping it in Passwords is a choice, off at first |
| Stays open until ejected | The same, and it also closes on sleep and at sign-out, and after a time if wanted |
| Sparse bundle for backups | Later (section 9): the first version is one file |

## 3. The name

Passwords already calls its own file "the vault" ("la bóveda" in Spanish), in dozens of texts. Two different things
with one name would confuse people, and this one ends up in both apps. Decided on 2026-12-23: **Caja fuerte** in Spanish,
so **Safe** in English and **Cofre** in Portuguese.

## 4. What the person sees

### 4.1 Making one

```
┌ New safe ────────────────────────────────────────────────────────────┐
│ Name            [ Papers                ]                            │
│ Where           ~/Documents                          [ Change… ]     │
│ Up to           [ 20 GB (suggested) ▾ ]   187 GB free here           │
│                 The most it will ever hold. The file starts small    │
│                 and takes only what you put in, up to 20 GB.         │
│                                                                      │
│ Open it with                                                         │
│   [x] Password        [ ••••••••••••• ]  [ ••••••••••••• ]  Strong   │
│   [ ] Security key    Plug it in and touch it                        │
│                                                                      │
│ [ ] Also keep the password in Passwords                              │
│                                             [ Cancel ]  [ Create ]   │
└──────────────────────────────────────────────────────────────────────┘
```

Then, always, the **recovery key**, with Print and Save, and one word of it to type back. LordOS keeps no copy: without
the password, the security key and the recovery key, nobody opens the safe, us included. The sheet says so.

### 4.2 Opening and closing

- **Opening** `Papers.safe` in Files, or its row in the sidebar, asks for the password or says "Touch your key". Then it
  is a disk like the others, with an open lock.
- **⏏** closes it: everything is written, it is unmounted and the key is wiped from the kernel. Opening it again asks
  again, always. A program that keeps its own private view of the disks can hold the safe after it is unmounted
  (section 16.2): LordOS checks that the key is really gone and says so if it isn't.
- **Something is using it:** "Writer has Contract.odt open", with Try again. It is never forced closed by hand, so
  nothing is lost.
- Closed safes that were opened from this computer stay in the sidebar with a closed lock. That list has only paths and
  can be cleared.

### 4.3 When it closes by itself

| When | At first |
|---|---|
| Sign out, turn off | always |
| Sleep | on |
| Lock the screen | off, a choice per safe |
| Not used for 5, 15 or 60 minutes | off, a choice per safe |
| Its disk pulled out | always, whatever the choices (18.10) |

If a file is open at one of these moments, the safe stays open and the person is told. For sleep this matters: the key
is then in memory while the computer sleeps, and the notice says it. Signing out is different: "always" can't be kept
with an ordinary unmount if a program still has a file open, so then it is closed for certain (17.3): what was written is there,
and that program gets errors from then on.

### 4.4 With Passwords

- "Also keep the password in Passwords" saves an item of a new type, **Safe**. From then on, opening the safe offers
  **Open with Passwords**; if Passwords is locked, it asks for *its* password or key first. It never opens by itself.
- Off at first, because then whoever opens Passwords opens the safe too.
- The password goes from `lord-vault` to `lord-vault`: it never crosses JavaScript.
- With the vault as a `.kdbx` it is the same, and the item goes with it when it is converted, moved or taken back. The vault itself can't be
  put in an open safe (docs/PASSWORDS-KDBX.md 6.2).

### 4.4b How much is used

A safe says what it takes and its maximum apart, never its maximum as if it were its size (`sdk/safespace.jsx`, `spaceFrom` in `sdk/safemodel.js`):

| Where | Closed | Open |
|---|---|---|
| Files' list, sorting and groups | what the file takes: "7.1 GB" | the same |
| Get Info, Quick Look, the status bar with it selected | "7.1 GB of up to 100 GB" | the same |
| Bar with its percentage: Passwords → Safes, Get Info | what the file takes, of its maximum | used, of what its own disk inside holds |
| Files' sidebar, and the status bar while inside | - | a thin bar under its row; "6.9 GB used of 98 GB" |

- **Closed, nothing about the inside is made up:** the number is the blocks the file takes (`disk` in `lord.fs`). On a disk that can't keep holes the file takes its whole maximum, so there is no bar.
- **It warns** with ⚠ and words, not only a colour, when an open safe is nearly full, and when the disk below has less room than the safe may still take.
- It is measured without holding the desktop, every 10 s while the safe is open. A disk that doesn't answer leaves the last number.
- Passwords runs isolated: with each row it gets three numbers (used, maximum, free) and nothing else from inside.

### 4.4c Make It Smaller

*Built, and turned off until the power cuts of 18.10 are done.* In the menu of a closed safe: "Make It Smaller…". It says how long its file is and how much it takes, asks for one of its ways, and makes **a new safe beside it**, "Papers (smaller)", with the same password, keys and recovery key
and everything that was inside, as long as that is. It shows how far it is while it copies and while it compares every file. The old one isn't touched; the last sheet says so, and that deleting it is for the person to do. Cancel, a sleep or a
sign-out stops it at any moment and nothing of the new one is left. It is the person's only: no app, no AI agent, and not in Passwords' list. A safe of a fixed size, from before section 18, becomes one that grows this way.

### 4.5 The screens, as written (since 0.8.10.5)

They need `lord.safe` (section 17), which a session has when its lord-server has `lord-vault` and its root helper. Without it
none of it shows.

| Piece | Where |
|---|---|
| The rules: names, places, sizes, states, the sidebar's list, 4.3, ways to open, errors | `sdk/safemodel.js` (`tests/safe_model_test.mjs`) |
| **The native calls**: names, arguments, answers, error codes | `sdk/safenative.js` (`sdk/safe.js` asks and keeps what is open) |
| The sheets | `sdk/safesheets.jsx`; Files draws them over its window |
| How it opens, when it closes, its file and its copies | the window *Safe Settings*, `apps/safe-settings` ([SAFE-SETTINGS.md](SAFE-SETTINGS.md)): from the menu of a safe, the **i** in Files' status bar and Passwords |
| Passwords → Safes | `apps/passwords/Safes.jsx`: it lists and asks; the **desktop** draws the sheet (`SafePrompt`) |
| The two tests' stand-in, which encrypts nothing | `server/tests/safes_scene/standin.js`; no build has it |
| Checks and pictures | `tests/safes_files_scene.mjs`; `tests/app_scene_headless.sh safes_scene` |

What was decided while writing them:

- **Passwords, PINs and a typed recovery key only go in secret fields**, with no ordinary field to fall back to. So they can't be
  typed from a remote desktop or with the on-screen keyboard: the sheet says so. A plugged-in security key still works.
- **Changing how a safe opens asks for one of the ways that stay**, because the key of an open safe is only in the kernel.
- **"The last way can't be removed" doesn't count the recovery key.** That one is replaced, never removed.
- **Cloud folders are refused**, as section 6.2 says. Section 9's "Files says so when a safe is made in a cloud folder"
  is that refusal; a file moved there later is not covered yet.
- **Closing with something in use** names the program and the file on the sheet. The notice after a sleep or a lock names
  only the program, because it can be read on the lock screen.
- **Two calls cross the broker**, for Passwords only: the list (name, folder, state and the three numbers of 4.4b) and "show this sheet". No password,
  recovery key or security key goes through the app.
- A theme that draws its own Files sidebar (Luna) shows no safes in it, as it shows no other disk; the file's menu has it all.

## 5. Security keys (YubiKey 5C NFC)

LordOS has its own FIDO2 client (`server/src/vault/ctap2.c`), used today to unlock Passwords. It uses `hmac-secret`: the
key returns 32 bytes only it can compute, after a touch. That is what opens a slot of the safe. The YubiKey 5 series
has it.

- **Plugged in over USB-C.** Its NFC side needs an NFC reader and is not part of this design.
- **Its PIN**, if it has one, goes in a secret field. The key itself blocks after too many wrong ones.
- **What is saved in the header** is systemd's public `systemd-fido2` LUKS2 token (credential, salt, relying party, PIN
  and touch flags), so another Linux with systemd can use the same key on the same safe. Tried in stage 0 with our
  software authenticator: Debian's systemd opens a slot made by LordOS's FIDO2 client (section 16.8).
- **Losing the key must not lose the safe.** A safe always has the recovery key, and the sheet suggests a second
  security key. The last way to open can't be removed.
- **Password and key together** (both needed): later. LUKS2 slots are "any of them", so it needs its own slot type, and
  other systems would not open it.

Physical keys have been tested with our software authenticator only. **A real YubiKey is a gate of part A.**

## 6. How it works

```
 Files / Disks (shell)          lord-server                        lord-vault (sandboxed, no root)
   secret field  ───────────▶  hands the text over in C  ───────▶  reads the LUKS2 header (fd of the file)
   "touch your key"            opens /dev/hidrawN, passes it ────▶  Argon2id or hmac-secret → opens a slot
                               makes a pipe it never reads                    │ the 64-byte volume key
                                        │                                     ▼
                                        └────────────────────▶  root helper (admin.c, safe-open)
                                                                  opens the file as the user (setfsuid)
                                                                  loop device (from the data offset) → dm-crypt
                                                                  → e2fsck (sandbox) → mount
```

1. `lord-server` opens the file with the user's own permissions and passes the descriptor.
2. `lord-vault` checks the header, opens a slot, checks the volume key against the header's digest, and answers the two
   numbers root needs (where the data starts, how long it is). The key goes into a pipe to the root helper.
3. The helper checks the numbers against the real file, builds **one fixed table** (`crypt aes-xts-plain64`), and mounts
   with `nosuid,nodev,errors=remount-ro` in a folder only the user can enter. The loop device starts **at the data
   offset**, so the header is never on a block device: otherwise udev, which is root, reads it with `blkid`
   (section 16.1). The key reaches `dm-crypt` through the helper's own kernel keyring, not in the table's text.
4. Before the key goes in, the helper asks the kernel to remove the mapping by itself at its last close, and the loop
   device is set to free itself. If the helper dies at any later step before the mount, nothing is left behind
   (section 16.2).
5. Closing: `fstrim`, unmount, check that the mapping is gone (the kernel wipes the key and frees the loop device).

### 6.1 Why our own LUKS2 reader and not `cryptsetup`

| | Debian's `cryptsetup` as root | Our reader in `lord-vault` |
|---|---|---|
| Who parses a file someone sent you | a root process | a sandbox with no network, no exec and no files |
| Who sees the password | that root process | the process that already keeps every password |
| Reads any LUKS disk | yes, LUKS1 and every cipher | only the profile of section 1 |
| New code of ours | little | the header, its JSON, one more AES mode and the key-splitting step |
| New packages | `cryptsetup-bin` (0.5 MB to download) | none |

**Recommendation: ours for safes and drives made by LordOS.** `lord-vault` already has Argon2id, SHA-256, AES, JSON and the
FIDO2 client. The risk is a mistake in the format, so the tests cross both ways with Debian's `cryptsetup`: it opens
ours and we open its. Drives made elsewhere with other settings are a later question (section 8), and until then Disks
says "Encrypted with settings LordOS can't open yet" instead of failing.

Part C uses Debian's `cryptsetup` at start, because that is what Debian's boot knows how to run.

### 6.2 Limits on a hostile file

- Header: two copies of at most 4 MiB each (the format's own limit), checksums checked, JSON depth and counts bounded, one data segment only.
- Argon2id: at most 1 GiB per slot, 12 passes over it, and 40 GiB-passes for all the slots tried in one opening; PBKDF2,
  20 million iterations per slot and 40 million in all. `lord-vault` passes a lower memory limit, 512 MiB (`SAFE_ARGON_KIB`).
- The safe's id in the header is text of the file's: only the form every tool writes (8-4-4-4-12 hexadecimal digits) is taken, by
  the library and again by lord-server.
- The same file must never be open twice: two mappings over one ext4 destroy it. Root names the mapping after the file's
  device and inode, so the second one fails (section 16.11).
- The file must be a regular file of the user, on a local disk: not on a network share, a cloud mount or inside another
  safe.
- At most 8 open safes per user.
- Folder sharing over the network ([FOLDER-SHARING.md](FOLDER-SHARING.md) section 7) never shares an open
  safe, never keeps one from closing, and leaves out every `*.safe` file of a shared folder.

### 6.3 A risk that stays

The person who knows the password can put any bytes they like inside, and the kernel's ext4 code will read them. A USB
stick has the same risk today: any signed-in user can mount one. `e2fsck` first, `nosuid,nodev`, and ext4 only make it
smaller, not zero. The owner can also write to the file while it is open; Files doesn't move, rename or
trash an open safe's file, nor copy it (`fsops_set_in_use`), but nothing stops another program from writing to it.

**A damaged safe is worse, so it is never mounted.** One that `e2fsck -p` gave up is known to be corrupt, and it can be somebody else's: the kernel's ext4 driver, as root, isn't given it to read. Its files are copied out
instead, when the person asks for it after that answer (`lord.safe.rescue`):

- **Root** (`safe-open`'s word `rescue`) makes the mappings read-only and runs `debugfs`, with one fixed command, `rdump / <the new folder>`. Only for a safe that says it was given up, and in which `e2fsck -n` ends with exit code 4: it worked to
  the end and found errors. Any other code (it couldn't work, it was stopped, it died) opens nothing.
- **`debugfs` has none of root's powers** (`sandbox.h` `SandboxFsToolCfg.out_uid`): it runs as the person, in the group `disk` only, so that their own programs can't look into it; Landlock lets it read that mapping, and make files and folders in the
  new folder and nowhere else; no link, device or socket, no other program, no network. Changing permissions, owners or dates does nothing, because Landlock has no say in those and a damaged image can hold names like `../../x`: so **the files don't
  keep their dates**. It dies with root's helper.
- **It always ends:** no file larger than the whole safe, and in all no more than twice what the safe holds written and eight times read, 1 GB more each. Folders that go round in circles end there.
  A file that says it is larger than the whole safe ends it at once, and what comes after it doesn't come out: `debugfs` can't be told to go on with the next. ext4's own checksums catch a damaged size before that, so it takes an image made on purpose.
- **What comes out isn't encrypted,** and the screen says so, with how many files came out, how many things couldn't be read, and that some may be damaged without a sign, because ext4 has no checksum of what is in a file. The new folder is never inside a safe
  or a folder shared on the network; lord-server decides it with the folder as it really is, whatever link leads to it. In a Cloud or network folder, or when it can't be known whether it is shared (root tells it only to an administrator), only if
  the person says yes.
- **Cancel deletes what it had copied.** Any other end (a sleep, a sign-out, a full disk, the damage itself) keeps it. Each of those folders is written down before the first file is there (`safe/saferescue.c`, by its inode) and is told, at the next sign-in too,
  until the person deletes it or keeps it.

Tried on 2026-12-24 on ten damaged images, against mounting them read-only: where both work they give the same files, and three that the kernel refuses to mount still gave some of theirs. `debugfs` by itself did write outside the folder it was given. Test:
`tests/safe_rescue_e2e.sh`, with hostile images and with a program in `debugfs`'s place that tries everything (`tests/rescue_probe.c`).

### 6.3b A disk that fails while the ways to open change (since 0.8.10.5)

Adding a way, removing one and replacing the recovery key write the slot, then the two copies of the header, then zeros where a slot
was. Any of those writes can fail, and so can the wait for the disk (`fsync`). After an `fsync` that fails, Linux can go on showing the
new bytes while the disk has the old ones, and the next `fsync` says that all is well. So nothing is taken as done because it reads
back, and what failed is written again, not only waited for again.

**The rule `luks2.c` keeps:** while one of the two header copies is being written, the other one is good and on the disk. What a power cut
leaves of the sectors that were being written isn't known: the old bytes, the new ones, or a sector that can't be read. So a copy that may be the
only good one is never written, not even with the bytes it already has.

What is read may be only in the computer's memory: if `lord-vault` ended between a write and its `fsync`, or an `fsync` failed, the copy that
reads best may never have reached the disk, and the other one may be the only good one there. So before any change (`begin()`), also when the two
look equal, the disk itself is asked what it has in both places, after an `fsync`, with a read that goes past the computer's memory (`O_DIRECT`):

1. If both have the header, nothing is written.
2. A place that has something else is written, and waited for, only if the other place has a good header on the disk, or if this one is known to
   have none: nothing can be lost with it.
3. If neither can be said, because the disk doesn't give what it has, the answer is an error and nothing was written.

The descriptor is shared with `lord-server`, so its flags are put back as soon as that read ends. The sandbox didn't change.

**Where the disk can't be asked** (a file system without `O_DIRECT`), the copy that was read is written again with its own bytes and
waited for, and then the other one. A copy that was only in memory is then covered, and a cut that leaves old or new sectors. One case isn't: the other
copy is already bad, the power goes during that write, and the disk leaves a sector that is neither. Trusting the `fsync` instead would lose
the header after any earlier `fsync` that failed, with no such coincidence.

Then the change: the first copy is written while the second one is known to be on the disk, and the second one only after the first one's
`fsync` went well. A header copy that fails is written once more. If the first copy still can't be written, the old one is put back in its
place. **Once the first copy is on the disk the change is made**, with the second copy or without it. A new recovery key is always added
before the old one is removed.

**One change at a time.** Whoever opens a safe's file to change its header takes the lock of the file (`flock`, the one `cryptsetup` takes too) and
keeps it until the change ends; if another program has it for more than five seconds, nothing is changed and that is said. Making a slot's key takes a
second or more, so the header is also read again right before the slot is written, before each new header and before the places of slots
nobody uses are cleared: if it isn't the one that was read, nothing more is written (`in-use`). And a new slot is read once more after the
header names it, and before another one is removed because of it.

Opening a safe writes to its header only when the two copies differ, with the same steps. If that fails the safe opens all the same.
When only one of the two copies could be written, in a change or in opening (`one: true`), a notice that stays says that the disk is
failing and to copy the files out of the safe. After it, the copy that failed may read well until the computer restarts, so another
opening may say nothing.

| What the disk did | What opens the safe | What the person reads |
|---|---|---|
| It took the change | as asked | nothing more |
| It didn't take it, and the first header is the old one | the ways there were | nothing was changed |
| A way was removed, and its old area isn't cleared (`left: data`) | that way no longer | that, and that its old data couldn't be cleared. The next way that is removed clears it too |
| The new recovery key is in, and the old one couldn't be removed (`left: old`) | the new one, and perhaps the old one | the new key, and that the old one may still open it |
| Neither the new header nor the old one could be written (`unsure`) | every way that is no part of the change; the one that is, perhaps | that it isn't known, and to look at the list again after restarting. For a recovery key: the new key is shown, and both are to be kept, as the old one does open it |
| No answer from `lord-vault`: it ended, or ten minutes went by | the same | that it isn't known. A new recovery key can't be shown then: the old one may have gone, so another is to be made |

A word that nobody knows in `left` is taken for `unsure`, in `safe.c` and again in `sdk/safemodel.js` (`leftOf`): it never becomes a change
that went well. After any error the sheet reads the ways in the file again.

**A new recovery key isn't lost with its window.** If the sheet or the window closes while the key is being made, or before a part of it
was typed back, the desktop shows it (`oweRecovery`, `SafePrompt`), after what it is asking at that moment. A change of the desktop's style,
or a style that fails, ends that JavaScript with whatever is on screen: `lord-server` keeps the key, in locked memory only, until the person
has noted it (`cancel` of that same request; an AI agent's never counts as that), and tells it to the desktop that starts then. When another new key takes its
place and the old one is known to be gone, the earlier one is wiped and no longer shown. An answer that doesn't bring what it must, the
ways there are or the new key, is taken as not known.

**Signing out in the middle of a change.** `lord-server` waits up to five seconds for it to finish before it stops `lord-vault`. That only
makes it rarer: the rule above holds also if `lord-vault` is ended at any point.

**A new recovery key that nobody wrote down is told at the next start.** The key itself is never on the disk. Before the change starts,
`lord-server` marks the safe in `safes.json` (`unnoted`: where the file is, by the safe's id; nothing secret) and waits for the mark to be on the disk. It goes when
the person has noted the new key, or when nothing was changed. If the session ended first, or `lord-server` did, each start says that the
recovery key wasn't confirmed as written down, and to make another one; a safe whose file isn't there at that moment, or where another one is now, is told when it opens.

**What stays.** If the power goes, or the session ends, after the old recovery key was removed and before the new one was noted, the
person has neither: signing out with a key on screen still loses it, and the next start says so. A password or a security key still opens the safe, because the last one can't be removed, and with it another
recovery key can be made. The rule can't hold on a disk that says that something is written when it isn't, or on one that loses what it already
had. If another program changes the same file at the same moment, one of the two changes may be lost.

### 6.4 The format library

`server/src/vault/luks2.{c,h}` (since 0.8.10.5; only `lord-vault` links it) is the reader and writer of 6.1. It works on a
descriptor or on callbacks, and never on a path. Tests: `build/luks2-test` (vectors, damaged and unsupported headers, a
cut at every write; the process ended or the disk failing at each step and then a cut at each step of what comes next, with the blocks
reaching the disk in any order, over one model of a disk and of the memory in front of it), `tests/luks2_cryptsetup.sh` (both ways against `cryptsetup`), `build/luks2-sandbox-test` (under
`lord-vault`'s sandbox: no new system call) and `build/luks2-fuzz`.

Tried by hand on 2026-12-23 in a Debian 13 VM (cryptsetup 2.7.5, systemd 257): a file of ours, with 512 and with 4096-byte
sectors, mapped by `cryptsetup` and by a table made only from our answer, with the same data after changing its slots;
and a software FIDO2 key, with and without PIN, enrolled by systemd and opened by us, and the other way round. A real
YubiKey, without a PIN, was tried on 2026-12-28: `SAFES-YUBIKEY-TEST.md`, "Results".

What writing it showed:

- **One sector size.** With 4096-byte sectors the `dm-crypt` table needs `sector_size:4096`; with 512 it doesn't have it.
  LordOS makes and opens only 4096, so root still gets two numbers and builds one table; a file with 512-byte sectors is
  "unsupported" (section 16).
- **What systemd puts in a FIDO2 slot.** The slot's password is the *base64 text* of the 32 bytes, derived with
  PBKDF2-SHA512 and 1000 iterations (the secret is already strong), so SHA-512 is needed too. Our recovery slots do the
  same and carry systemd's `systemd-recovery` token.
- **The relying party.** systemd makes its credentials for `io.systemd.cryptsetup` and stores it in the token;
  `ctap2.c` has Passwords' own name fixed (`contrasenas.lordos`). It needs it as a parameter.
- **Memory.** `cryptsetup` uses up to 1 GiB of Argon2 by default, and `lord-vault`'s sandbox stops at 1024 MB (and
  slows down from 768). Until that is decided, such a slot from another Linux is "unsupported" there. Ours use at most
  256 MiB (`vf_calibrate`).
- **A broken slot looks like a wrong password.** LUKS2 has no checksum over the slot areas. Only an erased area (all
  zeros) can be told apart.
- **The recovery key on another Linux** is typed exactly as it was shown, capitals and dashes included. Only LordOS
  forgives lower case and spaces.
- **Removing a slot** rewrites the header first and clears the area after, so a cut never leaves the last way to open
  dead; what a cut leaves behind is cleared by the next removal. Clearing overwrites once: a copy-on-write disk, an SSD
  or a backup may keep the old bytes.
- **A header holds about 19 security keys** with short identifiers (its text has 12 KiB), or more passwords, up to 32.

## 7. What it protects, and what it doesn't

| Case | Protected |
|---|---|
| The computer, disk or stick is stolen while the safe is closed | yes |
| Someone copies the closed file (a backup, the cloud, a shared folder) | yes |
| A password or a security key that was lost or is known to somebody, after removing it | **only from someone who has no older copy of the file** (below) |
| Another user of this computer, safe open | yes, by permissions |
| An administrator, safe open | no |
| A malicious program running as you, safe open | **no**: it reads what you can read |
| Someone changes bytes of the closed file | they can damage it, not read it. Encryption here hides; it does not prove nothing was changed |

**Removing a way to open it is not a new lock.** Every way (password, security key, recovery key) wraps the same volume key, the one the
contents are encrypted with. Removing one wipes its slot in this file, and this file doesn't open with it any more. A copy from
before (a backup, the cloud's old versions, even only its first 16 MB) still has that slot: with it and the lost key or password one
gets the volume key, which also opens the file of today. `tests/safe_e2e.sh` does it. Replacing the recovery key is the same.
Only another volume key would end it, which means encrypting everything again; that isn't in this design. So the sheets that
remove a way or replace the recovery key say it: older copies still open with it, and after a loss the safe thing is a new safe and
moving everything there. The old safe and its copies are then to be deleted.

**Leaks outside the safe.** A safe is worth little if the desktop copies its contents elsewhere. Memory pushed out goes to
compressed memory (zram) on a normal LordOS; a disk swap that a person set up can hold what was read. While a safe is open, its
file's full path can be read by the computer's other users in `/sys` and the mount's name in `/proc` (section 16.1): the name of
a safe is not a secret. What was read from it can stay in freed memory until it is reused (section 16.11).

What LordOS writes, and what happens there with a file inside a safe. **One rule, and no list of names to keep right:** until a safe
is opened nothing changes; once one has been open in the session, closed since or not, a path is written only if it is known to
be outside. lord-server says so (`lord.safe.outside`): it is there now, on a disk of this computer, and no folder on the way, every
link followed, is on a safe's device. So a link, another mount, a folder that is gone after the safe closed or a link that was
deleted need no rule of their own: none of them is known to be outside. A list of the safes' folders was tried first, and
each way around it (a link, a bind mount, a full list, a name that was gone) needed one more entry.

**What it costs:** after a safe has been open, that session doesn't add to its settings a path it can't check: a disk that was
unplugged, a network or a cloud folder. What the file had already stays (`safeGate`). The next session is as usual.

`sdk/insafe.js` has the rule, `tests/safe_outside_test.mjs` fails when a new place writes to the disk, or makes a copy of a file, without being on its list, and
`tests/safe_marker_e2e.sh` looks for a marker in the whole home and the logs.

| Where | What it would say | With a safe |
|---|---|---|
| Settings (`settings.json`): recent folders, a folder's view and column widths, favourites, the Text Editor's recent files, the windows that come back at sign-in or after a change of style, desktop widgets, any other setting with a path | paths, names | **Left out** at the one place that writes the file (`settingsText`), whoever put it there. A window comes back without its file |
| Unsaved work carried over a change of style | text, paths | **Never on the disk**, for any file: lord-server's memory (`lord.themes.keepCarry`). A change of language keeps it in JavaScript's |
| Tags and comments | paths, a comment | Not kept for what is inside. A file that goes into a safe loses the ones it had, however it got there (`onFileMoved`) |
| The clipboard's history | copied text and pictures | What is copied **once a safe has been open in the session**, from any program, stays in memory and is not saved, after the safe closed too: a window can go on showing what it read. A snippet is saved: it is asked for |
| The words chosen in the Japanese input method (`~/.local/share/lordos/ime/learned`) | readings and words | What is chosen **once a safe has been open in the session** stays in memory and is not written |
| Search | names | No index on the disk; the one in memory and Recents look only in the home folder. What was picked (`spotlight.json`): the same rule |
| Player's library (`music.json`) | paths, titles | Only the Music and Videos folders are scanned; the same rule |
| Thumbnails (`~/.cache/lordos/thumbs`) | pictures | Not made for a file on a safe's device (`media_thumb`) |
| Logs (`/var/log/lordos`) | paths | Once a safe has been open in the session, a line is cut where it names something of the person's: in the home folder, but for LordOS's own folders in it, and in `/media`, `/mnt` and `/run/media` (`safehide.h`). A name without its folder can't be recognised, so no line of ours says one (the test looks). A Linux program's own log is written as it is |
| What is looked at or opened inside an archive | a file of it, whole | On the safe's own disk (`.lordos-archives`), by any link to it, and emptied when the safe opens again. lord-server decides on the folder by the one it opened, without following links (`safelist_seen_dir`): a safe made by somebody else can have a link of that name in it. Then, extract it first. For an archive outside, `~/.cache/lordos/archives`, emptied when each session starts (it never was until this version, safe or not). Once a safe has been open, one that isn't known to be outside, on a network folder, has to be extracted first |
| Printing | the document and its name, in CUPS's spool, root's, for a day | What is printed once a safe has been open in the session, and a recovery key always, is taken out of CUPS when it has been printed (`sdk/printforget.js`: a look every 10 seconds, then every 5 minutes; the jobs' numbers are in the settings, so the next session goes on). Until then CUPS has it, which only root reads |
| A recovery key that is printed | the key | The print dialog is the person's alone then (Hands never reaches it), its preview is in no capture and on no remote screen, its name says nothing, and it isn't offered as a PDF |
| PDF pages, a video's frame, Quick Look | pictures | In memory |
| Trash | the file | The safe's own `.Trash-<uid>` |
| Copies lent to Flatpak apps | the file | Only files under the home folder are lent, by their real path, so a link to one in a safe isn't: it is opened in place |
| Undo in Files, a window's title, notices | names | In memory. The notice about a safe that stayed open names the program, not the file |
| Hands' audit log | what an agent did, with the names of the controls it pressed, which can be files | **Written**: an agent can use an open safe as any program can (below), and its trail has to say what it did |
| Alma | what is asked of it | In memory; its models run here. What it remembers is what the person asked it to remember |
| A wallpaper, an avatar, an attachment, a note's picture, a file put in a machine's or Android's shared folder, a cloud folder (its upload cache too), a web app's upload, a backup, Save As, an export | a copy | **Made**: the person asked for that copy |
| Linux programs | their own recent lists, autosaves, thumbnails and logs | Not LordOS's to say: the Help page tells it |

**Agents.** Creating, opening, changing how it opens and the recovery key are the person's alone, like Passwords. Hands
can't do them. An agent that runs programs as the person can read an open safe, as in the table above.

So a safe with keys in it protects them while it is closed. While it is open, every program the person runs can use them:
it should be open only for as long as the work takes.

## 8. Part B: encrypted drives in Disks

- **Format → Encrypted** on a stick, a card or a non-system disk: the same sheet, the same ways to open. It erases the
  drive, with today's confirmation.
- Plugging it in shows it with a closed lock; opening asks as for a safe. Automatic opening doesn't exist in this version.
- Inside: ext4. **Windows and macOS can't open it**, and the sheet says so before erasing.
- Encrypting a drive **without erasing it** is left out: a power cut in the middle can lose everything.
- LUKS drives from other systems: the ones that use our profile open; the rest wait for a decision on `cryptsetup`
  inside the existing tool sandbox.

## 9. Backups, cloud and space

- **LordOS Backups, a closed safe:** copied as a file when it changed, and opening it is enough to change it. The copy takes **what the
  safe holds, not its full size** (holes are kept). On a backup disk with Btrfs or XFS, not encrypted, it takes only what changed. On ext4,
  the recommended one, a safe with 1 GB inside takes 1 GB more in each backup after it was opened. On an **encrypted** destination it takes its
  full size each time, 20 GB for a 20 GB safe, and so it does on exFAT and FAT32. [BACKUP-CHANGES.md](BACKUP-CHANGES.md) proposes how to
  store only what changed there too: it needs a new kind of file in the backups, so it isn't built.
- **LordOS Backups, an open one:** never copied, because a copy of a disk in use may be broken. One opened while it is being copied counts as
  open. It is known by its file's device and inode (17.3), never by its path. Its last copy goes on being part of each new backup, or deleting
  the old ones would lose it, and the page says it: "Papers: open, not copied since Tuesday 10:00", or that there is no copy yet. The next
  backup after it is closed copies it. The contents of an open safe (`/media/…`) are never in the backup.
- **Restoring a safe** gives the same file, with its holes. An open safe is never replaced, even when asked to: the restored one goes next to it.
- **Cloud:** each change uploads the whole file. Files says so when a safe is made in, or moved to, a cloud folder. A
  split format like macOS's sparse bundle solves it and is a later stage.
- **The disk under it is full:** the safe says it can hold 20 GB but the disk has 1. Writing then fails, and programs that
  don't `fsync` lose what they wrote without an error (section 16.5). It warns under 2 GB and stops writing while the free
  space is under **what the computer still has to write plus 512 MB** (`Dirty` + `Writeback` in `/proc/meminfo`), looked at
  every second or faster. A fixed 1 GB may not be enough on a computer with a lot of memory. Remounting read-only is
  refused while a file is open for writing; freezing works, and is what is done (17.4).
- **FAT32, exFAT and NTFS:** a file there can't have holes, so a safe of a fixed size takes all of it at once and never gives space back. One that grows (section 18) takes what its file is long.
  FAT32 takes at most 4 GB, and seconds per GB to make longer. ext4 and btrfs keep it sparse (section 16.7).
- **Giving space back** after deleting: on closing, with `fstrim`, under a second for a 2 GB safe. It shows on the outside
  how full the safe is, not what is in it.
- **An empty safe isn't tiny:** ext4's own tables. With `mkfs.ext4`'s defaults a 20 GB safe takes 439 MB with nothing in it;
  with `-i 65536 -J size=32`, 119 MB (section 16.9).

## 10. Part C: encrypt this computer

In the installer, on "Erase the disk": **Encrypt this disk**, off at first, with the password and the recovery key.

- Layout: `EFI`, a small unencrypted `/boot`, and one LUKS2 partition with the system. `/boot` stays outside because
  GRUB's own support for LUKS2 with Argon2id is not something to depend on.
- The password is asked by the start screen's field, which is drawn and has **never been tried with a real encrypted
  disk**.
- **The keyboard at that moment is the biggest risk.** With the wrong layout, a right password fails and the person is
  locked out. There is an open bug where the keyboard stays US after installing in Español (España): it has to be fixed
  first, the installer has to check the password against the layout, and the start screen has to show which one is in
  use.
- Erase only: not beside Windows, not in free space, not converting an installed system. To encrypt an existing
  LordOS: back up, install again, restore.
- The security key at start needs FIDO2 in Debian's start-up image. Checked again on 2026-12-28: `cryptsetup-initramfs`
  2:2.7.5-2 has nothing about FIDO2 or the TPM. The way in Debian 13 is `systemd-cryptsetup` inside a `dracut` image, in
  place of `initramfs-tools`. That changes how every computer starts, so it is a step of its own: after the password
  works, and tried first in a virtual machine with a kernel update and a start with no key plugged in. The password and
  the recovery key always stay as ways to open. `IMMUTABLE.md` needs dracut too: one decision for both.
- **The whole disk, or only the home?** The whole disk. Encrypting only the home leaves traces of its files outside: swap,
  logs, `/var`, the caches of services. A home of its own per person (`systemd-homed`) would also change how accounts,
  sign-in and Backups work, for less protection. Not planned.
- **What to tell people before they turn it on:** it protects a computer that is off, or a disk taken out of it. It doesn't
  protect an open session, nor from a program running in it. Whoever loses the password, the key and the recovery key
  loses everything on the disk, so the installer has to see the recovery key kept before it goes on.
- **Order of the work:** 1, the keyboard at the start screen; 2, that screen with a real encrypted disk; 3, the installer with
  password and recovery key, after S7 is approved; 4, speed on NVMe, a mechanical disk and a computer without AES
  instructions, with the result said in the installer; 5, the security key at start; 6, the TPM.
- Opening by the computer's TPM waits for Secure Boot, because without it the TPM protects much less.
- After the password at start, the sign-in screen stays, unless the person turns it off.
- Raspberry Pi: later. The Pi 4 has no AES instructions, and its speed has to be measured first.

## 11. Speed

Measured on 2026-12-23 on the maintainer's computer (Core i9-10900, one core, OpenSSL, 4 KiB blocks): AES-256-XTS at
**5.2 GB/s**. That is the cipher alone, not a disk through `dm-crypt`. It suggests a mechanical disk won't notice and an
NVMe disk will, a little, in very large copies and in many small reads. Computers without AES instructions will notice
much more. Section 16.4 has a safe against the same disk without it, in a virtual machine on a SATA SSD. NVMe, a
mechanical disk, USB and a computer without AES instructions are still to be measured on real hardware.

## 12. Approvals this needs

| | What | Part |
|---|---|---|
| S1 | Two root actions, `safe-open` and `safe-close`: a loop device over the user's file, one fixed `dm-crypt` table, mount and unmount | A |
| S2 | The volume key goes from `lord-vault` to the root helper by a pipe `lord-server` creates and doesn't read | A |
| S3 | `lord-vault` receives a descriptor of the safe's file and writes its LUKS2 header | A |
| S4 | `mkfs.ext4` joins the closed list of tools that run in the disk-tool sandbox, and that sandbox accepts our mapped device | A |
| S5 | The FIDO2 key for the desktop's own prompt (today only the Passwords app may ask) | A |
| S6 | Two more root actions to format and open an encrypted drive, with Disks' present rules (never the system disk; internal ones only for an administrator) | B |
| S7 | The installer writes a LUKS2 system partition, `/etc/crypttab`, and installs `cryptsetup-initramfs` | C |

## 13. Stages and gates

| Stage | Contents | It is done when |
|---|---|---|
| 0 | Trial in a test VM: opening by kernel calls only, the systemd token, speed, a cut in the middle of writing | **done on 2026-12-23**, section 16. Our own header reader against `cryptsetup` belongs to stage 1 |
| 1 | Safes with password and recovery key: create, open, close, Files | the format tests pass both ways, the header parser has been fuzzed, 20 power cuts lose nothing already saved, Claude Security is clean |
| 2 | Security keys, Passwords, closing by itself, the leaks of section 7 | a real YubiKey 5C NFC opens it; a scan of the home finds no name or picture from inside the safe |
| 3 | Encrypted drives in Disks | a stick made here opens on another Linux |
| 4 | Encrypt this computer | installs, starts, updates its kernel and starts again, on UEFI and BIOS, with es, en and pt keyboards, and on one real computer |

Each part ships by itself. Safes don't wait for the installer.

## 14. Decisions

Taken by the maintainer on 2026-12-23: the name (section 3); safes first, before drives and the installer; the file may be
kept in any folder of the person's; and a real YubiKey 5C NFC is available for the tests.

Still open, with what is built unless the maintainer says otherwise:

1. **Closing on screen lock:** off at first, because a locked screen often has work open.
2. **The recovery key:** always made.

The exceptions S1 to S5 of section 12 were approved by the maintainer on 2026-12-23, and with them that safes are linked
with the Passwords app (section 4.4): Passwords lists the safes and opens, closes and creates them, besides Files. S6 and
S7 are not approved.

## 15. Not in this design

Hidden safes, sharing one safe between people at the same time, opening `.dmg` or BitLocker disks, encrypting a file on
its own, NFC, and phones.

## 16. Stage 0 results

Run on 2026-12-23 in a throwaway virtual machine, deleted afterwards: Debian 13.7, kernel `6.12.121+deb13-amd64` (LordOS's),
4 virtual CPUs of a Xeon Silver 4108 (with AES instructions), 4 GB of memory, disks on a SATA SSD through a Proxmox thin
pool (`cache=none`). Tools: Debian's cryptsetup 2.7.5, e2fsprogs 1.47.2, fio 3.39, restic 0.18.0, systemd 257.13. The
opening and closing was done by a small trial program that makes the kernel calls itself; it is not in the repository.

**The design holds.** The table says what changed because of it.

| # | Question | Answer |
|---|---|---|
| 1 | Can root open it with a key and two numbers, without reading the header? | Yes, with ioctls only. The loop device must start at the data offset |
| 2 | Is the key gone after closing? | Yes, 0 copies in all the memory, unless something still holds the disk. File contents do stay in freed memory |
| 3 | Power cuts | 24 of 24 hard stops and 60 of 60 strict replays: nothing saved was lost, the check was clean |
| 4 | Speed | Sequential: the same. With direct I/O, random 4K at 84 to 104 %, single writes at 54 %. Without it, many reads at once fall to **10 %**. With `fsync`: 45 % |
| 5 | The disk under it is full | Writes are lost without an error. Stop at `Dirty` + `Writeback` + 512 MB |
| 6 | Does deleting give space back? | Yes, with `fstrim` at closing: 500 MB in 0.7 s |
| 7 | Other host file systems | All work. Only ext4 and btrfs stay sparse |
| 8 | systemd's security-key token | Works both with `systemd-cryptsetup` and `cryptsetup`, with the software authenticator |
| 9 | `mkfs.ext4` and `e2fsck` without root on `/dev/dm-N` | Works in today's sandbox. Our name check refuses `dm-0` |
| 10 | Incremental backup | restic stores 21 MB for a new 10 MB file. **LordOS Backups stores the whole safe** |

### 16.1 Opening with the key and two numbers

A 20 GB sparse file, `luksFormat --type luks2 --cipher aes-xts-plain64 --key-size 512 --pbkdf argon2id --sector-size 4096`:
16 MB on disk, data at 16777216, Argon2id with 1 GiB, 5 passes and 4 threads (`cryptsetup` measures the computer: another
one gets other numbers, and `lord-vault` has to allow 1 GiB). `cryptsetup` formatted it and put a file inside; the trial
program then opened it with the 64-byte key, `16777216` and `21458059264`, and read the file back. A container with
512-byte sectors opens too, but the sector size has to be right: with the wrong one ext4 isn't found. So there is a
**third number**, 512 or 4096. Our own safes are always 4096 and need only two.

```
0 41910272 crypt aes-xts-plain64 :64:logon:lordsafe:s1 0 7:0 0 2 allow_discards sector_size:4096
```

- **The key goes through the kernel keyring:** `add_key("logon", …)` into the helper's own process keyring, `DM_TABLE_LOAD`
  with `DM_SECURE_DATA_FLAG`, then `KEYCTL_UNLINK`. `/proc/keys` shows nothing afterwards.
- **What `dmsetup table` shows:** to root, the line above, and the same with `--showkeys`: the key's name, never the key. With
  the key as text in the table, `--showkeys` prints the whole key. A user gets "Permission denied" (`/dev/mapper/control`
  is `0600`), and also on `/dev/dm-0` (`root:disk 0660`).
- **Where the loop device starts matters.** With the loop over the whole file and the offset in the table, udev ran `blkid`
  as root over the LUKS2 header (`ID_FS_TYPE=crypto_LUKS` in its database). With `lo_offset` and `lo_sizelimit` set to the
  two numbers it only sees encrypted bytes and finds nothing. udev doesn't look inside the mapping either: without a
  udev cookie its rules skip it.
- **Other users can read names:** `/sys/block/loop0/loop/backing_file` has the file's full path, `/sys/block/dm-0/dm/name` the
  mapping's name, and `/proc/self/mountinfo` the folder. The mapping's name must therefore not carry the safe's.
- **Time:** 128 ms: 45 for the table, 73 for `e2fsck`, 10 for the mount. 242 ms the first time after starting, when the
  kernel loads `loop` and `dm-crypt` by itself. The password (Argon2id) is apart.

### 16.2 Closing, and dying half-way

Copies of the key were counted by reading all the memory through `/proc/kcore`. Open: one copy of each half (the cipher's
own). Closed: **0 and 0**. It was the same with the key handed over by a pipe, by a pipe overwritten afterwards, and by
a memory file.

The order that leaves nothing behind when the helper is killed:

| Killed after | Without a promise of removal | With it |
|---|---|---|
| 1 file opened, 2 loop attached (`LO_FLAGS_AUTOCLEAR`) | nothing left | nothing left |
| 3 mapping created, 4 placeholder table (`error`) | an empty mapping | an empty mapping, no key, no loop |
| 5 **removal promised** (`DM_DEV_REMOVE` + `DM_DEFERRED_REMOVE`, holding `/dev/dm-N`) | - | nothing left |
| 6 key in the keyring, 7 real table loaded, 8 resumed, 9 `e2fsck` | **mapping, loop and key stay** from 7 on | nothing left |
| 10 mounted, 11 done | the safe is open | the safe is open; the unmount alone cleans up |
| closing, after the unmount | **mapping, loop and key stay** | nothing left |

The placeholder is needed because `/dev/dm-N` doesn't exist until the mapping has a table, and the promise needs
somebody holding the device (without that, the removal is immediate). An empty mapping left by 3 or 4 has to be removed
at the next opening.

| Closing when | What happens |
|---|---|
| Nothing uses it | unmount 15 to 120 ms; the mapping is gone at once; the loop device a moment later |
| A file is open | `EBUSY`, nothing changes, the safe stays open and whole |
| A file is open, lazy unmount (`MNT_DETACH`) | it disappears from the folders, but **the key stays in memory** until that program ends |
| A program has a private mount namespace (`unshare -m --propagation private`) | the unmount says **OK, but the mapping and the key stay** until it ends. With `slave`, the usual one, it closes well |
| Signing out | nothing closes by itself (`KillUserProcesses=no`): mapping and mount stay after the session ended |

- So `safe-close` must ask the kernel (`DM_DEV_STATUS` until `ENXIO`) before saying "closed".
- **Closing for certain with a file open** (sign-out): `syncfs`, swap the table for `error`, resume, lazy unmount. 100 ms, 0
  copies of the key, what had been written is there at the next opening, and the program gets "Input/output error". This
  is not in S1.
- **Sleep with a file open:** suspending the mapping and wiping the key (`key wipe`) leaves 0 copies, and the program goes on
  when the key comes back. But with a program writing, going to sleep hung for more than 60 s (`pm_test`, freezer level);
  without the wipe it took 5 s, which is the test's own wait. So section 4.3 stays: the safe stays open and the person is
  told.

### 16.3 Power cuts

- **Hard stops:** 24 times `qm stop` at a random moment, 4 to 14 s into writing files of 1 KB to 1.5 MB, with a second writer
  that never calls `fsync`; half with direct I/O. The list of what had been `fsync`ed was kept on another computer: 6,050
  files, of which 5,697 had not been deleted by the test itself. **All 5,697 were there with the right contents.**
  `e2fsck -p` replayed the journal every time and `e2fsck -fn` was then clean, 24 of 24. Of the files never `fsync`ed, all
  were lost, so the stops really cut. `qm stop` loses the machine's memory, not what the disk had already accepted.
- **Strict replay:** so the second trial recorded every write under the host file system with `dm-log-writes` and rebuilt the
  disk with only what had been flushed before each `fsync` returned. 60 cuts, 30 with direct I/O: 60 of 60 good.
- The host was ext4. exFAT, FAT32, NTFS and btrfs were not cut.

### 16.4 Speed

fio, a file of 6 GB, `direct=1`, 8 s each, median of 3 runs, on the same disk with and without the safe. **It is a virtual
machine on a shared SATA SSD:** the runs vary up to 20 % and some much more, and the SSD, not the cipher, is the limit
(`cryptsetup benchmark`: 1.35 GB/s to encrypt, 1.43 GB/s to decrypt).

| | Seq. read | Seq. write | Read 4K, 1 | Read 4K, 32 | Write 4K, 1 | Write 4K, 32 | Write 4K + `fsync` |
|---|---|---|---|---|---|---|---|
| No safe | 528 MB/s | 399 MB/s | 5,134 | 59,196 | 10,173 | 56,620 | 174 |
| Sector 4096, loop with direct I/O | 528 | 451 | 4,607 | 49,527 | 5,447 | 58,927 | 75 |
| Sector 4096, loop without | 511 | 412 | 4,028 | **5,651** | 10,173 | 44,165 | 78 |
| Sector 512, loop with direct I/O | 531 | 427 | 4,163 | 55,370 | 5,136 | 49,490 | 78 |
| Sector 512, loop without | 510 | 373 | 3,784 | **4,964** | 9,023 | 41,524 | 78 |
| 4096, direct I/O, no crypt queues | 529 | 422 | 4,627 | 53,877 | 6,448 | 52,337 | 80 |

(4K columns: operations per second.)

- **Direct I/O on the loop device, always.** Without it many reads at once drop to a tenth, and everything is cached twice.
  Without it single writes look faster only because they stop in the host's memory. All five host file systems took it.
- **4096-byte sectors.** Within the noise of 512 here, and it is what `cryptsetup` chose by itself for this file.
- **`fsync` costs double** (two journals, one inside the other): programs that save often, such as databases, will notice.
- Leaving out `dm-crypt`'s queues (`no_read_workqueue`) gave nothing clear: not used. To be measured again on NVMe.

### 16.5 The disk under it is full

A safe of 8 GB on a disk with 3.8 GB free, writing files of 100 MB:

- Writing went on without errors past the end of the disk: `write` accepted about 4.6 GB in 3.8. Only `fsync` said "No
  space left on device". Then every read and write inside gave "Input/output error", with the mount still shown as `rw`.
- After making room and opening it again, `e2fsck -p` repaired it (exit code 1) and all 8 files `fsync`ed before were whole.
  What had not been `fsync`ed is lost, and the program was never told.
- **Remounting read-only fails** (`EBUSY`) while a file is open for writing. `FIFREEZE` works: writers wait, and go on when
  there is room.

What is left when a watcher freezes the safe while a program writes at full speed:

| Rule | Looked at every | Left at the end |
|---|---|---|
| under 64 or 128 MB | 0.1 s | **0: too late, errors** |
| under 256 MB | 0.1 s | 7 MB |
| under 512 MB | 0.1 s | 281 MB |
| under 1 GB | 0.1 s | 686 MB |
| under `Dirty` + `Writeback` + 256 MB | 0.1 to 1 s | 112 to 505 MB (6 runs) |
| **under `Dirty` + `Writeback` + 512 MB** | 0.1 to 1 s | **285 to 735 MB (6 runs)** |

Between 200 and 300 MB still arrived after the fixed limits were reached: data already in memory. The kernel allows up to
20 % of the available memory for that (`vm.dirty_ratio`), several GB on a computer with 32 GB, so a fixed limit doesn't
scale; that part is reasoned, not measured. A file with all its space reserved (`fallocate`, 3 GB) took 2.5 GB with the
host at 0 bytes free and no error: on ext4 "take all the space now" is a safe choice to offer.

### 16.6 Giving space back

With 1.5 GB inside, deleting 500 MB and `fstrim` before the unmount: the file went from 1,576 to 1,076 MB in 0.7 s. It needs
`allow_discards` in the table and `CAP_SYS_ADMIN` for the `FITRIM` call.

### 16.7 Host file systems

A 3 GB safe, 600 MB written, closed, opened and compared, with and without direct I/O: right on all of them.

| | New 3 GB file | On disk at the start | After `fstrim` | Note |
|---|---|---|---|---|
| ext4 | 12 ms | 0 | shrinks (679 → 81 MB) | |
| btrfs | 18 ms | 0 | shrinks (679 → 79 MB) | |
| exFAT | 63 ms | 3 GB | "not supported" | |
| NTFS (`ntfs3`) | 0.2 s | 3 GB | says yes, doesn't shrink | mounted without its `sparse` option |
| FAT32 | **8.3 s** | 3 GB | says yes, doesn't shrink | 5 GB: "File too large" |

### 16.8 Security keys

With the repository's software authenticator (`tests/fido-soft`), **not with a real key**:

- LordOS's own client (`ctap2.c`) made the credential and the secret, with its own relying party (`contrasenas.lordos`). The
  secret went into a slot and the token was imported. `systemd-cryptsetup attach … fido2-device=auto` and `cryptsetup open
  --token-only` opened it. With a PIN, `systemd-cryptsetup` opened it too (the software authenticator gives the same secret with and
  without PIN; real CTAP 2.1 keys don't, so the PIN flag has to say how the slot was made).
- `systemd-cryptenroll` made its own token on the same authenticator, without PIN. With PIN it was not completed.

```
{"type":"systemd-fido2","keyslots":["1"],"fido2-credential":"<base64>","fido2-salt":"<base64, 32 bytes>",
 "fido2-rp":"contrasenas.lordos","fido2-clientPin-required":false,"fido2-up-required":true,"fido2-uv-required":false}
```

- The slot's password is **the base64 text** of the 32 bytes the key returns, not the bytes.
- systemd's own slots use PBKDF2-SHA512 with 1,000 rounds and SHA-512 in the key splitting. To open a slot another Linux added, our
  reader needs those, and our client must take the relying party from the token (today it is a constant).

### 16.9 File-system tools without root

The real sandbox (`fstool.c` and `sandbox.c`, in a test build): `mkfs.ext4 -q -F -m 0` on `/dev/dm-0` in 1.1 s; `e2fsck -p -f` and,
on a damaged one, `-y`; and the sandbox's own probe with 0 bad. uid 65534, group `disk`, no capabilities. Nothing in the
sandbox had to change. What has to: `disk_valid_name` refuses the hyphen of `dm-0`, so today the tools don't start on it,
and `mkfs.ext4` isn't in the list.

- `-E root_owner=<uid>:<gid>` makes the top folder the person's, with no `chown` by root.
- Size of an empty 20 GB safe, 40 s after its first mount: 439 MB by default, 215 MB with `-i 65536`, **119 MB with `-i 65536 -J
  size=32`**. The kernel fills ext4's tables in the background, and encrypted zeros take space.

### 16.10 Backups

restic on the closed file, 2 GB with 1.5 GB inside:

| Change inside | Stored |
|---|---|
| none, not opened | 0 |
| opened and closed | 0.8 MB |
| one new file of 10 MB | 20.8 MB |
| 10 MB rewritten in one file | 16.7 MB |
| 10 MB in 100 places | 243 MB |
| 10 MB in 2,560 places of 4 KB | 1,366 MB |

**LordOS Backups doesn't work like restic:** it links unchanged files and copies changed ones whole. Measured with its own engine, a file of
2 GB with 50 MB in it (this is where stage 0 had only read the code):

| | Before | Now |
|---|---|---|
| First copy, ext4 | 2,048 MB, 1.9 s | 50 MB, 0.1 s |
| 4 KB changed inside: one more copy | 2,048 MB | 50 MB; Btrfs and XFS: 4 KB |
| Restored | 2,048 MB | 50 MB |
| Encrypted destination | 2,048 MB | 2,048 MB; restored, 50 MB |

And a real safe of 2 GB that held 566 MB, after 10 MB more were written inside: 573 MB on ext4, 10 MB on Btrfs, 11 MB on XFS, 2,048 MB on exFAT.

**Power cuts** (`tests/backup_powercut.sh`, a virtual machine stopped with no warning, ext4 on both sides, no write cache): 10 in the middle of a
backup and 10 in the middle of a restore. Every backup in the list was whole, the next one went on from what was left, and no restored file looked
finished without being so. The same with the engine's `fsync` taken out: in one of 8, a restored safe had its size and its date and not its data,
and the next restore took it for done.

### 16.11 Other things found

- **The same file opened twice** under two names mounts twice, which destroys the ext4. With the mapping named after the
  file's device and inode, the second `DM_DEV_CREATE` gives `EBUSY`: no race, no lock file.
- **The owner cuts the file short while it is open:** no crash; the missing part reads as garbage. Their own loss.
- **After closing, file contents stay in freed memory:** of 10 MB written, more than nine tenths were still there. The key is
  not. Debian's kernel clears memory when it is handed out again, not when it is freed (`init_on_free=1` would).

### 16.12 The root operations, and S1

`safe-open`, in this order. The trial ran as full root. By
what the calls ask for, it needs `CAP_SYS_ADMIN`, and `CAP_SETUID`/`CAP_SETGID` for step 1 and the tool sandbox.

1. With `setfsuid`/`setfsgid` of the caller: `open(O_RDWR|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC)`. `fstat`: a regular file,
   theirs. `fstatfs`: a local file system, and not one of our own mappings (not part of the trial program). Offset and size: multiples of 4096, inside the file.
2. `LOOP_CTL_GET_FREE` and `LOOP_CONFIGURE` with `lo_offset`, `lo_sizelimit`, `LO_FLAGS_AUTOCLEAR | LO_FLAGS_DIRECT_IO`.
3. `DM_DEV_CREATE`, named by the file's device and inode; the uid goes in the UUID, so that `safe-close` knows whose it is.
4. `DM_TABLE_LOAD` with the `error` placeholder; open `/dev/dm-N`; `DM_DEV_REMOVE` with `DM_DEFERRED_REMOVE`.
5. Read 64 bytes from the pipe. `add_key` (`logon`, process keyring), `DM_TABLE_LOAD` with the fixed table, `KEYCTL_UNLINK`, wipe.
6. `DM_DEV_SUSPEND` without the suspend flag (resume).
7. In the tool sandbox: `mkfs.ext4` (a new safe only), then `e2fsck -p -f`. Exit codes 0 and 1 go on; others don't mount.
8. `mkdir` and `mount("ext4", MS_NOSUID|MS_NODEV, "errors=remount-ro")` under `/media/<user>`.

`safe-close`: find the mapping by its UUID and the caller's uid; `FITRIM`; `umount2(UMOUNT_NOFOLLOW)`; `DM_DEV_STATUS` until `ENXIO`,
and say so if it doesn't come; `rmdir`. Never `MNT_DETACH` or `MNT_FORCE` (after a sign-out, `lord-sessiond` may: 17.3).

Beyond the first approval in `AGENTS.md` (S1 to S5), these were asked for apart. **The maintainer approved the five on 2026-12-23**
(`AGENTS.md`, "Safes: five more steps", with their limits); 17.2 to 17.4 say how they are built:

| | What | Why |
|---|---|---|
| a | `FITRIM` in `safe-close`, and `allow_discards` in the fixed table | S1 names neither. Without them a safe never shrinks. It shows on the outside which parts are unused |
| b | The `error` placeholder before the one table | S1 says one table. It holds no data and no key; without it a crash can leave the key in the kernel |
| c | Closing for certain at sign-out with a file open (16.2) | "Undoes what `safe-open` made" doesn't cover swapping the table. Without it, "always" in 4.3 isn't true |
| d | Something root to close it if `lord-server` itself has died | nothing closes it otherwise |
| e | Freezing and unfreezing when the host disk fills (`FIFREEZE`, `FITHAW`) | not in S1. Without it only a warning is possible, or a safe with all its space reserved |

Inside what is approved, but worth knowing: the `logon` key in the helper's own keyring; direct I/O; `sector_size:4096`; the
fixed arguments of `mkfs.ext4` (`root_owner`, `-i`, `-J`); and `disk_valid_name` accepting only the `dm-N` that `safe-open` made.
Not needed: `cryptsetup` or `dmsetup`, another mount option, a udev rule, or loading modules by hand.

### 16.13 Not measured

A real security key; NVMe, mechanical and USB disks; a computer without AES instructions; arm64; power cuts on a host that
isn't ext4; real sleep on real hardware; memory limits of `lord-vault` for Argon2id at 1 GiB; and a safe made with one user id
opened by a person with another (ext4 keeps the numbers, so on another Linux the files may belong to someone else).

## 17. As built (since 0.8.10.5)

### 17.1 The pieces

| Piece | Where |
|---|---|
| A safe's requests: make, open, ways, add, remove, recovery key, repair | `server/src/vault/safevault.c`, inside `lord-vault`. Each on a thread of its own, one at a time |
| The root actions | `server/src/disk/safe_admin.c` opens, `safe_end.c` closes, `safe_room.c` freezes and thaws; names and checks shared in `safedm.h`; `fstool.c` runs `mkfs.ext4` and `e2fsck` |
| After the session | `lord-sessiond`: `server/src/remote/safesup.c`, which links `safe_end.c` and nothing that opens |
| The session's side | `server/src/safe/safe.c` (requests, when they close), `safelist.c` (what is open, from `/sys` and `/proc`), `safeconf.c` (`~/.config/lordos/safes.json`) |
| `lord.safe` | `server/src/ui/js_safe.c`, the desktop's own context only; the contract is `sdk/safenative.js` |
| Passwords' two calls | `BOP_SAFE`: `server/src/sec/brokersafe.c`, `server/src/ui/js_brokersafe.c` |

- **The key's way.** lord-server makes a pipe. Its writing end goes to `lord-vault` with the file's descriptor, its reading end to
  the root helper with the request (`admin_send_fd`, only for `safe-open`). lord-server never reads it. It holds the 64 bytes
  from when the password is right until root reads them, milliseconds.
- **What root is told:** `new` or `old`, the two numbers, the file's device and inode as `lord-vault` read it, and the path. The
  file it opens has to be that one, so a file swapped in between is refused.
- **`lord-vault` never gets a path.** With "Also keep the password in Passwords" it gets two texts to show in the item, the name
  and where the safe was; it finds the item again by the id in the safe's header, so a moved safe is still found.
- **No labels in the header.** What each way is called and when it was added are kept by lord-server on this computer
  (`safes.json`), so another computer shows them without a name.
- **Files' protected list** has `safes.json`: no app changes when a safe closes.

### 17.2 `safe-open` and `safe-close`

The order is that of 16.12. The key is read first, before anything is locked or made: 64 bytes and the end of the pipe, against one
deadline of 5 seconds. The lock is one file per person (`/run/lordos/safe-<uid>.lock`), waited for at most 10 seconds, so nothing
one person does holds another's safe.

| Killed after | What stays |
|---|---|
| 1 file, 2 loop device | nothing |
| 3 mapping created, 4 placeholder loaded | an empty mapping, without a key or a loop device. The next `safe-open` of that person removes it |
| 5 removal promised, 6 the cipher's table loaded, 7 resumed, 8 checked | nothing |
| 9 mounted | the safe is open; closing it cleans everything |
| closing, after the unmount | nothing |

**The placeholder** (approved, b) is a table with only dm's `error` target. It is there because the promise of removal needs the
device open, and the device needs a table. It is never put to work: the cipher's table replaces it while both are waiting, so there
is no moment in which a killed helper leaves the key in the kernel.

**Giving space back** (approved, a): the table has `allow_discards`, and closing first writes what is pending and asks for `FITRIM`, 1 GB at a
time from a piece chosen at random, for at most 1.5 seconds: the computer waits 4 to sleep, and a big safe is done over several
closings. Not while it is frozen (17.4), and on FAT32, exFAT and NTFS the disk can't.

Freed memory isn't cleared until it is used again (16.11). A copy of the key can be there for a while in two cases: the page of the
pipe it came through, and the helper's own memory if it is killed between reading the key and handing it to the kernel. Every
other way out wipes it.

Found with a real kernel:

- **An empty mapping isn't in `/sys`.** Leftovers have to be asked of the device mapper (`DM_LIST_DEVICES`).
- **`/dev/dm-N` belongs to root alone until udev gets to it**, and then the tools, which run as nobody in the `disk` group, can't
  open it: one opening in a few failed. The helper gives it Debian's own owner and mode itself.
- **A private view of the disks (16.2) doesn't hold a safe.** Removing the folder after the unmount takes the mount out of the other
  views too. A file open inside one does hold it, and then the person is told that it is in use, by which program, and later that it closed.

### 17.3 When it closes

- **Sign-out:** last of all, after the apps, the terminals and the desktop are gone, `lord-server` asks for a plain unmount, and once
  more a second later. **What is still in use then is `lord-sessiond`'s** (approved, c and d): the process that waited for that
  `lord-server` sees it end cleanly and closes that person's safes for certain. `syncfs`; the table replaced by `error`, which makes the
  kernel wipe the key and free the loop device; a lazy unmount. About a second. `lord-server` can't ask for this: no action does it,
  so ⏏, a lock and a sleep never can. Meanwhile that person's next session waits to start.
- **The program that still had a file open** keeps running, with "Input/output error" for what it hadn't read, and holds a mapping with
  no key until it ends. The safe opens again all the same: the new mapping's name gets a number (`+1` to `+9`).
- **Sleep:** the computer waits (logind's delay, at most 4 seconds) for the ones that are closing. Also when the session isn't the one
  on the screen.
- **Lock, and switching user:** for the safes that ask for it.
- **While one is opening:** what root doesn't have yet is stopped, a new safe or a change of its ways too; what root is already doing
  can't be stopped, so the safe is closed as soon as it is open if its choices say so. The sleep waits for both.
- **At any step, with any ending** (`adopt` and `settle` in `safe/safe.c`; every combination is tried by `build/safe-moments-test`). What is open is the kernel's own list, looked at when a
  request ends and at each moment, so a safe that root opened and whose answer was lost is taken in, shown, and closes like the others. A moment that comes while a request is opening
  one is owed to that safe, however the request ends; a lock and a sleep are each looked at by their own choice; and one that can't be asked to close yet is asked again.
- **Not used:** no reads and no writes on its disk, looked at every 30 seconds. A file that is open but not touched doesn't count as
  use: then it can't close, and the person is told once.
- **If lord-server dies**, that isn't a sign-out. `lord-sessiond` waits 15 seconds for the person to be in again: the new session finds
  its safes, lists them and closes them as its own. If nobody comes, a plain unmount, and again every 10 seconds while a program has a file
  open; never the certain way. If that process is killed too, `lord-sessiond` itself looks, and closes what has been open for a
  minute without a session.
- **Two sessions of one person** (the monitor and the remote desktop) are one `lord-server`. If there is another one alive when one ends,
  the safes are its own and nothing is closed. A text console or `ssh` of that person doesn't count as a session: signing out of the
  desktop closes the safe under them.
- **Who has a session is root's own record**, never something of the person's: the process that waits for a `lord-server` keeps a lock on
  `/run/lordos/session-<uid>` (root, 0600) from before it starts it, and the kernel lets go of it however that process ends. No
  socket is asked: a program of theirs could answer there, or never answer. Without that lock there is no session, and the safes close.
- **Something mounted over a safe's folder** (which is the person's, so a FUSE program of theirs can be there): root asks the kernel which
  mount it is before opening anything, so it never waits for that program. ⏏ says that the safe is in use and leaves both; a sign-out closes it all the same.
- **The user switcher** leaves the other session running behind: it locks, and only the safes that close on lock do.
- **One found open whose choices aren't known yet:** they are kept by the safe's id, which `lord-vault` reads from its header. A lock or
  a sleep that comes before the answer waits for it; if there is no answer, the safe is closed, whatever was chosen. It is asked
  again after 10 seconds, then twice as long each time up to 5 minutes, and from then on the person's choices count.
- **Which one is which:** an open safe is its file's device and inode, never its path. If the file is moved or replaced while it is open,
  what is at the old path is another safe, with its own choices: its id isn't taken for the open one's. The list then gives the path
  the kernel has for the open one, eject closes the file that is at the path or, if that one isn't open, the one that was there, and Files doesn't
  move or delete an open safe's file by any name.

### 17.4 The disk below fills

(Approved, e.) `lord-server` looks at the disk that holds each open safe's file, between once a second and once in 10 depending on how
far it is from full (`safe/safewait.c`). Under 2 GB it says so, once. Under `Dirty` + `Writeback` + 512 MB (16.5) it asks root for
`safe-freeze`: programs that write in the safe wait, and go on by themselves when there is 512 MB more than that. A notice stays on
the screen meanwhile.

**`safe-freeze` stays running: it is the safe's keeper.** It looks at the disk itself before freezing and until it thaws, whatever
`lord-server` said, and it freezes only a folder whose file system is on one of that person's own mappings, checked on the descriptor it
uses. While it runs it has a lock on `/run/lordos/safe-room-<mapping>`, and that file says that the safe is frozen.

| It thaws when | How |
|---|---|
| There is room | it looks four times a second |
| ⏏, a sign-out, a sleep | they ask its process to let go, and wait. **Never unmounted frozen**: the file system would stay in the kernel, with the key |
| `lord-server` or the root helper dies | the kernel sends it a signal (`PR_SET_PDEATHSIG`) |
| The desktop itself is waiting for the disk for a second | it was writing in that safe, and with the desktop stuck nobody could make room |
| It is killed itself | the lock goes and the mark stays: `lord-server` sees it end and asks for `safe-thaw`; so does whoever closes the safe; and `lord-sessiond` looks every 5 seconds |

- **lord-server doesn't write in a safe that waits**, from before it asks: `lord.fs` answers `fs.waiting`, and a save asked for by an
  isolated app is refused.
- **Sleep:** a program that waits for a frozen file system can't be put to sleep, and then the computer doesn't sleep. So it goes on
  first, isn't stopped again for 6 seconds, and is after the wake. In those seconds a program that writes at full speed could still fill
  the disk: the choice was between that and a laptop that stays awake in a bag.
- **At sign-out** they are let go before the programs are asked to end: one that waits couldn't.

### 17.5 What isn't written outside

Section 7 has the table: every place, and what it does.

### 17.6 Person-only

`safe.info`, `create`, `open`, `close`, `addWay`, `removeWay`, `newRecovery`, `setClosing` and Passwords' `ask` are refused to an
agent's input at every level, by name (`hands_native_guard`) and again in the native.

### 17.7 Tests

| Test | What |
|---|---|
| `build/safe-admin-test` | the root actions over a pretend kernel: the order, every call failing, killed at every step, the certain close, the keeper and its death, refusals |
| `build/safe-srv-test` | lord-server's side: hostile answers; the lock, sleep and sign-out in the middle of a request, or of a change; a recovery key told again until it is noted, or, if the session or the process ended first, a notice at each start until another one is; the disk below filling |
| `build/safe-moments-test` | the whole table: opening, making, a smaller copy, ⏏ or one an earlier session left open; at each of its steps; done, an error, an error with the safe open, in use, or in use until it ends; and a lock, a sleep, both, Cancel, ⏏, a time without use, a sign-out or lord-server killed. 6,824 cases |
| `build/safe-grow-test`, `build/safe-copy-test` | how much a safe grows and when, a full disk, impossible answers; everything Make It Smaller copies, and every difference it has to find |
| `tests/safe_grow_e2e.sh` | section 18 with a real kernel, on ext4, exFAT, FAT32, btrfs and XFS: as root, only in a throwaway virtual machine |
| `tests/safe_replay.py` | a power cut at every write (18.10): as root, only in a throwaway virtual machine |
| `tests/powercut/run.sh` | real power cuts (18.10) |
| `tests/powercut/lossy_stick.py` | a virtual stick that loses what it was not told to flush, to rehearse them |
| `build/safesup-test` | when `lord-sessiond` closes, with a clock and sessions of its own |
| `build/safe-vault-e2e` | the real `lord-vault`, in its sandbox, with the software security key |
| `build/failing/safe-vault-fail` | the same process on a disk that fails (6.3b): a build for the tests, whose writes and `fsync` fail where they are told, and whose reads past the memory give what that disk has. Each one fails, alone, in a row and all from there on, in adding, removing and replacing; then only what the disk has is opened with what the person was told; and opening with one bad copy. The disk that fails is the tests' own: no real one has been tried |
| `build/safe-list-test`, `build/brokersafe-test`, `tests/safe_native_test.mjs` | what is open and what is hidden in logs; Passwords' calls; the contract of `sdk/safenative.js` |
| `tests/safe_e2e.sh` | all of it with a real kernel. As root, **only in a throwaway virtual machine**: `make -C server build/safe-e2e` first |
| `build/backup-safes-test` | Backups: holes; a safe open before, opened during and at the very end of its copy; restoring over an open one; killed at every step |
| `tests/backup_safes_e2e.sh` | the same with real safes and Backups' own thread, on ext4, Btrfs, XFS and exFAT. As root, only in a throwaway virtual machine |
| `tests/backup_powercut.sh` | the machine cut off in the middle of backups and restores |
| `tests/safe_marker_e2e.sh` | a real session, with a control: a unique name and text used by the apps from an open safe, and looked for in the home, the logs, `/tmp` and `/run/user` |

### 17.8 What was tried

On 2026-12-23, in throwaway virtual machines (Debian 13, kernel `6.12.122+deb13-amd64`, 4 virtual CPUs, 3 GB), deleted afterwards:

- `tests/safe_e2e.sh`: 351 checks, 0 failed, with people who signed in and nobody else using safes there. The sessions themselves too, with a program of the person's in the place of
  their session's socket: signed out with a file open, closed in 3 s, and signed in again in a session of their own; `lord-sessiond` restarted, the session and the open
  safe still theirs; `lord-server` killed, still open for who was back in 3 seconds, and closed after 15 s for who wasn't. Somebody with no session: `lord-sessiond` closed their safe about 65 seconds after it was made (a minute after its first look), and left alone the one of a person with a session. Killed after each step, at closing and at each step of the certain close, the key counted in all the memory after
  each kind of close; all the refusals with root asked directly too (another person's file, a link, tmpfs, FUSE, NFS, a file inside another safe,
  wrong numbers, `/etc/passwd`, a block device), the ninth safe, `cryptsetup` both ways, safes on FAT32, exFAT, btrfs, xfs and NTFS, the ways to
  open, a removed password with a header from before, Passwords, the software security key with and without a PIN and plugged in late, closing by
  itself after 5 minutes, and a program of the person's, stopped, mounted over the safe's folder.
- **Signing out with a file open and the disk below full**, again and again (2026-12-29, a virtual machine; a program waiting to write each time). Two things there look like a
  fault and aren't one:
  - *The loop device can last a moment longer than the sign-out.* The kernel frees it by itself. With safes as LordOS makes them, 58 times (33 on ext4, 25 on btrfs): gone at
    once in all. With safes that grow (18), 30 times: at once in 25, and within 70 ms in 5, with the file still open; and 80 times with room on the disk, at once in 52 and within
    22 ms in 28. None was left. The script waits for it.
  - *The kernel logs I/O errors when the last program lets go of its file*: "Aborting journal", "lost sync page write", "I/O error while writing superblock". By then the key is
    gone and nothing under the mapping answers, and ext4 is closing its journal. Everything was saved before that: 8 of 8 files that were waiting for
    room at that moment were there afterwards, whole, and the safe opened again. **They aren't a loss of data.** What a program writes to that file after the sign-out isn't saved.
- **The disk below filling**, on ext4 and btrfs: with a program writing at full speed the safe waited with 344 to 500 MB left, and every byte was
  there once there was room. Its keeper killed, lord-server killed, all of them killed at once, the desktop's own thread writing in it (free after
  0.9 s), going to sleep, ⏏ and a sign-out while it waited.
- **40 power cuts** (`qm stop` at a random moment, 3 to 14 s into writing), 20 with the safe on ext4 and 20 on btrfs: 10,422 files that had been
  `fsync`ed, none missing or damaged; every safe opened, closed and opened again.
- **Real sessions**, with `lord-sessiond`, on the machine's screen with its keyboard and mouse: New Safe in Files, eject, a wrong password, the open
  safe's file dragged and moved, Passwords in its own process, the screen's lock. A sign-out with a program that had a file open and sat on the
  person's session socket without answering: closed in 4 s, no copy of the key, the login screen as always. `lord-server` killed: closed 15 s
  later; and with the person back in 4 s, still open and theirs. The user switcher: another person in and out, nothing changed. `lord-sessiond`
  restarted with a safe open: untouched, and closed at the sign-out. The notices of a full disk, and the sheet that removes a password.
- `tests/safe_marker_e2e.sh`: 32 of 32, archives and what comes from a machine too, and its control 31 of 31 on an ordinary disk: there the same steps leave the
  marks in the settings, the tags, the comments, the clipboard's history, the log and the archives' cache.
- `tests/backup_safes_e2e.sh`: 35 of 35.

The scripts and the suite are from the code as it is; the 40 power cuts, and what was done by hand on the screen, are from commit `0c2e30725` or before, and weren't repeated.

**Not tried:** a real security key with a PIN, nor a second one (one without a PIN was: `SAFES-YUBIKEY-TEST.md`, "Results"); a real sleep (only the signal's path, in `build/sleeplock-test` and `build/safe-srv-test`); a computer
without AES instructions; arm64; a safe of hundreds of GB, whose check before opening (`e2fsck -f`) takes longer the more it holds.

## 18. A file that is as small as what it holds

**Status: designed and approved on 2026-12-24 (18.8), built the same day, in development and shipped by no release: it is turned off (`SAFE_GROWS`) until the power cuts of 18.10 are done. 18.1 to 18.8 are the design as it was approved; 18.9 is what was
built, and where it is different. The largest difference: nothing is cut at closing.**

Asked by the maintainer after using a safe: its file must weigh what is in it and grow as things are put in, so that it can be copied anywhere a folder is
mounted (a stick, another disk, a cloud's folder) by any program. Today's file is as long as its maximum, with holes. LordOS shows what it really takes, but
a program that doesn't know about holes copies 100 GB, a stick with exFAT or FAT32 needs 100 GB for it, and a cloud's folder keeps and uploads 100 GB.

A safe still opens only from a local disk or a stick. Opening one where it is, in a cloud's folder, stays refused.

### 18.1 The options

| | **a. Today: one file with holes** | **b. One file that grows** (recommended) | **c. Pieces of a fixed size in a folder** |
|---|---|---|---|
| What the person carries | one file | one file | a folder that has to stay complete |
| Length of a new safe of up to 100 GB | 100 GB | **144 MB** (measured) | 1 or more pieces |
| Copied by any program | 100 GB, unless it keeps holes | what it holds, and some free space (18.4) | what it holds, rounded up: 900 MB were in 55 of 100 pieces of 1 GB (measured) |
| FAT32's 4 GB per file | no more than 4 GB | the same: up to 4 GB | any size |
| A piece missing, old or in conflict | can't happen | can't happen | the disk inside is damaged. Each piece would need a number and a check, and a cloud that keeps an old one can still mix them |
| What a cloud uploads after a small change | 100 GB | the whole file | the pieces that changed |
| New work for root | none | small (18.8) | a loop device and an entry in a table for each piece. 1,600 pieces of 64 MB took 9.5 s to attach and 3.4 s to let go; 100 of 1 GB, 0.6 s (measured) |
| Opens on another Linux with `cryptsetup` | yes | **yes, it is the same format** | no, only with a program of ours |

c only wins in uploads, which isn't what was asked, and past 4 GB on FAT32. It loses what matters most here: one file.
Other ways looked at: a format like a virtual machine's disk (qcow2) or the kernel's thin volumes also grow exactly, but no other Linux opens the file by itself.

### 18.2 How it would work

The file stays LUKS2 with ext4 inside, and its header already says "up to the end of the file". What changes is that the ext4 is only as large as it needs, and
the file ends where it does. While the safe is open:

1. Between the loop device and the cipher goes one more fixed mapping: the file's part, and nothing (`error`) up to the maximum. The cipher is set up once, for the maximum.
2. When there is little room left inside, the file is made longer, the loop device and that mapping are told, and ext4 grows into it (`EXT4_IOC_RESIZE_FS`).
3. **No key is needed to grow.** This decided it: changing the size of the cipher's own mapping needs the volume key again, and by then only the kernel has it. The mapping under it holds no key.

Measured: from 128 MB to 100 GB in steps, 0.24 to 0.34 s each, with the safe in use and its contents unchanged.

### 18.3 Something large arrives faster than it grows

- **Without care it fails.** A program that wrote at full speed got "disk full" after 3 GB: 512 MB of room, looked at ten times a second, wasn't enough.
- **With what safes already have it only waits.** Under 768 MB of room the safe is frozen, as it is today when the disk below fills (17.4), the file is made longer, and it goes on: 8 GB at
  full speed, 7 growths, no error, the longest pause 1.1 s.
- **A program that asks for all the space first** (some do before a large copy) sees only the room there is now, and may refuse. So there is always room ahead: 2 GB, or
  a quarter of what it holds, on a disk that keeps holes, where it costs nothing. LordOS's Files knows the size of what it copies and asks for it before it starts.
- **Room for files too, not only for bytes:** thousands of small ones filled the list of files of a small safe with space left. Growing adds to both, and both are watched.

### 18.4 Giving space back: what is possible

When the safe closes, the free space at its end is cut off: 0.2 to 0.3 s. **It isn't an exact fit:** 2.5 GB of real files left a file of 4.1 GB, because ext4 spreads
them. And after deleting two fifths, the end didn't move. Two answers, together:

- The holes left inside go on taking nothing on a disk that keeps them, as today.
- **"Make it smaller"**, in the safe's menu and offered when the file is much longer than what it holds: it moves what is at the end into the gaps. 1.5 GB went from 4.1 to 2.1 GB in 7 s; a
  safe with 7 GB may take about half a minute on a disk like that one, and minutes on a stick (estimated). Not by itself at every closing: signing out and sleep can't wait for it.

### 18.5 Cut in the middle

- Growing: a virtual machine was switched off at a random moment while its safe grew without stopping and small files were being saved. 12 times, on ext4: every file already saved was whole (1,874 in all), and the safe could go on growing. The machine was cut, not the disk under it, so a disk that loses its own cache is still to be tried.
- Making it smaller: the program that does it killed at a random moment, 20 times for each kind (36 of the 40 were caught in the middle): all 40 opened with every file whole after a full check. **That is a killed program, not a power cut**, which
  is still to be tried. Until it is, "Make it smaller" would work on a copy beside and change them at the end, which needs that much space free.

### 18.6 Sticks

| | Can a file have holes? | To grow 1 GB (measured in the VM) | So |
|---|---|---|---|
| ext4, btrfs, XFS | yes | nothing | 2 GB of room ahead |
| exFAT, most sticks | no | 1 s to take the space, **and it still has to be written with zeros** (18.9) | the room ahead is real space on the stick, and stays when it closes |
| FAT32 | no | **17 s**, it writes zeros | the same, and up to 4 GB in all |

- **FAT32's 4 GB:** a safe that would pass it isn't put there. New Safe already offers no more than 4 GB, and copying a larger one says why and what to do: format the stick as exFAT
  in Disks. A safe in pieces only for this isn't worth its risks.
- **A stick with no room left:** the safe stops growing, who writes waits, and the person is told, with the words of today's notice ("“Papers” is waiting for space"). Nothing saved is lost.
- **A slow stick:** growing there costs as much again as writing, on FAT32, exFAT and NTFS.

### 18.7 The safes there are now

They are the same format, so they go on opening. **Nothing is converted by itself.** "Make it smaller" on one of them makes the new file beside it: a copy, cut to what it holds; then both are
opened for reading and every file is compared. Only then it says that the new one is ready, and which is which. The old one is never touched, and only the person deletes it. One of up to
100 GB with 7 GB inside needs between 7 and 14 GB free for that. The password, the security keys and the recovery key are the same ones.

Backups copy the closed file as today: smaller to look at, the same bytes stored. Who sees the file learns about how much it holds; today, from what it takes on the disk, they learn the same.

### 18.8 What was approved

| | In plain words | Technically |
|---|---|---|
| G1 | The administrator's part of LordOS may make an open safe larger, only that person's own and only up to the maximum chosen when it was made | one more root action, `safe-grow`: the loop device's size, the mapping under the cipher, `EXT4_IOC_RESIZE_FS`. No key, no path: only the safe's own number |
| G2 | One more layer when a safe opens, that holds no key and no data | `safe-open`'s fixed table under the cipher: `linear` and `error` |
| G3 (**withdrawn**, 18.9: nothing is cut) | One more system tool, to make the closed disk inside smaller | `resize2fs` in the closed list of S4, in the same sandbox, on the same device, before it is let go |
| G4 | New safes are made this way, and the maximum is written in the safe | in LUKS2's own JSON, as a token that other programs ignore |

Before it ships: 20 real power cuts while growing and 20 while making it smaller, on ext4, exFAT and FAT32; a real stick; and a security scan of G1.

### 18.9 As built

| Piece | Where |
|---|---|
| The maximum: a token `lordos-safe` in the header, that no slot uses | `vault/luks2.c` (`luks2_create_growing`, `luks2_twin`) |
| The mapping under the cipher, `safe-grow`, the pause, the read-only opening | `disk/safe_grow.c`, `safe_admin.c`; `saferoom.h` (the numbers) |
| How much, when, and the file's length | `safe/safegrow.c` in lord-server, a thread for each open safe; root never writes the file and is never told a size |
| Make It Smaller | `do_shrink` in `safe/safe.c`; `safe/safecopy.c` copies and compares; the sheet in `sdk/safesheets.jsx` |

**What root checks for itself.** The maximum is a number from the file, so anybody's: whole sectors, no less than what there is, 64 TiB at most, looked at once, when it opens. From then on it is the length of the
cipher's table in the kernel. `safe-grow` takes only which safe: it uses the length the file has, found by the numbers the kernel keeps for the loop device, never past that maximum and never less than before. A copy
that was cut short isn't opened: ext4's own size is compared with the file's before and after its check, because the mapping is as long as the maximum and nothing else would notice.

**Different from the design:**

- **Nothing is cut at closing, and root never runs `resize2fs` on a safe.** It was built and taken out. Replaying a power cut at every write (18.10) showed that a `resize2fs` that is cut off leaves a file system that only a check that
  answers yes to everything (`e2fsck -y`) goes on with, and nothing in it says that it was that and not real damage: `e2fsck -p`, when it gives up, leaves exactly the same marks, and there `-y` loses the names of the files. It can't be done
  again (it refuses without that check), and what would undo it is a file with the safe's contents outside it. On exFAT making the file shorter can also leave exFAT without the file. So **a closed safe keeps what it had ahead**, and Make It
  Smaller, which works beside it, gives it back.
- **At most 16 MB of what is written in it waits to be written down** (`strict_limit` and `max_bytes` of the mapping's own `/sys/class/bdi/`, set as it opens; a kernel that doesn't take them opens it all the same; lifted as it closes if its disk is gone, 18.11). A growth begins by freezing it, and that writes
  down what waits first: with hundreds of MB waiting, one `write()` stood still for 69 s on a slow stick. It also is what lets the room ahead be small: a fast copy got ahead of it before. **On a stick it isn't only for comfort:** with the limit taken off by hand, 5 of 5 copies of 1.5 GB into a safe on exFAT ended
  in "no space", and with it none did. It takes Linux 6.2 or later. On one that doesn't take it, a safe
  that grows on a stick can fail that way: the desktop says so when it opens, and what to do.
- **Room ahead is what goes in before it is noticed, because it stays in the file:** 320 MB while nothing much goes in; while it is being filled, three tenths of a second of how fast that is, twice; on a disk without holes, 192 MB and then 64 at a time, because
  each step is written there. **Never more than an eighth of what is inside,** or 768 MB while that is less, and 2 GB at most. Whoever looks at the room, 20 to 50 ms from one look to the next, never waits for a disk.
- **lord-server's own thread never waits with it:** while a safe grows, `lord.fs`'s synchronous calls answer `fs.growing` there and the desktop goes on. What a worker does (`writeAsync`, `createAsync`, the end of a recording, an export or a voice saved to a file, `replaceAsync`…) is taken, and waits there as any other program does: refused, some of them would have ended with a rename on that very thread. If who writes waits for more than a second and a half, the desktop says "Making room in…".
- **A large free end is said, once for each safe,** when the person closes it: a gigabyte, and a fifth of its file. The notice says how much and opens Make It Smaller. Below that it is what every safe keeps.
- **On exFAT and NTFS lord-server writes the new part before root uses it.** They take the space at once, but keep how far the file has been written, and when something is written farther on they fill what is before with zeros. ext4 puts its tables
  far on as it grows, so on a stick of 10 MB/s one growth took 82 s and the next 52 (measured), at the only moment when who writes can't be made to wait: the room was filled meanwhile, and a file of 900 MB failed at 344. Now it is written 16 MB
  at a time before root is asked, as on FAT32, and the pause covers it. It costs the same writing as before, earlier.
- **A safe is said to be open once it has room ahead** (2 seconds at most, and not one moment more when the screen locks or the computer sleeps). A program that wrote the instant it was mounted found it full.
- **Make It Smaller makes a new safe and copies the files into it**, instead of shrinking a copy of the file. It needs only room for what is inside, it works on a stick, and nothing is ever moved in a file system that has something in it.
  The old one is opened only to be read. The new file has another name until every file was read back from its disk and compared.

**Limits:**

- A program that asks for all its space first, and for more than there is ahead, is told that there isn't (`fallocate`). LordOS's own copies ask for it before they start: all of it on a disk that keeps holes, and on a stick a first piece of 256 MB, because there it is written.
- A program that writes several hundred MB in an instant could still find it full: every look is 50 ms from the last. On FAT32, exFAT and NTFS, where a longer file is written whole, who writes a lot waits for seconds at a time.
- FAT32: 4 GB for each safe, as before.
- A stick that was pulled out while something was written in it may have errors of its own. The kernel turns it read-only at the first one it reads: the safe opens, and what is in it can be read, but it can't grow, and the desktop says that and not that there is no space. Whoever was waiting for room there (Files, Make It Smaller) goes on at once and says it too. On exFAT the safe may not show
  at all until the stick is repaired (4 to 9 of 1,000 simulated cuts). LordOS doesn't repair sticks yet.
- After deleting things the file stays as long as it was. Make It Smaller is for that.

**A damaged safe.** When it opens, `e2fsck -p` repairs what can't lose anything. When it can't, the safe isn't opened and the person is told, and from then on it is left alone: a later opening doesn't run it again, and not a byte of the file
changes (`build/safe-admin-test`, on a real image). `-y` is never used. Getting its files out is section 6.3.

### 18.10 Power cuts

**Turned off until then (2026-12-28).** The code is in LordOS and one constant, `SAFE_GROWS` in `server/src/safe/safe.h`, keeps it off: a new safe has its whole size from the start, as in 0.8.10.5, `SAFE_SHRINK` is refused before lord-vault or
root are asked for anything, and `lord.safe.grows` tells the desktop to show neither. A safe that grows and is already there opens, grows and closes with it off too: refusing it would leave its files out of reach. So do the closing when a stick is
pulled out, the damaged safe left alone and the rescue (6.3), which are for every safe. `build/safe-srv-test` tries both, and `build/safe-e2e` makes growing safes unless its environment has `SAFE_GROWS=0`. It becomes 1 when all of this is done:

- the 40 cuts below;
- `tests/safe_grow_e2e.sh` on every file system with nothing failed. On 2026-12-28 a save of 1 MB made right after lord-server started, in a safe that
  was left open and full, got "no space left", because the safe hadn't been looked at yet. Such a save now waits for that first look, 2.5 seconds at most
  (`safegrow_room`); `build/safe-grow-test` tries it, and that script has to pass with it;
- `tests/safe_e2e.sh` with growing safes and nothing failed. The same day it found that closing asked the safe's folder how much is free, and that a program
  mounted over the folder which doesn't answer kept the close waiting. The folder is asked only if the mount that is reached is the safe's own (`safelist_room`).

Before any of section 18 is shipped, a power cut has to lose nothing that had been saved: while a safe grows, and while Make It Smaller works beside it. Three ways to try it, that prove different things, and are counted apart:

| | How | What it proves | What it doesn't |
|---|---|---|---|
| **Every write** (`tests/safe_replay.py`) | in a virtual machine, `dm-log-writes` records every write to the disk the file is on, with its flushes. The disk is made again as it was after any of them, thousands of times, a third of them with writes that no flush had confirmed lost at random, and the safe is opened with LordOS's own code | that no order of the writes loses anything, on ext4, exFAT and FAT32 | a drive that says it has written something and hasn't |
| **A stick pulled out** (`tests/powercut/run.sh`) | a person, with a USB stick or disk, while it works | that drive, with whatever was in its own memory. For exFAT and FAT32, which are for sticks | what a disk inside a computer does with its memory |
| **A computer unplugged** (the same script) | a person, with a computer that doesn't matter (a laptop without its battery) | everything at once, on that computer's own disk | other disks |

A program killed or a virtual machine switched off proves less than any of these, and isn't counted among them.

By hand there are 40: 20 while it grows and 20 while Make It Smaller works, most of them on exFAT and FAT32, which have no journal. Nobody can aim at a moment that lasts a fraction of a second, so the script writes down which step each pull hit,
and says which ones are missing. It says when to pull and what to do next, checks every file, keeps the count, and can be left and taken up another day. `tests/powercut/mkkit.sh` makes the folder to give to whoever does it.

**So far (2026-12-24), with the growth as it is now:**

| | Points | While it was used and grew | While it closed | With unconfirmed writes lost | Opened only after the disk's own repair | Something lost |
|---|---|---|---|---|---|---|
| ext4 | 1,000 | 809 | 191 | 234 | 0 | 0 |
| exFAT | 1,000 | 913 | 87 | 215 | 4 | 0 |
| FAT32 | 1,000 | 911 | 89 | 241 | 0 | 0 |

Those are simulated. **Of the 40 by hand, none has been done yet.**

**Virtual cuts (2026-12-24 and 25).** The same script in a virtual machine, with a virtual USB stick of 16 GB (`tests/powercut/lossy_stick.py`) that keeps what is written in its memory until it is told to flush. They are a rehearsal, and count for none of
the 40. Every file that had been saved was whole in all of them. Again on 2026-12-28, with the code as it was joined for 0.8.10.6: 26 cuts, 24 of them counted (exFAT, FAT32 and
ext4; 4 growing and 4 made smaller on each), every file whole; none fell while the file was getting longer.

| | Cuts | With unflushed writes lost | The stick had to be repaired before the safe opened |
|---|---|---|---|
| The stick removed, what it had received kept | 15 | | |
| The stick removed, what it hadn't been told to flush lost by chance | 10 | 10 | |
| The machine's process killed, what the stick had received kept | 12 | | |
| The machine's process killed, what it hadn't been told to flush lost by chance | 12 | 12 | |
| **Together** (29 while it grew, 20 while Make It Smaller worked) | **49** | **22** | **2** |
| Aimed: the machine restarted with no warning at a step of the growth, or up to half a second after its last swap, and what wasn't flushed lost by chance (5 on each file system) | 15 | 5 | 0 |

None of the 49 fell in the growth's own steps, which last a fraction of a second: that is why 15 were aimed. Six more, where the script took the stick's first errors for an end of its own (changed since, and not run again yet), were whole too and weren't counted.

**The real stick, detached by software (2026-12-25 and 26).** Nine rounds of the same script with the Kingston of 18.11, which count for none of the 40 either: the stick keeps its power. Every file that had been saved was whole in all of them. In one, a program was left waiting (18.11, the last known problem);
since then the script ends such a program after 10 s and says so.

### 18.11 What it costs who writes

`tests/safe_grow_measure.sh`, in a virtual machine, on 2026-12-24. A program that saves one file as fast as it can and times each of its writes. The slow disk is limited to 10 MB/s of writing and 25 of reading; its file is 600 MB, and the fast disk's, 3 GB.
One run for each line but the last one, so they aren't exact: the plain slow disk's longest wait was 0.6 s in one run and 1.9 in another.

| Disk | | Longest wait of one write | Longest pause for a growth | Until all of it is on the disk | Free at its end |
|---|---|---|---|---|---|
| Slow, exFAT | the disk alone | 0.6 s | - | 60 s | - |
| | a safe, no limit on what waits | 45.1 s | 45.1 s | 141 s | 325 MB |
| | **a safe, 16 MB** | **10.2 s** | 10.2 s | 134 s | 215 MB |
| Slow, FAT32 | the disk alone | 4.5 s | - | 61 s | - |
| | a safe, no limit on what waits | 23.3 s | 23.4 s | 130 s | 357 MB |
| | **a safe, 16 MB** | **10.6 s** | 10.7 s | 134 s | 215 MB |
| Fast, ext4 | the disk alone | under 0.1 s | - | 7 s | - |
| | a safe, no limit on what waits | 0.7 s | 0.7 s | 10 s | 633 MB |
| | **a safe, 16 MB** | **0.4 s** | 0.2 to 0.5 s | 14 s | 226 to 523 MB (10 runs) |

On exFAT, FAT32 and NTFS every byte is written twice as a safe grows, which is why it takes about twice as long there. With the limit there are more waits of over a second (23 to 36 instead of 3 to 6): steady and slow, and not stopped for most of a minute.

**On a real USB stick (2026-12-25).** A Kingston DataTraveler 2.0 of 8 GB, handed whole to a virtual machine. It writes about 14 MB/s and reads 34 to 40, but unevenly: the same 300 MB took it 22 s in the morning and 47 s or more in the afternoon.
One run for each line, except the copies into the safe, which are two one after the other.

| | exFAT | FAT32 | ext4 |
|---|---|---|---|
| Making a new safe | 24 s | 24 s | 10 s |
| 300 MB to the stick alone, until all of it is on it | 47 s | 57 s | 63 s |
| 300 MB into the safe | 84 and 80 s | 151 and 113 s | 67 and 76 s |
| 600 MB written in one go, the stick alone | 39 s | 40 s | 45 s |
| 600 MB written in one go into the safe | 185 s | 188 s | 123 s |
| Its longest wait of one write, the stick alone | 0.1 s | 0.5 s | 2.8 s |
| **Its longest wait of one write, into the safe** | **11.4 s** | **10.0 s** | **2.0 s** |
| Closing | 1.6 s | 0.5 s | 0.7 s |
| Opening | 0.8 s | 5.5 s | 0.7 s |
| Make It Smaller with 300 MB inside | 125 s | 217 s | 117 s |

So on a slow stick a new safe costs more than the "twice" above: up to nearly five times for one large file on exFAT and FAT32, and nearly three on ext4. Copies into room it already has don't grow it, and don't pay for writing twice.
With 64 MB of limit instead of 16, on exFAT, the longest wait was 22.4 s and it wasn't faster: 16 stays.

**Known, and not solved here:** while a safe on that stick is being filled, a small save made by the desktop itself (`safe_grow_e2e.sh`, "the desktop stood still no longer than twice what that disk makes it") stopped it for 3.9 s, where the stick alone makes it 1.1.
That was before saves left the desktop's own thread (`lord.fs.writeAsync`). The same check now saves the way an app does; it hasn't been measured on that stick again yet.

**Known: a program that waits for ever after its disk is gone.** Very rarely, when a stick is pulled out while a program writes into a safe on it, that program gets no error and waits. It happened once in 9 pulls by software on the real stick, and not in 110 more made to provoke it.
What had been saved was whole. The likely cause is the 16 MB limit on what waits: Linux gives each disk a part of it by how fast it has been finishing writes, and for one that is gone that part can fall to nothing with data still pending. Lifting the limit by hand freed that program within a second.
So since 2026-12-27:

- **LordOS closes a safe by itself when its disk is gone,** whatever its choices for closing are: lord-server looks every 3 s, while one is open. A notice says which one, and that nothing more can be saved in it. With a file open in it, it stays open, that is said once, and it is tried again after 5 s, then twice as long each time, up to 5 minutes.
- **Closing lifts the limit before it waits for the program to let go,** and only when root itself sees that no block device has the number of the disk the file is on (`/sys/dev/block`). The order matters: the program that waits may be the growth's own writer, which holds the safe, so a close that waited for it first would wait for ever; lifting first lets it get its error and end, and then the close takes it. It drops no data: it only changes how who writes waits.

It still hasn't been proven in the wild that this ends that wait, because it couldn't be made to happen again; the freed-writer case and the lift-before-the-hold order are pinned in `build/safe-admin-test`. If a program still waits, force-quit it and then close the safe. Not covered: a disk that fails and is still there, a safe on btrfs (its files have no disk's number), and a disk under another layer that stays (LVM).
