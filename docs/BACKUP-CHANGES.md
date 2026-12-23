# Storing only what changed in a large file (proposal)

**Not built and not approved.** It adds a new kind of file to a backup, so it waits for the maintainer. What is built, without any
change to how backups are stored, is in [SYSTEM.md](SYSTEM.md) (Backups) and [ENCRYPTED-DISKS.md](ENCRYPTED-DISKS.md) (section 9).

## The problem

Backups keeps a file that didn't change as a hard link and copies one that did **whole**. For a safe, a machine's disk or a database
that is the wrong unit: opening a safe and closing it again changes a few KB of it, and the backup stores all it holds.

| Destination | A changed safe of 2 GB with 1.5 GB inside takes | |
|---|---|---|
| ext4, not encrypted | 1.5 GB | was 2 GB: holes are kept now |
| Btrfs, XFS, not encrypted | what changed (10 MB → 10 MB on Btrfs, 11 MB on XFS) | was 2 GB: blocks are shared with the previous copy now |
| **ext4, encrypted** | **2 GB** | **as before.** The holes are encrypted as the zeros they read as |
| Btrfs, XFS, encrypted | 2 GB | as before: each copy is encrypted anew, so no two blocks are the same |
| exFAT, FAT32 | 2 GB, changed or not | no holes and no hard links there |

ext4 is what Backups recommends, so most people are in the first and the third rows.

**Why it can't be done in today's format.** On ext4 two files can't share blocks, only be the same file, so a copy that is a complete
file of its own takes its whole size. And an encrypted copy (`LBK1`, `crypt.h`) is a row of 64 KiB chunks, each with its own check: a
reader of today has to find every one of them, zeros included. Writing only the changed chunks over the old ones is worse than not
possible: it would encrypt different contents with the same key and nonce, which gives both away.

## The numbers

A real safe of 2 GB with 1.5 GB inside, in a virtual machine (kernel 6.12.122, 2026-12-23), each change after the previous one. What
would be stored, by the size of the piece that is looked at:

| Change inside | today (ext4) | 4 KB | 64 KB | 256 KB | 1 MB | 8 MB |
|---|---|---|---|---|---|---|
| opened and closed | 1,540 MB | 0.0 | 0.1 | 0.2 | 1.0 | 6.5 |
| one new file of 10 MB | 1,550 MB | 10.1 | 10.3 | 11.2 | 13.5 | 25.1 |
| 10 MB rewritten in one place | 1,550 MB | 10.0 | 10.2 | 10.7 | 12.9 | 30.5 |
| 300 notes of 40 KB | 1,561 MB | 12.0 | 12.3 | 13.2 | 16.2 | 40.8 |
| 10 MB in 100 places | 1,550 MB | 9.8 | 15.3 | 31.7 | 98.9 | 434.5 |
| 10 MB in 2,560 places of 4 KB | 1,550 MB | 9.9 | 135.4 | 358.2 | 499.9 | 514.5 |

(8 MB is the piece of a macOS sparse bundle.)

Ninety days of that safe, **calculated** and not run: 8 backups a day, each after a change, with the retention Backups has (46 are left).

| Each time | today | pieces of 256 KB | pieces of 1 MB | base and changes |
|---|---|---|---|---|
| opened and closed | 69 GB | 2.0 GB | 3.4 GB | **1.5 GB** |
| 1 MB new | 69 GB | 3.8 GB | 8.0 GB | **2.2 GB** |
| 10 MB new | 69 GB | **9.4 GB** | 12.7 GB | 13.5 GB |
| 10 MB in 100 places | 69 GB | 17.6 GB | 32.9 GB | **13.6 GB** |
| 10 MB in 2,560 places | 69 GB | 59.7 GB | 66.9 GB | **13.4 GB** |

## The proposal: a base and its changes

One new kind of file, used only for a file of 64 MB or more that changed, or that has holes and goes to an encrypted destination.

- **A part** is: a mark and version, the file's whole size, a list of ranges (from, length), and the bytes of those ranges, one after
  the other. What is in no range is a hole, or as the part before it says. In an encrypted destination the part goes through today's
  `LBK1` as any file does: no new cryptography, and its list is checked with it.
- **The first copy** is one part with everything that isn't a hole. **Each later one** is one part with the 4 KB blocks that changed.
- **Where:** `<machine>/.parts/<backup>/<number>/0`, `1`, `2`… A backup has **hard links to all the parts** its version of the file needs. So
  deleting a backup is what it is today: the links go, and a part goes with its last one. Nothing has to be counted, and no list says
  what is in use. A folder in `.parts` whose backup is gone is removed by the next run.
- **In its place in the backup** there is a small file that nobody can read (mode 000), which says in English that a newer LordOS is needed,
  and which parts it has.
- **A new base** when the changes add up to as much as the base.
- **Restoring** writes the base and then each part over it, checks the size, puts it on the disk and gives it its name, as now.
- **Making one** reads the previous version and compares, as sharing blocks on Btrfs and XFS does now (`share_copy`); encrypted, it has
  to decrypt it first (4.4 s of one processor for 2 GB on the development computer).

It takes less than pieces in four of the five rows, never gets out of hand, and needs a handful of files per safe. Pieces of 256 KB would be
8,192 links for these 2 GB in **every** backup, 81,920 for 20 GB (2.8 s to make and 1.5 s to delete on the virtual machine's
disk; not measured on a mechanical one).

### What it means for the backups people have

- **They aren't touched.** They stay as they are, and open and restore as now. A backup of the new kind next to them is just the next one.
- **There is nothing to convert** and nothing to choose: the first copy of a large file after the update is a new base.
- **An older LordOS** was tried on such a folder (the engine of 0.8.10.3, plain and encrypted). It lists the backup and restores
  everything else; for that file it reports an error and writes nothing. It never gives the small file as if it were the real one. Backing up
  with it afterwards works, copies the file whole, and leaves `.parts` alone. If it deletes a backup, its parts stay until a newer LordOS runs.
- **What it says is not clear enough:** "Some of its files couldn't be restored". The words can't be changed in what is already out. So: the release
  **before** the one that writes parts should already know them, and say "This file was backed up by a newer LordOS. Update LordOS to restore it."

### What is lost

- Opening a backup in Files shows these files, but they can't be opened or copied from there: they have to be restored. Today every file in a
  backup is a plain file. That is the price, and the reason for the 64 MB limit.
- A damaged part spoils every version that comes after it, up to the next base. Today a damaged file spoils the versions that share it.
- The names in `.parts` say nothing, but the sizes of the parts say how much changed each time. Today the date and the size do.

### Size of the work

The engine (writing, reading, `.parts`), what the page and `lordos-backup` show as size, the text above in every language, a migration of
nothing, and tests: old and new backups side by side, killed and cut off at every step, damaged and hostile parts (ranges outside the file,
overlapping, a missing part), and a fuzzer for the reader, which on a plain destination reads what anyone may have written there.

## Decisions for the maintainer

1. Whether to add this format at all, or leave ext4 at "what the safe holds, each time it changed".
2. If so, whether a release that only recognizes it goes first (recommended).
3. The 64 MB limit.
4. Until then, whether the page should suggest Btrfs for a backup disk to people who have safes. Sharing blocks is built and works there today,
   on a destination that isn't encrypted.
