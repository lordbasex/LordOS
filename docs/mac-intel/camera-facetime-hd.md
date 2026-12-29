# The FaceTime HD camera

**In development; not in any release yet (the latest is 0.8.10.5-beta). Our version hasn't been tried on a real Mac: we need people who try it.**
Two people use the driver it comes from with LordOS, on `MacBookPro12,1`, installed by hand ([#21](https://github.com/lordbasex/LordOS/issues/21)). One of them says that the picture is very noisy.

## Do I need it?

Only on these 15 laptops of 2013 to 2017, and only if you want the camera:

- MacBook Air: `MacBookAir6,1`, `6,2`, `7,1`, `7,2`
- MacBook Pro: `MacBookPro11,1` to `11,5`, `12,1`, `13,1`, `14,1`
- 12-inch MacBook: `MacBook8,1`, `9,1`, `10,1`

Most other Macs have a camera that needs no package. The Touch Bar models of 2016 and 2017 are different: see [their part](../MAC-INTEL.md#2016-and-2017-with-a-touch-bar-t1-chip).

## How LordOS offers it

**It doesn't, yet.** No window asks, and the package, `lordos-mac-camera`, isn't on the ISO, in the Store or in LordOS's updates. When there is a way to get
it, this page will say so. People who can build it from the source have the steps in [MAC-DRIVERS.md](../MAC-DRIVERS.md#lordos-mac-camera).

## Apple's file

The camera has a small program of its own, its firmware, and it belongs to Apple. **LordOS can't give it to you**, doesn't download it, and can't tell you where there is a copy. It has to come
from your own Mac or from Apple. Whether you may use it depends on Apple's license.

- Without it the package does nothing: the driver isn't even loaded, and the Mac works as before.
- The package has a tool that checks the file and takes out what is needed. Today it knows only the files of macOS 10.12.6 and OS X 10.11.5, and refuses
  any other, also those of a newer macOS. The one of 10.12.6 is better: the older one is reported to fail on the 12-inch MacBooks.
- How to use it: [MAC-DRIVERS.md, "The file of Apple's"](../MAC-DRIVERS.md#the-file-of-apples).

Please don't attach that file to an issue, and don't share links to it there.

## Before you try

Make a backup, and save your work before the Mac sleeps. The original project has reports of Macs that freeze after sleep and of a battery that lasts less.

## Turning it off again

In a Terminal, and then restart:

```sh
sudo apt purge lordos-mac-camera
sudo rm -r /lib/firmware/facetimehd      # Apple's file, if you had put it there
```

If the Mac doesn't start: in LordOS's start menu press `e`, add `module_blacklist=facetimehd_mac` at the end of the line that begins with `linux`, and press F10. Then run the
command above.

## What to send us

**System Information → Report → Share on GitHub**, with this in **Anything else?** ([how it works](../MAC-SUPPORT.md#what-we-check-and-what-only-you-can-tell)):

- the model;
- whether there is a picture in Camera, its colours, and whether the green light goes on and off with it;
- what happens after closing and opening Camera several times, and after sleep;
- the answer to this, in a Terminal. Read it before you send it:

  ```sh
  sudo dmesg | grep -iE 'facetimehd|BUG|Oops'
  ```

If the Mac froze, hold the power button until it turns off, start it, and send `sudo journalctl -k -b -1 | grep -iE 'facetimehd|BUG|Oops'` instead. Don't send a photo of
yourself.
