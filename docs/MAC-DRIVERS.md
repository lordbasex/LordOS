# Drivers for Intel Macs

Debian lacks a few drivers that Intel Macs of 2013-2019 need. LordOS packages the ones other people have already written, when
their license allows it, or writes its own from the kernel's code, and maintains the packages. **Nobody at LordOS has these
Macs: none of this has been tested on a real Mac yet.** "Builds" and "loads" below mean just that. We check the drivers in virtual machines, with made-up chips and with automatic tests; whether
one works on a real Mac, only a report from one can tell: **System Information → Report → Share on GitHub**, or a [bug report](https://github.com/lordbasex/LordOS/issues/new?template=bug_report.yml) if LordOS
doesn't start ([how](MAC-SUPPORT.md#what-we-check-and-what-only-you-can-tell)). Which Macs are supported, and what each one needs: [MAC-SUPPORT.md](MAC-SUPPORT.md).

`lordos-mac` installs every package. Each one can also be installed alone.

| Package | What it is for | Macs | State |
|---|---|---|---|
| `lordos-mac-audio` | Speakers, headphones and microphone (Cirrus Logic CS8409) | `MacBookPro13,1` `13,2` `13,3` `14,1` `14,2` `14,3`, `iMac18,1` `18,2` `18,3` `19,1` `19,2` | Builds and loads in a virtual machine. Not tested on a real Mac |
| `lordos-mac-audio12` | Headphones and internal microphone; on `MacBook8,1` also the speakers (Cirrus Logic CS4208) | `MacBook8,1` `9,1` `10,1` | Builds and loads in a virtual machine. Not tested on a real Mac by us yet; two owners of an `8,1` report that the kernel patch it builds on works |
| `lordos-mac-bluetooth` | Bluetooth, when it is missing after many starts (Broadcom chip on a serial port) | `MacBook9,1` `MacBook10,1` `MacBookPro13,1` `MacBookPro14,1` | Builds, loads and starts an emulated chip in a virtual machine. Not tested on a real Mac |
| `lordos-mac-touchbar` | The keys of the Touch Bar: Escape, F1-F12, brightness, keyboard light, player, volume (T1 chip) | `MacBookPro13,2` `13,3` `14,2` `14,3` | Builds, loads and drives a made-up T1 in a virtual machine. Not tested on a real Mac |
| `lordos-mac-camera` | The FaceTime HD camera on PCI Express. It also needs [a file of Apple's](#the-file-of-apples), which LordOS doesn't have | `MacBookAir6,1` `6,2` `7,1` `7,2`, `MacBookPro11,1` to `11,5`, `12,1` `13,1` `14,1`, `MacBook8,1` `9,1` `10,1` | Builds, loads and gives pictures from a made-up camera in a virtual machine. Not tested by LordOS on a real Mac |

What has no package, and why, is [further down](#what-has-no-package).

They are not in any release yet, and LordOS doesn't suggest them by itself.

## Rules every package follows

- **Only for its Macs.** A udev rule loads the module only when the computer's name (DMI: "Apple Inc." and the exact model) is in
  the list. The module asks for the name again, and refuses to load on any other, and then for the device's own id. On another
  computer it isn't even tried: the kernel is not tainted and its log says nothing. (A `softdep` in `modprobe.d` would try it on
  every computer with the same chip.)
- **Debian's drivers stay.** Each module has its own name. No module of Debian's is replaced, because other computers use them:
  Dell laptops have the same CS8409 chip.
- **Nothing is downloaded** when the package is installed. The source is inside it. Files from other projects are pinned by commit
  and SHA-256 (`drivers/mac/*/SOURCES`), and the package is not built if one differs.
- **A failed build is harmless.** DKMS builds the module for each kernel. Debian's kernel package fails to install when a DKMS
  module fails, so `dkms-build.sh` never does: it puts an empty module with the same name in the driver's place. That one refuses
  to load, and everything else is installed and works as before. (With no compiler or a full disk the empty one can't be built
  either, and DKMS fails as with any other package that uses it.)
- **Removing the package puts everything back**, and an upgrade that is interrupted leaves the driver that there was.
- **A changed file says so.** Where a file of another project is changed, the file has a line with who and when, and the package has the
  patches (`/usr/src/lordos-mac-*/patches/`), so the original can be made again.
- Only source whose license allows changing and sharing it. Never a file of Apple's or Broadcom's.

## `lordos-mac-audio`

The driving of the chip comes from [snd_hda_macbookpro](https://github.com/davidjo/snd_hda_macbookpro) (GPL-2.0). LordOS's part is
the module around it (`drivers/mac/audio/cs8409-mac.c`), the changes in `patches/` and the check below.

### Why it checks the kernel

The driver uses structures that are only in the kernel's own source, not in its headers package. Built with those of another version
it loads and then crashes ([issue 193](https://github.com/davidjo/snd_hda_macbookpro/issues/193)). So the package has the private
headers of Debian's 6.12.122 and 7.3.8, and `build.sh` refuses a kernel that isn't known to match:

| Kernel | How it knows | What an update means |
|---|---|---|
| Debian 13's 6.12 | The kernel publishes a checksum of every function with all its types. The build computes the same ones from our headers and compares the 12 it uses | A new 6.12 is built by itself while they match. If one changes, this driver is not built and there is no sound until the package is updated |
| Backports' 7.3 | It publishes no checksums. Only the releases in `verified-kernels`, compared by hand | Each new 7.3 needs a new package |
| Any other | | Skipped |

If the sound is gone after a kernel update, start the previous kernel from the boot menu and open an issue. To know if that is why:
`modinfo -F lordos_stub snd-hda-codec-cs8409-mac` says `Y` when the empty module is there.

### What is known not to work

Reported to the original project; LordOS has checked none of it.

- **After sleep** the sound may not come back (issues [246](https://github.com/davidjo/snd_hda_macbookpro/issues/246) and
  [220](https://github.com/davidjo/snd_hda_macbookpro/issues/220)). Restart.
- Some `iMac18,3` don't say who they are ([issue 232](https://github.com/davidjo/snd_hda_macbookpro/issues/232)). This driver leaves
  the chip alone and there is no sound, as without the package.
- `MacBookPro14,2`: one report of all speakers working and one of two out of four. `MacBookPro13,2`: one report of failure.
- `MacBookPro13,1` to `13,3`: pops ([263](https://github.com/davidjo/snd_hda_macbookpro/pull/263)). The microphone records very quietly, and on
  `MacBookPro14,1` it is [reported not to work](https://github.com/Dunedan/mbp-2016-linux#audio-input--output).
- The hardware has **no volume control**. The desktop's volume works, but a program that plays straight to the device (`hw:0,0`)
  sounds at full power. Start low.

### Test it on a Mac

Only with a Mac from the list. Make a backup first.

```sh
cat /sys/class/dmi/id/product_name                    # the model
sudo apt install ./lordos-mac-audio_*_amd64.deb       # builds the driver; takes a minute
dkms status                                           # lordos-mac-audio ... installed
# restart, set the volume to 20 %, then:
lsmod | grep cs8409                                   # snd_hda_codec_cs8409_mac must be there
aplay -l                                              # CS8409/CS42L83 Analog
speaker-test -D default -c 2 -t wav -l 1              # each speaker
sudo dmesg | grep -iE 'cs8409|lordos|BUG|Oops'
```

Tell us, in an issue: the model, each speaker, headphones (in and out while playing), the internal microphone and a headset's,
sound after sleep, and the output of the last command.

### Take it off

```sh
sudo apt purge lordos-mac-audio       # then restart
```

If the Mac doesn't start with it, add `module_blacklist=snd_hda_codec_cs8409_mac` to the kernel's line in the boot menu (key `e`),
start, and purge it.

## `lordos-mac-bluetooth`

These four Macs have their Broadcom chip on a serial port. The kernel's driver (`hci_uart`) often fails to start it and Bluetooth is
gone until another start. The package has a driver of its own, `hci-bcm-mac`, made from the kernel's (GPL-2.0-or-later). It starts the
chip in another way:

- it doesn't send the command that changes the speed before the chip is ready;
- it lets go of the chip's wake line while the chip is off, and waits 350 ms after switching it on;
- if the chip doesn't answer it switches it off and on again, up to four times.

**The cause of the failures is not proven.** These are the differences that owners' reports and the kernel's code point to. A chip that
has gone mute may need a full shutdown with the charger unplugged for half a minute.

The facts come from other people's work: the owners' reports in
[macbook12-bluetooth-driver](https://github.com/leifliddy/macbook12-bluetooth-driver) by Leif Liddy, issues
[18](https://github.com/leifliddy/macbook12-bluetooth-driver/issues/18),
[33](https://github.com/leifliddy/macbook12-bluetooth-driver/issues/33) and
[35](https://github.com/leifliddy/macbook12-bluetooth-driver/issues/35) (the early speed command), and
[issue 29 of mbp-2016-linux](https://github.com/Dunedan/mbp-2016-linux/issues/29), where Apple's methods for switching the chip were
worked out. That driver has no license, so none of its code is here.

The other Macs with this chip (`MacBookPro13,2`, `13,3`, `14,2`, `14,3`) keep the kernel's driver, which is reported to work on them.

To test it, install `./lordos-mac-bluetooth_*_amd64.deb`, restart, and then:

```sh
sudo dmesg | grep -iE 'hci_bcm_mac|hci0'     # what the driver did
bluetoothctl show                            # there is a controller, and it is powered
```

Tell us the model, how many starts out of ten have Bluetooth (shut down between them), whether it works after sleep, and with the
Wi-Fi in use. To take it off: `sudo apt purge lordos-mac-bluetooth`, then restart.

## `lordos-mac-touchbar`

The Touch Bar of these Macs belongs to a chip of its own, the T1, which draws it. Without a driver it is reported to stay
dark. The package has one kernel module, `hid-touchbar-mac`, and no service. It started from the kernel's driver for Macs with a T2
chip (`hid-appletb-kbd`, GPL-2.0). The form of the request that picks what the bar shows, and the ACPI method that wakes the T1 after
sleep, come from [apple-ib-drv](https://github.com/t2linux/apple-ib-drv) (Ronald Tschalär, GPL-2.0).

**What it does.** Escape and the special keys: brightness, keyboard light, previous, play, next, mute and volume. Hold Fn for F1-F12.
F3 and F4 have no special key. After 5 minutes without use the bar goes dark; a key or the trackpad brings it back.

**What it doesn't do.** Touch ID. Pictures or buttons of your own: the T1 draws only its own keys.

> **It needs Apple's EFI partition.** The T1 has no software of its own: at each start the Mac loads it from
> `EFI/APPLE/EMBEDDEDOS` in the EFI partition that macOS made. An installation that erases the whole disk takes it away, and with it
> the Touch Bar, the camera, the light sensor and Touch ID; then no driver can help, and only installing macOS again brings it back.
> Keep that partition when you install LordOS, and a copy of it on another disk. `lsusb` shows `05ac:8600` when the T1 is well, and
> `05ac:1281` when its software is missing. (Reported by
> [omarchy-macbookpro-t1](https://github.com/nohzafk/omarchy-macbookpro-t1); LordOS hasn't checked it.)

| Option of the module | |
|---|---|
| `fkeys_first=1` | F1-F12 first, and the special keys while Fn is held |
| `idle_off=0` | Never goes dark by itself; another number is the seconds it waits |
| `wake_after_sleep=0` | Doesn't call the ACPI method after sleep; the bar then stays dark until a restart |
| `request=1` or `2` | The other form of the request, if the bar stays dark. The driver's log says which it used |

They go in a file such as `/etc/modprobe.d/touchbar.conf`: `options hid_touchbar_mac fkeys_first=1`.

If `usbmuxd` (for iPhone cables; not part of LordOS) is installed, its own udev rule takes the T1 for an iPhone and switches it off.
The package's rule switches it on again, only on these four Macs.

To test it, install `./lordos-mac-touchbar_*_amd64.deb`, restart, and then:

```sh
lsusb -d 05ac:                               # 05ac:8600
sudo dmesg | grep -i touchbar                # "Touch Bar of the MacBookPro..."
```

Tell us the model, what the bar shows, each key with and without Fn, and whether it comes back after the 5 minutes and after sleep. To
take it off: `sudo apt purge lordos-mac-touchbar`, then restart.

## `lordos-mac-audio12`

For the 12-inch MacBooks. The `MacBook8,1`'s speakers come from Shih-Yuan Lee's
[kernel patch](https://lore.kernel.org/linux-sound/20261218151231.8617-2-fourdollars@debian.org/) (GPL-2.0 or later, not merged in the kernel).
The other two models, the protection of the speakers and the desktop's part are LordOS's. **Not tested on a real Mac by us yet.**

| Mac | Speakers | Headphones, internal microphone |
|---|---|---|
| `MacBook8,1` | Yes, held to half of full scale | Yes |
| `MacBook9,1`, `MacBook10,1` | **Off** | Yes |

The `9,1` and `10,1` have other amplifiers, with registers that their firmware may set at start. Nobody has published what happens to
those when they are turned off and on: they might come back louder, and then the cut below would no longer protect the speakers. So this
version keeps them off. The rest is written and tested on the imitation chip, behind one switch (`speakers` in `cs4208-mac.h`). What is
missing is written down in `drivers/mac/audio12/SOURCES`, 12 and 13.

### How it protects the speakers

These speakers have no volume of their own, and macOS protects them with software that Linux doesn't have.

| Measure | Where |
|---|---|
| No sample above half of full scale, whatever a program or the volume says. Programs can't write to the sound card's memory directly | driver |
| Only 44.1 kHz, 16 bit, 4 channels | driver |
| The amplifiers are on only while a stream plays that has been set up and read back. Off at start, end, sleep, shutdown, removal and any error; "off" is read back and repeated. If it still fails, nothing new plays, but the stream that was playing is taken away with them on: turn the Mac off | driver |
| The clocks change only with the amplifiers off for 2 ms: a clock that stops can leave a steady voltage on a speaker | driver |
| Under 180 Hz the sound is cut by 12 dB per octave (50 Hz: 22 dB), without the desktop too | driver |
| A steeper cut of the bass, a limiter, no bass boost | desktop, `speakers.conf` |
| The first volume is 20 dB under the driver's most | driver and desktop |
| No register whose meaning isn't known, no list recorded from macOS | driver |

The numbers are cautious choices, not measurements of these speakers. Root can still write to the chip directly (`hda-verb`): don't.

The driver is loaded only on these three Macs. On any other computer that has the package WirePlumber reads one more small script,
which acts only on the output that this driver makes: no sound changes there.

### What is known not to work

- The speakers of `MacBook9,1` and `10,1`, see above. With no headphones in, the desktop shows no output there, only the microphone.
- A headset's microphone, on all three.
- The first 30 ms of a sound may be lost. It is quieter than macOS, on purpose.
- One owner of an `8,1` reports speakers that stay silent after a light sleep until the next restart, with other software.
- A screen's sound over USB-C on `9,1` and `10,1` has not been tried even in the virtual machine.

### Test it on a Mac

Only on one of the three. Make a backup first. Use speech or music, not test tones.

```sh
cat /sys/class/dmi/id/product_name                    # the model
sudo apt install ./lordos-mac-audio12_*_amd64.deb     # builds the driver; takes a minute
dkms status                                           # lordos-mac-audio12 ... installed
# restart, then:
lsmod | grep cs4208                                   # snd_hda_codec_cs4208_mac must be there
wpctl status                                          # MacBook8,1: "Speakers" must be the default output (*)
wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.10            # 10 %: probably silent, that is normal
```

On a `MacBook9,1` or `10,1` skip to step 4: nothing must come out of the speakers.

1. Always play through the desktop's **default output**. Never straight to the device (`hw:0,1`): that goes around the desktop's half of
   the protection.
2. Play something and go up slowly: `0.20`, `0.30`, `0.40`. **Stop at `0.46` the first day.**
3. **Stop at once** if there is buzzing, crackling, a loud pop, heat or a burning smell: `wpctl set-mute @DEFAULT_AUDIO_SINK@ 1`, then
   turn the Mac off. **If the Mac freezes while it plays, hold the power button** until it turns off: a frozen Mac can't turn the
   amplifiers off by itself.
4. Check left and right, headphones in and out while playing, the internal microphone, and sound after sleep.
5. Tell us, in an issue: the model, each result, and `sudo dmesg | grep -iE 'cs4208|lordos|BUG|Oops'`. On a `9,1` or `10,1` that output is
   what we need most: it has the values that the Mac's firmware leaves, to confirm the ones we know. On an `8,1`, tell us above all if it says that the amplifiers "don't turn off": the driver
   reads that from the chip, and nobody has tried that reading on a real one. The speakers then stay off.

### Take it off

```sh
sudo apt purge lordos-mac-audio12     # then restart
```

If the Mac doesn't start with it, press `e` in the boot menu, add this to the kernel's line, start, and purge it:

| Kernel | Add |
|---|---|
| Any | `modprobe.blacklist=snd_hda_codec_cs4208_mac` |
| Debian 13's 6.12, if that isn't enough | `modprobe.blacklist=snd_hda_codec_cs4208_mac,snd_hda_codec_cirrus` |
| Backports' 7.3, if that isn't enough | `modprobe.blacklist=snd_hda_codec_cs4208_mac,snd_hda_codec_cs420x` |

The first leaves the chip to Debian's driver, which is what the Mac had before. The other two leave out that one too.

## `lordos-mac-camera`

The driver is [facetimehd](https://github.com/patjak/facetimehd) (Patrik Jakobsson, Sven Schnelle and others, GPL-2.0), at commit
`4159eef0`. LordOS changed it: 32 patches in `drivers/mac/camera/patches/`, each with its reason. Thirty correct faults found by
reading it, the original's and some of our own first corrections; one makes it load only on these fifteen Macs, and one marks the
changed files. Its name here is `facetimehd-mac`. People use the original with Linux, two of them with LordOS ([issue 21](https://github.com/lordbasex/LordOS/issues/21)); **nobody has tried this version on a Mac.**

It gives an ordinary camera, `/dev/video0`, that Camera, LordOS Studio, browsers and any other program can use: YUYV pictures of
1280x720 (or 848x588, as the sensor says on some models), 640x480, 640x360 and 320x240, about 30 a second.

### The file of Apple's

The camera has a processor of its own, and its program belongs to Apple. LordOS can't give it to you: it isn't in the package, the ISO
or any server of ours, and the package neither downloads it nor asks for it. **Without that file the package does nothing:** the driver
isn't even loaded.

| File, in `/lib/firmware/facetimehd/` | |
|---|---|
| `firmware.bin` | Needed. Version 5.60.0 is the one to use; the older 1.43.0 is reported not to find the sensor of the 12-inch MacBooks |
| `1674_01XX.dat` and ten more like it | The calibration of each sensor. The camera works without them, with worse colours |

The [facetimehd-firmware](https://github.com/patjak/facetimehd-firmware) project explains where people get it: from inside an update of
macOS that Apple publishes. Whether you may use it depends on Apple's license. LordOS has not tried that project's script; know that it
downloads without checking who answers (`curl -k`), and checks the result's SHA-256 afterwards.

If you already have one of those files, from that project or from a macOS of your own, `apple-file.sh` checks it against a fixed list
and takes the firmware out. It uses no Internet and no administrator rights, and installs nothing: it prints the command to do that.

```sh
cd "$(mktemp -d)"
/usr/share/lordos-mac-camera/apple-file.sh ~/Downloads/AppleCameraInterface ~/Downloads/AppleCameraAssistant
```

A file that isn't in the list, or has one byte changed, isn't used.

### Test it on a Mac

Only with a Mac from the list. Make a backup first. If you installed `facetimehd` by hand, take it off before: with both, the first one
that loads gets the camera.

```sh
cat /sys/class/dmi/id/product_name                    # the model
lspci -nn -d 14e4:1570                                # the camera: one line
sudo apt install ./lordos-mac-camera_*_amd64.deb      # builds the driver; takes a minute
dkms status                                           # lordos-mac-camera ... installed
# put Apple's file in place (above), restart, and then:
lsmod | grep facetimehd_mac                           # the driver is there
ls /dev/video*
sudo dmesg | grep -iE 'facetimehd|BUG|Oops'
```

Open Camera. Then try, in this order:

1. The picture: is it there, are the colours right, is it noisy? Does the green light go on with it, and off when you close Camera?
2. Open and close Camera ten times. Then a video call, or a page that uses the camera.
3. Sleep and wake up with Camera closed, and use it. **Save your work before:** sleep is where a fault would show.
4. The same with Camera open. The picture is expected to stop, and to come back when you open Camera again.
5. How long the battery lasts with the driver installed and the camera not in use, if you can compare.

Tell us, in an issue: the model, the answers, what the `dmesg` command printed, and what this one says. It only reads: these are the ways in
which the kernel could reset the camera, and we don't know them for a real one.

```sh
cat /sys/bus/pci/drivers/facetimehd_mac/0*/reset_method
```

The log has the sensor's model (`sensor 0004 9774`) and no
serial number: the firmware's own messages, which had them, are no longer written there. Read it before sending it all the same, and
don't send a photo of yourself or Apple's file.

### If something goes wrong

- **The camera stops and the log says "it is cut off".** The driver saw that the camera didn't obey and took its access to the memory
  away. **Restart the computer** to use it again. (After sleep, or taking the driver off and on, the driver resets the camera and tries
  again. That should work on a Mac, but nobody has seen it: a restart is safer. If it can't be reset the log says "it stays off until the
  computer restarts"; if only its bridge was in use, it says so, and starting the driver again is enough.)
  Until then the driver can't be unloaded. That is on purpose.
- **The computer doesn't respond after sleep.** If the camera doesn't wake up the driver waits for it, up to 10 seconds three times.
  Wait a whole minute before you force it off.
- **The computer froze.** Hold the power button until it goes off, and start it. `dmesg` only has the new start; what happened before is in

  ```sh
  sudo journalctl -k -b -1 | grep -iE 'facetimehd|BUG|Oops'     # -b -1: the start before this one
  ```

  Send us that and what you were doing. If it stopped all at once the last lines may never have reached the disk: tell us all the same,
  with what you did and which model. Then take the package off (below) and don't go on testing. If it freezes while starting, the next
  section says how to start without the driver.
- **"The page table was lost" or "can't be read back"** in the log is not a failure: the driver noticed it and went on. Send it to us,
  because only a real camera can tell us which of the two it does, if any.

### What we changed that only a real camera can judge

Our camera is made up, so it can't tell us if a real one minds any of this. The first is the one that worries us; if the Mac freezes with
the camera, it is the first suspect.

1. **Its access to the memory is taken away while it may still be sending pictures.** Only when it doesn't stop, doesn't take the place for
   the next picture, or doesn't let go of the interrupt. The driver still talks to it for a moment after that. A real camera could get
   stuck there and freeze the Mac. The original left it writing in memory that was already somebody else's.
2. After that it is reset before it is used again, together with its link. The original never did it. If the kernel has no way to do it but
   putting the camera to sleep and waking it up, the driver refuses to start it: that isn't a sure way to stop it.
3. It gets its access to the memory once its table of addresses is ready, not before.
4. The places of the table that aren't in use point to a page of the driver's, not to the first page of the memory. After the camera's own
   reset sixteen of them are read, to see if they are still there.
5. In every normal stop the last orders are given when it no longer has access, and the interrupt is let go last, not first.
6. If it refuses to stop, or doesn't give the pictures back within a second, it stays off until the computer restarts. The
   original waited for ever or carried on. If a real one is slower than that, the camera will be lost for no reason: tell us.
7. The same if it interrupts without a pause for more than a second and a thousand messages. A camera that only talks a lot would be
   switched off too.
8. A start that fails is followed by the orders to stop and to switch off. The original mostly sent none. One that isn't answered is also
   followed by "stop the pictures".
9. Going to sleep with the camera in use stops it and switches it off. The original refused to sleep.
10. Interrupts that come before its channels are known are ignored. The original cleared them.
11. When it asks for memory that there isn't, the answer is "none". Before, there was no answer.
12. The driver no longer writes eight bytes of its own before each piece of memory it gives to the camera.
13. The driver sleeps while it waits, so the waits are slightly longer.
14. The places for pictures are sent once the camera has started, also those that a program gives before.
15. A firmware that asks for no memory to work with, or for a channel of more than 1024 messages, is not started.

### Take it off

```sh
sudo apt purge lordos-mac-camera                      # then restart
sudo rm -r /lib/firmware/facetimehd                   # Apple's file, if you put it there
```

If the Mac doesn't start with it, add `module_blacklist=facetimehd_mac` to the kernel's line in the boot menu (key `e`), start, and purge
it.

### What is known not to work

Reported to the original project; LordOS has checked none of it.

- **Sleep** can freeze some Macs ([239](https://github.com/patjak/facetimehd/issues/239), a `MacBookAir7,2`). Our changes to sleep are
  for faults we found reading the code. We don't know if they were the cause.
- **The battery** lasts less with the driver loaded ([271](https://github.com/patjak/facetimehd/issues/271)): it leaves the
  link to the camera always on.
- The green light blinks at each start ([226](https://github.com/patjak/facetimehd/issues/226)).
- The 12-inch MacBooks have failed for some ([308](https://github.com/patjak/facetimehd/issues/308),
  [326](https://github.com/patjak/facetimehd/issues/326)).
- The picture is noisy in poor light.

### Why there are so many patches

The camera's processor writes pictures straight into the computer's memory, and tells the driver where things are. The original
believes all of it. With a made-up chip that answers wrongly, or not at all, it can crash the computer or leave the camera writing in
memory that already belongs to another program. In this version:

- the camera loses its access to the memory before any of that memory is given back: when it doesn't stop, when it can't start, when
  it goes to sleep and when the driver is taken off. One that didn't stop is reset before it gets the access again, or stays off;
- every address, size and count that comes from the camera is checked;
- nothing waits for ever: a program that has the camera open when it goes, or when it is cut off, gets an error;
- a start after sleep that fails leaves no camera, and the computer goes on.

## What has no package

- **5 GHz Wi-Fi on `MacBookPro13,2`, `13,3`, `14,2` and `14,3`: not possible for us.** The kernel's driver needs a file with that
  board's radio settings, and Debian has none for them. The only files known to work were passed around with no license, so LordOS
  can't share them. The other known way changes Broadcom's firmware, and Broadcom's license forbids it.
- **Bluetooth on `MacBook8,1`.** It doesn't work with the kernel's driver as the Mac comes. The owners who got it working changed one
  of the Mac's own firmware tables ([issue 18](https://github.com/leifliddy/macbook12-bluetooth-driver/issues/18)). That table is
  Apple's and nobody at LordOS has tried it, so there is no package and there are no steps here.

## For maintainers

- `drivers/mac/<name>/`: our source, `upstream/` untouched, `patches/`, `SOURCES`, `COPYING`, `copyright`, `build.sh`, `dkms.conf`.
  `drivers/mac/mkdeb-common.sh` is shared. **When you change a file of somebody else's, write the date in its notice** ("Modified by the
  LordOS contributors, ..."; for the camera it is the last patch): the license asks for it, and `mac_drivers_test.sh` looks for one.
  `tools/iso/mkdeb-mac-<name>.sh <folder>` builds a package, `tools/iso/mkdeb-mac.sh` the one that installs them all.
- When an upgrade is given up, dpkg runs the `postinst` of the version that was there, so the driver is only put back from a version
  whose `postinst` knows about it (`abort-upgrade`). A test build older than that has to be installed again by hand.
- `server/tests/mac_drivers_test.sh` runs with the suites: it builds and inspects the packages, compiles the module when Debian's
  headers are installed, and compares its structures with Debian's own module. It loads nothing.
- `server/tests/macdrv/`: a throwaway virtual machine where the packages are really installed. `vm.sh` makes and runs it;
  `audio.sh`, `bluetooth.sh`, `touchbar.sh` and `camera.sh` check one package each, and `all.sh` all of them together through `lordos-mac`, on a
  PC and on three Macs' names. **Never load these modules on your own computer.**
- The virtual machine has no CS8409. `fakehda/` makes QEMU's sound chip answer with what the original project recorded on a MacBook
  Pro, so the driver's code really runs. The amplifiers and the headphone chip don't exist there: it can show a crash, never that a
  Mac makes sound.
- It has no Bluetooth chip or T1 either: `bt-chip.py` answers as the chip at the other end of a serial port, and `faket1/` is a USB
  device made to look like a T1. Both were written from the kernel's code and the reports, not recorded on a Mac.
- Nor the camera: `fakecam/` is a PCI device for QEMU, written from the driver's code, that sends grey pictures and can answer
  wrongly in 31 ways (`fault=N`). In the `reset-*` phases it is behind a bridge, where the kernel can reset it; in the `fault-*` ones
  it can't be reset, and the driver must refuse to start it again. `fakecam/build.sh` builds a QEMU with it (Debian's source, ten
  minutes); `camtest.c` is the program that uses it. It shows what the driver does with an answer, never what a real camera answers.
- On a kernel with `DMA_API_DEBUG`, taking the camera's driver off while a program has it open says "device driver has pending DMA
  allocations". They are the pictures that the program still has mapped: videobuf2, the kernel's part, lets go of them when it ends. The
  camera has already lost its access to them. Without such a program there is no warning.
- **The camera's driver, a newer original:** the patches are one per fault, in the order they apply, and `SOURCES` pins every file. Bring
  the new files to `upstream/`, drop the patches it has corrected, run `camera.sh`. The patches apply with no fuzz or the package isn't
  built.
- The `control` phase of `audio.sh` builds the driver with issue 193's mistake and expects the crash. If it passes unnoticed, the
  other phases prove nothing.
- `lordos-mac-audio12`: `server/tests/macdrv/audio12.sh` runs it in the virtual machine. `fakecs4208/` imitates the chip, keeps its
  registers and counts every violation of the rules above; its `control` phase takes six protections out, one at a time, and expects each to be
  caught. `mac9-on` and `mac10-on` build the driver with those Macs' speakers switched on, so that the code stays tested.
  `mac_audio12_test.c` checks the samples' arithmetic and `mac_audio12_profile_test.py` the desktop's filter, in a PipeWire of its own.
  If the kernel takes Lee's patch, look again at what the `8,1` still needs from here.
- Debian's kernels don't look for memory or locking mistakes. After a change to either in a driver, build Debian's `linux-source-6.12` with
  `KASAN`, `PROVE_LOCKING`, `DEBUG_ATOMIC_SLEEP` and `LOCALVERSION=+deb13.9-amd64`, put it with its headers in a copy of the disk, and run
  `audio12.sh` there: DKMS builds the driver for it, and the run fails if lockdep or KASAN say anything or stop watching.
- **To switch on the speakers of the `9,1` or `10,1`** two things are needed first: what GPIO0 does to their amplifiers' registers, from a source
  that can be used, and an owner who tests it from the lowest volume.
- **A new 7.3 kernel:** unpack Debian's `linux-source-7.3`, compare its private headers with `kernel-7.3/` and update them if they
  changed, compare the layout as the test does, run `audio.sh` with it, and add the release to `verified-kernels`.
