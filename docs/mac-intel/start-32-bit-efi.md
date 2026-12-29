# Starting LordOS on a Mac with a 32-bit EFI

**In development; the released ISO (0.8.10.3-beta's; the latest release, 0.8.10.5-beta, has none of its own) doesn't start on these Macs. Tried in virtual machines, not on a real Mac: we need people who try it.**

## Do I need it?

Eleven models of 2006 to 2008 have a 64-bit processor, which is what LordOS needs, but the program that starts them, the EFI, is 32-bit:

`iMac5,1`, `iMac5,2`, `iMac6,1`, `MacBook2,1`, `MacBookPro2,1`, `MacBookPro2,2`, `MacPro1,1`, `MacPro2,1`, `Macmini2,1`, `MacBookAir1,1`, `Xserve1,1`.

If yours has a Core Solo or a Core Duo (not a Core **2** Duo), its processor is 32-bit and LordOS can't run on it.

## How LordOS offers it

**There is nothing to choose, and no package to add.** The next ISO has the extra piece that these Macs need. The installer sees the kind of EFI by itself, and
puts the same piece on the disk. No other computer gets it.

## Trying it

1. Back up. Write the ISO to a **USB stick**, not a DVD: many of these Macs hang on it ([how to write it](../ISO.md#writing-it-to-a-usb-stick)).
2. Have a network cable at hand. On six of these models the Wi-Fi [doesn't work as it comes](../MAC-INTEL.md#by-hand).
3. Turn the Mac on holding **Option (Alt)** and choose the stick, "EFI Boot". If there are two icons, try both and tell us which one worked.
4. Wait up to 5 minutes. On a slow Mac the bar and the clock stop for a while before the desktop appears.
5. Look at the picture, the keyboard, the trackpad and the sound before you install.

**What to expect:** two processor cores and little memory, so it will be slow. 4 GB is what LordOS asks for; in a virtual machine with 2 GB the desktop started. What we know least is whether the graphics of
these Macs will show the desktop.

**Beside macOS:** after installing, hold Option at each start and choose LordOS's disk. LordOS can't make itself the first one on these Macs. If another system's start files are already in the place that LordOS
needs, the installer says so and writes nothing.

## Turning it off again

Nothing to turn off when you try it from the stick: take it out and restart. If you installed LordOS beside macOS, choose macOS with Option. On these Macs LordOS starts with an option for Linux,
`efi=noruntime`; leave it there, because without it many starts stopped in our tests.

## If it doesn't start

- Black screen or frozen: turn the Mac off, try again twice, and count how many times it happens.
- If it goes on: in LordOS's menu press `e`, add `nomodeset` at the end of the line that begins with `linux`, and press F10. The desktop doesn't start that way, but the text on the screen says what failed.

## What to send us

If LordOS starts, **System Information → Report → Share on GitHub**, with this in **Anything else?** If it doesn't, a [bug report](https://github.com/lordbasex/LordOS/issues/new?template=bug_report.yml) with:

- the model, its memory and its graphics card;
- how far it got: the stick in the Option menu, LordOS's menu, the desktop, the installation, the first start from the disk;
- how long it took, and a photo of where it stopped;
- if the desktop starts, the file that `lordos-issue` makes in a Terminal. Read it before you send it.

Don't send the serial number, nor a photo where it shows.

Everything we measured, and why: [ISO.md](../ISO.md#64-bit-computers-with-a-32-bit-efi).
