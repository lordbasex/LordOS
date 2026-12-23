# Encrypted disks and safes (design)

**Status: part A (safes) goes first, decided by the maintainer on 2026-12-23, and is in development. Parts B and C are a
proposal. No release has any of it.** Where this file and `AGENTS.md` differ, `AGENTS.md` wins; none of the exceptions of
section 12 exists until it is approved and recorded there.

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
| What root does | Attaches the file to a loop device, sets up `dm-crypt` with a finished key, mounts; and the reverse |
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
│ Up to           [ 20 GB  ▾ ]   187 GB free here                      │
│                 It starts small and grows as you fill it.            │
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
  again, always.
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

If a file is open at one of these moments, the safe stays open and the person is told. For sleep this matters: the key
is then in memory while the computer sleeps, and the notice says it.

### 4.4 With Passwords

- "Also keep the password in Passwords" saves an item of a new type, **Safe**. From then on, opening the safe offers
  **Open with Passwords**; if Passwords is locked, it asks for *its* password or key first. It never opens by itself.
- Off at first, because then whoever opens Passwords opens the safe too.
- The password goes from `lord-vault` to `lord-vault`: it never crosses JavaScript.

## 5. Security keys (YubiKey 5C NFC)

LordOS has its own FIDO2 client (`server/src/vault/ctap2.c`), used today to unlock Passwords. It uses `hmac-secret`: the
key returns 32 bytes only it can compute, after a touch. That is what opens a slot of the safe. The YubiKey 5 series
has it.

- **Plugged in over USB-C.** Its NFC side needs an NFC reader and is not part of this design.
- **Its PIN**, if it has one, goes in a secret field. The key itself blocks after too many wrong ones.
- **What is saved in the header** is systemd's public `systemd-fido2` LUKS2 token (credential, salt, relying party, PIN
  and touch flags), so another Linux with systemd can use the same key on the same safe. To be tried in stage 0.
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
                                                                  loop device → dm-crypt → e2fsck → mount
```

1. `lord-server` opens the file with the user's own permissions and passes the descriptor.
2. `lord-vault` checks the header, opens a slot, checks the volume key against the header's digest, and answers the two
   numbers root needs (where the data starts, how long it is). The key goes into a pipe to the root helper.
3. The helper checks the numbers against the real file, builds **one fixed table** (`crypt aes-xts-plain64`), and mounts
   with `nosuid,nodev,errors=remount-ro` in a folder only the user can enter.
4. Closing: unmount, remove the mapping (the kernel wipes the key), free the loop device.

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
  20 million iterations per slot and 40 million in all. `lord-vault` passes a lower memory limit (section 6.4).
- The file must be a regular file of the user, on a local disk: not on a network share, a cloud mount or inside another
  safe.
- At most 8 open safes per user.

### 6.3 A risk that stays

The person who knows the password can put any bytes they like inside, and the kernel's ext4 code will read them. A USB
stick has the same risk today: any signed-in user can mount one. `e2fsck` first, `nosuid,nodev`, and ext4 only make it
smaller, not zero. The owner can also write to the file while it is open; an open safe's file is locked against our own
programs, but Linux gives no way to forbid it to all of them.

### 6.4 The format library

`server/src/vault/luks2.{c,h}` (in development; no program links it yet) is the reader and writer of 6.1. It works on a
descriptor or on callbacks, and never on a path. Tests: `build/luks2-test` (vectors, damaged and unsupported headers, a
cut at every write), `tests/luks2_cryptsetup.sh` (both ways against `cryptsetup`), `build/luks2-sandbox-test` (under
`lord-vault`'s sandbox: no new system call) and `build/luks2-fuzz`.

Tried by hand on 2026-12-23 in a Debian 13 VM (cryptsetup 2.7.5, systemd 257): a file of ours, with 512 and with 4096-byte
sectors, mapped by `cryptsetup` and by a table made only from our answer, with the same data after changing its slots;
and a software FIDO2 key, with and without PIN, enrolled by systemd and opened by us, and the other way round. A real
YubiKey has not been tried.

What writing it showed:

- **Three numbers, not two, for root.** With 4096-byte sectors the `dm-crypt` table needs `sector_size:4096`; with 512 it
  doesn't have it. Ours can be made with either; a `cryptsetup` file can have either.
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
| Another user of this computer, safe open | yes, by permissions |
| An administrator, safe open | no |
| A malicious program running as you, safe open | **no**: it reads what you can read |
| Someone changes bytes of the closed file | they can damage it, not read it. Encryption here hides; it does not prove nothing was changed |

**Leaks outside the safe.** A safe is worth little if the desktop copies its contents elsewhere, so while a file is
inside one: no thumbnails in `~/.cache`, no Recents, not in Search's index, no file names in the logs, and deleting uses
the safe's own Trash. Memory pushed out goes to compressed memory (zram) on a normal LordOS, but a person who set up a
disk swap gets a warning. Other programs (an office suite's autosave, for example) keep their own copies where they
want: the Help page says it.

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

- **LordOS Backups:** a closed safe is copied as a file; Backups only stores the blocks that changed. An open one is left
  for the next run, because a copy of a disk in use may be broken. The contents of an open safe (`/media/…`) are not in
  the backup, which the person must know: Backups' page lists "Papers.safe: open, not copied since Tuesday".
- **Cloud:** each change uploads the whole file. Files says so when a safe is made in, or moved to, a cloud folder. A
  split format like macOS's sparse bundle solves it and is a later stage.
- **The disk under it is full:** the safe says it can hold 20 GB but the disk has 1. Writes would fail inside, so it warns
  under 1 GB and closes for writing before zero.
- **FAT32 and exFAT** have no sparse files: there, the safe takes its full size at once, and at most 4 GB on FAT32.
- **Giving space back** after deleting: on closing. It shows on the outside how full the safe is, not what is in it.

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
- The security key at start needs FIDO2 in Debian's start-up image, which its `cryptsetup` scripts don't have: later.
  Opening by the computer's TPM waits for Secure Boot, because without it the TPM protects much less.
- After the password at start, the sign-in screen stays, unless the person turns it off.
- Raspberry Pi: later. The Pi 4 has no AES instructions, and its speed has to be measured first.

## 11. Speed

Measured on 2026-12-23 on the maintainer's computer (Core i9-10900, one core, OpenSSL, 4 KiB blocks): AES-256-XTS at
**5.2 GB/s**. That is the cipher alone, not a disk through `dm-crypt`. It suggests a mechanical disk won't notice and an
NVMe disk will, a little, in very large copies and in many small reads. Computers without AES instructions will notice
much more. Stage 0 measures the real thing: a safe on NVMe, on a mechanical disk and on USB, against the same disk
without it.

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
| 0 | Trial in a test VM: header both ways with `cryptsetup`, the systemd token, speed, a cut in the middle of writing | the numbers and results are in this file |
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
3. **The exceptions S1 to S5** of section 12: until they are approved, only the parts that need none of them are written
   (the LUKS2 format as a library with its tests, the screens against a stand-in, and stage 0 in a throwaway VM).

## 15. Not in this design

Hidden safes, sharing one safe between people at the same time, opening `.dmg` or BitLocker disks, encrypting a file on
its own, NFC, and phones.
