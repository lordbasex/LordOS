---
title: Backups
app: backup
section: apps
order: 44
keywords: backup, restore, time machine, recover files
---
# Backups

Automatic backups of your home folder.

## Getting started

1. In the app's **Settings** choose the **destination**: an external disk (ideally ext4) or a
   folder. Backups are stored in `LordOS-Backups`.
2. Choose the **frequency**: hourly, daily, weekly or manual.
3. **Back up now** makes the first one.

## How it works

- Each backup is a full snapshot of your home folder at that moment, but **only takes the space of
  what changed**: files identical to the previous backup are not stored again.
- **Kept:** every backup from the last 24 hours, one per day for the last month and one per week
  before that. If the disk fills up, the oldest ones are deleted.
- **It doesn't slow the desktop down:** it runs at the lowest processor and disk priority, and
  pauses by itself when the computer is on battery (this can be turned off).
- If it is interrupted (the disk is unplugged, the computer shuts down), the next one continues
  where it left off.
- **Exclusions:** folders you don't want backed up. Cache and Trash are never copied.
- **Encrypted backups are checked** each time you unlock them. If the app says that some aren't protected (versions up to
  0.8.10.4 could leave them so), make a new backup, restore from the ones it names what you need, and delete them.
  A restore leaves out the files that weren't protected and offers to recover them into a separate folder: look at them before
  you use them.
- **Safes:** one that is open isn't copied, because it is a disk in use. The app says which ones, and when each was last
  copied. Close it before the next backup. What is inside an open safe isn't in the backup either.
- It runs as your user: no administrator password needed.

## Restoring

In **Backups** choose the date and browse as in Files. You can **restore** a file, a folder or
**everything**. If the file already exists, both are kept (with “(restored)” in the name), unless
you choose to replace. An open safe is never replaced: the restored one goes next to it.

When it finishes, a [notification](help:notifications) tells you how it went.

Backups can be encrypted with a passphrase: **Settings → Encryption**, before the first backup on that destination.
