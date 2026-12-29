# Sound on the Macs that need a driver

**In development; not in any release yet (the latest is 0.8.10.5-beta). Not tried on a real Mac by us: we need people who try it.**

## Do I need it?

Only on these 14 models. The other Macs without a T2 chip should have sound with nothing more.

| Package | Macs | What should work |
|---|---|---|
| `lordos-mac-audio` | `MacBookPro13,1` `13,2` `13,3` `14,1` `14,2` `14,3`, `iMac18,1` `18,2` `18,3` `19,1` `19,2` | Speakers, headphones, microphone |
| `lordos-mac-audio12` | `MacBook8,1` | Speakers (quieter than in macOS, on purpose), headphones, microphone |
| `lordos-mac-audio12` | `MacBook9,1` `10,1` | Headphones and microphone. **The speakers stay off** |

What is reported not to work, by owners who use other Linux systems: the microphone of `MacBookPro14,1`; the sound after sleep on some; everything on some `iMac18,3`. For `MacBookPro13,2` there is one
report of failure, and for `MacBookPro14,2` one of success and one of only two speakers out of four.

USB headphones, or a screen with speakers, don't depend on this driver.

## How LordOS offers it

**It doesn't, yet.** No window asks, and the packages aren't on the ISO, in the Store or in LordOS's updates. When there is a way to get them, this page will
say so. People who can build them from the source have the steps in [MAC-DRIVERS.md](../MAC-DRIVERS.md).

## The first time

- Make a backup.
- **Start with the volume low,** 10 to 20 %, and with speech or music. On the 12-inch MacBook go up slowly and stay under half the first day.
- **Stop if you hear buzzing, crackling or a loud pop, or if you notice heat or a burning smell:** turn the Mac off. If it doesn't respond, hold the power button.

## Turning it off again

In a Terminal, and then restart. Use the name of the one you have:

```sh
sudo apt purge lordos-mac-audio
sudo apt purge lordos-mac-audio12
```

If the Mac doesn't start: in LordOS's start menu press `e`, add one of these at the end of the line that begins with `linux`, and press F10. Then run the command above.

| Package | Add |
|---|---|
| `lordos-mac-audio` | `module_blacklist=snd_hda_codec_cs8409_mac` |
| `lordos-mac-audio12` | `modprobe.blacklist=snd_hda_codec_cs4208_mac` |

If the sound is gone after an update of Linux, start the previous version from the start menu and tell us. The driver is built only for versions that are known
to match.

## What to send us

**System Information → Report → Share on GitHub**, with this in **Anything else?** ([how it works](../MAC-SUPPORT.md#what-we-check-and-what-only-you-can-tell)):

- the model;
- each speaker, headphones in and out while something plays, the microphone, and the sound after sleep: which work and which don't;
- the answers to these, in a Terminal. Read them before you send them:

  ```sh
  uname -r
  dkms status
  sudo dmesg | grep -iE 'cs8409|cs4208|lordos|BUG|Oops'
  ```

The details, and how the speakers are protected: [MAC-DRIVERS.md](../MAC-DRIVERS.md).
