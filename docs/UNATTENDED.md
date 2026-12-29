# Unattended install

The live ISO can install LordOS with nobody at the keyboard, from a configuration file. It is meant for test
machines and for installing the same setup many times. It is never the default: it starts only from its own
boot menu entry, and it stops, touching nothing, at the first thing that is missing or doesn't match.

- The program: `server/src/install/autoinstall.c` (`/usr/lib/lordos/bin/lord-autoinstall`), run by
  `lordos-autoinstall.service`.
- The install itself is install-run's own code (`server/src/install/install.c`, [ISO.md](ISO.md)): the same
  partitions, copy, configuration and boot loader as the graphical installer.
- Tests: `server/tests/autoinstall_test.c` and `server/tests/install_plan_test.c` (`make -C server test`).

## How it runs

1. Boot the live ISO and pick **Install automatically · lordos-auto.conf: erases the disk it names** in the boot
   menu. The entry adds `lordos.auto=1` to the kernel command line, shows the boot as text (no splash) and also
   writes it to the first serial port.
2. `lordos-autoinstall.service` starts before the login screen. It runs only with `lordos.auto=1` and only on
   the live system.
3. It waits up to 20 seconds for a file system labelled **`LORDOSAUTO`** (FAT, ISO 9660 or ext4: a USB stick,
   a small second disk or a small ISO), mounts it read-only and reads **`lordos-auto.conf`** from its top
   folder. The file may be at most 16 KB.
4. It checks the file and the disk (below). Anything wrong: it prints `lordos-auto: STOP <reason>. Nothing was
   changed on any disk.`, and the live system starts as usual.
5. It installs, printing the installer's progress (`progress partition|copy|configure|bootloader <done>
   <total>`), then restarts, powers off or stays, as `after` says.

What it printed is on the screen, on the serial port, in `journalctl -u lordos-autoinstall` and, as one line
(`DONE …`, `FAILED <error code>` or `STOP <reason>`), in `/run/lordos-auto/result` until the next restart.

## lordos-auto.conf

`key = value` lines. Lines starting with `#` and empty lines are ignored. Every key has to be one of these:
a misspelled key stops the install instead of falling back to a default.

| Key | Required | Default | Meaning |
|---|---|---|---|
| `disk` | yes | | the target disk's name in `/dev`, such as `vda`, `sda` or `nvme0n1` |
| `disk_bytes` | yes | | that disk's exact size in bytes (`lsblk -bdno SIZE /dev/vda`). Another disk is never erased by mistake |
| `mode` | | `erase` | `erase`: the whole disk. `free`: beside another system, in the disk's largest free region ([ISO.md](ISO.md), "Install in free space"). `manual`: exactly the partitions `plan` describes (since 0.8.10; below) |
| `erase` | with `mode = erase` | | `yes`: says, in the file, that the disk gets wiped. Refused in the other modes |
| `plan` | with `mode = manual` | | install-run's own plan fields as one line of JSON (below). In modes `erase` and `free` it may hold only `boot` |
| `accept_warnings` | when the disk holds Windows | `none` | the Windows warnings the file accepts, exactly the ones the disk raises: `W1,W2,W3,W4` (below) |
| `erase_apple_efi` | to erase the EFI partition of a MacBook Pro with a T1 chip | `no` | `yes`: says, in the file, that this computer's Touch Bar, camera and light sensor will stop working (below). In development |
| `boot` | | how the live system started | `uefi` or `bios`. install-run refuses a plan whose `boot` isn't how the live system really started |
| `dry_run` | | `no` | `yes`: every check of a real install, then the exact list of writes on the console, and nothing written |
| `user` | yes | | the account's user name: lowercase letters, numbers, `-` and `_` |
| `fullname` | | the user name | the name shown on the login screen |
| `password_hash` | yes | | the password as a hash: yescrypt (`$y$…`) or SHA-512 (`$6$…`). The password itself never goes in the file |
| `ssh_key` | | | one public key line, written to the user's `~/.ssh/authorized_keys`. It works once remote login is turned on (Settings → Sharing): the image has no SSH server |
| `hostname` | yes | | the computer's name |
| `lang` | | `en` | the interface language: `en`, `es`, `pt`, `fr`, `it` or `lt` (the installer checks only the form of the id) |
| `locale` | | `en_US.UTF-8` | formats and Linux programs' language, from `/usr/share/i18n/SUPPORTED` |
| `timezone` | | `UTC` | such as `America/Argentina/Buenos_Aires` |
| `keyboard`, `keyboard_variant` | | `us`, none | the XKB layout and variant |
| `swap` | | `0` | a swap file, in MiB, up to 16384 |
| `autologin` | | `no` | `yes`: the user is signed in at boot, without the login screen (Settings → Users can turn it off) |
| `after` | | `reboot` | `reboot`, `poweroff` or `stay` (the live system starts) |
| `test_fail` | | | test machines only (below): `partition`, `grub-pc`, `grub-efi` or `efibootmgr` |

A key may appear only once: a second `disk`, `mode` or `plan` line stops the install instead of replacing the first.

An example:

```
# LordOS unattended install
disk = vda
disk_bytes = 34359738368
mode = erase
erase = yes
user = alex
fullname = Alex Rivera
password_hash = $y$j9T$...
hostname = lordos-test
lang = en
locale = en_US.UTF-8
timezone = UTC
keyboard = us
autologin = yes
after = reboot
```

Making the hash, on any Debian or LordOS system: `mkpasswd -m yescrypt` (package `whois`) or
`openssl passwd -6`. Both ask for the password without showing it.

## Mode manual: a plan of partitions (0.8.10)

`mode = manual` installs exactly what the graphical installer's "Choose partitions" step would send, with the same
root-side checks: `plan` carries the partition fields of install-run's plan (the plan contract,
[ISO.md](ISO.md)), on one line:

| Plan field | Meaning |
|---|---|
| `tableTag` | **required**: install-disks' tag of the disk's partition table (its GUID and the CRC of its entries). The plan applies only to that exact table: any change to the table since the plan was written stops the install. Without it, `lord-autoinstall` stops and prints the disk's current tag |
| `delete`, `create` | partitions to delete (`"3"`) and to create (`"root:S:E,home:S:E,swap:S:E"`, in sectors, 1 MiB aligned), as the wizard sends them; roles `root`, `boot`, `esp`, `home`, `var`, `varlib`, `varlog`, `srv`, `opt`, `swap`, `bios` |
| `rootPart`, `homePart`, `swapPart`, `espPart`, `bootPart`, `varPart`, `varlibPart`, `varlogPart`, `srvPart`, `optPart` | existing partitions used for a mount point (numbers) |
| `homeFormat`, `espFormat` | `true` to format an existing /home or EFI partition; `false` keeps it as it is |
| `fs` | the file system of each new one, `"root:ext4,home:xfs,var:btrfs"`: ext4, and xfs or btrfs when the live system has their tools (install-disks reports `fsAvail`); `/boot` is ext4 only |
| `typed` | **for every existing partition the plan erases** (deleted, or formatted: rootPart, swapPart, …): `{"sda3": "sda3"}`, as a person would type its name in the installer. A missing or extra name stops the install |
| `boot` | `uefi` or `bios`, like the file's `boot` key (the two must agree) |

Nothing else can come from the plan: `mode`, `disk`, the account, `swap`, the free region, `dryRun`, `acks` (from
`accept_warnings`), `eraseAppleEfi` (from `erase_apple_efi`) and the
fields only the unattended install may use are `lord-autoinstall`'s own, and a plan naming one stops the install.
Every key has one kind (string, partition number, `true`/`false`, the `acks` array, the flat `typed` object);
strings are plain printable ASCII, without escapes.

Templates ("Simple", "Separate /home", "Server") are the wizard's way of filling such a plan: an unattended
install takes the resulting plan, not the template's name (the harness sizes them with the wizard's own
`apps/installer/templates.js`).

An example, the #333 layout on a BIOS computer: `sda1` bios_grub, `sda2` an EFI partition, `sda3` another Linux,
`sda4` and `sda5` data. `sda3` becomes `/`, everything else stays as it is (GRUB goes into `sda1` and the first
sectors of the disk, as the last step):

```
mode = manual
boot = bios
swap = 2048
plan = {"tableTag":"ebb8a43cc6459d4c8b32e5d8847e460d-8de3a0f9","rootPart":3,"typed":{"sda3":"sda3"}}
```

In modes `free` and `manual` the install always starts with install-run's own dry run (the same checks, nothing
written): every write it would make is printed (`lordos-auto: LOG write {...}`), and any refusal stops the
install there with `STOP install-run refused the plan: <code>`, before a single write. `dry_run = yes` ends there.
`lord-autoinstall --check FILE`, run as root on the live system, does the same dry run.

## A MacBook Pro with a T1 chip (`erase_apple_efi`)

On MacBookPro13,2, 13,3, 14,2 and 14,3 the Touch Bar (with Escape and F1–F12), the camera and the light sensor start from files on the disk's
EFI partition, and stop working until macOS is installed again and started once if an install erases it
([ISO.md](ISO.md), "MacBook Pros with a T1 chip"). On those four models:

- `mode = erase` stops unless the file has `erase_apple_efi = yes`, whichever the disk. On a USB disk, or one with no EFI partition, the message says
  that those files are on the computer's own disk and that this one isn't expected to hold them;
- `mode = manual` stops, before any write, when the plan deletes or formats an EFI partition and the file doesn't have it;
- `mode = free` leaves that partition alone, so it needs nothing, and a file with `mode = free` and `erase_apple_efi = yes` is refused.

On any other computer `erase_apple_efi = yes` stops the install: the file was written for another machine. `no` is the same as leaving it out.

## A computer with a 32-bit EFI

In development ([ISO.md](ISO.md), "64-bit computers with a 32-bit EFI"). Nothing goes in the file for it. In modes `free` and `manual`, when the EFI
partition that is kept already has another system's `EFI/BOOT`, or can't be read, the install stops before anything is written: LordOS can start only from there on
such a computer, and it doesn't touch another system's files. `dry_run = yes` says the same. `mode = erase` has no such limit.

## A disk with Windows (`accept_warnings`)

Before anything else on the disk, in every mode, `lord-autoinstall` makes the installer's own Windows probe
(`server/src/install/winprobe.c`): BitLocker (W1), encryption Windows may turn on by itself (W2: UEFI with
BitLocker, or Windows and a TPM), Windows hibernated or closed with Fast Startup (W3) and an NTFS volume not closed
cleanly (W4); a state it can't check counts as the warning. When the disk raises any, the install goes on only if
`accept_warnings` lists **exactly** those warnings, the same rule as the person's switches in the graphical
installer. Otherwise it stops, naming each warning and the partitions that raise it, and the line to write:

```
lordos-auto: STOP /dev/sda raises Windows warnings the file doesn't accept: W1 (BitLocker: sda5, sda6), W2 (Windows
may turn on encryption by itself), W3 (Windows hibernated or closed with Fast Startup: sda3), W4 (an NTFS volume not
closed cleanly: sda3). An unattended install goes on only with accept_warnings = W1,W2,W3,W4 (exactly the warnings
of this disk; docs/UNATTENDED.md). Nothing was changed on any disk.
```

A warning listed that the disk doesn't raise stops it too. The accepted list goes to install-run as the plan's
`acks`, which checks it against its own fresh probe again.

## Test failures (`test_fail`)

To prove the installer's undo on a test machine, `test_fail` makes one program report a failure **after it really
ran**: `partition` (the sgdisk call that writes the table), `grub-pc` (GRUB written to the disk's first sectors and
the bios_grub partition), `grub-efi`, `efibootmgr`. install-run then has to put back what it saved (the partition
table, sector 0 and the bios_grub contents) and say `FAILED`. It works only when the kernel command line also has
`lordos.autotest=1`, which no boot menu entry has (the harness boots the ISO's kernel with it directly); otherwise
the file stops the install.

## What it checks before touching anything

- It was started from the boot entry (`lordos.auto=1`) on the live system.
- The `LORDOSAUTO` file system exists and `lordos-auto.conf` is a regular file of at most 16 KB.
- Every line is `key = value` with a known key; numbers are numbers.
- `/dev/<disk>` exists, is not the disk the live system started from or the one holding `lordos-auto.conf`,
  and has exactly `disk_bytes` bytes. The installer then checks it is in its own list of installable disks,
  at least 8 GiB, and not mounted.
- An erase install has `erase = yes`. An install in free space finds a region that qualifies. A manual install's
  plan has only the fields above, its `tableTag` is the disk's table now, and install-run's dry run accepts it
  (which checks `typed` and `acks` against the disk itself).
- `password_hash` is a yescrypt or SHA-512 hash that `crypt(3)` accepts; `ssh_key` is one plain public key
  line (no `command=` or other options).
- Then every check of the graphical installer: user name, computer name, language, region, time zone and
  keyboard.

The fields only the unattended install may use (`passwordHash`, `sshKey`, `autologin` in install-run's
plan) are refused when the plan comes from anywhere else: the graphical installer can't send them.

## The LORDOSAUTO disk

`tools/iso/make-auto-disk.sh lordos-auto.conf lordos-auto.iso` makes a small ISO with the file, labelled
`LORDOSAUTO`, to attach to a virtual machine as a second CD drive. On a USB stick: a FAT file system labelled
`LORDOSAUTO` (`mkfs.vfat -n LORDOSAUTO /dev/sdX1`) with the file in its top folder.

## In Machines (the LordOS card)

Machines' **LordOS** download card uses this same install for "Install without questions" (since 0.8.9.5;
[VIRTUALIZATION.md](VIRTUALIZATION.md) 3.9, "The LordOS card"): `lord-vm` boots the ISO's `live/vmlinuz` and
`live/initrd.img` with `lordos.auto=1` on the command line (no boot menu), with a small FAT disk labelled `LORDOSAUTO`
that holds the `lordos-auto.conf` it wrote from the assistant's Set up step (`server/src/vm/vmunattend.c`): the
machine's system disk with its exact size, `erase = yes`, the account with the password's SHA-512 hash, the computer's
name, language, region, time zone and keyboard, `autologin = no` and `after = reboot`. The restart ends that first
start; the kernel, the seed disk and the ISO are removed and the machine starts the installed system.

## On a virtual machine (Proxmox)

1. A machine with the target disk, the live ISO and the `LORDOSAUTO` ISO as two CD drives, booting from the
   live ISO first.
2. Pick the entry in the boot menu (it is the last one).
3. After the restart, the live ISO's menu starts its default entry, which doesn't install: take the CD out,
   or put the disk first in the boot order.

## What it doesn't do

- It doesn't download anything: the system installed is the ISO's.
- The Raspberry Pi image has no installer, so it has no unattended install.
- No encrypted disk and no second account. Other layouts only as an explicit `mode = manual` plan.

## Test (November 3)

A development ISO of this branch on a Proxmox virtual machine (VM 127: 4 CPUs, 4 GB, a 32 GB VirtIO disk, SeaBIOS),
with the live ISO and a `LORDOSAUTO` ISO made by `make-auto-disk.sh` as two CD drives:

| Check | Result |
|---|---|
| `make -C server test` | `autoinstall-test` 18 checks and `install-plan-test` 40 checks pass; the suites 26 passed, 0 failed |
| The boot menu | Install automatically is the last entry; the menu still starts the live system by default |
| An erase install of `/dev/vda` from the file, `autologin = yes`, `after = reboot` | found the file in about 8 s, printed the plan, partitioned, copied, configured and installed the boot loader in 72 s, printed `DONE` and restarted; the whole log on the serial port |
| The installed system, started from the disk | reached the desktop signed in as the file's user, with no login screen |
| 0.8.8.8 (development build tested on VM 127, 2026-11-10): an erase install with `lang = es`, `ssh_key`, `after = poweroff`, then Settings → Sharing → Remote login turned on | installed and powered off in about 90 s; the desktop started in Spanish, signed in; with remote login on, `ssh` with the file's key logged in with no password and the host key fingerprint was the one Settings shows |
| The same entry with `disk_bytes` one byte off | `STOP /dev/vda has 34359738368 bytes, lordos-auto.conf expects 34359738369`; the disk's partition table identical before and after, and the live system started |

Not tested yet: mode `free`, a USB stick with a FAT
`LORDOSAUTO` file system, UEFI firmware and the arm64 ISO.

## The installer harness (0.8.10)

Two Proxmox machines exist only for the installer: VM 129 `lordos-inst-bios` (SeaBIOS, i440fx, virtio-scsi `sda`,
160 GB) and VM 130 `lordos-inst-uefi` (OVMF without Secure Boot, q35, same disk). Each has a snapshot
`layout-base` with a disk built from files on the host (never by hand):

- 129, the #333 layout: GPT, a 1 MiB bios_grub holding a known pattern (another system's GRUB), a 513 MiB FAT32
  ESP, "Zorin OS 17" on ext4 (`/etc/os-release`), two ext4 data partitions with marker files of known sha256, a
  known boot-code marker in sector 0, about 147 GiB free (room for the "Separate /home" and "Server" templates).
- 130: an ESP with Windows' and Zorin's loaders, the Microsoft reserved partition, an NTFS "Windows" (with
  `Windows/System32`, a `hiberfil.sys` starting with `HIBR`, and the volume's dirty flag set), an NTFS recovery
  partition, a BitLocker volume and a BitLocker To Go volume (their `-FVE-FS-` headers; blkid says
  `TYPE=BitLocker`), Zorin, two data partitions; about 139 GiB free.

Each run rolls the machine back, hashes every partition and records every raw GPT entry and sector 0 before the
install, boots the live ISO with the scenario's `lordos-auto.conf`, hashes again, and checks: the partitions the
plan keeps identical byte for byte (contents and GPT entry), the ones it may change (bios_grub, a shared ESP),
sector 0, the new system's `/etc/fstab` against the expected mount points, and a screenshot of the installed
system's first boot. The failure scenarios check that sector 0, bios_grub and the table are back as they were.


