**Since 0.8.0; the Advanced mode and Disks' resizing since 0.8.10; Advanced on a blank disk and on cfdisk, fdisk or sfdisk tables since 0.8.10.1.**

## The short version

The live ISO starts LordOS from a USB stick without touching your disks, and its installer puts it on a disk when you are ready. You choose how: erase a whole disk, add LordOS beside what is already there, or, since 0.8.10, open **Advanced** and decide every partition yourself. Whatever you choose, the installer first shows the exact list of what it will write, in order, and writes nothing until you press Install and confirm.

Think of a removal company that walks through the house with you first: it writes down which rooms stay as they are, which get emptied, and what goes where, and you sign that list before a single box moves.

## Three ways to install

- **Erase the disk.** LordOS takes the whole disk. You confirm it, with the disk named, before anything is written.
- **Beside what is there.** LordOS goes into the disk's largest free space as a new partition, and every existing partition stays exactly as it was. Since 0.8.8 on a computer started through UEFI; since 0.8.10, also on one started in **Legacy BIOS** mode, on a GPT disk: GRUB then goes in the disk's first sector and a 1 MB BIOS boot partition, and both are saved first and put back if anything fails. Since 0.8.10.3, on UEFI: a copy of LordOS's boot loader also goes to the firmware's fallback folder `EFI/BOOT`, only when that folder doesn't exist, so the computer still starts LordOS if its boot entry is lost; another system's `EFI/BOOT` is never touched.
- **Advanced** (since 0.8.10). You choose which partitions LordOS uses, deletes, formats or creates.

## Advanced: start from a template, change anything

Advanced can start from a template that fills the list for the space you chose (a free region, a partition, or the whole disk):

- **Simple**: `/` uses all the space, with a swap file.
- **Separate /home**: `/` for the system, `/home` for your files, and swap.
- **Server**: `/`, swap, `/var/log`, `/home` and `/var/lib` on their own partitions.

Or start with an empty list. Either way, every row can then be changed: its size, its mount point (from a fixed list: `/`, `/boot`, `/boot/efi`, `/home`, `/var`, `/var/lib`, `/var/log`, `/srv`, `/opt`, swap and BIOS boot), its file system (**ext4**, **XFS** or **Btrfs**, each with a one-line note), whether an existing `/home` keeps its files. A template is only a way of filling the list: what is sent is an ordinary plan, and the part of the installer that runs as root checks it like any other.

## A blank disk, and tables from other tools

Since 0.8.10.1, a **blank disk** (a new disk, or a new virtual machine's, shown as "empty (no partitions)") gets Advanced and its templates too, not only Erase. The installer starts from a new GPT partition table (never MBR) with the whole disk free, adds the EFI partition on UEFI or the small BIOS boot partition on Legacy BIOS, and writes the table and the partitions in one step. The root side checks first that the disk really is blank, and if anything fails it leaves the disk blank again.

Also since 0.8.10.1, disks partitioned with **cfdisk, fdisk or sfdisk** are accepted (GitHub [#361](https://github.com/lordbasex/LordOS/issues/361)): they were refused as "the partition table has problems". The check is as strict as before for everything else, and when a table really isn't sound the installer now says which check failed: the disk can't be read, a header is damaged, the disk was enlarged after partitioning, and so on. A FAT partition whose type was left as "Linux filesystem" (cfdisk's default) is named as the problem: change its type to **EFI System** in your partitioning tool and open the installer again.

## Which Intel Macs (in development)

The next version, after 0.8.10.5-beta, aims to work on most Intel Macs with a 64-bit processor, from 2006 to 2020 and without a T2 chip. **Nobody has tried most of them.** Of 115 models, we have tried none on a real Mac, users reported that LordOS works on three (MacBookAir4,2, #694; MacBookPro11,4, #136; MacBookPro12,1, #155), and one reported that a fourth, MacBookPro7,1, freezes when starting from the USB stick (#383). The rest should work in part or in whole, going by their chips.

- To start: hold **Option** when you turn the Mac on and choose the USB stick.
- Macs with a **T2 chip** (iMac Pro, and most models from 2018 on) are planned for later. Those with a Core Solo or Core Duo, of 2006, can't run LordOS.
- The minimum is 4 processors, as the system counts them (2 cores with 4 threads are enough), and 4 GB of memory. 84 of the 115 models reach it, but 16 of those have a T2 chip and aren't usable yet. [Check yours: every supported Mac, and what each one needs](https://github.com/lordbasex/LordOS/blob/main/docs/MAC-SUPPORT.md).
- If you have one, we need you to try it and tell us. We check LordOS in virtual machines and with automatic tests; whether everything works on a real Mac, only yours can tell. If LordOS starts, use **System Information → Report → Share on GitHub**; if it doesn't, open a [bug report](https://github.com/lordbasex/LordOS/issues/new?template=bug_report.yml) with the model and what you see. The chips and drivers of each model are in [the technical list](https://github.com/lordbasex/LordOS/blob/main/docs/MAC-INTEL.md).

## 64-bit computers with a 32-bit EFI (in development)

Some computers have a 64-bit processor and a 32-bit EFI, the firmware that starts them: eleven Intel Macs from 2006 to 2008 (iMac5,1, 5,2 and 6,1, MacBook2,1, MacBookPro2,1 and 2,2, MacPro1,1 and 2,1, Macmini2,1, MacBookAir1,1 and Xserve1,1) and some PCs and tablets. The current ISO doesn't start on them.

In the next version, the ISO also carries GRUB's 32-bit loader, which starts the same 64-bit LordOS, and the installer puts that loader on those computers and keeps it up to date. If you want to install beside another system whose startup files are already where that firmware looks, the installer leaves them alone and tells you, before writing anything, that it can't be done there. On every other computer, nothing changes. **This is not a 32-bit version:** LordOS needs a 64-bit processor, and there isn't and won't be one for 32-bit processors or programs of its own for them.

It was tried in virtual machines, not on a real one of these computers yet. There, with more than 2 GB of memory, many starts stopped because of two faults in Linux; LordOS avoids them with a setting that only these computers get, and then 319 of 320 test starts reached the desktop. If you have one, [the guide for owners](https://github.com/lordbasex/LordOS/blob/main/docs/ISO.md) says how to try it from a USB stick and what to tell us.

## MacBook Pros with a Touch Bar (in development)

On four models (MacBookPro13,2, 13,3, 14,2 and 14,3, from 2016 and 2017) the Touch Bar, with the Escape key and F1 to F12, the camera and the light sensor start from files kept on a small part of the disk, the EFI partition. If an install erases it, they stop working until macOS is installed again and started once.

In the next version, the installer says so before erasing anything on those computers, offers **Beside what is there** first, which leaves that partition alone, and goes on only after a tick of its own. It hasn't been tried on a real one of these computers yet, so back up first.

## Sound, Bluetooth, Touch Bar and camera on Intel Macs (in development)

Debian has no driver for the sound of several Intel Macs of 2015 to 2019, for the Touch Bar's keys on four of them, or one that always starts Bluetooth on four others, nor for the FaceTime HD camera of 15 models of 2013 to 2017. We are making optional packages for that. They are in no release yet, and **we haven't tried them on a real Mac**, only in a virtual machine with made-up hardware: whoever installs one will be testing it, so back up first and tell us how it goes. They do nothing on any other computer. The camera also needs its firmware, a file of Apple's that LordOS doesn't have, share or download. The models are in [docs/MAC-DRIVERS.md](https://github.com/lordbasex/LordOS/blob/main/docs/MAC-DRIVERS.md).

## Windows on the same disk

Before you choose, the installer reads the disk, without writing to it, and warns you about what could cost you data or stop Windows from starting:

- a partition encrypted with **BitLocker** (have your recovery key);
- Windows able to **turn encryption on by itself**;
- Windows **hibernated or closed with Fast Startup** (start it and shut it down fully first);
- an NTFS volume that **needs a disk check** (run `chkdsk` in Windows first).

Each warning names its partitions and has its own switch, and Install stays off until you have read every one. A state the installer can't check counts as the warning, never as "fine".

## Nothing written before you see it

- **A dry run.** The root side checks your plan with every check of a real install and lists each write: the partition table, each format, the copy, the mount points, the boot code, GRUB and the boot entry. Nothing has been written at that point.
- **Typed names.** Every existing partition the plan erases, deleted or formatted, must be typed by its name, like `sda3`, before Install turns on.
- **The same disk.** The plan is bound to the partition table you saw: if anything changed the table since, the install stops before writing.
- **Put back on failure.** The partition table, the disk's first sector and the BIOS boot partition are saved first and restored if a step fails.

A live USB made with **Ventoy** works: the disk under the live system is left out of the targets, and when a disk is busy the installer says which partition and what holds it (GitHub #333). The installed system also gets GRUB's own Debian package for its firmware, so GRUB's security updates reach the boot loader on the disk.

## Make room with Disks

Since 0.8.10, **Disks** can resize partitions on GPT disks: ext4 and NTFS shrink and grow, Btrfs on one device shrinks and grows, and XFS grows. **Resize…** shows the smallest and largest size and what will happen; changes wait in a list of pending changes, and **Apply…** first runs a dry run that shows every command and write. BitLocker partitions are always refused, and a hibernated or not cleanly closed Windows partition is refused with what to do in Windows. The partition table is saved first, and the programs that read the partition never run with root's powers. After shrinking a Windows partition, run `chkdsk C: /f` once in Windows before resizing it again.

## Unattended installs

The same choices work without anyone at the keyboard, from a `lordos-auto.conf` file: a `manual` plan, `boot`, `dry_run = yes` to stop after the dry run, and `accept_warnings`, which must list exactly the Windows warnings the disk raises (see `docs/UNATTENDED.md`).

## What isn't done yet

- The Advanced mode was checked by its tests and by an installer test bench on virtual machines (one BIOS, one UEFI with Windows, BitLocker and a hibernated NTFS built for the test); an install beside a real Windows on a real computer hasn't been reported yet. Back up first.
- Btrfs is installed without subvolumes, and there is no encryption of the installed system yet.
- Disks' resizing is a first phase: GPT disks only (MBR is planned), only a partition's end moves, XFS can't shrink and FAT isn't resized.
- Secure Boot has to be turned off for now.
- Some Macs from 2007 to 2015 have a Broadcom Wi-Fi card that needs Broadcom's own closed driver. In development: the ISO will carry it and LordOS will ask before installing it, on those Macs only; not tried on a real Mac yet.
- The warning for MacBook Pros with a Touch Bar is in development: it isn't in a release yet, and it hasn't been tried on a real one.
- The start on 64-bit computers with a 32-bit EFI is in development: it isn't in a release yet, and it hasn't been tried on a real one.
