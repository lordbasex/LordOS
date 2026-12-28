# Drivers for Intel Macs

Debian lacks a few drivers that Intel Macs of 2015-2019 need. LordOS packages the ones other people have already written and
whose license allows it, and maintains the packages. **Nobody at LordOS has these Macs: none of this has been tested on a real
Mac yet.** "Builds" and "loads" below mean just that.

`lordos-mac` installs every package. Each one can also be installed alone.

| Package | What it is for | Macs | State |
|---|---|---|---|
| `lordos-mac-audio` | Speakers, headphones and microphone (Cirrus Logic CS8409) | `MacBookPro13,1` `13,2` `13,3` `14,1` `14,2` `14,3`, `iMac18,1` `18,2` `18,3` `19,1` `19,2` | Builds and loads in a virtual machine. Not tested on a real Mac |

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

If the Mac doesn't start with it, add `module_blacklist=snd_hda_codec_cs8409_mac` to the kernel's line in the boot menu (key `e`),
start, and purge it.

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
- **A new 7.3 kernel:** unpack Debian's `linux-source-7.3`, compare its private headers with `kernel-7.3/` and update them if they
  changed, compare the layout as the test does, run `audio.sh` with it, and add the release to `verified-kernels`.
