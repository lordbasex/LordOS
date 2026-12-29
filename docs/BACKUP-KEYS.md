# Encrypted backups that open with a password, a security key, both, or a recovery key

In development, for 0.8.10.6. The design is in [BACKUP-JOBS.md](BACKUP-JOBS.md) section 6 and [UNLOCK-METHODS.md](UNLOCK-METHODS.md); this is what was
built: the two formats, exactly, and what they do and don't protect from.

## 1. In short

- Making a backup needs no password and no key. A new encrypted backup is **sealed to a public key**: this computer can write it by itself, every
  hour, and can't read it back.
- Opening, looking inside and restoring need the **private key**, which is only in the **key set**: a small file, `keys-<n>.json`, kept on this
  computer and beside the backups on each disk, that a password, a security key, both together, or the recovery key open.
- Each backup is **signed** by the computer that made it. Whoever has the disk also has the public key and could seal files to it; a restore takes only what a
  computer of the set signed.
- Backups made before stay as they are, in their own folder, and open with their passphrase. Nothing encrypts them again or deletes them.

Code: `server/src/vault/bkset.c` (the key set, in `lord-vault`), `server/src/backup/age.c` (the file format), `server/src/backup/store.c` (the backups).
Our own code over what LordOS already links (Monocypher, and SHA-256 and HMAC of our own).

## 2. The folder

One for each job, `LordOS-Backups/<computer>-<user>~<job>.v2/`:

```
keys-<n>.json              the key set: section 4
encryption.json            {"v":2}. An earlier LordOS that finds it says that it can't read it, and writes nothing
data/<2 hex>/<32 hex>      a piece. Random names
backups/<id>.list          what is in that backup, encrypted
backups/<id>.use           which backup it is and which pieces it uses, signed. No names of files
```

It still shows, to whoever has the disk: the computer's and the user's name, how many jobs there are, when each backup was made, about how much is new in
each, and how many ways open it and of which kind. Not the names of files, folders, jobs or keys.

## 3. A backup

### 3.1 Pieces

Every piece is one or more files of the public [`age`](https://age-encryption.org) format, version 1, one after the other: X25519, HKDF-SHA-256, HMAC-SHA-256, and
ChaCha20-Poly1305 in pieces of 64 KB. A file of less than 8 MB goes with others, up to 64 MB in all; a larger one has pieces of its own, of at most 1 GB, so
that they fit on FAT32. With the private key as text, Debian's `age` opens any of them without LordOS.

Once a piece has its name it never changes. It is written with another name, `.part-…`, confirmed on the disk, and then renamed.

### 3.2 The list

Its text is a line for each folder, link and file, in the order of the walk:

```
d MODE TIME PATH
l MODE TIME PATH<tab>TARGET
f MODE TIME SIZE MADE HASH PARTS PATH
```

`MODE` is four octal digits; `TIME` seconds and nanoseconds; `MADE` when that content was copied first; `HASH` the SHA-256 of the content; `PARTS`,
joined by commas, `PIECE:FROM:LENGTH:SHA256`, each an `age` file inside that piece, or `0:BYTES`, a hole of 16 MB or more, which takes no room. The hash
counts such a hole as the text `hole BYTES` and a new line. An empty file has `-` for both. In names, a control character, a backslash and 0x7f are written
`\ooo`.

That text is cut in **segments** of about a thousand lines. Where one ends depends only on the paths, so a segment in which nothing changed is the same as in
the backup before, and isn't written again. Each is an `age` file in a piece. The `.list` is an `age` file too, with one line for each segment:

```
LordOS list 2
id <backup>
s PART LINES SHA256-OF-ITS-TEXT FIRST-PATH
```

### 3.3 The .use

```
LordOS backup 2
set <32 hex> <n>
job <name of the folder>
id <backup>
made <seconds>
before <the backup before> <SHA-256 of its .use>          or: before -
files <n>
bytes <n>
fresh <bytes written for this one>
list <size> <SHA-256>
pieces <how many> <their bytes> <SHA-256 of what follows the signature>
signer <the computer's public key>
signature <Ed25519 as Monocypher's EdDSA: with BLAKE2b, over "LordOS backup 2 signature\0" and the SHA-256 of the lines above>
<piece> <size> <SHA-256>                                  one line for each, in order
```

**A backup exists when its `.use` is there and is right.** The order of writing is: pieces, everything confirmed on the disk, `.list`, `.use`; each one
through another name, confirmed, renamed, and its folder confirmed. Deleting goes the other way: first the `.use`.

### 3.4 What is taken and what isn't

- The signature is looked at before anything else, against the computers of the key set as this computer knows them, or as they are inside a set that was opened.
  Never against what the disk says by itself.
- `job` has to be the folder's name and `set` the set's: another job's backup can't be put in this one's place.
- Everything the signature covers is a hash of encrypted bytes, and those bytes have the next hashes: `.use` → `.list` → segment → part of a file. A file
  gets its name in the home only when the hash of all of it is the one its line says.
- Nothing is taken that isn't written exactly as our writer writes it.
- Folders and files of ours are opened without following links.
- Links are restored (in the earlier kind they aren't, because nothing says who made them): here they are signed.

### 3.5 What this computer remembers

`~/.local/share/lordos/backup/` (0700, outside every backup, out of reach of apps and of `lord.fs`) has, for each destination, the last backup's list in clear,
as the home itself is, by segments. From it the next backup knows what didn't change: same path, size, date and mode, as always. Without it, either the person
opens the backups once and it is made again, or everything is copied once more: it asks when that would leave no room for the old ones.

If the home is full and it can't be written, the backup is made all the same.

### 3.6 Putting pieces together

After months, a piece may have little that any recent backup uses, and hourly backups leave many small ones. Nothing here can open a piece to write it again
smaller, and earlier lists say where in it each file is, so a piece can't be changed. What the next backup does instead: it reads the files of such a piece **again
from the home**, into a new one. What is stored is what is read at that moment: the same size and hash, and it is the same version, with its date; anything
else, and it is a new version, like any file that changed; if it is gone, it isn't in this backup. The old piece is deleted when the last backup that uses it
goes.

At most 256 MB in one backup, and only when the disk has twice that and 1 GB more free. What a folder takes, as Backups says it, counts these pieces.

### 3.7 Deleting

Which backups stay is as before ([SYSTEM.md](SYSTEM.md)), counting only the signed ones. A piece is deleted when no `.use` in the folder names it,
**whoever signed it**: another computer of the set may go on with the job before this one knows of it. While one `.use` can't be read, nothing is deleted.

### 3.8 How much it is

For a home of 100,000 files and 100 GB: a list of about 23 MB in some 100 segments. An hour in which two small files changed writes those two, two segments
(about 0.5 MB) and the `.list` and `.use` (some 150 KB). Each `.use` is about 90 bytes for each piece. Thinning reads all the `.use`: with a hundred
backups of 1 TB, about 150 MB, and only when there is something to delete.

## 4. The key set

`keys-<n>.json`, at most 64 KB. A change makes a new file with the next number, first on this computer and then on each disk (section 5).

```json
{"lordosBackupKeys":1,"set":"<32 hex>","n":3,"public":"<base64>",
 "argon2id":{"kib":262144,"passes":3,"salt":"…"},
 "ways":[{"kind":"both","pin":true,"credential":"…","salt":"…","check":"…","eph":"…","wrap":"…"},
         {"kind":"recovery","check":"…","eph":"…","wrap":"…"}],
 "sealed":"…"}
```

`kind` is `password`, `key`, `both` or `recovery`; what a kind doesn't have isn't there. Up to 8 security keys. It is taken only if it is byte for byte what
our writer would write. What a hostile one may ask for: Argon2id with 8 to 512 MB, and at most 4 GB·passes in all.

**How a way opens it.** `SK`, 32 random bytes and new in every number, seals what is inside. Each way wraps it with a key of its own:

| | |
|---|---|
| `pwk` | Argon2id(the password as typed, `argon2id`), once for the set |
| `rec` | BLAKE2b(key: the recovery key's 32 bytes, `LordOS backup keys 1 recovery\0`) |
| `locked` | `both_lock(pk, eph, x)` of [`both.h`](../server/src/vault/both.h): `x` is `pwk` when both are needed, and 32 zeros for a security key alone and for the recovery key, where `rec` is used in the place of the key's answer |
| material | `pwk` for a password alone; else BLAKE2b(`LordOS backup keys 1 mix\0` and `locked`) |
| KEK | BLAKE2b(key: material, `LordOS backup keys 1 wrap\0`, set, n, the parameters of Argon2id, and the way without its `wrap`) |
| `wrap` | XChaCha20-Poly1305(KEK, nonce of zeros, SK). The nonce can be fixed because a KEK is used once |
| `sealed` | nonce, mac and XChaCha20-Poly1305(SK), with `LordOS backup keys 1 sealed\0`, set, n and `public` |

Changing the kind of a way, the number, the parameters or anything of it makes another KEK, and it doesn't open.

**With both, the file doesn't say whether a password is right:** what is guessed is also locked by 256 bits that only the security key answers.

**Inside** are the private keys of the backups, today's and the earlier ones; each way's public half and name, so a spare key can be kept in a new number without
having it there; a hash of each way as it was made; and the computers that may sign. A way that doesn't match its hash isn't kept, and is told.

**Another key pair.** When a password, a security key or the recovery key is changed or taken out, later backups are sealed to a new pair, which that way never
sees. The earlier ones stay as they are.

The test vectors, `server/tests/bkset_vectors.json`, were made by a program that shares no code with ours (`bkset_vectors.py`: Python's `hashlib` and
`cryptography`, and OpenSSL's Argon2id), and it can open a set that LordOS made.

## 5. Writing a set

On this computer first, and then on each disk that is connected; the others get it when they are. In each place: another name, confirmed, renamed to
`keys-<n+1>.json` without replacing anything, its folder confirmed, read back from the disk and compared, and only then `keys-<n>.json` is deleted.
So a cut at any moment leaves at least one whole file. The reader takes the highest number that is whole.

A new recovery key is shown and typed back before the first of those writes.

When a disk has a number this computer doesn't know, another computer changed the set. It is taken up only when somebody opens it here and what is inside goes
on from ours; the public key on a disk is never used just because it is there.

## 6. What it doesn't protect from

- **Somebody who once opened the set.** With the old recovery key (or an old password) **and** a copy of the file from then, the backups made until it was
  changed can still be opened. They could also make a later set that a new computer, which has nothing to compare with, would take for ours. Changing the recovery
  key protects the backups made after.
- **A program running as the person** can read the home itself, and can delete the backups of a connected disk.
- **The newest backups deleted by whoever has the disk.** Each `.use` names the one before, so one missing in the middle can be seen; that the last ones are
  gone can't, on a computer that never saw them.
- **A computer of the future that breaks X25519** would open what somebody copied today.
- **Losing every way.** Nobody opens them: not the person, not us.
