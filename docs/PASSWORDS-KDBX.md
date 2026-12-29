# Passwords on a KeePass file

**Status: built, in LordOS since 0.8.10.5.** The maintainer approved K1 to K6 and K9 on
2026-12-23 (`AGENTS.md`, "Passwords on a `.kdbx`"); not K7, so Mail's private keys stay out of the file, and safes (K8) come
later. Several vaults, each its own `.kdbx`: [PASSWORDS-VAULTS.md](PASSWORDS-VAULTS.md). Not tried yet with a real security key ([PASSWORDS-YUBIKEY-TEST.md](PASSWORDS-YUBIKEY-TEST.md)). Where this file and
`AGENTS.md` differ, `AGENTS.md` wins. What was tried, and with what result, is in section 13. What works with which program, and
what doesn't: [PASSWORDS-COMPAT.md](PASSWORDS-COMPAT.md).

What was asked: the vault is a standard KeePass file (`.kdbx`); Passwords asks where to keep it; a vault can be moved to
any folder later; and today's vault can be turned into a `.kdbx` and moved.

## 1. Summary

| Question | Proposal |
|---|---|
| Format | New files: KDBX 4.1, AES-256, gzip, Argon2id. A file made elsewhere keeps its version (3.1, 4.0 or 4.1), its cipher and the rest of its settings |
| What opens it everywhere | The password, or password and key file. That is all KeePassXC needs |
| Security key and recovery key | They stay. They are kept **in the file's own public part**, where KeePassXC ignores them and keeps them (section 4) |
| Our item types | An entry KeePassXC can read, plus a small note of ours in its custom data (section 3) |
| Who touches the folder | `lord-server`, with bytes that are already encrypted. **`lord-vault` gets no new folder and no new power** (section 6) |
| Changed by another program, open or locked | Noticed before every save and at each unlock, merged entry by entry against the last version both have, never overwritten (section 7) |
| Today's vault | Converted beside it, compared item by item, and kept until the person deletes it (section 9) |
| Session keyring (`login.lvault`) | Stays as it is (section 5) |

Everything about KeePassXC here comes from its public documents or from running `keepassxc-cli` 2.7.10 (Debian 13) in a
test VM. The writer (`kdbxw.c`) and the way items are kept in entries (`kdbxmap.c`) were made from those documents and by
running that program, without reading its code: it is GPL and LordOS is MIT. The older reader, `kdbx.c`, names those programs'
sources as a reference for the format; a comparison made on 2026-12-28 found no code copied from them. Sources are at the end, as [n].

## 2. The writer that exists

`kdbxw.h` keeps the file's whole XML tree and changes only what it is told to, so what we don't understand is written
back. It takes bytes and gives bytes: no path, no descriptor. Checked with KeePassXC in both directions (section 13).

What a program does with things it doesn't know matters more than the format. Observed:

| Something we put in the file | After KeePassXC 2.7.10 saves it |
|---|---|
| Custom data of an entry, a group or the file | kept, also when the entry is edited or moved |
| Public custom data in the header | kept, also after changing the password and after a merge |
| An unknown XML element or header field | **dropped** |
| The order of an entry's attributes | sorted by name |
| Tags | sorted, and separated by `,` instead of `;` |
| Characters XML can't carry, in a protected value | kept (its XML export strips them). Bytes that aren't UTF-8 are replaced, and a NUL cuts the value |

So ours goes in custom data and nowhere else, and nothing may depend on the order. The format's own page agrees: custom
data exists for that, and secrets don't belong in it [1][2].

## 3. What goes where

**The rule: the file is the truth.** Passwords shows a view of the tree and writes back only what the person changed.
An entry it doesn't fully understand is still shown, and its unknown parts are never touched.

### 3.1 The vault

| Ours | In the `.kdbx` |
|---|---|
| Category, built in or the person's, and its tree | A group, nested the same way. The name is in the person's language. Icon, colour and field template: custom data `LordOS_Category` |
| A group made by another program | A category of the person's, with the general template |
| Item | An entry in its category's group. Our 16-byte id **is** the entry's UUID, so a merge knows it |
| Trash | The recycle bin group, which KeePassXC and KeePass also use. The group it came from: `PreviousParentGroup` |
| Deleted for good | Removed, with its record in `DeletedObjects`, so that a merge doesn't bring it back |
| Colours of tags; auto-lock and clipboard times | Custom data of the file, `LordOS_Tags` and `LordOS_Settings` |
| Which saves of LordOS a file comes from | Custom data of the file, `LordOS_Revs`: a random mark for each of the last 64 saves, the newest first, and a hash that says whether another program changed the file after the first one. Nothing in it says who, where or when |
| What the person still has to decide (section 7) | Custom data of the file, `LordOS_Conflicts`: items' ids and hashes, so another computer asks the same |

### 3.2 An item

| Ours | In the entry |
|---|---|
| Title, user name, password, first website, notes | `Title`, `UserName`, `Password`, `URL`, `Notes` |
| More websites | `KP2A_URL`, `KP2A_URL_1`…: KeePassXC's "additional URLs" |
| 2FA code | `otp`, protected, an `otpauth://` address. KeePassXC shows the code. A second one in the same item: an attribute with its label |
| Any other field | An attribute with its label as the name ("Holder"), in the language the item was made in; `LordOS_Item` ties it to the field, so changing the language later breaks nothing. Two with the same label: "Phone", "Phone 2". Hidden, PIN and code fields: protected |
| Tags | `Tags` |
| Favourite | The tag `Favorite`, KeePass's own example for this [3] |
| Attachments | Binaries, same name |
| History | The entry's history, with the date of each version. A file made here is set to keep 20 versions, as today. The file's own limits are respected: `HistoryMaxItems` (-1, no limit; 0, no history; absent, 20) and `HistoryMaxSize`. A version the person is being asked about is never cut. One that differs from the next only in what Passwords doesn't show isn't listed, and stays |
| Created and changed | `Times` |
| "Change every 90 days" | Only in `LordOS_Item`. An entry's own expiry date (`Expires`) is kept as it was, and isn't shown |
| Which field is which (key, type, label, order), the category, archived, the days of the reminder, when the password was changed, attachment types | One custom data item, `LordOS_Item`, in JSON. **Never a value of the person's**: custom data isn't protected in other programs' memory [2] |

What each kind of item looks like in KeePassXC:

| Item | What it shows |
|---|---|
| Internet, apps | A normal login, with its code and its websites. Its browser extension can use it |
| Card | Title, and attributes Holder, Number, Expiry, CVV, PIN; number, CVV and PIN hidden |
| Identity | Attributes and the photos as attachments |
| Wi-Fi | Network, security and password. The QR code is only in LordOS |
| SSH | Host, user, password, and the private key as a hidden attribute. KeePassXC's own SSH agent wants the key as a file: not offered in the first version |
| Licence, API, VPN, database, crypto | Attributes; long values with their line breaks |
| Secure note | Title and notes |

### 3.3 Back again, and what others write

- An attribute renamed in KeePassXC comes back as a field with the new name. One deleted there is gone. An attribute
  added there is a field of the item's, hidden if it was protected.
- If `LordOS_Item` is missing or can't be read, the item gets the category of its group and its attributes as plain
  fields.
- **2FA codes in the older forms** (`TOTP Seed`/`TOTP Settings`, KeePass's `TimeOtp-…` [5], which KeePassXC reads since
  2.7.10 [6]) are read, as the importer does, and left as they are until the person changes the code. The new one is written in
  the form the entry had, unless that form can't say it (`TOTP Seed` with SHA-512): then it goes to `otp`, and the old one goes.
  0.8.10.5 didn't do this: it wrote the code as `otp`, or as `Totp`, whenever anything in the item was edited, and the form the other
  program reads was left only in the item's history. It is put back at the next save of the vault, in silence, and only if the
  code of now is letter by letter the one LordOS would have made from that version: one the person changed stays.
- **An edit writes only what was edited.** Names of attributes, those with nothing in them, their "protect in memory" and the
  numbers of `KP2A_URL_…` stay as the other program left them. (0.8.10.5 wrote all of an item's attributes again.)
- **An entry with the same name twice.** The format has one attribute of each name, but a program can write two. `keepassxc-cli`
  2.7.10 doesn't open such a file; LordOS does, and shows each with its own value. What is done to one is done to that one. When
  a field of the item is edited, the repeated names get a number ("Key", "Key 2"), so that no value is lost; the entry as it
  was stays in its history. When the first one is deleted, the next has its name back. Two attachments with one name are left
  as they are, and removing one removes that one. A file added with the name of one that is there goes beside it
  ("scan (2).png"). (0.8.10.5 put it in its place.)
- **Two entries with the same UUID.** Everything here goes by the UUID, so two with one couldn't be told apart: what is done to one would be done to
  the other. The first keeps it, as in KeePass, and each of the rest gets one of its own when the file is read, in its history too. It is
  made of what the entry has, so it is the same each time and in every computer, and it is in the file from the next save on (`kmap_ids_once`).
- **Passkeys.** KeePassXC keeps them as entry attributes [4]. In 2.7.10 their names begin with `KPEX_PASSKEY_`
  (`…CREDENTIAL_ID`, `…PRIVATE_KEY_PEM`, `…RELYING_PARTY`, `…USERNAME`, `…USER_HANDLE`; seen in the program, its guide
  doesn't list them). LordOS has no passkeys. An item with them shows one line, "Passkey, made by another program";
  they aren't edited, revealed, exported to CSV or searched, and they are always written back.
- Auto-Type, custom icons, colours, `QualityCheck`, group tags, and any other element of any program: not shown, kept, also
  when two versions are merged. A change to one of them counts as a change to the item, and an item that comes from the other version brings its icon.
- An item with more attributes than Passwords shows (512) opens with the first ones, and keeps the rest. A name of an attribute too long for our list of
  fields (200 bytes) is kept as it is.

### 3.4 What doesn't survive a round trip

With only LordOS and KeePassXC on the file, three small things:

1. The order of attributes is put back from `LordOS_Item`; for an item without it, it is the alphabet's.
2. A tag of ours with `,` or `;` in it can't be written as such: other programs would split it. It is written with a
   space and its real name goes in `LordOS_Item`.
3. KeePassXC cuts an entry's history at the file's limits (20 versions, 6 MiB): large attachments use them up.

XML comments are not kept. Of the programs tried only `pykeepass` had one, in the empty file it starts from, and none shows them.
A file's contents that no entry refers to are kept if they came like that; those of an attachment taken off here go.

### 3.5 A file in version 3.1

It stays in 3.1. KeePass 2.57 always writes 4, whatever the file was; KeePassXC 2.7.10 keeps 3.1 until an entry has custom data, a
previous group, or something else only 4 has, and then changes it without a word. So in a 3.1 file:

- What Passwords keeps in an entry or a category (`LordOS_Item`, `LordOS_Category`, the group an item was in before the Trash) goes in
  the custom data of the file, one line each, as `LordOS_In:<id>:<version>:<which>:<name>`. 3.1 has a place for it there, and the other programs keep
  it. When the file is opened they are back in their places, and what is left of an entry that is gone is dropped.
- **No security key and no recovery key:** their place is a part of the header that only 4 has.
- **The password, the key file and the work can't be changed.** Settings → Vault file says that the file is in the 3.1 format and
  offers *Convert…*, which says what it is for and asks first. It writes 4.1 with the same password; the last versions are kept (6.5),
  so the 3.1 one is there. A conversion that fails at any step leaves the file in 3.1.

A 4.0 file stays 4.0 unless it needs something of 4.1.

### 3.6 How much a file may ask for

A `.kdbx` says how much memory and how many passes its derivation takes, and whoever made the file chose them. Passwords accepts what 0.8.10.5
did: up to 2 GiB for Argon2 (`kdf-memory` over that) and 500 million rounds of the older derivation. One that asks for more than 512 MiB, or
for more than 4 GiB of memory times passes, says so before anything is typed, with how much it asks for (`asks`).

Measured with the installed 0.8.10.5, the password typed in Passwords, in a virtual machine with 2 processors, 2 GB of memory and 1 GB of swap:

| The file | It opened in | Least memory left |
|---|---|---|
| Argon2, 64 MiB, 9 passes (what LordOS writes) | 0.6 s | |
| 512 MiB, 2 passes | 2.1 s | |
| 768 MiB, 2 passes | 6.1 s | 627 MB |
| 900 MiB, 2 passes | 10.2 s | 486 MB |
| 1 GiB, 2 passes | 12.7 s | 325 MB |
| 1 GiB, 10 passes | 74.8 s | 304 MB |
| 1.5 GiB, 2 passes | 40.1 s | 39 MB |
| 2 GiB, 1 pass | no: after ten minutes the kernel ended `lord-vault`, and only it | none |
| 227 million rounds of the older derivation (5 s in the program that chose them) | 4.1 s | |

**For later:** stopping an opening that is under way (closing the window doesn't stop it); offering to lower a file's memory from Passwords; and
looking at the memory that is free before starting, which matters most with several heavy vaults opened at once, or on a computer with little memory and no swap.

**A safe's password** (`docs/ENCRYPTED-DISKS.md` 4.4), when the person chose to keep it in Passwords, is an ordinary item of the
category *Safe*, with the safe's file and its identity as fields. It is converted, moved and taken back like the rest, and
"Open with Passwords" works with either kind of vault (`build/safe-vault-e2e`). Nothing the safe needs is only there: its header, with
every way to open it, is in the safe's own file. In a `.kdbx`, other programs show that password to whoever has the vault's, like any other.

**Mail's keys** (category *Mail keys*) are the hard case. Today a private key only leaves as an encrypted backup.
Inside a `.kdbx`, whoever opens the file with its password in another program can see it, as a hidden attribute. It is
the person's key and the person's password, but it changes a promise, so it is approval K7. Two rules go with it:
`lord-vault` keeps refusing it to every LordOS app, as now; and in a file that wasn't made here, a "mail key" is an
ordinary entry until the person imports it with the existing check, or a file someone sends could plant one.

## 4. Ways to open

KDBX has **one** key, made from the password, the key file, or both. It has no list of alternatives, which is what
Passwords has today: password, key file, password and key file, security key, recovery key. The other ways have to lead
to that one key.

| | How | Good | Bad |
|---|---|---|---|
| **A. Password only** | Drop the rest | Simplest | No security key, no recovery key: today's vaults lose both |
| **B. A small file on this computer** | It keeps the file's key, wrapped for the security key and the recovery key | Nothing foreign in the `.kdbx` | **The recovery key only works on this computer.** If its disk dies, so does the recovery |
| **C. The same, inside the `.kdbx`** | In "public custom data", the header field meant for what must be read before the key is known [1] | Goes with the file: a second LordOS opens it with the same security key, and the recovery key works anywhere there is LordOS. Tested: KeePassXC keeps it when it edits, merges and changes the password | Anyone holding the file can see that it has a security key. A program that drops the field drops these ways, not the password |
| **D. KeePassXC's YubiKey mode** (HMAC-SHA1 challenge-response) | The key's answer becomes part of the file's key | KeePassXC opens it with the key too | **Lose the key without a copy of its secret, lose the file** [7]. The answer changes at every save [7], so the key must be in for each one. All keys need the same secret [7]. It needs a programmed slot, and lets `lord-vault` at a second face of the device, the one that types |

**Recommendation: C, with a copy as in B.** The password still opens the file in any program, with nothing else at hand.
The copy, in LordOS's own folder, is there to put the ways back if another program drops them.

A YubiKey 5C NFC is a FIDO2 key with `hmac-secret`, so it works as in Passwords today: plugged in and touched. Its NFC
side isn't used. D isn't offered for LordOS's vaults. A file that another program made so opens and is saved here, since 0.8.10.6 (in development): [PASSWORDS-COMPAT.md](PASSWORDS-COMPAT.md), section 3.

### 4.1 What is written

One item of the public custom data, `LordOS_Slots`:

```
u8 version = 1 | id[16] | wrap of the file's key by the ring key (nonce[24], 32 bytes, mac[16])
u8 count (at most 16), then for each way:
   u8 type (security key, recovery key, key file) | u8 flags (PIN used) | salt[32]
   | u8 length, credential id (security key) | wrap of the ring key (nonce[24], 32 bytes, mac[16])
```

- **The file's key** here is the 32 bytes KDBX calls the composite key: what comes out of the password and key file
  *before* Argon2. It doesn't change when another program saves the file.
- **The ring key** is 32 random bytes. Each way opens the ring key; the ring key opens the file's key. A copy of it is
  inside the encrypted part (custom data of the file). So a key can be added without touching the others. A ring key wraps
  **one** file key and never another, but for the case of version 3, below.
- **Taking something away makes a new ring key.** Whoever has an old copy of the file and the old password, or the lost
  key, has the old ring key. If it stayed the same it would open everything saved later. See 4.3.
- Wrapping is what `.lvault` does: XChaCha20-Poly1305, a key derived with BLAKE2b from the `hmac-secret` answer or from
  the 200 bits of the recovery key, bound to the id, the type, the flags, the salt and the credential.
- The names people give their keys ("Blue YubiKey") are inside the encrypted part.
- **Version 3** is version 1 with 32 bytes more after the wrap of the file's key: the salt of the file's derivation. It is only for a file whose own key has a YubiKey's answer in it
  (PASSWORDS-COMPAT.md 3). There the file's key is good for that salt and no other, so who saves the file has to keep the two together. When another program saved it with another salt, and
  the same password and key open it, the same ways are wrapped around the new file key: it is the one case where a ring key wraps a second one, because what the person knows and has is the same.
  A LordOS from before doesn't read it, and so can't save the file with a salt that doesn't go with its key.
- It is read before anything is authenticated, so it is bounded and fuzzed. Once the file opens, KDBX's own HMAC covers
  it.

### 4.2 Cases

| Case | What happens |
|---|---|
| Password changed in KeePassXC | The security key gives the old key and the file refuses it. Passwords asks for the new password, and then for a touch of each security key to keep. There is a new ring key and a new recovery key, and the versions kept here are removed, as in 4.3. Until that is done the password works and the ways don't, and Passwords says so. **They aren't put back by themselves:** whoever has an earlier copy and the password from before has the old ring key, and changing the password there may be meant to keep them out |
| KeePassXC changes how much work a password takes | Nothing: the ways lead to the key before that work |
| Someone changes or removes the block in the file | The file doesn't open, with the password either: KDBX signs its header. It is the same as changing any other byte, and the last copy here opens. It can't make another password or key work |
| A program that has the password drops the block, and the password is the same | Our copy puts it back. It is used only when the file has no block: one that is there and lacks a key is right, that key was taken off on another computer |
| The file's block and our copy disagree | The file's is used, if the ring key inside the file opens it. If neither does, the ways are added again, and it is said |
| A vault with no password, only a security key (possible today) | KDBX needs something: the recovery key is the file's password. In KeePassXC, that is what to type, as printed, with its dashes |
| Password and key file together | KeePass's own way of adding them, so KeePassXC opens it with both |
| A key file as an alternative to the password | One more way in `LordOS_Slots`. In KeePassXC, the password |
| **A security key is lost or stolen** | *Remove*: 4.3 |

The security key is *another* way in, not a second lock, except in the mode of 4.4, where the vault needs its password and one of its keys. A password with
a key file, both, is the file's own.

### 4.3 Changing how it opens

A new password, a way added or taken off, a new recovery key, the ways put right after another program changed the
password, more work per try, and converting all go through one function each side of the same rule
(`vault/vkdbx.c`, `change_keys` and `kd_create`): **everything or nothing**.

1. The person shows who they are: the password, or a touch of a key the vault already had. A key added in this session
   doesn't count, also after locking the vault and opening it with that key, so somebody who finds the vault open can't add
   theirs and go on from there. It counts from the next session. `lord-vault` remembers those keys while it runs, from before the
   change is written, so one whose save wasn't confirmed is among them. If it ends and another one starts in the same session
   (`lord-server` tells it), what the first one knew is lost: then no key counts, and only what the file itself opens with
   does: the password, or the recovery key when there is no password. Typing the password
   another program put on the file counts only if the file has really stopped opening with the one it had. The file read this way
   must be this same vault (7.4); a different vault that happens to open with the typed key is refused, not merged.
2. If something is taken away, each security key they want to keep is touched. The ones that aren't at hand are dropped,
   and the sheet says which before going on. There is always a new recovery key. (In a vault that needs both, the ones that aren't at hand go on: 4.4.)
3. The new file is written beside, read back from the disk, opened with the new password and with each way, and
   compared. Then it takes the vault's place in one rename.
4. Only then is the answer given and the recovery key shown. If it was never seen (a power cut), the next unlock says so
   and offers another.

It never waits: with the disk missing, or with changes from outside to take in first, it is refused. Any failure leaves
the file, our copy and what is open as they were.

**What no one can prevent:** a copy of the file made before still opens with the old password or the removed key. The
sheet says it. The older copies LordOS kept are removed, except those of 6.5, which are told.

**A recovery key replaced, or a key taken off, with the same password.** The file's key comes from the password alone, so it
stays the same. Somebody with **the old key and an earlier copy** gets the file's key from that copy, and it opens the vault as
it is now and as it will be, until the password changes. What the new ring key does guarantee: the old key opens nothing in
the files saved from then on, for whoever doesn't have an earlier copy, and it isn't in the copies LordOS keeps here. So the
sheet says it in those words, and has **Change the password too**, which does both things in one step. With a vault that has no
password, the recovery key *is* the file's password, and a new one changes the file's key.

**With both needed (4.4).** The file's own key is the recovery key, so each change above but adding a key makes another, and an earlier copy with the old recovery key
doesn't lead to today's file. The exception is the recovery key as proof: it serves for choosing a new password, when that or the keys were lost, and for nothing else.
To begin or to end it, the password has to be another, because the copies of before open with it alone.

**Mail's key.** The random key that opens `mail-<id>.lvault` (section 11, K7) is inside the encrypted part, so an earlier copy
and the old password show it too, and it stays the same when the password changes. The file it opens never leaves LordOS's own
folder: whoever can read that folder and has an earlier copy could read Mail's private keys. It isn't changed because an
earlier copy of the vault, put back from a backup, would then find Mail's private keys closed for ever. A `.lvault` with a new
password is in the same case.

A vault can have **more than one** of these files: two computers that each made theirs before they shared the vault, or a vault put
back from before the first one. So `mails`, in the encrypted part, is a list, with one id and one key for each file, up to a limit. A merge joins
the lists, and no key is ever replaced by another. A `mail-<id>.lvault` in LordOS's folder that this vault has no key for, and that no other
vault here is known to have made, isn't touched: Passwords says that it is there and that the version of the vault that opens it may be among the kept ones.

**Which key is which.** A key is added with the name of its model, and with a number when the vault has a way by that name already: *YubiKey 5C NFC*,
*YubiKey 5C NFC (2)*. Names already in a file stay as they are. In a list, rows with the same name and the same day show the time too. The row of the key
that is plugged in says *connected now*. That isn't in the file: `key-state` with `whose` asks the key whether it has each of the open vault's credentials,
with `up` false, so without its PIN or a touch. It is asked when the list opens and when a key comes or goes, and only if the person has already let
Passwords use keys. No row is marked when several keys are plugged in, or when the key doesn't answer without its PIN.

**What can confirm a change.** A way that was added in this session opens the vault and doesn't show who is there (`new-key`), and where both are needed the key that is being
taken off doesn't either. `status` says which ones were added (`fresh`), and the sheet that asks for proof doesn't offer them, whatever was used last; if the key that is plugged in
is one of them it asks for another one, and not for its PIN. When none is left, the sheet says how to go on: with the recovery key, by changing the password.

### 4.4 A password and a security key, both

*In development (0.8.10.6). Approved by the maintainer on 2026-12-28 (AGENTS.md, "The same for Passwords and Backups", U2).*

A vault can ask for its password **and** one of its security keys. KDBX has one key and no program but LordOS knows this way, so the file's own
password becomes the **recovery key**, and what LordOS opens is a block of version 2. The code: `kways.c` (the block) and `both.c` (one way of it, shared
with the safes). `tests/kways_vectors.py` makes a block from these rules alone, with no code of LordOS, and `kways-test` opens it.

```
u8 version = 2 | id[16] | wrap of the file's key by the ring key: nonce[24], 32 bytes, mac[16]         bound to "LordOS file key1" || id
u64 change | the password's Argon2id: u32 KiB, u8 passes, u8 lanes, salt[32]                           numbers with the highest byte first
u8 count (1 to 16), then for each key:
   u16 length | token | wrap of the ring key: nonce[24], 32 bytes, mac[16]                             bound to "LordOS ring key2" || id || KiB .. salt || token
token = u8 2 | u8 PIN used | u64 change | pk[32] | E[32] | check[32] | salt[32] | keep[32] | credential id (1 to 255 bytes)

hs      what the key answers (hmac-secret, 32 bytes) to the token's credential and salt, for Passwords' own relying party
sk      BLAKE2b-256(key hs, "LordOS safe both 2 x25519\0");  pk is its public half
a       BLAKE2b-256(key hs, "LordOS safe both 2 auth\0"), its secret half
e, E    an X25519 pair made each time the way is locked. e is forgotten at once
K       BLAKE2b-256(key S || a, "LordOS safe both 2\0" || E || pk), S = X25519(e, pk) = X25519(sk, E). An S of zeros is refused
P       Argon2id version 0x13 (password as UTF-8, salt, KiB, passes, lanes), 32 bytes. One for the whole block
s       BLAKE2b-256("LordOS way both 1\0" || base64(K) || P)
wrap    of the ring key: with BLAKE2b-256(key s, "LordOS way both\0" || the token's salt)
v       BLAKE2b-512(key the ring key, "LordOS vault both 2 check\0")
c       BLAKE2b-256(key v, "LordOS safe both 2 check\0")
check   BLAKE2b-256(key c, "kdbx" || id in hexadecimal || u8 0 || the password's salt || the token up to E || salt || a || credential)
keep    a XOR BLAKE2b-256(key BLAKE2b-256(key v, "LordOS safe both 2 keep\0"), check)
```

Every wrap is XChaCha20-Poly1305 with a random nonce. `\0` is a byte of zero.

**Rules of the block.** All its ways are of this kind and of one `change`. No two have the same credential or the same `pk`. The cost is at least
8 KiB for each lane, and at most 512 MiB, 16 passes, 8 lanes, and 4 GiB of memory times passes. Anything else isn't a block, and neither is one with
something after its end. A new way is never locked at less than 19 MiB and 38 MiB times passes: a file that says less opens, and asks for a new password
before a key is added or taken off. A block never goes from this kind to the other by losing its ways: it is only made whole.

**Opening a way** is three things: the wrap gives a ring key, that ring key made this token (`check`), and the `a` in it is this key's. The second is there
because the wrap's cipher doesn't commit to its key: one wrap can be made that several passwords open.

**What is made again, and when:**

| | Ring key | File's key (a new recovery key) | Password's salt |
|---|---|---|---|
| The mode begins or ends, or the password changes | yes | yes | yes |
| A key is taken off, or replaced in place | yes | yes | no |
| A new recovery key | yes | yes | no |
| A key is added | no | no | no |

A key's salt and `pk` stay the same through all of it, so one answer of the key, had by somebody who could read it (a device between the key and the
computer), goes on being that key's until it is taken off and added again.

**A key that isn't at hand goes on opening it** when the vault needed both and goes on needing both (docs/UNLOCK-METHODS.md, U3). The new wrap for it is made with its
`pk` and its `a`, so nothing is asked of it. Two conditions, and both are needed: it is one this computer knows (below), and its `check` is good. The window
lists every key with *Goes on working* or *Remove this key*:

- **One that is removed** isn't among the new ways: `lord-vault` looks for its credential and its `pk` in what it made before writing it. It can't be the one that
  confirms the change either (`key-out`). It is asked whether it is the one plugged in without its PIN and without a touch.
- **One that this computer can't check** (it doesn't know it, or what it knew is gone or damaged) has to be touched, or removed. If neither is said, nothing is made, and the answer
  names it (`keys-away`). None is dropped in silence.
- **At least one key is tried with the password from now on**, before the new file takes the vault's place: one that was shown to prove who is there, touched, or made for
  the change. If there is none, the change is refused before anything is written (`need-key`), and the sheet asks for one of those that stay. A forgotten password
  is the exception: who proved it with the recovery key may have no key at hand. Then what is checked is that the new recovery key opens the new file. The sheet says that
  none of the keys has been tried with the new password, and has a button to try one that is here. A key is tried when it is saved, not when it is touched.
- **What was chosen is about the keys that were on the screen.** An id that isn't one of the vault's any more is refused (`changed-now`), never passed over.

Where it doesn't apply, each key is touched, or goes, after it is said: when the mode begins or ends, when the password was changed by another program, and in a vault that opens
with the key alone or with either, whose ways have nothing public that a new wrap could be made with.

**How many.** Fifteen keys, so that the list, which has the recovery key too, shows every one of them: they can all be seen, asked for and taken off. The ones that stay without being touched
count. One more is refused (`too-many`) before it is touched, and before anything is written. The block itself can hold sixteen: a file that has them opens.

**The password is another** when the mode begins (`same-password`). A copy of before opens with the old one alone, so it would say whether a guess is right. It is compared
with today's and with no other: nothing is kept of the ones before. If the vault once opened with that password alone, an older copy says whether a guess is right. When the mode ends
it can be the same: the copies of before ask for the key too.

**What was shown is for that password.** If the file that is taken in while the vault is open has another password,
what the person had shown to change it no longer counts, and is asked for again (`prove`).

**When another program or another computer changed how it opens** while it is open here, the status says it (`otherKey`), and whether that file says that it asks for both (`otherBoth`).
The sheet then asks for the password and a key, with the recovery key and the others as other ways. What opens it is what its own cipher takes, never what the file says.

**What this computer remembers.** The check says that whoever made a token had opened the vault once. It can't say that they are its owner: it may be somebody
it was taken away from since. So `v-<id>/known` keeps, for a vault of this mode only, the block's id, a hash of the file's own key (made from a recovery key:
200 bits, never a password), and a hash of each way (PIN, salt, `pk`, credential). It is written when this computer makes a change, the first time the vault
is opened here, and when the person says that a change was theirs. Then:

- **Before anything is typed**, a file that no longer asks for both (`both`), whose block is another (`another`) or that has a way never seen here (`added`) is
  told. One that says nothing of its ways, or nothing that can be read, is `another` too: a file with a password and no more is the easiest to put
  there. `unlock` refuses with `asks-less` unless the person says to open it anyway. Their yes is for that file: the status gives `lessMark`, a hash
  of what was said and of the file's whole header, and `unlock` takes it back as `anyway`. It is made again of the bytes that are being opened, and any
  other file is asked about again. `prepare` with `rekey` takes it the same way, as `sure`.
- **Once open**, that file, or one whose own key is another although its block looks right, can only be looked at. Nothing of this computer goes in it: no
  save, no waiting change, no joining with the version kept here. "It was me" (`ways-mine`, only a person who is at the computer) makes it known, and the
  vault is opened again. "It wasn't me" closes it. If all there was is a key more, the vault is still theirs: it opens as ever, and the next change of how it
  opens leaves that key out.
  If another program had only dropped the block, its own key is the one that is known: the vault opens to stay, and the block is put back.
- **The recovery key is always one of the ways offered** for such a file, whatever the file says of itself.
- **While it is open here**, a file with another key isn't joined until they say that it was them (`ways-ask`).
- A file of the other kind (`.lvault`) in that place is never opened as the vault.
- **A change made here** is noted before its file takes the vault's place (`known-next`: a hash of that file's header, and what is to be remembered with it),
  so that a power cut right after it isn't taken for somebody else's change. It is taken only for the file with that very header, and it goes only once what it says has
  been written in `known`.
- **A new recovery key that nobody saw**, because the power went after its file took its place and before it was shown, is said the next time the vault is
  open, with a button to make another. The one from before no longer opens it.

With nothing remembered, as on a computer that sees the vault for the first time, nothing is said: it can't be known.

**What it can't notice.** `known` and `known-next` are plain files of the person's account, with no seal. LordOS's apps can't write there, but a program that runs as the
person can change or delete them, and then nothing is said. It could do as much with the vault's file. It is so for the safes as well.

**A key that has just been made isn't asked again.** Its answer of that moment is what locks its way, and the new file is opened with that one. A key that answered something else then and not later would
say *Added* and not open: the recovery key does.

**What it has to resist.** Somebody who has:

| | Must not get | Why |
|---|---|---|
| **A.** the file, and guesses passwords | whether one is right | `K` is 256 bits that only the key or `e` give. Nothing else in the file may depend on the password: no other way, no copy of the block of before, no check value of `P`. In this mode the file's own key has nothing to do with the password. The exception is an older copy that the same password opens alone: that is why it has to be another |
| **B.** the file and the password | the vault | the same |
| **C.** the file and a key (with no PIN, or its PIN known) | the vault, except by guessing the password at one Argon2id for each guess | nothing can make it dearer than that. One answer of the key is enough for all the guesses, and it lasts until that key is taken off |
| **D.** an earlier copy, a key that was taken off, and the password | anything saved later | each taking off makes a new ring key and a new file's key. The earlier copy still opens. Who opened the vault once knows each key's `a`, and can put in the file a way of theirs or a whole vault of theirs: F |
| **E.** a copy from before this mode, with what opened it then | anything saved later | the same. That copy opens as it did, and the sheet says so. The older copies kept on this computer are removed, as in 4.3 |
| **F.** a way to change the file, to put a public half or a whole vault of theirs in it | that the next change locks a way for them, or that the person saves in a file they can read | who never opened the vault doesn't know `a`: nothing they lock opens with that key, not even to try one password. Who did can make all of it, KDBX's own HMAC too: this computer says that it isn't the vault it knew, and nothing goes in it until the person answers. On a computer that never saw the vault this isn't noticed |
| **G.** the same, with a token, a salt or a cost of another moment or another vault | that it opens, or that it is locked again | the check covers the id, the salt and the token; the wrap covers those and the cost. A whole earlier file, untouched, can't be told by the block: `vkdbx.c` tells it by its version |
| **H.** a file of theirs that the person opens | the password or the key's answer; more memory than lord-vault has; a crash | nothing made from them leaves the process; the bounds are looked at before anything slow; the reader is tried with garbage |
| **I.** an open vault left alone | to add a key of theirs, or take the others off | 4.3, step 1: a proof of who is there. A key added in this session isn't one |
| **J.** a large quantum computer | more than in C | X25519 falls. With the file alone `a` is still missing; for somebody who opened the vault once, the password with its Argon2id is what is left. A way of a password alone or a key alone doesn't rest on X25519 |

**The order when opening.** The key first: its answer says at once whether it is one of this vault's, and nothing about the password. Then Argon2id. So
that a password is wrong is only ever told to somebody who has the key.

## 5. The session keyring stays

`login.lvault` is not part of this. It opens with the login password without anyone asking, holds other apps' tokens
and the sealed items no app may see, and is written often. In a KeePass file, all of that would be readable in another
program, and every write would cost a password derivation. No reason found to change it.

## 6. Where the file can be, and who writes it

Today `lord-vault` gets one folder at start, and Landlock closes everything else for good: a folder handed to it later
can't be used. For a folder the person chooses, three ways:

| | New power | Problem |
|---|---|---|
| Start `lord-vault` with the chosen folder too | Read and write everything in it and below | With the vault in Documents, the process that reads hostile files could change every document. Moving means starting it again |
| Keep the file in our folder and put copies in the chosen one | None | It isn't what was asked: two files, and the other program changes the copy |
| **`lord-server` reads and writes the file; `lord-vault` only sees bytes** | **None for `lord-vault`** | `lord-server` learns to save one file with care |

**The third.** `lord-server` already runs as the person and already writes in that folder for Files. It gets no secret:
the bytes are encrypted before they reach it. This is how a vault is imported and exported now.

### 6.1 Saving

1. `lord-server` makes an anonymous memory file and hands it over. `lord-vault` writes the whole `.kdbx` in it, opens it
   again, compares it with what is in memory, and answers with its size and SHA-256.
2. `lord-server` seals it, checks both, and that it begins like a KDBX 4 file.
3. It writes `<name>.lordos-tmp` in the same folder (new, only the person can read it) and syncs it to the disk.
4. It **swaps** the two names in one step and looks at what came out. If that isn't the file Passwords last read or
   wrote, someone changed it in between: nothing is lost, the two are merged (section 7) and saved again.
5. It syncs the folder. The last four versions, the one of now included, are kept in `v-<id>/kept` (6.5). For a vault
   inside a safe, they will have to stay in the safe.

A power cut leaves either the old file or the new one, whole, and at most a leftover temporary file, removed next time.
Disks that can't swap names use rename after a last check, with a gap of microseconds. Which ones can is measured in
stage 2.

**Each save derives the key again**, because the format asks for a new salt every time [1]; KeePassXC does the same. It
is done in its own thread, for the *next* save, as soon as the vault opens, so pressing Save doesn't wait. Two saves in
less than half a second do wait: a change is never answered as saved before it is.

### 6.2 Which places

| Place | |
|---|---|
| A folder of its own in the home, `~/Passwords` | Suggested |
| Any other folder of the person's, on this computer's disks | Yes |
| A USB stick or another disk | Yes, with a note: Passwords only opens with the disk connected. On FAT and exFAT, whoever has the stick can copy the file |
| A folder another program synchronises (Nextcloud, Dropbox, Syncthing) | Yes, with a note: changes made on two computers are merged, and the service sees the encrypted file. Not with that service's app from the Store: a Flatpak app doesn't see the vault (6.4) |
| Inside an open safe (`docs/ENCRYPTED-DISKS.md`) | **Refused** (`js_vault.c`'s `in_safe`), when it is chosen and again when it is used. A safe closes by itself when the screen locks, and a safe whose password is kept in the vault inside it could never be opened with it again. Doing it well (the safe waits for Passwords, and a vault never goes in a safe whose password it keeps) is K8, not approved |
| LordOS's own cloud folders, network shares | Not in the first version. A save there is done later, by someone else, and can fail after it said yes. The sheet says why and suggests a synchronised folder |
| `/tmp`, the Trash, folders of the system or of other people, folders shared with Android or the network, the Backups disk | Refused |
| Loose in the home folder, outside any folder | Refused: a folder can be closed to other apps, and the home can't (6.4) |
| A folder shared with a machine, running or not, to read only too; one inside it; a machine's or a group's Transfer folder | Refused, when it is chosen and again when it is used (`vm_dir_shared`). One that *holds* a shared folder is fine: a machine sees nothing above what it is given |
| A folder open to other computers (Settings → Sharing → Folder sharing), or one inside it | Refused while it is being served, when it is chosen and again when it is used (`sh_dir_served`). With sharing off or paused it is accepted, and then that folder isn't served any more ([FOLDER-SHARING.md](FOLDER-SHARING.md) section 7) |

### 6.3 Missing

Passwords never makes a new vault because the old one isn't there.

```
┌ Passwords ───────────────────────────────────────────────┐
│                        🔒                                │
│          Your vault is on "PENDRIVE"                     │
│     That disk isn't connected to this computer.          │
│                                                          │
│                   [ Look Again ]                         │
│   Open the last copy (22 December)    Choose another…    │
└──────────────────────────────────────────────────────────┘
```

The last copy opens to look and copy, not to change. If the disk goes away while the vault is open, it stays open and
usable, with a bar: "Not saved: PENDRIVE isn't connected". If it has to lock, the changes wait, encrypted, in LordOS's
folder and are merged when the disk is back.

### 6.4 Protecting it from other apps

One function answers "is this the vault, or does it hold it?" (`fsops_vault`, `fsops_vault_holds`). It goes by what the
file is (device and inode) and by its name, so a link, another name of the same file or `V.KDBX` on a FAT stick don't get
past it. Every way to a file asks it:

| Way | What happens with the vault's file, its temporary, and LordOS's own vault folder |
|---|---|
| Files and `lord.fs`: read, write, open, preview, thumbnail | Refused. The name, size and dates are told: Files shows the folder it is in |
| Rename, move, Trash, delete | Refused, for the file and for the folders it is in |
| Copy | The file is refused. **A folder that holds it is copied without it, and Files says so.** Today a `.lvault` could be copied by hand; the way to have a copy is Passwords → Export |
| The system's Open and Save dialog of another app, and a photo's or video's | Refused (`brokersrv_pick_path`) |
| Folders lent to Flatpak apps | A folder that holds it isn't lent. One lent before stops being lent the next time the app starts |
| A Flatpak app allowed to see the whole home folder, or other disks | The **folder** the vault is in isn't in what it sees, nor the one of the vault from before a conversion or a move, on any disk (`fsops_vault_cover`, `sandbox.h`'s `hide`). It gets "permission denied", so an app that synchronises doesn't take it for a folder that was emptied |
| Folders shared with a machine | A folder that holds it isn't shared, not to read either. Looked at when it is shared and at every start |
| Folders shared on the network | A folder that holds it isn't shared, not to read either. Root looks when it is shared and at every start of the service (`share/shfolder.c` `shf_vault_hit`) |
| An AI agent (Hands) | Passwords is the person's alone, and choosing where the vault goes is refused on its input |

**Why the folder and not the file.** Every save puts another file in the place of the vault, and what covers a file is lost with
it: an app that was open would see the vault after the next save. The folder stays closed. Nor is there a list of files that
somebody could fill with names like the vault's.

- **A folder with other things in it** (Documents, say) is closed to Flatpak apps too, all of it. Passwords says it when that
  folder is chosen, and suggests one for the vault alone. "Open with" gives such an app a copy of a file from there, the way
  LordOS already lends files from folders the app can't write to; on another disk, where nothing is lent, it says why the file
  isn't opened. The app's own Open dialog can't reach what is in there.
- **Loose in the home folder:** refused as a place. The home can't be closed to an app that keeps its own data inside it. If a
  vault were recorded there all the same, no Flatpak app starts.
- **A folder that is moved** isn't followed. LordOS knows where the vault is by its path, and an app can't move the folder that is
  closed to it, nor one in the home, which is read-only to Flatpak apps. But one that can write in a folder *above* that one
  (the vault in `Documents/Work/Keys` and the app allowed to write in Documents, or on another disk) can move `Work`, and the next
  time an app starts it sees the vault's file there. It is encrypted, and Passwords says at once that it isn't where it was.
  `~/Passwords`, the suggested folder, isn't in this case. Not starting apps when the folder is missing would also stop them
  when the person renames it or unplugs the disk.
- What an app sees is made when it starts. One that was open when the vault was put in a folder sees that folder until it is closed.
  So does any app if the same disk is also mounted somewhere else.
- **An app from the Store that synchronises that folder can't read it, so it doesn't synchronise the vault.** The service's own
  package, outside Flatpak, does.

It doesn't stop any other Linux program the person runs. It can read the file, which is encrypted, and delete it, as anything
of theirs. The kept versions are for that day.

### 6.5 What is kept here, and what can be removed

Each vault has an **identity**: 16 random bytes inside its encrypted part (`LordOS_Vault`). What LordOS keeps of it is in
`~/.local/share/lordos/vault/v-<identity>/`: the last versions (`kept`), changes that couldn't be saved yet
(`pending….kdbx`, encrypted with the vault's key), a copy of the wrapped keys (`ways`), the hash and the mark of the last version
that was here (`last`), the way it was opened with the last time, one word (`lastway`,
[UNLOCK-METHODS.md](UNLOCK-METHODS.md) 4.4), and which of Mail's files are its own (`mail`). Nothing outside that folder
is read, joined or removed for it, except a copy that the person picks to join (section 7), which is only read.

| | |
|---|---|
| A file another program made | It is given an identity here when first opened, and has it inside from its first save. A file put in its place that carries an identity of its own is the same vault when its root group is ours; its identity is then adopted here and used from then on (7.4). One with a different root group isn't the same vault |
| The same vault in two places | It is one vault. LordOS keeps the one it was last told to; the other file is a copy, left alone. Changes that waited go to the one it keeps |
| An old copy put back, from a backup or by a service | What waited is joined. The later version LordOS had is set apart (`later-…`), isn't counted among the last ones, and can be opened or joined |
| Changes of another vault that were never saved | Never joined or removed. The person is told, with the file's name |
| A file that asks for something to be removed | Nothing in a file can. The note that a cleaning is due is in our folder |

**Every operation of `vkdbx.c`, `vplace.c` and `vfile.c` that removes, overwrites or renames a file.** The rule: no
secret that is only there.

| What | When | Why nothing is lost |
|---|---|---|
| The vault, swapped with the new version (`save`) | The version that comes out is the one last read or saved | It goes to `kept` before the temporary is removed. If it is another program's, it goes back and is merged |
| The same on a disk that can't swap (FAT) | Looked at just before | The known version is in `kept` first. A program that writes in that very instant is overwritten: **the only gap, and it can't be closed on those disks** |
| A temporary left by a cut (`tmp_settle`) | No swap was under way, or it is what was being written, or the version before | Otherwise it is another program's: put back in its place, or left beside as `<name>.kdbx.1.kdbx`, which no other app may touch, and Passwords says so with a button to open it |
| A new file (`new`) | Never over one that is there | |
| A new file that didn't pass its check (`undo`) | It has exactly what we wrote, and isn't the vault yet | The vault is still the one of before |
| The vault's old place, after moving (`use`, "drop") | Its bytes are the ones read back from the new place | They are also in `kept`, with the `.bak` |
| The vault from before a conversion (`old-delete`) | The person asks and confirms, and the one of now is there | It is what they asked |
| The oldest of `kept`, over four | A newer version was just kept | Each was the base of the next. A later version than one put back is set apart and not counted. At an unlock that has to put back what was written over, the file found counts as a version only **after** our last one is in it again: a power cut in between used to be able to push our last one out |
| `kept`, after taking away a password or a key (`forget`; what is due is in the list `v-<id>/forget`, one line per removal, and each one leaves it only when the cleaning is confirmed) | Only this vault's, and only when the version of now is among them. lord-server cleans the copies of the vault it has in that place, so it is told first which one that is; if it can't be, nothing is cleaned and the note stays. The request names the vault, and one that isn't the one there, or no name, is refused | It is what they asked. One set apart as later stays, and is told |
| `pending….kdbx` overwritten | By the open vault that wrote it | All of it is in the new one |
| `pending….kdbx` removed | The vault's file, read again, holds the same as what is open, which has it joined | It is in the file |
| Our copy of the ways, removed | It can't be rewritten and is of another ring key | It isn't a secret of the person's, and it is wrong |
| The note of a cleaning; the note of a swap; the note of the place | When done; the place, by writing another first | They hold no secret |
| `mail-….lvault`, after a conversion that failed | Made by that same conversion | The keys are in today's vault |
| Any other `mail-….lvault` | Never, not even one that no vault here has the key of | It is told |
| `.lvault` and its `.bak` (`vf_save`), as always | | The version before stays as `.bak` |

Creating a vault never writes over one: a request could ask for it (`replace`), nothing used it, and it is gone.

**There is none, or it can't be read now.** Only the system saying that the file doesn't exist (`ENOENT`) means that there is no
vault. Anything else (its permissions, too many open files, a damaged file, a record of the place that can't be read) is
"unreadable": no first run, no new vault or keyring made over it, and Mail is told `vault-unreadable`, not `no-vault`, which is
what lets a message go without a signature. A disk that isn't there is a vault that is locked (6.3).

## 7. Changed by another program

KeePassXC, a phone or a synchronising service may write the file while Passwords has it open.

**There is no lock file.** The request was "as KeePassXC does", but KeePassXC removed its own in 2.3.0 (2018) [8]
(`keepassxc-cli` 2.7.10 leaves none beside an open file; `kpcli` 3.8.1 makes `<file>.lock` and leaves it if it is killed. LordOS neither reads
nor removes it). KeePass 2 doesn't rely on one either: it checks at saving
time and offers to synchronise [9]. A lock file also travels with synchronisation and stays behind after a crash. So:
watch, check before saving, and check again at the swap.

| Passwords is | The file changed | What happens |
|---|---|---|
| Locked | It comes from our last version | Nothing: the next unlock reads it |
| Locked | It doesn't: it was written over ours by a program or a service that hadn't seen it | At the unlock, our last kept version is merged with it, and the result is saved. With nothing in conflict, nobody is asked |
| Locked | The same, and our last version can't be opened with what opens the file (its password was changed elsewhere, and the ring key isn't in it) | It is set apart (6.5), and Passwords says so |
| Open, nothing unsaved | Same key | It is read again, with a line: "Updated from the file" |
| Open, with changes | Same key | Merged, then saved |
| Open | The key is another | "The password was changed in another program": asks for the new one, then merges |
| Open or locked | Cut short or damaged | A service may be halfway: waits and tries again. **Nothing is written over it.** Then offers the last copy, or saving under another name |
| Open or locked | It is, untouched, an earlier save than the last one seen here | Says so, and doesn't undo it: it may be a backup put back on purpose. The later one is kept apart (6.5), and can be opened, or joined with one press |

### 7.1 Merging

**The rule: nothing a person typed disappears without being in the result, or in the item's history and told.**

A merge has three versions: the file's, ours, and the **base**, the last one both come from. LordOS keeps a summary of each version it read or
wrote (a hash of each item and group, with its place and its past; no secret), and a file says in `LordOS_Revs` which saves it comes from. So the
base isn't guessed: it is the newest version of ours that the file has seen. One that another program changed after a save counts only
if what it changed is seen in the file.

By item, which is always one version whole, never the user name of one and the password of the other:

| | Result |
|---|---|
| Only one side changed it since the base | That side's |
| Both did, or there is no base, and one version is in the other's history | The one that has the other in its history is the later |
| Both did, and neither has the other | **Asked.** The one with the later date stays as current meanwhile, the other goes to its history, with the past of both |
| The two differ only in what Passwords doesn't show | The one that has it. If each has something of its own there, it is asked |
| Gone there, with its record in `DeletedObjects` or with a base that says so, and not changed here | Deleted |
| Gone there and changed here, or the other way round | It stays, and it is **asked** |
| Gone there, and nobody knows whether whoever deleted it had seen what it has now | In the Trash, and told |
| Its place (category, Trash) | Apart from what it holds: the side that moved it. If nobody knows, out of the Trash |
| Its category went to the Trash while the item was being changed | Back where it was, or in the general category, and told |
| Settings, tags, names | By value, with the same base. The tags of both |

**Clocks decide only which of two versions stays as current while the person is asked**, and what the date of a past version says. A computer
whose clock is years off loses nothing and reverts nothing. The same item can be asked about more than once, against different versions, and
each question names its own.

KeePassXC and KeePass merge two versions, by dates [4][10]; what they write is understood here, and they read what we write. LordOS doesn't do as they do
because dates alone aren't enough: with a service that copies files, the one that arrives last is often the older one.

It could have been by field. In the stories of `build/kdbxmerge-test`, about 5 of each 100 questions are about two versions that changed different fields.
Those are asked too: a new password with the user name of before is an account that doesn't open, and nobody would be told.

### 7.2 Written over without having been seen

Another program may have read the file before our last save and write it after; a service that synchronises does it whenever it is late. The file
then doesn't have our last mark, and what is missing from it is ours: put back and saved, with nobody asked unless both changed the same. It is the
same with Passwords open and **locked**, which is the usual: then what is compared is the last version kept here.

**Except when the file is an earlier save exactly as it was,** with nothing of anybody's in it. A service that is late does that, and so does a person who puts a
backup back, to have again something they deleted; joining would delete it again. The two can't be told apart, so nothing is undone and nothing is lost: Passwords
says that the file is older, keeps the later one apart, and its **Join** puts in what that one has. An earlier save is known by its bytes, if it is among
the last ones kept, or by its mark, if it is one of the last 64. An older one is joined as any other version. A file put back brings the password and the keys it had, also ones taken away since: it opened with them before it was put back.

A program that deletes for good without writing it down in `DeletedObjects`, from a version older than our last, sees what it deleted come back.
KeePassXC and KeePass write it down.

### 7.3 A service's conflict copies

When two computers change the file at once, a service may leave the second version beside it, under another name. Settings → File → **Join Another Copy…**
opens the system's dialog; the file chosen is merged into the vault if it is the same vault (7.4) and opens with its key. It is only
read: LordOS never deletes it, and never joins one by itself. The base is the last version of ours that the copy had seen.

Joining reads the vault's own file as it is on the disk at that moment, through the same guarded path as a change noticed while open (7, 7.2): if another
program changed it since our last save, that change is folded in first — with nothing of ours lost — and the copy goes in on the next press, when the file
and the document are one again. A read that can't be made ours (its password was rotated, or it is damaged) is reported there and then, and nothing is
written over it until it is taken in. So a join never rolls a concurrent change back.

LordOS doesn't look for those copies: that would be `lord-server` reading other files of the folder than the vault, which K1 doesn't allow.

KDBX doesn't detect an old version put in the place of a new one, and neither does `.lvault`. LordOS recognises one it
had saved, says so, and keeps the later one apart (7.2).

### 7.4 It must be the same vault

A different vault must never be read into this one — not merged, not saved over — even when it opens with the same key: that would mix two
people's items, or disclose one vault's content through another. Each path that takes a file's content in — the read after a change (7), a
**Join Another Copy** (7.3) and the **rekey** that follows a password changed elsewhere (4.3) — first checks the file's identity:

- When our identity **is the file's own** (it carried a `LordOS_Vault`, 6.5, we adopted), the file must carry that same identity.
- When we only **minted** the identity here (an imported file not yet saved by us), the identity is not proof — two computers each mint
  their own for the same file — so the **root group's UUID** must be ours, as the first unlock decides. A different vault has a different root.

A file that fails the check is refused with *"That file is another vault, not a copy of this one"* (a join or rekey the person asked for), and on a
background read it is left in place, untouched, with our vault unchanged until the right file returns or the person acts.

An identity is 32 hexadecimal digits; it is compared, and used as a folder's name, in lower case. Anything else in its place isn't one: it is
never used, and the file is treated as one that carries none — or refused, when our identity is already the file's own.

**Two computers, one imported file.** Each opens a file that carries no identity, so each gives it one; the ids then differ though it is the
same vault (same root group). While one side's id is still only given here, that side **adopts** the one in the file as it takes the file in, so
the id in the file never changes under the other computer. What it keeps under its own id comes along first: the changes that wait, the copies,
the notes of keys taken away and the list of Mail's files, added to whatever the other id already has here. It is copied, and removed only once
it is all on the disk. If any of it can't be, the id isn't changed and the file isn't taken in: the changes go on waiting, and it is tried again.
Neither list can be too long for it. Mail's has no limit here. The notes of keys taken away are 64 at most: when there would be more, or the
list can't be read, one note for all of them stands in their place, because one cleaning is for every key taken away before it.

If **both** had already saved it, each with its own id, they are two vaults for LordOS and neither is read into the other. A change that was
waiting for one isn't joined to the other's file: it stays in this computer's folder, and Passwords says so, with the file's name.

## 8. First run and moving

```
┌ Welcome to Passwords ──────────────────────────────────────────────┐
│ Your passwords go in one encrypted file, a .kdbx. Other password   │
│ managers can open it too, with your password.                      │
│                                                                    │
│ ( ) Create it here      ~/Passwords/Passwords.kdbx                 │
│ ( ) Choose a folder…                                               │
│ ( ) Open a file I already have…    .kdbx                           │
│                                                                    │
│ Master password  [ •••••••••••• ]  [ •••••••••••• ]   Strong       │
│ [ ] Also open it with a security key                               │
│                                                     [ Create ]     │
└────────────────────────────────────────────────────────────────────┘
```

Then the recovery key, as now. The system's own file dialog picks the folder. Texts on screen don't name other products
(`tools/brand-check.mjs`): they say `.kdbx` and "other password managers", and the names are for the documents.

**A file I already have** is used where it is, with nothing changed until the first save. If it is version 3.1 it stays in it (3.5). If it has something newer than 4.1, it opens to look only, unless the person accepts losing
what LordOS doesn't know. The first version of Argon2 (0x10) isn't supported: none of the programs tried writes it. If it asks for very little
work to try a password, it offers to raise it.

**Settings → Vault file → Move…**

```
┌ Move your vault ───────────────────────────────────────────────────┐
│ Now    ~/Passwords/Passwords.kdbx                                  │
│ To     /media/ana/PENDRIVE                          [ Choose… ]    │
│                                                                    │
│ ⚠ PENDRIVE can be unplugged. Passwords will only open while it is  │
│   connected.                                                       │
│ The file here will be:   (•) moved to the Trash   ( ) kept         │
│                                             [ Cancel ]  [ Move ]   │
└────────────────────────────────────────────────────────────────────┘
```

Copy, sync, read back and compare; note the new place; only then the old file. A file with that name is never replaced.
Creating, moving, opening another and migrating are the person's alone: an AI agent can't do them.

## 9. From today's vault

A normal update doesn't convert anything. Passwords opens the `.lvault` as always, with a line in Settings and, once,
this:

```
┌ Your vault can be a standard file ─────────────────────────────────┐
│ You choose the folder, and other programs can open it.             │
│                                                                    │
│ New file   ~/Passwords/Passwords.kdbx               [ Choose… ]    │
│ Your master password   [ •••••••••••• ]                            │
│                                                                    │
│ Your vault of today isn't touched. It stays until you delete it.   │
│                                       [ Not Now ]  [ Convert ]     │
└────────────────────────────────────────────────────────────────────┘
```

| Step | If the power goes |
|---|---|
| 1. Check the password against today's vault (it isn't kept, and the new file needs it) | nothing was done |
| 2. Build the `.kdbx` in memory, open it again, and compare **every** item, field, date, tag, attachment, version, category and setting with the open vault | nothing was done |
| 3. Security keys: a touch each. A new recovery key, shown, with a word of it typed back | nothing was done |
| 4. Write it in the chosen folder and sync. A file with that name is never replaced | today's vault; an extra file |
| 5. Read it from the disk, open it, compare again | the same |
| 6. **Change over: one rename of the note that says where the vault is** | one or the other, never neither |
| 7. "148 items, 12 attachments, 3 categories: all in the new file" | the new one |

If a comparison fails, it stops, says which item, and today's vault goes on. Changing the vault waits meanwhile.

**The old vault** stays where it is, read only, and Settings says so: "Vault from before, 23 December. [ Go Back ] [
Delete… ]". *Delete* is offered after the new one has been opened in another session. **Go Back** returns to it as it
was, and first offers to take with it what changed since, using the merge that imports a `.lvault` today.

**What a migration loses:** no item, field, attachment, version or date. What changes: the old recovery key doesn't
open the new file; security keys need a touch, and one that isn't at hand is added later; and the limit is 256 MiB with
attachments, where today they don't count. A bigger vault isn't converted, and the sheet says which attachments weigh
the most.

## 10. Stronger or weaker

| | `.lvault` | `.kdbx` | |
|---|---|---|---|
| Cipher | XChaCha20-Poly1305 | AES-256 in CBC (or ChaCha20) and HMAC-SHA-256, new keys at each save | the same in practice |
| Changes detected | the whole file | the whole file; tested: every byte and every cut | the same |
| Password derivation | Argon2id, up to 256 MiB, tuned to 0.7 s | Argon2id 64 MiB by default, so that phones can | **weaker** by default; it can be raised. The security key waits for it too, about half a second more than today |
| Work at each save | none | one derivation | slower, and hidden from view |
| Changing the password | the key of the contents stays; an old copy and the old password give it | the file's key and the ring key change, also when another program changes it | **stronger**: an old copy and the old password open nothing saved later |
| Replacing the recovery key, or taking a key off | the key of the contents stays; an old copy and the old key give it | the file's key stays until the password changes; the sheet says so and offers changing it (4.3) | the same, or **stronger** with the password changed |
| What the file shows without the key | dates, how many times it was saved, the ways to open **with their names**, how many attachments and how big | the settings of the cipher, how many ways to open and the credential ids | **reveals less** |
| Attachments in memory | one at a time, when opened | all of them while it is open | **weaker**: a large vault passes the limit of locked memory |
| Size | not compressed | compressed, so the size says a little about what is inside | slightly weaker; a random filler of up to 512 bytes, as KeePassXC adds one |
| Other programs | none open it | any KeePass program | what was asked. It also means that what they do with the open vault isn't in our hands |
| An old version in place of a new one | not detected | not detected | the same |

**Defaults for a new file:** AES-256 in CBC. The first design said ChaCha20; it changed on 2026-12-23 for what
section 13 says about another program saving those files: this format was chosen so that other programs work with it. The whole file is
encrypted and decrypted with the processor's AES instructions (`aes256_cbc` in `vcrypto.c`: AES-NI, and 64-bit ARM's
cryptography extension), which have no table to time. **Without them** (a Raspberry Pi 4, very old PCs) it is done with tables,
whose timing another program on the same computer could try to measure while the vault is saved or opened; the key is a new one
each time. ChaCha20 stays for the files that have it: one made elsewhere, or a vault made here before, keeps its cipher. A vault of 10,000
items is written in 82 ms and opened in 46, on the maintainer's computer and without the derivation. Then gzip, Argon2id with **64 MiB, 4 lanes and as many passes as take about half a second here, never under 3**: the second
option RFC 9106 recommends [11]. On the maintainer's computer, 64 MiB takes 113 ms with 3 passes and 295 with 8. "Only on
computers" in Settings goes to 256 MiB. KeePassXC warns that a phone takes two to four times longer [4]. A file made
elsewhere isn't changed.

## 11. Approvals this needs

Approved by the maintainer on 2026-12-23, except **K7**: Mail's private keys stay in a small `.lvault` of their own,
`mail-<id>.lvault`, opened by a random key that is inside the `.kdbx`. K8 waits for safes.

| | What | Why |
|---|---|---|
| **K1** | `lord-server` reads and saves **one** file, the vault, in the folder the person chose, as in 6.1. It never has the key. `lord-vault` gets no folder, call or permission it doesn't have | It can't live outside our folder otherwise |
| **K2** | The Passwords app, and no other, can ask for the system's dialog to create, open or move the vault. It gets a name to show, never a way to write there | "Choose a folder" |
| **K3** | The chosen file joins the protected files, with the effects of 6.4: its folders can't be renamed from Files nor lent to other apps | Another LordOS app can't damage it |
| **K4** | The security key and the recovery key are kept in the file's public part, wrapped, with a copy in our folder | Section 4. The alternative is losing them, or a recovery key that only works here |
| **K5** | Converting a real vault, as in section 9. The old one is deleted only by the person | The only step that touches what people have |
| **K6** | Watching the file and merging what other programs change; asking when both sides changed the same thing | Never overwriting |
| **K7** | Mail's private keys go in the `.kdbx` too, where another program can show them to whoever has the password. If not: they stay in a small `.lvault` of their own, and a vault moved to another computer comes without them | Today nothing ever shows them |
| **K8** | Closing a safe locks Passwords first when the vault is inside, and a vault isn't put in a safe whose password it keeps | Safes |
| **K9** | New vaults are `.kdbx`. The `.lvault` goes on being read and written, with no date to stop | The change of default |

Not needed: anything as root, a new library, network, or a new system call. `lord-vault` already links all it uses.

## 12. Stages and gates

| Stage | Contents | It is done when |
|---|---|---|
| 0 (here) | The writer, its tests, this design | section 13 |
| 1 | Items to `.kdbx` and back inside `lord-vault`, on test vaults: section 3 in code, and the ways of section 4 | every template goes and comes back equal, also through KeePassXC; the public block is fuzzed; **a real YubiKey 5C NFC opens a file that KeePassXC then edited** (pending) |
| 2 | Place, saving, protection, missing disks (K1–K3), for new vaults, behind a switch | 200 power cuts in the middle of a save, on ext4, Btrfs, FAT32 and exFAT, and never a vault that doesn't open; no LordOS app can touch the file |
| 3 | Changes from outside and merging (K6), safes (K8) | KeePassXC and Passwords saving in turns for an hour lose nothing (done); merging gives what KeePassXC's own merge gives (not compared) |
| 4 | Converting (K4, K5, K7) | 10,000 items and every template compared; a cut at each step of section 9; going back works; Claude Security is clean; the maintainer tries it with a **copy** of a vault, by himself |
| 5 | New vaults are `.kdbx` (K9) | one release with stage 4 in people's hands and no lost vault |

To check in stage 1, because it couldn't be here: whether KeePassXC's browser extension stops offering a login whose
reminder is due, since we write it as an expiry date. If it does, the reminder stays only in `LordOS_Item`. Also there:
KeePass 2 and one program for phones; only KeePassXC and `pykeepass` have been tried.

## 13. What was tested

The code of stage 0, on 2026-12-23. How to run it: `make -C server build/kdbxw-test`, and `tests/kdbxw_cli.sh` where
`keepassxc-cli` is installed.

| Test | Result |
|---|---|
| Our writer against our reader, ASan and UBSan (`build/kdbxw-test`): every cipher, KDF and compression twice; text of every kind; unknown elements and fields; history, bin, deleting; the five sample files of `tests/import/` rewritten; every allocation failing once | 291 of 291 |
| The same over the real secrets arena (`build/kdbxw-arena-test`), which also sees that nothing went to the ordinary heap and the arena ends empty | 300 of 300 |
| Changed bytes and cuts, one file per cipher | every byte and every length noticed (1,031 and 1,026 bytes) |
| `keepassxc-cli` 2.7.10 (`tests/kdbxw_cli.sh`, in a Debian 13 VM): 24 of our files opened, with their code, tags, hidden fields and attachments; changed there and read back; its own files, 3.1 and 4.1, rewritten by us and opened there; its merge | 109 of 109 |
| `pykeepass` 4.1.1 on one of our files | reads it |
| Fuzzing, ASan and UBSan, guided by coverage: 4 processes, 35 minutes each | 3.1 million cases, 233,000 opened, 1.28 million files written and read back the same, no failure |
| Importing, with the reader changed for this: `build/import-test`; and `build/vault-e2e` with the real `lord-vault`, in the VM | 150 of 150; 178 of 178. 32 of them are two computers with one imported file (7.4), each with its own `lord-vault` in its sandbox: a change waiting here, the other's file arriving, open and after a restart, with one folder and with both |

The application, on 2026-12-23, in a throwaway Debian 13 machine with this branch's session (`tools/vm/e2e/passwords`), the real
`lord-vault` and `keepassxc-cli` 2.7.10:

| Test | Result |
|---|---|
| Power cuts while saving without a pause (`cuts.py`): the disk copied as it is at 200 random instants, without flushing it, on each of ext4, FAT32, exFAT and Btrfs; each copy mounted and opened | 800 of 800 open, with every item answered as saved before the cut (84,000 looked for) |
| The same on FAT32 **before the fix**: the name was synced and not the file again | 192 of the first copies had an empty vault |
| Passwords and `keepassxc-cli` saving the same file in turns and at once (`turns.py`), an hour, 1,200 rounds | 1,582 items, none lost. 24 times `keepassxc-cli` saw that the file had changed and didn't save |
| `lord-vault`, `lord-server` or both killed while saving (`kills.py`), 45 times | 168 answered as saved, none lost; the file opens each time |
| By hand: first run, moving to a stick, unplugged with changes, the same item changed on both sides, the password changed there with Passwords open and locked, a security key (software) added, used and taken off, converting a vault made by 0.8.10.3's own `lord-vault`, going back, opening another file, the last copy | as section 7 to 9 say |
| `build/vkdbx-test`: a failure, a lost answer, no memory, the disk gone, another program writing and both processes killed at every step of each change; today's vault under random sequences | every part passes; today's vault never changed by itself |
| Merging hostile files (`build/kdbxmap-fuzz`), 6 processes, 25 minutes each | 585,000 cases, no failure |

Merging was rewritten on 2026-12-26, after a review that found eight ways to lose or revert something in the version before (none was in a release):

| Test | Result |
|---|---|
| `build/kdbxmerge-test`: the cases of the review, and stories at random, always the same, with two computers with LordOS, another program, a service that arrives late, clocks up to years apart and limits of history. Every value typed is looked for at the end. 250 stories in `make test`, 6,000 in `test-full` | 171 checks of the cases; 40,000 stories by hand, nothing lost or changed without being told |
| The power gone at each write of a save, of an unlock that puts back what was written over, and of a join (`build/vkdbx-test cut`): the disk as it can be left at each one, with what wasn't synced lost, and with it written in another order. Without the sync of the new file, 840 of its checks fail | 5,071 of 5,071, over some 400 disks |
| `build/vkdbx-test mail`, `locked`, `join`: Mail's keys of two computers; written over while locked, with the same password and with another; a copy joined | every part passes |
| `build/vkdbx-test stranger`: a different vault put in the place (with an id, with none, with a changed password) is never read in; our own file with its id stripped but the same root is; a join sees a change or a rotation and rolls nothing back; a sibling made from the same save isn't fast-merged over an absorbed change | 70 of 70 |
| `build/vkdbx-test adopt`: the id given here changed for the file's, with one folder or both, open and locked, with a failure at each step (103) and the disk as it is at each write and each removal (198); what isn't an id; one in capitals; a cleaning that was due. The tests hold the code to what the real sandbox allows in that folder | 4,284 of 4,284; it fails with the code from before |
| `build/vkdbx-test clean`: a cleaning that is due while lord-server can't be told the new id, at an unlock, while open and after a key change, and then again when it can; both lists of notes full; a list that can't be read; 10,000 files of Mail's; a later version is set apart before the cleaning, not cleaned | 57 of 57; 35 with the code from before |
| `keepassxc-cli` 2.7.10 and `pykeepass` in a Debian 13 container (`tests/kdbxmerge_cli.sh`): our file saved there with nothing changed gives no question; changed on both sides, in different items and in the same one; deleted there; the result opened and saved there, with the groups a merge has to make | 43 of 43 |

The power cut found one more: at an unlock, the file that had been written over ours was counted as the last version before ours was back in it (6.5).
Known and left: an item somebody took out of the Trash can be in it again, when a file from when it was there comes late and no version left says
which was first (15 of the 40,000 stories). Nothing of it is lost.

| The password changed by another program and somebody with an earlier copy and the old password (`build/vkdbx-test`, `attack`), before and after renewing the keys, locked and open | they get nothing from the file; the same test fails with the code from before |
| A Flatpak app's view (`build/sandbox-hide-test`): the vault's folder, in the home and in a folder the app can write to, and inside a bubblewrap made there; before and after a save | not to be opened; the file beside that folder, yes |
| The same with Flatpak 1.16.6 and an app allowed the home and every disk, through LordOS's launcher, in a Debian 13 VM: the vault in a folder of its own, in Documents and on another disk (ext4) | the folder closed when the app starts and after a save; with no vault recorded the same app reads all of them |
| AES-256-CBC (`build/aescbc-test`): the vectors of NIST SP 800-38A, and the instructions against the tables over 400 random lengths; the fuzzer writes each file one way and reads it the other | 7 of 7; the same on ARM under `qemu-aarch64`, not on a real one |

**Observed in `keepassxc-cli` 2.7.10** (Debian 13): on a file whose cipher is ChaCha20, some of its own saves fail with "Cannot
process 0 length data", and the file stays as it was. 4 of 4,000 `add` failed on a file made here with ChaCha20, and none of
4,000 on the same file with AES-256; it was first seen in a file both programs were saving in turns. Its `db-create` makes
AES-256 files; its user guide doesn't say which cipher is the default. Its window was tried for one edit and one change of the encryption. Its other
refusal, "Database file has unmerged changes", is its own protection: it saw that the file had changed since it read it.

A file someone sends, with its password, is hostile input. The security review of this code found two ways to make a small
one take a lot, and looking for more of the same found others. The size of a compressed part is now checked before it is
inflated; what is inflated or copied out of a file has one limit for everything together; at most 1,024 unknown header
fields are kept, outside and inside; and no attachment is searched for among all the others when opening. The importer that
ships today had the first of these: a gzip of 65 KB with a limit of 1,000 bytes was refused, but after taking 134 MB.

On 2026-12-28, for 0.8.10.6, other people's files (the programs, versions and settings are in [PASSWORDS-COMPAT.md](PASSWORDS-COMPAT.md)):

| Test | Result |
|---|---|
| Ours, with three ciphers, three derivations, compressed or not, in four programs, changed there and read back here | 18 of 18 in KeePassXC and `pykeepass`; the 12 without Twofish in KeePass 2 and `kdbxweb`, which don't have it |
| `tests/kdbxw_cli.sh`, now with Twofish | 133 of 133 |
| `build/kdbxw-test`: a 3.1 file that stays 3.1, notes in it that lie, contents that no entry uses, an empty password with a key file | 762 of 762 |
| `build/kdbxmap-test`: what an edit leaves alone, one-time codes in every form, those that 0.8.10.5 moved, names there more than once | 5,622 of 5,622 |
| `build/vkdbx-test same-name`: two more attachments with the name of the first | 14 of 14 |
| `build/vkdbx-test`, parts `v3` (opening writes nothing; what other programs leave beside the file; saving, converting, a failure at each step) and `blank` | 74 of 74; 39 of 39 |
| `build/twofish-test`: the authors' own vectors, on x86-64 and on ARM under `qemu-aarch64` | 24 of 24 |
| `tests/kdbxmerge_cli.sh`, again, with `keepassxc-cli` 2.7.10 and `pykeepass` | 43 of 43 |
| Fuzzing the writer and the reader, 3.1 with them, ASan and UBSan: 3 processes, 20 minutes each | 472,832 cases, no failure |
| Fuzzing the merge, with contents that no entry uses on each side: 20 minutes | 9,408 cases, no failure |

**Not tested:** KeePass 2's window, programs for phones, a real security key, a real
disk (the cuts are of a virtual one, which doesn't lie about what it has written). Sharing entries between people (KeeShare), Auto-Type and passkeys of our own are not in this design.

A real key is tried by hand: [PASSWORDS-YUBIKEY-TEST.md](PASSWORDS-YUBIKEY-TEST.md).

## 14. Sources

1. KDBX 4.1 file format: https://keepass.info/help/kb/kdbx.html, and what 4.1 added:
   https://keepass.info/help/kb/kdbx_4.1.html
2. Its XML schema, `KDBX_XML.xsd`: https://keepass.info/help/download/KDBX_XML.xsd
3. KeePass, entries and tags: https://keepass.info/help/v2/entry.html#tags
4. KeePassXC User Guide: https://keepassxc.org/docs/KeePassXC_UserGuide ("Merging Databases", "Advanced Save Options",
   "Passkeys", "Additional URLs", "Database Settings", expired entries at unlock)
5. KeePass, one-time password fields: https://keepass.info/help/base/placeholders.html#otp
6. KeePassXC change log, 2.7.10, "Support KeePass2 TOTP settings" (#11229):
   https://github.com/keepassxreboot/keepassxc/blob/develop/CHANGELOG.md
7. KeePassXC FAQ, "YubiKey / OnlyKey": https://keepassxc.org/docs/
8. KeePassXC change log, 2.3.0, "Remove lock file" (#1231): https://github.com/keepassxreboot/keepassxc/pull/1231
9. KeePass, several users: https://keepass.info/help/base/multiuser.html ("KeePass 2.x: Synchronize or Overwrite")
10. KeePass, synchronisation: https://keepass.info/help/v2/sync.html
11. RFC 9106, Argon2, section 4: https://www.rfc-editor.org/rfc/rfc9106#section-4
