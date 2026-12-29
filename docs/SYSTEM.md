# System apps (M9)

The native system apps that ship preinstalled with LordOS: **Disks** (Discos), **Backups** (Copias
de seguridad), **Logs** (Registros), **Clock** (Reloj) and **Help** (Ayuda). All of them use `t()`
with es/en/pt, work right to left and have their own icon. Anything that needs root goes through
closed `admin.c` actions, with arguments validated on the root side and programs at fixed paths.

## Disks (`apps/disks`)

The LordOS disk utility, like GNOME Disks.

- **On the left:** disks grouped into Internal, External (USB and cards) and Images (`loop`
  devices backed by a file), each with its partitions. A dot marks the mounted ones. On open, a USB drive with
  something in it is selected, else the first internal disk; never an empty drive such as a DVD drive without a disc
  (`firstDisk`, `apps/disks/resizemodel.js`; 0.8.10, rc1 dual-boot test).
- **On the right:**
  - a usage bar: the disk's partitions to scale, or used and free space of a mounted partition;
  - the actions;
  - the details: device, model, serial number, capacity, connection, type, partition table, file
    system, label, UUID, mount point;
  - the **Disk health (SMART)** card and, with smartmontools, the self-tests, the error log, the
    temperature history and every attribute (see "SMART with smartmontools").
- **Refresh without polling:** the list updates by itself on mount, unmount, plug-in or format.

| | |
|---|---|
| ![disks](disks.png) | ![health](disks-smart.png) |
| The system disk and its partitions (protected: no format, erase or unmount) | Health of the SATA disk: our own SMART over SG_IO, with the attributes |
| ![format](disks-format.png) | ![erase](disks-confirm.png) |
| Format: FAT32, exFAT, ext4 or NTFS (if `mkfs.ntfs` is present), with the label | The confirmation says what gets erased and asks to type the disk name |
| ![bootable usb](disks-boot-usb.png) | ![verified](disks-boot-usb-verified.png) |
| Create a bootable USB: copying, with "Cancel" | Copied and verified (SHA-256 by reading the disk back); the image's partition shows up on its own |

### How it is built

| Piece | What it does |
|---|---|
| `server/src/disk/disk.c` | The list, without root, from three sources. **`/sys/block`:** size, removable, read-only, rotational, model. **The udev database** (`/run/udev/data/b<major>:<minor>`): file system, label, UUID, partition table and bus; udev already probed them, so the device is never opened. **`/proc/self/mountinfo`:** where each one is mounted. It also recognizes the system disk and watches for changes. |
| `server/src/disk/smart.c` | ATA SMART and NVMe health log parsers: pure functions, no I/O |
| `server/src/disk/diskuse.c` | Whether one partition is free to mount (0.8.8.9, #122): mounted anywhere, held by a dm/md, an active swap, or (system disk) a table entry the system keeps; and the NTFS hibernation check. Used by `disk-mount` as root and by the list (`inuse`, `reserved`) |
| `server/src/disk/disk_admin.c` | The helper's `disk-*` actions (root) |
| `sdk/diskplaces.js` | What Files and Disks offer to mount or unmount, from the list (pure; `server/tests/diskplaces_test.mjs`) |
| `server/src/disk/smartctl_admin.c`, `smartctl.c` | The helper's `smart-*` actions (smartmontools, root) and their pure checks |
| `sdk/smart.js`, `sdk/smartparse.js` | `smart.info/health/test/abort/install`, the summaries the Monitor shows, and smartctl's JSON turned into one model |
| `server/src/ui/js_disk.c`, `sdk/disks.js` | `lord.disks.list()`, `tools()`, `watch(on)`; in the SDK, `useDisks()` and `disks` |
| `apps/disks/` | The app: `index.jsx`, `health.jsx` (SMART), `dialogs.jsx` (format, rename, erase, bootable USB), `icons.jsx` |

**Notifications without polling.** While the app is open (`useDisks`), `lord.disks.watch(true)`
opens an epoll with two things. That single fd goes into the `lord-server` main loop (`main.c`),
and JS gets `__lordDisks('change')`, coalesced into one every 150 ms. Closing the app closes
everything.

- `/proc/self/mountinfo`, which signals `POLLPRI` when mounts change.
- A `NETLINK_KOBJECT_UEVENT` socket on the udev group (2). When the event arrives, udev has
  already finished updating its database.

`mountinfo` has a catch: its event is consumed by polling it, and the main loop's `poll` on the
epoll already consumes it, so `epoll_wait` afterwards does not report it. So on every event a
fingerprint of the mountinfo content (a few KB) is compared with the previous one.

### Actions (`admin.run('disk-…', arg)`)

All are in the closed table of `admin.c` (macro `DISK_ADMIN_ACTIONS` in `disk/disk.h`).

| Action | Argument | What it does |
|---|---|---|
| `disk-smart` | `disk` | Reads health. `LOG smart {…}` (summary), one `LOG attr {…}` per ATA attribute and `OK <ms>` |
| `disk-mount` | `device` | Mounts at `/media/<user>/<label>` with `mount(2)`: `nosuid,nodev`, and on FAT, exFAT and NTFS (`ntfs3`) with the user's `uid=`/`gid=`. ISO 9660 and UDF are read-only, and a disc in an optical drive (`sr*`) always is. A free partition of the system disk is accepted too, for an administrator (see "Partitions of the system disk"). NTFS that another operating system left hibernated is mounted read-only, with `LOG disk.readOnlyHibernated`. `OK <folder>` |
| `share-mount` | `smb\|nfs`, private IPv4, share or export path, user, domain, password (one per line; the UI sends it with `{ quiet: true }`) | anyone. Mounts a network share at `/media/<user>/<share> on <address>` with the kernel's `cifs` or `nfs` client through `fsopen`/`fsconfig`/`fsmount`/`move_mount`, one call per option: `nosuid,nodev`, soft, short timeouts, SMB 2 or later (never `noperm`); a guest is the anonymous session, then the server's `Guest` account with an empty password. Everything is validated as root (`lan/lanaddr.c`); no names, no program, no shell. `OK <folder>` (`FILES.md`, "Network") |
| `share-unmount` | folder | anyone. Only `/media/<user>/<one folder>`, and only if `/proc/self/mountinfo` says the last mount there is `cifs`, `smb3`, `nfs` or `nfs4` |
| `disk-unmount` | `device` or `disk` | Unmounts whatever is under `/media` or `/run/media` (`umount2`) and removes the empty folder. On the system disk, only one of its partitions, by an administrator |
| `disk-eject` | `disk` | Unmounts everything, flushes caches (`BLKFLSBUF`) and sends `START STOP UNIT` (eject). Over USB it also powers the device off (`/sys/block/<d>/device/delete`), like "Power Off" in GNOME Disks. An optical drive gets its door unlocked and `CDROMEJECT` (the tray opens; in a virtual machine the image is removed) |
| `disk-format` | `device\nfat32\|exfat\|ext4\|ntfs\nlabel` | **Whole disk:** wipes the signatures (first and last MiB) and writes our own MBR table with one partition from 1 MiB. A `loop` image without `partscan` gets it turned on. Then the fixed-path `mkfs` runs. On ext4 the root belongs to the user (`-E root_owner=uid:gid`) |
| `disk-label` | `partition\nlabel` | `fatlabel`, `exfatlabel`, `e2label` or `ntfslabel`, run contained (0.8.10, see "Resize"). FAT, exFAT and NTFS must be unmounted. NTFS needs the Store's Disk Formats item (`disk.formatsNeeded`), as `disk-format … ntfs` does |
| `disk-resize-probe` | `partition` | (0.8.10) Read-only: what the partition can become, as one JSON object (`OK {…}`), see "Resize" |
| `disk-resize` | `partition\nbytes\ntag\napply\|dry` | (0.8.10) Shrinks or grows one partition and its file system, see "Resize" |
| `disk-erase` | `device\nquick\|zero` | `quick`: wipes the signatures (first and last MiB) and rereads the table. `zero`: writes zeros everywhere, with progress, cancellable |
| `disk-write-image` | `disk\npath` | Copies an ISO/IMG image to the whole disk and verifies it |
| `disk-cancel` | `disk` | Stops a `zero` erase or a copy in progress. Only whoever started it, or an administrator |
| `smart-info` | `disk` | (0.8.2) `smartctl -j -x`: the full report. Anyone |
| `smart-health` | `disk` | (0.8.2) `smartctl -j -n standby -i -H -A -c -l selftest`: the summary, without waking a resting disk. Anyone |
| `smart-test` | `disk\nshort\|long` | (0.8.2) `smartctl -j -t short\|long`: starts a self-test. Internal disks: an administrator; removable: any session user |
| `smart-abort` | `disk` | (0.8.2) `smartctl -j -X`: stops a running self-test. Same rule as `smart-test` |

Long actions send `LOG progress phase=<table|mkfs|erase|write|verify> done=<n> total=<n>`, which
the app shows as a bar.

Since 0.8.5 Files' sidebar lists every disk too and uses the same actions:
`disk-mount` when an unmounted one is clicked (an internal disk asks for an administrator, as here),
and `disk-eject` or `disk-unmount` from its ⏏ (`FILES.md`).

### Security

- **The same rules for all of them, on the root side (`target()` in `disk_admin.c`):**
  - the name must be a real block device (`sd*`, `vd*`, `hd*`, `xvd*`, `nvme*`, `mmcblk*`,
    `loop*`, `sr*`, lowercase letters and digits only);
  - an optical drive (`sr*`) is accepted only by `disk-mount` (always read-only), `disk-unmount` and
    `disk-eject`; format, rename, erase, the image copy, SMART and the Imager refuse it
    (`disk.opticalReadOnly`). `lord.disks.list()` shows a drive only while it holds a disc, with
    `transport: "optical"` and `ro: true`;
  - `/dev/<name>` is checked with `lstat`: a block device with the same major:minor as sysfs;
  - a "whole disk" action refuses partitions, and vice versa.
- **The system disk is never changed** (`disk_is_system`). It is the disk of any partition that
  holds `/`, `/usr`, `/var`, `/home`, `/boot`, `/boot/efi`, `/efi`, the live medium
  (`/run/live/medium`…) or an active swap. For a dm/md (LVM, LUKS, RAID), `slaves/` is followed
  down to the real disks. Format, rename, erase, eject, the image copy and the Imager refuse it.
  `disk-smart` and the `smart-*` actions accept it: they only read, or start the disk's own
  self-test, which does not change data. `disk-mount` and `disk-unmount` accept one of its free
  partitions, below.
- **Partitions of the system disk** (0.8.8.9, #122). In a dual boot on one disk, the
  other system's partition (NTFS, say) can be mounted under `/media/<user>/<label>` like any internal
  disk. Root decides partition by partition (`target()` with `SYSPART_OK`, then `diskuse.c`), from the
  kernel and the udev database, never from what the app sends:
  - an administrator only, even when the system disk is removable (a live stick);
  - never the whole disk, only a partition (`disk.systemDisk`);
  - not mounted anywhere (mountinfo by major:minor; btrfs by its source, and a multi-device btrfs by
    `/sys/fs/btrfs/<UUID>`), not held by anything (`holders/`: LUKS, LVM, RAID, bcache), not an active
    swap (`disk.alreadyMounted`, `disk.partInUse`); then the kernel itself is asked: an `O_EXCL` open
    that fails with `EBUSY` means something has it claimed (`disk.partInUse`);
  - not a table entry the system keeps (`disk.partReserved`): GPT types EFI System, BIOS boot,
    Microsoft Reserved, Windows Recovery, LDM metadata and data, XBOOTLDR, Linux swap, LVM, RAID and
    LUKS, or a GPT entry with attribute bit 0 ("required", OEM recovery partitions); MBR types `0x05`,
    `0x0f`, `0x85` (extended), `0xef`, `0x27`, `0x42`, `0x82`, `0x8e`, `0xfd` and `0xee`;
  - an entry udev can't name (no `ID_PART_ENTRY_SCHEME`/`TYPE`, or a table other than GPT and MBR)
    is refused (`disk.partUnknown`);
  - `disk-unmount` takes only what is under `/media` or `/run/media`, as for any disk.
  Other disks keep their rules: only "in use" is checked there, so another disk's EFI partition can
  still be mounted. Nothing is mounted at boot; that would be a new action (later).
- **NTFS left hibernated** (0.8.8.9, #122). Debian 13's `ntfs3` (kernel 6.12) refuses a
  dirty volume read-write unless `force` is given (never given here) and replays the journal, but it
  does not look at `hiberfil.sys`: a volume that another operating system hibernated or left with
  fast startup is mounted read-write, and that system then resumes over a file system changed under
  it. So `disk-mount` first mounts every NTFS read-only, `nosuid,nodev,noexec`, in a folder only root
  can enter (`/run/lordos/disk-probe-XXXXXX`), opens `hiberfil.sys` there (`O_NOFOLLOW`, a regular file
  only, 4 bytes read: nothing is parsed by the helper), and unmounts it. `hibr` in any case means
  hibernated; a link, a folder, a FIFO or a read error means it can't tell. In both cases the real
  mount is read-only, never read-write, with a `LOG` line the apps show
  (`disk.readOnlyHibernated`, `disk.readOnlyUnchecked`). No `hiberfil.sys`, an empty one, or another
  header (`wake`) mounts read-write as before.
- **Who can:**
  - internal disks, only an administrator (groups `sudo`, `admin` or `wheel`);
  - removable ones (USB, `removable=1`, `mmc` cards), any session user, like udisks with active
    sessions;
  - reading SMART, anyone.
- **Only `/media` and `/run/media` are unmounted.** If something is mounted elsewhere, the action
  refuses. Format, erase and the image copy open the device with `O_EXCL`: if it is still in use
  (mounted or opened by another program), the kernel answers `EBUSY` and nothing is done.
  `disk-eject` does not eject with an erase or a copy in progress either.
- **Fixed-path programs, no shell:**
  - `/usr/sbin/mkfs.fat`, `/usr/sbin/mkfs.exfat`, `/usr/sbin/mkfs.ext4` and `/usr/sbin/mkfs.ntfs`;
  - `/usr/sbin/fatlabel`, `/usr/sbin/exfatlabel`, `/usr/sbin/e2label` and `/usr/sbin/ntfslabel` (contained since
    0.8.10: never with root's powers, see "Resize");
  - `/usr/bin/udevadm settle`.

  Labels are validated per format and cannot start with `-`:
  - FAT32: up to 11 characters, `A-Z 0-9 space _ -`, uppercased;
  - exFAT: up to 15;
  - ext4: up to 16 bytes;
  - NTFS: up to 32;
  - in all of them, no control characters and none of `/ \ : * ? " < > |`.

  Mount, unmount, partition, erase, copy and eject are system calls: no program is launched.
- **The image is read with the user's permissions.**
  - The helper does `setfsuid`/`setfsgid` to the user before `realpath` and `open`
    (`O_NOFOLLOW`). Root reads nothing the user could not read.
  - It only accepts regular files from the home folder, `/media/<user>` or `/run/media/<user>`. A
    link to `/etc/shadow` or a `..` is refused (tested).
  - It also refuses an image stored on the disk that is about to be written.
- **Verification.**
  - The SHA-256 (`pkg/crypto.c`) is computed while copying, with `O_DIRECT`, followed by `fsync`.
  - Then the cache is dropped (`BLKFLSBUF`), the disk is read back with `O_DIRECT` and compared.
  - The result includes the hash, to compare with the one the distribution publishes.
- **Keeping the desktop smooth:** zero erase and image copy lower their priority (`nice 10` and
  best-effort `ioprio` 7). The copy uses `O_DIRECT` so it does not fill the page cache with dirty
  pages. The erase calls `fdatasync` every half second.
- **Cancelling.** The job leaves `/run/lordos/disk-<disk>.job` with its pid and uid.
  `disk-cancel` checks that the pid is a `lord-admin` (not a recycled pid) and that the request
  comes from the same user or an administrator.
- **The app's confirmation:** everything that erases (format, erase, bootable USB) ends in the same
  step.
  - It says exactly what is lost: disk, model and size, and each partition with its name, label,
    file system, size, mount point and how much data it holds.
  - For a whole disk you have to type its name (`sdc`).
  - The red button does nothing until it matches.
  - Either way, the real validation is the one on the root side.

### Resize (0.8.10, phase 1)

"Make room for LordOS" beside Windows or another Linux, and growing a partition into free space after it.
Root side: `server/src/disk/resize_admin.c` (the actions), `resize.c` (pure decisions, the GPT editor and its proof,
`build/resize-test`), `fstool.c` + `sec/sandbox.c` `sandbox_exec_fs_tool()` (the contained tools). The app keeps a
queue (agent U's `apps/disks/resizemodel.js`) and sends one `disk-resize` per queued step, probing again before each.

- **Who:** an administrator, on every disk (removable ones too): `admin.notAdmin`.
- **What:** GPT disks only (an MBR or hybrid table: `disk.resize.notGpt`, `disk.resize.hybridMbr`; MBR comes in
  phase 2). ext2/3/4 and NTFS shrink and grow; btrfs on one device shrinks and grows; xfs only grows. Never the system
  disk or the live medium, never a reserved entry (ESP, MSR, recovery…), never a mounted, held or swapped partition.
  Only the end moves (no move of the start in phase 1).
- **The probe** (`disk-resize-probe`) answers `{part, disk, num, fs, table, lsec, start, size, min, max, align, used,
  canShrink, canGrow, tag, refuse, refuseParams, warn, power, program}`. `min` is the tool's minimum + 10 % (never
  below 32 MiB) and `max` reaches the next partition or the end of the usable area, both with the end on 1 MiB.
  `tag` is the table's identity (disk GUID + entries CRC32): `disk-resize` refuses `disk.resize.diskChanged` when the
  table changed since. `refuse` is the reason it can't be resized at all (an `errors.*` code, with `refuseParams`).
- **Windows:** BitLocker (any form) is always refused, with how to suspend or turn it off; hibernated / Fast Startup and
  dirty NTFS are refused with what to do in Windows. The facts come from `winprobe` (fixed-offset signatures, blkid) and
  the #122 read-only probe mount (`hiberfil.sys`'s 4 bytes, ntfs3's `volinfo`). After an NTFS shrink, Windows runs
  chkdsk at its next start, and the volume stays refused (`disk.resize.ntfsDirty`) until it has.
- **Order:** shrink = the file system first (checked afterwards against the fixed fields of its superblock or boot
  sector, or the kernel's btrfs device size), then the table; grow = the table first, then the file system.
- **The table:** saved first from the bytes just read and checked, in sgdisk's backup format (`rz_backup_file`; it loads
  with `sgdisk --load-backup`), to `/run/lordos/disk-resize/` and to the app as `LOG backup <name> <base64>` so the
  person can keep it. One entry's end LBA is changed by our own editor in both copies (backup copy written
  first), with both CRCs; the result is read back and proven byte for byte, else written back by the same writer and proven. The kernel learns the size through `BLKPG_RESIZE_PARTITION` (works while
  other partitions of the disk are mounted).
- **The tools that parse a volume run contained** (`ntfsresize`, `resize2fs`, `e2fsck`, and since this version
  `disk-label`'s `e2label`, `ntfslabel`, `fatlabel`, `exfatlabel`): uid 65534 with group `disk`, no capabilities,
  `no_new_privs`; Landlock lets them write only the one partition and read the system folders; seccomp allows only the
  block-size `ioctl`s and no socket, exec, fork, mount or ptrace. The partition is fd 3 and the tool is given
  `/proc/self/fd/3`; root does its own `O_EXCL` check, closes it and passes a plain `O_RDWR` descriptor, so the tool's
  `O_EXCL` reopen is the lock for the whole run. btrfs is resized by the kernel (`BTRFS_IOC_RESIZE`, its minimum from
  `BTRFS_IOC_DEV_INFO`) and xfs grown by the kernel (`XFS_IOC_FSGROWFSDATA`), on a root-only probe mount
  (`nosuid,nodev,noexec`). No program runs as root on the volume or the table: root only makes system calls.
- **Power:** on battery below 50 % `disk-resize` refuses (`disk.resize.battery`); a dry run is still allowed.
  `disk-cancel` stops only between phases, never in the middle of a tool or of the table write.
- **The log:** `LOG progress phase=check|backup|fs|table|kernel|grow|verify|done`, `LOG cmd <argv>`, `LOG out <line>`,
  `LOG exit <n>`, `LOG write {"op":"gpt","entry","copy":"backup"|"primary","from","to","entriesLba","headerLba"}` (each
  table copy, backup first: `rz_table_writes`), `LOG cmd ioctl BLKPG_RESIZE_PARTITION <part> start= length=`, and status
  codes (`disk.resize.writingTable`, `…tableRestored`). The app saves them as a report.
- **Dry run** (`dry`): every check, then `ntfsresize --no-action` / `e2fsck -f -n` + `resize2fs -P`, and the table write
  and the kernel call it would make, as the run's own `write` and `cmd` lines (0.8.10: the rc1 dual-boot test found the
  dry run's list, which the app calls "every command it would run and every write it would make", without the table
  write); nothing written.
- **Packages:** `ntfs-3g` is on the live ISO (and the installed system) for `ntfsresize`. Making and renaming NTFS
  still need the Store's Disk Formats item: `disk-format`, `disk-label` and `lord.disks.tools()` check its marker
  (`/usr/lib/lordos/disk-formats.enabled`), not the program. No `fatresize` yet (FAT resize is phase 2).
- **Tests:** `build/resize-test` (any machine), `build/disk-cli` + `tests/resize_loop.sh` as root on a throwaway VM
  (loop devices: every file system, every refusal, the battery hook `RZ_TEST_POWER_ROOT`, power cuts `RZ_TEST_DIE=1|2`,
  and `disk-cli fstool-probe` with `tests/fstool_probe.c` for what a contained tool can and can't do).

### SMART: our own reader over ioctl (not smartctl)

We chose to read it with our own code:

- **No dependencies or external programs.** The dependency policy asks not to add programs when
  avoidable, and `smartmontools` (`smartctl`) would bring another root binary with its drive
  database.
- **What is needed is small:** three commands and two well-defined 512-byte formats.
- **The parsing stays in pure functions with their own test:** the data the disk sends is
  outside data.

| Disk | How it is read (in the helper, root) |
|---|---|
| SATA / ATA (`sd*`, `hd*`) | `SG_IO` with **ATA PASS-THROUGH (16)** (`0x85`). Three commands: **SMART READ DATA** (`B0h/D0h`, PIO data-in, 1 sector); **READ THRESHOLDS** (`D1h`); **RETURN STATUS** (`DAh`, non-data, with `ck_cond`). The last one is read from the "ATA Status Return" descriptor (`09h`) of the sense data: LBA mid/high `4Fh/C2h` = good, `F4h/2Ch` = threshold exceeded |
| NVMe (`nvme*`) | `NVME_IOCTL_ADMIN_CMD`: Get Log Page `02h` (SMART / Health Information), 512 bytes |

The parsing (`smart.c`, tested in `tests/smart_test.c`):

- **ATA:**
  - the 30 attributes of 12 bytes, with their 48-bit raw value and their threshold;
  - the checksum;
  - temperature (194, or 190 if missing), hours (9), power cycles (12), reallocated (5), pending
    (197) and uncorrectable (198).
- **ATA health:**
  - **failing** if RETURN STATUS says threshold exceeded, or if a *pre-fail* attribute is at or
    below its threshold;
  - **warning** if there are reallocated, pending or uncorrectable sectors, or if the checksum
    does not add up;
  - otherwise **good**.

  An "old-age" (non-pre-fail) attribute below its threshold is shown in red but does not make it
  fail.
- **NVMe:**
  - reads critical warning, temperature (kelvin → °C), spare and its threshold, % life used, data
    read and written (units of 512 000 bytes), cycles, hours, unsafe shutdowns and media errors;
  - counters are 128-bit: if they don't fit in 64, they saturate;
  - **failing** with the spare, reliability or read-only bits;
  - **warning** with the temperature bit, more than 100 % life used, spare below its threshold or
    media errors.

**Only on request.** The "Check health" button reads once and the result stays in memory while
the app is open. It is never read in the background: a sleeping disk is not woken up and nothing
stalls.

Over USB, many adapters don't pass ATA PASS-THROUGH, and the app explains that. Virtual disks
(virtio, loop) have no SMART.

### SMART with smartmontools (0.8.2)

| | |
|---|---|
| ![smart dark](disks-smart-dark.png) | ![smart light](disks-smart-light.png) |
| The full report through smartmontools, dark | The same, light |
| ![install](disks-smart-install.png) | ![self-test](disks-smart-selftest.png) |
| First use: "Install smartmontools" (an administrator) | A short self-test running, with its progress |

Our own reader (above) stays: it needs nothing installed and gives the basic health. The rest — the
self-tests, the error log, the SCT temperature history, the drive database that names each
vendor's attributes, USB bridges — is what Debian's **smartmontools** (`smartctl`) already does well,
so 0.8.2 uses it instead of growing our own:

- **Installed on first use.** If `/usr/sbin/smartctl` is missing (`lord.disks.tools().smartctl`),
  the card offers **Install smartmontools**, which goes through the Store's package engine
  (`admin.run('pkg-install', 'smartmontools')`, fetching the package lists first if there are none),
  exactly like Settings → Sharing installs the SSH server. Only an administrator can. Once installed,
  the full report is read right away.
- **Four closed actions** in the root helper (`server/src/disk/smartctl_admin.c`, table above).
  - The disk name must be a whole disk smartctl understands: `sd<letters>`, `hd<letters>` or
    `nvme<N>n<M>` (`smartctl_valid_disk`). Partitions, `loop`, `dm-*`, `md*`, `zram*`, `mmcblk*`,
    `sr*` and anything with a path character are refused before anything runs.
  - Then the same `target()` check as the `disk-*` actions: it exists in sysfs, it is not a
    partition, and `/dev/<disk>` is a block device (`lstat`) with the same major:minor.
  - One program at a fixed path, `/usr/sbin/smartctl`, with an argument list built in C; the only
    variable parts are the validated `/dev/<disk>` and `short`/`long`. No shell, no generic runner,
    no options from the app.
  - A USB disk whose bridge smartctl does not know ("Unknown USB bridge") is retried once with
    `-d sat`.
  - The JSON (`-j`) is compacted (whitespace outside strings dropped, `smartctl_compact`) and sent as
    `LOG` lines of at most 900 bytes cut on UTF-8 boundaries, like `proc-info`; `OK <lines> <exit
    status>` ends it (smartctl's exit status is a bit mask the app reads: bit 3 is "disk failing").
    Output is capped at 1 MiB.
- **Parsing in the session**, not as root: `sdk/smartparse.js` turns smartctl's JSON into one model
  (every number checked, every string cut and only shown as text):
  - overall health and why, in plain words: **Failing** if the disk says so (overall status, a
    pre-fail attribute below its threshold now, NVMe "reliability degraded" or "read-only"); **Check**
    (shown as "With warnings") with reallocated, pending or uncorrectable sectors, grown defects, NVMe
    spare below its threshold, temperature or backup warnings, media errors, a pre-fail attribute
    that failed in the past, or more than 90 % of the rated life used. A device that says it has no
    SMART gets no verdict;
  - temperature and the drive's limits, power-on hours, power cycles, data read and written;
  - **SSD wear** (% of the rated life used): the NVMe health log, the ATA device statistics
    ("Percentage Used Endurance Indicator"), or attributes 231/233/202/177 counting down from 100;
  - every attribute with a plain name (by smartctl's attribute name, not by id: vendors reuse ids
    and smartctl's drive database already knows them), with smartctl's own name under it;
  - for NVMe, the whole health log (spare, % used, data units, commands, busy time, unsafe
    shutdowns, media errors, time above the warning and critical temperatures);
  - the error log (NVMe drives also log harmless events, so its count does not change the health),
    the SCT temperature history (ATA) as a small bar chart, and the self-test log;
  - **self-tests**: Short and Long buttons with the drive's own estimate in minutes; while one runs,
    `smart-health` every 15 s gives the progress (ATA: "remaining percent"; NVMe: "completion
    percent"), with **Stop the test**; when it ends, the full report is read again.
- The result also updates the Monitor's cached summary (see `MONITOR.md`).
- **Tests:** `tests/smart_parse_test.mjs` (92 checks, in `make test` when node is there) with real
  smartctl 7.4 output captured on VM 119 (`tests/smart/`: a QEMU SATA disk before and after two
  self-tests, the health command, a virtio-scsi disk, a USB gadget with an unknown bridge and the
  `-d sat` retry, a started test) and, in the same schema with edited values, a worn SSD, a failing
  disk, a running self-test, a disk in standby and NVMe drives (healthy, and failing with a test
  running). `build/smartctl-test` checks the names (48 cases) and the compaction.

**smartd:** the package also brings Debian's `smartd` monitoring daemon. Its maintainer script
enables `smartmontools.service`, which starts at the next boot (on VM 119 it was enabled but not
started right after the install). Debian's default configuration checks each disk every 30
minutes with `-n standby` (a resting disk is not woken) and mails root, which goes nowhere on a
desktop. LordOS's own notices (`MONITOR.md`) don't need it, so since 0.8.3 it stays off: the
`lordos` package ships `/usr/lib/systemd/system/smartmontools.service.d/lordos.conf` with
`ConditionPathExists=/etc/lordos/smartd-enabled`, and migration `004-0.8.3-smartd-off.sh` stops a
smartd already running from an earlier install. An administrator who wants it creates that file
and runs `systemctl start smartmontools`.

### Measured on VM 119

| | |
|---|---|
| Reading SMART (QEMU SATA, ATA PASS-THROUGH: 3 commands) | **0.4–0.6 ms** in the helper (`OK <ms>`); with the round trip through the helper, less than a frame |
| `lord.disks.list()` (4 disks, 5 partitions) | ~3 ms (100 lists in 0.58 s including the test process start; the start alone, 1.3 ms) |
| Change notifications with the app closed | no fd and no timer |
| 300 MB image to an emulated USB stick (`dummy_hcd` + `g_mass_storage`) | 4.8–5.6 s writing (56–65 MB/s, with SHA-256 on the fly), plus the verification; 10.3 s in total |
| Our own SHA-256 | ~150 MB/s (4.1 s of CPU for 2 × 300 MB) |

### How to test it

```sh
make -C server build/smart-test && ./server/build/smart-test   # `make -C server test` runs it too
make -C server build/disk-test && (cd server && ./build/disk-test)   # #122: which partitions disk-mount takes
node server/tests/diskplaces_test.mjs                # #122: what Files and Disks offer
make -C server build/disk-cli
./server/build/disk-cli list                         # the same as lord.disks.list()
sudo ./server/build/disk-cli -u lord -n disk-format 'sdc\nexfat\nPendrive'   # -n: as a non-administrator
```

`disk-cli` runs the actions with an `admin_say` that prints. It is for manual testing: it needs
root and real devices, so it is not in `make test`.

Tested on VM 119:

- **A USB stick that is real for the kernel**, built with `modprobe dummy_hcd` and
  `modprobe g_mass_storage file=/var/tmp/usb-disk-sistema-119.img removable=1`
  (`sdc`, `TRAN usb`, `RM 1`), as a non-administrator user:
  - format the whole disk as FAT32, exFAT (label with a space and ñ), ext4 (the root belongs to
    the user) and NTFS;
  - mount and write on all four;
  - mounting twice (refused);
  - renaming while mounted (refused on FAT) and unmounted;
  - quick erase, and zero erase with cancellation (refused for another user);
  - eject with an erase in progress (refused) and without one (the device disappears);
  - create the bootable USB from `~/Descargas`: the SHA-256 matches `sha256sum` of the image and
    of the disk, and the image's partition table shows up;
  - the refused images: `/etc/shadow`, `../../etc/passwd`, a link to `/etc/shadow`, an image
    inside the same stick, a partition as target and the system disk.
- **The SATA test disk** (`sdb`, 8 GB, added as `sata1` in Proxmox; QEMU with AHCI answers ATA
  SMART):
  - SMART: 7 attributes and RETURN STATUS "good";
  - as a non-administrator, format and erase are refused.
- **The system disk** (`sda`, virtio-scsi):
  - format, erase or unmount are refused, also as administrator;
  - SMART answers "this disk does not report SMART", because QEMU's `scsi-hd` does not do ATA
    PASS-THROUGH.

### Packages

| Package | For | In the ISO |
|---|---|---|
| `dosfstools` | FAT32 (`mkfs.fat`, `fatlabel`) | already there (the installer uses `mkfs.vfat` for the EFI partition) |
| `exfatprogs` | exFAT (`mkfs.exfat`, `exfatlabel`) | no: comes with the Store's Disk Formats item (0.8.7) |
| `e2fsprogs` | ext4 (`mkfs.ext4`, `e2label`) | already in Debian base |
| `ntfs-3g` | NTFS (`mkfs.ntfs`, `ntfslabel`) | no: comes with the Store's Disk Formats item (0.8.7); without it, the app does not offer NTFS |
| `smartmontools` | the full SMART report and self-tests (`smartctl`) | no: installed from the app the first time (0.8.2) |

Mounting needs no package: `vfat`, `exfat`, `ntfs3`, `ext4` and `iso9660` are Debian kernel
modules. Since 0.8.7 `disk-mount` refuses FAT, exFAT, NTFS, HFS+ and APFS without the Disk Formats item
([FILES.md](FILES.md), "Disks' file systems").

### Pending

- **Disks over 2 TiB:** our table is MBR. GPT has to be written (with its CRC32 and the backup
  at the end).
- **The system disk's partitions on real hardware** (#122): `disk-test` checks every refusal on a fake
  tree, and the NTFS check on real folders, but a dual boot with a real NTFS volume left by fast
  startup has not been mounted through the action yet (no VM with it). Mounting at boot (fstab or a
  `.mount` unit, a new closed action) and a read-only/read-write choice are for later.
- **Manual partitioning:** create, delete and resize partitions. Today the whole disk is
  formatted with one partition, or an existing partition without changing its type in the table.
- **LUKS, LVM and RAID:**
  - their disks are shown, and protected if the system sits on them;
  - they are not unlocked or assembled from the app.
- **Test NVMe with a real disk.** The parser has a test, but the VM has no NVMe: Proxmox does not
  offer it without `args`. SMART over a USB adapter that passes it through (SAT) was not tested
  either.
- **SMART on real hardware** (0.8.2): the smartctl path is tested on VM 119 (QEMU SATA, virtio-scsi,
  a USB gadget). A real NVMe drive, a real SATA SSD and HDD, a self-test that takes minutes and a USB
  enclosure that passes SAT through are still to be checked. Health history over time is not kept.
- **Pick the image with the system file picker:** today there is a list of the `.iso`/`.img` files
  in the home folder and a field for the path.

## Backups (`apps/backup`)

Scheduled backups of the home folder to an external disk or a folder. The
engine is our own code (no rsync) and runs **as the user**, inside `lord-server`: backing up the
home folder needs no root, so no new action was added to `admin.c`.

**Several jobs (in development for 0.8.10.6, in no release yet; [BACKUP-JOBS.md](BACKUP-JOBS.md) section 16).** A job says what is
copied: the whole home, or folders and files in it. It has up to 8 destinations, each a disk or a folder of one, with everything of the job
or only what is marked, its own schedule (every day and every week can have a time), its own encryption and its own state. What was set up
before is the first job, in the same folder, and nothing is copied again. What follows is of each destination, unless it says otherwise.

The pictures are of 0.8.10.4, before the jobs.

| | |
|---|---|
| ![settings](backup-settings.png) | ![progress](backup-progress.png) |
| Settings: destination (the user's mounted disks or a folder), schedule, battery and exclusions | "Back Up Now": progress by files and bytes, with Pause and Stop |
| ![browse](backup-browse.png) | ![restored](backup-restored.png) |
| Backups by date and the tree of each one | Restoring a deleted file: session notification when done |
| ![encryption](backup-encryption.png) | ![locked](backup-locked.png) |
| Turning on encryption for a new destination | Encrypted and locked destination: a wrong passphrase is rejected |


### On-disk layout

```
<destination>/LordOS-Backups/<host>-<user>/            the first job; each other one in <host>-<user>~<job id>/, with a job.json
├── 2026-10-17-235656/        a snapshot: the whole home folder, as it was
├── 2026-10-18-001432/        what did not change is a hard link to the previous one
├── .inprogress-<stamp>/      the run in progress, or one that was interrupted: at most one (renamed when it finishes)
├── .deleting-<stamp>/        what is being deleted, or waits for it: in no list, and gone after the next backup
└── encryption.json           only if the destination is encrypted: salt and key check
```

- **Hard-linked snapshots** (`server/src/backup/engine.c`): a file with the same size,
  modification time and mode as in the previous snapshot is hard-linked (`link`); otherwise it is
  copied whole (`copy_file_range`, or `read`/`write` across filesystems). When its `ctime` isn't from before that snapshot began, the size and the date aren't believed:
  both are read and compared, and it is copied only if it changed ([BACKUP-KEYS.md](BACKUP-KEYS.md) 3.4, *What counts as unchanged*). Every snapshot looks complete
  (it can be opened in Files) but only takes the space of the files that changed. On FAT/exFAT (no hard
  links) every backup takes full space; the app warns about it next to the disk.
- **Holes stay holes** (`sparse_copy`), in the copy and on restore: a file of 2 GB that holds 50 MB takes 50 MB. Not in an encrypted
  destination, whose copy takes the whole size; restored from there, each 64 KiB of zeros is a hole again.
- **Only the blocks that changed**, for a file of 1 MiB or more, when the destination shares blocks between files (Btrfs, XFS) and isn't
  encrypted: the copy starts as a clone of the previous one (`FICLONE`), both are read and compared, and what differs is written
  (`share_copy`). It is a plain file like any other. On ext4 a changed file is stored whole: [BACKUP-CHANGES.md](BACKUP-CHANGES.md) has a proposal.
- **Open safes** ([ENCRYPTED-DISKS.md](ENCRYPTED-DISKS.md), section 9): never copied. Whether a file is one is asked by device and inode before
  its copy, once a second during it and when it ends. A file with a LUKS header that changed during each of three tries is taken for an
  open one too. Its last copy is linked into the new snapshot, and `last.safesOpen` says since when it is from: the oldest snapshot with that
  copy, or the date the copy itself was made if that is earlier.
- **Atomic:** a run writes to `.inprogress-<stamp>` and renames it at the end, after `syncfs`.
  Each file is first written to `<name>.bkpart~` and renamed, so a final name is always a complete
  file. A file with holes has its size before its data, so it is put on the disk (`fsync`) before its final name; without that, after a
  power cut the next run would take one full of zeros for complete.
- **Interrupted runs** (power off, unplugged disk, "Stop"): the next run **goes on in the same folder**, under its own name: what is
  there and hasn't changed stays, what changed is copied again, and what is no longer in the home, or is excluded now, is taken out. So stops never leave
  more than one folder, and a start after ten of them is no longer than after one. (Until 0.8.10.5 it was a source of links that was
  then deleted: each stop and start left another tree of links.) What somebody else could have put in that folder is never written through: a
  folder that is a link is replaced, and a file is never opened to write under a name that exists. A file that changes while being copied is
  copied again (up to 3 times).
- **What is old goes after the copy**, never before it: leftovers of other runs only change their name to `.deleting-…` at the start,
  and are deleted once the new backup is made. The one exception is a disk without room, where they are the first to go.
- **Stop and Pause answer at each file**, and at each megabyte of a large one, in every phase of a run: looking at the disk, counting, copying, waiting for the
  disk to save, deleting what is old (`progress.phase` in the status: `start`, `count`, `copy`, `save`, `clean`; `progress.stopping` and each
  destination's `stopping`). A run that is stopped while it deletes what is old is a good backup: it was made already. Two things can't be
  cut: one call that the disk is slow to answer, and the last `syncfs`, and the window says so. A backup that the person
  stopped isn't due until its next time, counted from the stop, also after starting the computer again (`stopped` in `backup-state.json`).
- **Symbolic links** are stored as links (their text) and never followed. The walk uses `lstat`
  and opens with `O_NOFOLLOW`; it does not cross into other filesystems (a disk mounted inside the
  home folder) and skips fifos, sockets and devices.
- **Exclusions:** always `.cache`, `.local/share/Trash`, `.local/share/lordos/apps`,
  `.local/share/lordos/trash`, `.thumbnails` and `.local/share/lordos/ime/learned` (the words chosen in the Japanese input
  method, which stay on this computer); the `LordOS-Backups` folder itself when the
  destination is inside the home folder (by device and inode); the state of the backups (`backup-state.json`); and the folders the
  user adds in each job
  (validated relative paths: no `..`, leading `/` or control characters).

### Retention

`bk_retention` is a pure function (tested with made-up dates):

- every snapshot from the last 24 hours;
- the newest of each day up to 30 days;
- the newest of each week (Monday to Sunday, local time) after that;
- the newest snapshot always stays.

When space runs low (less than 512 MiB free before starting, or `ENOSPC` while copying), the
oldest snapshots are deleted, never the newest, and the copy is retried; for a file with holes, only as many as what it holds needs.
Deleting a snapshot first
renames it to `.deleting-<id>` (it leaves the list at once) and then removes it; only inside the
machine folder and with validated names (`YYYY-MM-DD-HHMMSS`).

### Restore

In the **Restore** tab (*Backups* until 0.8.10.5): the job and the destination, its snapshots by day, the tree of each one (with real sizes), and
**Restore "file"**, **Restore This Folder** or **Restore All** (with confirmation).

- **Nothing is overwritten by accident:** if the current file differs, the backed-up one is saved
  next to it as "name (restored).ext" (then "… 2", "… 3"; the suffix is translated). With
  "Replace if it exists" it is replaced (written to a temporary file and renamed). If it is
  identical, nothing happens.
- **An open safe is never replaced**, even with "Replace if it exists": the restored one goes next to it. Otherwise what is written to
  the safe until it closes would go to a file without a name.
- **After a power cut** no restored file has its name without its data: files of 1 MiB or more, and those with holes, are on the disk
  before they get it, and everything is before the restore is said to be done.
- **The same rules as `lord.fs`:** it only writes in the home folder and the user's disks
  (`fsops_allowed`, on the resolved folder), never in protected places (`fsops_protected`:
  `~/.local/share/applications`, `~/.config/autostart`, `~/.local/share/lordos/apps`,
  `settings.json`, `permisos.json`, `backup.json`, and also `firewall.json`, the blocklists, the
  Mail accounts and cache and the Passwords vaults, the whole list in `server/src/fsops.c`). A `.desktop` file planted in a backup is not
  restored, not even through a link in the home folder that points to a protected folder.
- **No escapes through the backup:** the requested path is validated (`bk_rel_valid`) and its
  resolved folder must stay inside the snapshot.
- **Restore All** brings the home folder back as it was that day; whatever changed since then is
  kept alongside (or replaced). Newer files are not deleted.
- "Open in Files" shows the snapshot in Files (it is a regular folder).

### Scheduling, priority and battery (`server/src/backup/backup.c`)

- **A `lord-server` thread**, not a separate process, so no new way to run programs is added. The
  thread sets **nice 19** (`setpriority` on its own tid) and **idle I/O** (`ioprio_set`, class 3)
  and blocks all signals. What it copies is dropped from the page cache
  (`posix_fadvise(DONTNEED)`), so it does not evict what the desktop uses.
- **One thread for every job.** Each time it is free: a restore or a delete, what the person asked for, and then what is due, the one that has
  waited longest first. A destination that isn't there, is full, locked or fails doesn't hold the others. A disk that stops answering in the
  middle of a copy does, and the status says so (`now[].silent`). A restore makes the copy that is running step aside; it goes on after,
  without copying again what it had.
- **No polling:** the thread sleeps in `pthread_cond_timedwait` until the next backup (newest
  snapshot + interval). The first scheduled backup waits 5 minutes after the session starts;
  after an error, 15; if the disk is missing, it checks again every 5 minutes.
- **Battery:** with "Pause on battery" (on by default), if a battery is discharging and no power
  source is connected (`/sys/class/power_supply`), the backup does not start, or pauses between
  files, and checks again every 60 s. While copying, the battery is read every 2 s.
- **The desktop's thread never waits for the backup disk** (docs/MAIN-THREAD.md, "Backups and a slow disk"): everything
  `lord.backup` and the terminal's channel ask is answered from memory. The disk is read by *looks*, short threads of
  their own (`look_main`: whether it is there, its room, its encryption, its list of backups; `check_main`: a destination
  just chosen; `ls_main`: a folder of a backup), and the event says when there is an answer. There is a look when the
  session starts, before and after every backup, every 10 s while one copies, after a restore, a deletion or an unlock,
  and when somebody asks for the status and what is known is over 5 s old. The mutex guards memory only: nobody holds it
  while reading a disk, `/sys` or writing the log. A disk that never answers holds its own look (at most 8 such
  threads), and another destination can be chosen meanwhile.
- **Another destination chosen while a backup copies** stops that backup, and what it did is not told as the new
  one's. A backup keeps its own copy of the key: locking encrypted backups halfway doesn't change the key of the files
  still to be copied.
- **The status is pushed to JS:** an `eventfd` in the main loop (`backup_fd`/`backup_dispatch`)
  calls `__lordBackup(status)` when something changes (at most twice a second with progress). The
  app never polls.
- **Notifications** (`sdk/notify.js`), even with the app closed: when a backup fails; when a "Back
  Up Now" run succeeds; when a restore finishes; and once per session when backups are encrypted
  and locked.
- **The jobs' configuration:** `~/.config/lordos/backup-jobs.json` (`backup/jobs.c`), saved whole with `configure({ jobs: [...] })`; two
  windows never write over each other (`rev`). A damaged one is renamed `.bad` (`.bad-2`…) and the first job is made again from `backup.json`; one of a
  later LordOS isn't touched. `backup.json`, below, is written after it for an older LordOS, with what that one can do of the first job, and
  what an older one changed there is taken back in. It can't turn off a destination's encryption. A job's
  sources and marks are replaced only when the new ones were taken. The backups on a destination's disk that no job here makes are told, and a
  destination can go on with them ([BACKUP-JOBS.md](BACKUP-JOBS.md) 16.3). When each destination was last copied and last
  seen is in `~/.local/state/lordos/backup-state.json`. All of them are on the `fsops_protected` list.
- **Configuration in `backup.json`:** `~/.config/lordos/backup.json` (`dest`, `interval`:
  `hourly|daily|weekly|manual`, `pauseOnBattery`, `encrypt`, `exclude`). Only
  `lord.backup.configure` writes it (through `bgsave.c`), and a new destination is checked (real path, inside the
  `lord.fs` roots, writable, not in a folder other computers have open: `bk_dest_shared`, asked again before every
  copy and every restore) on a thread of its own before it is taken: `status().choice` says how it went. The other
  settings take effect at once. It is on the `fsops_protected` list: it decides where the data goes,
  so an app cannot change it with `lord.fs.write`.
- **A disk that is plugged in and not open** may leave its folder in `/media/<user>`: root's, 0700 and empty, after a restart
  with the disk mounted. A destination that can't be entered is a disk that isn't there (`destAvailable` false), not one
  without backups. Folder sharing sees it the same way (`leftover` in `share/shfolder.c`,
  [FOLDER-SHARING.md](FOLDER-SHARING.md) 7.1).
  **Links:** `LordOS-Backups` and the job's folder are never followed when they are links (`backup.folderIsLink`). The destination's own path may
  have them. **Known limit:** nothing asks again when a disk is opened. If `LordOS-Backups` on it has a link, put there by hand, that leads
  into a folder already shared, that folder stays shared until sharing starts again; until then Backups refuses to copy to
  that disk or restore from it.
- Errors that reach the UI as codes (`wrong-passphrase`, `not-encrypted`, `plain-backups-exist`,
  `setup-failed`, `no-destination`, `locked`, `interrupted`) are translated by the app
  (`backup.err.*`); other engine messages are in English.

### Encryption (optional)

With Monocypher 4.0.2 (vendored in `third_party/monocypher`, the same copy Passwords uses; see
`server/src/backup/crypt.c`):

- **Per file:** `LBK1` + a 24-byte nonce + 64 KiB chunks of XChaCha20-Poly1305. Each chunk's nonce
  carries its number and the associated data says whether it is the last one: chunks cannot be
  changed, reordered, removed or truncated without failing verification. Restore writes to a
  temporary file and discards it if anything fails to verify.
- **The key** is derived from the passphrase with Argon2id (64 MiB, 3 passes, a 16-byte salt per
  destination). `encryption.json` stores the salt and a key check (BLAKE2b keyed with the key),
  never the key.
- **Memory only:** the key lives in the session process (`mlock`) and never on disk. At login,
  encrypted backups are **locked**: the passphrase has to be entered in the job's Protection or in the destination's card (a notification
  reminds the user). Each destination has its own passphrase and key. Argon2 never runs in the compositor's thread.
- **Hard links still work:** an encrypted file's size is computed from the original's, so
  unchanged files are still linked.
- **Not encrypted:** file and folder names, symlink targets, approximate sizes and dates.
- **What was once encrypted is never written in the clear, and in any doubt no backup is made.** `bkc_info_read` tells "there
  is no `encryption.json`" from "it can't be read, or isn't ours"; with the second nothing is backed up, restored or set up
  again, and the page says why (`backup.encUnreadable`, `status().encryptionUnreadable`). A destination seen encrypted
  is saved as such (`sealed` in `backup-jobs.json`), and nothing that its disk holds later takes it back: an `encryption.json` that
  disappears leaves the backups locked, and backups in the clear that appear there aren't restored. Encryption that was only asked for can be turned off
  again. Asked for during a backup, it stops it. Whether a backup may start (`may_write`) and its copy of the key are decided with one
  hold of the mutex, and `bk_snapshot` asks the destination itself again before it writes: without the key that
  `encryption.json` names, it doesn't run.
- **A restore from an encrypted backup writes only what the real key opens.** Whoever can write on that disk can put a file
  there without the passphrase, in the clear or with the empty key (32 zeros, which everybody has); it is refused, whatever
  the options, and counted. When the empty key opens it, it may be one of the person's own, left like that by an old fault
  ("Backups made wrong before 0.8.10.5"): the answer says how many and which (`restore.emptyKey`, `unprotected`), and Backups offers to
  recover them. LordOS can't tell the two apart, so only with that yes (`{ recover: true }`, `lordos-backup restore … --recover`), and only into
  a new folder of their own, `~/LordOS-Recovered-<backup>-<random>` (0700, `bk_recover`): never at their places, files 0600, no links, names without control characters or direction marks, a leading
  dot becomes `_.`, and `.desktop`, `.lordvm`, `.lordgroup`, `.lpk`, `.deb`, `.safe` and `.appimage` end in `.recovered`.
- **No link is restored from an encrypted backup.** Links aren't encrypted, so nothing says who made them, and what one does depends on
  everything around it: through another link, in a folder that is in `PATH`, at a program. Rules for the harmless ones can't be shown
  to be complete, and in the one home counted (27,180 links) they kept none. They are counted (`restore.links`) and written,
  one per line with where each led, in `~/LordOS-Links-<backup>-<random>.txt` (0600, clean names; `restore.linksFile`); one that the
  person still has as it was isn't in it. Backups says it before the restore too, and so does `lordos-backup`. **From a backup
  that isn't encrypted, links are restored as always.**
- **What the format doesn't protect: names, permissions, and which file is where.** Each file is sealed by itself, and nothing ties it to
  its path or its backup, so somebody with the disk can swap two of the person's own files (an old `.bashrc` in place of the new
  one, a note in place of `.ssh/config`), or bring back one from an older backup. They can't write anything new that way. **This is the
  reason for a next format**, where the path, the kind, the permissions and a link's target are sealed with the file, and
  a sealed list of the whole backup says what must be there. Until then a restore with Replace doesn't ask about such places.
- **`encryption.json` missing** where backups are encrypted (`encrypt`): nothing is restored, as if they weren't, until the person
  says "Don't Encrypt".
- It can only be turned on for a destination without backups (encrypted and unencrypted backups
  are never mixed). If the passphrase is lost, the backups cannot be recovered.
- **Pending:** storing the passphrase in the session keyring (Passwords) so scheduled backups do
  not wait for the user to type it.

### Backups made wrong before 0.8.10.5

Two errors of every version from 0.8.0 to 0.8.10.4, reproduced with 0.8.10.4's own sources (1,502 files):

| | When | What is left |
|---|---|---|
| In the clear | A backup starts and `encryption.json` can't be read, is empty or is missing, with the backups unlocked, or locked and `encrypt` not saved in `backup.json` (a disk that was already encrypted when it was chosen). Locked with `encrypt` saved: no backup, as it should be | The **whole** backup unencrypted, said to be a good one. The next right backup copies everything again: it isn't carried on |
| Empty key | **Lock** is pressed (or `lordos-backup lock`), or another destination is chosen, while an encrypted backup is copying. Always, not by chance | Every file not finished by then is encrypted with 32 zeros, and the one being copied has its beginning with the right key and the rest with the empty one. The backup is said to be good. Every later backup **hard-links** those files while they don't change. Restoring them failed ("failed verification") |

The first needs a read error of one small file on a disk that otherwise works, so it is rare; the second happens every time.
Whoever has the disk can read both kinds.

- **The check** (`bk_check`, `check_run`): after each unlock, on its own thread at the lowest priority, stopped by Lock and out
  of the way of a backup, a restore and the battery. It looks at the first bytes and the last chunk of each file, which are
  enough (a key that went empty never came back), once per inode however many backups share it, and changes nothing.
  `status().check` and `lordos-backup check` say how many files and in which backups. When all is right, `checked.json` on the
  destination, signed with the key, says up to which backup, and the next session only looks at what came after.
- **The next backup** never links a file known to be wrong (`BkRun.wrong`): it copies the home's again, with the right key.
  The old backups aren't touched, so the last copy of a file is never at risk.
- **Restoring** never uses the empty key by itself: those files are said, and recovered apart only when the person asks
  ("Encryption" above). A file in the clear isn't restored as if it were encrypted; Open in Files shows it as it is.
- **What is left for the person:** the old backups keep the wrong files until they are deleted (Delete Backup) or retention
  does. Deleting frees them only when no backup is left that links them. Encrypting them again in place is not done.

### The item in the menu bar (since 0.8.10)

Backups → Settings → Schedule → **Show in the menu bar** (or Settings → Desktop & Dock → Menu Bar → Backups; the key is
`settings.menuBar.backup`, **off by default**, so no migration) shows a Backups item by the clock
in every theme that draws the SDK's `<StatusItems />` (`sdk/backupstatus.jsx`; its logic, with no screen, in
`sdk/backupstatusmodel.js`, tested by `server/tests/backup_status_model_test.mjs`). It reads only the pushed status
above (`backupStatus`); nothing new is asked of lord-server.

- **Glyph:** a clock inside a circular arrow, in the bar's item colour. Still when idle (no timer). While `state` is
  `running`, only the arrow's node turns (`lord.setStyle(node, 'rotate', …)` every 50 ms, one turn per 1.6 s,
  backwards); with Reduce motion its opacity breathes every 125 ms instead. The timer stops when the run ends or
  pauses. A frame repaints only the arrow's box (`--profile`: 0.1 % of 1280 × 800, one rectangle).
- **Badge** (orange "!"): the last backup failed (`last.ok === 0`), the destination is set but not available, or the
  encrypted backups are locked. No badge while a backup runs, is paused, or Backups restores or deletes.
- **Menu** (click): "Backing Up… N %" or Paused, else the last backup and "Next: …", the reason when something is
  wrong, Back Up Now (off when it can't start) or Stop Backing Up, Open Backups. Back Up Now and Stop Backing Up are
  `handsFinal: true` (Hands never presses them). It is hidden when the Backups app is not installed.
- **Seen:** `tests/app_scene_headless.sh backup_item_scene OUT [theme] en [dark|light]`.

### API (`lord.backup`, `server/src/ui/js_backup.c`; in the SDK, `backup` and `useBackup()`)

| Call | |
|---|---|
| `status()` / `useBackup()` | `{ state: idle\|running\|paused\|nodest\|restoring\|deleting\|locked\|unlocking, battery, userPause, dest, destAvailable, destFree, destTotal, checking, reads, choice: { pending, done, ok, error }, next, lastOk, progress: { files, totalFiles, bytes, totalBytes, file }, last: { ok, files, copied, linked, bytes, errors, secs, error }, restore: {…}, encrypted, destEncrypted, locked, unlock: {…} }` |
| | `destAvailable` is `null`, and `checking` true, until the disk has answered: a slow disk is never "not connected". `reads` goes up when `list()` or an `ls()` that was asked for has news |
| `config()` / `configure(obj)` | read and save the configuration (validated in C). A new `dest` is checked meanwhile, and `config()` already shows it: `choice.pending`, then `choice.ok` or `choice.error` with the destination there was before |
| `runNow()`, `pause(on)`, `cancel()` | |
| `list()` | `[{ id, time }]`; `null` before the first look has ended |
| `ls(id, rel)` | `[{ name, dir, link, size, mtime }]` (sizes already decrypted); `null` while it is being read: call it again when `status().reads` changes |
| `restore(id, rel, { recover: true })` | the files of an encrypted backup that only the empty key opens, into a new folder of their own (`status().restore.folder`); ask the person first |
| `restore(id, rel, { replace, suffix, to })` | empty `rel`: everything. `rel` may be a list of 1 to 64 files and folders (#231): checked whole first (`bk_restore_list_valid`: each a safe relative path, "everything" only alone), then each restored by `bk_restore` with all its checks, one after the other (`bk_restore_list`); an item inside another listed folder comes with it once. `status().restore` adds `count`, `index`, `current` while it runs and `failed: [{ rel, error }]` (at most 8; `failedCount` all) |
| `remove(id)`, `path(id)` | delete a snapshot; its real path for Files |
| `unlock(passphrase, create)`, `lock()` | encryption. After an unlock `status().check` tells about the encrypted backups: `{ state: none\|running\|done, files, clear, empty, unknown, errors, count, backups: [{ id, clear, empty, unknown }] }` (at most 32 named) |

### Backups from the terminal (`lordos-backup`; since 0.8.9.6.3, approved by the maintainer 2026-11-29)

`/usr/bin/lordos-backup` (`server/src/cli/lordosbackup.c`) does from a terminal what the Backups app does, by asking
the running session: lord-server's one backup thread does every backup, restore and deletion, so a second engine never
works on a destination at the same time and nothing needs a lock between the two.

```
lordos-backup status [--json]                     destination, state, last and next backup, progress, last error
lordos-backup list [--json]                       the backups, oldest first (the newest with its numbers)
lordos-backup ls BACKUP [PATH] [--json]           what a backup holds in a folder of the home
lordos-backup now [--wait]                        back up now; --wait follows it to the end
lordos-backup stop | pause | resume | lock
lordos-backup restore BACKUP PATH... [--to DIR] [--replace] [--wait]     1 to 64 files and folders
lordos-backup restore BACKUP PATH... --recover [--wait]     only what wasn't protected in an encrypted backup, apart
lordos-backup delete BACKUP [--yes]
lordos-backup dest PATH | dest --clear            lordos-backup interval hourly|daily|weekly|manual
lordos-backup exclude add|remove PATH | exclude list                     lordos-backup battery on|off
lordos-backup unlock [--create] [--passphrase-stdin]
lordos-backup unlock [--recovery]                 in development (0.8.10.6): backups of the new encrypted kind, below
lordos-backup jobs [--json]                       in development: the jobs, where each is kept, when it was last made
lordos-backup now --all [--wait]                  in development: every job, to all its places
lordos-backup check [--json]                      are the encrypted backups right? exit 1 when they aren't
```

BACKUP is a backup's name (`2026-11-29-101500`), `latest`, or the unique start of a name. PATH is relative to the
home folder, `~/…` or an absolute path inside it. A restore keeps a changed file alongside with the same suffix the
app uses (`backup.restoredSuffix` in the person's language) unless `--replace`. A passphrase is read from the
controlling terminal with echo off, or one line of standard input with `--passphrase-stdin`; never from the command
line or the environment. Exit status: 0 done, 1 failed, 2 wrong command, 3 stopped before the end, 4 encrypted and
locked, 5 no session. `--json` prints `lord.backup`'s own objects (`status` adds `session`, `interval`,
`pauseOnBattery` and `exclude`; a change prints `{"ok":true}` or `{"ok":false,"code","error"}`). Texts:
`assets/locales/<lang>/backupcli.json`, plus the app's `backup.json` and `errors.json`.

**In development, for 0.8.10.6:** `list`, `ls`, `now`, `stop`, `pause`, `resume`, `lock`, `unlock`, `restore` and `delete` take `--job NAME` and `--dest NAME` (a destination's path or its disk's
name); without them it is the first job's first destination, as before. A name that could be more than one is refused, never guessed. Encrypted backups of the new kind
([BACKUP-KEYS.md](BACKUP-KEYS.md)) are opened with `unlock`: the password, or with `--recovery` the recovery key, typed on a terminal and nowhere else (no `--passphrase-stdin`). Those
that open with a security key are opened in the window, and the command says so. It is refused over SSH, with the screen locked, and while somebody watches from afar or an
agent works; the person sees a notice each time, with a button that locks them. The command never makes, changes or deletes a job, a destination or how a backup opens, and
never shows a recovery key.

The channel (`server/src/backup/bkcli.h`, `bkclisrv.c`; AGENTS.md "The lordos-backup command's session channel"):
`$XDG_RUNTIME_DIR/lordos-backup.sock`, 0600, only in a session's lord-server whose backups run; a peer must have
lord-server's uid and not be sandboxed (no Flatpak app, nothing in another root or mount, pid or user namespace). One
request line per connection: a closed set of verbs whose TAB-separated fields are checked as `lord.backup` checks them
(the snapshot id format, safe relative paths, absolute paths without control characters, the suffix), then handled on
the main thread by the same `backup_*` calls, with every check they make (the destination's rules, including the
refusal of the home folder itself, `fsops_allowed` for a restore's target). What only the disk knows (`list`, `ls`, a new
`dest`, the first `status`) leaves the peer waiting for its look, at most 50 s (2 s for `status`, which then says
"Checking the disk…"), without holding the desktop. One answer line: a digit and JSON or an
error code line. Without a session, `status`, `list`, `ls` and `exclude list` read `~/.config/lordos/backup.json` and
the destination read-only; every other command says no LordOS session is running.

An AI agent working in a Terminal can use the command: it reaches what the Backups window keeps for the person
(the window is person-only for Hands). The maintainer accepted this when approving the command.

### Tests and measurements

`make -C server test` → `build/backup-test` (`server/tests/backup_test.c`), **257 checks**:
snapshot, exclusions, fifo, symlinks stored as links, the destination inside the home folder, hard
links (same inode), a run interrupted in the middle of a 40 MB file and resumed (already copied
files are linked, no leftovers), restore (keep both, numbering, replace, creating folders, a
planted `.desktop`, `settings.json`, escapes through a link in the backup and in the home folder,
`..`, a destination outside the roots), pruning for space, retention over 90 days of hourly
backups, and encryption (sizes, round trips from 0 B to 1 MiB, a tampered byte, missing chunks,
the wrong key, a wrong passphrase, an encrypted snapshot with hard links, and a restore that
discards a tampered backup).

`build/backup-safes-test` (`server/tests/backup_safes_test.c`, ASan and UBSan): holes, open safes, sharing blocks, a full disk, and a copy and a
restore killed at each of their steps, with every `fsync` and `rename` of the engine watched. With a real kernel, in a throwaway virtual machine:
`tests/backup_safes_e2e.sh` and `tests/backup_powercut.sh`.

`build/backup-disk-test` (`server/tests/backup_disk_test.c`): the real `backup.c` with a disk that doesn't answer, at the
start, while a backup starts and copies, during a restore, unplugged, and with another destination chosen meanwhile. It
fails if an answer takes 50 ms, if the interface's thread makes any call that reads a disk, or if any thread makes one with
the mutex held (every such call is wrapped). `tests/backup_slowdisk_vm.sh` does it with a whole session and a real slow
device (dm-delay), in a virtual machine.

`build/backup-forged-test` (`server/tests/backup_forged_test.c`): a `.bashrc`, an autostart entry, a program, launchers, links and paths
with `..` put in an encrypted backup by somebody without the passphrase. None reaches the home; recovered, they are only in
their folder. No link is made, and all of them are in the list: with `..`, in a chain of three, at a recovery folder, in `bin`, at a
program; and all of them are made from a backup that isn't encrypted. Changes to the code that take each guard away are tried
against it.

`build/backup-check-test` (`server/tests/backup_check_test.c`): backups made wrong the way 0.8.10.4 made them, then found,
restored, and right in the next backup, with the old ones untouched.

`build/backup-enc-test` (`server/tests/backup_enc_test.c`): Lock, other settings, another destination, the disk unplugged, and
`encryption.json` unreadable, empty, of another kind or gone, each put at every point where a thread of `backup.c` lets go of the
mutex during a backup (33 points). After each one the destination is searched for the text of the home's files, and a
backup that says it is done is restored with its key.

`build/bkcli-test` (`server/tests/bkcli_test.c`, ASan and UBSan): every verb of the command's channel and each field's
limits, the formatter against the parser, answers, the id and path rules against the engine's own on 200,000 random
strings, the snapshots folder's name parts, the home folder's paths, and 300,000 random and mutated request lines
(whatever parses formats back to the same bytes). `make -C server e2e-backup-cli` (`server/tests/backup_cli_e2e.py`): a
headless `lord-server-test` in its own user and mount namespaces (an empty folder over the real home, tmpfs disks as
destinations) driven only by `lordos-backup`: destinations refused and taken, settings, `now --wait`, `list`, `ls`,
a restore of two lost files `--wait` (same bytes), keep-alongside and `--replace`, `--to`, hostile lines on the socket,
a peer from another user namespace refused, `delete`, encryption set up from stdin, locked backups (exit 4), a
passphrase typed on a terminal without echo, and the read-only answers without a session (70 checks).

Measured on VM 119 (4 vCPU Xeon Silver 4108, virtio disk on SSD), backing up the home folder
(3.8 GB, 13,436 files) to an ext4 image on a loop device:

| | |
|---|---|
| First full backup | 24 s; the thread used 0.3 s of user CPU and 8 s of system CPU (≈34 % of one core) |
| Next backup with no changes | 1.0 s (13,403 linked, 29 copied) |
| After changing 1.8 GB | 12.8 s (42 copied, 14,372 linked) |
| First encrypted backup (1.8 GB, 10,704 files) | 18.3 s |
| Wakeup latency of a thread every 10 ms during the backup | p50 0.1 ms, p99 0.2–2 ms (no backup: p99 0.26 ms) |
| Cold 64 KiB read during the backup, with `mq-deadline` | p95 59–75 ms at idle priority, 121 ms without it |
| Same with the `none` scheduler (the VM's) | p95 44–70 ms at idle, 61–74 ms without: `none` ignores priorities |

`ioprio` only has an effect with a scheduler that honours it (`mq-deadline`, BFQ); with `none`
(NVMe and the VM, by default) what protects the desktop is nice 19, dropping the page cache and
the thread not competing with the compositor for CPU (wakeup p99 of 2 ms at most). Setting
`LORD_BACKUP_NOPRIO=1` in the session environment turns off nice and ioprio, for measuring only.

### Pending

- Test "Pause on battery" on a laptop (the VM has no battery).
- Notice when the backup disk is plugged in (today it checks again every 5 minutes).
- Store the encryption passphrase in the session keyring.
- File versions (every backup of one file, browsable in Backups).
- RTL was reviewed in code (rows the engine mirrors, text with `start`/`end`, the progress bar in
  `ltr`); there is no Arabic screenshot.

## Logs (`apps/logs`)

LordOS's log viewer.

- **Sources** (sidebar):
  - **My logs:** the user's own systemd journal (`user-<uid>.journal` and its archived files);
  - **System:** the system journal. If the user can read it directly (group `systemd-journal` or
    `adm`) it is read like the user's own; otherwise an administrator gets it through the closed
    action `logs-system`; anyone else is told it needs an administrator;
  - **Kernel:** the kernel's messages (`_TRANSPORT=kernel`) from the readable journal;
  - **Alma - Hands:** the audit trail of what AI agents did through Hands: one record per call, with its own
    table, filters, time range, search, detail and export (`apps/logs/hands.jsx`; docs/HANDS.md "The audit
    trail" has the record's fields and the exported file's schema). The row and the view are `handsDeny:
    'never'`: no agent reads, opens or exports its own trail;
  - **LordOS:** the user's LordOS log files (see "Log files" below): the session's (`compositor`,
    `shell`, each with its previous session's `.prev`, then `xwayland`, `cloud`; a file's `.old`, the
    older part its 16 MB cap moved aside, is shown as "(older part)"), then **Apps** (`apps/<app>.log`),
    **Web apps** (`web/<app>-<profile>.log`) and **Older logs** (`cache/<name>.log`: what an older version
    left in `~/.cache/lordos`). Stamped lines show their time, level and subsystem; rclone's own lines in
    `cloud` too (since 0.8.8.10, #183: `2026/11/17 10:12:59 ERROR : …`, local time; the unstamped lines
    after one are the rest of its message, a provider's multi-line error); other lines (a Linux app's own
    output) get a level from their words (`sdk/logfile.js`). In `cloud`, a line about one account says
    which, as "provider · name": lord-server writes a line of its own after each rc call about an account
    that failed (`ERROR c1a2b3c4d: operations/list: …`, the id only), rclone's copy of it is folded into it
    and rclone's lines of the same second that end with the same error take the account too
    (`cloudAccounts`), and so do rclone's lines that name the account's remote (`c1a2b3c4d:`, since 0.8.9.1,
    #194). The list and the export show a row the same way (`rowText`, #194): the account's "provider ·
    name" before the message and a multi-line message on one line (` ⏎ ` for each break).
  - The sidebar scrolls (#199: with many apps' logs the last groups couldn't be reached) and each group
    (Journal, LordOS, Apps, Web apps, Older logs) folds with a disclosure triangle, like Mail's folders;
    the folded ones are kept in `settings.json` (`logs.collapsed`, `toggleGroup`). A folded group with the
    selected source inside shows its header selected.
- **Filters:** level (all, or only info, only warnings, only errors: until 0.8.8.10 each level showed the
  more urgent ones too, so a log of errors looked the same under every choice, #183), time range (15 min, 1 hour,
  24 h, everything; the journal is asked for that range, a LordOS file filtered by `inRange` since 0.8.9.1, #194:
  until then a file showed everything under each choice; an unstamped line goes with the line before it), process or unit (`[A-Za-z0-9@._:-]`, the same check as the C side), and free-text
  search in the message.
- **Live:** follows new entries as they arrive (see below) and keeps the view pinned to the bottom
  until the user scrolls up.
- **Detail:** the selected entry with its time, level, Cloud account (cloud.log), process, PID, UID, unit
  and boot id.
- **Export:** the filtered view as text, to the user's Documents folder (`userDirs()`, so
  `~/Documentos` in Spanish) through `fs.write`.
- A virtualized list (only the visible rows are drawn); at most 3000 entries per query and
  10,000 kept while following (older ones are dropped). The status bar shows counts and query time.

### Log files (`server/src/lordlog.c`)

Since 0.8.8.8 every LordOS log is under `/var/log/lordos`, rotated, and only its owner can read a
user's ones:

| File | Written by |
|---|---|
| `/var/log/lordos/lord-sessiond.log` | lord-sessiond (root; 0640) |
| `/var/log/lordos/lord-netd.log` | lord-netd (root; 0640) |
| `/var/log/lordos/lord-fand.log` | lord-fand (root; 0640; `LogsDirectory=` makes it writable under `ProtectSystem=strict`) |
| `/var/log/lordos/admin.log` | the administration helper (root; its refusals, by action name, never arguments, and the output of the programs it runs: dpkg, wpa_supplicant, openvpn, pppd) |
| `users/<user>/compositor.log` | lord-server (the compositor) |
| `users/<user>/shell.log` | the shell: React/QuickJS (`js: …` lines and their stacks) |
| `users/<user>/xwayland.log` | Xwayland |
| `users/<user>/cloud.log` | rclone (Cloud) |
| `users/<user>/apps/<app>.log` | each isolated native app (`lord-server --app`) and each Linux app |
| `users/<user>/web/<app>-<profile>.log` | each web app's lord-web (`web/probe.log`: the Store's probe) |

- **Folders.** `/var/log/lordos` is root's (0755), `users/` too (0711: everyone reaches their own folder,
  nobody lists the names). lord-sessiond makes `users/<user>` at each login, before it starts the session
  (and the login screen's, for `lordos-greeter`): every step is an `openat` from a folder opened with
  `O_NOFOLLOW|O_DIRECTORY`, `/var/log/lordos` and `users/` must be root's and writable by nobody else,
  and the user's folder is fixed with `fchown`/`fchmod` on its own fd to the user, 0700. A `users/<user>`
  that is a symlink, not a folder, or another uid's folder (an account removed and made again with
  the same name) is refused and left as it is, and the session falls back to `~/.cache/lordos`. Root
  never touches anything inside, and root's logrotate has no rule for it (see "Rotation").
  Migration `007-0.8.8.8-logs.sh` makes the first two folders too.
- **Which folder.** lord-server uses `users/<user>` only under lord-sessiond (`LORDOS_SESSIOND`), with
  `$HOME` the account's own home, and when that folder is a real folder of its uid with no group or
  other access; otherwise (a nested or development lord-server, a test with another `$HOME`)
  `~/.cache/lordos`, with the same names, so development keeps working and never rotates the running
  session's files.
- **Line format.** `2026-11-11T12:43:56.123-03:00 INFO  xwayland: starting Xwayland on :0`: local time
  with milliseconds and offset, `ERROR`/`WARN`/`INFO` (from the message's words: `fail…`, `error`, a JS
  `…Error`; `could not`, `cannot`, `warn…`), and the subsystem (the line's own `name:` prefix, else
  `compositor`, `shell` or the daemon). A small `lord-log` child stamps them: lord-server's (and each
  root daemon's) stderr is a pipe to it. It drains the pipe until the last writer is gone, so a crash
  loses nothing already written, and it ignores SIGTERM for that. The root daemons' lines still go
  to the journal as they were. A child with a log of its own (Linux apps, Xwayland, rclone) writes its
  own output as is, after a stamped "starting …" line from lord-server. lord-web's log is stamped too
  (since 0.8.9.6.2): its own lines and those of the WebKit, GLib and GStreamer
  processes it starts (docs/WEBAPPS.md, "The app's log").
- **The memory report** (0.8.9.1, `mem_report` in `server/src/main.c`). 10 minutes after login, then every 6 hours,
  lord-server writes a few `memory:` lines to `compositor.log`, right after a `malloc_trim(0)`: the process (RSS,
  anonymous, file-backed, huge pages), glibc's heap and each of its arenas, the image cache, the per-display scenes,
  the terminals (lines, cells, Instant Replay), the blur cache, each cached transform raster, the layer, the glyph
  cache, the nodes and QuickJS's own counters. `grep memory: /var/log/lordos/users/$USER/compositor.log` reads them;
  how to use them is in `docs/perf/MEMORY-HEAPTRACK.md`. One report is a trim and a few reads of `/proc`.
- **The previous session.** At login `compositor.log` and `shell.log` become `.prev` (they used to be
  truncated, losing the crash that ended the session). Only this does: `.prev` always means "the
  previous session", never the overflow of the current one (that is `.old`, below). Since 0.8.9.6.3 the two
  sessions before it are kept too, as `.prev2` and `.prev3` (newest first), so a session that ends at once again
  and again (the 2026-11-29 backup crash) no longer erases the first one's evidence. The Logs app still shows only
  `.prev`; the older two are read from the folder. At most about 100 MB per user (3 × 2 files × the 16 MB cap).
- **Rotation.** `/etc/logrotate.d/lordos` (`packaging/logrotate/lordos`; logrotate is a Recommends)
  rotates only the root daemons' files directly in `/var/log/lordos`: daily, 7 copies, compressed,
  `copytruncate` (the writer is the daemon's `lord-log` child holding the file with `O_APPEND`). Root's
  logrotate never works inside `users/<user>`: those folders and their `apps/` and `web/` are the
  user's, logrotate works on path strings, and a user could swap a subfolder for a symlink while it
  runs and have root create its copies anywhere.
- **The cap.** Every file, the users' and the daemons', is capped at 16 MB by its own writers, as the
  user who owns it: above that its newest part goes to `<name>.log.old` (replaced each time) and the
  file is emptied in place, so programs holding it with `O_APPEND` go on at its start. It is checked
  when a log is opened, after every MB that a `lord-log` child writes, and every minute by the session's
  `lord-log` child for the other files (`apps/`, `web/`, `xwayland.log`, `cloud.log`). An isolated app
  (`lord-server --app`) writes to a pipe, not to its file: before its sandbox and before any of its
  code runs, a `lord-log` child takes the file over and copies the app's bytes as is (never parsing
  them), checking the cap after every MB, so an app writing in a loop can't fill `/var` between the
  minute's checks. A user's folder therefore holds at most about 32 MB per log name, plus the previous
  session's `compositor.log.prev` and `shell.log.prev`.
- **Tests.** `make -C server build/lordlog-test` (names, folders against symlink tricks, the cap,
  rotation, the format and `lord-log` end to end, in a temporary folder) and
  `node server/tests/logfile_test.mjs` (the Logs app's parser).

### Our own journal reader (`server/src/logs/journal.c`)

No libsystemd and no `journalctl`. The files are read with `pread` and a small block cache, never
`mmap`: journald can shrink or rewrite a file and `mmap` would turn that into `SIGBUS` inside
lord-server.

- **Format:** header `LPKSHHRH`, the entry-array chain, ENTRY and DATA objects, in both the regular
  and the **compact** layout (Debian 13's systemd 257 writes compact files). Fields used: `MESSAGE`,
  `PRIORITY`, `SYSLOG_IDENTIFIER`, `_COMM`, `_PID`, `_UID`, `_SYSTEMD_UNIT`, `_SYSTEMD_USER_UNIT`,
  `_BOOT_ID`, `_TRANSPORT`; the time comes from the entry header.
- **Compression:** XZ through our own decoder (`server/src/pkg/xz.c`) and LZ4 with a small block
  decoder of its own. **ZSTD is not decoded yet:** those fields show as `[zstd-compressed]`. journald
  compresses only fields over 512 bytes, so it is rare (8 of 39,504 entries on VM 119).
- **Hostile input:** every offset and size is checked against the file size, the entry-array chain
  must always move forward (no loops), and sizes are capped (1 MiB per object, 16 KiB per message).
- **Several files:** active and archived (`*.journal~`, `@…`) files from `/var/log/journal` and
  `/run/log/journal`, merged by time.

### Permissions

- **The user's own logs** are read by lord-server **as the user**: the kernel and journald's ACLs
  decide. `user-<uid>.journal` is readable by its owner; the system journal only by
  `systemd-journal`/`adm`.
- **System logs for administrators** go through `logs-system` (`server/src/logs/logs_admin.c`,
  `LOGS_ADMIN_ACTIONS`, administrators only, `A_FORK`):
  - the argument is `key=value` lines validated as root (`jq_parse`): `since`/`until` (seconds or
    µs), `prio` 0–7, `kernel` 0/1, `match` (`[A-Za-z0-9@._:-]`, up to 95), `grep` (no control
    characters), `limit` 1–5000;
  - the paths don't come from the user: `/var/log/journal/<machine-id>/system*.journal*`;
  - it runs no program; it streams one JSON `LOG` line per entry and `OK <n>`.
- `lord.logs.files()`/`tail(name)` only read the user's own log folder (and the old `~/.cache/lordos`): a
  name is `[<apps|web|cache>/]<safe name>.log[.prev|.old]`, a safe name is `[A-Za-z0-9._+-]` not starting with `.` or
  `-`, and each file is opened with `openat` and `O_NOFOLLOW` from its folder, opened with `O_NOFOLLOW` too.
  `lord.logs.dir()` says which folder that is.

### Live follow without polling

`lord.logs.follow(true)` adds inotify watches on the journal directories and the user's log folders (the
folder, `apps/`, `web/`, and the old `~/.cache/lordos`).
Queries run in a lord-server thread; the thread and inotify share one epoll fd in the main loop
(`logs_fd()`), so the compositor never waits for a read. When something changes, JS gets
`__lordLogs('journal')` or `__lordLogs('file', name)` and asks only for the entries after the
newest one it has (at most about once a second). With the app closed there is no watch and no
thread work.

### API (`lord.logs`, `sdk/logs.js`)

| Call | Returns |
|---|---|
| `logs.sources()` | `{ user, system, uid }`: how many user files, whether the system journal is readable directly |
| `logs.query({ scope: 'user'\|'system', since, until, prio, kernel, match, grep, limit })` | promise of `[{ t (µs), s, p, pid, uid, k, id, u, b, m }]`, oldest first |
| `logs.system(query)` | the same through `logs-system` (administrators) |
| `logs.files()`, `logs.tail(name, bytes)` | the LordOS logs and the end of one of them (up to 1 MB) |
| `logs.follow(on)`, `logs.onChange(fn)` | live follow (`'journal'` or `'file'`, name) |

### Tests and measurements

- `make -C server test` → `build/journal-test`: synthetic journal files written by the test (regular
  and compact, an LZ4 field and an XZ field, a ZSTD field that must show the marker), queries and
  filters, JSON, every truncation of a file, 3000 random corruptions and an entry-array loop; none
  may crash or read out of bounds.
- **Against `journalctl`** on VM 119 (`build/journal-test dump <file>` vs `journalctl --file <file>
  -o json`), all the real journal files: **39,504 entries, 0 differences** in count, time and
  message; 8 messages compressed with ZSTD show the marker.

  | File | Entries | Differences |
  |---|---|---|
  | `system.journal` + 2 archived | 12,394 + 7,733 + 10,361 | 0 (8 ZSTD) |
  | `user-1000.journal` + 2 archived | 3,639 + 2,427 + 2,950 | 0 |
- **Speed** (`build/journal-test bench`): `system.journal` with 12,403 entries opens in 0.6 ms,
  decodes all in 14 ms (**~880,000 entries/s**) and returns the newest 1000 in 3.1 ms; the user
  journal (3,655 entries) in 0.3 / 5.5 / 3.5 ms.

### Screenshots (VM 119)

| | |
|---|---|
| ![my logs](logs.png) | ![system](logs-system.png) |
| My logs: the user's journal, read as the user (164 entries in 5 ms) | System, 24 h, through `logs-system` (lord is in `sudo` but not in `adm`): 3000 entries in 109 ms, with the detail of an entry |
| ![search](logs-search.png) | ![live](logs-live.png) |
| Search "lord-netd": its DHCP renewals every ~4.5 min (T1 of a 10 min lease) | Live: `logger` lines sent over ssh after the view opened (7 and 8) appear without reloading |

Export of the "lord-netd" view: `~/Documentos/Registros-20261018-035235.txt`, 203 lines.

### Pending

- A ZSTD decoder of our own (or showing those fields in full).
- RTL screenshot (the layout uses `start`/`end`; checked in code only).


## Clock (`apps/clock`)

World clock, alarms, timer and stopwatch, like GNOME Clocks.

| Tab | What it does |
|---|---|
| World clock | Local time plus the cities you add (search over tzdata's `zone1970.tab`), with an analog face, "today/tomorrow/yesterday", the hour difference and the zone abbreviation (CEST, AEDT…) |
| Alarms | Time, repeat days (or just once), label, on/off, edit and delete. Shows how long until the next one |
| Timer | Hours, minutes and seconds or presets (1–30 min), pause and resume, progress bar |
| Stopwatch | Laps with split and total; the fastest in green and the slowest in red |

### Another city's time: our own TZif reader

The process time zone is never touched to compute another city's time: `setenv("TZ")` would change
the `Date` of the whole theme (the bar, the other apps). Instead:

- `server/src/ui/tzif.c` reads the TZif files in `/usr/share/zoneinfo` (RFC 8536, versions 1 to 4:
  the 64-bit block, binary search for the transition, and the footer with the POSIX TZ rule for
  dates after the last transition) and evaluates POSIX rules (`CET-1CEST,M3.5.0,M10.5.0/3`, `Jn`,
  `n`, `Mm.w.d`, negative or >24 h times, `<+0545>` names).
- **Validated:** zone names only allow `[A-Za-z0-9/_+-]`, no `..` and no leading `/`; the real path
  (tzdata uses links) must stay inside `/usr/share/zoneinfo/`; regular files up to 1 MB; every count
  and index in the file is checked before reading.
- **JS:** `lord.time.zoneOffset(zone, unixSeconds)` → `{ offset, abbr, dst }` or `null`
  (`server/src/ui/js_help.c`, which adds it to the `lord.time` object created by `js_sys.c`).
- **Test** (`make -C server test` → `build/tzif-test`, `tests/tzif_test.c`): POSIX rules at known
  instants (Europe, Australia, the US, Nepal, zones without DST), a TZif v2 built inside the test
  with **every truncated prefix** (each must fail without over-reading) and an invalid type index,
  and a comparison against glibc (`localtime_r` with `TZ`) in 24 tricky zones (Lord Howe, Chatham,
  Casablanca, Gaza, Santiago, Kathmandu, St Johns…) every ~3 days from 1970 to 2045:
  **216,168 instants, 0 differences** on VM 119.

### Alarms with the app closed (`sdk/alarms.js`)

Alarms, the timer and the stopwatch live in the SDK, not in the window: `startShell` calls
`startAlarms()` once per session. So they ring with Clock closed and also with the session in the
background (fast user switching, or viewed only from the browser): the `lord-server` session keeps
running, and so does its JS.

- **Storage:** `settings.clock = { alarms: [{ id, h, m, days, label, on, snooze, fired }],
  cities: [...] }` in `~/.config/lordos/settings.json`. `fired` is the instant it last rang, so it
  does not ring again when the session restarts.
- **No polling:** a single `setTimeout` until the next thing due (alarm, snooze or end of the
  timer). It is re-armed when the alarms change (settings subscription).
- **Clock changes and suspend:** `lord-server` timers use `CLOCK_MONOTONIC`, which does not advance
  while suspended. So the wait is cut into slices —1 minute if something is due within the hour,
  10 minutes otherwise— and each wake-up recomputes with the real time. Anything that should have
  rung less than 10 minutes ago still rings; older ones are dropped (yesterday's alarm does not ring
  after a long suspend). With no alarms and no timer there is no timer at all.
- **When it rings:** a sticky [notification](#session-notifications-sdknotifyjs) with "Stop" and
  "Snooze 9 min", plus the `notify` sound from `lord.sound.play` every 2.5 s for one minute or until
  the notification is touched. One-time alarms switch themselves off. The timer notifies the same
  way, with "Repeat".
- **Menu bar:** `registerStatusItem('clock', …)` shows ⏱ with the time left on the timer (redrawn
  every second only while it runs) or ⏰ with the time of the next alarm if it rings within 24 h.
  A click opens Clock on that tab.

### Menu bar status items (`sdk/statusitems.js`)

`registerStatusItem(id, Component, order)` and `<StatusItems color />`: an optional registry so
system apps can show something in the theme's bar, like the "menu extras" of popular desktop systems. The `default` theme
(next to the privacy indicators) and `classic` (in the taskbar) draw it; a theme that does not draw
it simply doesn't show them.

An item with a panel (Cleaner, the network item, a third-party app's menu) places it with
`statusPanelAt(button)` inside `<Overlay anchor={button}>`, and the privacy indicators do the same:
the panel opens toward the middle of the button's display (`sdk/statusplace.js`), below a bar at the
top (Flow's menu bar, a Classic taskbar moved to the top) and above the Classic taskbar at the
bottom, its default. Before 0.8.8.4 they always opened below, so on the bottom taskbar only their top
edge showed under the bar ([#29](https://github.com/lordbasex/LordOS/issues/29)). `classic` draws
the items 40 px tall, as tall as its buttons, so a panel clears the bar. Tested by
`server/tests/statusplace_test.mjs`.

### Session notifications (`sdk/notify.js`)

LordOS had no notifications (only the short clipboard toast). Now there is one shared by every app,
mounted by `startShell`, so it shows with any theme:

```js
import { notify, dismissNotification, notifyHistory } from '@lordos/sdk';
const id = notify({
  app: 'backup',                       // its icon and name (appName) in the banner
  title: t('backup.notify.doneTitle'), // texts arrive already translated
  body: '1234 files',
  actions: [{ id: 'open', label: t('backup.notify.open'), primary: true, run: () => wm.open('backup') }],
  sound: true,                         // the "notify" sound (lord.sound.play)
  sticky: false, timeout: 6000,        // sticky: stays until an action or the × is pressed
  onClose: (reason) => {},             // 'closed', 'action' or the action id
});
dismissNotification(id);
```

- At the top, on the end side of the line (right; left in Arabic or Hebrew), below the theme's
  `workArea`; up to four at a time, newest on top.
- Clicking the banner runs the first action; the × closes it.
- `notifyHistory`: the last 50 of the session, in memory only.
- Up to three actions per notification. The API is stable: Clock and Backups use it.
- Linux apps reach the same banners through the session's `org.freedesktop.Notifications` server
  (`server/src/hw/notifyd.c`), with per-app settings in Settings → Notifications (`SETTINGS.md`).

### Screenshots

| | |
|---|---|
| ![world clock](clock-world.png) | ![alarm](clock-alarm.png) |
| World clock with several cities | The alarm rings with Clock closed: notification with Stop and Snooze, ⏰ in the bar |

## Help (`apps/help`)

LordOS help and tips: a help viewer and a tips app.

- **Articles:** one per app and per feature (desktop, windows, Search, clipboard, keyboard and
  input methods, Linux apps, touchpad, network, VPN, users and sessions, remote desktop, privacy,
  printing, sound, updates, settings, appearance, language, and the system apps). 44 articles in
  `assets/help/{en,es,pt}/<id>.md`, written from the documents in `docs/`. English is the default;
  es and pt are translations.
- **Sidebar** by section (Getting started, The desktop, Apps, System, Settings), with each app's
  icon, and **search** over titles, keywords and text, with a snippet of the match.
- **Rendered with the SDK's `<Markdown>`** (the same as Notes): headings, lists, tables, code.
- **Custom links** in the text: `[Settings → Network](settings:network)` opens that Settings
  section (`wm.open('settings', { args: { section } })`, which Settings already accepted);
  `[Files](app:files)` opens an app; `[VPN](help:vpn)` another article. An app's article has an
  "Open <app>" button.
- **Help menu** in the `default` theme: "LordOS Help" and "Welcome to LordOS".

### Article format

```markdown
---
title: Clock
app: clock          # the app it explains ("Open" button and icon)
section: apps       # start | desktop | apps | system | settings
order: 41
keywords: alarm, timer, stopwatch
---
# Clock

Markdown text…
```

**Fallback to English:** the list is the English one plus any extra articles of the interface
language; each article is read in the interface language and, if that file is missing, in English.
To add a language, copy the `en` folder and translate.

### Reading: `lord.help` (`server/src/ui/js_help.c`)

| Call | Returns |
|---|---|
| `lord.help.list(lang)` | `[{ id, title, app, section, order, keywords }]` (each `.md` header) |
| `lord.help.read(lang, id)` | the article text or `null` |

Read-only, like `lord.locale.catalog`: language and id only allow `[a-z0-9-]` (no dots or
slashes), so nothing outside `<assets>/help/` can be reached; `O_NOFOLLOW`, regular files up to
256 KB. In the SDK, `help` (`sdk/help.js`): `list`, `read`, `search`, `open(id)`, `startTour()` and
`link(url)`.

### Search

`sdk/spotlight.js` now has a source registry, `registerSpotlightSource(id, fn)`. Help registers
its own: articles appear in the "Help" section with a snippet in the preview, and Enter opens the
article. The section title comes from `shell.spotlight.section.<id>`.

### "Welcome to LordOS"

A six-step tour (welcome, the desktop, Search, Settings with buttons to Appearance, Network and
Users, the system apps, and where help is), with "Skip", "Back" and "Next".

- It opens by itself **the first time** the session starts: `startShell` calls `maybeStartTour()`,
  which writes `welcomeShown: true` to the settings before opening it (it doesn't come back even if
  the window is closed). It doesn't appear on the live system, where the installer opens instead. On a new
  account's first session it waits for the first-start desktop chooser (0.8.9, `SETTINGS.md`, "First start") and
  opens when the person presses Start.
- It can be watched again from the Help sidebar or the Help menu.
- Its texts live in `assets/locales/<lang>/help.json` (`help.tour.<n>.title|body`).

### Screenshots

| | |
|---|---|
| ![welcome](help-welcome.png) | ![article](help-article.png) |
| "Welcome to LordOS" on first login | An article opened from Search, with links to other articles |
| ![spotlight](help-in-search.png) | |
| Search finds Help articles | |

### Pending

- Images inside articles (`<Markdown>` already draws them; per-language screenshots are missing).
- A table of contents in long articles (`markdownHeadings` already exists).
