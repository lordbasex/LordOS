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

Code: `server/src/vault/bkset.c` and `bkways.c` (the key set, in `lord-vault`), `server/src/backup/age.c` (the file format), `store.c` (the backups), `bkfiles.c` (the
key set's files), `bkopen.c` (what is open, and the questions to `lord-vault`), `bkgate.h` (section 7). The screens: `apps/backup/keys.jsx` and `rescue.jsx`.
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

**What counts as unchanged**, in every kind of backup. A file is taken for the one of the last backup by its size, its date, its mode and its place. That isn't enough: a program can write it and put its date back, or write it
twice within one tick of the clock (4 ms). What any change moves, and nobody can set, is its `ctime`. So those four are believed only when the `ctime` is from before that backup **began**, with 2 seconds to spare. Otherwise the file
is **read and compared**, and it is copied only when it is another one. The next backup began after that `ctime`, so it isn't read again.

- **Where the beginning is kept.** For these backups, one line at the top of the index on this computer. For the others, when the last one's folder was made, or the time in its name when that is earlier. A date that hasn't come
  yet counts for nothing: that clock was wrong, and the file would be read for ever.
- **What it costs.** Nothing when nothing was touched. What moves only the `ctime` (a hard link made or removed, an attribute, an owner, a name changed) makes that file be read once: from the home alone here, for the index has its
  hashes; from both sides in the others. A `chmod` already made it a new version, and so did a new name, which is another place.
- **A home that was restored, with its index:** what was restored is read once. **On a new computer,** or when the index was lost and is made again from the disk, nothing says when: the dates are believed that once, as before.
  Plain backups read everything once, and copy nothing.
- **A disk moved to another place, or a clone of it,** keeps its `ctime`: nothing. **A home copied file by file** to another disk (`cp -a`, `rsync`) has new ones: everything is read once.
- **A safe that is open, and a running machine's disks,** go on with their last copy. The safe is read and compared too when its dates are in doubt: if it is the same there is nothing to say. When a copy goes on and what
  is at home may be another one with the same date, the copy's date is moved by one billionth of a second. Without that the next backup, which begins later, would believe it. A safe that was open, or a machine that ran, is
  then read once when it is closed or stopped, and in a plain backup it is copied again.
- **Not covered yet:** what was already wrong. LordOS up to 0.8.10.5 looked only at the size, the date and the mode. A file that changed then and kept them has its earlier content in the backups there are, and its `ctime` is from
  before the last of them began, so it is still believed, until its date changes.
- **Not covered:** the clock put back between the two, and a disk for the plain ones that doesn't say when a folder was made. There it is as before.

### 3.5 What this computer remembers

`~/.local/share/lordos/backup/` (0700, outside every backup, out of reach of apps and of `lord.fs`) has, for each destination, the last backup's list in clear,
as the home itself is, by segments. From it the next backup knows what didn't change: same path, size, date and mode, as always. Without it, either the person
opens the backups once and it is made again, or everything is copied once more: it asks when that would leave no room for the old ones.

If the home is full and it can't be written, the backup is made all the same.

There too, for each key set, are its file, the seed this computer signs with (`sign`), and `known.json`: which computers may sign, the names of the ways, and `had`, a hash of every file of the set that this computer had
before. That one is what tells an old file on a disk from one that another computer made. What happens when any of it isn't right:

- **It can't be read** (the disk or the memory failed). It isn't known what it says, so nothing is written over it and nothing is changed, and no backup is made with that set: the window says that it couldn't be read, and it is read
  again each time.
- **It was read, and it is damaged.** The damaged file stays beside, as `known.json.damaged` (then `-2`, `-3`…), and a new one is made with what can be known: the hashes in `had` that are whole, and this computer among the signers.
  The history is marked as **incomplete**. From then on a file of the set with a lower number, that would have passed as an old one of another computer, is told: *An earlier way of opening these backups is still on this disk*.
- **It isn't there.** With no destination that makes backups with that set, it is the first use. With one, it was lost: the window says so, and opening the backups once gives it back, with the history marked as incomplete.
- **The key file or the seed is damaged, or gone.** The same: opening the backups there joins the set again. With its seed whole, this computer goes on with the same signature; else the folder is put aside, as
  `<set>.damaged-<time>`, and it gets another one. Of the files on the disk it goes on with the highest that this computer never replaced. If there are only replaced ones, whose password or key shouldn't open anything any more, it
  says so before anything is typed, and goes on only with an explicit yes.

### 3.6 Putting pieces together

After months, a piece may have little that any recent backup uses, and hourly backups leave many small ones. Nothing here can open a piece to write it again
smaller, and earlier lists say where in it each file is, so a piece can't be changed. What the next backup does instead: it reads the files of such a piece **again
from the home**, into a new one. What is stored is what is read at that moment: the same size and hash, and it is the same version, with its date; anything
else, and it is a new version, like any file that changed; if it is gone, it isn't in this backup. The old piece is deleted when the last backup that uses it
goes.

At most 256 MB in one backup, and only when the disk has twice that and 1 GB more free. What a folder takes, as Backups says it, counts these pieces.

### 3.7 Deleting

Which backups stay is as before ([SYSTEM.md](SYSTEM.md)), counting only the signed ones. A piece is deleted when no `.use` in the folder names it,
**whoever signed it**: another computer of the set may go on with the job before this one knows of it. While one `.use` can't be read, nothing is deleted,
because it may name any piece. The window says which one it is, and deletes it when the person says so; the next backup frees the room.
It also says whether something of it can still be restored (`damaged[].left`). Nothing is said to be lost in a doubt, and only the first two can be deleted, also with `lordos-backup`:

| `left` | When | Deleted here |
|---|---|---|
| `some` | its head and its list are right, signed by a computer that this one knows, **and it was opened here**: it opens as any other, and only what is damaged fails | yes |
| `none` | it was shown that no computer can open it: its head is broken or isn't signed by who it says, or its list is missing or isn't the one that was signed | yes |
| `elsewhere` | its head and its list are right, and a computer that this one doesn't know made it, or one made it with keys that this one hasn't (section 5): it is restored from there | no |
| `unknown` | anything else: an error of the disk, or the backups are closed, for only opening one shows with which keys it was made (`age` doesn't say it, and its signature doesn't either). The window offers to open them, and looks again by itself | no |

That look doesn't keep them open longer (section 6).

One that **can't be read now** (an error of the disk, no permission) isn't another computer's nor damaged: `unread` counts them, it is said that no room is freed meanwhile,
and every look tries again.

One that a **newer LordOS** made (its first line has a version that this one doesn't know) stops it the same, and isn't damaged: it is told apart, and it isn't deleted, by the window nor by the command (`backup.deleteNotKnown`).

A run that is cut leaves pieces that nobody names. Before its first piece it notes on this computer that something may be left; the note goes when the run ends, and
while it is there the next thinning looks for them. They take room until then, and nothing reads them.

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
| `locked` | `both_lock(pk, a, eph, x)` of [`both.h`](../server/src/vault/both.h): `x` is `pwk` when both are needed, and 32 zeros for a security key alone and for the recovery key, where `rec` is used in the place of the key's answer |
| material | `pwk` for a password alone; else BLAKE2b(`LordOS backup keys 1 mix\0` and `locked`) |
| KEK | BLAKE2b(key: material, `LordOS backup keys 1 wrap\0`, set, n, the parameters of Argon2id, and the way without its `wrap`) |
| `wrap` | XChaCha20-Poly1305(KEK, nonce of zeros, SK). The nonce can be fixed because a KEK is used once |
| `sealed` | nonce, mac and XChaCha20-Poly1305(SK), with `LordOS backup keys 1 sealed\0`, set, n and `public` |

Changing the kind of a way, the number, the parameters or anything of it makes another KEK, and it doesn't open.

**With both, the file doesn't say whether a password is right:** what is guessed is also locked by 256 bits that only the security key answers.

**Inside** are the private keys of the backups, today's and the earlier ones; the two halves of each way's answer (`pk` and `a` of `both.h`) and its name, so a spare key is kept in a new number without having it there; a hash of each way as it was made; and the computers that may sign. A way that doesn't match its hash isn't kept, and is told.

**Somebody who knows the password and can write on the disk, and never had the security key**, can't make a set that the password and that key open. To lock a way for a key
its two halves are needed. They come from what the key answers, and are written only inside: neither is in the file in the open, and the file holds only a hash of the answer. That matters most on a
new computer, which has no copy to compare with and takes the computers that may sign from the set it opens. On a computer that has the set there is one more check: a later number has to hold
the private key of the backups it already makes. What they can make is a set that asks for the password alone: section 9.

**Another key pair.** When a password, a security key or the recovery key is changed or taken out, later backups are sealed to a new pair, which that way never
sees. The earlier ones stay as they are.

The test vectors, `server/tests/bkset_vectors.json`, were made by a program that shares no code with ours (`bkset_vectors.py`: Python's `hashlib` and
`cryptography`, and OpenSSL's Argon2id), and it can open a set that LordOS made.

## 5. Writing a set

On this computer first, and then on each disk that is connected; the others get it when they are. In each place: another name, confirmed, renamed to
`keys-<n+1>.json` without replacing anything, its folder confirmed, read back from the disk and compared, and only then `keys-<n>.json` is deleted.
So a cut at any moment leaves at least one whole file. The reader takes the highest number that is whole. What a cut left half written is deleted the next time a
set is put there: it may have a way that a later number no longer has.

A new recovery key is shown and typed back before the first of those writes.

**What makes a new number:** a key added or taken off, another password, mode or recovery key, and another computer that joins. A backup or a new destination doesn't.

**The security keys that aren't there, and the recovery key, go on** in the new number without being asked for, by their two halves, which are inside (docs/UNLOCK-METHODS.md, U3). The recovery key changes only when the way
of opening does, or when another one is asked for. The window lists the keys by their names, each one as *Goes on working*, with *Remove this key* for one that was lost or stolen:

- a key that is removed opens none of the backups on the disks that got the new file, the earlier ones included. That is so of the files that this computer had. **An earlier number that another computer made, and that this one never
  had, stays on the disk**: it isn't this one's to delete, and its ways still open what was made until then. With an old copy of the file the removed key opens that too; what is made later is sealed to another
  pair. It can be added again;
- it can't be the one that confirms the change either. `lord-vault` passes it over before a PIN or a touch, and when it is the only one there it answers `key-out` and which one it is, and makes nothing. What was made is looked at
  at the end: if a key that was left out were in it, nothing would be answered;
- which one it is goes to `lord-vault` as a hash of its own credential, never as its place in the list, and is looked for in the very file that is changed. The request also has the SHA-256 of the file that the window was
  showing: with another one here by now, or without that key in it, the answer is `changed`, nothing is made, and the window shows the new list. Two keys with the same name are shown with their dates;
- it is done with this computer's own copy. A computer that joins a disk's set leaves nobody out in that same step: that is a change of its own, afterwards;
- afterwards the window shows the keys that open them now, from the set that was made and not from what was asked for;
- a key whose entry in the file doesn't match its hash (somebody with the disk changed it) isn't kept, and neither is one that was taken off the file. The window says which ones, by their names, and they can be added again.
  The ones that are as they were written have to be in the order they were written in: if two were swapped, the set is refused (`not-set`).

When a disk has a number this computer doesn't know, another computer changed the set. It is taken up only when somebody opens it here and what is inside goes
on from ours; the public key on a disk is never used just because it is there. Until then this computer goes on making backups, sealed to its own public key, and
the page says that the disk has another way of opening them. ([BACKUP-JOBS.md](BACKUP-JOBS.md) 6.3 said at first that it stops. It doesn't, because then anybody who
can write on the disk could stop the backups with a file.)

**Two computers with one set.** Each one has its own copy, and may change it while the other one is off or its disk away. The rules are:

- A computer that finds in a set, when it is opened, that it isn't among the ones that may sign **adds itself**, in a new number and with its own signature, keeping everything else. That is asked of nobody: whoever opened it has just
  shown that they may.
- Until it does, its backups fail and say so: *Another computer changed how these backups open, and this one was left out*. It never makes a backup that no computer of the set would show.
- With the recovery key alone, a set that needs a password asks for a new one: the recovery key doesn't say the one there was.
- **Before a change**, the backups folders of all the disks that are in are looked at, not only the folder of the question. If another computer only joined in the meantime, the change takes that along by itself. If it changed how they
  open, the answer is `changed`: nothing is made, and the window opens that one from where it is.
- Of two later files with the same number, the one that opens and goes on from ours is taken.
- **Both took something off, each on its own, without seeing the other's.** Then each one's backups are sealed to a pair that the other one hasn't. Neither can take up the other's set. Each goes on with its own, its own backups are listed
  and restored, and that other set is remembered as another's, so it doesn't stop later changes. What each one can't open of the other's opens with what the other one uses. When both make their backups in one folder, some of the other's
  may be in the list all the same: restoring one says that it opens with other keys.
- A disk that was away during a change gets the new file the next time it is in. Until then, what was changed or removed still opens that disk.

Backups in a folder that aren't signed by a computer of the set are counted and told, never shown or restored: *There are backups here from a computer that isn't on your list*.

**A change that is told as failed didn't happen**: when a step fails after the new file is in its place on this computer, it is taken out again. When the disk fails also for that, and it can't be known which one counts at the next start, that is what the
window says, with the advice of keeping both what opened them before and the new one (`unsure`).

There is one set for all the encrypted backups of the computer. Backups from before it stay as a second destination of the same job, made only by hand; they open
with their passphrase, and only the person deletes them. Before the first new one the sheet says how much it takes and whether it fits, and nothing starts when it
doesn't.

## 6. Open and closed

What opens the backups comes from `lord-vault` through a pipe, straight into locked memory of `lord-server`. It is there while something is looked at or restored and 10
minutes more. **Lock**, the screen's lock, sleep and the end of the session wipe it where it is, also in the middle of a restore: what was being written then has no
name in the home. It is never in JavaScript, in a log or in an answer.

A look that Backups makes at a disk by itself uses what is open, and isn't a use: it doesn't move those 10 minutes, and when they are over nobody waits for it. They are wiped under it, and from that moment they open nothing for anybody.
What a look had not finished telling by then is told as not known.

Opening, joining and changing, and a new recovery key, are only for the person at this computer: `lord-server` refuses them to an agent and to somebody who
watches from afar, and to anybody while the session is locked; `keysOp` tells them that there is a recovery key, not which.

**From the terminal** (`lordos-backup unlock`), only with a password or the recovery key, typed on a terminal. **Not with a security key:** a program of the person's could
ask for a touch that they would give believing that it is for something else, so that is done in the window. It is refused while the session is locked, somebody
watches from afar or an agent works; to a program that isn't of this session (its control group is looked at through its pidfd), so over SSH; and while another
one goes on. All of it is looked at again until the moment they open, and nothing is open before `lord-server` accepts it in its main loop, in the same step that counts it for the
notice. The person sees "Backups were opened from the Terminal", with a button that locks them; if the desktop can't show it, they close within 15 seconds. It is a security warning
of LordOS's own (`warnPerson` in `sdk/notify.js`, a closed list): it is shown under Do Not Disturb and with Backups' notifications, or all of them, turned off, then without a sound, and it stays in the
centre. Backups counts it as said only when it was on the screen.

A `tmux` that was started on the desktop and is attached over SSH looks like the desktop's: its programs are of this session. Whoever is there, with the
password, can open the backups that way, and the notice is the only sign.

## 7. A disk that is only for restoring

Backups of another computer, or of this one before it was installed again, are opened from **Restore from a disk…**. That destination is `restoreOnly` in the settings: `lord-server`
copies nothing there, thins nothing and deletes nothing, whoever asks. It isn't only looked at when a job starts: each write, rename, link and removal asks right before
doing it, so a job that was going on when it became one stops there (`bkgate.h`). Only what the system was already doing ends.

New backups on that disk go in another folder, beside it. Joining the set, so that they open the same way, doesn't change that.

## 8. How it was tested

| | |
|---|---|
| The format | `age` opens ours and we open its; its published vectors; the key set's vectors, by a program of its own (section 4) |
| Hostile files | each reader fuzzed: the key set, `age`, `.use`, `.list` and the lists of files. Backups made by somebody who has the disk and the public key are never restored |
| **The power, at every moment** | `tests/backup_powerlog.sh`, in a virtual machine of its own: nine backups, two changes of the key set, thinning and a deletion, on ext4, Btrfs and exFAT. After each flush, the disk as it was then: without what wasn't confirmed, and twice with some of it at random. Everything that was said to be done is there, every backup in the list comes back whole, and the next one goes on. Two runs on ext4 (872 cuts, 908 backups restored) and two on Btrfs (782 and 806), four on exFAT (1,296 and 1,326): nothing that was said to be done was missing or wrong |
| A disk that fails or fills | each step of a backup, of a thinning and of a change of the key set fails, once and from there on |
| Three computers and one disk | making, losing the computer, restoring all of it on another one with the recovery key, going on there, and the first one again |
| Changes in the middle | the destination becomes only to restore, or is removed, at each point of each job: its folder is the same byte for byte from there on; all at once, under ThreadSanitizer |
| The key pulled out | after each report that goes to it or comes from it, 40 places of an opening and 40 of a change: it says that the key isn't there, nothing opens and nothing changes, and with the key back it goes on |
| Keys that aren't there | each kind of change with the spare one away: it opens the new set and the backups of before, and so does the recovery key. One left out opens neither; plugged in together with another, that one confirms; alone, or with a wrong PIN, it is refused by its name without a touch or a try. With the recovery key and every key left out nothing is made. The file changed between the window and the press, a key that is in another place, two with the same name, and two swapped on the disk. An entry that was changed or taken off is told (`tests/bkways_e2e.c`, `tests/bkopen_test.c`) |
| Two and three computers on one set | every order of up to three changes of the password, by two computers with the disk in or away and by three, one of which may join in the middle: 129 orders. After each change that computer makes a backup. At the end each computer lists and restores its own backups, and so does a new one with the recovery key. The code of before failed 3 of the first 8 orders (`tests/backup_apart_test.c`) |
| This computer's own copy | each read of it fails, each write fails, it is cut at every byte, it is lost, and what is on the disk is one that was replaced (`tests/bkfiles_test.c`, `tests/bkopen_test.c`) |
| Damaged backups | a `.use` cut, emptied or changed at its head and at its end: told by its name, deleted, and room is made again; and the ones of a later version, which are never told as damaged (`tests/backup_store_test.c`) |
| What isn't lost isn't said to be | one that another computer made and that this one doesn't know, one that can't be read now and one of a later version: each with its own answer, never deleted, and told no more once it is mended (`tests/backup_store_test.c`, `tests/backup_keys_test.c`); and two or three computers in one folder, in every order of the table's changes (`tests/backup_apart_test.c`, the orders with `=`) |
| Changed with the size and the date of before | small, large and with holes; twice within a moment; and only the `ctime`, which copies nothing: these (`tests/backup_store_test.c`), plain and with a password as before (`tests/backup_test.c`) |
| What the window is told | through lord-server itself: a copy that is lost, damaged, replaced or that can't be read now, a backup that is damaged and one of a later version; what each one stops, and that opening, deleting or reading again mends it (`tests/backup_keys_test.c`) |
| Going back to 0.8.10.5 | with its own programs: it is told of no destination and makes no backup there, not one byte of the encrypted backups or of this computer's keys changes, and here again they go on, also when the same disk was chosen there (`tests/backup_downgrade_e2e.py`) |
| Who asks | an agent and a viewer, through `lord.backup` itself: refused, what was typed is wiped, and a new recovery key isn't told. A look tells nothing of a folder that Files can't open |
| The terminal | stopping it, leaving, asking twice, an agent, a viewer and the lock, at each point of an opening: what is open was told, once, and what was refused is closed |

**exFAT keeps no journal.** After a cut its own tables may be wrong, whoever was writing. What was measured on it, 392 disks cut in the middle, each with a random half of what wasn't confirmed yet, which is
harsher than most real cuts, and with nobody repairing anything:

- in 380 the next backup went on as if nothing had happened;
- in 12 the kernel refused to write in a damaged folder: the backup failed and said so. In all of them another folder of the same disk took the new backups;
- in all of them, before and after, each backup that had been finished was whole and was restored.

A repair of the file system (`fsck.exfat -y`) doesn't always mend that: of 135 disks gone on from with one when it was needed, 7 still took no more. So Backups says that it may happen where an exFAT disk is picked, and
when a disk refuses to write it says what to do: not to format it, to plug it in again, and else to use another folder or disk. This was measured with encrypted backups of this kind only, not with the
others. Ext4 and Btrfs needed nothing.

**With no real security key yet:** all of it was with one made in software. **Not tested:** a disk whose own electronics say that something is written when it isn't.

## 9. What it doesn't protect from

- **Somebody who once opened the set.** With the old recovery key (or an old password) **and** a copy of the file from then, the backups made until it was
  changed can still be opened. They could also make a later set that a new computer, which has nothing to compare with, would take for ours. Changing the recovery
  key protects the backups made after.
- **A set that asks for less, on a new computer.** Whoever knows the password and can write on the disk can put there a whole set of their own that opens with that password alone, with backups that they made. Nothing
  in the disk tells it from a real one, and a new computer has nothing to compare with. The window says what each one asks for before opening it: if you chose the password and the key together and it asks only for the
  password, don't open it. A computer that already has the set says it by itself, before anything is typed, and doesn't take up one that lacks the private key of its own backups.
- **A security key that answers without its PIN.** LordOS asks for the PIN of a key that was added with it, but some older keys (CTAP 2.0) answer the same without: then whoever finds the key doesn't need the PIN. With the
  password and the key together, the password is still needed. Telling which keys are like that when they are added is planned.
- **A program running as the person** can read the home itself, and can delete the backups of a connected disk.
- **Backups deleted by whoever has the disk.** Nothing says that one is missing, neither the newest nor one in the middle: Backups itself deletes some of them as time goes by. (Each `.use` has the name and a hash of the one before. LordOS doesn't
  look at them today.)
- **Whoever can write on the disk can stop the changes.** With a file that has the set's name and a very high number (`keys-2147483647.json`) nothing false is taken, and backups go on. But while that disk is in, a change of how they open answers that
  another computer changed them, and a new computer can't join from it. Without that disk, or without that file, both work.
- **A computer of the future that breaks X25519** would open what somebody copied today.
- **Losing every way.** Nobody opens them: not the person, not us.
