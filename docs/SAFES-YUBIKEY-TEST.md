# Safes: trying a real YubiKey 5C NFC

Safes have only been tried with our software security key (`tests/fido-soft`). This is the shortest way to try a real one before a
release: the key is plugged into this computer and handed to a throwaway virtual machine, about 15 minutes. **The machine and its command
were started once without a key, on another computer.** Tries 1, 2, 4 and 5 passed with a real key on 2026-12-28, without the machine: see "Results". Only the USB side of the key is used, not its NFC.

What it does to the key: two or three credentials that aren't stored in it (nothing takes up one of its slots), and one or two of its
eight PIN tries, which a right PIN gives back. Nothing is reset or reconfigured.

## Why not from Machines

Machines → Devices → USB refuses this key as it comes from the factory: it is also a keyboard (its one-time codes), LordOS has that keyboard
open, and a keyboard in use is never handed over (docs/VIRTUALIZATION.md 6.6). Turning the codes off in the key would do, but it
changes the key. So: QEMU by itself, once.

## What this computer needs

| | State on 2026-12-23 |
|---|---|
| To be in the group `kvm`, and `qemu-system-x86` with its `hw-usb-host.so` | there already |
| `qemu-system-gui` (QEMU's window), from Debian | **missing: one package.** `sudo apt install qemu-system-gui` |
| Permission to open the key's USB node, for you only | **one temporary rule**, below; gone after a restart |
| 4 GB of memory and 6 GB of disk | |
| The machine's disk, `safes-key.qcow2` | see "The disk" |

```sh
echo "SUBSYSTEM==\"usb\", ATTR{idVendor}==\"1050\", OWNER=\"$USER\"" | sudo tee /run/udev/rules.d/99-safes-key.rules
sudo udevadm control --reload
```

Unplug the key and plug it in again after that. While the machine has the key, this computer doesn't: close anything that is using it.

## The disk

A Debian 13 with this branch's build (commit `b196ba359`; nothing of safes or security keys changed after it) and the user `alex` (password `lordos`), made on 2026-12-23 from the machine the
end-to-end tests ran in: 1.4 GB, on the maintainer's Proxmox host. In an empty folder:

```sh
scp PROXMOX2:/var/lib/vz/template/safes-key.qcow2 .
echo "c43110e6777017a2f7c3c0602596d7bb50c183078ebe72ce172789ea6017ca61  safes-key.qcow2" | sha256sum -c
```

To make another one instead: Debian's `genericcloud` image, `lordos.org/install.sh`, then `dpkg -i` of the package that
`tools/iso/mkdeb.sh` makes from the branch. Nothing is written to it (`-snapshot`): each start is a new one.

## Start

```sh
qemu-system-x86_64 -enable-kvm -cpu host -smp 4 -m 4096 -machine q35 -snapshot -display gtk -vga std -nic user \
  -device virtio-scsi-pci -drive if=none,id=d,file=safes-key.qcow2 -device scsi-hd,drive=d \
  -device qemu-xhci -device usb-host,vendorid=0x1050,id=k1 -device usb-host,vendorid=0x1050,id=k2
```

Two `usb-host` lines, for the second key; either may be missing. Sign in as `alex`. In the machine's Terminal, `ls /dev/hidraw*` has to
show at least one: that is the key.

## The six tries

| | Do | It has to |
|---|---|---|
| 1. Create | Files → right click → New Safe…, 1 GB, Security key only, with the key's PIN if it has one. Touch it each time it blinks | ask for the touch, give a recovery key, open |
| 2. Open | ⏏, open it again with the key, touch | open |
| 3. Wrong PIN | ⏏, open with a wrong PIN, **once**, then the right one | say "The security key's PIN is wrong"; then open. Never more than two wrong in a row: at three the key wants to be plugged in again, at eight it locks for good |
| 4. No touch | ⏏, open, don't touch it for 30 seconds | say "The security key wasn't touched in time"; opening again works at once |
| 5. Unplugged half way | ⏏, open, and pull it out while it blinks. Plug it in and try again | say that no security key is plugged in, not hang; then open. No safe left half open (`ls /media/alex`) |
| 6. A second key | Safe Settings… → Keys and password → Add Another Key…, with the other one plugged in too; confirm with the first. ⏏, take the first one out, open with the second | ask for each at its turn; open with either |

Without a second YubiKey, for 6 add a password instead and open with it: that doesn't count as this try.

Also worth a look at the end: the same safe with `systemd-cryptenroll`'s tools on another Linux, which use the same token
(docs/ENCRYPTED-DISKS.md 16.8).

## Write down

For each: what the sheet said, and whether the key blinked when it said so. If one fails: in the machine, `sudo tail -50
/var/log/lordos/users/alex/compositor.log` (it has no PIN, key or name of a safe), and `lsusb` for the key's model.

## Results

**2026-12-28, a YubiKey of the 5 series, firmware 5.8, USB (`1050:0406`, FIDO+CCID), without a PIN.** On a real desktop with LordOS 0.8.10.5
installed and a session started before it (a test build of 0.8.10.5), with a 1 GB sample safe that opens with the key only:

| Try | Result |
|---|---|
| 1. Create | passed |
| 2. Open, and again after closing | passed |
| 3. PIN | not tried yet |
| 4. No touch | passed: "wasn't touched in time", and it could be tried again |
| 5. Unplugged while it blinked | passed: "no security key is plugged in", nothing hung |
| 6. A second key | not tried: there is only one |

A PIN set on the key afterwards doesn't protect a safe made before it: that safe goes on opening with a touch alone, because a real key
gives one secret with the PIN and another without it, and the safe was made with the second. Set the PIN first, then add the key again.

## Undo

```sh
sudo rm /run/udev/rules.d/99-safes-key.rules && sudo udevadm control --reload
sudo apt remove qemu-system-gui
```

Unplug the key once. Delete `safes-key.qcow2`, here and on the Proxmox host.
