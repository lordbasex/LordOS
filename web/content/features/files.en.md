## The short version

Files is LordOS's own file browser. It has tabs, four views (icons, list, columns and gallery), Quick Preview with the Space bar, the Trash, tags, search, archives you can open like folders, the computers and shared folders on your network, remote folders over SFTP, FTP and WebDAV, and your cloud accounts. Every change to the disk goes through `lord.fs`, which writes only in your home folder and your own disks.

[[shot:0]]

## Two panes side by side (since 0.8.10.3)

Press **F3**, or choose **View → Split View**, and the window shows two panes side by side. Each pane has its own folder, its own Back and Forward, its own view and its own selection. A strip above each pane names its folder, and the pane you are working in is underlined in the accent colour.

- **Tab** moves to the other pane and back. **Shift+Tab** takes you to the window's buttons and fields, and Tab then walks through them as usual. A click anywhere in the other pane does the same, and the item you clicked is selected, ready to drag.
- **Drag** files from one pane onto the other, or onto a folder inside it. As anywhere in Files, a drag moves and a drag with ⌥ copies. Since 0.8.10.5, onto another disk (a USB stick, a network folder, the cloud) a drag copies, and Shift moves.
- **F5** copies the selection into the other pane's folder and **F6** moves it there. Both are also in the Edit menu and in a file's right-click menu, next to **Open in Other Pane** for a folder. If a name is already taken, Files asks, as it always does.
- Each window keeps its own split.
- In a narrow window, such as a Workspaces tile, the panes go one above the other.
- In right-to-left languages the panes swap sides, and their text keeps to the right.
- Each theme's menu bar shows the new items. A theme that redraws Files with an app skin can toggle and switch the panes through the same actions.

Copies and moves between the panes use the same copy engine as a drag, so they come with its checks: a folder Files only browses says why it can't change, and the other pane must show a real folder. The Recents, the Trash, the Network page and the inside of an archive are not folders you can copy into.

[[shot:1]]

## A safe for private files (since 0.8.10.5)

A safe is one encrypted file that opens as a disk in Files. Right-click in a folder and choose **New Safe…**, or use **Safes** in Passwords.

- **Opens with** a password, a FIDO2 security key, or both. You also get a recovery key: LordOS keeps no copy of it, so without any of the three nobody can open the safe.
- **Safe Settings** (*in development, after 0.8.10.5*): one window for what opens the safe, when it closes, its name and place, and its copies. You can go from the password to a security key, or to either one, step by step: the old way is removed last, once the new one has opened the safe. If you lose the recovery key, you can make a new one there. When you take out the key that opened it, LordOS asks whether to close the safe, or does what you chose. What opens a safe is changed only at the computer itself, never by an AI agent or from a remote desktop.
- **Closes** with ⏏, always when you sign out, and when the computer sleeps. If you choose it for that safe, also when the screen locks or after 5, 15 or 60 minutes without use. If a program has a file open, the safe stays open and says which program it is. Signing out closes it anyway.
- **It isn't tied to LordOS.** It is a standard LUKS2 image (AES-256, with ext4 inside), and any Linux with `cryptsetup` opens it with your password.
- **"Up to" is the most it can hold.** On the computer's own disks and on ext4, Btrfs or XFS sticks, the file takes only what you put in. On FAT32 and exFAT, as most USB sticks come, it takes the whole size from the start. *In development, after 0.8.10.5:* the file is only as long as what it holds, a few hundred MB for a new one, and grows as you fill it, on any disk, also on FAT32 and exFAT, as most USB sticks come. Copying it to another disk or to a cloud takes what is in it, not its maximum. After you delete a lot, **Make It Smaller…** makes a shorter copy beside it and compares every file. On a slow stick, a large copy pauses for some seconds now and then while the file grows, and LordOS says so.
- **What is inside stays inside:** no thumbnails, Recents or clipboard history of it are kept outside, and LordOS's own logs don't name its files.
- **Backups skip a safe while it is open** and say so, so close it from time to time.

What it doesn't do:

- **While it is open, it protects nothing from the programs you run.** They can read it like any other disk, and so can an administrator. Open it only for as long as you need it.
- **Removing a password isn't a new lock.** An older copy of the file still opens with the password you removed. If a password or a key was lost, make a new safe and move everything to it.
- **It hides what is in it, but doesn't prove that nobody changed the closed file.**
- It can't be opened from a network or cloud folder, or from inside another safe.

It was tried in virtual machines, 40 power cuts included, with a security key made in software. One real security key, without a PIN, was then tried by hand and works. **A PIN on a real key, a second key, a real sleep and arm64 haven't been tried yet.**

## Copies that tell the truth (since 0.8.10.5)

- **Dragging to another disk copies.** On the same disk it moves, as always. The **+** by the pointer says which one it will be; ⌥ always copies and Shift always moves.
- **The progress is real.** On a disk you plug in, the bar follows what is written, and cancelling takes seconds instead of minutes.
- **A copy that can't work is refused before it starts:** a file of 4 GB or more on a FAT32 disk, or not enough room, with the sizes.
- **An error stays on screen** until you put it away.
- **A move to another disk deletes the original only when the copy is really on that disk.** Network folders and the cloud aren't waited for.

**In 0.8.10.4-beta and earlier, copy to a USB stick instead of moving.** Those versions delete the original while part of the copy can still be in memory, so a stick pulled out too soon can lose both. Copy, eject the stick, and only then delete the original.

## Keys, Refresh and the cloud (since 0.8.10.5)

- **The keys follow what you see.** The arrows, Shift, Home, End and Shift + click go over the rows on the screen, inside an unfolded folder too, and the item they reach stays in sight. In 0.8.10.4-beta and earlier, Shift+↓ inside an unfolded folder could select a folder you didn't choose. (#600)
- **Refresh**, ↻ next to New Folder or **F5**, lists the folder again now: for what another computer has just put in a network or cloud folder. With the split view on, F5 still copies to the other pane. Servers opened with sftp, ftp or WebDAV show it within about 15 seconds. One case takes longer: a file made on the server of a network share itself, up to a minute. (#602)
- **In a cloud account, green means "kept on this computer".** A copy that can be freed at any time has a grey check. When you stop keeping something, Files says how much is still here and offers **Free Up Space**. (#598)
- **Saving to a slow disk doesn't stop the desktop,** and apps say "saved" only when the file is on the disk. The same goes for exporting a picture, a recording, a PDF or a mail.

## How it stays safe

Files never runs a command. Copies, moves, renames and the Trash are `lord.fs` calls checked in `lord-server`, which refuses the folders the system reads to launch or install something. The split view adds no new permission: the second pane uses the same calls as the first.
