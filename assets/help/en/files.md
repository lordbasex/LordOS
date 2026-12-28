---
title: Files
app: files
section: apps
order: 20
keywords: files, folders, trash, file manager, finder, compress, tags, safe, encrypted, vault
---
# Files

The file manager.

## Basics

- **Sidebar:** Recents, Applications, your folders (Desktop, Documents, Downloads, Music, Pictures,
  Videos), connected disks, tags and the Trash.
- **Views:** icons (❖1), list (❖2), columns (❖3) and gallery (❖4). You can also group by kind,
  date or size.
- **Tabs** (❖T) and **new windows** (❖N).
- **Quick Preview:** Space shows the image, text, PDF or video without opening it; the arrows move
  to the next one.
- **Properties** (❖I): size, location, dates, permissions and “Open with”.

## Working with files

- **Copy, cut and paste** (❖C, ❖X, Ctrl+V) and **drag** to another folder, the sidebar or a tab.
  Large copies run in the background, with progress at the bottom.
- **Dragging** moves on the same disk and copies onto another one (a USB stick, a network folder, the cloud): the + by the
  pointer means it copies. Hold ⌥ to copy, or Shift to move.
- **Rename:** Enter. **New folder:** ❖⇧N. **Duplicate:** ❖D.
- **Trash:** ❖⌫ or Delete. From the Trash you restore or delete for good.
- **Archives:** double-clicking a `.zip`, `.tar.gz`, `.7z`… opens it like a folder; right-click
  has “Extract here” and “Compress”.
- **Color tags:** right-click → a tag. They then show in the sidebar.
- **Refresh** (❖R, F5 or the ↻ next to New Folder): lists the folder again now, for what another computer has just put in a
  network or cloud folder. On a server opened with sftp, ftp or WebDAV it can take about 15 seconds.
- **Cloud folders:** a green check marks what is kept on this computer; a grey one, a copy that LordOS can remove when it needs
  room. When you stop keeping something, LordOS offers **Free Up Space** for the copies still here; what hasn't gone up yet stays.
- **Hidden files:** ❖⇧. shows them.

## Safes

A **safe** is an encrypted file that opens as a disk in Files. Right-click in a folder → **New Safe…**, or use **Safes** in
Passwords.

- It opens with a password, a security key or its **recovery key**. LordOS keeps no copy of that key: write it down. Without
  any of the three, nobody can open the safe.
- **It closes** with ⏏, when you sign out and when the computer sleeps. You can also have it close when the screen locks or
  after a time without use.
- While it is open, the programs you run can read it like any other disk.
- Close it before a backup: an open safe isn't copied.

## Shortcuts

| Shortcut | What it does |
|---|---|
| ❖[ · ❖] · ❖↑ | Back · forward · enclosing folder |
| ❖↓ or double-click | Open |
| ❖A | Select all |
| ⇧click · ❖click | Select a range · add to selection |

Apps can only write to your home folder and to the disks you connect.
