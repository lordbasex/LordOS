# Intel Macs that LordOS supports

LordOS supports Intel Macs with a 64-bit processor, from 2006 to 2020, that reach the [minimum](#what-you-need) below. This starts with **LordOS 0.8.10.6, which is
in development and not released yet**. Macs with a T2 chip (the iMac Pro, and most models from 2018 on) are planned for later: LordOS isn't usable on them yet.

**"Supported" means that we take your report and work on what fails. It doesn't mean that somebody tried it.** Nobody at LordOS has one of these Macs:

<!-- numbers: written by tools/mac-models.mjs -->
| Of the 115 Intel Macs with a 64-bit processor | |
|---|---|
| Tried by us on a real one | **0** |
| Reported working by users | **3** |
| Reported not to start | **1** |
| Not tried by anybody that we know | **111** |
<!-- end of numbers -->

If you have one, back up before you start, try LordOS [from the USB stick](#how-to-install) first, and [tell us](#what-we-check-and-what-only-you-can-tell) how it goes.

**On this page:** [Check your Mac](#check-your-mac) · [What you need](#what-you-need) · [Supported Macs](#supported-macs) · [Below the minimum](#below-the-minimum) · [Not supported](#not-supported) ·
[What to expect](#what-to-expect) · [How to install](#how-to-install) · [How to report](#what-we-check-and-what-only-you-can-tell)

## Check your Mac

You need three things: the model, the processor and the memory.

| | In macOS | In LordOS |
|---|---|---|
| **Model** | Apple menu → **About This Mac** → **More Info** or **System Report** → Hardware → **Model Identifier**, such as `MacBookPro12,1` | **System Information** → **Hardware** |
| **Processor and memory** | The same page | The same page |
| **How many processors the system counts** | In Terminal: `sysctl -n hw.logicalcpu` | In Terminal: `nproc` |

The same screens show the serial number. **Never publish it**, nor a photo where it can be read.

## What you need

| | Minimum | Recommended |
|---|---|---|
| **Processor** | Intel, 64-bit, that the system counts as **4 processors** | 4 cores or more |
| **Memory** | **4 GB** | 8 GB; 16 GB with many apps open. More is better, up to all that your Mac takes |
| **Disk** | 8 GB free | 32 GB or more |
| **USB stick** | 2 GB, to start from and install | The same |
| **To begin** | A network cable, a USB network adapter or a phone with its USB cable, in case the Wi-Fi doesn't work at once | The same, and a USB keyboard and mouse |

**What does "4 processors" mean?** It is the number of *threads*, the tasks that the processor runs at once. Many processors run two in each core, so one with 2 cores and 4 threads
counts as 4 and is enough. The tables give both numbers for each model.

These are the figures for [any PC](https://lordos.org/requirements/). We haven't measured LordOS on a Mac.

## Supported Macs

<!-- floor: written by tools/mac-models.mjs -->
| | Models |
|---|---|
| Reach the minimum, and can be tried with the next version | **68** |
| Reach the minimum, but have a T2 chip: planned, not usable yet | **16** |
| [Below the minimum](#below-the-minimum) | **31** |
| All | **115** |
<!-- end of floor -->

What the **Status** says:

| Status | What it means |
|---|---|
| **Ready to try** | Everything in it has a driver in LordOS already, by what we know of its parts |
| **Needs … extra package** | The part named needs an optional driver. The rest shouldn't depend on it. [How to get each one](#what-to-expect) |
| **Needs steps by hand** | LordOS has no package for a part of it. [The steps](MAC-INTEL.md#by-hand) |
| **Planned (T2)** | Not usable yet, and no date. **Don't try to install LordOS on it** |

**Nobody has tried a model unless "Good to know" says so.** "Came with / takes" is the memory of the smallest one sold and the most that fits; where
owners fit more than Apple states, both are there. The newest are first.

### MacBook

<!-- MacBook: written by tools/mac-models.mjs -->
| Mac | Identifier | Cores and threads | Memory: came with / takes | Status | Good to know |
|---|---|---|---|---|---|
| MacBook (Retina, 12-inch, 2017) | `MacBook10,1` | 2 cores, 4 threads | 8 / 16 GB | Needs three extra packages: sound, camera, Bluetooth | The speakers stay off on purpose: use headphones |
| MacBook (Retina, 12-inch, Early 2016) | `MacBook9,1` | 2 cores, 4 threads | 8 GB | Needs three extra packages: sound, camera, Bluetooth | The speakers stay off on purpose: use headphones |
| MacBook (Retina, 12-inch, Early 2015) | `MacBook8,1` | 2 cores, 4 threads | 8 GB | Needs two extra packages: sound, camera | Bluetooth doesn't work. Keyboard and trackpad: reported to need a change that LordOS does not make |
<!-- end of MacBook -->

### MacBook Air

<!-- MacBook Air: written by tools/mac-models.mjs -->
| Mac | Identifier | Cores and threads | Memory: came with / takes | Status | Good to know |
|---|---|---|---|---|---|
| MacBook Air (Retina, 13-inch, 2020) | `MacBookAir9,1` | 2 or 4 cores, 4 or 8 threads | 8 / 16 GB | **Planned (T2).** Not usable yet | — |
| MacBook Air (Retina, 13-inch, 2019) | `MacBookAir8,2` | 2 cores, 4 threads | 8 / 16 GB | **Planned (T2).** Not usable yet | — |
| MacBook Air (Retina, 13-inch, 2018) | `MacBookAir8,1` | 2 cores, 4 threads | 8 / 16 GB | **Planned (T2).** Not usable yet | — |
| MacBook Air (11-inch, Early 2015) | `MacBookAir7,1` | 2 cores, 4 threads | 4 / 8 GB | Needs two extra packages: Wi-Fi, camera | — |
| MacBook Air (13-inch, Early 2015 and 2017) | `MacBookAir7,2` | 2 cores, 4 threads | 4 / 8 GB | Needs two extra packages: Wi-Fi, camera | — |
| MacBook Air (11-inch, Mid 2013 and Early 2014) | `MacBookAir6,1` | 2 cores, 4 threads | 4 / 8 GB | Needs two extra packages: Wi-Fi, camera | — |
| MacBook Air (13-inch, Mid 2013 and Early 2014) | `MacBookAir6,2` | 2 cores, 4 threads | 4 / 8 GB | Needs two extra packages: Wi-Fi, camera | — |
| MacBook Air (11-inch, Mid 2012) | `MacBookAir5,1` | 2 cores, 4 threads | 4 / 8 GB | Ready to try | — |
| MacBook Air (13-inch, Mid 2012) | `MacBookAir5,2` | 2 cores, 4 threads | 4 / 8 GB | Ready to try | — |
| MacBook Air (11-inch, Mid 2011) | `MacBookAir4,1` | 2 cores, 4 threads | 2 / 4 GB | Ready to try | Only the ones sold with 4 GB reach the minimum: the memory can't be changed |
| MacBook Air (13-inch, Mid 2011) | `MacBookAir4,2` | 2 cores, 4 threads | 2 / 4 GB | Ready to try | **Reported working** ([#694](https://github.com/lordbasex/LordOS/issues/694)). Only the ones sold with 4 GB reach the minimum: the memory can't be changed |
<!-- end of MacBook Air -->

### MacBook Pro

<!-- MacBook Pro: written by tools/mac-models.mjs -->
| Mac | Identifier | Cores and threads | Memory: came with / takes | Status | Good to know |
|---|---|---|---|---|---|
| MacBook Pro (13-inch, 2020, Four Thunderbolt 3 ports) | `MacBookPro16,2` | 4 cores, 8 threads | 16 / 32 GB | **Planned (T2).** Not usable yet | — |
| MacBook Pro (13-inch, 2020, Two Thunderbolt 3 ports) | `MacBookPro16,3` | 4 cores, 8 threads | 8 / 16 GB | **Planned (T2).** Not usable yet | — |
| MacBook Pro (16-inch, 2019, Radeon Pro 5600M) | `MacBookPro16,4` | 6 or 8 cores, 12 or 16 threads | 16 / 64 GB | **Planned (T2).** Not usable yet | — |
| MacBook Pro (16-inch, 2019) | `MacBookPro16,1` | 6 or 8 cores, 12 or 16 threads | 16 / 64 GB | **Planned (T2).** Not usable yet | — |
| MacBook Pro (15-inch, 2019, Radeon Pro Vega) | `MacBookPro15,3` | 6 or 8 cores, 12 or 16 threads | 16 / 32 GB | **Planned (T2).** Not usable yet | — |
| MacBook Pro (13-inch, 2019, Two Thunderbolt 3 ports) | `MacBookPro15,4` | 4 cores, 8 threads | 8 / 16 GB | **Planned (T2).** Not usable yet | — |
| MacBook Pro (15-inch, 2018 and 2019) | `MacBookPro15,1` | 6 or 8 cores, 12 or 16 threads | 16 / 32 GB | **Planned (T2).** Not usable yet | — |
| MacBook Pro (13-inch, 2018 and 2019, Four Thunderbolt 3 ports) | `MacBookPro15,2` | 4 cores, 8 threads | 8 / 16 GB | **Planned (T2).** Not usable yet | — |
| MacBook Pro (13-inch, 2017, Two Thunderbolt 3 ports) | `MacBookPro14,1` | 2 cores, 4 threads | 8 / 16 GB | Needs three extra packages: sound, camera, Bluetooth | Microphone: reported not to work |
| MacBook Pro (13-inch, 2017, Four Thunderbolt 3 ports) | `MacBookPro14,2` | 2 cores, 4 threads | 8 / 16 GB | Needs two extra packages: sound, Touch Bar | [T1 chip](#2016-and-2017-with-a-touch-bar-t1-chip): don't erase the whole disk. Wi-Fi at 2.4 GHz only. Sound: reports outside LordOS disagree (all speakers, or 2 of 4). Touch ID doesn't work |
| MacBook Pro (15-inch, 2017) | `MacBookPro14,3` | 4 cores, 8 threads | 16 GB | Needs two extra packages: sound, Touch Bar | [T1 chip](#2016-and-2017-with-a-touch-bar-t1-chip): don't erase the whole disk. Wi-Fi at 2.4 GHz only. Touch ID doesn't work |
| MacBook Pro (13-inch, 2016, Two Thunderbolt 3 ports) | `MacBookPro13,1` | 2 cores, 4 threads | 8 / 16 GB | Needs three extra packages: sound, camera, Bluetooth | — |
| MacBook Pro (13-inch, 2016, Four Thunderbolt 3 ports) | `MacBookPro13,2` | 2 cores, 4 threads | 8 / 16 GB | Needs two extra packages: sound, Touch Bar | [T1 chip](#2016-and-2017-with-a-touch-bar-t1-chip): don't erase the whole disk. Wi-Fi at 2.4 GHz only. Sound: one report of failure outside LordOS. Touch ID doesn't work |
| MacBook Pro (15-inch, 2016) | `MacBookPro13,3` | 4 cores, 8 threads | 16 GB | Needs two extra packages: sound, Touch Bar | [T1 chip](#2016-and-2017-with-a-touch-bar-t1-chip): don't erase the whole disk. Wi-Fi at 2.4 GHz only. Touch ID doesn't work |
| MacBook Pro (Retina, 13-inch, Early 2015) | `MacBookPro12,1` | 2 cores, 4 threads | 8 / 16 GB | Needs one extra package: camera | **Reported working** ([#155](https://github.com/lordbasex/LordOS/issues/155), [#21](https://github.com/lordbasex/LordOS/issues/21)) |
| MacBook Pro (Retina, 15-inch, Mid 2015, one graphics card) | `MacBookPro11,4` | 4 cores, 8 threads | 16 GB | Needs one extra package: camera | **Reported working** ([#136](https://github.com/lordbasex/LordOS/issues/136)) |
| MacBook Pro (Retina, 15-inch, Mid 2015, two graphics cards) | `MacBookPro11,5` | 4 cores, 8 threads | 16 GB | Needs one extra package: camera | — |
| MacBook Pro (Retina, 13-inch, Late 2013 and Mid 2014) | `MacBookPro11,1` | 2 cores, 4 threads | 4 / 16 GB | Needs two extra packages: Wi-Fi, camera | — |
| MacBook Pro (Retina, 15-inch, Late 2013 and Mid 2014, one graphics card) | `MacBookPro11,2` | 4 cores, 8 threads | 8 / 16 GB | Needs two extra packages: Wi-Fi, camera | — |
| MacBook Pro (Retina, 15-inch, Late 2013 and Mid 2014, two graphics cards) | `MacBookPro11,3` | 4 cores, 8 threads | 16 GB | Needs two extra packages: Wi-Fi, camera | — |
| MacBook Pro (Retina, 15-inch, Mid 2012 and Early 2013) | `MacBookPro10,1` | 4 cores, 8 threads | 8 / 16 GB | Needs one extra package: Wi-Fi | — |
| MacBook Pro (Retina, 13-inch, Late 2012 and Early 2013) | `MacBookPro10,2` | 2 cores, 4 threads | 8 GB | Needs one extra package: Wi-Fi | — |
| MacBook Pro (15-inch, Mid 2012) | `MacBookPro9,1` | 4 cores, 8 threads | 4 / 16 GB | Needs one extra package: Wi-Fi | Its graphics driver left errors in logs published with other systems |
| MacBook Pro (13-inch, Mid 2012) | `MacBookPro9,2` | 2 cores, 4 threads | 4 / 16 GB | Needs one extra package: Wi-Fi | — |
| MacBook Pro (13-inch, Early 2011 and Late 2011) | `MacBookPro8,1` | 2 cores, 4 threads | 4 / 16 GB (Apple says 8) | Needs one extra package: Wi-Fi | — |
| MacBook Pro (15-inch, Early 2011 and Late 2011) | `MacBookPro8,2` | 4 cores, 8 threads | 4 / 16 GB (Apple says 8) | Needs one extra package: Wi-Fi | — |
| MacBook Pro (17-inch, Early 2011 and Late 2011) | `MacBookPro8,3` | 4 cores, 8 threads | 4 / 16 GB (Apple says 8) | Needs one extra package: Wi-Fi | — |
| MacBook Pro (17-inch, Mid 2010) | `MacBookPro6,1` | 2 cores, 4 threads | 4 / 8 GB | Ready to try | Its graphics driver left errors in logs published with other systems |
| MacBook Pro (15-inch, Mid 2010) | `MacBookPro6,2` | 2 cores, 4 threads | 4 / 8 GB | Ready to try | Its graphics driver left errors in logs published with other systems |
<!-- end of MacBook Pro -->

### Mac mini

<!-- Mac mini: written by tools/mac-models.mjs -->
| Mac | Identifier | Cores and threads | Memory: came with / takes | Status | Good to know |
|---|---|---|---|---|---|
| Mac mini (2018) | `Macmini8,1` | 4 or 6 cores, 4 to 12 threads | 8 / 64 GB | **Planned (T2).** Not usable yet | — |
| Mac mini (Late 2014) | `Macmini7,1` | 2 cores, 4 threads | 4 / 16 GB | Needs one extra package: Wi-Fi | — |
| Mac mini (Late 2012, 2.5 GHz) | `Macmini6,1` | 2 cores, 4 threads | 4 / 16 GB | Needs one extra package: Wi-Fi | — |
| Mac mini (Late 2012, 2.3 GHz, with its Server version) | `Macmini6,2` | 4 cores, 8 threads | 4 / 16 GB | Needs one extra package: Wi-Fi | — |
| Mac mini (Mid 2011, 2.3 GHz) | `Macmini5,1` | 2 cores, 4 threads | 2 / 16 GB (Apple says 8) | Needs one extra package: Wi-Fi | Some came with less than 4 GB: add memory |
| Mac mini (Mid 2011, 2.5 GHz) | `Macmini5,2` | 2 cores, 4 threads | 4 / 16 GB (Apple says 8) | Needs one extra package: Wi-Fi | — |
| Mac mini Server (Mid 2011) | `Macmini5,3` | 4 cores, 8 threads | 4 / 16 GB (Apple says 8) | Needs one extra package: Wi-Fi | — |
<!-- end of Mac mini -->

### iMac

<!-- iMac: written by tools/mac-models.mjs -->
| Mac | Identifier | Cores and threads | Memory: came with / takes | Status | Good to know |
|---|---|---|---|---|---|
| iMac (Retina 5K, 27-inch, 2020) | `iMac20,1` | 6 to 10 cores, 12 to 20 threads | 8 / 128 GB | **Planned (T2).** Not usable yet | — |
| iMac (Retina 5K, 27-inch, 2020, Radeon Pro 5700) | `iMac20,2` | 8 or 10 cores, 16 or 20 threads | 8 / 128 GB | **Planned (T2).** Not usable yet | — |
| iMac (Retina 5K, 27-inch, 2019) | `iMac19,1` | 6 or 8 cores, 6 or 16 threads | 8 / 128 GB (Apple says 64) | Needs steps by hand: Wi-Fi. Needs one extra package: sound | The picture is complete, but not at 5K or 4K |
| iMac (Retina 4K, 21.5-inch, 2019) | `iMac19,2` | 4 or 6 cores, 4 to 12 threads | 8 / 64 GB (Apple says 32) | Needs steps by hand: Wi-Fi. Needs one extra package: sound | The picture is complete, but not at 5K or 4K |
| iMac (21.5-inch, 2017) | `iMac18,1` | 2 cores, 4 threads | 8 / 32 GB (Apple says 16) | Needs one extra package: sound | — |
| iMac (Retina 4K, 21.5-inch, 2017) | `iMac18,2` | 4 cores, 4 or 8 threads | 8 / 64 GB (Apple says 32) | Needs one extra package: sound | The picture is complete, but not at 5K or 4K |
| iMac (Retina 5K, 27-inch, 2017) | `iMac18,3` | 4 cores, 4 or 8 threads | 8 / 64 GB | Needs one extra package: sound | The picture is complete, but not at 5K or 4K. Some owners report no sound, with other systems |
| iMac (Retina 5K, 27-inch, Late 2015) | `iMac17,1` | 4 cores, 4 or 8 threads | 8 / 64 GB (Apple says 32) | Ready to try | The picture is complete, but not at 5K or 4K |
| iMac (21.5-inch, Late 2015) | `iMac16,1` | 2 cores, 4 threads | 8 / 16 GB | Ready to try | — |
| iMac (21.5-inch and Retina 4K 21.5-inch, Late 2015) | `iMac16,2` | 4 cores, 4 or 8 threads | 8 / 16 GB | Ready to try | — |
| iMac (Retina 5K, 27-inch, Late 2014 and Mid 2015) | `iMac15,1` | 4 cores, 4 or 8 threads | 8 / 32 GB | Needs one extra package: Wi-Fi | The picture is complete, but not at 5K or 4K |
| iMac (21.5-inch, Mid 2014) | `iMac14,4` | 2 cores, 4 threads | 8 GB | Needs one extra package: Wi-Fi | — |
| iMac (21.5-inch, Late 2013, Intel graphics) | `iMac14,1` | 4 cores, 4 threads | 8 / 16 GB | Needs one extra package: Wi-Fi | — |
| iMac (27-inch, Late 2013) | `iMac14,2` | 4 cores, 4 or 8 threads | 8 / 32 GB | Needs one extra package: Wi-Fi | — |
| iMac (21.5-inch, Late 2013, GeForce graphics) | `iMac14,3` | 4 cores, 4 or 8 threads | 8 / 16 GB | Needs one extra package: Wi-Fi | — |
| iMac (21.5-inch, Early 2013, for schools) | `iMac13,3` | 2 cores, 4 threads | 4 / 16 GB | Needs one extra package: Wi-Fi | — |
| iMac (21.5-inch, Late 2012) | `iMac13,1` | 4 cores, 4 or 8 threads | 8 / 16 GB | Needs one extra package: Wi-Fi | — |
| iMac (27-inch, Late 2012) | `iMac13,2` | 4 cores, 4 or 8 threads | 8 / 32 GB | Needs one extra package: Wi-Fi | — |
| iMac (21.5-inch, Mid 2011 and Late 2011) | `iMac12,1` | 2 or 4 cores, 4 or 8 threads | 2 / 32 GB (Apple says 16) | Ready to try | Some came with less than 4 GB: add memory |
| iMac (27-inch, Mid 2011) | `iMac12,2` | 4 cores, 4 or 8 threads | 4 / 32 GB (Apple says 16) | Ready to try | — |
| iMac (21.5-inch, Mid 2010) | `iMac11,2` | 2 cores, 4 threads | 4 / 16 GB | Ready to try | — |
| iMac (27-inch, Mid 2010) | `iMac11,3` | 2 or 4 cores, 4 or 8 threads | 4 / 32 GB (Apple says 16) | Ready to try | — |
| iMac (27-inch, Late 2009, Core i5 and i7) | `iMac11,1` | 4 cores, 4 or 8 threads | 4 / 32 GB (Apple says 16) | Ready to try | — |
<!-- end of iMac -->

### iMac Pro

<!-- iMac Pro: written by tools/mac-models.mjs -->
| Mac | Identifier | Cores and threads | Memory: came with / takes | Status | Good to know |
|---|---|---|---|---|---|
| iMac Pro (2017) | `iMacPro1,1` | 8 to 18 cores, 16 to 36 threads | 32 / 256 GB | **Planned (T2).** Not usable yet | — |
<!-- end of iMac Pro -->

### Mac Pro

<!-- Mac Pro: written by tools/mac-models.mjs -->
| Mac | Identifier | Cores and threads | Memory: came with / takes | Status | Good to know |
|---|---|---|---|---|---|
| Mac Pro (2019, tower and rack) | `MacPro7,1` | 8 to 28 cores, 16 to 56 threads | 32 / 1536 GB | **Planned (T2).** Not usable yet | — |
| Mac Pro (Late 2013) | `MacPro6,1` | 4 to 12 cores, 8 to 24 threads | 12 / 128 GB (Apple says 64) | Needs one extra package: Wi-Fi | — |
| Mac Pro (Mid 2010 and Mid 2012, with their Server versions) | `MacPro5,1` | 4 to 12 cores, 8 to 24 threads | 3 / 128 GB (Apple says 64) | Needs one extra package: Wi-Fi | Some came with less than 4 GB: add memory |
| Mac Pro (Early 2009) | `MacPro4,1` | 4 or 8 cores, 8 or 16 threads | 3 / 32 GB | Needs one extra package: Wi-Fi | Some came with less than 4 GB: add memory |
| Mac Pro (Early 2008) | `MacPro3,1` | 4 or 8 cores, 4 or 8 threads | 2 / 32 GB | Needs one extra package: Wi-Fi | Some came with less than 4 GB: add memory |
| Mac Pro (2007, 8-core) | `MacPro2,1` | 8 cores, 8 threads | 1 / 32 GB | Needs steps by hand: Wi-Fi | Some came with less than 4 GB: add memory. [32-bit EFI](#2006-to-2008-32-bit-efi) |
| Mac Pro (2006) | `MacPro1,1` | 4 cores, 4 threads | 1 / 32 GB | Needs steps by hand: Wi-Fi | Some came with less than 4 GB: add memory. [32-bit EFI](#2006-to-2008-32-bit-efi) |
<!-- end of Mac Pro -->

### Xserve

<!-- Xserve: written by tools/mac-models.mjs -->
| Mac | Identifier | Cores and threads | Memory: came with / takes | Status | Good to know |
|---|---|---|---|---|---|
| Xserve (Early 2009) | `Xserve3,1` | 4 or 8 cores, 8 or 16 threads | 3 / 48 GB | Ready to try | Some came with less than 4 GB: add memory |
| Xserve (Early 2008) | `Xserve2,1` | 4 or 8 cores, 4 or 8 threads | 2 / 32 GB | Ready to try | Some came with less than 4 GB: add memory. No public report of this model anywhere |
| Xserve (Late 2006) | `Xserve1,1` | 4 cores, 4 threads | 1 / 32 GB | Ready to try | Some came with less than 4 GB: add memory. [32-bit EFI](#2006-to-2008-32-bit-efi) |
<!-- end of Xserve -->

The parts of each model, chip by chip, and which driver each one uses: [MAC-INTEL.md](MAC-INTEL.md#every-model-by-year).

## Below the minimum

**LordOS may start on these, slowly, and without support:** you can report what you find, but we don't promise to work on it. All have a processor with 2 threads, and some can't take
4 GB of memory either. Before you try one, read [its row in MAC-INTEL.md](MAC-INTEL.md#every-model-by-year): several need a package or steps by hand too.

<!-- below: written by tools/mac-models.mjs -->
| Mac | Identifier | Cores and threads | Memory: came with / takes | What is short |
|---|---|---|---|---|
| MacBook (13-inch, Mid 2010) | `MacBook7,1` | 2 cores, 2 threads | 2 / 16 GB | Processor |
| MacBook (13-inch, Late 2009) | `MacBook6,1` | 2 cores, 2 threads | 2 / 8 GB | Processor |
| MacBook (13-inch, Early 2009 and Mid 2009) | `MacBook5,2` | 2 cores, 2 threads | 2 / 8 GB | Processor |
| MacBook (13-inch, Aluminum, Late 2008) | `MacBook5,1` | 2 cores, 2 threads | 2 / 8 GB | Processor |
| MacBook (13-inch, Early 2008 and Late 2008) | `MacBook4,1` | 2 cores, 2 threads | 1 / 6 GB | Processor |
| MacBook (13-inch, Late 2007) | `MacBook3,1` | 2 cores, 2 threads | 1 / 6 GB | Processor |
| MacBook (13-inch, Late 2006 and Mid 2007) | `MacBook2,1` | 2 cores, 2 threads | 512 MB / 4 GB | Processor |
| MacBook Air (11-inch, Late 2010) | `MacBookAir3,1` | 2 cores, 2 threads | 2 / 4 GB | Processor |
| MacBook Air (13-inch, Late 2010) | `MacBookAir3,2` | 2 cores, 2 threads | 2 / 4 GB | Processor |
| MacBook Air (Late 2008 and Mid 2009) | `MacBookAir2,1` | 2 cores, 2 threads | 2 GB | Processor and memory |
| MacBook Air (Original) | `MacBookAir1,1` | 2 cores, 2 threads | 2 GB | Processor and memory |
| MacBook Pro (13-inch, Mid 2010) | `MacBookPro7,1` | 2 cores, 2 threads | 4 / 16 GB | Processor. **Reported not to start** ([#383](https://github.com/lordbasex/LordOS/issues/383)) |
| MacBook Pro (17-inch, Early 2009 and Mid 2009) | `MacBookPro5,2` | 2 cores, 2 threads | 4 / 8 GB | Processor |
| MacBook Pro (15-inch, Mid 2009, two graphics cards) | `MacBookPro5,3` | 2 cores, 2 threads | 4 / 8 GB | Processor |
| MacBook Pro (15-inch, 2.53 GHz, Mid 2009) | `MacBookPro5,4` | 2 cores, 2 threads | 4 / 8 GB | Processor |
| MacBook Pro (13-inch, Mid 2009) | `MacBookPro5,5` | 2 cores, 2 threads | 2 / 8 GB | Processor |
| MacBook Pro (15-inch, Late 2008) | `MacBookPro5,1` | 2 cores, 2 threads | 2 / 8 GB | Processor |
| MacBook Pro (15-inch and 17-inch, Early 2008) | `MacBookPro4,1` | 2 cores, 2 threads | 2 / 6 GB | Processor |
| MacBook Pro (15-inch and 17-inch, Mid 2007 and Late 2007) | `MacBookPro3,1` | 2 cores, 2 threads | 2 / 6 GB | Processor |
| MacBook Pro (17-inch, Late 2006) | `MacBookPro2,1` | 2 cores, 2 threads | 1 / 3 GB | Processor and memory |
| MacBook Pro (15-inch, Late 2006) | `MacBookPro2,2` | 2 cores, 2 threads | 1 / 3 GB | Processor and memory |
| Mac mini (Mid 2010, with its Server version) | `Macmini4,1` | 2 cores, 2 threads | 2 / 16 GB | Processor |
| Mac mini (Early 2009 and Late 2009) | `Macmini3,1` | 2 cores, 2 threads | 1 / 8 GB | Processor |
| Mac mini (Mid 2007) | `Macmini2,1` | 2 cores, 2 threads | 1 / 3 GB | Processor and memory |
| iMac (21.5-inch and 27-inch, Late 2009, Core 2 Duo) | `iMac10,1` | 2 cores, 2 threads | 4 / 16 GB | Processor |
| iMac (20-inch and 24-inch, Early 2009 and Mid 2009) | `iMac9,1` | 2 cores, 2 threads | 1 / 8 GB | Processor |
| iMac (20-inch and 24-inch, Early 2008) | `iMac8,1` | 2 cores, 2 threads | 1 / 6 GB | Processor |
| iMac (20-inch and 24-inch, Mid 2007) | `iMac7,1` | 2 cores, 2 threads | 1 / 6 GB | Processor |
| iMac (24-inch, Late 2006) | `iMac6,1` | 2 cores, 2 threads | 1 / 3 GB | Processor and memory |
| iMac (17-inch and 20-inch, Late 2006) | `iMac5,1` | 2 cores, 2 threads | 1 / 3 GB | Processor and memory |
| iMac (17-inch, Late 2006 CD) | `iMac5,2` | 2 cores, 2 threads | 512 MB / 3 GB | Processor and memory |
<!-- end of below -->

## Not supported

- **Macs with Apple silicon** (M1 and later). LordOS has no version for them.
- **Macs with a 32-bit processor** (Core Solo and Core Duo, all of 2006): `iMac4,1`, `iMac4,2`, `MacBook1,1`, `MacBookPro1,1`, `MacBookPro1,2` and `Macmini1,1`. LordOS can't run on them.
- **Macs with a PowerPC processor**, before 2006.

## What to expect

This is what should happen, by the parts each Mac has. The T2 models aren't in it.

| Part | What should happen |
|---|---|
| **Wi-Fi** | Works as it comes on some. On most models from 2011 to 2015, and some older, LordOS asks if it may install Broadcom's driver, which has known security flaws: [read this first](mac-intel/wifi-broadcom.md) |
| **Sound** | As it comes on most. From 2016 on, and on the 12-inch MacBook, it needs [a package](mac-intel/sound.md) |
| **Camera** | As it comes on most. Laptops from mid 2013 to 2017 without a Touch Bar need [a package and a file of Apple's](mac-intel/camera-facetime-hd.md) |
| **Touch Bar** | Needs [a package](MAC-DRIVERS.md#lordos-mac-touchbar), and Apple's own files on the disk. Touch ID doesn't work |
| **Bluetooth** | As it comes on most. Four models need [a package](MAC-DRIVERS.md#lordos-mac-bluetooth), and on `MacBook8,1` it doesn't work |
| **Sleep** | Not known on any model. [What was reported](MAC-INTEL.md#how-to-read-the-tables) |
| **Graphics** | Every model has a driver in LordOS. On 4K and 5K iMacs the picture is complete, at a lower resolution: [why](MAC-INTEL.md#what-doesnt-work-and-we-have-no-package-for) |

Broadcom's Wi-Fi driver is offered by LordOS itself. **The other packages can't be downloaded yet**: they aren't in LordOS, its Store or its updates. Each guide will say when they are.

## How to install

1. Back up your Mac. If you erase the disk, macOS and your files go with it.
2. [Write the ISO to a USB stick](ISO.md#writing-it-to-a-usb-stick).
3. Turn the Mac off, plug the stick in, turn it on and hold **Option (Alt)** until the disks appear. Choose the stick, "EFI Boot".
4. Try the picture, keyboard, trackpad, Wi-Fi and sound. Nothing is written on your disk until you install.
5. Open the installer when you are happy with it.

### Most Macs

The five steps above are all. [More about them](MAC-INTEL.md#most-macs-64-bit-efi-no-t1-or-t2-chip).

### 2006 to 2008: 32-bit EFI

You need the ISO of 0.8.10.6 or later; the released ones don't start on these models. Use a USB stick, not a DVD, and give it up to five minutes. [The guide](mac-intel/start-32-bit-efi.md).

### 2016 and 2017 with a Touch Bar: T1 chip

**Don't erase the whole disk.** The Touch Bar and the camera start from Apple's files on it. Make space in macOS first, and choose **Beside what is there** in the installer.
[The steps](MAC-INTEL.md#2016-and-2017-with-a-touch-bar-t1-chip).

### T2 chip

Not yet. [Why, and what to keep](MAC-INTEL.md#2017-imac-pro-and-2018-to-2020-t2-chip).

## What we check, and what only you can tell

There is no Mac here. We check LordOS in virtual machines, with made-up chips and with automatic tests: that it starts, that it installs, and that each driver loads and doesn't crash. **Whether your Mac
makes sound, shows a picture or wakes up, only a real one can tell.** The community's reports are what turns "not tried" into "works" or "doesn't work" on this page, each one with its link.

**If LordOS starts**, from the USB stick too:

1. Open **System Information → Report → Share on GitHub**. It shows what will be shared, saves the report and opens the form in your browser. You send it, with your own account.
2. The report has the model, which parts have a driver, the optional packages installed and how many times it slept and woke. It has no serial number, user name or network names.
3. LordOS can't know if you hear the sound or see the camera's picture, so it asks first: speakers, headphones, microphone, camera, keyboard light, Touch Bar and waking up. Leave what you didn't try at "Didn't try", or
   skip it all. In **Anything else?** write what it didn't ask, such as Wi-Fi, Bluetooth and the trackpad.

**If it doesn't start**, open a [bug report](https://github.com/lordbasex/LordOS/issues/new?template=bug_report.yml) with the model, its memory and what you see: how far it got, and a photo of where it stopped, without the
serial number. "It didn't start" helps as much as "it works".

---

LordOS isn't connected with Apple Inc. or endorsed by it. Mac, MacBook, MacBook Air, MacBook Pro, Mac mini, iMac, Mac Pro, Xserve, macOS, FaceTime and Touch ID are trademarks of Apple Inc.

**Sources.** Cores and memory: compared with Apple's pages of technical specifications for 37 of the 84 models that reach the minimum, and with Wikipedia's page of each line of Macs for the
rest, for the older ones and for memory above what Apple states. Threads: Wikipedia's tables of Intel's processors. Parts, drivers and reports: [MAC-INTEL.md](MAC-INTEL.md#where-this-comes-from).
