# Passwords on a .kdbx: trying a real YubiKey 5C NFC

The vault's file ([PASSWORDS-KDBX.md](PASSWORDS-KDBX.md)) has only been opened with our software security key (`tests/fido-soft`).
This is the shortest way to try a real one before a release: about 10 minutes, with a **new vault with made-up items**, never
the person's own. **Written from the code; nobody has run it yet.** Only the USB side is used, not NFC.

What it does to the key: up to three credentials that aren't stored in it (they take up none of its slots), and one of its
eight PIN tries, which a right PIN gives back. Nothing is reset or set up in it.

## Where

A throwaway virtual machine with this branch's packages, or a LordOS user made for this (Settings → Users), so that the vault
of the person who tries it isn't there. A machine needs the key handed over with QEMU's `usb-host`: Machines refuses it as it
comes from the factory, because it is also a keyboard that is in use (docs/VIRTUALIZATION.md 6.6).

`ls /dev/hidraw*` in the Terminal has to show at least one, and `keepassxc-cli` (Debian's `keepassxc`) has to be installed for 5.

## The seven tries

| | Do | It has to |
|---|---|---|
| 1. Create | Passwords → how it opens: Security Key, with the PIN if the key has one. Touch it when it blinks, twice | show a recovery key (write it down), then the empty vault. The `.kdbx` is where it was chosen |
| 2. Open | Add two items. Lock. Open with the key | ask for one touch and open, both items there |
| 3. No touch, wrong PIN | Lock. Open and don't touch it for 30 seconds; then a wrong PIN, **once**; then the right one | say each; then open. Never more than two wrong in a row: at eight the key locks for good |
| 4. A password beside it | Settings → Unlock → Add Password, proving it with the key | open with either from then on |
| 5. Another program | `keepassxc-cli add -u x ~/Passwords/Passwords.kdbx /other` with that password, with Passwords open. Lock, open with **the key** | show the new item at once, and open with the key: the other program kept the ways to open |
| 6. Another program changes the password | `keepassxc-cli db-edit --set-password` on the file. In Passwords, type the new one where it asks, then touch **the key** when *Renew your keys* asks for it, and Save. Lock, open with **the key** | say that the key doesn't open the file any more, ask for the touch, and give a new recovery key. Then the key opens it. Without the touch, it must not |
| 7. Take it off | Settings → Unlock → Remove, on the key. Lock, try to open with it | give a new recovery key; say that this key doesn't open this vault. The old recovery key doesn't open it either |

With a second key: add it in 4, and in 7 touch it when asked which ones stay. It has to go on opening.

## Afterwards

Delete the machine or the user. The key needs nothing: what was made with it is useless without the vault's file. Write down the
key's firmware, what was seen in each row, and any message that wasn't clear, in this file.
