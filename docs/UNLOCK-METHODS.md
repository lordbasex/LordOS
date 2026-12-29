# Password, security key, or both

**Status: built, in development for 0.8.10.6, in no release. Tried with the software security key only.** The maintainer approved it on 2026-12-28; section
11 says what each app has. This is the design that the three share, put right where what was built is something else. What is written in each file, exactly, is in
[ENCRYPTED-DISKS.md](ENCRYPTED-DISKS.md) section 19 (safes), [PASSWORDS-KDBX.md](PASSWORDS-KDBX.md) 4.4 and [BACKUP-KEYS.md](BACKUP-KEYS.md). Where this file and `AGENTS.md`
differ, `AGENTS.md` wins.

What was asked, for Safes, Passwords and Backups alike: one question, "password only, security key only, or password and security key", also
for what already exists; several security keys in each; and the recovery key. What Backups copies, and where, is
[BACKUP-JOBS.md](BACKUP-JOBS.md). The three as they were before: [ENCRYPTED-DISKS.md](ENCRYPTED-DISKS.md) part A,
[PASSWORDS-KDBX.md](PASSWORDS-KDBX.md) section 4, [SYSTEM.md](SYSTEM.md) "Encryption".

Words: **Known** (in our code or tests today), **Reported** (a format's public documents say so), **To test**.

## 1. Summary

| Question | Answer |
|---|---|
| The choice | Three modes, the same words and the same sheet in the three apps. "Either of the two", which safes and vaults can have today, goes on working and is shown as what it is; it isn't offered for new ones |
| Several keys | Up to 16 in a vault and 8 in a set of backups. In a safe, as many as fit in its header: 32 ways at most, and about 19 keys with short identifiers; one more is refused before anything is written. Any one of them is enough. The sheet asks for the second one right after the first |
| Both needed | The two secrets are mixed **before** they open anything, once per security key. No lock is left that the password or the key opens alone, and nothing in the file says whether a password is right without the key |
| Recovery key | Always there, always replaced and never only removed. It opens **alone**, in every mode |
| Changing the mode | Add the new ways, read them back from the disk, prove that they open, and only then take the old ones off, all in one step (section 7) |
| A spare key kept somewhere else | Isn't needed to change the password or to take another key off: it goes on working (section 5.2; not in a vault with "key only" or "either"). "Remove this key", by its name, is for one that was lost or stolen |
| Copies from before | Open with what they opened with. Nobody can change that. The sheets say it, and offer what does solve it (section 8) |
| Other programs | A safe that needs both: other Linux systems open it with the recovery key only. A vault with "key only" or "both": KeePassXC and phones open it with the recovery key only |
| New root actions, helpers, libraries | None |

## 2. What each mode protects from

| What somebody has, besides a copy of the file | Password only | Key only | Key only, the key has a PIN | Both |
|---|---|---|---|---|
| Nothing else | guessing, as slow as Argon2id makes it | nothing to guess | nothing to guess | nothing to guess |
| The password (seen, guessed, used elsewhere) | **opens** | no | no | no |
| The security key | no | **opens** | no, **if that key keeps the PIN** (below): it blocks itself after 8 wrong ones (Reported) | guessing the password, slowly |
| The password and the key | opens | opens | needs the PIN too | **opens** |
| The recovery key | **opens** | **opens** | **opens** | **opens** |
| A program running as the person while it is open | reads it | reads it | reads it | reads it |

Two things to say plainly to the person:

- **"Both" is as strong as the place where the recovery key is.** On paper, away from the computer, never in a photo or in the same drawer
  as the security key.
- **"Key only" with a PIN on the key is already two things**, one to have and one to know, and the key itself counts the wrong tries. It is
  worth suggesting. LordOS never sets one by itself on a key that has none: other services use that key too. The person can, in its own sheet.

**The PIN isn't enforced by every key.** It is the key that asks for it, not the file. A key of CTAP 2.1 has two secrets for each credential, one with the PIN and one without (Known: our software key,
and the standard), so what was made with the PIN doesn't open with a touch. One of CTAP 2.0 may answer the same without it (Reported): then whoever has the key opens with a touch, and the PIN protects
nothing there. No program can tell from outside, so LordOS asks: right after a key is added with its PIN, it is asked for the same answer **without** it. That is one more touch, said before. If both
answers are the same, the sheet says that this key opens without its PIN; if the answer can't be had, it says that it isn't known. It isn't taken for good.

**Why the credential isn't marked to refuse without the PIN** (`credProtect`, level 3). A key that has it says "that credential isn't mine" to whoever asks without the PIN, also when no touch is asked for (CTAP
2.1, 6.2.2, step 7.4). That question is how LordOS knows which of the keys that are plugged in is the right one *before* giving it a PIN. Without it a PIN would be given to a key that isn't its own, which counts it
as a wrong one, and eight lock it.

## 3. What there was before this

| | Safes (LUKS2) | Passwords (`.kdbx`) | Backups |
|---|---|---|---|
| Password only | yes | yes | yes, the only one |
| Security key only | yes | yes: the recovery key is then the file's own password | no |
| Password **or** key | yes, any way opens | yes, any way opens | no |
| Password **and** key | no | no (password and *key file*, yes) | no |
| Several security keys | yes | yes, up to 16 ways | no |
| Recovery key | always | always | **no: a lost passphrase loses the backups** |
| What the ways lead to | the volume key, one slot each (`luks2.c`) | the ring key, which opens the file's key (`kways.c`) | **nothing: the key is computed straight from the passphrase** (`bkc_derive`) |

The last row decides most of what follows. A safe or a vault can change how it opens without touching its contents. An encrypted backup of
that kind can't, because its passphrase *is* its key (section 6.3).

## 4. What the person sees

### 4.1 The question

The same sheet when a safe, a vault or the first encrypted backup is made, and later from **How it opens…**:

1. **What is needed to open it**: Password · Security key · Password and security key. Each has one line on what it protects from. None is
   marked as the best one.
2. **Your security keys**, for the last two: a name for each, **Add another…**, **Remove**. With one only, a note that stays there and in
   the app: "You have one key. If it breaks or is lost, only the recovery key opens this."
3. **Recovery key**: made now, shown, printed or saved, and part of it typed back. The button that finishes stays off until then.

What the sheet never has: a default that is weaker than what there was, a way to skip the recovery key, or the word "slot".

### 4.2 Opening

| Mode | What it asks |
|---|---|
| Password | the password |
| Key | "Plug in your key and touch it", and its PIN if it was added with one |
| Both | the password first, then the key. The password isn't tried alone, so a wrong one is only known after the touch: "The password isn't right (your key is)" |
| Any | "Use the recovery key…" |

A key that isn't one of these answers that it doesn't know the credential (Known: `FIDO_ERR_NO_CREDENTIAL`; some keys may want the touch
first. To test), and a wrong password only fails after the right key has answered. So "this isn't one of your keys" and "the password isn't
right" are never confused.

### 4.3 For what already exists

**How it opens…** is in the menu of a safe (Files, Passwords → Safes), in Passwords → Settings → Unlocking, and in Backups → a job →
Protection. It says how it opens today, asks for that first, and then shows 4.1 with the mode it has already chosen. A vault that is still
an `.lvault` is offered to become a `.kdbx` first; its format gets nothing new.

### 4.4 Which way is asked for first

Approved by the maintainer on 2026-12-29, with the picture. One component for everything that opens in more than one way
([`sdk/openways.jsx`](../sdk/openways.jsx), [`sdk/openwaysmodel.js`](../sdk/openwaysmodel.js)), when it is opened and when a change asks who is there:

- **First, the usual way**, ready to be used: the one that opened that thing last on this computer; the first time, the one it was made with. "Password
  and key" is one way, not two.
- **More Options**, under it, opens a list in place of the fields: a glyph, the name and one line for each way that this thing has, the usual one first and
  the recovery key always at the end. Several security keys are one row. Picking one goes back to the fields, now that way's; Escape goes back without changing
  anything. What was typed for another way is cleared. With one way only there is no link.
- **A way that can't be used now is there, with its reason.** A key that isn't plugged in can be picked, and it is asked for. With the PIN of the key that
  is plugged in locked, its row is dimmed and says so, and it can be picked all the same: that key may not be the one that opens this.
- **Nothing new is asked of anything**: the ways are what each app already reads before opening (a safe's LUKS2 tokens, the open block of a `.kdbx`, the open
  part of a backup's `keys-<n>.json`), and the state of the key is what the sheet had already.
- **A way that this computer doesn't answer for** (section 6, the notice of what asks for less) is listed, and is never the first one or "the one you used last time".

**What is remembered**: which way, and nothing else. Not which key, how many times or when. The recovery key never becomes the usual way: who uses it has
usually lost the other one. A word that is missing, isn't one of ours or is of a way it no longer has means the way it was made with.

| | Where it is | Who writes it | New |
|---|---|---|---|
| Safes | `used`, the date of each way's last use, in `safes.json` | lord-server, once it has opened | nothing: it was there, and the settings window shows it |
| Passwords | `v-<id>/lastway`, one word (`password`, `fido`, `both`, `keyfile`, `passkey`) in the vault's own folder of this computer, 0600 (`last`, beside it, is another thing: the last version of the file that was here) | `lord-vault`, once it has opened; `last` in `main` of its `status`, for the Passwords app and the desktop's own window | the file and the field. Approved by the maintainer on 2026-12-29 |
| Backups | nothing: a set has one mode, and the recovery key | | nothing |

In Passwords nothing is remembered of a vault that opened only to be looked at because it asks for less than it did, nor said of one that is in that doubt; nor of an
`.lvault`, which has no folder of its own here: it starts with the way it was made with. A `.kdbx` doesn't say from outside whether another program gave it a key file. So a
vault of the list shows the ways that this computer knows of, and "Password + key file" and "Key file" come into the list only once what it had has failed to open it. A file that is opened or added for the first time shows
all the ways there can be, its password first.

**Which places have it**

| Place | |
|---|---|
| Safes: opening one and every change in its settings | Approved, not built in yet |
| Passwords: opening a vault, also when an app or the browser's extension asks for it; another vault or a copy; confirming a change | Yes |
| Backups: opening, confirming a change | Approved, not built in yet |
| Trying the recovery key ("Check…") | No: it is that key that is being tried |
| The new password or key of a change, a new safe | No: that is choosing what it will need (4.1), not showing what it has |
| `lordos-backup unlock`, in the Terminal | Its own way: a password or `--recovery`. A security key is never asked for there. It can name the ways that there are; it has no list to pick from |
| A disk's password, the keyring, Wi-Fi, servers and databases | No: they have one way, or it is another computer's to say |
| The sign-in screen, the lock screen and the administrator's question, with a security key ([LOGIN-KEY.md](LOGIN-KEY.md)) | Later: the version after 0.8.10.6, with this same component |

## 5. "Both", in cryptography

### 5.1 One combined secret per security key

For each security key, when it is added:

```
hs    = hmac-secret(key, credential, salt)              32 bytes; only that key can compute them, after a touch
sk,pk = an X25519 pair whose private half comes from hs
a     = 32 bytes more that come from hs: the secret half
```

Each time its way is locked, with a new X25519 pair `e`, `E` of which `e` is forgotten at once:

```
S     = X25519(e, pk) = X25519(sk, E)
K     = BLAKE2b-256(key S || a, "LordOS safe both 2" 0 || E || pk)
```

and what opens the file comes from **`K` and the password together**: in a safe, base64(`K`) and the password are what its slot's Argon2id takes; in a vault and in a set of backups, `K` is mixed with the password's
Argon2id. The piece is one and the same for the three (`server/src/vault/both.c`), with published vectors that another program made (`server/tests/both_vectors.py`).

- **All or nothing.** Without `hs` the password can't be tried, not even slowly; without the password `hs` opens nothing. No "is this
  password right" value is stored.
- **Per key.** Two keys are two independent ways. Taking one off says nothing about the other.
- **Argon2id runs once** to open, however many keys there are, with the cost each app uses today. It is what protects the password when the
  key and a copy of the file are both stolen.
- **The PIN flag** is kept with each way: a key can give another answer with a PIN than without it (Known, `ctap2.h`). It says how to ask, and proves nothing: section 2.
- **The format is version 2 from its first release.** The one that was designed first had only the public half, and was never released. An independent review found that whoever knew the password and could write the
  file, without ever having had the key, could make a whole safe or vault of theirs that opened with the person's password and key. To lock a way for a key, its secret half is needed now.
- Monocypher has X25519, Argon2id and BLAKE2b, and `lord-vault` links it already.

### 5.2 Why the public half

Changing the password, or taking off a stolen key, means wrapping a **new** secret for the keys that stay. With the plain answer of the key
as the wrapping key, each one has to be touched again, and the ones that aren't there are dropped (Known: that is what Passwords does today,
[PASSWORDS-KDBX.md](PASSWORDS-KDBX.md) 4.3). But the spare key is where we told the person to keep it: somewhere else.

With `pk` and `a` kept, the new secret can be wrapped for the spare without having it. What was weighed:

| | | |
|---|---|---|
| Touch every key at each change | as before | drops the spare, the one time it matters |
| Keep each key's answer inside the encrypted part | no touch needed | **no:** whoever has an older copy and could open it has the answers, and opens everything saved later |
| **Keep only what locks: the public half, and the secret half encrypted** | no touch needed | an older copy lets who could open it *lock* a way for that key, never open one. **This** |

A half is used again only if it is the one that was put there when the key was added, and each file has its own way of knowing it:

| | Where they are | What says that they are that key's | A key that isn't there |
|---|---|---|---|
| **Safe** | `pk` in the token; `a` in it too, encrypted for who has the volume key | a check in the token made with the volume key, and the list that this computer keeps of the ways it left there | is kept (U3) |
| **Vault** | the same, for who has the ring key. **Neither is in the encrypted part of the `.kdbx`** | a check made with the ring key, and the list this computer keeps (`known`) | is kept, if this computer knows it |
| **Backups** | both sealed inside the key set, and neither in the open | a hash of each way, inside too | is kept. The recovery key too, without being typed, but when the way of opening or that key itself changes: then a new one is made and shown |

In Passwords and Backups each one that isn't there is listed by its name, with what "Remove this key" does; in a safe, a key is taken off in its settings. One that doesn't match isn't wrapped for: the sheet says which it is, and that key is brought or left out. In Backups it is always left out: what doesn't match is that key's entry in the file, so touching it would prove nothing, and it can be added again. A key marked to be left out can't confirm the change either; afterwards the window lists the keys that open the backups now. Who opened a safe or a vault once knows its halves, and can make a check that is good: only the list that this computer keeps tells that. On a
computer that never saw it, it isn't noticed.

**Ways with "key only" in a safe have no halves**, because their token is systemd's, so that other systems go on opening them. There they aren't missed: taking a key off a safe wraps nothing again. It is only when a
safe goes from "key only" to "both", or back, that each key has to be touched, and one that isn't at hand stops opening it, after saying which.
**In a vault they have none either:** "key only" and "either of the two" are the block of version 1, as 0.8.10.5 writes it. There they are missed, because taking a way off a vault makes a new ring key: each key is touched for it, or left out, said by its name. Going from there to "both", or back, is the same.

### 5.2a When a file asks for less than it did

No format stops somebody who can write the file from putting another one there that asks for the password alone: such a file says nothing of a key. So each computer remembers, of the safes and vaults it has opened or
changed, that they needed both, and which ways they had. Before anything is typed, the sheet says that this one asks for less, that it has a way that was never seen here, or that it is another one, with **Cancel** as the first button. The yes
is for that very file: if it is changed before it opens, it is asked again.

| | Safes | Passwords |
|---|---|---|
| Opened anyway | only to be read, until the person says "It was me". Then it is closed, and opened again to be written | the same: then the vault is opened again |
| One that wasn't closed well | can't be opened only to be read (its journal has to be written first). It isn't opened, and who has shown its password or key may say "It was me" there, and open it | – |
| Remembered after only opening it | that it needs both, if it was opened with both and has no other way. Another way is told only when a password or a key alone is enough, or once something was changed here | all of it |
| Another file where it was | said only if this computer had made or changed the one before: two sticks with a safe of the same name aren't news | said |

In Passwords, a file that says nothing of how it opens, or not in a way that can be read (also one in KeePass's 3.1 format), where a vault that needed both was, counts as another one too, and is said before anything is typed.
It may be the person's own file, from which another program dropped the block of ways: opened anyway, with a key of the file that is the same, it is theirs again and isn't only to be read.

Passwords remembers more because there is one vault, or a few that the person added by hand; a safe is any file that comes on a stick. On a computer that never saw the file nothing is said, because it can't be known.

### 5.3 Not used

- **A key's challenge-response mode** (HMAC-SHA1, what KeePassXC calls YubiKey): same reasons as in PASSWORDS-KDBX.md section 4. It needs a
  programmed slot and the same secret in every key. Passwords opens files that another program made so (PASSWORDS-COMPAT.md 3); LordOS never makes one.
- **PIV, OpenPGP and NFC** on the key: another protocol and, for the first two, another daemon.
- **Splitting the secret so that any two of three open it:** nobody asked, and "which two?" is one more question.

## 6. In each app

### 6.1 Safes (LUKS2)

| | |
|---|---|
| Password; key; recovery key | As today: an ordinary slot, systemd's `systemd-fido2` token, systemd's `systemd-recovery` token |
| Both | One slot per security key. Its passphrase is the base64 of `K` (5.1), then the password as typed. The slot's own Argon2id does the slow part. A token of ours, `lordos-fido2-password`, keeps credential, salt, relying party, flags, the public halves, the secret one encrypted, and the check of 5.2 |
| Room | A header holds about 19 keys with short identifiers (Known). There is no other limit: a key that doesn't fit is refused before anything is written |

It is a slot like any other to LUKS2, so the format, the reader and its limits don't change.

**What opens it:**

| | Password | Key | Both | Recovery key |
|---|---|---|---|---|
| This version | yes | yes | yes | yes |
| A LordOS from before | yes | yes | **no**: it says the password is wrong | yes |
| Debian's `cryptsetup` | yes | no | **no** by itself | **yes**, typed as printed |
| `systemd-cryptsetup` with the key | – | yes (tried with our software key) | **no** | yes |

A LordOS from before reads the new token as one it doesn't know (Known: `L2S_OTHER`). It tries a typed password on that slot, which fails.
It doesn't count it as a way that lets the others go, so it can't be made to remove the last way it understands. Tried with 0.8.10.5's own `lord-vault` (`tests/safe_older.sh`).

### 6.2 Passwords (`.kdbx`)

A KeePass file has one key. In "key only" and "both", the **file's own password is the recovery key** (Known: "key only" is like that
today), and the ways that lead to it are in the block of PASSWORDS-KDBX.md 4.1, in a version 2 of it (4.4 there):

- a new kind of way, *password and security key*, and the password's own Argon2id salt and cost, once per block;
- the halves and the check of 5.2, in the block itself.

**What opens it, plainly:**

| | Password only | Key only | Both |
|---|---|---|---|
| LordOS, this version | password | key | password and key |
| KeePassXC on another computer | password | **recovery key** | **recovery key** |
| KeePass apps on a phone | password (To test: none was tried) | **recovery key** | **recovery key** |
| A LordOS from before | password | key | **recovery key** |

So **whoever uses the same vault on a phone or in KeePassXC every day should stay with the password**, or with password and *key file*,
which every KeePass program knows. The sheet says so before going on, naming what is lost, and doesn't pretend that the phone's app will
learn it.

- A LordOS from before can't read a version 2 block. It takes it as missing, looks at its own copy, sees that the copy doesn't belong to
  this file, and says the ways have to be added again (read in the code; To test). If somebody does that there, the new ways go. This
  version then notices, as it does today when another program changes something, and says it.
- **The vault locks by itself after 5 minutes.** With "both" that is a password and a touch each time. The sheet says it and shows the time
  next to it, to be changed there.
- **The key file** stays a choice of Passwords only, under "More ways".

### 6.3 Backups

New encrypted backups get a **key set**, a small file with the same construction, that several jobs share unless the person says otherwise:

```
keys-<number>.json, at the top of each destination's folder and on this computer
  open part     the ways: password, security key, both, recovery key; each wraps the set's key
  sealed part   (under the set's key) the private keys that open the backups, today's and the earlier ones;
                the two halves of each way (5.2); which computers may write (BACKUP-JOBS.md 6.3); the keys' names
```

- **Making a backup needs none of this** (BACKUP-JOBS.md section 6): it is sealed to a public key this computer keeps. Opening, looking
  inside and restoring do.
- **Taking something away** (a key, a password that somebody knows) makes a new pair for the backups from then on; the earlier private keys
  go on inside the sealed part, so the person opens all of them. Who had the old way and an old copy of the key file goes on opening the
  backups made before, and none made after. Nothing is encrypted again.

**Encrypted backups made before this version** have their passphrase as their key, and the salt it needs is on the disk next to them. So:

| | |
|---|---|
| Leave them as they are | They go on, with their passphrase, in their format, and nothing is copied again. **It is the only thing they can have:** no key, no recovery key |
| Ask for a key, or for both | A new set starts beside them in the new format. **Everything is copied once more**, and both take room for a time: the sheet has the number and says whether it fits. The old ones still open with the passphrase alone until they are deleted |

**As built for 0.8.10.6** ([BACKUP-KEYS.md](BACKUP-KEYS.md)): one set for all the encrypted backups of the computer, and the old ones stay as a second destination made only by
hand, which only the person deletes. Putting the old key inside the new set, so that the new ways also open the old backups, isn't built; it would be for comfort, and
closes nothing.

## 7. From one mode to another

### 7.1 Rules for all three

1. **Prove who it is** with a way that is there now. A key added in this session doesn't count, as in Passwords today.
2. **The recovery key first.** Either the person types the one they have, and it opens; or a new one is made, shown, and part of it typed
   back. Nothing is taken away before that.
3. **Each new key is tried before it counts:** made, asked for its answer, and asked again. Two answers that differ, and it isn't added.
4. **Add, read back, open, then remove.** What was written is read from the disk and opened with each new way before any old one goes.
5. **What is taken off goes in one write**, never one after the other, so that there is no moment with half of it.
6. **A change that was cut leaves the old ways and the new ones together.** That opens with either, so nothing is lost, but it isn't yet
   what was asked. It can be seen in the file itself (a combined way next to a password alone), so no note has to be kept: LordOS says "The
   change wasn't finished: the password alone still opens it", with **Finish** and **Undo**.
7. **Before any copy of a header or of a key file is written over, the one that stays is known to be on the disk**, and not only in the
   computer's memory. Reading it back isn't proof: after a write that failed, Linux can go on answering with what never got there. So the
   one that stays is given again with the same bytes, and that write has to be confirmed (`fsync`), first. If it isn't, the change stops
   there.
8. **No answer is "done" while the disk hasn't confirmed.** When it can't be known, that is what is said, with what to do: don't throw away
   the old password, and look again when the disk is back.

### 7.2 Step by step

A safe, from a password to "both". The others differ only in what is written.

| | Step | If everything stops here, it opens with |
|---|---|---|
| 0 | Both copies of the header are given again and confirmed, one and then the other | password, old recovery key |
| 1 | New recovery key: its slot, then the header, both copies. Shown; part of it typed back | + new recovery key, if it was written down |
| 2 | First security key: credential, answer twice; its combined slot; read back from the disk and opened | + both, with key 1 |
| 3 | Second security key: the same | + both, with key 2 |
| 4 | **One header without** the password's slot, any key-alone slot and the old recovery key; first copy, confirmed; second copy, confirmed | copy 1 whole: only the new ones. Copy 1 cut: copy 2 has the old and the new ones |
| 5 | The areas of what was removed are overwritten, once | the new ones |

Step 0 to 3 can be left at any point and nothing was lost. Step 4 is the only one that closes something, and it is one write.

- **Passwords** already does it all in one piece (Known: `change_keys`: a file beside, read back, opened with every way, one rename). What
  changes: the recovery key is shown and typed back **before** that rename, and not after, because in these modes it is also the file's own
  password.
- **Backups:** on this computer first, and then on each destination that is connected, `keys-<n+1>.json` is written beside `keys-<n>.json`,
  read back and opened, and only then is `<n>` deleted. In a cloud account: uploaded, downloaded again, opened, and then the old one
  deleted. A destination that isn't connected is changed when it is back; until then its row says "still opens with the old password".

### 7.3 Every change

| From → to | What is taken off | Also said |
|---|---|---|
| Password → key only | the password | other programs; PIN on the key; one key is few |
| Password → both | the password alone. **The new one has to be another:** a copy from before opens with the old one, so it says whether a guess is right without the key, and then only the key is left. Safes and Passwords refuse the same one (`same-password`); copies with passwords from even earlier can't be checked | other programs; both each time |
| Key only → both | each key alone (a password is added) | in a safe each key is touched, the spare too, or it goes, after saying which; the same in a vault; in Backups the spare is kept (5.2) |
| Both → password | every combined way. The keys are forgotten | weaker, said once |
| Both → key only | every combined way, for one of the key alone | the same |
| Either of the two → any | what the new mode doesn't have | "today either one opens it" |
| A key more | nothing | |
| A key less | that key | with one left: the note of 4.1. The last one can't go in "key only" and "both": change the mode |
| New password | the old one | older copies |
| New recovery key | the old one | older copies |

**Never:** a mode with no recovery key; "both" with a key file, a password or a key left alone beside it; finishing with one security key
without having said what happens if it is lost.

**A key that is reset** with its maker's program stops opening everything that was made with it, though it is the same piece of plastic
(Reported: a FIDO reset renews the key's own secret). The Help page says it.

### 7.4 Things kept elsewhere that have to follow

- **A safe's password kept in Passwords** (the *Safe* item): with "both" it is half of what is needed, and it still helps. With "key only"
  it opens nothing but old copies: the sheet offers to delete it.
- **A safe that opens with Passwords, whose vault opens with a password only,** is as strong as that vault. The sheet says so when "both" is
  chosen for a safe whose password is kept there.

## 8. Copies from before

The volume key of a safe, and in part the key of a vault, don't change when the ways do. So a copy from before the change (a backup, an old
version in the cloud, a stick in a drawer) opens with the old password, and for a safe **that also gives the key of today's file** (Known:
`tests/safe_e2e.sh` does it).

| | After going from a password to "both" |
|---|---|
| **Safe** | An old copy and the old password open today's file. To end it: **Make a new one…**, a new safe with another key, everything copied and compared, the old one destroyed if the person says so (Destroy, approved 2026-12-27). It needs as much free room as the safe holds. It isn't done by itself |
| **Vault** | The file's key is another one (its password is now the recovery key), and so is the ring key. An old copy opens with the old password and shows what the vault had **that day**; it opens nothing of today's. If a password was known to somebody, the passwords in it are what has to change |
| **Backups** | Earlier ones open with what they opened with; new ones don't |

LordOS removes the older copies it keeps itself, as it does today with a vault. It can't remove a copy from a backup or a cloud's history:
the sheet lists, for what is in one of the jobs of Backups, up to which date there is one.

**Encrypting a safe again in place** isn't proposed: a cut in the middle of 100 GB is one more state to recover from, and a new file beside
has none.

## 9. Who does what

- **`lord-vault` does all of it** for the three: typed secrets, the security key, the derivations, the wraps. It is where the FIDO2 client
  is, and the only sandbox for it. Backups asks it as safes do: requests of lord-server's own C code on the system channel, which neither
  JavaScript nor an app can write.
- **`lord-server` opens `/dev/hidrawN`** and passes the descriptor, as today. One thing at a time talks to a key: a second one hears `busy`.
- **Secret fields only**, with no ordinary field to fall back to, as in the safes' sheets. The Backups window uses `unlockSecret` already.
- **Hands and Alma:** the sheets are the person's at every level, `handsDeny: 'never'`, also in Backups, whose window can be lent.
  `lordos-backup` can't change how anything opens; it can open, with the secret typed on a terminal or a touch.

## 10. What isn't covered

- The computer's own start, encrypted drives in Disks, the sign-in screen and the session keyring.
- Opening by NFC, by a phone or by a fingerprint of the key's own (`uv`), which our client doesn't ask for.
- Knowing that a key is a real YubiKey (attestation). Any FIDO2 key with `hmac-secret` works or says that it doesn't.
- Machines' disks, Mail's private keys and the cloud's encrypted folders, each with its own key.
- A computer of the future that breaks X25519. With a copy of the file taken today it could then do without the security key: "both" would
  be as strong as the password, and "key only" in a vault or a key set would open. "Key only" in a safe doesn't rest on X25519 (systemd's
  token), and neither does a password alone. Backups' contents do (BACKUP-JOBS.md 6.5).

## 11. Approvals

| | What | Without it |
|---|---|---|
| **U1** | *Approved, built.* "Both" in safes: a slot whose token only LordOS knows (6.1) | No "both" in safes. The recovery key still opens it anywhere |
| **U2** | *Approved, built.* Version 2 of the block of ways in the `.kdbx` (6.2), and vaults that other programs open only with the recovery key, said before | No "both" in Passwords |
| **U3** | *Approved: for safes on 2026-12-28, for Passwords and Backups on 2026-12-29 (`AGENTS.md`, "Keys that aren't at hand go on working after a change"). Built.* Keys that stay are kept by what locks them, without a touch, when a password or another key goes (5.2). It changes what K4 was approved with | The spare has to be brought for each change, or it is dropped |
| **U4** | *Approved, built.* `lord-vault` does the same for Backups: new requests on the system channel, and the security key for the Backups window (section 9) | Backups stay with a passphrase |
| **U5** | *Approved for safes, built.* "Make a new one…" for a safe (section 8): two safes open at once, everything copied and compared, and the old one destroyed by the person | Only the warning |

**Not needed:** a root action, a helper, a system call, a permission of the sandbox, a library, a package, the network.

## 12. Stages and gates

Every stage: English, Spanish and Portuguese with the rest of the languages, the Help page, a security review of its own, and nothing of it
tried with a person's real safe or vault.

| | Contents | It is done when |
|---|---|---|
| **0** | The two test sheets (`SAFES-YUBIKEY-TEST.md`, `PASSWORDS-YUBIKEY-TEST.md`), which are still pending, **with two real keys**, one with a PIN and one without | both keys open a safe and a vault; what each does when a PIN is set *after* it was added is written down |
| **1** | The combined way as a piece of its own, with published test vectors; the software key of the tests | vectors made by an independent program (Python's `cryptography` and `argon2-cffi`) match; the parser of the new block and token is fuzzed; taking either half away never opens |
| **2** | Safes: the three modes, changing, several keys | section 7.2 cut at **every** write and every `fsync`, with writes lost and out of order, and with a disk that fails once and then answers from memory: there is always a way in, and the recovery key that was shown opens. `cryptsetup` opens every mode with the recovery key. A released LordOS opens it with the recovery key and damages nothing |
| **3** | Passwords: the same | the same with `vkdbx-test cut`; `keepassxc-cli` opens it with the recovery key, edits it and leaves the ways; one phone app tried; two computers, one with the version from before |
| **4** | Backups' key set | with stages 3 (password and recovery key) and 3b (security keys) of BACKUP-JOBS.md |
| **5** | Make a new one… (U5) | a cut at each step leaves the old safe whole; the new one's volume key is another |

Order: safes before Passwords, because the vault has more to lose. Each ships alone.

## 13. Not verified

- **One real security key has been tried**, without a PIN and only with safes (`SAFES-YUBIKEY-TEST.md`). The `.kdbx` and this are by our software key.
- Which real keys answer the same with and without their PIN (section 2). LordOS asks each one when it is added.
- What a released LordOS does with the new block of a `.kdbx`: read in the code, not run. With the new token of a safe, it was run.
- KeePass programs on phones, with any file of ours.
- That people understand the choices: only the maintainer has seen the sheets.
