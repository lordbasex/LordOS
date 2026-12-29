# Drivers for Intel Macs

Debian lacks a few drivers that Intel Macs of 2015-2019 need. LordOS packages the ones other people have already written and
whose license allows it, adds what is missing, and maintains the packages. **Nobody at LordOS has these Macs: none of this has been tested on a real
Mac yet.** "Builds" and "loads" below mean just that.

`lordos-mac` installs every package. Each one can also be installed alone.

| Package | What it is for | Macs | State |
|---|---|---|---|
| `lordos-mac-audio` | Speakers, headphones and microphone (Cirrus Logic CS8409) | `MacBookPro13,1` `13,2` `13,3` `14,1` `14,2` `14,3`, `iMac18,1` `18,2` `18,3` `19,1` `19,2` | Builds and loads in a virtual machine. Not tested on a real Mac |
| `lordos-mac-audio12` | Headphones and internal microphone; on `MacBook8,1` also the speakers (Cirrus Logic CS4208) | `MacBook8,1` `9,1` `10,1` | Builds and loads in a virtual machine. Not tested on a real Mac by us yet; two owners of an `8,1` report that the kernel patch it builds on works |

They are not in any release yet, and LordOS doesn't suggest them by itself.

## Rules every package follows

- **Only for its Macs.** The module asks for the computer's name (DMI: "Apple Inc." and the exact model) before it does anything,
  and refuses to load on any other. Then it asks for the device's own id. On another computer nothing changes, except that if it
  has the same chip the kernel's log says that a module that isn't Debian's was tried (not with `lordos-mac-audio12`, which is never
  tried there).
- **Debian's drivers stay.** Each module has its own name. No module of Debian's is replaced, because other computers use them:
  Dell laptops have the same CS8409 chip.
- **Nothing is downloaded** when the package is installed. The source is inside it. Files from other projects are pinned by commit
  and SHA-256 (`drivers/mac/*/SOURCES`), and the package is not built if one differs.
- **A failed build is harmless.** DKMS builds the module for each kernel. Debian's kernel package fails to install when a DKMS
  module fails, so `dkms-build.sh` never does: it puts an empty module with the same name in the driver's place. That one refuses
  to load, and everything else is installed and works as before. (With no compiler or a full disk the empty one can't be built
  either, and DKMS fails as with any other package that uses it.)
- **Removing the package puts everything back.**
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

If the Mac doesn't start with it, add `modprobe.blacklist=snd_hda_codec_cs8409_mac,snd_hda_codec_cs8409` to the kernel's line in the
boot menu (key `e`), start, and purge it.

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

## For maintainers

- `drivers/mac/<name>/`: our source, `upstream/` untouched, `patches/`, `SOURCES`, `COPYING`, `copyright`, `build.sh`, `dkms.conf`.
  `drivers/mac/mkdeb-common.sh` is shared. `tools/iso/mkdeb-mac-<name>.sh <folder>` builds a package, `tools/iso/mkdeb-mac.sh` the
  one that installs them all.
- `server/tests/mac_drivers_test.sh` runs with the suites: it builds and inspects the packages, compiles the module when Debian's
  headers are installed, and compares its structures with Debian's own module. It loads nothing.
- `server/tests/macdrv/`: a throwaway virtual machine where the packages are really installed. `vm.sh` makes and runs it,
  `audio.sh` runs the sound checks. **Never load these modules on your own computer.**
- The virtual machine has no CS8409. `fakehda/` makes QEMU's sound chip answer with what the original project recorded on a MacBook
  Pro, so the driver's code really runs. The amplifiers and the headphone chip don't exist there: it can show a crash, never that a
  Mac makes sound.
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
