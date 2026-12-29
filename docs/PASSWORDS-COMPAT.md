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
| A file that needs a YubiKey in KeePassXC's mode (challenge-response) | It is opened, changed and saved, and stays in that mode. Its password is changed in the other program; a 3.1 one is only read. Not tried with a real key yet. Section 3 |
| Recycle bin turned off in the file | An item deleted here still goes to a bin. The file's setting isn't changed |
| XML comments | Not kept. No program shows them |
| Very large files | Up to 256 MiB of contents, attachments included. A 60 MB attachment was tried both ways |

**Not yet**

| What | What to do |
|---|---|
| A file that needs an OnlyKey (challenge-response) | It doesn't open here |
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

Run it again: `sh server/tests/kdbxw_cli.sh` with `keepassxc-cli` installed (140 of 140), and `make -C server test`.

## 3. The key: KeePassXC's YubiKey mode

**Built, in development for 0.8.10.6. Not tried with a real key yet** (3.9 says how).

KeePassXC, KeePassium and KeePassDX can add a YubiKey to the password: the key keeps a secret, is sent a challenge, and its answer is one more part
of the file's key. It isn't FIDO2, which is LordOS's own way and stays as it is. Passwords opens and saves such files. It doesn't make them, set a
key up, nor take this mode off: the other program does that.

There is no new screen. The password is typed as always; if a YubiKey is what is missing, *touch your key* appears, the same as for LordOS's keys.

### 3.1 What it is

- **The key's side:** HMAC-SHA1 with a secret of 20 bytes in one of the two slots of the key's *OTP* application. It answers 20 bytes, and
  may ask for a touch. Any key with the same secret answers the same, and that is how people have a spare one.
- **The file's side**, as the MIT-licensed library `kdbxweb` 2.1.1 does it (KeePassXC's own code wasn't read):
  - 4.x: the challenge is the salt of the key derivation. SHA-256 of the answer goes after the password's and the key file's
    in what is hashed into the composite key.
  - 3.1: the challenge is the file's master seed. SHA-256 of the answer goes between the seed and the derived key.
- **The frames:** 64 bytes of challenge, the slot's command (0x30 or 0x38) and a CRC, 70 bytes in reports of 8. A challenge of 32 bytes is filled with
  32 bytes of 0x20. From Yubico's published manual and developer pages, not from any program's code.
- Whoever has the key **and** the password opens it. The key alone too, if the file was made so; with a key file, or with the three.

### 3.2 Which keys

YubiKeys with the OTP application, by a closed list of USB ids (`server/src/vault/otpdev.c`): the NEO, 4 and 5 series, and the Standard, Nano and Edge.
Keys that only have FIDO (*Security Key* and *Bio* series) don't have this mode and are never asked. A YubiKey with OTP turned off shows other
ids and isn't asked either. OnlyKey isn't in the list. **With several of these keys plugged in, the first one found is used**: leave the vault's one.

### 3.3 When it is asked

Nothing in a file says that it needs a key, so:

| The vault | A password that doesn't open it |
|---|---|
| Has once opened here with its password, or with a key or a recovery key of LordOS's | *That isn't right*, at once. No key is looked for, no permission is asked |
| Was opened here with a YubiKey | The key is asked for. If there is none, **that is what is said, never that the password is wrong** |
| Never opened here | If one of these keys is plugged in, it is asked. If not, or if it doesn't help: *that isn't right* |
| Another program saved it since, and the typed password still opens the last copy kept here | The key is asked for: the mode was put on in the other program |

Slot 2 first and then slot 1. An empty slot is known without a touch. The slot that opened it is remembered on this computer.

### 3.4 Saving, and how many touches

The answer is for one salt. If each save had a new one, each save would need a touch, and Passwords saves by itself after each change. So **the salt stays
until another program changes it.** Each save still has a new master seed, IV and inner key. The answer isn't kept: the composite key is, in locked memory,
until the vault is locked, as for any other vault. The writer refuses to write that salt with another key or another cost ("kept-salt").

Phone programs do change the salt at each save, so a vault used in both places comes back with another one every time:

| In a day | Touches at this computer |
|---|---|
| Opening it with the password | one each time |
| Opening it with a FIDO2 key of LordOS's or the recovery key | none of this kind (the FIDO2 key has its own) |
| Any number of changes made here | none |
| The phone saved it while it was locked here | none more than opening it. If it is usually opened with a FIDO2 key, that time it is the password and the YubiKey |
| The phone saved it while it was open here | one, when the person presses to read what is new. Or none: it is read the next time it is opened |
| Ours waited because the phone had saved | none more: they are joined with the one of opening it |

A vault in a cloud account is the same: what counts is each version that another program saved and is read here, however it came.

### 3.5 With LordOS's own ways

LordOS's block (PASSWORDS-KDBX.md 4.1) can be in such a file. It says for which salt it is (version 3 of the block).

| In the file | On this computer | In KeePassXC or on a phone |
|---|---|---|
| Password + YubiKey | both | both |
| … and a FIDO2 key of LordOS's added | both, **or** the FIDO2 key alone | password + YubiKey |
| … and a recovery key | both, or the recovery key alone | password + YubiKey |
| A key file as well, or instead of the password | what the file needs, and the YubiKey | the same |
| LordOS's *key only*, or *password and key* | can't be put on such a vault: both change the file's own password. Said with *something is missing* | |
| Another password, or another strength | the same: it is changed where the mode was made | there |

- **After a phone saved it**, LordOS's ways are for the salt of before. The window offers the password; with it and a touch the ways are made again in that same
  opening, with nothing else to touch. They aren't if the password, or the key's secret, was changed there: then *the other ways have to be added again*, as for
  any vault. The other program says that by the date of the last key change. KeePassXC writes it; `kdbxweb` on its own doesn't, so a program made with it that
  changes only the secret isn't noticed that way.
- A computer with an earlier LordOS doesn't read version 3: it doesn't open the file with its ways, and doesn't break it.
- **Several vaults:** each has its own process and its own note of whether it needs a key. Checked with two, one after the other. Two that ask at the same moment: the second is told to wait.
- **The copies of before** kept on this computer open with the password and a touch, to be looked at, also those from before a phone changed the salt. **Moved to another folder**, it is the same vault.

### 3.6 What it doesn't do

| What | Why, and what to do |
|---|---|
| Join a separate copy that another program saved ("conflicted copy") | It has another salt, so it needs its own answer, and joining asks for nothing. It says that something is missing. Join it in the other program, which asks for the key. (It can't be added as another vault: it is the same one, and Passwords says so.) A copy with the same salt is joined |
| Change a 3.1 file | It opens to be read. Its challenge changes at each save. Convert it to 4 in the other program |
| Safes, the login screen, Backups, Hands, Alma | Not approved, and not there |

### 3.7 The access

1. The typed password doesn't open the file, and 3.3 says that a key is worth asking. `lord-vault` tells `lord-server`, with a number and nothing else.
2. `lord-server` (`sec/brokerotp.c`) looks: it is Passwords, its window is in front, the person is at this computer (screen unlocked, no remote desktop, no agent), no
   restriction, one of these keys is plugged in, and the `usb` permission, asked for as today. One at a time.
3. It asks `lord-sessiond`, which is root (`remote/monitor.c`). That one only listens to the session that has the monitor. It finds the interface by the closed list and by its
   report descriptor (a keyboard, with one feature report of 8 bytes), opens it **only for writing**, looks again at what it opened, and lends the descriptor. At
   most 8 times a minute.
4. `lord-vault` asks the slots and closes it. `lord-sessiond` takes it back: it **revokes** it in the kernel (`HIDIOCREVOKE`), so no copy of it works any more. It does the same when
   the screen is locked, when the session leaves the monitor, and after 75 seconds in any case.

No udev rule: no program of the person's can open that interface.

| Risk | Answer |
|---|---|
| Reading what the key types (one-time codes, a static password) | The descriptor is write-only: `read` fails, and the kernel doesn't let it be changed. Seen in a virtual machine |
| Feature reports can also **configure** the key: write a slot, erase the secret | `lord-vault` has only two ioctls, by their whole number, and one function that makes frames, which takes slot 1 or 2 and nothing else. The only other thing it writes is the report that says *leave it* (0xFF), which stops the blinking and clears the answer. A test tries every command number. **The kernel can't tell the commands apart:** somebody who took over `lord-vault` during those seconds could send others. A slot can have an access code, which stops that |
| A made-up file chooses the challenge | Whoever made the file learns nothing: the answer never leaves `lord-vault`, which has no network, is mixed into a hash, and only opens the file or doesn't. An answer to one challenge says nothing of another's |
| The answer to a file that isn't the person's | The person has to choose that file, type a password and touch the key |
| A key with no touch answers any program that reaches it | It is how the person set it. *Require touch* is worth turning on |
| HMAC-SHA1 | It is what the key does. SHA-1's collisions don't break HMAC |
| Losing the key loses the vault | A second key with the same secret, or LordOS's recovery key, which also opens the file here |

### 3.8 What was tried

| What | How |
|---|---|
| The format, both ways, with a made-up secret: password, key file, both, none; 3.1 and 4.x; AES-KDF, Argon2d and Argon2id | `kdbxweb` 2.1.1, which takes the answer from a function (58 of 58, with the next row's) |
| `keepassxc-cli` 2.7.10 and `pykeepass` 4.2.0 | Only that they still open what is saved with the salt kept, without a key. They can't be given an answer by a program, so **the key's part isn't tried with them** |
| Frames: slow, no touch, empty slot, lies, pulled out | `build/otpkey-test` (771), a YubiKey in software |
| No other command and no other ioctl | `build/otpkey-test`, `build/otpkey-box-test` (604,172 refused, 2 let through) |
| For whom it is asked, and which interface it is | `build/brokerotp-test` (154) |
| Everything above in a vault, with failures at every step | `build/vkdbx-test yk` (562) |
| The kernel's own hidraw, the lending and the revoking, and a vault opened with all of LordOS's programs | `tests/otplend_vm.sh` (25 and 31), in a virtual machine with a virtual key |
| **A real YubiKey, KeePassXC's window, a phone** | **Not yet** |

### 3.9 Trying it once with a real key

For a person, with a key whose slot 2 is free, or whose slot 2 already has this mode. *Setting it up writes that slot.* It doesn't touch the key's FIDO part, its PIN or what is registered
on websites: they are another application of the key.

1. In *YubiKey Manager* or *Yubico Authenticator*, look at the OTP slots. If slot 2 is empty, choose *Challenge-response*, *Generate*, *Require touch*. If it holds something, stop.
2. In KeePassXC, make a **new** test database with a password, and in its security settings *Add challenge-response*. Add an item and save.
3. In Passwords, add that file as a vault. Type the password and touch the key when it blinks.
4. Change an item, lock it, open it again (one touch). Open it in KeePassXC and see the change.
5. Take the key out and type the right password: it has to say that the key is missing, not that the password is wrong.
6. Change something in KeePassXC or on the phone, and open it here again.
7. With a key as it comes from the factory (slot 1 types one-time codes) and a file never opened here, type a wrong password: it has to say that it isn't right, and the key must not type anything.

## 4. KeePass 1 files (`.kdb`)

There is no import: the file is refused as an unknown format. Until there is one: open it in KeePassXC or KeePass 2, which import it, and save
it as `.kdbx`.

What it would take: another reader, some 300 lines, in the importer and only there (LordOS wouldn't write it). A fixed header,
AES or Twofish in CBC, the same derivation with AES as 3.1, and records of a type, a length and a value; the password in Latin-1 or
UTF-8; the groups by level; "Meta-Info" entries to be skipped; one attachment for each entry. All the ciphers are here now. It needs
no permission of any kind. It also needs its own fuzzer and files made by real programs.
