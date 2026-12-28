# Backups: several jobs, several destinations, and the cloud (design)

**Status: a design, not built. What was asked was approved by the maintainer on 2026-12-28 for 0.8.10.6; how it is done here is a proposal,
and each row of section 13 waits for its own yes.** Where this file and `AGENTS.md` differ, `AGENTS.md` wins.

Backups copies the home folder to one place. What was asked: several jobs, each with its own source (the home, or one or more folders and
files, also outside it); one or more destinations for each, a disk or an account of Settings → Cloud, each with everything or only some of
it; and encryption with a password, a security key or both. That last part is common to three apps and has its own document,
[UNLOCK-METHODS.md](UNLOCK-METHODS.md). As it is today: [SYSTEM.md](SYSTEM.md) "Backups". This replaces the design in [CLOUD.md](CLOUD.md)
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
| One destination fails | The others don't notice (section 7) |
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
| A folder on a disk of this computer opened by the system (`/etc/fstab`: `/mnt/…`, `/srv/…`), if it is the person's | **to decide** (J2). Today neither Backups nor any LordOS app writes there |
| A cloud account's folder (`~/Cloud`, or its mount) | no: reading it would download all of it |
| A network folder (SMB, NFS, SFTP) | not at first: one that doesn't answer holds whoever reads it. Later, and with a limit |
| The inside of an open safe | no: it would leave a copy outside of it. Its **file** is copied when it is closed, as today |
| The system (`/etc`, `/usr`, `/var`, `/proc`…), other people's folders | no. It is a backup of the person's things, by the person, without root |
| A `LordOS-Backups` folder | never: no backup of backups |

It is asked again at each run, by the folder that was really opened: a link in the middle that leads somewhere else is refused. lord-server
only **reads** the sources. What it can't read (files of another user, which containers leave in code folders) is counted apart, "37 files
that aren't yours", and isn't a failure.

**A source that isn't there** (its disk is unplugged) isn't an empty one. That job waits, its destinations keep what they have, and it says
so. A source that is there and empty when the last backup had thousands of files isn't copied without asking: "It is empty. Has it moved?".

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

An id, and not a number, so that two computers with one disk never meet, as they don't today.

## 5. Settings

`~/.config/lordos/backup-jobs.json`, written only by lord-server from the Backups window and the command, validated as today, 0600. It says
where the person's files go, so it is on the deny list (`fsprotect.h`), and so is the folder of section 6.3.

**Not in `backup.json`:** a LordOS from before keeps only the fields it knows when it saves that file (Known: `config_text`), and it saves
it by itself when it sees an encrypted disk. The jobs would be gone. Section 9 says what is left in it.

## 6. Encrypted backups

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
  read everything after that. A key set there that isn't the one here, or a later one signed by a computer of the set, stops that
  destination and is told.
- Each backup says which one came before. A missing one in the middle is noticed. **The newest ones deleted, or an old state put back, isn't
  noticed on a new computer,** which has nothing to compare with.

### 6.4 The format

```
<folder of the job>/                          the same on a disk and in an account
├── keys-<n>.json                             the key set (UNLOCK-METHODS.md 6.3)
├── encryption.json                           {"v":2}: a LordOS that finds this folder stops, says it can't read it and writes nothing
├── data/<2 hex>/<32 hex>                     the contents, encrypted; the names are random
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
  what took hours in #208. To free room, a piece that is mostly unused is written again without opening it, because every file in it is
  whole and apart.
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

| | |
|---|---|
| Who works | One thread for each destination that is working, all at the lowest priority as today; at most 3 at once. **Two jobs with the same disk or account take turns** |
| A disk that doesn't answer | Holds its own thread and nothing else. Today's rule stays: the desktop never waits for a disk |
| Restoring | Goes first on that destination; the others go on |
| Editing or deleting a job while it copies | Stops that one, and only it |
| Pause, Stop, Copy now | For one destination, a job or everything |

What it means inside: `backup.c` keeps everything about its one destination in file-wide variables, and so does `bk_snapshot` (`static Walk
w`, `static ids`), so it can't run twice at once. It all becomes one structure for each destination. It is the largest piece of stage 1, and
the tests that put a change at each point of a backup (33 today) run with two at once.

Two threads read the same source twice. Accepted: reading once for several destinations ties the fast one to the slow one.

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
- **Another disk in the same place:** each destination's folder has an id. If it isn't there on a disk that had it, nothing is written, and
  it asks whether to begin again.

### 7.3 The menu bar item, and notices

One item for everything, still off at first.

- **It turns** while something is copied. **Its badge** is for what has to be done: something failed, needs the person, or is late. A disk
  that lives in a drawer isn't a fault: *late* is 7 days for a disk that was taken out, and three times the schedule for the rest. With only
  one destination it is as today, at once.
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

What is needed for that is on the recovery key's page: "the disk or the account, and this key". For whoever keeps the account's own password
only in the vault that is in the backup, that is a circle: the page says to keep it out of there.

## 9. From today to the first job

| | |
|---|---|
| Settings | `backup.json` is read once and becomes the job *Personal*: the home, the same exclusions, schedule and battery, and its destination, if there is one |
| The disk | Not touched: the folder `<host>-<user>` is that job's. The next backup links with the last one |
| An encrypted one | The same, with its passphrase. It says "Password (from before)" with *Change how it opens…*, which explains the new set (UNLOCK-METHODS.md 6.3) |
| Run how | In `backup.c` when it starts, not in a migration of the package: it is each person's. It can be done twice: the new file is written, confirmed and renamed, and only when it is there does it count |

**An older LordOS**, by going back or on a second system with the same home:

- `backup.json` stays, and is written again at each change with what that LordOS can do: the first job, if it has a disk in today's format;
  otherwise without a destination, so it does nothing.
- So it goes on with the first job in the same folder, and doesn't see the others.
- If it changed something there, this version notices at the next start (what is there isn't what it wrote) and takes the change into the
  first job.
- If it is given a disk whose folder is of the new kind, it doesn't look at it: the name is another one. `encryption.json` with `"v":2` is
  there for anyone who renames it. Versions up to 0.8.10.4 write in the clear when that file can't be read ([SYSTEM.md](SYSTEM.md) "Backups
  made wrong before 0.8.10.5"), and that is why the folder has another name.

## 10. The command and agents

- `lordos-backup` without anything new does what it does today with **the first job**, so scripts go on. New: `jobs`, and `--job NAME` and
  `--to-dest NAME` on the others; `now --all`; `status` shows them all.
- `restore`, `ls` and `list` of the new format ask for the password on the terminal without echo, or for a touch.
- **Only in the window:** making and deleting a job, adding a cloud account to one, sources outside of the home, and everything about how it
  opens. An agent with a Terminal can use the command (accepted when it was approved), and those are the ones that would send the person's
  files somewhere new.
- **Hands:** the window goes on being the person's, and can be lent as today, with every button that saves, deletes or restores marked
  final. The sheets of how it opens are never lent, at any level.
- Texts of the command: in every language, as today.

## 11. What of #316 is in, and what isn't

Issue [#316](https://github.com/lordbasex/LordOS/issues/316) is a proposal by a contributor, taken as input.

| Asked for | |
|---|---|
| Several jobs, each with name, source, destination, schedule and protection; Jobs, Restore and Settings; restoring by job; run, pause and stop each; the result of each run; cloud, encrypted | **in** |
| Backups that other programs can open | **in**, for the new format (6.4) |
| Several running at once | **in**, with the limit of 7.1 |
| One destination for each job, and groups to put jobs together | **otherwise:** one job with several destinations. The same three copies are one thing to look at, and not three jobs and a folder |
| Stay in the home folder first | **no:** the maintainer asked for work folders, which often aren't there |
| How many to keep, by day, week and month | later: three choices (as today, only the last 30 days, only the newest), not a table to fill in |
| A mirror, only the last copy | later, as "only the newest" above. A real mirror also copies the mistake: what is deleted here is deleted there within the hour. Not as the only destination of a job |
| A trial run with its list | later. Before starting, only how many files, how much, and whether it fits |
| A start time; no sleeping until it ends | later |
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

| | What | Recommended | Without it |
|---|---|---|---|
| **J1** | lord-server reads, for a job, folders outside of the home on disks the person opened (3.1) | yes | Only the home |
| **J2** | The same for the person's own folders on disks the system opens in other places (`/mnt/…`): **a)** read them as a source; **b)** write a `LordOS-Backups` there, and nothing else, as a destination | a) yes. b) yes, only that folder, made by the person's choice, if it is theirs and on a local disk | Such a disk has to be opened from Files, or it can't be used |
| **J3** | Uploads by themselves, on a schedule, to the person's own accounts, always encrypted; and `operations/deletefile` on the closed table of rclone's calls, only inside `LordOS-Backups/<job>/` | yes | No cloud |
| **J4** | The format of section 6.4 for new encrypted backups | yes | No security key without a touch in each session |
| **J5** | A signing key kept on this computer (6.3), 0600, on the deny list | yes | A backup that anybody with the disk can add files to |
| **J6** | `lord-vault` hands the private key of a set to lord-server while something is restored (6.2) | yes | Every file through `lord-vault`, much slower: more to build, and what is restored is in the home anyway |
| **J7** | `AGENTS.md` says that "one backup thread" does it all; it becomes one for each destination, and never two on one | yes | One hung disk stops all |
| **J8** | Two new places on the deny list, `backup-jobs.json` and `~/.local/share/lordos/backup/` | yes | – |
| **J9** | The new words of the command (section 10), and what it doesn't do | yes | The command only knows the first job |

and **U1** to **U5** of [UNLOCK-METHODS.md](UNLOCK-METHODS.md) section 11.

**Not needed:** a root action, a helper, a system call, a sandbox permission, a library, a package, a new address on the network.

## 14. Stages and gates

Each one can ship by itself, in this order, and each has its texts in every language, its Help page and its own security review.

| | Contents | It is done when |
|---|---|---|
| **1** | Jobs and several disks, in today's formats: settings and their migration, one engine for each destination, the window, the menu bar item, the command (J1, J2, J7 to J9) | A backup folder made by the released version: the first run after updating copies 0 files that didn't change, also with an encrypted one, and going back works. Every test of today passes with two destinations at once. One disk that hangs, is pulled out, fills up or fails, with another working: the other one finishes on time. 1,000 random settings files, and cuts at each write of theirs |
| **2** | Sources outside of the home and code (3.2 to 3.4) | A repository with commits, `git gc` and rebases going on during 200 backups: `git fsck` finds each restored one right, or the page said that it stayed with the earlier copy. Sources that go away in the middle |
| **3** | The new format on disks, with the key set (J4 to J6, and stage 1 of UNLOCK-METHODS.md) | `age` opens ours and we open its; its published vectors; the readers fuzzed; `backup_forged_test` for the new format, with the public key in the attacker's hands; the power cut at every step on ext4, Btrfs and exFAT; **two real keys** |
| **4** | The cloud (J3) | A home of 100,000 files up, changed for a week, restored on another computer with only the account and the recovery key, on two providers of the verified list; the network cut at any moment; a full account; Stop leaves nothing uploading |
| **5** | Restoring on a new computer and going on with a job there | The same with a disk |
| **6** | From the list of section 11, what the maintainer wants | |

If 0.8.10.6 can't wait for it all, stages 1 and 2 alone are already "several jobs and several disks"; the cloud and the keys come together
because the cloud needs the format.

## 15. Not verified

- **Nothing of this has been built or run.** What says Known was read in the code of 2026-12-28.
- A real security key, in anything.
- Our own code against `age`: from its public specification; the program wasn't on the computer where this was written.
- That copying `objects` last is enough with worktrees, submodules, `alternates` and other programs that write repositories (libgit2, JGit).
  The gate of stage 2 is there for that.
- Uploading: no provider, speed or limit has been measured with pieces of 64 MB, and 64 MB and 1 GB are guesses to be measured.
- The Raspberry Pi: speed, and memory with a list of 600,000 files.
- How long it takes to build. There is no measured basis, so no number is given.
