# Passwords and other programs' `.kdbx` files

What works, what works with limits and what doesn't yet, between LordOS's Passwords and the programs that use KeePass files.
Only what was tried is said to work, with the version that was tried. How the vault is kept in the file is in
[PASSWORDS-KDBX.md](PASSWORDS-KDBX.md).

**Status: in development, for 0.8.10.6.** Where 0.8.10.5 is different, it is said.

## 1. In short

**Works with**, both ways: a file of theirs opened, changed and saved here, and opened there again; one of ours opened, changed and saved
there, and read here again.

| Program | Version tried | What was tried |
|---|---|---|
| KeePassXC | 2.7.10 (Debian 13) | Its command line, with every setting below. Its window: our file opened, an entry changed and saved, and the encryption changed |
| KeePass 2 | 2.57 (Debian 13, on Mono) | Its own library, run by a script. Not its window, nor Windows. No Twofish (it needs an add-on) |
| pykeepass | 4.1.1 | Every setting below |
| kdbxweb, what KeeWeb uses | 2.1.1 | Every setting below, but Twofish, which it doesn't have. Not KeeWeb itself |

**Works with limits**

| What | The limit |
|---|---|
| kpcli 3.8.1 | It only opens version 3.1, and has to import 4. A 3.1 file goes on being 3.1 here, so it goes on opening there. The files LordOS makes are 4.1 |
| A file in 3.1 | It is opened, changed and saved in 3.1. To change its password or its key file, or to add a security key, it has to be converted to 4 first, which Passwords offers and asks about |
| `{REF:…}` (a field taken from another entry) | Shown and copied as it is written, not what it stands for. Kept. Before an item goes to another vault, Passwords says which others take a field from it by its UUID |
| Passkeys, Auto-Type, icons and colours, expiry dates, add-ons' data | Kept, also when the item is changed here. Not shown or used (of a passkey, it is said that there is one) |
| Recycle bin turned off in the file | An item deleted here still goes to a bin. The file's setting isn't changed |
| XML comments | Not kept. No program shows them |
| Very large files | Up to 256 MiB of contents, attachments included. A 60 MB attachment was tried both ways |

**Not yet**

| What | What to do |
|---|---|
| A file that needs a YubiKey or OnlyKey set up by KeePassXC (challenge-response) | It doesn't open here. Section 3 is the design |
| KeePass 1 files (`.kdb`) | Import them in KeePassXC or KeePass 2 and save as `.kdbx`. Section 4 |
| Argon2 in its old version (0x10) | It isn't opened, and Passwords says so. KeePass 2 and KeePassXC make 0x13; KeePass 2's library makes 0x10 only when told to |
| Phones: KeePassDX, KeePassium, Strongbox | **Not tried on any.** They use the same format, but nobody has checked it |
| Any other program | Not tried |

## 2. What was tried

On 2026-12-28, in a throwaway Debian 13 without a network, with made-up vaults. "Both ways" is as in section 1.

| Setting | KeePassXC | KeePass 2 | pykeepass | kdbxweb |
|---|---|---|---|---|
| AES-256 or ChaCha20, with AES-KDF, Argon2d or Argon2id, compressed or not (the uncompressed ones with a key file too): 12 files | both ways | both ways | both ways | both ways |
| Twofish, with the same: 6 files | both ways | no | both ways | no |
| Twofish and AES-KDF, chosen in KeePassXC's window | both ways | not tried | not tried | not tried |
| 3.1 (AES, AES-KDF) | both ways; stays 3.1 | opened; it always saves 4.0, and what LordOS keeps in the file is still there | not tried | opened |
| 4.0 (it stays 4.0) and 4.1 | both ways | both ways | both ways | both ways |

**The key.** A password; a password and a key file; a key file alone; an empty password with a key file, which is another key; key files in
XML 1.0 and 2.0, of 32 bytes, of 64 hexadecimal digits, and any other file. Each was opened here from a file made with it.

**What is in it**, compared field by field after a change made here to another field of the same entry: text of other alphabets, emoji and
right to left; tags; history with its dates; attachments, hidden or not, and those no entry uses; hidden fields; fields with nothing in
them; more websites; one-time codes in the forms below; passkeys; Auto-Type; icons; expiry; groups' settings; an add-on's data; `{REF:}`. All the same.

| One-time code | Read | After changing something else | After changing the code |
|---|---|---|---|
| `otp`, an address (KeePassXC, LordOS) | yes | the same | the same form |
| `otp`, `key=…&step=…` (KeeOtp) | yes | the same | the same form |
| `TimeOtp-Secret…` (KeePass 2), in its four encodings | yes | the same | the same form |
| `TOTP Seed` and `TOTP Settings` (KeeTrayTOTP, old KeePassXC) | yes | the same | the same form; with SHA-512, which it can't say, `otp` |
| Steam | yes | the same | the same form |

**0.8.10.5 is different in this:** changing anything in an item rewrote its code in another form and dropped the fields with nothing in them, so
KeePass 2 didn't show that code any more. The form from before is in the item's history, and it goes back to its place by itself (PASSWORDS-KDBX.md,
3.3). It also saved a 3.1 file as 4.1 without saying so, didn't open Twofish, nor an empty password with a key file.

**A vault that somebody already has doesn't break**

| | How it is known |
|---|---|
| Opening it, looking and locking write nothing: the bytes and the date are the same | `build/vkdbx-test v3` |
| The version before each save is kept, the last four | PASSWORDS-KDBX.md 6.5 |
| Each file is opened and compared before it takes the place of the last one | `kdbxw_verify` |
| Version, cipher, compression, derivation and its work, history limits and bin stay as the person had them | `build/kdbxw-test`, `build/vkdbx-test v3` |
| The date of the last key change is written when the key changes and only then. KeePassXC does so too; KeePass 2's library, on its own, doesn't | `build/vkdbx-test` |
| Two programs with it open at once; power cuts at each write | PASSWORDS-KDBX.md 7 and 13 |
| A lock file or a temporary of another program beside it is not read, changed or removed. Of these programs only kpcli was seen to leave a lock file | `build/vkdbx-test v3` |

Run it again: `sh server/tests/kdbxw_cli.sh` with `keepassxc-cli` installed (133 of 133), and `make -C server test`.

## 3. The key: KeePassXC's YubiKey mode (design, not approved, not built)

KeePassXC can add a YubiKey (or an OnlyKey) to the password: the key keeps a secret, is sent a challenge, and its answer is one more
part of the file's key. It isn't FIDO2, which is what LordOS uses. **LordOS can't open such a file today**: with the right password it
says that the key isn't right, because nothing in the file says that a security key is needed.

### 3.1 What it is

- **The key's side:** HMAC-SHA1 with a secret of 20 bytes in one of the two slots of the key's *OTP* application. It answers 20 bytes, and
  may ask for a touch. Any key with the same secret answers the same, and that is how people have a spare one.
- **The file's side**, as the MIT-licensed library `kdbxweb` 2.1.1 does it (KeePassXC's own code wasn't read):
  - 4.x: the challenge is the salt of the key derivation. SHA-256 of the answer goes after the password's and the key file's
    in what is hashed into the composite key.
  - 3.1: the challenge is the file's master seed. SHA-256 of the answer goes between the seed and the derived key.
- **To confirm before building, in Yubico's published protocol and with a real key:** the numbers of the commands, the size and layout of the
  frames, and how a challenge of 32 bytes is filled up to the 64 the key takes. What this section says of them is from memory, not from a source read for it.

### 3.2 What it would ask for on saving

A 4.x file's answer is for one salt. If each save has a new salt, each save needs the key again, and a touch. LordOS saves by itself, after
each change, so it can't be like that. Proposed: **the salt stays until the file's key is changed.** Each save still has a new master
seed, a new IV and new inner keys; only the derivation gives the same as the last time. The answer isn't kept: the composite key is,
in the locked memory where it already is, until the vault is locked.

In 3.1 the challenge has to change with each save. **Proposed: 3.1 files with a key open to be read, and are converted to 4.1 to be
changed**, as in PASSWORDS-KDBX.md 3.5.

### 3.3 The access it needs

| Way | What it is | Why, or why not |
|---|---|---|
| **A. The key's keyboard interface (HID)** | A YubiKey shows itself as a small keyboard too. The challenge goes in 8-byte *feature reports*, through `/dev/hidrawN` | **Proposed.** Same kind of device as today |
| B. Smart card (CCID) | The same application, asked as a card | Needs `pcscd`, a root service, or raw USB. Much more than A |

For A, nothing of today's is enough:

1. **A device LordOS doesn't open now.** `71-lordos-fido.rules` gives the session only the FIDO interface. This one would be a new rule,
   for the exact vendor and product ids of keys that have the application, and only their keyboard interface.
2. **Two ioctls** in `lord-vault`: `HIDIOCSFEATURE` and `HIDIOCGFEATURE`, of 9 bytes. Today it has none. The filter would let through
   those two numbers and no others, not a class.
3. **`lord-server` hands the descriptor**, as with FIDO2: only when Passwords asks, with the `usb` permission, for one unlock, and closed
   after it. `lord-vault` gets no path.

### 3.4 Risks

| Risk | Answer |
|---|---|
| Whoever has that descriptor could read what the key *types* (one-time codes, a static password in a slot) | It is opened to write feature reports, not to read the keyboard. `lord-vault` has no network and nothing to send it to. The rule gives the node to the session's group, though: any program of the person's could open it. **This is the part to decide.** The alternative is that `lord-sessiond` opens it and lends the descriptor for one unlock, with no rule |
| Feature reports can also **configure** the key: write a slot, erase the secret | `lord-vault` only sends the frames of the two "challenge" commands, built from constants; a test sees that no other command number can be sent. The kernel can't tell them apart |
| A key with no touch answers any program | It is how the person set it. LordOS doesn't set up slots |
| HMAC-SHA1 | It is what the key does. SHA-1's collisions don't break HMAC |
| Losing the key loses the vault | Said when it is opened for the first time, with "Do you have another key with the same secret?". LordOS's recovery key also opens the file, in 4.x |
| Somebody takes it for LordOS's own security key | They are told apart by name everywhere |

### 3.5 What the person would see

- When a password doesn't open a file, under the error: "If this vault also needs a key made with another password manager, connect it
  and choose *Password and key (challenge)*."
- "Touch your key. It answers for this vault." (15 seconds, and *Cancel*.)
- "This key has nothing in slot 2. Try slot 1, or another key."
- In Settings → Vault file: "This vault also needs a key set up in another password manager. LordOS uses it, and can't set one up."

LordOS would open and save such files. It wouldn't make them, add a key of this kind or take it away: for that, the other program.

### 3.6 The entry for AGENTS.md

> **Passwords: the challenge of a YubiKey (KeePassXC's mode).** Only to open a `.kdbx` that needs it. `lord-server` opens the keyboard
> interface of a key in a closed list of ids, when Passwords asks, and hands the descriptor to `lord-vault` for one unlock.
> `lord-vault`'s filter lets through `HIDIOCSFEATURE` and `HIDIOCGFEATURE` of 9 bytes and no other ioctl. It sends only the commands
> 0x30 and 0x38 (HMAC challenge, slots 1 and 2) and those that read the status. Never a command that writes a slot, never a report of
> the keyboard read. Not for safes, the greeter, Hands or Alma.

### 3.7 Trying it without a key

1. **The format, with no device:** `kdbxweb` takes the answer from a function. A script with a made-up secret makes 3.1 and 4.x files, and
   opens what LordOS saves. The unit tests give `kdbx_composite` the same answer.
2. **The device, in software:** `tests/fido-soft/softfido.c` already is a FIDO2 key on a socket pair. The same for these frames: 70 bytes in ten
   reports, with their CRC, slow answers, a touch that never comes, an empty slot, and one that lies.
3. **The two ioctls, for real:** a virtual HID device (`/dev/uhid`) in a test machine, never on a person's computer.
4. **At the end, a real key** by hand, with a slot set up by KeePassXC's own instructions. A key whose OTP application is turned off can't
   be used, and it has to be said.

About a day of work and its review, once approved.

## 4. KeePass 1 files (`.kdb`)

There is no import: the file is refused as an unknown format. Until there is one: open it in KeePassXC or KeePass 2, which import it, and save
it as `.kdbx`.

What it would take: another reader, some 300 lines, in the importer and only there (LordOS wouldn't write it). A fixed header,
AES or Twofish in CBC, the same derivation with AES as 3.1, and records of a type, a length and a value; the password in Latin-1 or
UTF-8; the groups by level; "Meta-Info" entries to be skipped; one attachment for each entry. All the ciphers are here now. It needs
no permission of any kind. It also needs its own fuzzer and files made by real programs.
