# Backups: several jobs, several destinations, and the cloud (design)

**Status: stage 1 (section 16: several jobs, several disks, whole or in part, each with its schedule) is built and in development for
0.8.10.6; it is in no release, and 16.7 says what is left before it is. Stages 3 and 3b (encrypted backups that open with a password, a security key, both or a
recovery key), restoring on another computer (5) and the command's new words are built too, for the same version: [BACKUP-KEYS.md](BACKUP-KEYS.md) says exactly what,
and what differs from this design. The cloud (J3, stage 4) is approved, on 2026-12-29, for the version after 0.8.10.6, and nothing of it is built.** Where this file and `AGENTS.md` differ, `AGENTS.md` wins.

Backups copies the home folder to one place. What was asked: several jobs, each with its own source (the home, or one or more folders and
files, also outside it); one or more destinations for each, a disk or an account of Settings → Cloud, each with everything or only some of
it; and encryption with a password, a security key or both. That last part is common to three apps and has its own document,
[UNLOCK-METHODS.md](UNLOCK-METHODS.md). How Backups works: [SYSTEM.md](SYSTEM.md) "Backups". This replaces the design in [CLOUD.md](CLOUD.md)
section 10 (6.6 says why); what section 10 says of why an account's *folder* is refused as a destination stays true, and it stays refused.

Words: **Known** (in our code or tests today), **Reported** (public documents say so), **Measured**, **To test**.

## 1. Summary

| Question | Proposal |
|---|---|
| A job | A name, one or more sources, one or more destinations, one protection |
| A destination | A disk or a cloud account; everything the job covers or only what is marked; its own schedule and its own state |
| Today's backups | They become the first job, where they are. Nothing is moved and nothing is copied again (section 9) |
| Not encrypted, on a disk | Today's format, folders that can be opened in Files. Unchanged |
| Encrypted, on a disk or in the cloud | A new format, the same for both (section 6). **In the cloud it is always encrypted** |
| Backups by themselves, with a security key | **Never ask for it.** They are sealed to a public key. The key or the password is needed to look inside, to restore and to change how they open |
| Encrypted backups of today | They go on with their passphrase. A key means a new set beside them, and copying everything once more |
| One destination fails | The others don't notice (section 7). While there is one thread for all (stage 1), a disk that hangs in the middle of a copy does hold the others; with one for each destination (stage 1b) it doesn't |
| Root actions, helpers, libraries, packages | None |

## 2. What the person sees

One window with **Jobs**, **Restore** and **Settings**. The mock-ups are the maintainer's to look at and aren't in the repository.

- **Jobs:** the list at the side with one line for each destination, and the chosen job: what is copied, where to, and how it is protected.
- **A new job** starts from *Personal* (the home), *Work and code* (it asks for the folders, and leaves out what can be made again, 3.4) or
  *Choose myself*. Then where to, then the protection, which offers the one another job has.
- **Restore:** which job, which destination, which day, which files (section 8).
- **Settings:** what is common: pausing on battery and on metered connections, the menu bar item.

With one job and one destination, all of this is one row in the list: it doesn't get harder for whoever has that today.

## 3. Sources

### 3.1 Which

| | |
|---|---|
| The home folder, whole | yes, as today |
| Folders and files inside it | yes |
| A folder or a file on a disk opened from Files or Disks (`/media/<user>`, `/run/media/<user>`) | **yes, new** (J1) |
| A folder on a disk of this computer opened by the system (`/etc/fstab`: `/mnt/…`, `/srv/…`), if it is the person's | **yes, new** (J2). Today neither Backups nor any LordOS app writes there |
| A cloud account's folder (`~/Cloud`, or its mount) | no: reading it would download all of it |
| A network folder (SMB, NFS, SFTP) | not at first: one that doesn't answer holds whoever reads it. Later, and with a limit |
| The inside of an open safe | no: it would leave a copy outside of it. Its **file** is copied when it is closed, as today |
| The system (`/etc`, `/usr`, `/var`, `/proc`…), other people's folders | no. It is a backup of the person's things, by the person, without root |
| A `LordOS-Backups` folder | never: no backup of backups |

It is asked again at each run, by the folder that was really opened: a link in the middle that leads somewhere else is refused. lord-server
only **reads** the sources. What it can't read (files of another user, which containers leave in code folders) is counted apart, "37 files
that aren't yours", and isn't a failure.

**A source that isn't there** (its disk is unplugged) isn't an empty one. The rest of the job is copied, and its last copy is carried over
into the new backup (17.4). A source that is there and empty when the last backup had thousands of files isn't copied without asking: "It is
empty. Has it moved?".

**In stage 1:** each source is checked before and after each run (`bkj_source_check`). One that became a link, or is another disk now, isn't
copied: that backup counts as failed, with `backup.sourceChanged` and its name, `lastOk` stays, and thinning keeps the last backup that has it.
If all of them did, no backup is made and none is thinned. That the last backup lacks one is remembered only for the session: after
signing in again and until the next run, `lastOk` can be that backup's.

### 3.2 In the backup

The top of a backup is the home, as today, and only the branches that were chosen are in it. Each source outside of the home goes in
`.lordos-places/<number>/`, and `.lordos-places/places.json` says which one it was (the disk's name and id, and the folder). So:

- the first job's backups go on linking with the ones before, because linking goes by the path (Known: `try_link`);
- a folder added to a job, or taken out, touches nothing else;
- the walk doesn't leave the disk of each source (Known: `home_dev`), so each place is a walk of its own.

### 3.3 The same disk

| | |
|---|---|
| Source and destination on the same physical disk, also through partitions, LUKS or LVM (`/sys/dev/block`, readable by all) | allowed, with a warning that stays: "It is on the same disk. It saves you from deleting something, not from the disk failing" |
| Every destination of a job on that disk | the same, stronger, on the job |
| A disk that can't be told (a USB case with two, a RAID) | nothing is said rather than something false |
| The destination inside a source, on the same file system | refused, as today with the home (`bk_dest_in_source`), for each source |
| A source inside a `LordOS-Backups` | refused |

### 3.4 Code

A code folder has more files than a home, and most can be made again.

- **Leave out what can be made or downloaded again:** on for a job of the *Work and code* kind, off for the first job, which copies what it
  always did. Only by certain signs: `node_modules` next to a `package.json`, `target` next to a `Cargo.toml`, a folder with `pyvenv.cfg`,
  `__pycache__`, and any folder with a valid `CACHEDIR.TAG`. `build` or `dist` by the name alone aren't left out: they may be somebody's
  work. The job says how much was left out, and shows the list.
- **`.gitignore` isn't obeyed:** it has the files nobody wants in Git and everybody wants in a backup (`.env`, keys, notes).
- **Sockets, pipes and devices** are skipped, as today.
- **A Git repository in use.** Git writes an object before what points at it, so the folder is copied the other way round: `HEAD`, `refs`,
  `packed-refs`, the index and the logs first, and `objects` last. Whatever a reference that was copied points at is then in `objects`. If
  objects went away meanwhile (Git packs them again) it is done again, up to three times, and then the last copy stays and the page says so,
  as with an open safe. Uncommitted work is copied like any file. LordOS never runs `git`.
- **Databases that are running** (their files, not an export) may be copied half written, as today. Backups doesn't promise otherwise and
  says to export them.

### 3.5 Machines, Android, safes

| | |
|---|---|
| A machine (`.lordvm`) | As today, also outside of the home: running, its last copy of the disks stays; `"backup": false` leaves it out |
| Android's own data | Not reachable without root, so not in any backup; the page says it. `~/Android`, where it saves files, is in the home and is copied |
| A closed safe | Its file, whole when it changed |
| An open safe | Not copied; its last copy stays and the page says since when, as today |
| The Passwords vault, `.kdbx` or not | Copied, encrypted as it is |

## 4. Destinations

- **A disk:** as today (4.1 for what changes on it).
- **A cloud account:** any that is ready in Settings → Cloud, chosen from a list. It isn't added from Backups, which opens that page.
  Accounts of the kind *Encrypted folder* aren't listed: the backup is encrypted already.
- **Everything, or only what is marked**, folders and files, of what the job covers. What is added to the job later goes to the destinations
  that have everything, and not to the others: those say "There is something new in this job that doesn't go here".
- **Its own schedule:** every hour, day or week, or by hand. In the cloud, a day at first.
- **How long backups are kept:** today's rule, in each destination by itself (all of the last day, one for each day of a month, one a week
  after that; the oldest go when room is short, never the newest).
- **The room needed is said before**, from the count of the source: "It needs 21 GB; there are 535".
- **At most** 16 jobs, 8 destinations in each and 64 sources in each. Enough, and limits for the parser.

### 4.1 On the disk

```
<destination>/LordOS-Backups/
├── <host>-<user>/               the first job: exactly today's folder
├── <host>-<user>~<job id>/      each other job (8 hex digits; never the name, which can change)
│   ├── 2027-01-10-120000/       not encrypted: today's format
│   └── job.json                 its name, for whoever finds the disk
└── <host>-<user>~<job id>.v2/   encrypted: section 6. Nothing with a name in clear
```

An id, and not a number, so that two computers with one disk never meet, as they don't today. The id is only in the settings, so a folder that no
job here has is found by looking at the disk, and a job can go on with it (16.3).

## 5. Settings

`~/.config/lordos/backup-jobs.json`, written only by lord-server and validated each time it is read. **It isn't `backup.json` with more in
it**, because a LordOS from before keeps only the fields it knows when it saves that file (Known: `config_text`), and it saves it by itself
when it sees an encrypted disk: the jobs would be gone. The format, what is left in `backup.json` and how the two agree are in 16.2.

It says where the person's files go, so it is on the deny list (`fsprotect.h`), as `backup.json` is, and folder sharing asks it too
(`share/shfolder.c`: no folder with backups in it is shared).

## 6. Encrypted backups

**Decided by the maintainer on 2026-12-29, with the pictures of the screens:**

- **One set of ways for all the encrypted backups of the computer.** What opens them (a password, a security key, both, the recovery key) is
  chosen once and every job and destination uses it. A second disk or a second job asks for nothing new, and changing the ways changes them
  for all.
- **The backups from before stay, as a second destination of the same job, made only by hand.** Only the person deletes them. While they are
  there they are opened with their own passphrase, as always, and nothing is encrypted again. The sheet says beforehand how much the first
  backup of the new kind takes, and what can be done when it doesn't fit: another disk, less in that destination, or deleting old ones.

### 6.1 A backup every hour, and a security key

| | Making backups | Looking inside, restoring | Who gets this computer and its session password | |
|---|---|---|---|---|
| **A. The key in memory**, after one touch in each session | Wait for a touch after each sign-in. Forgotten, there is no backup | same key | needs the security key | today's way, with a touch in place of the passphrase |
| **B. The key kept in the session keyring** | alone | alone | **opens the backups**, without the security key | easy, and "key only" stops being true |
| **C. Sealed to a public key** | **alone; there is nothing secret to ask for** | password, key or both | can't open them | recommended |

**Recommendation: C.** A backup that depends on somebody remembering to touch something isn't a backup, and B gives the security key away. C
costs a new format, which SYSTEM.md already asks for because of other things today's lacks: names in clear, permissions and links that
nothing protects, and files that can be swapped for others.

With C, **"password only" stops asking at each sign-in too.** Today's encrypted backups wait, locked, until the passphrase is typed.

### 6.2 What needs what

| | This computer alone | The password or key |
|---|---|---|
| Copying, deciding what changed, uploading | yes | |
| Deleting old backups, making room | yes | |
| Dates, number of files and size of each backup | yes | |
| Checking that what is stored is what was written | yes, by the hash of what is encrypted | |
| **File names and contents, restoring** | | **yes** |
| **Changing how they open, a new key** | | **yes** |
| Making a first backup on another computer, into the same job | | once |

The private key is asked of `lord-vault`, which opens the key set, and is in lord-server's locked memory while something is being restored
or looked at, and 10 minutes more, or until **Lock**. Today the key is there from the moment the passphrase is typed until the session ends.

### 6.3 Who wrote it

With a passphrase, only who knows it can write a file that opens. With a public key **anybody who has it can**, and a `.bashrc` planted in a
backup would be restored as if it were the person's. Today's tests refuse that (`backup_forged_test`), and it can't be lost. So each backup
is also **signed**:

- Each computer has a signing key of its own, made for each key set and kept in `~/.local/share/lordos/backup/`, 0600, on the deny list,
  never copied by any backup. **It is a new stored secret** (J5). Who has it can't open anything. With write access to the destination too,
  they could add a false backup; but who reads that folder can already write in the home itself.
- The computers that may sign are in the sealed part of the key set. A restore writes only what a backup signed by one of them says, and
  compares each piece with what was signed before opening it. Then links and permissions can be restored too, which an encrypted backup of
  today leaves out because nothing says who made them.
- **The public key comes from this computer's own copy**, never from the destination. Otherwise somebody with the disk could put theirs and
  read everything after that. A key set there that isn't the one here, or a later one, is told, and only opening it here makes it this
  computer's. As built, backups go on meanwhile, sealed to this computer's own key: this design said that they stop, but then a file that anybody
  puts on the disk would stop them.
- Each backup says which one came before. A missing one in the middle is noticed. **The newest ones deleted, or an old state put back, isn't
  noticed on a new computer,** which has nothing to compare with.

### 6.4 The format

```
<folder of the job>/                          the same on a disk and in an account
├── keys-<n>.json                             the key set (UNLOCK-METHODS.md 6.3)
├── encryption.json                           {"v":2}: a LordOS that finds this folder stops, says it can't read it and writes nothing
├── data/<2 hex>/<32 hex>                     the contents, encrypted; the names are random. As built: BACKUP-KEYS.md
└── backups/2027-01-10-120000.list            what was in that backup, encrypted
                              .use            which pieces of data/ it uses, their hashes; signed. No names
```

- **Each piece is a file in the public `age` format** (X25519, ChaCha20-Poly1305 in 64 KB chunks; the specification is at
  age-encryption.org). So what is inside can be opened without LordOS, by a program that is in Debian, which also answers a question of
  [#316](https://github.com/lordbasex/LordOS/issues/316). We write our own reader and writer, with the vectors its authors publish: no new
  library. The alternative, one more format of ours on XChaCha20 as in `LBK1`, saves little and nobody else could open it.
- **The list** has, for each file: path, kind, size, permissions, dates, a link's target, and in which piece it is, from where, and how
  long. It is what a restore, *ls* and Restore's screen read.
- **What didn't change isn't copied again:** the new list points at the piece there was. It is told by path, size, date and permissions, as
  today, against an index of the last backup kept in `~/.local/share/lordos/backup/`. If the index is lost, either the person opens the
  backups once, or everything is copied again. It asks.
- **Small files go together** in pieces of up to 64 MB, each file encrypted by itself inside. In an account, thousands of small files are
  what took hours in #208.
- **To free room, the files of a piece that is mostly unused are read again from the home**, into a new piece, and the old one is deleted when
  the last backup that uses it goes. This design first said that such a piece is written again without opening it. It can't be: the lists of
  earlier backups say where in the piece each file is, and they are encrypted and signed, so a copy that runs by itself can't open them to
  correct them. **Nothing already written ever changes.** What decides is what is read at that moment, by its size and its hash: the same
  content is the same version, anything else is a new one, and a file that is gone isn't in that backup. At most 256 MB in one backup, and
  only when the disk has room to spare; what Backups says a folder takes counts those pieces.
- **Large files go in pieces of at most 1 GB.** That is what an upload has to have ready on this disk, what is lost if it is cut, and what
  fits on FAT32. No hard links are needed, so an encrypted backup no longer takes its full size each time on exFAT and FAT32.
- **A file that changed is stored whole.** Storing only what changed in it is [BACKUP-CHANGES.md](BACKUP-CHANGES.md), not approved; the list
  can already say that a file is in several pieces, so it would fit without another format.
- **Atomic:** pieces first, then `.list`, then `.use`, each confirmed. A backup exists when its `.use` is there and right. What a cut leaves
  in `data/` is used by the next run, or removed after it.
- **Browsing one in Files** doesn't work any more; it already showed files that couldn't be opened. Restore shows them once open.

What it still shows to whoever has the disk or the account: the computer's and the user's name, how many jobs, when each backup was made,
about how much is new in each, and how many security keys open it. Not the names of files, folders, jobs or keys.

**Speed.** Measured once, on one core of a Core i9-10900 that was in use, our copy of Monocypher built with `-O2`: sealing a file's key 0.15
ms, so 90 s of processor for the first backup of 600,000 files, and nothing for the ones that don't change; XChaCha20-Poly1305 440 MB/s. A
Raspberry Pi isn't measured, nor is ChaCha20-Poly1305 as `age` uses it.

### 6.5 What it doesn't protect from

- **A program running as the person** can read the home itself, and can delete the backups that are connected or in an account, as today. A
  disk that is unplugged between backups is the answer to that, and the page says so.
- **The provider deleting everything.** That is why there is more than one destination.
- **A computer of the future that breaks X25519** would open what somebody copied today. Today's passphrase format doesn't have that
  weakness. `age` has a newer kind of recipient against it (Reported), which needs ML-KEM, and we have none. The format says which kind each
  piece uses, so it can be added.
- **Losing the password, all the keys and the recovery key.** Nobody opens them.

### 6.6 In the cloud, and rclone's own encryption

| | rclone `crypt`, as CLOUD.md section 10 said | **Our pieces, and rclone only carries them** |
|---|---|---|
| Key while uploading | rclone has it, whole. **What uploads can read everything**, so either a touch in each session or the key in the keyring (6.1, A or B) | none |
| Opens without LordOS | with rclone and the password | with `age` and the private key, which LordOS shows when asked |
| Security key, several, recovery key | not in rclone: only by keeping its password somewhere | the same as on a disk |
| Requests for a home of small files | one for each file and version | one for each piece |
| Versions | moving in the provider what was replaced: not every provider can | nothing is moved |
| rclone's calls | `sync/sync`: a new one, broad | `operations/copyfile`, `list`, `about` (on the closed table) and **one new**, `operations/deletefile` (J3) |
| Work | less | the format of 6.4, which disks need anyway |

**Recommendation: ours.** One format, one restore and one set of tests for disks and accounts. rclone never has the key and doesn't see a
name.

- A piece is made in `~/.cache/lordos/backup/`, encrypted, uploaded with `copyfile`, compared by size and by the provider's hash when it has
  one, and deleted. At most 2 GB there at a time.
- It never goes through the mount or its upload queue, so **Stop** stops, which is what #208 was about.
- `deletefile` is limited in C to `LordOS-Backups/<this job>/` of that account and to the names of 6.4.
- The provider's own limits (requests per second, a daily quota, its trash that goes on taking room) differ, and only what is tried is
  promised, as with *Verified providers*.
- **Checking:** sizes at each run, from the list. Reading everything back downloads it all, so only when asked for, and never on a metered
  connection.

## 7. Running

### 7.1 Each on its own

**Stage 1 keeps the one backup thread of today**, which serves every job in turns (16.4). It needs no approval, and it already keeps the
promise for a destination that is missing, full, refused, locked or failing: that one ends or doesn't start, says why, and the next one
goes. There are two things it can't do:

- **A disk that stops answering in the middle of a copy** holds the thread, and with it the other destinations. Today it holds the only one.
  The window says which disk it is.
- **Two at once.** While a first backup of hours goes to one disk, the hourly one of another waits.

**J7** ends both: one thread for each destination that is working, all at the lowest priority as today, at most three at once, and two jobs
with the same disk or account still in turns. Stage 1 is built so that it is then a small change: all that belongs to a destination is in
one structure, and the engine keeps nothing in static variables.

| | |
|---|---|
| Restoring | Goes first. A backup that is copying steps aside at the next file, and goes on where it was afterwards |
| Editing or deleting a job while it copies | Stops that one, and only it |
| Pause, Stop, Copy now | For one destination, a job or everything |

With J7, two threads read the same source twice. Accepted: reading once for several destinations ties the fast one to the slow one.

### 7.2 What each one says

| State | When | Then |
|---|---|---|
| Up to date | | "today 13:51 · next at 14:51" |
| Copying, uploading | | how much, how long, Pause and Stop |
| Not connected | the disk isn't there | It goes when it is plugged in. It isn't an error until it is late (7.3) |
| No connection | the network or the account | tried again after 5 minutes, 15, then an hour |
| Waiting | on battery, on a metered connection, another job on that disk | why |
| Full | no room even without the older ones | what it needs and what there is. Nothing is deleted from another job |
| Needs you | sign in to the account again; the destination isn't the one it was; a source is gone | the button that solves it |
| Failed | anything else | what happened, and Try again |
| Some files are missing | done, but some couldn't be read | how many and which |

- **Metered:** Cloud's option *Pause on metered connections* (on at first) also holds these uploads. It doesn't hold a disk.
- **Slow:** a week's upload is normal the first time. A run in an account goes on where it was after turning the computer off, because
  pieces already there aren't sent again.
- **Another disk in the same place** begins its own backups, as today. In the new format (stage 3) each destination's folder has an id, and
  one that isn't the expected one is asked about first.

### 7.3 The menu bar item, and notices

One item for everything, still off at first.

- **It turns** while something is copied. **Its badge** is for what has to be done: something failed, needs the person, or is late. A disk
  that lives in a drawer isn't a fault: *late* is 7 days for a disk that was taken out, and three times the schedule for the rest. With only
  one job and one destination it is as today, at once.
- **Its menu:** a line for each job, the worst first, at most four ("Personal: up to date · OneDrive 38 %", "Work: the external disk, 9 days
  ago"); Copy Everything Now, or Stop; Open Backups.
- **Notices:** once for each destination and each cause, not at each try. "Copy now" tells the end of what was asked, in one notice.

## 8. Restoring

1. **Job → where from → when → what.** *Where from* starts at the fastest one that has it (a disk that is connected, before an account) and
   says which days each has. When one has only some folders, it says that, and what isn't there isn't shown as deleted.
2. If it is encrypted, it asks for the password, the key or both, or the recovery key. The days can be seen before that.
3. **Where to:** its own place, or a folder. For a place outside of the home, only if that disk is there and may be written; else a folder
   is asked for. What there is isn't replaced unless the person says so, and today's protections stay (`fsops_protected`, safes, links that
   lead outside).
4. From an account, it says how much has to be downloaded, and checks each piece before opening it.

**On a new computer:** Backups starts with **I already have backups**: a disk that is plugged in, or an account signed in to in Settings →
Cloud. It lists what is there by computer, asks for the password and key, or **the recovery key alone**, and shows the jobs with their
names. The home's files go into the new home, whatever the user is called now. At the end it asks: only restore, or also **go on with this
job from this computer**, which adds this computer to the ones that may sign, makes the index from the list and doesn't copy again what is
the same. The other computer, if there still is one, keeps its own folder.

**In stage 1**, for a disk: a new job with a destination on it, and the backups that are found there (16.3). There is no "only restore" apart: by
hand is that.

What is needed for that is on the recovery key's page: "the disk or the account, and this key". For whoever keeps the account's own password
only in the vault that is in the backup, that is a circle: the page says to keep it out of there.

## 9. From today to the first job

| | |
|---|---|
| Settings | `backup.json` becomes the job *Personal*: the home, the same exclusions, schedule and battery, and its destination, if there is one |
| The disk | Not touched: the folder `<host>-<user>` is that job's, on every disk it has. The next backup links with the last one |
| An encrypted one | The same, with its passphrase, its key and its format |
| Run how | In `backup.c` when it starts, not in a migration of the package: it is each person's. Until the new file is whole on the disk, the old one counts, so it can be cut and done again |

**An older LordOS**, by going back or on a second system with the same home, finds `backup.json` with the first job's first disk and goes on
with it, in the same folder. It doesn't see the rest. What it changes there is taken into the first job when this version starts again
(16.2).

## 10. The command and agents

- **Stage 1 changes nothing in `lordos-backup`** or its channel: each verb does what it does, with **the first job and its first
  destination**, so scripts go on. `status --json` has the other jobs too, because it is `lord.backup.status()`.
- **With J9 (built):** `jobs`, and `--job NAME` and `--dest NAME` on the verbs that act on a backup; `now --all`; and `unlock`, which opens encrypted backups with a
  password or the recovery key, typed on a terminal. Not with a security key in 0.8.10.6, though it was approved: any program of the person's could ask for a touch that
  they give for something else. The window asks for it, and says what for ([BACKUP-KEYS.md](BACKUP-KEYS.md) section 6).
- **Only in the window, also then:** making, changing and deleting jobs, a cloud destination, sources outside of the home, and everything
  about how a backup opens. An agent with a Terminal can use the command (accepted when it was approved), and those are the ones that would
  send the person's files somewhere new.
- **Hands:** the window goes on being the person's, and can be lent as today, with every button that saves, deletes, copies or restores
  marked final. The sheets of how it opens are never lent.
- **An isolated app has no `lord.backup`** (Known: the broker has no verb for it), and gets none.

## 11. What of #316 is in, and what isn't

Issue [#316](https://github.com/lordbasex/LordOS/issues/316) is a proposal by a contributor, taken as input.

| Asked for | |
|---|---|
| Several jobs, each with name, source, destination, schedule and protection; Jobs, Restore and Settings; restoring by job; run, pause and stop each; the result of each run; cloud, encrypted | **in** |
| Backups that other programs can open | **in**, for the new format (6.4) |
| Several running at once | with J7 (7.1) |
| One destination for each job, and groups to put jobs together | **otherwise:** one job with several destinations. The same three copies are one thing to look at, and not three jobs and a folder |
| Stay in the home folder first | **no:** the maintainer asked for work folders, which often aren't there |
| How many to keep, by day, week and month | later: three choices (as today, only the last 30 days, only the newest), not a table to fill in |
| A mirror, only the last copy | later, as "only the newest" above. A real mirror also copies the mistake: what is deleted here is deleted there within the hour. Not as the only destination of a job |
| A trial run with its list | later. Before starting, only how many files, how much, and whether it fits |
| A start time | **in**, for each day and each week |
| No sleeping until it ends | later |
| Turning the computer off at the end | no |

## 12. What isn't covered

- Backups of the system, of other people's files, of Android's data, and moments that are the same for a whole disk (Btrfs snapshots): files
  that change together (a database, a repository while Git packs it) are as good as 3.4 says.
- What two jobs both have is stored twice.
- Network folders as a source.
- One disk's worth of backup over two disks.
- Two computers writing in one job at once.
- Deleting one file from all backups.
- A destination inside an open safe: not refused today, and stays so; but it doesn't let the safe close. The new format makes it
  unnecessary.

## 13. Approvals this needs

**J1, J2, J4, J5, J6, J7 and J9 were approved by the maintainer on 2026-12-28,** with the limits written in `AGENTS.md`; section 17 has the first ones
exactly. **J3 (the cloud) was approved on 2026-12-29 for the version after 0.8.10.6; it isn't built.**

**The first part of stage 1 (section 16) needs none of these.**

| | What | Recommended | Without it |
|---|---|---|---|
| **J1** | lord-server reads, for a job, folders outside of the home on disks the person opened (3.1) | yes | Only what is in the home |
| **J2** | The same for the person's own folders on disks the system opens in other places (`/mnt/…`): **a)** read them as a source; **b)** write a `LordOS-Backups` there, and nothing else, as a destination | a) yes. b) yes, only that folder, made by the person's choice, if it is theirs and on a local disk | Such a disk has to be opened from Files, or it can't be used |
| **J3** | Uploads by themselves, on a schedule, to the person's own accounts, always encrypted; and `operations/deletefile` on the closed table of rclone's calls, only inside `LordOS-Backups/<job>/` | yes | No cloud |
| **J4** | The format of section 6.4 for new encrypted backups, made by lord-server itself. It adds to `backup/crypt.c`: X25519 and ChaCha20-Poly1305 (IETF) from Monocypher, and SHA-256 with HMAC, which `age` uses, from our own code | yes | No security key without a touch in each session |
| **J5** | A signing key kept on this computer (6.3), 0600, on the deny list, with EdDSA from Monocypher in lord-server | yes | A backup that anybody with the disk can add files to |
| **J6** | `lord-vault` hands the private key of a set to lord-server while something is restored (6.2) | yes | Every file through `lord-vault`, much slower: more to build, and what is restored is in the home anyway |
| **J7** | `AGENTS.md` says that "one backup thread" does it all; it becomes one for each destination, and never two on one (7.1) | yes, early | One disk that hangs stops the others |
| **J9** | The new words of the command (section 10), and what it doesn't do | yes | The command only knows the first job |

and **U1** to **U5** of [UNLOCK-METHODS.md](UNLOCK-METHODS.md) section 11.

**Not needed:** a root action, a helper, a system call, a sandbox permission, a library, a package, a new address on the network. (There is
no J8: the two new files of stage 1 go on the deny list, which only takes away.)

## 14. Stages and gates

Each one can ship by itself, in this order, and each has its texts in every language, its Help page and its own security review.

| | Contents | It is done when |
|---|---|---|
| **1** | Several jobs, several sources in the home, several disks, whole or in part, each with its schedule and state. Section 16 has the exact contract and the split. **No approval needed** | 16.7 |
| **1b** | Sources and destinations on other disks, and a thread for each destination (J1, J2, J7). Section 17 has the exact contract and the split | 17.9. (J9, the command's words, when it is approved: its fuzz with them) |
| **2** | Code (3.4) | A repository with commits, `git gc` and rebases going on during 200 backups: `git fsck` finds each restored one right, or the page said that it stayed with the earlier copy |
| **3** | The new format on disks, with the key set (J4 to J6, and stage 1 of UNLOCK-METHODS.md) | `age` opens ours and we open its; its published vectors; the readers fuzzed; `backup_forged_test` for the new format, with the public key in the attacker's hands; the power cut at every step on ext4, Btrfs and exFAT |
| **3b** | Security keys for backups: key only, and both | **Two real keys**, and the changes of UNLOCK-METHODS.md 7.3 cut at each step |
| **4** | The cloud (J3) | A home of 100,000 files up, changed for a week, restored on another computer with only the account and the recovery key, on two providers of the verified list; the network cut at any moment; a full account; Stop leaves nothing uploading |
| **5** | Restoring on a new computer and going on with a job there | The same with a disk |
| **6** | From the list of section 11, what the maintainer wants | |

The cloud and the keys come after the format because both rest on it. **They don't rest on each other:** the format with a password and the
recovery key can ship first, then the cloud, and the security keys when they have been tried with real ones. A key is one more way in the
key set, and changes nothing in what is already stored.

## 15. Not verified

- What says Known was read in the code of 2026-12-28. What was built since then, and how it was tested, is in 16, 17 and [BACKUP-KEYS.md](BACKUP-KEYS.md).
- A real security key, in anything: all of it was tried with one made in software.
- That copying `objects` last is enough with worktrees, submodules, `alternates` and other programs that write repositories (libgit2, JGit).
  The gate of stage 2 is there for that.
- Uploading: no provider, speed or limit has been measured with pieces of 64 MB, and 64 MB and 1 GB are guesses to be measured.
- The Raspberry Pi: speed, and memory with a list of 600,000 files.
- How long it takes to build. There is no measured basis, so no number is given.

## 16. Stage 1, exactly

Several jobs; several sources **inside the home**; several **disk** destinations, whole or in part; each with its own schedule and state;
today's two formats (plain, and encrypted with a passphrase). No new native function, verb, root action, helper or stored secret. The names
below are what the pieces of 16.6 agree on: changing one is a change here first.

**It is built**: the pieces of 16.6 are joined. What building them corrected is in the text, which says what the code does; what is shaped for
section 17 says so. "Today" in this section is what Backups did before it (0.8.10.5 and older).

### 16.1 Words and limits

| | |
|---|---|
| **Job id** | 8 lowercase hex digits, random, made by lord-server, never used again. **`00000000` is the first job's:** the one made from `backup.json`, or, when no job has it, a new one that covers the whole home |
| **Destination id** | 8 lowercase hex digits, unique among all |
| **rel** | A path in the backup's tree, by `bk_rel_valid`. `""` is the whole home |
| Limits | 16 jobs; 8 destinations and 64 sources in each; 256 marked items in a destination; 56 exclusions in a job; a name of 1 to 64 characters without control characters. The file: 512 KB. They are the `BKJ_` names of `backup/jobs.h` |

### 16.2 The settings

`~/.config/lordos/backup-jobs.json`, 0600:

```json
{
  "version": 1,
  "rev": 12,
  "pauseOnBattery": true,
  "off": false,
  "jobs": [
    { "id": "00000000", "name": "", "icon": "home",
      "sources": [""],
      "exclude": ["Videos/Large"],
      "dests": [
        { "id": "3f0a91c2", "path": "/media/ana/Backup", "include": null, "interval": "hourly", "at": null, "encrypt": false },
        { "id": "77c1b0e4", "path": "/media/ana/Travel", "include": ["Documents", "Pictures", "budget.ods"], "interval": "daily", "at": "03:00", "encrypt": true } ] },
    { "id": "9b1d22f7", "name": "Work", "icon": "code",
      "sources": ["Projects", "Documents/Clients"],
      "exclude": [],
      "dests": [] } ]
}
```

| Field | |
|---|---|
| `rev` | One more at each save. `configure` with another one than the current is refused, `backup.changedMeanwhile`: the window and the command never write over each other |
| `off` | Backups turned off in Settings → Apps: nothing starts by itself. It takes the place of changing the schedule to by hand (`appsoffactions.js`), which would now have to remember one for each destination |
| `name` | `""`: the window shows its own word for *Personal*, in the language of the day |
| `icon` | `home`, `code`, `pictures`, `folder`; anything else is `folder` |
| `sources` | rels; one inside another is dropped when saving. An object is a folder or a file outside of the home (17.1). **One in the home that is really another disk** mounted there, or that is behind a link, would be silently empty, because the walk never leaves the home's file system: `backup.sourceOutside` too. Only the disk knows that, so a new source is checked as a new destination is (16.5) |
| `include` | `null`: everything of the job, with what is outside of the home. `""` in a list is the whole home and nothing else, when the job has something outside. A list: only that. What isn't under a source is refused, `backup.badPath`; what is excluded stays out. A mark on another disk counts as one that isn't there (`missing`). **An empty list is never "everything"**: a destination gets one when all it had was under a source that was refused (16.5). It stays, copies nothing (`backup.sourceMissing`), and goes back in a `configure` as it came. Any other empty list, of a new destination or of one that had marks, is refused, `backup.badConfig` |
| `interval`, `at` | `hourly`, `daily`, `weekly`, `manual`. `at`, "HH:MM" of the local clock, only for the two in the middle |
| `encrypt` | It is asked for. Once `sealed`, it stays |
| `sealed` | `true`: this destination **has been seen encrypted**, or its passphrase was set or opened here. Written by lord-server only, never taken from a `configure`, and never taken back, whatever its disk holds now. Not there in settings of before: then, where `encrypt` is asked for and what is on the disk isn't encrypted, nothing is copied nor restored until the person decides (`backup.encAsked`) |
| `folder` | The folder under `LordOS-Backups` whose backups this destination goes on with (16.3). Not there: the job's own. Of one destination only, `backup.folderInUse` |
| `from` | With `folder`: the newest backup there was when it was chosen. Thinning never takes it. Written by lord-server only |

**Reading it.** Unknown fields are ignored. An id twice, a value out of its set, a path that isn't absolute: the file is damaged. **A
damaged one is never taken as "no jobs"**: it is renamed `backup-jobs.json.bad` (`.bad-2`… when there is one: none is written over), the first job is made again from `backup.json`, and the
window says it. With a `version` this LordOS doesn't know, the file isn't touched and only the first job works, from `backup.json`, as in a
LordOS from before. Then `settings` is `newer` and, until a LordOS that knows it is back:

- neither file is written at the start, nor the state file, and `rev` begins at 0. A destination's id is of this session only;
- a `configure` with a list `jobs` is refused, `backup.saveFailed`, and so is turning Backups off. Pause works, as it is never saved;
- a `configure` in the old form works, and writes `backup.json` without `jobs`: the newer LordOS will take it as an older one's change.

A file that is there and can't be read (its permissions, the disk) isn't renamed: it is told as `damaged`, and nothing is saved over it, nor by a
`configure` in the old form when it is `backup.json` (`backup.saveFailed`). A `backup.json` that can't be read while the jobs can is put aside
as `.bad` before a new one is written.

**A job never is in the file with less than it had while something new is checked.** New sources and new marks are beside the old ones until all are
taken; then the old ones that were taken out go, in the same save. If one is refused, that job stays as it was, and `choices` says which.

**`backup.json` is written after it, each time,** with what an older LordOS can do, and one more field:

```json
{ "dest": "/media/ana/Backup", "interval": "hourly", "pauseOnBattery": true, "encrypt": false, "exclude": ["Videos/Large"], "jobs": 12 }
```

- It is the first job's first destination, if the job covers the whole home and that destination takes everything. Otherwise **there is no
  `dest`**, and an older LordOS makes no backup rather than another one. (Not `"dest": ""`: those versions refuse the whole file for it, and save
  it again without the exclusions.) With `off`, `interval` is `manual`, and two more fields that only this version reads say it: `"off": true` and
  `"every"`, the schedule. So the first job made again from this file is off, with its schedule. One with a `folder` has no `dest` here either: that LordOS
  would write in its own.
- **It only names a destination in today's format.** With one in another (stage 3) there is no `dest` either: an older LordOS doesn't know that
  format and would start a series in the clear beside the encrypted one.
- **`jobs` says who wrote it.** An older LordOS drops the field when it saves (Known: `config_text` writes five fields, `parse_config`
  ignores the rest).

| At the start | Then |
|---|---|
| There is no `backup-jobs.json` | It is made from `backup.json`, or with the first job without a destination |
| Both, and `backup.json` has `jobs` | The jobs count; `backup.json` is written again if it isn't what it should be (a cut between the two) |
| Both, and `backup.json` has no `jobs` | An older LordOS saved it. **Only the values that aren't what `bkj_old_text` writes for these jobs** are its changes: those go into the first job and its first destination (made again if they had been removed), and both are written. The rest is what we wrote: a `dest` left out on purpose must not take the real destination away. **An older LordOS can't turn off the encryption of a destination** (decided on 2026-12-28): from its file `encrypt` only goes to true, for the same `dest`. In 0.8.10.4 "Don't Encrypt" writes the same `false` as a file made again from nothing, and the two can't be told apart; one of them would start a series in the clear beside an encrypted one. It is turned off here. A `dest` that LordOS chose anew is another destination, with the `encrypt` it was given there |
| Only `backup-jobs.json` | `backup.json` is written again |

Both are written with `BGS_PRIVATE | BGS_FSYNC | BGS_SYNCDIR`, the new one first.

**What was, for what isn't there.** `~/.local/state/lordos/backup-state.json` (and `.new` while it is being written): for each destination, when its last good backup was, when it
was last seen, how many it had and the last error. Today that is only known with the disk connected, and "not connected for 6 days" needs
it. It decides nothing: if it is lost or false, the disk's own list is right as soon as there is one. On the deny list, and both out of the
backups.

### 16.3 On the disk

```
<path>/LordOS-Backups/<host>-<user>/              job 00000000
<path>/LordOS-Backups/<host>-<user>~<job id>/     each other
```

`~` can't be in a host's or a user's part (Known: `bkcli_host_part`, `bkcli_user_part`), so no two meet. Inside, today's layout without a
change, and `job.json` (`{"v":1,"id","name"}`) in the second kind, for whoever finds the disk. The top of a backup is always the home, with
only what the job covers under it, so adding a source or a mark never makes the rest be copied again.

**Removing a job or a destination never deletes a backup.** But a job that is made again has another id, and so another folder. The same after the list
of jobs was damaged or lost, and on another computer, whose name is in the folder's. So each look at a destination's disk also lists the
other folders of ours that are there (`bkj_found`), the status tells them (`found`, 16.5), and a destination can go on with one, by its
`folder`: its next backup is linked with the last one there, Restore shows what there is, and an encrypted one asks for the passphrase it was
made with.

- **What a disk says is somebody else's word.** Only names of the form above, that aren't links; at most 16 for each destination, 4096 entries
  looked at; `job.json` opened with `O_NOFOLLOW | O_NONBLOCK`, a plain file under 2 KB, its `id` that of the folder, its name 64 characters without
  control ones. Otherwise the folder is told without a name. It is asked again when one is taken: `backup.folderGone`, `backup.folderIsLink`.
- **Whose they are is the person's to decide.** Taking one is a final button, and for one without a passphrase the sheet says that anybody who has
  had the disk could have changed it. An encrypted one brings `encrypt` and `sealed` with it.
- Two computers with one disk see each other's. So it is said in full only when a destination has no backups of its own, or began in the
  last day, as a job that was made again has; else it is a line, "Other backups on this disk…".
- **The same computer installed again, and two with the same name.** The first job's folder is only the computer's and the user's names, and nothing in it says
  which computer made it. What happens when a first job is set up on a disk that already has that folder:

  | The backups in it | What the new system does |
  |---|---|
  | In the clear | **It goes on in that folder**, without asking. The old backups are listed as its own, what didn't change is linked from the last one, the old ones are thinned with the new ones, and one that was interrupted is gone on with, until it is the home of now |
  | Encrypted with a passphrase (0.8.10.4) | The same, but nothing is written until that passphrase is given |
  | With a key set (`….v2`), and this computer has joined it | It goes on there |
  | With a key set that this computer isn't in | Never written in: the new ones go to a folder of their own beside it (`<host>-<user>~<destination id>.v2`), and the old one is only for restoring (BACKUP-KEYS.md 7) |

  For the same computer that is what one wants. **For two different ones with the same host and user name**, which is likely with the name the installer
  proposes, the first two rows are one history of two homes, as it has been since the first LordOS: each backup is whole and right, but the list has
  those of both, and the thinning keeps the newest of each day whoever made it, so days of one can go because of the other. Two at once don't happen (`flock`).
  No file is lost from the newest backup of all. What would end it is a mark of the computer in the folder, and a question when it is another's: not built.
- The last backup of what there was is never thinned out by those that come after (`from`). `job.json` keeps the folder's id.
- An older LordOS, with the same home, has no `dest` while the first job's first destination has a `folder`.

**Nothing under the destination is reached through a link.** `LordOS-Backups` and the job's folder are opened one from the other by descriptor, with
`O_NOFOLLOW`; one that is a link is `refused`, `backup.folderIsLink`, and nothing is written, thinned nor restored. The destination's own path may
have links, as always. A name counts as a backup only with a date that exists, from 1970 to 3000. While a run, a deletion or a setup writes there it holds
a `flock` on the job's folder: another session's is `backup.destBusy`. It goes with whoever holds it, so none is left behind.
**A backup is one only after `syncfs`, `fsync` and the rename answered well**; an I/O error there fails the run, and that backup is deleted, not linked from.

### 16.4 One thread for all

`backup.c` has today one `cfg`, one `disk`, one `key`, one `last`. Each becomes a field of a `Dest`, and so does what is of the work in it, for
section 17 has several at once: `BkRun`, `run_key`, the stop flag, the state, the file it is on, and the times of the last notice and of the
last look at the battery. What stays one: the thread, its queue, the restore and the delete.

- **What goes next,** each time the thread is free: a restore, a delete, what the person asked for in the order they asked, and then what is
  due, the one that waits longest first.
- **When it is due:** a pure function, `bkj_due` (16.5), with today's waits for each destination by itself: 5 minutes after the session
  starts, 15 after a failure, 5 for a disk that isn't there. With `at`: the first time the clock says so after the last good backup, and at
  the latest when the computer is next on. Weekly with `at`: the first one from 6 and a half days after.
- **Before each one** its own look at its disk, as today. While that disk thinks, the thread takes the next one instead of waiting.
- **A restore while another destination copies** makes it step aside: the run ends as an interrupted one does (`.inprogress`), it isn't told
  as a failure, and it goes on, linking, after the restore. Today a restore is refused then.
- **Opening an encrypted one** goes to a short thread of its own, as the looks: it only reads, and Argon2id shouldn't wait for a copy of hours to another disk. For the destination that is copying it is refused, as today. *Setting up* encryption writes, so it stays in the backup thread and waits for its turn.

- **Keys:** one for each destination, in one `mlock`ed table; wiped with Lock, when the destination goes, and at the end. A run has its own
  copy (`run_key`), as today.
- **Looks:** at most one for each destination and 16 in all, stuck ones included. The status asks for a new one only of what is on the
  screen or due.
- **The rule of `mu` doesn't change:** no disk is touched with it held. `dest_gen` is each destination's; a late answer for a destination
  that was removed is dropped by its id and its generation.
- **The check of encrypted backups** (`check_run`): one at a time, over the unlocked destinations.

### 16.5 The contract

**Engine** (`backup/engine.h`): `BkRun` gets, and `bk_snapshot` respects:

```c
    const char *const *incl;            /* rels: only these, what is under them and the folders that lead to them; NULL or nincl 0: all */
    int nincl;
    const char *const *skips;           /* more real paths never entered, besides skip_real */
    int nskips;
    /* output */
    uint64_t missing;                   /* incl entries that aren't there: not an error */
    char missing_names[BK_MISSING][256];/* the first ones (BK_MISSING 8) */
```

The walk starts at the top, as always, and only leaves out: an `incl` path is never opened by itself, so a link in the middle of one, or
another disk, leads nowhere, and that one is counted in `missing`. A folder that only leads to one is made with its own permissions and dates
and nothing else in it. If none of `incl` is there, nothing is written: `backup.sourceMissing`; if what is there is all excluded, `backup.allExcluded`. **Nothing static that changes stays in the
engine:** `w` and `ids` of `bk_snapshot`, and the three tables of `bk_prune` (`ids`, `t`, `keep`), go to the heap.

**Settings** (`backup/jobs.h`, new, no thread, no JavaScript):

```c
typedef struct { char *rel; int n, empty; char *path, *uuid, *sub; } BkjSource;                     /* stage 1: rel, and n 0. The rest is 17.1 */
typedef struct { char id[9], path[PATH_MAX], uuid[64], **incl; int nincl, interval, at, encrypt; } BkjDest;    /* incl NULL: all; interval in s, 0 by hand; at: minutes or -1 */
typedef struct { char id[9], name[260], icon[12]; BkjSource *src; char **excl; int nsrc, nexcl, ndests; BkjDest d[8]; } BkjJob;
typedef struct { int version, rev, battery, off, njobs; BkjJob *j; } BkjSet;

int    bkj_parse(const char *text, size_t n, int wire, BkjSet *out, char *err, size_t en);   /* wire: ids may be missing. -2: a newer version */
char  *bkj_text(const BkjSet *s);
void   bkj_free(BkjSet *s);
int    bkj_ids(BkjSet *s, const BkjSet *old);                   /* gives the missing ids. -1: one that isn't in old, backup.noSuchJob */
int    bkj_from_old(const char *backup_json, size_t n, BkjSet *out);
char  *bkj_old_text(const BkjSet *s);                           /* backup.json for an older LordOS */
int    bkj_adopt(BkjSet *s, const char *backup_json, size_t n); /* 1: an older LordOS had changed it (16.2: only what differs from bkj_old_text) */
int    bkj_folder(const BkjJob *j, const char *host, const char *user, char *out, size_t n);
int    bkj_effective(const BkjJob *j, const BkjDest *d, const char ***incl, int *n);         /* what the engine gets */
time_t bkj_due(int interval, int at, time_t last_ok, time_t last_try, int failed, int nodest, time_t started, time_t now);
/* samedisk.c. They wait for a disk: never on the main thread */
int    bkj_same_disk(const char *a, const char *b);             /* 1, 0, -1 it can't be told. Reads /sys */
int    bkj_source_check(const char *home, const char *rel, char *err, size_t en);            /* 0, or -1: another disk, behind a link, not there */
```

**`backup/backup.h`**, for lord-server's own thread, from memory, as today:

```c
typedef struct { const char *job, *dest; int all; } BkAt;
char *backup_settings_json(void);                               /* 16.2 with what is being checked in it */
int   backup_settings_set(const char *json, char *err, size_t n);
/* and, beside each of today's, one with `_at` and a `const BkAt *at` first: backup_run_now_at, _pause_at, _cancel_at, _look_at, _looked_at,
 * _list_json_at, _ls_json_at, _restore_list_at, _delete_at, _unlock_at, _lock_at, _snapshot_path_at. All but _looked_at end in
 * (char *err, size_t n), also where today's answer nothing, because an `at` may be of one that isn't there */
```

| `at` | |
|---|---|
| `NULL` | What the table below says *without `at`* |
| `job` and `dest` | That destination |
| `job` alone | Run now, pause, cancel and lock: all of that job. The others: its first destination |
| `all` | Everything, in run now, pause, cancel, lock, and unlock without `create`. In the others, `backup.noSuchJob` |

Every function of today keeps its name, its arguments and its meaning, for the first job and its first destination: the command's side
(`bkclisrv.c`) isn't touched. So `backup_cancel()` stops that one, and `backup_cancel_at(NULL)`, which is `lord.backup.cancel()`, everything.

**`lord.backup`:** no new function. `at` is `{ job, dest }`, optional, always the last argument or, in `restore`, two more fields of its
options.

| | Without `at` | With it |
|---|---|---|
| `config()`, `configure(obj)` | as today | `config({ jobs: true })` gives 16.2, and `null` while it isn't known. `configure` of an object with a **list** `jobs` saves it all: jobs or destinations that aren't in it are gone, and those without an `id` are new. (The `jobs` of `backup.json` is a number, and is nothing here) |
| `status()` | as today, about the first destination of the first job | – |
| `runNow(at)` | the first job's first destination | `{ job }`: all of that job's; `{ all: true }`: everything |
| `pause(on, at)`, `cancel(at)` | **everything** | that one, or that job |
| `list(at)`, `ls(id, rel, at)`, `path(id, at)`, `remove(id, at)`, `restore(id, rel, { …, job, dest })` | the first job's first destination | that destination; `{ job }` alone is its first one |
| `unlock(pass, create, at)`, `unlockSecret(h, repeat, create, at)` | the first | that one. `{ all: true }`, not with `create`: each locked one is tried with it, and the status says which opened |
| `lock(at)` | **all** | that one, or that job |

An `at` that doesn't exist is an error, `backup.noSuchJob`, and never the first one. So is one that names nothing.

**A new destination, or a source that job didn't have,** is checked off the main thread, as a destination is today: `configure` answers at
once, `choices` in the status has it `pending`, and it is in the settings only when it is taken. If it is refused it is gone, and `choices`
says why. The sheet stays open until then. Refused, besides today's reasons: the same folder twice in a job (`backup.destTwice`), and a
source the walk can't get to (`backup.sourceOutside`, 16.2) or that isn't there (`backup.sourceMissing`). A new job isn't saved while it has
no source.

`config({ jobs: true })` has what is being checked too, so that it can be sent back as it came: a destination with its `id`, which it keeps,
and `"pending": true`; a source in a list `"pending"` of its job, beside `sources`. In a `configure`, a destination's `pending` is ignored,
and a job's list counts as more sources. What was being checked and isn't in the next `configure` is forgotten.

**Which code** when `bkj_parse` refuses: a source that isn't text, `backup.sourceOutside`; a rel, `backup.badPath`; an exclusion,
`backup.badExclusion`; `interval` or `at`, `backup.badSchedule`; a path that isn't absolute, `backup.badDest`; a name, `backup.badName`; one
more than any limit of 16.1, `backup.tooManyJobs` (exclusions: today's `backup.tooManyExclusions`; the size: `backup.configTooLarge`);
anything else, `backup.badConfig`. An exclusion that covers everything a destination takes isn't refused, as a change of the sources can undo it: that
destination fails, `backup.allExcluded`.

A refused source takes with it the marks that were under it. A destination that had no others is left with `include: []` (16.2). A job that had sources
keeps all it had (16.2).

**`status()`** has all of today's fields, with what they said, and:

```json
"rev": 12, "off": false, "settings": "ok",
"now": [ { "kind": "backup", "job": "00000000", "dest": "3f0a91c2", "silent": false } ],
"found": [ { "dest": "3f0a91c2", "folder": "old-laptop-ana~5c20e1aa", "name": "Photos", "count": 31, "last": 1790000000, "encrypted": true } ],
"choices": [ { "job": "9b1d22f7", "path": "/media/ana/Travel", "source": false, "pending": false, "ok": false, "error": "backup.destUnwritable" } ],
"jobs": [ { "id": "00000000", "dests": [ {
    "id": "3f0a91c2", "state": "idle", "why": "", "available": true, "checking": false, "free": 3900000000000, "total": 8000000000000,
    "encrypted": false, "locked": false, "unreadable": false, "sameDisk": false,
    "next": 1798500000, "lastOk": 1798496400, "seen": 1798496460, "made": 1798496400, "late": false, "count": 48, "oldest": 1794200000,
    "progress": null, "last": { "when": 1798496400, "ok": 1, "files": 120000, "copied": 312, "bytes": 85000000, "errors": 0, "missing": [], "error": "", … },
    "unlock": null, "check": null } ] } ]
```

| Field | |
|---|---|
| `settings` | `ok`, `damaged` or `newer` (16.2) |
| `state`, `dest`… at the top | today's, about the first destination of the first job. **With no destination `state` is `idle`**, `dest` is `""`, `destAvailable` false, `destFree` and `destTotal` -1: it is `dest` that says it. `nodest` is a disk that isn't there |
| `now` | What is being done, **a list**: empty when nothing is, at most one in stage 1, up to three in stage 1b, never two on one destination. `kind`: `backup`, `restore`, `delete`. `silent`: the disk hasn't answered for a minute, and in stage 1 the others wait for it |
| `found` | The backups on the disk of `dest` that no destination of these settings writes (16.3): `name` `""` when it isn't known, `last` the newest one's time. 32 at most |
| `encrypted` | It **is**: the disk says so, or `sealed`. One where it was only asked for has it `false`, with `encrypt` in the settings |
| `choices` | Of the last `configure`: each new destination, and each new source (`source`, and `path` as it was sent), being checked, taken or refused |
| `state` | `idle`, `waiting` (due or asked for, and another one is running), `running`, `paused`, `nodest`, `locked`, `unlocking`, `restoring`, `deleting`, `failed` (`last.error`), `refused` (`why` is the code). With `paused`, `why` is `battery` when it isn't the person's pause |
| `progress` | as today's, only in one that is copying, also when it is paused halfway |
| `last` | **all of today's `last`**, with the open safes and the running machines, and `missing`, the names of what wasn't there. `when` 0: nothing is known yet, and then `ok` is 1 and says nothing. (It was 0, and the menu bar item said "The last backup failed" from each sign-in until the first backup) |
| `unlock`, `check` | as today's, of that destination; `null` when it wasn't asked for, or there is nothing wrong. `check` names 8 backups at most |
| `restore` (today's field) | the last one asked for, whichever destination it is of, with two more fields: `job` and `dest` (`""` before the first). `lordos-backup` only asks for the first destination, and there is one restore at a time |
| `late` | 7.3: 7 days for a disk that isn't there, three times its schedule for the rest; never by hand |
| `next`, `available` | as `next` and `destAvailable` today |

Times are in seconds. The whole text is at most 256 KB; names of files are only in `progress`, `restore` and `last`, and when it would be more,
those of `last` are left out first.

**New error codes** (in `errors.json`): `backup.changedMeanwhile`, `backup.noSuchJob`, `backup.sourceOutside`, `backup.sourceMissing`,
`backup.destTwice`, `backup.tooManyJobs`, `backup.badName`, `backup.allExcluded`, `backup.folderIsLink`, `backup.folderGone`, `backup.folderInUse`,
`backup.destBusy`, `backup.encAsked`, `backup.sourceChanged` (with `path`).

**Encryption asked for while a backup runs** stops that run: nothing more is written in the clear. With backups without a passphrase there, none can be set
(`backup.plainBackupsExist`), and turning it off is the way out: `encrypt` goes back to false as long as it isn't `sealed`. **No answer about
protection comes from what the disk holds now:** whoever has it could empty it and put others.

### 16.6 Who builds what

One person first does **piece 0**, small, and it is done: the declarations of 16.5 in the headers, functions that aren't written yet answering
`backup.notRunning` (also `lord.backup` with an `at`, and the engine with marks: never the first destination, or the whole home, instead of
what was asked for), the error codes **in every language** (`i18n-check` fails when one lacks a key), and
`server/tests/fixtures/backup-status-jobs.json`: **several** statuses by name, each `{ "about", "config", "status" }` with the settings it
goes with, because one status can't have every state (one thread doesn't copy, restore and delete at once) and the names of the jobs are only
in the settings. Between them they have every state; `tests/backup_fixture_test.mjs` checks them against 16.5, and holds from now on. After
it, A to E go at once, each in its own files (and `engine.h` is A's, `jobs.h` B's, `backup.h` C's).

| | Files, and nobody else's | Its tests |
|---|---|---|
| **A. Engine** | `backup/engine.c`; `tests/backup_test.c`; `tests/backup_include_test.c`, `mk/backupinc.mk` (piece 0 left a first one) | Marks: a file, a folder, one inside another, one that is a link, one that isn't there, all missing. An excluded one inside a mark. Folders that only lead somewhere keep their permissions. **A backup made without marks and the next one with them: 0 copied of what is in both.** A machine and an open safe under a mark. A mark on another disk is in `missing`. Two runs at once in two threads, `bk_prune` included, with ThreadSanitizer. Today's suites |
| **B. Settings** | `backup/jobs.c`, `backup/samedisk.c` (piece 0 left them empty, and in `Makefile`); `fsprotect.h`; `share/shfolder.c`, `mk/fileshare.mk`; `tests/fsops_test.c`, `tests/fileshare_test.c`, `tests/backup_jobs_test.c`, `mk/backupjobs.mk` | Round trip; 100,000 random and cut texts under ASan and UBSan; each limit and one more. The three starts of 16.2, and a cut after each write. The text of `bkj_old_text` read by **a copy of the released `parse_config` and written by its `config_text`**, and adopted. **Adopting takes only what that LordOS changed:** with a first job that has no `dest` for it (marks, or not all of the home), one of its other values changed, and the real destination is still there. A source in the home that is another disk (a mount namespace) or behind a link is refused. `bkj_due` over two years with both clock changes. `bkj_same_disk` against a made-up `/sys`: partitions, LUKS, LVM, Btrfs, RAID. No folder with any job's backups can be shared |
| **C. The scheduler** | `backup/backup.c`; `ui/js_backup.c`; `tests/backup_disk_test.c`, `_enc_`, `_check_`, `_forged_`, `backup_slowdisk_vm.sh`, `mk/backupdisk.mk`; `tests/backup_sched_test.c`, `mk/backupsched.mk` | Today's four suites unchanged first, with the settings of one job. Then with two destinations: the one that is out, full, refused, locked or failing in each step, and the other one always done and on time. A change of the settings (a job gone, a destination gone, another schedule) at every point where `mu` is let go, as `_enc_` does. Never a file in the clear in a destination with `encrypt`. Step aside for a restore, and go on. The key of one never opens or writes another. A new source on another disk is refused in `choices`, and isn't in the settings. `today()` of `backup_sched_test.c` stays: the status keeps each field it had |
| **D. The model and the menu bar** | `sdk/backup.js` (piece 0 already passes `at` on), `index.js`, `backupstatus.jsx`, `backupstatusmodel.js`, `appsoffactions.js`; new `sdk/backupjobsmodel.js`; `tests/backup_status_model_test.mjs`, `apps_off_model_test.mjs`, `backup_item_scene/`; new `tests/backup_jobs_model_test.mjs`, `mk/backupbar.mk`; texts in a new `backupbar.json` | From the fixture: each state's words, the order of the lines, the badge, *late*, "and 3 more". Notices: once for each destination and cause. An old status, without `jobs`, still works. Turning Backups off and on leaves every schedule as it was, also one turned off by the version before |
| **E. The window** | `apps/backup/*` (split: `index`, `jobs`, `jobsheet`, `destsheet`, `restore`, `settings`, `model`); `tests/backup_*_scene*` but D's, `backup_model_test.mjs`, `secret_fields_scene.mjs`; new `mk/backupapp.mk`; texts in `backup.json` | The screens the maintainer approved, **without the cloud and with two kinds of protection only** (none, a passphrase), against the fixture, in English, Spanish, German and Arabic, light and dark, 980 px wide. The marks of the tree (whole, part, none) as a pure function. A refused destination keeps the sheet open with what was typed. Each button that saves, copies, deletes or restores is final for Hands |
| **F. The words of the rest** | The other languages, `docs/SYSTEM.md`, `docs/ROADMAP.md`, `CHANGELOG.md`, the Help page, the paper and the site | `i18n-check.mjs`. After A to E |

- **Only C uses A and B**, by their headers, and it is the longest. A and B are first to be merged; D and E don't wait for anybody, they
  have the fixture.
- **Files that two would touch:** in stage 1 nobody adds lines to `tests/run_suites.sh` or `Makefile`: a new suite goes in its piece's own `mk/*.mk`, with
  a `test:` line (as `mk/ime.mk` has for node). `engine.c` doesn't call `jobs.c`: several suites link it without it. E takes nothing from D's new
  model, only `backup` and `useBackup`, and doesn't rename or remove a key of `backup.json` that `sdk/` uses (`backup.notify.*`,
  `backup.item.*`, and those of `backupstatusmodel.js`). `errors.json` isn't touched: every code is there. A key that is new in `backup.json` or
  `backupbar.json` makes `i18n-check` fail for the languages that lack it, until F.
- **What the screens say must be true with one thread.** A destination that is missing, full, refused, locked or failing doesn't hold the
  others; a disk that stops answering in the middle of a copy does (7.1). So in stage 1 no text says that when one fails the others go on
  the same: it says that each one is copied by itself, and with `silent`, which disk the others wait for. The full promise is stage 1b's.
- **Two people in E:** one has `jobs`, `jobsheet` and `destsheet`, the other `restore` and `settings`; the first keeps `index`, `model` and
  the texts.
- **`backupcli` isn't in it:** `backup/bkcli.c`, `bkclisrv.c` and `cli/lordosbackup.c` aren't touched in stage 1 (their two suites have to
  pass as they are), and are J9's piece.
- **The sheet's sizes** come from `fs.duAsync`, which stops after 3 s: "more than 20 GB" when it didn't end. The exact number is known after
  the first count.
- **Not in the sheet yet:** clouds and the three ways to open. *Protection* has two values, without encryption and with a passphrase, in the
  place where the three will be. The sources' **Add…** only opens the home.

### 16.7 It is done when

Built and tested by itself: 4's suites, and 1 with made-up homes and disks and 0.8.10.4's own `lord-server`
(`tests/backup_downgrade_e2e.py`: there, here, there and here, plain and encrypted; each of the person's files is stored once). **Left before a release: 1 on a real old
backup on ext4, 2, 3 and the security review.**

1. A backup folder made by the released version, plain and encrypted, on ext4: the first run after updating copies 0 files that didn't
   change. Then the released version again, on the same home: it goes on, and so does this one after it.
2. Two jobs and three disks on a VM for a day, with one disk pulled out, one filled up and the power cut ten times: each destination's
   newest backup restores equal to the source, and the settings are never lost.
3. With a home of 600,000 files and two destinations, the desktop's thread doesn't wait more than today (`docs/MAIN-THREAD.md`).
4. Every suite with `backup` in its name, `fileshare-test` and `fsops-test` pass, and a security review of B and C.

## 17. Stage 1b, exactly

What J1, J2 and J7 add to section 16, approved by the maintainer on 2026-12-28 (`AGENTS.md`, "Backups with jobs: folders on other disks, and
a thread for each destination"). J1 and J2 are built, in development for 0.8.10.6; J7 (17.6) isn't. Where a name here or in section 16 was corrected while it was built,
the code's is the good one. 17.11 says how lord-server does it and what has been tried.

### 17.1 An outside source in the settings

An item of `sources` is a rel, as in 16.2, or an object:

```json
"sources": [ "Documents/Clients",
  { "n": 48210377, "path": "/media/ana/Data/Code", "uuid": "0f3c2a1e-5b77-4c1d-9a51-2f6c1e0b7d42", "sub": "Code" },
  { "n": 7305518, "path": "/srv/projects/plan.ods", "uuid": "77AC-21F0", "sub": "projects/plan.ods", "file": true } ]
```

| Field | |
|---|---|
| `path` | Where it was when it was chosen, already without links. For showing it, and the first place to look |
| `uuid` | The file system's, as `/dev/disk/by-uuid` has it. **lord-server fills it in** from the folder it opened, and what the window sends there is ignored |
| `sub` | The path inside that file system. lord-server's too |
| `file` | `true`: it is a file and not a folder. lord-server's too: a folder in the place of the file, or the other way round, isn't what was chosen |
| `empty` | `true`: the person said that it is right for it to have nothing (17.4) |
| `n` | From 1000000 to 99999999, **drawn at random by lord-server** and never another folder's: a file is linked with the one before by its path, size, date and permissions, and a folder that is away goes on with the last copy that has its `n`, so another folder with the same `n` could be given the files of the first. At random and not 1, 2, 3 because the settings can be lost (damaged, a new installation) while the backups stay: counting would begin again. (In this document, `1` and `2` for short) |

**What the window sends** of one is `{ "n", "path", "empty" }`; anything else there isn't read. One that the job has already is known by its `n`, and all the
rest of it comes from this computer's settings (`bkj_fill`), also its path. **A new one has a number of the window's own, under 1000000,** which only serves in
that message: with it its marks and its exclusions can go in the same `configure`, and lord-server changes it in all of them for the one that it draws. An `n`
that this job doesn't have is refused, `backup.badConfig`.

**`bkj_outside`** is on in lord-server since `backup.c` knows what to do with them. While it is off (the settings' own tests), an object is refused,
`backup.sourceOutside`, in the file too: a backup without that folder would be told as whole.

**In the settings the folders of other disks are in the order in which their checks ended,** as those of the home are: a disk that is asleep doesn't hold the others.

**Two sources, one inside the other,** both stay, unlike two rels: in the folder of one there may be another disk, or a Btrfs subvolume, where its own walk never
enters. The same folder twice, by whatever path, is refused (`bkj_place_find`).

A destination outside of `/media` and `/run/media` (J2b) has a `uuid` and a `sub` too, both or none; and the same folder of a disk by two paths is the same
destination (`bkj_same`). A `uuid` that isn't there or can't be told (a disk without one)
refuses the choice, `backup.diskNoId`: without it, a folder left by a disk that isn't there can't be told from the disk.

**An older LordOS:** `backup.json` has no `dest` if the first destination is outside of `/media` and `/run/media` (16.2): that version makes no backup then. Outside sources don't change what it is given: the home and its folder.

### 17.2 In the backup

```
<host>-<user>~<job id>/2027-01-10-120000/
├── Documents/Clients/…            the home's branches, as always
└── .lordos-places/
    ├── places.json                {"v":1,"places":[{"n":1,"name":"Code","path":"/media/ana/Data/Code"}]}
    ├── 1/…                        the folder's contents
    └── 2/plan.ods                 a source that is a file: a folder with it inside
```

- `.lordos-places` at the top of the home itself is never copied (it can only be a restored one).
- Marks and exclusions use the same tree: `".lordos-places/1/website"`.
- **`places.json` is only for reading by people and for a new computer.** Where a restore writes comes from this computer's settings, never
  from a file on the disk, which others may have written.

### 17.3 Opening one, and what is checked

In `backup/place.c`, before each run and never on the main thread:

1. **Find it.** `openat2(path, O_PATH | O_CLOEXEC, RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS)`. If it isn't there, or its file system
   isn't `uuid`, the mounts of this computer are looked at for one with that `uuid` and `sub` is opened in it: a disk may come back as
   `/media/ana/Data1`. If there is none, it is *away* (17.4).
2. **Ask that descriptor**, and only it. A path is a name that can point somewhere else a moment later:

| Rule | How |
|---|---|
| **Chosen** | It is in `backup-jobs.json`, which only `configure` from the window writes, after a final pick. The command can't add one: its `dest` keeps today's rule (`fsops_allowed`) |
| **Theirs** | `fstat`: the owner is the person. For a destination, also that nobody else may write in the folder. A FAT or exFAT disk the system opens as root isn't theirs: it is refused saying how to open it from Files |
| **A local disk** | `fstatfs` in a closed list: ext, XFS, Btrfs, F2FS, bcachefs, ZFS, exFAT, FAT, NTFS (`ntfs3`, or FUSE whose type in the mount table is `fuseblk`). Anything else is no: SMB, NFS, `fuse.sshfs`, `fuse.rclone`, tmpfs, overlay. **And** its device is in `/sys/dev/block` (for Btrfs, the mount's source), and isn't `nbd` |
| **Not the system** | The mount it is on (`statx`, `STATX_MNT_ID`) isn't `/`, nor at or under `/usr`, `/etc`, `/var`, `/boot`, `/efi`, `/opt`, `/root`, `/tmp`, `/proc`, `/sys`, `/dev`, `/run` (but `/run/media/<user>`), nor `/home` or a folder of it that isn't the person's |
| **Not the home, nor around it** | Going up from it with `..` inside its own file system, by device and inode, the home isn't met; nor is it met going up from the home. The home by another name would be copied twice. `backup.sourceHasHome`. **A disk mounted in a folder of the home** (`~/Data`) is another file system, which the home's walk never enters: it is an outside source, though its path is in the home |
| **Not an open safe's inside** | `safelist_dev(st_dev)` |
| **Not a backup** | No folder above it is called `LordOS-Backups`, and the walk goes into none with that name |

3. **The engine walks from the descriptor**, as `/proc/self/fd/<n>`, so what was checked is what is read. It stays in that file system, as
   in the home. Below it, the walk is the one of today: names and `O_NOFOLLOW`. The descriptor is closed at the end of the run: while it is
   open, the disk can't be ejected, and Files says that Backups has it.

**A destination on such a disk** goes through the same table. `LordOS-Backups` and the job's folder are made with `mkdirat` (0700) and
opened again with `O_NOFOLLOW | O_DIRECTORY`; one that isn't the person's, or that others may write in, is refused, `backup.destNotYours`.
The engine gets `/proc/self/fd/<n>/<job's folder>`. **Backups makes nothing else on that disk,** and nothing else in LordOS gets more access
to it: `fsops_allowed`, `lord.fs` and the restore's targets stay as they are.

If the disk isn't there, its empty folder is on the system's disk: the `uuid` says so, and nothing is written.

The checks are of a program that runs as the person, about their own folders. They keep Backups out of places by mistake and out of what
others prepare; they don't stop another program of the same person, which could read all of it anyway.

### 17.4 One that isn't there, or is empty

| | |
|---|---|
| **Away** (no disk with that `uuid`, or `sub` isn't in it) | The rest of the job is copied. That place's last copy is **carried over** by hard links, as a running machine's disks are today, so that the newest backup has it all; the status says since when it is. Where the destination has no hard links (exFAT, FAT), it is left out of that backup instead of being copied again, and that is said |
| **Every source is away** | No backup is made: state `nosource`, and it is asked again every 5 minutes, as for a destination |
| **Empty, and its last copy wasn't** | As away, and *Needs you*: "Code is empty. Has it moved?", with **Take it out of the job**, **Choose where it is now** (a new `n`) and **It's right: copy it empty** |
| **Refused** by 17.3 now, though it was chosen (another owner, a network mount in its place) | As away, with the reason |

"It's right" is `"empty": true` in that source, which lord-server takes off when there is something in it again. Taken out of a job, a place
stays in the backups that have it.

### 17.5 Choosing one

- **For a source:** the `FilePicker` of today with `computer`, several at once, folders and files, `cloud={false}`, `finalPick`. It only
  lists, with `lord.fs`, what `lord.fs` already lets the person see (`fsops_readable`). To look at: whether *Locations* should name the
  disks the system opens, or they are reached through *This computer*.
- **For a destination:** the list of the sheet gets those disks too, when they are the person's; "Another folder…" opens the same picker.
  Under it: "LordOS only makes a LordOS-Backups folder there".
- **Each pick is checked at once**, with `configure`'s answer in `choices` as in 16.5 (`{ "job", "path", "source": true, … }`), and refused
  with the reason in words: "It's a network folder", "It isn't yours", "It has your home folder inside".
- **The physical disk** of each source and destination is compared as in 3.3, now for every pair.

**The window as it is** (`apps/backup`; its pictures with made-up data are of `tests/backup_jobs_scene`, set `outside`, and it is tried over the real
lord-server in 17.11). What it needs from lord-server:

| | |
|---|---|
| `config` | A source of another disk: `{ n, path }`, and `file` or `empty` when they are so. The window isn't given `uuid` nor `sub`: it has no use for them. `job.pending` may have them |
| A destination's status | `places: [{ n, state: "copied" \| "kept" \| "left" \| "part" \| "none", why: "" \| "away" \| "lost" \| "empty" \| "refused", copied, error }]`; `last.machinesStarted`, names, each one also in `last.errors`; state `nosource`, with `next` 0 |
| `made` | When the last backup that there is was made, whole or not; 0 for none. After signing in again `last` is empty (`when` 0) and this isn't, so a folder that wasn't copied goes on being told |
| `lastOk` | Only of a backup that has everything copied. `last.when` after it, with a place that wasn't copied: the card says "incomplete" for the last one, and "Complete" with the date of the other |
| `ls(snapshot, "")` | The places after the home's: `{ name: ".lordos-places/<n>", …, place: { n, name, path, state, copied, away } }` |
| `restore` | Rels `.lordos-places/<n>/…`, and `into`: the folder the person picked, when the place's disk isn't there |

- *Locations* names the disks that the system opens (`/mnt`, `/srv`, `/data`, `/media/<disk>`), only in the pickers of Backups.
- **Restore** shows at the top, only when the backup has something of both, two choices: the home folder, which is the first one, and *From other disks (N)*. Below a
  whole home nobody would find them. With nothing of the home, they are listed at once.
- An empty place asks in the job's page with 17.4's three answers, once for all of its destinations.
- **The item by the clock and the notices never name a place:** others may see the screen. The item says "with warnings" and when, asks when a
  place is empty, and says that there is nothing to copy from. What was asked for and came out incomplete isn't told as complete.
  An empty place is told once for each job. `nosource` that is late, because the disks have been away for long, is told as any late one.

### 17.6 The threads

| | |
|---|---|
| **A worker** | One thread, for one destination and one thing: a backup, a restore or a delete. It is started when there is something to do and ends when it is done. nice 19 and idle I/O, all of them |
| **How many** | **Three at most**, whatever they do. The looks and the check of encrypted backups are the short threads of today and don't count |
| **Who chooses** | A pure function, `bkw_next` (17.7), called with `mu` held each time something changes. There isn't a thread that waits for the others |
| **In turns** | Each destination has a *group*: the physical disks it is on, from sysfs through partitions, LUKS, LVM and RAID; for an account, the account. **Two with a disk in common never work at once**, also two partitions of one. When the disks can't be told, the group is "unknown", and only one of those works at a time |
| **Order** | A restore, a delete, what was asked for, what is due, as in 16.4, skipping whoever's group is busy |
| **The source's disk** | Isn't in the group: two backups may read the home at once, at idle priority |

| When | Then |
|---|---|
| **Stop** | That worker's own flag. The rest don't notice. The window says *Stopping…* until it ends: at the next file or the next megabyte (SYSTEM.md, "On-disk layout") |
| **Restore, and its group is copying** | That backup steps aside (16.4) and goes on afterwards |
| **Restore, and the three are busy with others** | The one that started last steps aside. A restore never waits for a backup |
| **Pause, battery** | Each worker waits by itself in its `checkpoint`. A paused one keeps its place and its group; one asked for in another destination still goes |
| **A disk that doesn't answer** | Its worker stays, *silent* after a minute, with its group. The other two go on. If three are like that, the page says that Backups waits for those disks; a fourth isn't started |
| **A destination is removed while it works** | It is asked to stop, and leaves the settings at once. What the thread uses is its own copy or is freed when it ends, so a disk that never answers holds memory and nothing else |
| **The same machine or safe read by two** | A machine's lock is taken shared, so both can. A safe is asked about by each |

What each worker has of its own, and today is one for the file: `BkRun`, the copy of the key, the stop flag, the file it is on, the time of
the last notice and of the last look at the battery. In the engine, besides what 16.5 says, **`bk_prune` has three static tables** that go
to the heap.

`status()` doesn't change for it: `now` is a list since stage 1 (16.5), and has up to three.

### 17.7 The contract

```c
/* backup/place.h: no thread, no JavaScript. Reads disks and /sys: never on the main thread */
typedef struct { int n, empty, file; char path[PATH_MAX], uuid[64], sub[PATH_MAX]; } BkpPlace;
typedef struct { int fd; dev_t dev; char real[PATH_MAX]; } BkpOpen;         /* fd: O_PATH; the caller closes it */
enum { BKP_OK, BKP_AWAY, BKP_REFUSED };
int  bkp_choose(const char *path, int dest, BkpPlace *out, char *err, size_t en);            /* fills uuid and sub */
int  bkp_open(const BkpPlace *p, int dest, BkpOpen *out, char *err, size_t en);
int  bkp_dest_folder(const BkpOpen *d, const char *name, int make, char *err, size_t en);    /* LordOS-Backups/<name>: a descriptor, or -1 */
int  bkp_group(dev_t dev, BkGroup *out);                                                     /* the physical disks; 1: unknown */
extern const char *bkp_sys, *bkp_mounts, *bkp_uuids;                                         /* the tests' own */

/* backup/engine.h, in BkRun: 17.10 says how each is used */
    const BkSrc *srcs; int nsrcs;                                                            /* the job's outside sources */
    int (*src_there)(BkRun *r, int i);                                                       /* is srcs[i] still what was opened? asked after reading it, never before */
    BkPlace places[BK_PLACES];                                                               /* output, one for each of srcs */
typedef struct { int n, fd, carry, empty; dev_t dev; const char *file, *name, *path; } BkSrc;
typedef struct { int state, why; time_t copied; uint64_t files, bytes, errors; } BkPlace;
/* in BkRestore: where each place is now, by this computer's settings; and, output, the ones that had nowhere to go */
    const BkPlaceTo *to; int nto;
    int left[BK_PLACES], nleft;
typedef struct { int n; const char *base, *as, *file; dev_t dev; ino_t ino; } BkPlaceTo;     /* ino: base is still that folder, or nothing is written */
int  bk_places_keep(const BkRun *r, char (*out)[32], int max);                                /* what bk_thin has to be told to keep, with thin_later */

/* backup/workers.h: pure */
typedef struct { int kind, dest, asked, busy; time_t due; const BkGroup *g; } BkwItem;
int  bkw_next(const BkwItem *v, int n, int limit, int *aside);              /* the one to start, or -1; aside: the one that steps aside for it, or -1 */
```

(`no_home` isn't needed: a job without the home has marks, and they are all under `.lordos-places`. `bk_restore_place` is `BkRestore.to`, so that a
list of files may have some of the home and some of a place.)

**Restoring** `.lordos-places/<n>/…` with no folder given goes to that place, if `bkp_open` says that it is there **and** `fsops_allowed`
lets the person's apps write in it: on a disk opened from Files. Otherwise `backup.placeAway`, and the window asks for a folder; there it
goes as `<name>/…`, without `.lordos-places`. Restoring everything restores the home and each place it can, and names the others in
`failed`. An `n` this computer's settings don't have is always asked about.

**New codes:** `backup.diskNoId`, `backup.sourceHasHome`, `backup.sourceNotYours`, `backup.sourceNotLocal`, `backup.sourceSystem`,
`backup.sourceInSafe`, `backup.sourceIsBackup`, `backup.destNotYours`, `backup.placeAway`; `sourceOutside` stays for what comes from the
command. **New state:** `nosource`.

### 17.8 Who builds what

| | Files | When | Its tests |
|---|---|---|---|
| **G. Places** | new `backup/place.c`, `place.h`, `tests/backup_place_test.c`, `mk/backupplace.mk` | At once: it needs nobody | Each row of 17.3, with made-up `/sys`, mounts and uuids, and in a user and mount namespace with real ones (tmpfs as another file system, binds, a link put in the way between choosing and opening, a mount put over it, the disk gone and its folder left). Home by a bind mount. `fuseblk` against `fuse.sshfs`. Groups: two partitions, LUKS on LVM, RAID with two disks, Btrfs with two, a loop file |
| **H. Engine** | `backup/engine.c`, `engine.h`, `tests/backup_test.c`; new `tests/backup_places_test.c` | After A is merged | Two sources with the same names inside; a file; an `n` that changed; carrying over, twice in a row and then back: 0 copied of what didn't change; on a destination without links; restoring to its place, to a folder, and all. A `places.json` that points somewhere else changes nothing. ThreadSanitizer with three runs at once, `bk_prune` included |
| **I. Workers** | `backup/backup.c`, `backup.h`, `js_backup.c`; new `backup/workers.c`, `workers.h`, `tests/backup_workers_test.c` | `workers.*` at once; the rest after C | `bkw_next` with every mix of 6 destinations: never more than three, never a group twice, nobody waits for ever. The disk of `backup_disk_test` that goes silent in the middle, with two more: those end on time. Remove, stop, lock and restore at each point where `mu` is let go, with three working. Today's suites |
| **J. Settings** | `backup/jobs.c`, `jobs.h`, `tests/backup_jobs_test.c` | After B | The objects in `sources`, an `n` never given twice, ids filled in by lord-server and not by the window; `backup.json` with a destination outside of `/media` |
| **K. The window** | `apps/backup/*`, `sdk/backupjobsmodel.js` and their tests | After D and E | The picker, each refusal in words, *Needs you* for an empty place, several running at once in the list and in the menu bar item, *Stopping…* |

G and `workers.*` can start today. `Makefile`'s `BACKUP_SRC` gets `place.c` and `workers.c` from I.

### 17.9 It is done when

1. On a VM: a job with the home, a folder on a USB disk and one on a disk of `/etc/fstab`, to three disks, one of them that one. For a day:
   each disk pulled out and put back, also under another name; the `/etc/fstab` one not mounted at start; one that hangs in the middle. The
   others finish when they should, nothing is written on the system's disk, and every backup restores equal to what there was, or says what
   it carried.
2. On that disk of `/etc/fstab`, a list of all files before and after shows only `LordOS-Backups` as new.
3. `lord.fs`, an isolated app and `lordos-backup` still can't write there, with a test for each.
4. The desktop's thread waits no more than with one worker, and Files can eject a source's disk a moment after *Stop*.
5. A security review of G, H and I.

### 17.10 In the engine, and in an encrypted backup

Written while H was built. The same walk makes the three kinds of backup (plain, encrypted with a passphrase, and the new one of
[BACKUP-KEYS.md](BACKUP-KEYS.md)), so what follows is of all of them, and the last table says what is only of the new one.

**`.lordos-places` is one more name at the top of the home,** met by the walk where it sorts, with `1`, `10`, `2` and `places.json` in that same
order. It isn't a pass of its own at the end: the list of an encrypted backup has to be in the walk's order. **A mark on the whole home, `""`, is the
home and no place**: with marks, a place is copied only by its own. Without any, everything is. `hold`, `progress`, marks and exclusions get
those paths as they are, `.lordos-places/1/website`.

**Each place, before anything is counted,** is one to copy or one to keep. To keep: `carry` says so (its disk is away, or 17.3 refuses it), or it is a
folder with nothing in it, its last copy had something, and `empty` doesn't say that it is right. (`lost+found` isn't something.)

| `state` | |
|---|---|
| `BKS_COPIED` | It was read from the disk to its end. `errors`: what of it couldn't be read; of those files the last copy is kept, when there is one |
| `BKS_KEPT` | Its last copy, as it was, by links. `copied`: when that one was made |
| `BKS_PART` | Only what an interrupted backup had copied of it: there was never a whole one, or it isn't known |
| `BKS_LEFT` | It isn't in this backup: the disk has no links, so its last copy stays in an earlier one, which isn't thinned out |
| `BKS_NONE` | It isn't, and there is no copy of it |
| `BKS_OUT` | This destination doesn't take it (its marks) |

`why`: `BKY_AWAY` as it was given, `BKY_LOST`, `BKY_EMPTY`.

- **A disk that goes away in the middle.** Some file systems answer a listing of a disk that isn't there with an empty folder, and no error. So nothing
  that a place's listing says is believed until `src_there` has been asked **after** it: before anything is taken out of an interrupted backup because
  "it isn't there any more", and at the end of the place. If it isn't there, that place turns into one to keep, and the run goes over everything
  once more in the same folder, where what was copied is found again. What had been copied of that place is replaced by its last copy, all of it: half of
  each would be a folder that never was (a Git repository whose references are of today and whose objects are of yesterday).
- **Except when there is no last copy.** Then what an interrupted backup had stays, and is told as a part: a first copy that takes ten hours would
  otherwise begin from nothing each time that its disk is taken away.
- **If nothing was read,** neither of the home nor of a place, there is no backup: `backup.placeAway`. What was half done stays for the next run,
  also when it was a job's only source that went away in the middle: what was copied of it isn't replaced by its last copy, because there is no backup to put
  that in.
- **Since when.** Each backup says it of itself: in `places.json`, `"state"` and `"copied"` for each place that wasn't copied in that same backup. A
  place that is kept again takes the date of the backup that it is taken from. So it can be told in the list, in the window and when restoring,
  also of an old backup and on another computer: "Code is from the backup of 3 January". It is only for a person to read: a date that is after its own
  backup isn't believed, and where to write never comes from there.
- **A backup with a place that wasn't copied isn't the last complete one.** `lastOk` stays where it was.
- **It never decides alone that an empty folder is right,** however many times it finds it so. 17.4's answer is the only way, and a new file in it.
- **Thinning.** While a place isn't being copied, the last backup that has it isn't deleted, whatever its age and however little room there is.
- **A machine** may be the place itself (`…/Work.lordvm`): `name` tells it. `LordOS-Backups`, by whatever capitals, is never entered inside a place.
- **A source is only read.** In the home, a machine that has no `lock` yet is given one, so that it can't be started while it is copied. On another disk none is
  made (the maintainer's rule, 2026-12-29: nothing is ever made or changed there). A lock that is there is taken. If one appears while the machine is copied, it
  was started: the run goes over it again, and if it is still running its earlier copy goes on. That is an error of that backup, told in plain words
  (`vm_started`, `vm_started_names`): "it was turned on while it was being copied; it's tried again in the next one". The test compares the whole of the other
  disks before and after each backup: names, dates, permissions and inodes.
- **`lost+found`** at the top of a place is left out when only root can read it: it would be an error in every backup of a whole disk.

**Restoring.** `.lordos-places` is never restored as a folder, nor `places.json`. `to` says where each `n` goes: `base`, or `base/as`. One that isn't in `to`
isn't restored: alone it is refused, `backup.placeAway`; with the rest, its number is in `left`. Of a place that is a file, only that file is
restored, whatever else is in its folder: a disk may have been changed by others.

**In the new encrypted format** there are no trees and no hard links, only a signed list whose lines name pieces:

| | |
|---|---|
| **The list** | Nothing new in the format: `d`, `l` and `f` lines with those paths. An older LordOS of the same format reads them as any other folder |
| **Kept** | `bst_keep_under`: the lines of the last list go into this one, with their pieces and their dates. It takes no room, also on exFAT and FAT32, so `BKS_LEFT` is only for the row after the next |
| **A part** | The same, from the list of the interrupted run (`bst_keep_part`) |
| **What the last backup had isn't known** (the index was lost) | `all_again` asks, as today. If it goes on, a place that is away can't be kept: `BKS_LEFT`, and nothing is thinned out until the index is made again, because which backup has it isn't known |
| **Had it anything?** | `bst_had`, from the index, for all the places at once and without beginning a backup. An index made again from a backup (`bst_reindex`), perhaps another computer's, says nothing of since when, and then what it has of a place isn't taken for this computer's: `BKS_LEFT` |
| **`places.json`** | A file of the list like the rest, encrypted. Its date is made from its text, so that an hour in which no place changed doesn't write its segment again |
| **Since when** | `places.json` is encrypted, and a copy that runs by itself can't read the last one. So its text is also kept beside the index, in the person's home (`~/.local/share/lordos/backup/`, 0700, in no backup), for the last backup and for each earlier one that has something to say. The list tells it from there without opening them. **It is a hint:** once a backup is open, what its signed list says is what counts. It is as lasting as the index: without it nothing can be kept either. **So the names and paths of the places can be read in the person's home, also when the destination is encrypted.** The file is 0600, `lord.fs` neither reads nor copies that folder for any app (`fsops_secret`), and nothing of it goes to a log or a notice. A place that is taken out of the job leaves every line (`bst_places_forget`, and each backup) |
| **To get out of an index that was lost** | One backup with every disk there: all is copied again, the index is new, and thinning goes on. Or open the backups once (`bst_reindex`) |
| **`roots`** | Gets each place, `.lordos-places/<n>`, also when the job takes the whole home, so that thinning knows which backup has it |
| **A disk that goes away in the middle** | What was finished gets its name (`bst_stop`), and the second time begins from it (`bst_begin`) |

**What it shows to whoever has the disk: nothing more than before.** How many places there are, their names, their paths, which ones weren't copied
and since when are only in the encrypted list, and signed with it, so nobody can turn "not copied" into "copied". In the format with a passphrase
`places.json` is encrypted as any file of it, not signed; the names of the files are in clear there, as always in that format.

### 17.11 In lord-server

`backup/runsrc.c` is what a run knows of its job's folders of other disks and of a destination on a disk that the system opens; `backup.c` calls it in a few places.
It opens each one with `place.c` at the beginning of a run, never with `mu` held nor on the interface's thread, and closes all of them at its end.

| | |
|---|---|
| **A destination with `uuid`** | Is found by its disk each time that anything touches it: a look, a backup, a list, a restore, a delete, the check, its keys. `Dest.machine` is a path that can't exist, so a place in the code that forgot to ask fails and writes nowhere |
| **The path of what is opened** | `/proc/self/fd/<n>/…`: what was checked is what is read and written, though something else is mounted there a moment later |
| **`nosource`** | No backup, no failure and no notice each time. The scheduler asks again as for a destination that isn't there. While it asks, the state goes on being `nosource`, and it isn't in `now`: that isn't a backup that is running |
| **Who may choose** | Only the person at this computer. An agent and who watches from afar are refused a new folder of another disk and a new destination there (`backup.keys.afar`, `hands.refused`), and so is the command (`backup.destOutside`). What there is already goes on in the settings that they save |
| **Restoring** | `lord.backup.restore` alone restores places, with 17.7's rules. `into` is refused to an agent and from afar, checked as `to` is, and never replaces without the switch. **The command restores none:** it says that it has nowhere to put them |
| **The command** | `now --wait` says by its name each folder that wasn't copied, and ends well: the rest is a good backup. With nothing to copy from, it says so and ends with 1 |
| **When one ended** | `last.when` is never the same second twice: who waits for a backup knows it by that. (Before, `now --wait` waited for ever if the one before had ended in that same second) |

**That the folder was picked in the system's dialog can't be checked by lord-server:** the dialog and the window are the same JavaScript, of LordOS, as for the
destination and for `to`. What is checked is who asks and the folder itself.

**What was tried,** and with what:

| Test | |
|---|---|
| `build/backup-runsrc-test` | `runsrc.c` alone, under ASan and UBSan |
| `build/backup-outside-test` | The real `backup.c` with its threads, `place.c` made up. Each case looks also that nobody waits for a disk on the interface's thread nor with `mu` held |
| `build/backup-keys-outside-test` | Two computers with one key set, and only one of them has a folder of another disk: it is sealed, the other one sees it with its date and never writes it where it has a folder at the same path |
| `tests/backup_outside_vm.sh` | In a throwaway virtual machine, by hand: the real `lord.backup`, the command and the window, with ext4, Btrfs, exFAT and NFS on loop devices behind device-mapper. Pulled out in the middle (a source, and the destination), another disk at the same path, mounted elsewhere, the empty folder left with the person's own name, ejected a moment after *Stop*, signed in again. It compares names, dates, permissions and owners of the sources before and after, and what is new on the destination's disk |

**That the interface waits for no disk** (17.9, 4) was looked at in two ways: by `build/backup-outside-test`, and in one whole run of `tests/backup_outside_vm.sh` with each disk
call written down (open, stat, statvfs, realpath and the like, made with `mu` held, or by the interface's thread on a path of another disk). None was made with `mu`
held. The interface's thread made some only for `lord.fs` (the test's own attempts to write there, the file dialog) and the list of volumes, as in every app, and none on the disks that the
system opens while the window was used. **How long it waited wasn't measured in the machine:** the computer that ran it was busy, and the test then doesn't look at it.

**Not tried:**
- A whole day (17.9, 1), a real USB disk and a real cable, a disk that sleeps, and one that hangs (instead of failing) while three destinations are copying.
- A real line of `/etc/fstab`: the disks of the test are mounted by hand, as root.
- 17.9, 3 for an isolated app and for `lordos-backup restore --to`, over the real disk. (`lord.fs` and the command's `now` and settings are.)
- On a real disk that the system opens: an encrypted destination, the check, "backups were found" and changing the keys. With a made-up one
  (`build/backup-outside-test`), a passphrase is: set there, its disk taken out, and back in another place. The other three aren't, with the disk away.
- A destination on `/mnt` with a file system other than ext4.
- The window over the real lord-server in languages other than Spanish. The texts in the 36 languages were written for this and no native speaker has read them.
