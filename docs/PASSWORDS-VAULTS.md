# Passwords: several vaults (design)

Asked by the maintainer on 2026-12-28, for 0.8.10.6, and approved by him the same day (section 11, V1 to V6; several open at
once; V7, later that day). **In development**: what is built, and what isn't, is in section 14.

In the maintainer's words: several vaults, `.kdbx` files, "my main personal one, another for work, or simply a single one"; a
button for each when Passwords starts, so each needs a name; with one, everything looks as it does now; **each vault is
independent, with its own password and keys**; **what somebody already has must not break, and every vault stays 100 %
compatible with KeePass, KeePassXC and the programs that use their files**; and a vault can be kept in step with a second file
in one of the person's clouds.

It rests on [PASSWORDS-KDBX.md](PASSWORDS-KDBX.md) ("KDBX" below: its sections 4, 6 and 7 stay as they are) and
[PASSWORDS.md](PASSWORDS.md). What other programs keep or drop is being measured, and the gaps closed, on the branch
`fix/kdbx-compat`; this document doesn't repeat it. The pictures are numbered from 01 to 23 (branch `mock/multi-vault`,
made-up data; the texts are Spanish). Their look was approved the same day, before the ones of the cloud copy (19 to 23).

## 1. In short

| | |
|---|---|
| One vault | The same as today, to the pixel. The only new thing is a menu item, *Add a Vault…* |
| Two or more | Passwords starts with one button per vault. In the window, a switcher over the search field |
| Independent | Own password, key file, security keys, recovery key and auto-lock clock. No master password, nothing shared, no "the same for all" |
| Several open at once | Yes, each by its own unlock, seen one at a time. (confirmed by the maintainer on 2026-12-28; section 3) |
| The files | Ordinary `.kdbx` files, each where the person wants it. Adding one doesn't change a byte of it |
| Today's vault | Becomes the first of the list. Its file and its record aren't rewritten |
| In step with a cloud | Optional and per vault: the file here is the one in use, and an account has a copy that is joined both ways (section 8) |
| Inside | One `lord-vault` process per open vault, so what is read in one can't reach another's keys (section 10) |

## 2. What is on the screen

**One vault (01, 06).** No chooser, no switcher, no name anywhere. With one, the name of the vault isn't shown even if it has
one.

**The start with several (02, 07, 08).** One button per vault: icon and colour, name, folder in small letters, and its state:
open, locked, its disk isn't there, its file isn't there. The last one used is first and has the focus.

- Arrows move, Return opens, a digit from 1 to 9 opens that one, typing letters goes to a name. Tab reaches *Add a Vault…*.
- Order: last used first. It changes only when Passwords starts, never under the pointer.
- More than fit: the page scrolls. In a narrow window the buttons are rows.
- If something is open already (Passwords was closed with the vault still open), it starts in that vault and not in the
  chooser.

**Unlocking (03).** Today's screen with the vault's icon, name, file and folder, the button *Open Trabajo*, and a way back to
the buttons. A wrong password counts for that vault only.

**The window (04, 09).** The switcher says which vault this is. Its menu lists all with their state, and has *Add a Vault…*,
*Vault Settings…* and *Lock All*. Choosing an open one changes at once; a locked one asks for its password. The list says the
vault too ("Trabajo · 5 items"), so in a narrow window, where the sidebar is hidden, it is still said.

- **There is no mixed list.** Search, Security, codes, categories, tags and the Trash are those of the vault being seen.
- *Lock* locks this one. *Lock All* is the safety button, and the keyboard's lock shortcut does that when there are several.
- *System* in the sidebar (session keyring, Mail's keys) and *Safes* are shown with the principal vault only: they aren't part
  of the others (section 6).

**Auto-lock** is each vault's own, saved in its file as today. Using one doesn't keep another open: each counts from its own
last use. What locks the vault today (the screen's lock, suspending, signing out) locks all.

## 3. Several open at once

"Independent" leaves two ways:

| | For | Against |
|---|---|---|
| **A. Several open, each unlocked by itself** (recommended) | Going from one to the other without typing each time. Moving an item needs two open | While two are open, whoever takes over the session finds two open instead of one |
| B. Opening one locks the other | One open at most | Work and personal in turns: a password, or a touch, each time. People answer to that with short passwords or with one vault. Moving an item would need another way |

A costs less than it seems because each open vault is a process of its own with its own clock: the one that isn't used locks
by itself, and *Lock All* is one press. B would be a small change afterwards (lock before opening), so A can be turned into B
later if it is preferred.

## 4. Name, colour and icon

**The rule: the look of a vault never makes LordOS write its file.** Only changing it in the settings of a vault that is open
does.

| | Where |
|---|---|
| Shown while locked | LordOS's own list of vaults (section 9), on this computer |
| The name, inside the file | `DatabaseName`, the format's own field: the one the other programs show |
| Colour and icon, inside the file | `LordOS_Settings`, in the file's custom data, which KeePassXC 2.7.10 was seen to keep (KDBX 2). The format also has a colour for the file, `Color` [1]; it is written only if `fix/kdbx-compat` measures that the others keep it |

- **Made here:** the file is born with its name.
- **An existing file is added, or the one of always gets a name (17, 18):** the field starts with what the file says, or with
  the file's name. What is typed stays in the list. Nothing is written in the file.
- **Renamed in Settings, with that vault open (11):** it is a change like any other: saved in the file, and the list follows.
  With it locked, the row asks to open it first.
- **Renamed in another program or computer:** the list follows it at the next unlock, unless what the list has was typed here
  at adding.
- **A file with a name from KeePassXC's "public metadata"** (newer than the version tested) is a later improvement: it could
  be read, and never written by us, because it leaves the name outside the encryption.
- **Two with the same name** are allowed: the folder under it tells them apart. When it is typed, a line says that there is
  another.
- **Said on the screen:** the name can be seen on this computer with the vault locked. It isn't told to other apps, to an
  agent or to the log.

When the second vault is added, the first is given a name in the same sheet (18), because until then nobody needed one. Its
password, its keys and its file stay as they are.

## 5. Adding, removing, and what isn't there

**Add a Vault… (05, 17, 19)** has three ways:

1. **Create:** name, colour, icon, how it opens, then where it is kept: only here, or here and in an account (section 8).
   Suggested place: `~/Passwords/<name>.kdbx`, the folder that is already the vault's own. It opens with a password at first.
   The other choices there are today stay in the menu; the one other programs could open only with the recovery key (a
   security key and no password, KDBX 4.2) says so before it is chosen.
2. **Open a `.kdbx`:** chosen in LordOS's dialog, opened with *its* password. It stays where it is and nothing in it changes.
   A `LordOS_Vault` identity goes in with the first real save, as today (KDBX 6.5). A security key or a recovery key of ours
   goes in only if the person adds one.
3. **Import:** what Import reads today, into a new vault and not into the one that is open.

What needs a way to open that LordOS doesn't have (a challenge-response key, KDBX 4) is told by that name, and the file isn't
touched.

**Places** are those of KDBX 6.2, for each vault. For a file somebody already has in a refused one:

| It is in | What is offered |
|---|---|
| Loose in the home | Moving it, as it is, to `~/Passwords`: the home can't be closed to other apps (KDBX 6.4) |
| `~/Cloud/…` (LordOS's own cloud folders) | *This computer + that account*: it is brought here, and the two are kept in step (section 8) |
| An open safe, a network share | Refused, saying why, as today. Safes are K8, still not approved |

**The same vault twice:** the same file (device and inode, any name) opens the one in the list. Another file with the same
identity is a copy: section 7.

**Remove from the List… (12)** says that the file isn't deleted, shows where it is, and says that LordOS stops protecting it:
out of the list, other apps can read it, move it and delete it, encrypted as it is. Changes that wait are saved first, or it
isn't removed. The kept versions of that vault stay in LordOS's folder; the sheet has a box to remove them too, off at first.
The principal can't be removed while there are others.

**Its disk isn't there, its file isn't there (13, 14):** as in KDBX 6.3, for that vault alone. The others open as always.

**Each vault's settings (10, 11):** the list has name, colour, icon and *Remove from the List…*; and each has *Password and
Keys*, *Where It Is* and *Preferences*, which are today's three pages for that vault. A security key can be in several vaults;
it is added in each, with its own touch, and it is another credential each time: `ctap2.c` asks for one with a new random user
number and doesn't ask the key to store it, so one can't take the place of another. Changing or removing it in one does
nothing in another.

**Two things about files that others made** (found by the compatibility work):

- **An empty password together with a key file** isn't the same as the key file alone: the format mixes in "a password that is
  empty" in one and nothing in the other. So in *Password and key file* the password can be left blank and *Open* stays
  available, and *Key file* is the key file alone. If one is refused, the message names the other. LordOS keeps the form the
  file has at each save. It doesn't offer an empty password when making or changing a vault.
- **A file of version 3.1** stays 3.1 until the person says otherwise (today the first save makes it 4.1, KDBX 8), because
  some programs read nothing newer. That version has no place in its header for our security keys and recovery key. So in that
  vault's *Password and Keys* those two aren't offered as buttons that fail: there is one line, "This file is of an older
  version, which can't hold a security key or a recovery key", with *Convert…*. The sheet says what is gained (those two, and
  more work for each guess) and what may be lost (a program that only reads 3.1 stops opening it), and keeps a copy of the
  file from before.

## 6. Which vault everything else uses

**The principal vault** is the one of always, the first. It isn't better protected or needed for opening the others. It is
only where the things of the system that have no other place are:

| Who | Which vault |
|---|---|
| A new item, in Passwords | The one being seen |
| Mail's private keys | The principal: they are in `mail-<id>.lvault`, tied to it (KDBX K7) |
| A safe's password, kept in Passwords | The principal |
| Session keyring: tokens of Cloud, Mail, machines, apps | None. It is `login.lvault`, as today |
| Terminal and apps that **fill** (`AutofillButton`, the Terminal's bar) | What fits in any vault that is **open**, each row with its vault's name. A locked one isn't opened or mentioned |
| Terminal and apps that **save** | The bar says the vault and lets it be changed among the open ones. It starts with the last one used for that, and with the principal the first time |
| One-time codes, SSH items | The vault the item is in. They are filled as above |
| Browser extension ([PASSWORDS-BROWSER.md](PASSWORDS-BROWSER.md), not built) | The person ticks which vaults a browser may use, the principal only at first; it gets what fits only from the ones that are open; saving asks in which. The names are drawn by `lord-server`, and the page never gets them |
| Hands, Alma, `lordos-mcp`, the remote desktop's helpers | **None, as today.** Not the names either |

The two rows of the Terminal and the apps are stage 4 (V6), built (section 14). Until a stage extends it, everything else outside of Passwords goes on using the principal, with the code there is.

**Moving or copying an item (15):** *Move to Another Vault…* in the item's menu. Both have to be open; a locked one has
*Open…* there. It is always the person's own action, one item or a selection, never automatic.

- It takes fields, codes, attachments, passkeys and history. The category goes by its name, and to the general one if there is
  none.
- The other vault saves it and reads it back. **Only then** the first one deletes it, with its record in `DeletedObjects`, so
  that other copies of that vault delete it too. A cut in between leaves it in both, never in none.
- Said on the sheet: versions and backups from before still have it.
- An item of a safe or of Mail's keys can't be moved.

## 7. A copy, or another vault (PR #687)

With several vaults, a second `.kdbx` beside the first is as likely to be another vault as a copy. **What tells them apart is
inside the encryption**: the identity `LordOS_Vault`, or the root group's UUID when the file has none of ours (KDBX 7.4). So
nobody can tell without opening it, and a similar name proves nothing.

- **When a file is added,** it is opened with its own password first. If its identity is one of the list, LordOS says *This is
  a copy of Personal* (16) and offers to join it, with Personal open. It isn't added as a second vault: two entries for one
  vault is how somebody edits the wrong one.
- If the identity is another, it is another vault, and it is added.
- **Join Another Copy…** stays in each vault's page, and refuses another vault, as today.

**What stays of PR #687** (commit `a568b5f78`): `copy_has` (has this copy something new?), which section 8 needs to know when
nothing has to be sent; `copy_open`'s checks (regular file, own owner, KDBX signature, no links); joining by name; its tests.
**What doesn't:** at each unlock it reads up to eight files of the folder that nobody chose, and derives a key for each one.
With several vaults in `~/Passwords`, it would try one vault's key on the others on every unlock. It isn't a leak (nothing
opens, nothing leaves `lord-vault`), but it is slow and it isn't "independent".

Recommendation: close it as it is. If looking by itself is wanted later: names and dates only, leaving out the files on the
list, and a file is read when the person presses *Look*.

## 8. In step with a file in the cloud

Asked for each vault: **Only on this computer**, or **This computer + an account** (19). The accounts are the ones of Settings
→ Cloud, with the address each is signed in with; one that is switched off is shown as off and can't be chosen. *Only on this
computer* is what is marked at first, always: no vault goes to an account because another one does. Account, folder and state
belong to each vault, so the work vault is never sent to the personal account unless somebody chooses it.

### 8.1 How it works

**The file here is the one in use.** Opening and saving are what they are today and never wait for the network. The one in the
account is an ordinary `.kdbx`, byte by byte the one here at that moment, that any program can open and change there.

This is not a vault *inside* `~/Cloud`, which KDBX 6.2 refuses because the mount says "saved" and sends it later, and can fail
after that. Here "saved" is said about a local disk and is true; the copy has its own state, and a failure there loses
nothing.

It doesn't go through the mounted folder. `lord-server` asks rclone's private service for that one object: `operations/stat`,
and `operations/copyfile` both ways. So nothing is in the mount's cache or waiting queue, and what was read or sent is known.

For each vault LordOS keeps, outside the file: the SHA-256 of the last version **sent**, and of the last one **read** from the
account, with what the provider says of it (size, time, its hash if it has one).

| Here, since it was last sent | In the account, since it was last read | What happens |
|---|---|---|
| Nothing new | Nothing new | Up to date |
| Changed | Nothing new | Sent. **Also with the vault locked:** they are encrypted bytes |
| Nothing new | Changed | Brought here, kept aside, and joined when the vault is open. Locked: "There are changes in OneDrive. They are joined when you open it" |
| Changed | Changed | The same, then the result is saved here and sent. Until it is opened nothing is sent |

- **When it looks:** opening the vault, some seconds after saving (several saves are one upload), before sending, when the
  network is back, and from time to time. Five minutes with it open and thirty locked are the starting values, to be measured
  against the providers' limits.
- **Joining is KDBX 7.1, not a new one**, and only between copies of the same vault (KDBX 7.4). Any other file is left alone,
  and the state is *Needs you*.
- **It has to stop.** Each save of a `.kdbx` gives other bytes, so two computers could join and send for ever. When what was
  brought already has everything of ours (`copy_has` says no), its bytes become the file here and **nothing is sent**. The
  exception is one that has the same items but an older format, less work for each guess, or no block of our keys (8.2): the
  file here stays, and is sent once. If the same comes back from there a second time, it isn't sent again: *Needs you*.
- **Before each join** the version of here and the one brought are kept, encrypted, in LordOS's folder (the four of today,
  KDBX 6.5, and the last two of the account).

### 8.2 Case by case

| Case | What happens |
|---|---|
| Different items changed on each side | Joined, nobody is asked |
| The same item changed on both | One of them stays as current, the other goes to its history, and it is asked (23) |
| Deleted on one side, not touched on the other | Deleted, if it is known that whoever deleted it had seen it (KDBX 7.1); otherwise in the Trash, and told |
| Deleted on one, changed on the other | It stays, and it is asked |
| **The password is another one in the account** | It is asked for, once, as *the password of the file in OneDrive*. Then it is joined. It asks which one stays for both, and proposes the one changed last (`MasterKeyChanged`: LordOS writes it today only when it makes the file, and has to write it at each change); security keys are added again as in KDBX 4.2. Nothing is sent before the answer |
| The password was changed here | It is sent. The account's old versions still open with the old one, and the sheet of the change says so |
| **Conflict copies** that a service left beside it | Not opened by itself. The names in that one folder are looked at, and one that starts like the vault's is told, with *Join*: that is when it is read |
| **Upload cut in half** | It doesn't count as sent until the provider's size and hash, or reading it back, say that it is ours. A file there that is cut or damaged is never joined; it waits, looks again, and then offers to send the one here |
| **An old version put back in the account** | It is recognised (KDBX 7.2) and not joined, because joining would undo what the person wanted, or bring nothing. It stops and asks: *use that one*, or *send the one of this computer* |
| **Gone from the account** | The file here stays, always. It isn't sent again by itself: *Send It Again*, or *Only on This Computer*. "Gone" is only when the folder was listed and it isn't in it: an account that doesn't answer isn't that |
| Account switched off, signed out, removed, or full | "Waiting", with the reason and the button that solves it. Passwords works as always. Removing an account in Settings says which vaults use it |
| **A phone program saves an older format** | What it holds is joined as always; the format isn't taken from there. This vault keeps its version, its work for each guess and its block of keys, and that is what is sent back: a program that could open it before can open it again. It is told once, because it may be a setting of that program. So a save made elsewhere never leaves the vault easier to guess |
| This vault is 3.1 and the account's one comes back as 4 | Joined, and **asked before anything is sent**: *convert this one too*, or *keep both in the older version* |
| What is there isn't a `.kdbx` (a KeePass 1 file, a page of the provider) | Not read as a vault, not replaced. *Needs you* |
| No network | *Waiting for the Network*, with how many changes wait (21). Signing out of LordOS or turning it off with changes waiting is fine: they are in the file here |
| First time, and there is a file with that name | It is read first. The same vault: joined. Another one: another name has to be chosen. **It is never replaced** |
| A second computer | *Add a Vault… → Open a .kdbx* from the account: it is brought here and stays in step |
| *Stop Using the Cloud…* | The file in the account stays, unless a box, off at first, is marked |

**"Never replace a version that wasn't read", and its limit.** Right before sending, the account is asked again; if what is
there isn't what was last read, it is brought and joined first. Where the provider gives no hash, the file itself is read and
compared, since it is small. But no provider is asked, through rclone, to "write only if it hasn't changed", so a change made
there **in the second or two between that question and the end of the upload** would be replaced. It is the same limit Cloud
has today (CLOUD.md, 23). What covers it: another LordOS puts back by itself what is missing of its own (KDBX 7.2), phone
programs normally keep their copy, and many providers keep versions. It is written in the help, and the document doesn't
promise more.

**States (20, 21, 22):** Up to date · Sending · Waiting for the network · Changes to join when you open it · Joining changes ·
Needs you. They are in the vault's page. In the main window there is only a bar, and only for *Needs you* or something waiting
for more than a day.

### 8.3 What the account's owner should know

- **What the provider sees:** a file that is encrypted, its name, its size, and when it changes. No title, user or password.
  The file's name is up to the person: it doesn't have to be the vault's.
- **What is in the clear inside it:** that it is KDBX, how much work each guess takes, and, if there are any, the block of
  security keys: how many, and the public number of each. That doesn't open anything without the key itself.
- **Somebody who gets the file can try passwords at home, without limit** and for years. So a vault that goes to an account
  needs a strong one: the sheet uses the strength meter there is. A **new** vault needs *Strong* to go to an account; for one
  somebody has already it is a warning, with *Change the Password…*, and it can go on. (A decision for the maintainer.) A key
  file, or making the work bigger (KDBX 10), helps more.
- **The key file must not go to the same place.** LordOS never sends a key file, in no case and to no account, and refuses one
  that is in the vault's folder or in any `~/Cloud` folder. For the phone, it is taken by hand.
- A security key doesn't make up for a weak password: the password opens the same file by itself.
- What was sent once may stay in the provider's old versions, also after changing the password or deleting it. If a password
  may have been seen, what has to be changed is the passwords inside.

The copy in the account is also visible here, in `~/Cloud/<account>/…`. That path and its folder get the vault's protection
(KDBX 6.4), so its own folder, `Passwords/`, is what is suggested.

### 8.4 And Backups?

| | In step (this) | A backup in the cloud (Backups, designed in `BACKUP-JOBS.md`, stage 4, not built) |
|---|---|---|
| What it is for | The same vault on two computers and the phone, today | Going back to last Tuesday |
| How many versions | One | Many |
| A mistake, or something deleted | Goes to the other side | The version from before is there |
| Who opens it | Any KeePass program | LordOS, with the backup's password or key |
| Direction | Both ways, joined | Only up |

**They don't replace each other**, and the page says so. Backups copies the file here, like any other in the home, and needs
nothing new.

**Written once, used by both** (whoever comes first makes it, in `server/src/cloud/`): send, bring and look at one object of
an account through the closed table, checked by size and hash; the list of accounts with its states; waiting and trying again
(5 minutes, 15, an hour); and the words for "signed out", "off", "full". Joining, and what was last read, are only of this.
Pieces, encryption, and `operations/deletefile` are only of Backups: **this doesn't need to delete anything** except with the
box of *Stop Using the Cloud…*, which waits for that call to be approved there.

## 9. On disk, updating, and going back

```
~/.local/share/lordos/vault/
  place                 today's record of the vault: the principal's. Same format, not touched
  v-<identity>/ …       today's folders of the principal, not touched
  vaults                new, only from the second vault on: name, colour, icon, and for the others the file, the disk and the identity
  others/<number>/      one folder for each of the others, with its own v-<identity>/ and its cloud copies
```

- `vaults` is a short text, read strictly, written whole and with one rename, with the one from before beside it. If neither
  can be read, the principal opens as always and the others have to be added again: their files are where they were. It holds
  no secret.
- **Updating: there is no migration.** With one vault nothing is written. A test compares every byte of the file and of
  `place` before and after.
- **A vault opened before with *Open Another…*** may have left its own `v-<identity>/` beside the principal's, with changes
  that waited (KDBX 6.5). When that vault is added, its folder moves to `others/<number>/` in one rename, before anything is
  read from it, so nothing is left behind.
- **A number is never enough to say whose a folder is.** The list may be an old one that somebody put back, or have been deleted. The
  `v-<identity>` inside says whose the folder is. At the start, one of the list whose number is another's folder gets the one where its own things are, or a new
  number; a new vault never gets a folder that exists; and removing one with its versions deletes its `v-<identity>`, and the rest of the
  folder only if nothing of another vault's is in it (`vplace.c` `folders_right`, `versions_gone`; `build/vplaces-test`).
- **What is kept of a vault is found wherever it is.** When a vault is added, or put in the principal's place with *Open Another…*, and at each start for the
  ones of the list, its `v-<identity>` is looked for in every `others/<number>/` that is nobody's in the list, as well as beside the principal's. All of them are
  joined, none is chosen: each change that waits and each version keeps its place, with another name if two had the same (`bring`). For the versions that is so
  until the next save, which keeps the newest four of all of them, as always.
- **A file that doesn't say who it is.** Another program made it and LordOS never saved it, so the identity it was given is only in LordOS's folder, and the next
  time it is added it would be another one. It is known by its root group, which is written beside what is kept (`ways`). A copy of the file has that root group
  too, so two are never joined in silence (`vplace.c` `kin`):
  - The file is, byte for byte, the last version that LordOS saw of it: it is that vault, with all that was kept.
  - It isn't, and there are changes that wait: they come along, apart. A bar over the list says so: if it is that vault, *Join* puts them in; if it is another
    copy, they are left as they are, and the bar stays while they wait (`vkdbx.c` `op_join_kin`; `build/vkdbx-test whose`).
  - *Join* here rests only on the person's word, so nothing is measured against what the file was before (`kmap_join_said`). Nothing of either is taken away or
    put in the Trash: what differs, and what was deleted in one and is in the other, is asked item by item. The file that waited is kept as it was, encrypted, as
    `joined.kdbx` in the vault's own folder, until another save after that one has been read back.
  - One that is still in the list with another file is looked at too, but only when a vault is added.
  - A copy of one of the list that LordOS has never saved can't be told from a new one by what it says, only by what is in it: it is answered that it is a copy
    (section 7) and it isn't added. What waits for that vault stays in its folder and goes on being offered in the one of the list; nothing of it is lost.
  - It isn't, and nothing waits: the versions stay where they were, and nothing is asked. They are found when that file is as it was.
- **What waits of a vault that isn't in the list is told.** *Add a Vault* that is left halfway puts it back beside the principal's, and so does each start for the
  folders of numbers that aren't in the list, if it was lost. There the bar *Changes to … were never saved* says it (`waits_told`).
- **Another vault where the file of one of the list was** gets nothing, and gives nothing: what is kept of either stays where it is (`alien`).
- **Which file was made from the `.lvault` is written down.** When LordOS converts it, and has read the new file back, it writes that in `place`
  (`old-made`, with the new file's identity), in the same write that puts it in use. *Vault from before* can be deleted only with that line, and `lord-server`
  refuses it without. A `place` without the line, written by another version, isn't taken for a conversion:
  - With several vaults, both are in the list: the `.lvault` is still the principal, with its name, and the `.kdbx` is another one. Nothing offers to delete either.
  - With one, the `.kdbx` is the vault, as it was. Settings names the one from before, says that LordOS can't be sure that everything in it is also in the
    one in use, and has *Go Back…* and no *Delete* (`tests/vault_upgrade.sh`).
- **One of the list whose file was where the new one is now** leaves the list only when it is known that the file isn't its own any more. The start says its name, once,
  and how to have it back (`gone` in `vaults`; the request `told`). Added again from where it is now, it finds what was kept of it (`vlist_settle`).
- **`vaults` is written before `place`.** A power cut between the two leaves one twice, which the next start settles, and never one that is in neither
  (`build/vplaces-test`, killed at every step).
- **Leaving *Add a Vault* halfway never deletes what came along.** The folder made for it goes only if there is nothing waiting and no version in it (`holds`).
- **Removing a vault *with its versions* needs its file within reach.** If the disk isn't there, or the file is gone, is empty or isn't a `.kdbx`, those versions may
  be the last copies: the box isn't offered, and lord-server refuses it too (`no-file`). It isn't looked at whether the file is that same vault: that
  would take its password.
- **`.lvault`:** can only be the principal, and goes on as it is. The others are `.kdbx`.
- **Going back to 0.8.10.5:** it opens the principal as always, and doesn't look at `vaults` or `others/`. The other files are
  ordinary `.kdbx`: that version opens them one at a time with *Open Another…*, but doesn't protect them from other apps while
  they aren't the one open, and shows no names. The copy in the cloud stops being kept in step. A change that was waiting for
  a disk stays in `others/` until coming back; the page says to save it first. Coming back to the new version finds the list
  as it was, and what changed meanwhile is joined (KDBX 7).
- **`place` may name another file on the way back**, because *Open Another…* there makes the file it opens *the* vault. So
  `vaults` also has the principal's identity and file, and at each start, before any process, the two are compared. If `place`
  has the principal's identity, it is right, even at another path: it was moved. If it has the identity of one of the others,
  or one that isn't known, `place` goes back to the principal's file, and the other is, or becomes, one of the list, with its
  `v-<identity>/`. **The principal's own file with an identity that nobody in the list has is still the principal**: another computer gave it one, or the list
  couldn't be written that time. Two of the list never have one file, which wouldn't be read as a list at the next start: a list is read back before
  it takes the place of the one there is (`list_write`). If the principal's file isn't there, it is shown as missing, never replaced by the other. A vault without
  an identity yet is compared by its file.
- **With one vault, *Open Another…* stays and does what it does today.** With several it isn't there: *Add a Vault…* takes its
  place.
- **Backups:** the files and LordOS's folder are in the home and are copied, encrypted as they are. One on another disk is in
  a backup only if that disk is one of its sources: the vault's page says so.
- **Several folders to protect.** Today two are closed to Flatpak apps (the vault's and the one from before). Now it is a
  list: each vault's folder and its folder in `~/Cloud`. **At most 16 vaults.** If one can't be closed, no Flatpak app starts,
  as today, so it can't be used before it is known that it can. Folders to share, to lend and machines ask the same list. What
  a Flatpak app sees is decided when it starts: with one open, the sheet that adds a vault says to close it.

## 10. Inside

**One `lord-vault` for each open vault.** The one of today stays as it is, with everything it does: the principal, the session
keyring, the bus, safes, Mail's keys. Each of the others is another process of the same program that only knows how to do "one
`.kdbx`":

| It gets | The principal's | Each of the others |
|---|---|---|
| Its folder (Landlock) | `…/lordos/vault` | `…/lordos/vault/others/<number>`, nothing else |
| The vault's file | bytes, from `lord-server` | the same |
| Session bus, keyring, safes, Mail | yes | **no**: neither the descriptors nor the requests |
| The security key | the device's descriptor, when it is needed | the same, one process at a time: `lord-server` gives it to one and waits |

So nothing in `lord-vault` can read more than today, and the new ones can read less.

Why not all in one process: `vault.c`, `vkdbx.c`, `safevault.c` and `mailkeys.c` take "the main vault" for granted in dozens
of places, and changing them is the way to break the vault of somebody who only has one. And a `.kdbx` that comes from
somebody else (a shared one, from work) is read by our parser: in a process of its own, a mistake there finds only that
vault's keys. The cost is a few megabytes for each open vault, and up to 8 MiB of locked memory each. At most 8 open at once,
and a save waits for its turn to derive a key; an opening doesn't, as in 0.8.10.5.
A lock doesn't wait for that turn: *Lock All* and the screen's lock close each vault when what it is deriving at that moment ends, not
when the others end theirs. Until a vault says that it is closed, the list goes on saying that it is open. When a ninth is asked for,
one that is locked makes room; never one that has just been opened, even if `lord-server` hasn't heard it yet.

`lord-server` has a table of vaults instead of one record (`vplace.c`), sends each request to its process (`vclient.c`), and
never has a key. Passwords gets one channel for each open vault, asked with a closed operation that only that package has. Its
own code already works over "a channel": what changes is which one.

**An item on its way from one vault to another** goes through a pipe that `lord-server` makes and gives to both ends, after
the person's press. `lord-server` doesn't read it. The one that receives treats it as an import: bounds, and nothing taken for
granted.

**What somebody with the session can do.** As today, a program running as the person can copy the encrypted files, and can't
ask `lord-vault` for anything or read its memory. If it got to control `lord-server` itself, it would have what the *open*
vaults have: with several open, all of those; a locked one, never. That is the price of section 3's A, and the reason for each
clock and *Lock All*.

## 11. What needs approval

| | What | Needed for | Recommendation |
|---|---|---|---|
| **V1** | `lord-server` reads and saves each `.kdbx` of the list, not only one (K1), and protects each one's folder (K3) | everything | yes |
| **V2** | One `lord-vault` process for each open vault, with less access than today's | several open at once | yes |
| **V3** | Names, colours and icons outside the encryption, on this computer | the buttons at the start | yes |
| **V4** | An item goes from one `lord-vault` to another through a pipe, by the person's press | moving | yes |
| **V5** | A copy in one of the person's accounts, both ways | section 8 | yes, in a stage of its own |
| **V6** | Terminal and apps fill from any open vault, and save in the one chosen | section 6 | yes |
| **V7** | A `.kdbx` opened from outside Passwords (a double click, *Open With*, `xdg-open`) brings up a question there | section 14 | yes |

**The text for `AGENTS.md`** (nothing goes in before the maintainer's yes):

> - **Several vaults (docs/PASSWORDS-VAULTS.md):**
>   - **V1, instead of K1's "that one file":** `lord-server` reads and saves the `.kdbx` files of the person's list, at most
>     16, already encrypted. A file enters that list only when the person chooses it in the system's dialog opened by
>     Passwords (K2), or creates it there. It never has a key, and never opens another file of those folders. K3, the Flatpak
>     rule and K6 hold for each one. Adding a file, or updating LordOS, never writes in it.
>   - **V2, instead of "one per session":** the session has the principal's `lord-vault` and one more for each other open
>     vault, at most 8 in all. The others are started by `vclient.c` with the same fixed path and sandbox, and get: the
>     control channel, their own folder `~/.local/share/lordos/vault/others/<number>`, and their vault's bytes; `/dev/hidrawN`
>     only through the existing `usb` permission, one process at a time. Never the session bus, the keyring, the session
>     password, safes, Mail's keys, or another vault's folder. Each vault has its own ways to open and its own clock: never a
>     shared key, a master password, or one vault opening another.
>   - The channel to a vault is given by one closed broker operation, only to the system's `passwords` package. It, the list
>     of vaults, and everything of V4 and V5 are in `hands_native_guard`: Hands, Alma, `lordos-mcp` and other apps never get a
>     vault, its name, or its state.
>   - **V3:** names, colours and icons are kept outside the encryption in LordOS's own vault folder. Never in logs, nor told
>     to other apps, except the vault's name beside an item the person is offered to fill or save (V6).
>   - **V4:** an item moves or is copied between two open vaults only by the person's own action, through a pipe `lord-server`
>     makes and never reads. The source deletes it only after the destination has saved it and read it back.
>   - **V5, the copy in an account:** per vault, off until the person chooses the account. `lord-server` sends and brings that
>     one object with `operations/stat`, `operations/list` (that folder, names only) and `operations/copyfile` of the closed
>     table: until now only inside one account, now also between `others/<number>/cloud/` (the principal's: `cloud/`) and that
>     object, both paths built in C. Never through the mount, never another local path, never a key file, and never knowingly
>     replacing a version it hasn't read: it looks right before sending (the limit is in 8.2). What is brought is given to that
>     vault's `lord-vault` as bytes and joined only if it is the same vault. It doesn't delete in the account. For choosing,
>     Passwords gets each account's name, address and state, by one more closed operation: never a token, a folder's list or a
>     path.
>   - **V6:** the Terminal's bars and `AutofillButton` list matches of the open vaults, without secrets, with the vault's
>     name; filling and saving are what they are today. A locked vault is neither opened nor mentioned.
>   - **V7:** besides K2's dialog, a file may be offered to Passwords by opening it while Passwords is the default app for `.kdbx`.
>     One native call of the shell, `lord.vault.offer(path)`, not available to isolated or Linux apps: `lord-server` applies K2's
>     checks of place, compares with the list by device and inode, and reads at most its first 12 bytes. Passwords gets the file's
>     name and folder as text and a one-use token (15 minutes), or the number of the listed vault; never a path. It only brings up a
>     question: contents are read, and the file enters the list, only after the person answers there and its own password, key file or
>     security key opened it. Nothing is written in it. The call and the answer are in `hands_native_guard` and refused on a remote
>     viewer's input. No name or path goes to a log.

**No new power for:** `lord-vault` (it still gets bytes and descriptors, and has no network), root, rclone's service (it runs
as the person, and it is only told of our own folder), other apps.

## 12. Stages

Each one can be released by itself, and each is reviewed (security and correctness) before the next.

| | What | Done when |
|---|---|---|
| **0** | `fix/kdbx-compat` in `main` (with it, the blank password with a key file, and files that stay 3.1) | its own table |
| **1** | V1, V2, V3: the list, the processes, the chooser, the switcher, add, create, remove, not there, lock all; several folders protected | **One vault:** the pictures of before and after are equal, and so are the bytes of the file and of `place`; every test of today passes unchanged. **Several:** adding, opening, looking, locking and removing leave the same SHA-256 (3.1 and 4.x files, of KeePassXC and KeePass; one with a blank password and a key file, one with the key file alone). Two open: killing one, locking one, and its clock, do nothing to the other. The other process can't open `others/<another>`, `login.lvault`, or connect to the bus. 0.8.10.5 → new → 0.8.10.5 → new, with a change in each, and once with *Open Another…* used in the old one |
| **2** | Each vault's settings; names, colours and icons in the file; its keys | A file changed here opens in the programs of stage 0's table with its name; one real security key in two vaults, removed from one, still opens the other |
| **3** | V4, and copies: this is a copy of…, joining | Moving cut at every step: in both or in one, never in none, 1,000 times; with attachments, history, passkeys; a copy is recognised, and another vault never joined |
| **4** | V6 | The Terminal and one app fill and save with one, two, and none open |
| **5** | V5 | Two computers, `keepassxc-cli` and the account, saving in turns and at once for an hour: nothing lost, and **with nobody changing anything it stops sending**. Every row of 8.2, first against a local WebDAV and a fake that cuts, delays and goes back; then with two real accounts of the verified list. Pulling the network at each step |

**Together with each:** every language, `CHANGELOG`, the paper, the site, and a check of the narrow window and right to left.

**Later:** the browser extension with several vaults; making another vault the principal (it means moving Mail's keys and the
safes' passwords: an explicit move, with both open); a vault inside a safe (K8); looking for copies by itself; two accounts
for one vault; reading the name KeePassXC keeps in the clear.

**Later: deleting the vault from before after comparing it.** For the one from before that can only be gone back to (section 9). *Delete…* would ask for that vault's
own password or key, and open it in its own `lord-vault`, which only reads. Every item, attachment, earlier version, one-time code and passkey in it is looked for in
the vault in use, by content and not by name. If everything is there, it says how many were compared and deletes it; if something isn't, it says which and offers to
copy it first, and nothing is deleted. The comparing is lord-vault's: Passwords only gets the names of what is missing, and lord-server the answer. Person-only,
as deleting is today. A file that can't be opened is never deleted from there.

**A conflict to settle elsewhere:** `docs/UNLOCK-METHODS.md`, on the branch `design/backup-jobs-keys`, has "security key only"
and "password *and* security key" for vaults. Other programs would open such a file with the recovery key only. With the rule
of 2026-12-28 (compatible, always) those two can't be what is offered first, and should say it before.

## 13. Not verified

- What isn't in section 14 hasn't been built or measured. The approved pictures are the real theme and controls with made-up data.
- What the other programs do with each field is `fix/kdbx-compat`'s to measure. The windows of KeePassXC and KeePass and the
  phone programs hadn't been tried when this was written (KDBX 13).
- **The providers:** which give a hash with `operations/stat`, how long a change takes to be seen, how often they can be
  asked. iCloud Drive through rclone asks to sign in again now and then ([CLOUD.md](CLOUD.md)), so a vault there would be
  *Waiting* until it is done.
- **The mount is a second writer.** The same object is in `~/Cloud`, and a change made there by hand waits in rclone's queue.
  The folder is closed to LordOS's apps (8.3), but not to a program outside them. After sending, the mount has to be told to
  forget what it had (`vfs/forget`, already in the closed table), and before sending, its queue looked at. To be tested.
- `copyfile` with a file that has the same size and time as the one there: rclone may take it for the same and not send it. It
  has to be told not to, and tested.

[1] KeePass's schema of the format's XML, `Meta/Color`: https://keepass.info/help/download/KDBX_XML.xsd

## 14. What is built

**Stages 1 and 2**, in the working tree of 0.8.10.6.

| Piece | Where |
|---|---|
| The list: read strictly, written whole, with the one from before | `vlist.c` |
| Each vault's place, record and folder; the list against `place` at each start | `vplace.c` |
| A process for each open vault, the eight, the lock clocks, a turn for the derivation of a save | `vclient.c`, `vault.c` |
| What Passwords can ask for them | `brokervaults.c`: one operation, `BOP_VAULTS`, with fixed verbs |
| Every vault's folder kept from other apps | `fsops.c`, `apps.c` |
| What is on the screen | `apps/passwords/Vaults.jsx` |
| The name, colour and icon in the file, and joined when two computers change them | `kdbxmap.c` (`KLook`), `vkdbx.c` |
| Each vault's settings; the 3.1 line and *Convert…* | `VaultsSettings`, `Settings.jsx` |

**What differs from the text above, and why:**

- *Several folders to protect* says "its folder in `~/Cloud`": there is none, because the copy in an account never goes through
  the mount (section 8).
- Isolation is what section 10's table says: another vault's process can't reach any other folder. The principal's folder has
  `others/` inside, so **the principal's process can read the others' folders**, which only have encrypted files and records.
- "One closed operation" is one with several fixed verbs (list, open, add, name, remove, lock). The security key's operation and
  the secret fields' also take a vault's number, and only of one that window was given.
- *Name, colour and icon* go in the file together, by the one who changed them last. The format's own field for the file's colour,
  `Color`, isn't written: whether the others keep it wasn't measured.
- A vault's process ends when it is locked and no window shows it. The next time it starts, changing how it opens asks for its
  own password again.
- With one vault, one thing changes besides the menu item: in a window narrower than 720 points the row with the ways to unlock
  was wider than the window (picture 06), and is now a menu. Everything else is the same to the pixel, except the clock.

**What one vault's process can't do to another, inside `lord-server`:**

- *The protected files.* Which place in the table is whose is known only in `fsops.c`, by the vault's number
  (`fsops_protect_vault`). When another theme loads, or the list can't be read or isn't there, nothing already protected is let go.
- *Links.* Another vault's process writes in its own folder, so what is in there isn't trusted: every folder is reached from
  LordOS's own, one component at a time, and no link is followed.
- *Whose it is.* The identity in its file is written down in the list (`in-file 1`) and never changes from then on. Until the file
  has one, the one given here can give way once: the same file, without an identity, added on two computers in step, takes the
  one that reached the file first. Never one that another vault of the list has, nor one something is kept
  under in another's folder. The versions kept under the first go with it, and once it is written down there is no second time.
- *What it says.* Each message is read by itself, is exactly one JSON object or is replaced by an error, and carries the number of
  the channel it came by (`ui/vaultch.c`). An answer is taken only from the vault that was asked (`sdk/vaultwire.js`).

**Tests.** `build/vlist-test`, `build/vplaces-test` (the list, the way back, folders and moves), `build/vaults-e2e` (real
`lord-vault` processes: files of KeePassXC and KeePass without a byte changed, one killed or locked and the others as they were, sixteen
and eight), `build/probe/vaults-e2e` (what a process can reach under its real sandbox), `build/vaultch-test` and
`tests/vaultwire_test.mjs` (a process that lies), `tests/vault_upgrade.sh` (the released
0.8.10.5 and this version in turns over the same home, `.kdbx` and `.lvault`), `tests/passwords_vaults_scene`.

**Not tried:** a real security key added to two vaults.

**Stage 3** (`feat/vault-move`): moving and copying items, and joining a copy found when adding it.

| Piece | Where |
|---|---|
| Giving, taking and deleting | `vmove.c`: `move-give`, `move-take`, `move-drop` |
| The pipe between two open vaults | `vc_move_pipe` (`vclient.c`); the verb `pipe` of `BOP_VAULTS` |
| An item out of one document and into another | `kmap_bring`, `kmap_sum` (`kdbxmap.c`) |
| The sheet, several at once (Ctrl or Shift), the copy | `apps/passwords/Move.jsx` |

- **The order.** The source packs the items in a small KDBX with a key made for that one time, and writes it in the pipe. The
  destination reads it, saves, opens its own file again and looks for the items there. It answers with a sum of what each one says.
  Only then is the source asked to delete, and it deletes an item only if it gave it through that pipe and it still has the same
  sum: one edited meanwhile stays. So a cut leaves it in both or where it was, and the sheet says so.
- **Moving again after a cut doesn't make a second one.** The id at the destination comes from the vault, the item and what it
  says, so the same item finds itself there. A copy gets a new id each time the sheet is opened, and the same one if that sheet
  tries again.
- **An item deleted for good there and moved again gets another id.** The first one is in that file's `DeletedObjects`, and another computer or another program
  would take the item away when it joins the two. The next id is made of the same things and a number, so a cut still finds it.
- **In the Trash isn't arrived.** If the save joined what another computer did and the item came out in the Trash, the source keeps its own (`different`).
- **`{REF:…}`.** In a file of another program a field can take its text from another entry, by its UUID. The item has another UUID in the other vault, so the ones that
  look for it won't find it. `lord-vault` counts them (`kmap_refs`, without the Trash) and gives nothing until the sheet has said how many and which, and the button is
  pressed again. The same if the item that goes, or is copied, takes a field from another. Only references by UUID are counted: one by title or by user name isn't.
- **Neither one waits for the other.** The pipe is one more thing the process's loop listens to, so "lock all", the auto-lock or
  suspending are heard in the middle of a transfer: it ends there, what had come is wiped, and the vault locks. The whole transfer
  has 60 seconds from the request, however little by little the other side sends.
- **What goes:** fields, one-time codes, passkeys, attachments, history, dates, tags and the fields of other programs. The category
  is found by name, or made; one of a safe, an e-mail key and what is in the Trash stay.
- **Everything, or it stays.** The sum covers what Passwords doesn't show too: a passkey's fields, the icon, the expiry date, Auto-Type,
  another program's data and elements nobody knows, also in each previous version (`kmap_rest`). What came is compared with what is
  read back from the disk, and what is about to go with both. A vault that lost something can't make the source delete.
- **To an earlier `.lvault`.** It has no place for those things, so before anything is saved the sheet says which ones it can't hold,
  and offers a copy without them, never a move. Converting that vault first takes them all. An item over what an `.lvault` can read
  back (512 fields, 128 tags, 64 attachments) isn't even copied: that vault wouldn't open again.
- **The parcel's header is only what `pack` writes.** It is compared with one made at that moment, except for what is random in it,
  before deriving anything: one that asks for another derivation is "corrupt".
- **Another vault opened in its place.** Locking, closing or changing the vault ends the transfer, and each step checks that it is
  still the vault it was asked of (`Vault.gen`, which a save or a merge doesn't change).
- **The destination can't write its file** (disk full, or not there): the item is in both and the sheet says it waits.
- **It asks for less.** When the source needs a key and the destination opens with a password alone, the sheet says so before moving.
- `lord-server` makes the pipe and gives an end to each, and keeps none. The content goes from one process to the other.
- **Not here:** a note for a destination that is shared or in the cloud. A vault can't be in either place yet: that comes with
  the copy in the cloud (section 8).

**Its tests.** `build/probe/vmove-e2e` moves items between real `lord-vault` processes, `.kdbx` and `.lvault`, and kills one or
both at each step or at a random moment (120 cuts; a number after it asks for others). It also has one that gives or takes a byte at a time, or
half and no more: the other gives up in time, and with everything locked in the middle both are closed in hundredths of a second. In `vkdbx-test`, the part `move` makes
memory run out at the allocations along the way and the disk fail at each step, and gives it 400 spoiled parcels. The part `whole` moves
14 items made as another program would, each with something Passwords doesn't show, to a `.kdbx` and to an `.lvault`; gives parcels
that ask for another derivation; and opens another file in the middle of a transfer.

**A `.kdbx` opened from outside** (V7, `feat/vault-open`).

| Piece | Where |
|---|---|
| What the file is: listed, one that could be added, or why not | `vplace_offer` (`vplace.c`), `lord.vault.offer` (`js_vault.c`) |
| Who asks for it | `sdk/vaultopen.js`, from Files, the desktop, Spotlight and `openFileWithApps` (`xdg-open`, other apps, Hands) |
| The question | `AddVault` with that file (`Vaults.jsx`); with no vault yet, the welcome screen (`Lock.jsx`) |
| The row in Settings → Default Apps | `sdk/defaults.js`; for Linux apps, `packaging/desktop/open/lordos-passwords.desktop` |

- **It only asks.** The app gets the name, the folder as text and a token. Anything done with that token (reading the file's contents,
  putting it in the list) is refused while somebody watches or controls the screen from another computer, or an agent is acting; a file chosen in the dialog
  isn't affected. The call itself refuses an agent, and with a viewer it says only that.
- **One question at a time.** Another file waits for its turn (five at most), and the same one twice is one question. Two opened at once,
  or while Passwords starts, both reach it: each opening brings the last ones too.
- **The ways to open** in this sheet, and in *Add a Vault… → Open a .kdbx File*, are the file's own: password, key file, both, or a security key
  that file already has. The recovery key is only in the welcome screen. Cancel leaves
  nothing in the list.
- **With only the vault of always,** the question is about the file, not about that vault's name: once the file is added, it takes the name
  proposed for it, which can be changed in the list.
- **A name that another vault has** isn't taken here: the one offered is the file's, with a number if it is in use. The names on the
  screen lose control characters and the marks that change the direction of the text.
- **The answers that aren't a question:** it is gone, empty, too big, not a `.kdbx`, the older `.kdb` (KeePass 1), in the cloud, on the network, in the Trash,
  in a safe, in a hidden, shared or temporary folder, loose in the home, or the list is full. A loose one isn't moved from here: only
  one chosen in the dialog is, because another file may arrive while the person answers.
- **Another program chosen** in Settings opens the file as any other, and Passwords isn't told. One that is only installed doesn't
  take it: *Automatic* is Passwords.

**Its tests.** `build/vplaces-test` (each answer, nothing written or dated, a viewer), `tests/defaults_opener_test.mjs` (the path isn't given; an
agent; the default changed and back), `tests/passwords_vaults_scene` (31 to 35), `tests/settings_defaults_scene`, `build/defaults-test` (the choice in the person's file), and
`tests/passwords_offer_scene`: two files opened while Passwords isn't running, with the real isolated Passwords, broker and `lord-vault`.

**Stage 4 (V6): the Terminal's bars and the 🔑 button over the open vaults** (`feat/vault-fill-any`).

| Piece | Where |
|---|---|
| The items of every open vault in one answer, without secrets | `vfill.c`, `lord.vault.fillList()` (`js_vault.c`) |
| A secret asked of one vault by its number, or saved in it | `vc_request_private_of` (`vclient.c`); `termfill_start_in` and `termfill_save_in` (`termfill.c`); `secvault_entry_of` and `secvault_entry_save_of` (`secvault.c`) |
| Order, names, where to save | `sdk/vaultfill.js` (pure logic) |
| What is on the screen | `AutofillButton`, `SaveLoginOffer`, `VaultTag`, `VaultPick` (`sdk/vault.js`); `apps/terminal/SecretBar.jsx`, `SaveBar.jsx` |

- **With one vault in the list `fillList` answers 0**, and everything goes the way it did, call by call: an `.lvault` that hasn't been converted too. With several in
  the list the new way is used, and **the vault is always named, also with a single one open**: beside each item, and in *Save in*. The one open may not be the first.
- **The list has no secret.** Each open vault's process is asked `{"op":"list","look":true}`; `look` says that this isn't using the vault, so its auto-lock clock
  isn't renewed. An older `lord-vault` doesn't know the member and answers as always. Of each item only its id, category, title, user name, address and host are taken;
  control characters and the marks that change the direction of the text are taken out. At most 20,000 items and 8 MB of each vault.
- **Nothing waits.** Each vault has 3 seconds. One that hasn't answered is in `late` and is named with its reason; one that locks meanwhile is left out as if it had
  been locked before.
- **The vault's number travels with the item**, and `lord-server` puts it, not the vault's process. A number that isn't in the list, or of a vault that is locked, is an error that is
  said: it never becomes the principal. The opening the list was of travels too (`open` in `fillList`): a press on a list of before the vault was locked asks nothing. The answer of a vault that was locked, removed, or whose process was replaced while it was asked is wiped and dropped, even if
  it was opened again (`vc_vault_open` says which opening it is).
- **Only for the person at this computer.** While somebody sees or controls the screen from another computer, and for a field that isn't one of `lord-server`'s own
  (docs/TEXT-INPUT-SECRET.md), only the principal is offered, as before. That is looked at when the person presses and again when the vault
  answers, in `termfill.c` and in `secvault.c`: what comes for somebody else to see is wiped, and the reason is said (`watched`), which isn't "locked". The bars, the 🔑 list, the offer and
  the chooser are drawn `protected`: black for a viewer, a screenshot, a recording and a shared screen, while the person goes on seeing them. A list that is open when
  a viewer connects, or an app shares the screen, closes, and it says why there are fewer when the principal's is opened then. An offer to save that had several waits, with *Save* off and the reason said,
  until they leave: it never turns into one that saves in the principal. The vault that was chosen is the one chosen then; if it was locked meanwhile, none is. An agent acting is refused, isolated apps don't have the call, and the names are drawn under
  `handsDeny="never"`, so they aren't in what an agent reads.
- **Two open vaults with one name** get a number by their order in the list ("Personal", "Personal 2"), in the bars, the button and the chooser. Passwords' own screens
  don't do it yet.
- **`lord-server` couldn't look** (`openVaults()` tries twice) isn't "one vault": it is said, with a way to try again, and nothing is chosen.
- **A fill without an answer** ends at 15 s (10 s into a field) and is said, with the vault's name. What comes later isn't written: by then the program may be asking for something else.
- **Saving.** `lord-server` keeps the value until the vault answers that it was saved. In the Terminal that is inside the 60 s of always, and it is wiped when it is
  saved, on *Not Now*, at the time limit, at the screen's lock and when the tab closes. The one saved in is written down as the one to offer first (`save` in the list). If the
  chosen one was locked, the bar says it, no other is chosen for the person, and it comes back chosen if it is unlocked
  (looked at every two seconds: for the Terminal's minute, or for ten minutes in a sign-in).
- **An offer to save is one item.** Its id is made at random once, in `termfill.c` for the Terminal (128 bits of `getrandom`) and by `lord.vault.itemId()` for a sign-in (`js_vault.c`, the same `getrandom`: a number and nothing else), and goes with the entry each
  time it is sent: `lord-vault` writes over the item with that id, so sending it again never makes a second one.
- **A save without an answer yet** isn't told as failed: `lord-vault` gives a slow disk a minute. After 15 s in the Terminal (`late` in the "saved" event) and 10 s in a sign-in, it
  is said that the vault hasn't answered and that the password may be saved; it can be sent again, or to another vault, and then it is said that it may be in both. When that one doesn't answer either, each is
  said (`hang` in `saveStep` is a list): none is forgotten because of the next. `lord-server`'s main loop wakes in time to say it (`brokerkr_wait`), also when nothing moves on the screen. The answer
  is waited for up to 100 s and counts whenever it comes. A process that ends without a word is told the same way. While it is on its way and that hasn't been said, it isn't sent
  to another. A sign-in with a single vault goes the same way: `lord-server` never stands still for a save.
- **The "saved" event says whose it is**: the offer's token, the vault and the word. An answer to an offer that isn't on the screen changes nothing in the one that is; it is a notice
  with its own title.

**Its tests.** `tests/vault_fill_model_test.mjs`; `build/vfill-test` (order, limits, one that doesn't answer, one that locks while it is asked, an answer made to do harm);
`build/vfill-e2e` (two and three real `lord-vault`s, `.kdbx` and `.lvault`: each secret comes from its own vault, though the ids are the same in all);
`tests/vault_fill_scene` (the real Terminal and natives with one vault open of three); `tests/vault_fill_still_scene` (a real `lord-vault` stopped and every timer of the shell held: `lord-server` wakes by itself to say it hasn't answered); `tests/vault_fill_pictures_scene` (every message and choice, with made-up vaults) and
`tests/vault_fill_wait_scene` (one open of several, no answer, somebody who comes to look, another offer's answer). `build/vfill-e2e` also stops a vault's process to see what is said without an answer, that
the item is there once, and that a late password isn't written; and has somebody come to look between the press and the answer.

**Not tried:** two vaults open at once in the real desktop with their real processes and the screen, all together: the end-to-end test does it without the screen, and the scene
with the screen has made-up vaults.
