---
title: Backups
app: backup
section: apps
order: 44
keywords: backup, restore, time machine, recover files, job, destination, external disk, schedule, encrypt, passphrase
---
# Backups

Copies your home folder, or the parts of it you choose, to one or more disks, by itself.

## Jobs and destinations

A **job** says what is copied and where. The first one, *Personal*, copies your whole home folder. You can have others: one for your
work, one for your photos. If you already used Backups, your backups are that first job, with the same disk and the same schedule.

A **destination** is a disk or a folder where a job is stored. One job can have several, and each has its own schedule. In each one you
can store everything the job has or only some folders and files.

## Getting started

1. In **Jobs**, press **+ Add Destination…** and choose a disk (ideally an external one with ext4) or a folder of another disk.
2. Choose **how often**: every hour, every day, every week or by hand. Every day and every week can have a time. If the computer is off
   at that time, the backup is made when you turn it on.
3. Choose whether the backups open **without a passphrase** or **with a passphrase**.
4. **Back Up Everything Now** makes the first one.

For another job, press **+ New Job…**: first what is copied, then where.

If you only have one destination, the app reminds you: when that disk breaks or gets lost, that backup goes with it. It also warns you
about a destination on the same disk as your files.

## How it works

- Each backup is a full snapshot of what the job copies at that moment, but **only takes the space of what changed**: files
  identical to the previous backup are not stored again. They are in `LordOS-Backups`, on each disk.
- **Each destination is copied by itself**, one at a time. If a disk isn't connected, is full or fails, the others go on. If it stops
  answering in the middle of a backup, the others wait for it, and the app says so.
- **Kept, in each destination:** every backup from the last 24 hours, one per day for the last month and one per week before
  that. If the disk fills up, the oldest ones on it are deleted.
- **It doesn't slow the desktop down:** it runs at the lowest processor and disk priority, and pauses by itself when the computer is on
  battery (this can be turned off in **Settings**).
- If it is interrupted (the disk is unplugged, the computer shuts down), the next one continues where it left off.
- **What isn't copied:** in **Change…**, next to what the job copies, you choose the folders to leave out. Cache and Trash are never copied.
- **Folders of other disks:** in **Change…**, press **+ Add from another disk…** and choose folders or files. LordOS only reads them. If the disk isn't
  connected, the rest is copied and that folder keeps the copy it had; the app says so, and from which day it is. If a folder is suddenly empty, the
  app asks before believing it. When you restore and that disk isn't connected, you choose where to put it.
- **Safes:** one that is open isn't copied, because it is a disk in use. The app says which ones, and when each was last
  copied. Close it before the next backup. What is inside an open safe isn't in the backup either.
- It runs as your user: no administrator password needed.

**Remove Job…** and **Remove Destination…** stop the backups. The ones already made stay on their disks: nothing is deleted.

**If a disk already has backups**, of a job you removed or of another computer, its destination says so: press **See Them…**, choose them and press
**Go On With Them**. Then you can restore from them in **Restore**, and the new ones are added. If they have a passphrase, you need the one they were made
with. If they don't, go on with them only if you know where they come from: anybody who has had the disk could have changed them. On a new
computer, make a job, add that disk as its destination and do the same.

## Restoring

In **Restore** choose the job, the destination and the date, and browse as in Files. You can **restore** a file, a folder, several at
once or **everything**. If the file already exists, both are kept (with “(restored)” in the name), unless
you choose to replace. An open safe is never replaced: the restored one goes next to it.
If the backup also has folders of other disks, you find them at the top, in **From other disks**.

If you chose to store only some things in that destination, the app says so: what isn't there may be in another one.

When it finishes, a [notification](help:notifications) tells you how it went.

## With a passphrase

- It is chosen when you add the destination, or later in **Protection**, while it has no backups yet. Each destination has its own. If one
  already has backups without a passphrase, leave it without one, or add another folder of that disk as a destination.
- You type it **once per session**. Until then, nothing is copied there.
- **If you lose it, nobody can open those backups**, not even LordOS. Write it down somewhere safe.
- What is inside the files is encrypted. The names of files and folders can still be read.
- **They are checked** each time you unlock them. If the app says that some aren't protected (versions up to
  0.8.10.4 could leave them so), make a new backup, restore from the ones it names what you need, and delete them.
  A restore leaves out the files that weren't protected and offers to recover them into a separate folder: look at them before
  you use them.

## In the menu bar

In **Settings → Show in the menu bar**, a clock with a circular arrow shows each job, when it was last copied and what needs your attention.
From there you can back up everything now, pause or stop.
