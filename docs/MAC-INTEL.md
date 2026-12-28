# Intel Macs, year by year (2006–2020): drivers and LordOS

Reviewed 2026-12-28. This is a study and a design. Nothing here has been built.

macOS 26 is [the last macOS for Intel Macs](https://www.macrumors.com/2025/06/09/intel-macs-no-more-updates/).
This document lists every Intel Mac, the driver of each part, and what LordOS lacks for it.

**A driver that exists is not proof that it works.** Only what is marked ✅ was confirmed by a person on LordOS.
A LordOS hardware report says "works" as soon as it finds a driver ([HARDWARE-REPORT.md](HARDWARE-REPORT.md)), so that alone does not earn a ✅.
Wi-Fi on the three confirmed Macs has a ✅ because it was their only connection and it was active.
Chip ids come from public [linuxhw](https://github.com/linuxhw) reports, compared with Debian 13's kernel (6.12.122).
No report exists for `iMac4,2`, `Xserve2,1` and `iMac20,2`; so most of their parts are ❔.

## Marks

- ✅ **Confirmed:** a person used it with LordOS and said it works.
- 🔵 **Should work:** the drivers are there, but nobody confirmed it on LordOS.
- 📦 **With a Debian package:** something Debian offers separately is missing, almost always Wi-Fi.
- 🔧 **To port or set up:** a Linux driver or fix exists, but Debian does not carry it. It would go in our `.deb`.
- ⚠️ **Special boot loader:** 64-bit processor, 32-bit firmware. The LordOS ISO has no loader for it.
- 🚫 **Cannot run it:** 32-bit processor.
- ❌ **Does not work**, or failed when tested.
- ❔ **Unknown.**

## 32-bit Macs: none can run LordOS

LordOS and Debian 13 for PCs need a 64-bit processor. No driver changes that.

| Year | Machine | Model | Processor | Memory (base/max) | Graphics | Does it work with LordOS? |
|---|---|---|---|---|---|---|
| 2006 | iMac 17"/20" | `iMac4,1` | Core Duo (Yonah) | 0.5/2 GB | Radeon X1600 | 🚫 No |
| 2006 | iMac 17" (education) | `iMac4,2` | Core Duo (Yonah) | 0.5/2 GB | Intel GMA 950 | 🚫 No |
| 2006 | MacBook 13" | `MacBook1,1` | Core Duo (Yonah) | 0.5/2 GB | Intel GMA 950 | 🚫 No |
| 2006 | MacBook Pro 15" | `MacBookPro1,1` | Core Duo (Yonah) | 0.5/2 GB | Radeon X1600 | 🚫 No |
| 2006 | MacBook Pro 17" | `MacBookPro1,2` | Core Duo (Yonah) | 1/2 GB | Radeon X1600 | 🚫 No |
| 2006 | Mac mini | `Macmini1,1` | Core Solo / Core Duo | 0.5/2 GB | Intel GMA 950 | 🚫 No |

Another 11 models, from 2006 to 2008, have a 64-bit processor and 32-bit firmware. They could run with a special boot loader, so they are in the next tables with ⚠️.

## 64-bit Macs: summary by year

| Year | Models | 🔵 As it is | 📦 With Debian packages | 🔧 Something to port | 🔧 With a T2 chip | ⚠️ 32-bit boot |
|---|---|---|---|---|---|---|
| 2006 | 8 | — | — | — | — | 8 |
| 2007 | 5 | 1 | 2 | — | — | 2 |
| 2008 | 9 | 1 | 7 | — | — | 1 |
| 2009 | 12 | 4 | 8 | — | — | — |
| 2010 | 10 | 8 | 2 | — | — | — |
| 2011 | 10 | 4 | 6 | — | — | — |
| 2012 | 10 | 2 | 8 | — | — | — |
| 2013 | 10 | — | 5 | 5 | — | — |
| 2014 | 3 | — | 3 | — | — | — |
| 2015 | 9 | 3 | — | 6 | — | — |
| 2016 | 4 | — | — | 4 | — | — |
| 2017 | 8 | — | — | 7 | 1 | — |
| 2018 | 4 | — | — | — | 4 | — |
| 2019 | 7 | — | — | 2 | 5 | — |
| 2020 | 6 | — | — | — | 6 | — |
| **Total** | **115** | **23** | **41** | **24** | **16** | **11** |

Each model is counted once, in the year it came out. Rows split by graphics card count once. `Xserve2,1` counts as 🔵 by similarity, without any report.
84 models reach 4 threads and 4 GB. Of those, 16 should work as they are, 25 need a Debian package, 24 need something ported, 16 have a T2 chip and 3 need the 32-bit boot loader.

Three models are confirmed:

- `MacBookAir4,2` (#694), with the 7.3.8 backports kernel, not 6.12.
- `MacBookPro11,4` (#136, #12, #78).
- `MacBookPro12,1` (#155, #8, #12, #21, #78).

There is no report from any iMac, iMac Pro, Mac mini or Mac Pro.
The USB stick froze on a 2010 13" MacBook Pro, `MacBookPro7,1` (#383). The cause is unknown.

## Parts common to all

| Part | Driver | State |
|---|---|---|
| USB keyboard and mouse | `usbhid` | 🔵 Also needed to install on Macs with a T2 chip |
| Magic Mouse and Magic Trackpad | `hid-magicmouse` | 🔵 |
| USB ports | `xhci_hcd`, `ehci-pci`, `uhci_hcd` | 🔵 |
| Thunderbolt, from 2011 | `thunderbolt` | 🔵 Not tested with a device |
| Screen brightness | graphics driver, `apple_bl` or `apple-gmux` | ✅ on the two 2015 MacBook Pros; ❔ on the rest |
| Keyboard light, where there is one | `applesmc`; `applespi` on SPI keyboards; `hid-apple` with a T2 chip (needs `t2bce`) | ✅ on the two 2015 MacBook Pros; ❔ on the rest |
| Switching between two graphics cards | `apple-gmux` | 🔵; ❔ partly with a T2 chip |
| Card reader on USB | `usb-storage` | 🔵 `MacBookPro5,3`, `MacBookPro5,4`, `MacBookPro5,5`, `MacBookPro6,2`, `MacBookPro7,1`, `MacBookPro11,1`, `MacBookPro11,2`, `MacBookPro11,3`, `MacBookPro11,4`, `MacBookPro11,5`, `MacBookPro12,1`, `MacBookAir3,2`, `MacBookAir4,2`, `MacBookAir5,2`, `MacBookAir6,2`, `MacBookAir7,2`, `iMac10,1`, `iMac11,1`, `iMac11,2`, `iMac11,3`, `iMac12,1`, `iMac12,2`, `iMac20,1`, `iMacPro1,1` |
| Card reader on PCIe | `sdhci-pci` | 🔵 `MacBookPro8,1`, `MacBookPro8,2`, `MacBookPro9,1`, `MacBookPro9,2`, `MacBookPro10,1`, `MacBookPro10,2`, `Macmini4,1`, `Macmini5,1`, `Macmini5,2`, `Macmini5,3`, `Macmini6,1`, `Macmini6,2`, `Macmini7,1`, `iMac13,1`, `iMac13,2`, `iMac13,3`, `iMac14,1`, `iMac14,2`, `iMac14,3`, `iMac14,4`, `iMac15,1`, `iMac16,1`, `iMac16,2`, `iMac17,1`, `iMac18,1`, `iMac18,2`, `iMac18,3`, `iMac19,1`, `iMac19,2` |
| CD and DVD drive | `sr_mod` | 🔵 |
| Infrared remote | `hid-appleir` | 🔵 |
| FireWire | `firewire-ohci` | 🔵 |
| External monitor | graphics driver | ✅ on `MacBookPro11,4` (#98); ❔ on the rest |

## 64-bit Macs, year by year

Memory shows the base amount and the most we found documented or seen in a real machine. Apple sometimes states less.

### 2006

Apple moves from PowerPC to Intel. The Core Solo and Core Duo models are in the 32-bit table above.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| iMac 17"/20" | `iMac5,1` | Core 2 Duo T7400 | 2/2 | 1/3 GB | Radeon X1600 | No: 2 threads and little memory | ⚠️ Only with a 32-bit boot loader | Boot: the EFI is 32-bit and the LordOS ISO has no loader for it. Wi-Fi: Debian package. Camera: Debian package and Apple's file |
| iMac 17" (Intel graphics) | `iMac5,2` | Core 2 Duo T5600 | 2/2 | 0.5/3 GB | Intel GMA 950 | No: 2 threads and little memory | ⚠️ Only with a 32-bit boot loader | Boot: the EFI is 32-bit and the LordOS ISO has no loader for it. Wi-Fi: Debian package. Camera: Debian package and Apple's file |
| iMac 24" | `iMac6,1` | Core 2 Duo T7400 | 2/2 | 1/3 GB | GeForce 7300/7600 GT | No: 2 threads and little memory | ⚠️ Only with a 32-bit boot loader | Boot: the EFI is 32-bit and the LordOS ISO has no loader for it. Wi-Fi: Debian package. Camera: Debian package and Apple's file |
| MacBook 13" | `MacBook2,1` | Core 2 Duo T5600–T7400 | 2/2 | 0.5/4 GB | Intel GMA 950 | No: 2 threads | ⚠️ Only with a 32-bit boot loader | Boot: the EFI is 32-bit and the LordOS ISO has no loader for it. Camera: Debian package and Apple's file |
| MacBook Pro 17" | `MacBookPro2,1` | Core 2 Duo T7600 | 2/2 | 1/3 GB | Radeon X1600 | No: 2 threads and little memory | ⚠️ Only with a 32-bit boot loader | Boot: the EFI is 32-bit and the LordOS ISO has no loader for it. Camera: Debian package and Apple's file |
| MacBook Pro 15" | `MacBookPro2,2` | Core 2 Duo T7400–T7600 | 2/2 | 1/3 GB | Radeon X1600 | No: 2 threads and little memory | ⚠️ Only with a 32-bit boot loader | Boot: the EFI is 32-bit and the LordOS ISO has no loader for it. Camera: Debian package and Apple's file |
| Mac Pro | `MacPro1,1` | 2× Xeon 5130–5160 | 4/4 | 1/32 GB | GeForce 7300 GT… | Yes | ⚠️ Only with a 32-bit boot loader | Boot: the EFI is 32-bit and the LordOS ISO has no loader for it. Wi-Fi: Debian package |
| Xserve | `Xserve1,1` | 2× Xeon 5100 | 4/4 | 1/32 GB | Radeon X1300 | Yes | ⚠️ Only with a 32-bit boot loader | Boot: the EFI is 32-bit and the LordOS ISO has no loader for it |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `iMac5,1` | 🔵 `radeon` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 📦 `isight_firmware` + Apple's file | 🔵 `snd-hda-codec-idt` | 🔵 `snd-hda-codec-idt` |
| `iMac5,2` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 📦 `isight_firmware` + Apple's file | 🔵 `snd-hda-codec-idt` | 🔵 `snd-hda-codec-idt` |
| `iMac6,1` | 🔵 `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 📦 `isight_firmware` + Apple's file | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `MacBook2,1` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `appletouch` | 📦 `isight_firmware` + Apple's file | 🔵 `snd-hda-codec-idt` | 🔵 `snd-hda-codec-idt` |
| `MacBookPro2,1` | 🔵 `radeon` | 🔵 `hid-apple` | 🔵 `appletouch` | 📦 `isight_firmware` + Apple's file | 🔵 `snd-hda-codec-idt` | 🔵 `snd-hda-codec-idt` |
| `MacBookPro2,2` | 🔵 `radeon` | 🔵 `hid-apple` | 🔵 `appletouch` | 📦 `isight_firmware` + Apple's file | 🔵 `snd-hda-codec-idt` | 🔵 `snd-hda-codec-idt` |
| `MacPro1,1` | 🔵 by card: `radeon`, `amdgpu` or `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-realtek` |
| `Xserve1,1` | 🔵 `radeon` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | none |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `iMac5,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac5,2` | 📦 BCM4311: `b43` + `firmware-b43-installer`, or `wl` | ❔ | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac6,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | none | 🔵 `applesmc` | none | none | ❔ |
| `MacBook2,1` | 🔵 Atheros: `ath9k` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro2,1` | 🔵 Atheros: `ath9k` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro2,2` | 🔵 Atheros: `ath9k` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacPro1,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 optional: `btusb` | 🔵 `e1000e` | 🔵 `ahci` or `ata_piix` | none | 🔵 `applesmc` | none | none | ❔ |
| `Xserve1,1` | none | none | 🔵 `e1000e` | ❔ | none | 🔵 `applesmc` | none | none | ❔ |

### 2007

First iMac in aluminium and glass.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| iMac 20"/24" (aluminium) | `iMac7,1` | Core 2 Duo T7300–T7700 | 2/2 | 1/6 GB | Radeon HD 2400/2600 | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| MacBook 13" | `MacBook3,1` | Core 2 Duo T7300–T7500 | 2/2 | 1/6 GB | Intel GMA X3100 | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package. Camera: Debian package and Apple's file |
| MacBook Pro 15"/17" | `MacBookPro3,1` | Core 2 Duo T7500–T7800 | 2/2 | 2/6 GB | GeForce 8600M GT | No: 2 threads | 🔵 Yes, it should | Nothing known |
| Mac mini | `Macmini2,1` | Core 2 Duo T5600–T7200 | 2/2 | 1/3 GB | Intel GMA 950 | No: 2 threads and little memory | ⚠️ Only with a 32-bit boot loader; sources disagree | Boot: the EFI is 32-bit and the LordOS ISO has no loader for it |
| Mac Pro (8-core) | `MacPro2,1` | 2× Xeon X5365 | 8/8 | 1/32 GB | GeForce 7300 GT… | Yes | ⚠️ Only with a 32-bit boot loader | Boot: the EFI is 32-bit and the LordOS ISO has no loader for it. Wi-Fi: Debian package |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `iMac7,1` | 🔵 `radeon` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `MacBook3,1` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `appletouch` | 📦 `isight_firmware` + Apple's file | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `MacBookPro3,1` | 🔵 `nouveau` | 🔵 `hid-apple` | 🔵 `appletouch` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `Macmini2,1` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-idt` |
| `MacPro2,1` | 🔵 by card: `radeon`, `amdgpu` or `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-realtek` |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `iMac7,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | none | 🔵 `applesmc` | none | none | ❔ |
| `MacBook3,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro3,1` | 🔵 Atheros: `ath9k` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `Macmini2,1` | 🔵 Atheros: `ath5k` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | none | 🔵 `applesmc` | none | none | ❔ |
| `MacPro2,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 optional: `btusb` | 🔵 `e1000e` | 🔵 `ahci` or `ata_piix` | none | 🔵 `applesmc` | none | none | ❔ |

### 2008

The MacBook Air and the one-piece aluminium body arrive.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| MacBook Air 13" | `MacBookAir1,1` | Core 2 Duo P7500–P7700 | 2/2 | 2 GB | Intel GMA X3100 | No: 2 threads and little memory | ⚠️ Only with a 32-bit boot loader | Boot: the EFI is 32-bit and the LordOS ISO has no loader for it. Wi-Fi: Debian package |
| MacBook Air 13" (late 2008 and 2009) | `MacBookAir2,1` | Core 2 Duo SL9300–SL9600 | 2/2 | 2 GB | GeForce 9400M | No: 2 threads and little memory | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| MacBook 13" (white or black) | `MacBook4,1` | Core 2 Duo T8100–T8300 | 2/2 | 1/6 GB | Intel GMA X3100 | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package. Camera: Debian package and Apple's file |
| MacBook 13" (aluminium) | `MacBook5,1` | Core 2 Duo P7350–P8600 | 2/2 | 2/8 GB | GeForce 9400M | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| MacBook Pro 15"/17" | `MacBookPro4,1` | Core 2 Duo T8300–T9500 | 2/2 | 2/6 GB | GeForce 8600M GT | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| MacBook Pro 15" (unibody) | `MacBookPro5,1` | Core 2 Duo P8600–T9550 | 2/2 | 2/8 GB | GeForce 9400M + 9600M GT | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package. Graphics: `nouveau` left errors in logs; test it |
| iMac 20"/24" | `iMac8,1` | Core 2 Duo E8135–E8335 | 2/2 | 1/6 GB | Radeon HD 2400/2600 | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| iMac 24" (GeForce) | `iMac8,1` | Core 2 Extreme | 2/2 | 2/6 GB | GeForce 8800 GS | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| Mac Pro | `MacPro3,1` | 1–2× Xeon E5462–X5482 | 4–8/4–8 | 2/32 GB | Radeon HD 2600 XT… | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| Xserve | `Xserve2,1` | 1–2× Xeon 5400 | 4–8/4–8 | 2/32 GB | Radeon X1300 | Yes | ❔ No report exists for this model | Nothing known |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `MacBookAir1,1` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `MacBookAir2,1` | 🔵 `nouveau` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `MacBook4,1` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `appletouch` | 📦 `isight_firmware` + Apple's file | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `MacBook5,1` | 🔵 `nouveau` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `MacBookPro4,1` | 🔵 `nouveau` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `MacBookPro5,1` | 🔵 `nouveau` (two GPUs); it left errors in logs | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `iMac8,1` | 🔵 `radeon` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `iMac8,1` | 🔵 `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `MacPro3,1` | 🔵 by card: `radeon`, `amdgpu` or `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-realtek` |
| `Xserve2,1` | ❔ | ❔ | ❔ | none | none | none |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `MacBookAir1,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | none | 🔵 `ahci` or `ata_piix` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookAir2,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBook4,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBook5,1` | 📦 BCM4322: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro4,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro5,1` | 📦 BCM4322: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `iMac8,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac8,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `sky2` | 🔵 `ahci` or `ata_piix` | none | 🔵 `applesmc` | none | none | ❔ |
| `MacPro3,1` | 📦 BCM4322: `b43` + `firmware-b43-installer`, or `wl` | 🔵 optional: `btusb` | 🔵 `e1000e` | 🔵 `ahci` or `ata_piix` | none | 🔵 `applesmc` | none | none | ❔ |
| `Xserve2,1` | none | none | ❔ | ❔ | none | ❔ | none | none | ❔ |

### 2009

The 13" MacBook Pro and the 21.5" and 27" iMacs arrive, with the first Core i5 and i7.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| MacBook 13" (white) | `MacBook5,2` | Core 2 Duo P7350–P7450 | 2/2 | 2/8 GB | GeForce 9400M | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package. Camera: Debian package and Apple's file. Graphics: `nouveau` left errors in logs; test it |
| MacBook 13" (unibody) | `MacBook6,1` | Core 2 Duo P7550 | 2/2 | 2/8 GB | GeForce 9400M | No: 2 threads | 🔵 Yes, it should | Nothing known |
| MacBook Pro 17" | `MacBookPro5,2` | Core 2 Duo T9550–T9900 | 2/2 | 4/8 GB | GeForce 9400M + 9600M GT | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| MacBook Pro 15" (two GPUs) | `MacBookPro5,3` | Core 2 Duo P8800–T9900 | 2/2 | 4/8 GB | GeForce 9400M + 9600M GT | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package. Graphics: `nouveau` left errors in logs; test it |
| MacBook Pro 15" | `MacBookPro5,4` | Core 2 Duo P8700 | 2/2 | 4/8 GB | GeForce 9400M | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| MacBook Pro 13" | `MacBookPro5,5` | Core 2 Duo P7550–P8700 | 2/2 | 2/8 GB | GeForce 9400M | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package. Graphics: `nouveau` left errors in logs; test it |
| Mac mini + Server | `Macmini3,1` | Core 2 Duo P7350–P8700 | 2/2 | 1/8 GB | GeForce 9400M | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| iMac 20"/24" | `iMac9,1` | Core 2 Duo E8135–E8435 | 2/2 | 1/8 GB | GeForce 9400M / GT 120–130 | No: 2 threads | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package. Graphics: `nouveau` left errors in logs; test it |
| iMac 21.5"/27" | `iMac10,1` | Core 2 Duo E7600… | 2/2 | 4/16 GB | GeForce 9400M | No: 2 threads | 🔵 Yes, it should | Graphics: `nouveau` left errors in logs; test it |
| iMac 21.5"/27" (Radeon) | `iMac10,1` | Core 2 Duo E7600… | 2/2 | 4/16 GB | Radeon HD 4670 | No: 2 threads | 🔵 Yes, it should | Nothing known |
| iMac 27" | `iMac11,1` | Core i5-750 / i7-860 | 4/4–8 | 4/32 GB | Radeon HD 4850 | Yes | 🔵 Yes, it should | Nothing known |
| Mac Pro | `MacPro4,1` | 1–2× Xeon W3520–X5570 | 4–8/8–16 | 3/32 GB | GeForce GT 120… | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| Xserve | `Xserve3,1` | 1–2× Xeon 5500 | 4–8/8–16 | 3/48 GB | GeForce GT 120 | Yes | 🔵 Yes, it should | Nothing known |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `MacBook5,2` | 🔵 `nouveau`; it left errors in logs | 🔵 `hid-apple` | 🔵 `appletouch` | 📦 `isight_firmware` + Apple's file | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `MacBook6,1` | 🔵 `nouveau` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro5,2` | 🔵 `nouveau` (two GPUs) | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `MacBookPro5,3` | 🔵 `nouveau` (two GPUs); it left errors in logs | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro5,4` | 🔵 `nouveau` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro5,5` | 🔵 `nouveau`; it left errors in logs | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `Macmini3,1` | 🔵 `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-realtek` |
| `iMac9,1` | 🔵 `nouveau`; it left errors in logs | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-realtek` | 🔵 `snd-hda-codec-realtek` |
| `iMac10,1` | 🔵 `nouveau`; it left errors in logs | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `iMac10,1` | 🔵 `radeon` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `iMac11,1` | 🔵 `radeon` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacPro4,1` | 🔵 by card: `radeon`, `amdgpu` or `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-realtek` |
| `Xserve3,1` | 🔵 `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | none |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `MacBook5,2` | 📦 BCM4322: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBook6,1` | 🔵 BCM43224: `brcmsmac` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro5,2` | 📦 BCM4322: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro5,3` | 📦 BCM4322: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro5,4` | 📦 BCM4322: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro5,5` | 📦 BCM4322: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `Macmini3,1` | 📦 BCM4321: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac9,1` | 📦 BCM4322: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac10,1` | 🔵 Atheros: `ath9k` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac10,1` | 🔵 Atheros: `ath9k` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac11,1` | 🔵 Atheros: `ath9k` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `MacPro4,1` | 📦 BCM4322: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `e1000e` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `Xserve3,1` | none | none | 🔵 `e1000e` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |

### 2010

New MacBook Air design, with an 11" version, and a new Mac mini.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| MacBook 13" | `MacBook7,1` | Core 2 Duo P8600 | 2/2 | 2/16 GB | GeForce 320M | No: 2 threads | 🔵 Yes, it should | Nothing known |
| MacBook Air 11" | `MacBookAir3,1` | Core 2 Duo SU9400… | 2/2 | 2/4 GB, soldered | GeForce 320M | No: 2 threads | 🔵 Yes, it should | Nothing known |
| MacBook Air 13" | `MacBookAir3,2` | Core 2 Duo SL9400–SL9600 | 2/2 | 2/4 GB, soldered | GeForce 320M | No: 2 threads | 🔵 Yes, it should | Nothing known |
| MacBook Pro 17" | `MacBookPro6,1` | Core i5-540M / i7-620M | 2/4 | 4/8 GB | Intel HD + GeForce GT 330M | Yes | 🔵 Yes, it should | Graphics: `nouveau` left errors in logs; test it |
| MacBook Pro 15" | `MacBookPro6,2` | Core i5-520M / i7-620M | 2/4 | 4/8 GB | Intel HD + GeForce GT 330M | Yes | 🔵 Yes, it should | Graphics: `nouveau` left errors in logs; test it |
| MacBook Pro 13" | `MacBookPro7,1` | Core 2 Duo P8600–P8800 | 2/2 | 4/16 GB | GeForce 320M | No: 2 threads | ❌ It froze at boot | Wi-Fi: Debian package. Graphics: `nouveau` left errors in logs; test it |
| Mac mini + Server | `Macmini4,1` | Core 2 Duo P8600–P8800 | 2/2 | 2/16 GB | GeForce 320M | No: 2 threads | 🔵 Yes, it should | Graphics: `nouveau` left errors in logs; test it |
| iMac 21.5" | `iMac11,2` | Core i3-540/550, i5-680 | 2/4 | 4/16 GB | Radeon HD 4670/5670 | Yes | 🔵 Yes, it should | Nothing known |
| iMac 27" | `iMac11,3` | Core i3-550, i5-760, i7-870 | 2–4/4–8 | 4/32 GB | Radeon HD 5670/5750 | Yes | 🔵 Yes, it should | Nothing known |
| Mac Pro (2010, 2012) | `MacPro5,1` | 1–2× Xeon W3530–X5675 | 4–12/8–24 | 3/128 GB | Radeon HD 5770/5870… | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `MacBook7,1` | 🔵 `nouveau` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookAir3,1` | 🔵 `nouveau` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookAir3,2` | 🔵 `nouveau` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro6,1` | 🔵 `i915` + `nouveau`; it left errors in logs | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro6,2` | 🔵 `i915` + `nouveau`; it left errors in logs | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro7,1` | 🔵 `nouveau`; it left errors in logs | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `Macmini4,1` | 🔵 `nouveau`; it left errors in logs | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-cirrus` |
| `iMac11,2` | 🔵 `radeon` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `iMac11,3` | 🔵 `radeon` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacPro5,1` | 🔵 by card: `radeon`, `amdgpu` or `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-realtek` |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `MacBook7,1` | 🔵 BCM43224: `brcmsmac` | 🔵 `btusb` | 🔵 `forcedeth` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookAir3,1` | 🔵 BCM43224: `brcmsmac` | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookAir3,2` | 🔵 BCM43224: `brcmsmac` | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro6,1` | 🔵 BCM43224: `brcmsmac` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro6,2` | 🔵 BCM43224: `brcmsmac` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro7,1` | 📦 BCM4322: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `Macmini4,1` | 🔵 BCM43224: `brcmsmac` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac11,2` | 🔵 Atheros: `ath9k` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac11,3` | 🔵 Atheros: `ath9k` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `MacPro5,1` | 📦 BCM4322: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `e1000e` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |

### 2011

Thunderbolt and Sandy Bridge processors arrive.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| MacBook Air 11" | `MacBookAir4,1` | Core i5-2467M | 2/4 | 2/4 GB, soldered | Intel HD 3000 | Yes | 🔵 Yes, it should | Nothing known |
| MacBook Air 13" | `MacBookAir4,2` | Core i5-2557M | 2/4 | 4 GB, soldered | Intel HD 3000 | Yes | ✅ Confirmed | Nothing known |
| MacBook Pro 13" | `MacBookPro8,1` | Core i5-2415M … i7-2640M | 2/4 | 4/16 GB | Intel HD 3000 | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| MacBook Pro 15" | `MacBookPro8,2` | Core i7-2635QM … 2760QM | 4/8 | 4/16 GB | HD 3000 + Radeon HD 6490M–6770M | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| MacBook Pro 17" | `MacBookPro8,3` | Core i7-2720QM … 2860QM | 4/8 | 4/16 GB | HD 3000 + Radeon HD 6750M–6770M | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| Mac mini | `Macmini5,1` | Core i5-2415M | 2/4 | 2/16 GB | Intel HD 3000 | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| Mac mini (Radeon) | `Macmini5,2` | Core i5-2520M | 2/4 | 4/16 GB | HD 3000 + Radeon HD 6630M | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| Mac mini Server | `Macmini5,3` | Core i7-2635QM | 4/8 | 4/16 GB | Intel HD 3000 | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| iMac 21.5" | `iMac12,1` | Core i3-2100, i5-2400S… | 2–4/4 | 2/32 GB | HD 3000/2000 + Radeon HD 6750M… | Yes | 🔵 Yes, it should | Nothing known |
| iMac 27" | `iMac12,2` | Core i5-2500S/2400, i7-2600 | 4/4–8 | 4/32 GB | HD 3000/2000 + Radeon HD 6770M/6970M | Yes | 🔵 Yes, it should | Nothing known |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `MacBookAir4,1` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookAir4,2` | ✅ `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus`; LordOS detects it, nobody said whether it works |
| `MacBookPro8,1` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro8,2` | 🔵 `i915` + `radeon` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro8,3` | 🔵 `i915` + `radeon` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `Macmini5,1` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-cirrus` |
| `Macmini5,2` | 🔵 `i915` + `radeon` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-cirrus` |
| `Macmini5,3` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-cirrus` |
| `iMac12,1` | 🔵 `i915` + `radeon` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `iMac12,2` | 🔵 `i915` + `radeon` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `MacBookAir4,1` | 🔵 BCM43224: `brcmsmac` | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookAir4,2` | ✅ BCM43224: `brcmsmac` | 🔵 `btusb`; LordOS detects it, nobody said whether it works | none | ✅ `ahci` | ✅ `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro8,1` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro8,2` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro8,3` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `Macmini5,1` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `Macmini5,2` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `Macmini5,3` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac12,1` | 🔵 Atheros: `ath9k` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac12,2` | 🔵 Atheros: `ath9k` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |

### 2012

The Retina screen reaches the MacBook Pro, and the thin iMac arrives.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| MacBook Air 11" | `MacBookAir5,1` | Core i5-3317U, i7-3667U | 2/4 | 4/8 GB, soldered | Intel HD 4000 | Yes | 🔵 Yes, it should | Nothing known |
| MacBook Air 13" | `MacBookAir5,2` | Core i5-3427U, i7-3667U | 2/4 | 4/8 GB, soldered | Intel HD 4000 | Yes | 🔵 Yes, it should | Nothing known |
| MacBook Pro 15" | `MacBookPro9,1` | Core i7-3615QM … 3820QM | 4/8 | 4/16 GB | HD 4000 + GeForce GT 650M | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package. Graphics: `nouveau` left errors in logs; test it |
| MacBook Pro 13" | `MacBookPro9,2` | Core i5-3210M, i7-3520M | 2/4 | 4/16 GB | Intel HD 4000 | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| MacBook Pro Retina 15" | `MacBookPro10,1` | Core i7-3615QM … 3840QM | 4/8 | 8/16 GB, soldered | HD 4000 + GeForce GT 650M | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| MacBook Pro Retina 13" | `MacBookPro10,2` | Core i5-3210M … i7-3540M | 2/4 | 8 GB, soldered | Intel HD 4000 | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| Mac mini | `Macmini6,1` | Core i5-3210M | 2/4 | 4/16 GB | Intel HD 4000 | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| Mac mini + Server | `Macmini6,2` | Core i7-3615QM/3720QM | 4/8 | 4/16 GB | Intel HD 4000 | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| iMac 21.5" | `iMac13,1` | Core i5-3330S… | 4/4–8 | 8/16 GB | GeForce GT 640M/650M | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| iMac 27" | `iMac13,2` | Core i5-3470S, i7-3770 | 4/4–8 | 8/32 GB | GeForce GTX 660M–680MX | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |

One person confirmed that LordOS works on a 2012 MacBook Pro (#2), but did not say which of the four it was.

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `MacBookAir5,1` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookAir5,2` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro9,1` | 🔵 `i915` + `nouveau`; it left errors in logs | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro9,2` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro10,1` | 🔵 `i915` + `nouveau` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro10,2` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `Macmini6,1` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-cirrus` |
| `Macmini6,2` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-cirrus` |
| `iMac13,1` | 🔵 `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `iMac13,2` | 🔵 `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `MacBookAir5,1` | 🔵 BCM43224: `brcmsmac` | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookAir5,2` | 🔵 BCM43224: `brcmsmac` | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro9,1` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro9,2` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro10,1` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro10,2` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `Macmini6,1` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `Macmini6,2` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac13,1` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac13,2` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |

### 2013

Cylinder Mac Pro and Haswell processors.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| iMac 21.5" (education) | `iMac13,3` | Core i3-3225 | 2/4 | 4/16 GB | Intel HD 4000 | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| MacBook Air 11" (2013, 2014) | `MacBookAir6,1` | Core i5-4250U/4260U… | 2/4 | 4/8 GB, soldered | Intel HD 5000 | Yes | 🔧 Partly. Still to port: camera | Wi-Fi: Debian package. Camera: port, and Apple's file |
| MacBook Air 13" (2013, 2014) | `MacBookAir6,2` | Core i5-4250U/4260U… | 2/4 | 4/8 GB, soldered | Intel HD 5000 | Yes | 🔧 Partly. Still to port: camera | Wi-Fi: Debian package. Camera: port, and Apple's file |
| MacBook Pro Retina 13" (2013, 2014) | `MacBookPro11,1` | Core i5-4258U/4278U… | 2/4 | 4/16 GB, soldered | Intel Iris 5100 | Yes | 🔧 Partly. Still to port: camera | Wi-Fi: Debian package. Camera: port, and Apple's file |
| MacBook Pro Retina 15" (2013, 2014) | `MacBookPro11,2` | Core i7-4750HQ/4770HQ | 4/8 | 8/16 GB, soldered | Intel Iris Pro 5200 | Yes | 🔧 Partly. Still to port: camera | Wi-Fi: Debian package. Camera: port, and Apple's file |
| MacBook Pro Retina 15" (two GPUs) | `MacBookPro11,3` | Core i7-4850HQ/4870HQ | 4/8 | 16 GB, soldered | Iris Pro + GeForce GT 750M | Yes | 🔧 Partly. Still to port: camera | Wi-Fi: Debian package. Camera: port, and Apple's file |
| iMac 21.5" | `iMac14,1` | Core i5-4570R | 4/4 | 8/16 GB | Intel Iris Pro 5200 | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| iMac 27" | `iMac14,2` | Core i5-4570/4670, i7-4771 | 4/4–8 | 8/32 GB | GeForce GT 755M–GTX 780M | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| iMac 21.5" (GeForce) | `iMac14,3` | Core i5-4570S, i7-4770S | 4/4–8 | 8/16 GB | GeForce GT 750M | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| Mac Pro (cylinder) | `MacPro6,1` | Xeon E5-1620 v2 … E5-2697 v2 | 4–12/8–24 | 12/128 GB | 2× FirePro D300/D500/D700 | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `iMac13,3` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookAir6,1` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔧 `facetimehd` + Apple's file | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookAir6,2` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔧 `facetimehd` + Apple's file | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro11,1` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔧 `facetimehd` + Apple's file | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro11,2` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔧 `facetimehd` + Apple's file | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro11,3` | 🔵 `i915` + `nouveau` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔧 `facetimehd` + Apple's file | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `iMac14,1` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `iMac14,2` | 🔵 `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `iMac14,3` | 🔵 `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacPro6,1` | 🔵 `radeon` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-cirrus` |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `iMac13,3` | 📦 BCM4331: `b43` + `firmware-b43-installer`, or `wl` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `MacBookAir6,1` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookAir6,2` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro11,1` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro11,2` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro11,3` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `iMac14,1` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac14,2` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac14,3` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `MacPro6,1` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |

### 2014

First iMac with a 5K Retina screen.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| Mac mini | `Macmini7,1` | Core i5-4260U … i7-4578U | 2/4 | 4/16 GB, soldered | Intel HD 5000 / Iris 5100 | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| iMac 21.5" | `iMac14,4` | Core i5-4260U | 2/4 | 8 GB, soldered | Intel HD 5000 | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package |
| iMac 27" 5K (2014, 2015) | `iMac15,1` | Core i5-4590/4690, i7-4790K | 4/4–8 | 8/32 GB | Radeon R9 M290X/M295X | Yes | 📦 Yes, after installing a Debian package | Wi-Fi: Debian package. 5K or 4K screen: test |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `Macmini7,1` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔵 `snd-hda-codec-cirrus` |
| `iMac14,4` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `iMac15,1` | 🔵 `radeon` or `amdgpu`; full picture, at a lower resolution | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `Macmini7,1` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac14,4` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac15,1` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |

### 2015

The MacBook name returns with the 12" model.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| MacBook 12" | `MacBook8,1` | Core M-5Y31 … 5Y71 | 2/4 | 8 GB, soldered | Intel HD 5300 | Yes | 🔧 Partly. Still to port: sound, Bluetooth, keyboard, camera | Sound: port. Bluetooth: two settings. Keyboard and trackpad: boot setting. Camera: port, and Apple's file |
| MacBook Air 11" | `MacBookAir7,1` | Core i5-5250U, i7-5650U | 2/4 | 4/8 GB, soldered | Intel HD 6000 | Yes | 🔧 Partly. Still to port: camera | Wi-Fi: Debian package. Camera: port, and Apple's file |
| MacBook Air 13" (2015, 2017) | `MacBookAir7,2` | Core i5-5250U/5350U… | 2/4 | 4/8 GB, soldered | Intel HD 6000 | Yes | 🔧 Partly. Still to port: camera | Wi-Fi: Debian package. Camera: port, and Apple's file |
| MacBook Pro Retina 15" | `MacBookPro11,4` | Core i7-4770HQ | 4/8 | 16 GB, soldered | Intel Iris Pro 5200 | Yes | ✅ Confirmed, without the camera | Camera: port, and Apple's file |
| MacBook Pro Retina 15" (Radeon) | `MacBookPro11,5` | Core i7-4870HQ/4980HQ | 4/8 | 16 GB, soldered | Iris Pro + Radeon R9 M370X | Yes | 🔧 Partly. Still to port: camera | Camera: port, and Apple's file |
| MacBook Pro Retina 13" | `MacBookPro12,1` | Core i5-5257U… | 2/4 | 8/16 GB, soldered | Intel Iris 6100 | Yes | ✅ Confirmed; camera added by hand | Camera: port, and Apple's file |
| iMac 21.5" | `iMac16,1` | Core i5-5250U | 2/4 | 8/16 GB, soldered | Intel HD 6000 | Yes | 🔵 Yes, it should | Nothing known |
| iMac 21.5" 4K | `iMac16,2` | Core i5-5575R/5675R… | 4/4–8 | 8/16 GB, soldered | Intel Iris Pro 6200 | Yes | 🔵 Yes, it should | Nothing known |
| iMac 27" 5K | `iMac17,1` | Core i5-6500/6600, i7-6700K | 4/4–8 | 8/64 GB | Radeon R9 M380–M395X | Yes | 🔵 Yes, it should | 5K or 4K screen: test |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `MacBook8,1` | 🔵 `i915` | 🔧 `applespi`, with a setting | 🔧 `applespi`, with a setting | 🔧 `facetimehd` + Apple's file | ❔ | 🔧 `macbook8.1-speaker-driver` |
| `MacBookAir7,1` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔧 `facetimehd` + Apple's file | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookAir7,2` | 🔵 `i915` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔧 `facetimehd` + Apple's file | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro11,4` | ✅ `i915` | ✅ `hid-apple` | 🔵 `bcm5974` | 🔧 `facetimehd` + Apple's file | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus`; LordOS detects it, nobody said whether it works |
| `MacBookPro11,5` | 🔵 `i915` + `radeon` | 🔵 `hid-apple` | 🔵 `bcm5974` | 🔧 `facetimehd` + Apple's file | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `MacBookPro12,1` | ✅ `i915` | ✅ `hid-apple` | 🔵 `bcm5974` | ✅ `facetimehd`, installed by hand | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus`; LordOS detects it, nobody said whether it works |
| `iMac16,1` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `iMac16,2` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |
| `iMac17,1` | 🔵 `radeon` or `amdgpu`; full picture, at a lower resolution | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | 🔵 `snd-hda-codec-cirrus` | 🔵 `snd-hda-codec-cirrus` |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `MacBook8,1` | 🔵 BCM4350: `brcmfmac` | 🔧 `hci_uart`, with two settings | none | 🔵 `nvme` | 🔵 `sbs` | none | none | none | 🔧 light sleep only (`s2idle`) |
| `MacBookAir7,1` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | none | 🔵 `nvme` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookAir7,2` | 📦 BCM4360: `wl` (`broadcom-sta-dkms`) | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro11,4` | ✅ BCM43602: `brcmfmac` | ✅ `btusb` | none | ✅ `ahci` | ✅ `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro11,5` | 🔵 BCM43602: `brcmfmac` | 🔵 `btusb` | none | 🔵 `ahci` | 🔵 `sbs` | 🔵 `applesmc` | none | none | ❔ |
| `MacBookPro12,1` | ✅ BCM43602: `brcmfmac` | ✅ `btusb` | none | ✅ `ahci` | ✅ `sbs` | 🔵 `applesmc` | none | none | ❔ it wakes; Wi-Fi used to get stuck (#14), fixed but not confirmed |
| `iMac16,1` | 🔵 BCM43602: `brcmfmac` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac16,2` | 🔵 BCM43602: `brcmfmac` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac17,1` | 🔵 BCM43602: `brcmfmac` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` or `nvme` | none | 🔵 `applesmc` | none | none | ❔ |

### 2016

MacBook Pro with Touch Bar and only USB-C ports.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| MacBook 12" | `MacBook9,1` | Core m3-6Y30, m5-6Y54… | 2/4 | 8 GB, soldered | Intel HD 515 | Yes | 🔧 Partly. Still to port: Bluetooth, sound, camera | Bluetooth: patch. Sound: port. Camera: port, and Apple's file |
| MacBook Pro 13" (no Touch Bar) | `MacBookPro13,1` | Core i5-6360U… | 2/4 | 8/16 GB, soldered | Intel Iris 540 | Yes | 🔧 Partly. Still to port: Bluetooth, sound, camera | Bluetooth: patch. Sound: port. Camera: port, and Apple's file |
| MacBook Pro 13" (Touch Bar) | `MacBookPro13,2` | Core i5-6267U… | 2/4 | 8/16 GB, soldered | Intel Iris 550 | Yes | 🔧 Partly. Still to port: Wi-Fi, sound, Touch Bar | Wi-Fi: calibration file to see 5 GHz networks. Sound: port and test. Touch Bar: port |
| MacBook Pro 15" (Touch Bar) | `MacBookPro13,3` | Core i7-6700HQ … 6920HQ | 4/8 | 16 GB, soldered | HD 530 + Radeon Pro 450–460 | Yes | 🔧 Partly. Still to port: Wi-Fi, sound, Touch Bar | Wi-Fi: calibration file to see 5 GHz networks. Sound: port. Touch Bar: port |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `MacBook9,1` | 🔵 `i915` | 🔵 `applespi` | 🔵 `applespi` | 🔧 `facetimehd` + Apple's file | 🔧 `macbook12-audio-driver` | 🔧 `macbook12-audio-driver` |
| `MacBookPro13,1` | 🔵 `i915` | 🔵 `applespi` | 🔵 `applespi` | 🔧 `facetimehd` + Apple's file | 🔧 `snd_hda_macbookpro` | 🔧 `snd_hda_macbookpro` |
| `MacBookPro13,2` | 🔵 `i915` | 🔵 `applespi` | 🔵 `applespi` | 🔵 `uvcvideo` | ❔ | 🔧 `snd_hda_macbookpro`, with one report of failure |
| `MacBookPro13,3` | 🔵 `i915` + `amdgpu`; only the AMD card is on after boot | 🔵 `applespi` | 🔵 `applespi` | 🔵 `uvcvideo` | 🔧 `snd_hda_macbookpro` | 🔧 `snd_hda_macbookpro` |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `MacBook9,1` | 🔵 BCM4350: `brcmfmac` | 🔧 `hci_uart`; the stock one fails at times, a patch exists | none | 🔵 `nvme` | 🔵 `sbs` | none | none | none | ❔ |
| `MacBookPro13,1` | 🔵 BCM4350: `brcmfmac` | 🔧 `hci_uart`; the stock one fails at times, a patch exists | none | 🔵 `nvme` | 🔵 `sbs` | 🔵 `applesmc` | none | none | 🔧 with a disk setting; waking can take a minute |
| `MacBookPro13,2` | 🔧 BCM43602: `brcmfmac` + calibration file | 🔵 `hci_uart` | none | 🔵 `nvme` | 🔵 `sbs` | 🔵 `applesmc` | 🔧 port | ❌ does not work | 🔧 with a disk setting; waking can take a minute |
| `MacBookPro13,3` | 🔧 BCM43602: `brcmfmac` + calibration file | 🔵 `hci_uart` | none | 🔵 `nvme` | 🔵 `sbs` | 🔵 `applesmc` | 🔧 port | ❌ does not work | 🔧 wakes only when it uses the Intel graphics |

### 2017

iMac Pro, the first Mac with a T2 chip.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| MacBook 12" | `MacBook10,1` | Core m3-7Y32, i5-7Y54… | 2/4 | 8/16 GB, soldered | Intel HD 615 | Yes | 🔧 Partly. Still to port: Bluetooth, sound, camera | Bluetooth: patch. Sound: port. Camera: port, and Apple's file |
| MacBook Pro 13" (no Touch Bar) | `MacBookPro14,1` | Core i5-7360U, i7-7660U | 2/4 | 8/16 GB, soldered | Intel Iris Plus 640 | Yes | 🔧 Partly. Still to port: Bluetooth, sound, camera | Bluetooth: patch. Sound: port. Camera: port, and Apple's file |
| MacBook Pro 13" (Touch Bar) | `MacBookPro14,2` | Core i5-7267U, i7-7567U | 2/4 | 8/16 GB, soldered | Intel Iris Plus 650 | Yes | 🔧 Partly. Still to port: Wi-Fi, sound, Touch Bar | Wi-Fi: calibration file to see 5 GHz networks. Sound: port and test. Touch Bar: port |
| MacBook Pro 15" (Touch Bar) | `MacBookPro14,3` | Core i7-7700HQ … 7920HQ | 4/8 | 16 GB, soldered | HD 630 + Radeon Pro 555/560 | Yes | 🔧 Partly. Still to port: Wi-Fi, sound, Touch Bar | Wi-Fi: calibration file to see 5 GHz networks. Sound: port. Touch Bar: port |
| iMac 21.5" | `iMac18,1` | Core i5-7360U | 2/4 | 8/32 GB | Intel Iris Plus 640 | Yes | 🔧 Partly. Still to port: sound | Sound: port |
| iMac 21.5" 4K | `iMac18,2` | Core i5-7400/7500, i7-7700 | 4/4–8 | 8/64 GB | Radeon Pro 555/560 | Yes | 🔧 Partly. Still to port: sound | Sound: port. 5K or 4K screen: test |
| iMac 27" 5K | `iMac18,3` | Core i5-7500…, i7-7700K | 4/4–8 | 8/64 GB | Radeon Pro 570–580 | Yes | 🔧 Partly. Still to port: sound | Sound: port. 5K or 4K screen: test |
| iMac Pro 27" 5K | `iMacPro1,1` | Xeon W-2140B … W-2191B | 8–18/16–36 | 32/256 GB | Radeon Pro Vega 56/64 | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce`. 5K or 4K screen: test |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `MacBook10,1` | 🔵 `i915` | 🔵 `applespi` | 🔵 `applespi` | 🔧 `facetimehd` + Apple's file | 🔧 `macbook12-audio-driver` | 🔧 `macbook12-audio-driver` |
| `MacBookPro14,1` | 🔵 `i915` | 🔵 `applespi` | 🔵 `applespi` | 🔧 `facetimehd` + Apple's file | ❌ does not work, says another project | 🔧 `snd_hda_macbookpro` |
| `MacBookPro14,2` | 🔵 `i915` | 🔵 `applespi` | 🔵 `applespi` | 🔵 `uvcvideo` | ❔ | 🔧 `snd_hda_macbookpro`; one report says it works, another that 2 of 4 speakers do |
| `MacBookPro14,3` | 🔵 `i915` + `amdgpu`; only the AMD card is on after boot | 🔵 `applespi` | 🔵 `applespi` | 🔵 `uvcvideo` | 🔧 `snd_hda_macbookpro` | 🔧 `snd_hda_macbookpro` |
| `iMac18,1` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | ❔ | 🔧 `snd_hda_macbookpro` |
| `iMac18,2` | 🔵 `amdgpu`; full picture, at a lower resolution | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | ❔ | 🔧 `snd_hda_macbookpro` |
| `iMac18,3` | 🔵 `amdgpu`; full picture, at a lower resolution | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | ❔ | 🔧 `snd_hda_macbookpro` |
| `iMacPro1,1` | 🔵 `amdgpu`; full picture, at a lower resolution | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `MacBook10,1` | 🔵 BCM4350: `brcmfmac` | 🔧 `hci_uart`; the stock one fails at times, a patch exists | none | 🔵 `nvme` | 🔵 `sbs` | none | none | none | ❔ |
| `MacBookPro14,1` | 🔵 BCM4350: `brcmfmac` | 🔧 `hci_uart`; the stock one fails at times, a patch exists | none | 🔵 `nvme` | 🔵 `sbs` | 🔵 `applesmc` | none | none | 🔧 with a disk setting; waking can take a minute |
| `MacBookPro14,2` | 🔧 BCM43602: `brcmfmac` + calibration file | 🔵 `hci_uart` | none | 🔵 `nvme` | 🔵 `sbs` | 🔵 `applesmc` | 🔧 port | ❌ does not work | 🔧 with a disk setting; waking can take a minute |
| `MacBookPro14,3` | 🔧 BCM43602: `brcmfmac` + calibration file | 🔵 `hci_uart` | none | 🔵 `nvme` | 🔵 `sbs` | 🔵 `applesmc` | 🔧 port | ❌ does not work | 🔧 wakes only when it uses the Intel graphics |
| `iMac18,1` | 🔵 BCM43602: `brcmfmac` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` or `nvme` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac18,2` | 🔵 BCM43602: `brcmfmac` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` or `nvme` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac18,3` | 🔵 BCM43602: `brcmfmac` | 🔵 `btusb` | 🔵 `tg3` | 🔵 `ahci` or `nvme` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMacPro1,1` | 🔧 BCM4364: `brcmfmac` + Apple's files | 🔵 `hci_uart` | 🔵 `atlantic` | 🔵 `nvme` | none | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | none | none | ❔ partly, depends on the model |

### 2018

MacBook Air with Retina screen and a new Mac mini, both with a T2 chip.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| MacBook Air Retina 13" | `MacBookAir8,1` | Core i5-8210Y | 2/4 | 8/16 GB, soldered | Intel UHD 617 | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce`. Touch ID: port |
| MacBook Pro 15" (2018, 2019) | `MacBookPro15,1` | Core i7-8750H … i9-9880H | 6–8/12–16 | 16/32 GB, soldered | UHD 630 + Radeon Pro 555X/560X | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce`. Touch ID: port. Touch Bar: port |
| MacBook Pro 13" (4 ports; 2018 and 2019) | `MacBookPro15,2` | Core i5-8259U … i7-8569U | 4/8 | 8/16 GB, soldered | Intel Iris Plus 655 | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce`. Touch ID: port. Touch Bar: port |
| Mac mini | `Macmini8,1` | Core i3-8100B … i7-8700B | 4–6/4–12 | 8/64 GB | Intel UHD 630 | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce` |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `MacBookAir8,1` | 🔵 `i915` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |
| `MacBookPro15,1` | 🔵 `i915` + `amdgpu` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |
| `MacBookPro15,2` | 🔵 `i915` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |
| `Macmini8,1` | 🔵 `i915` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔧 `t2bce` |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `MacBookAir8,1` | 🔧 BCM4355: `brcmfmac` + Apple's files | 🔵 `hci_uart` | none | 🔵 `nvme` | 🔵 `sbs` | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | none | 🔧 `t2-touchid`; only fingers already enrolled in macOS | ❔ partly, depends on the model |
| `MacBookPro15,1` | 🔧 BCM4364: `brcmfmac` + Apple's files | 🔵 `hci_uart` | none | 🔵 `nvme` | 🔵 `sbs` | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | 🔧 port | 🔧 `t2-touchid`; only fingers already enrolled in macOS | ❔ partly, depends on the model |
| `MacBookPro15,2` | 🔧 BCM4364: `brcmfmac` + Apple's files | 🔵 `hci_uart` | none | 🔵 `nvme` | 🔵 `sbs` | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | 🔧 port | 🔧 `t2-touchid`; only fingers already enrolled in macOS | ❔ partly, depends on the model |
| `Macmini8,1` | 🔧 BCM4364: `brcmfmac` + Apple's files | 🔵 `hci_uart` | 🔵 `tg3` | 🔵 `nvme` | none | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | none | none | ❔ partly, depends on the model |

### 2019

16" MacBook Pro and the modular Mac Pro.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| MacBook Air Retina 13" | `MacBookAir8,2` | Core i5-8210Y | 2/4 | 8/16 GB, soldered | Intel UHD 617 | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce`. Touch ID: port |
| MacBook Pro 15" (Vega) | `MacBookPro15,3` | Core i9-9880H… | 6–8/12–16 | 16/32 GB, soldered | UHD 630 + Radeon Pro Vega 16/20 | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce`. Touch ID: port. Touch Bar: port |
| MacBook Pro 13" (2 ports) | `MacBookPro15,4` | Core i5-8257U… | 4/8 | 8/16 GB, soldered | Intel Iris Plus 645 | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. Bluetooth: turn on `hci_bcm4377`, and Apple's files. T2 chip: port `t2bce`. Touch ID: port. Touch Bar: port |
| MacBook Pro 16" | `MacBookPro16,1` | Core i7-9750H … i9-9980HK | 6–8/12–16 | 16/64 GB, soldered | UHD 630 + Radeon Pro 5300M/5500M | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce`. Touch ID: port. Touch Bar: port |
| iMac 27" 5K | `iMac19,1` | Core i5-8500…, i9-9900K | 6–8/6–16 | 8/128 GB | Radeon Pro 570X–580X, Vega 48 | Yes | 🔧 Partly. Still to port: Wi-Fi, sound | Wi-Fi: Apple's files. Sound: port. 5K or 4K screen: test |
| iMac 21.5" 4K | `iMac19,2` | Core i3-8100, i5-8500… | 4–6/4–12 | 8/64 GB | Radeon Pro 555X/560X, Vega 20 | Yes | 🔧 Partly. Still to port: Wi-Fi, sound | Wi-Fi: Apple's files. Sound: port. 5K or 4K screen: test |
| Mac Pro (tower or rack) | `MacPro7,1` | Xeon W-3223 … W-3275M | 8–28/16–56 | 32/1536 GB | Radeon Pro 580X… | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce`. Bluetooth: port a patch |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `MacBookAir8,2` | 🔵 `i915` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |
| `MacBookPro15,3` | 🔵 `i915` + `amdgpu` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |
| `MacBookPro15,4` | 🔵 `i915` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |
| `MacBookPro16,1` | 🔵 `i915` + `amdgpu` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |
| `iMac19,1` | 🔵 `amdgpu`; full picture, at a lower resolution | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | ❔ | 🔧 `snd_hda_macbookpro` |
| `iMac19,2` | 🔵 `amdgpu`; full picture, at a lower resolution | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔵 `uvcvideo` | ❔ | 🔧 `snd_hda_macbookpro` |
| `MacPro7,1` | 🔵 by card: `radeon`, `amdgpu` or `nouveau` | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | none | none | 🔧 `t2bce` |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `MacBookAir8,2` | 🔧 BCM4355: `brcmfmac` + Apple's files | 🔵 `hci_uart` | none | 🔵 `nvme` | 🔵 `sbs` | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | none | 🔧 `t2-touchid`; only fingers already enrolled in macOS | ❔ partly, depends on the model |
| `MacBookPro15,3` | 🔧 BCM4364: `brcmfmac` + Apple's files | 🔵 `hci_uart` | none | 🔵 `nvme` | 🔵 `sbs` | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | 🔧 port | 🔧 `t2-touchid`; only fingers already enrolled in macOS | ❔ partly, depends on the model |
| `MacBookPro15,4` | 🔧 BCM4377: `brcmfmac` + Apple's files | 🔧 `hci_bcm4377` + Apple's files; it breaks up with 2.4 GHz Wi-Fi | none | 🔵 `nvme` | 🔵 `sbs` | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | 🔧 port | 🔧 `t2-touchid`; only fingers already enrolled in macOS | ❔ partly, depends on the model |
| `MacBookPro16,1` | 🔧 BCM4364: `brcmfmac` + Apple's files | 🔵 `hci_uart` | none | 🔵 `nvme` | 🔵 `sbs` | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | 🔧 port | 🔧 `t2-touchid`; only fingers already enrolled in macOS | ❔ partly, depends on the model |
| `iMac19,1` | 🔧 BCM4364: `brcmfmac` + Apple's files | 🔵 `hci_uart` | 🔵 `tg3` | 🔵 `ahci` or `nvme` | none | 🔵 `applesmc` | none | none | ❔ |
| `iMac19,2` | 🔧 BCM4364: `brcmfmac` + Apple's files | 🔵 `hci_uart` | 🔵 `tg3` | 🔵 `ahci` or `nvme` | none | 🔵 `applesmc` | none | none | ❔ |
| `MacPro7,1` | 🔧 BCM4364: `brcmfmac` + Apple's files | 🔧 `hci_uart`, with a patch | 🔵 `atlantic` | 🔵 `nvme` | none | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | none | none | ❔ partly, depends on the model |

### 2020

Last Macs with Intel.

**Would it work?**

| Machine | Model | Processor | Cores/threads | Memory (base/max) | Graphics | Reaches 4 CPUs and 4 GB? | Would it work with LordOS? | What is missing |
|---|---|---|---|---|---|---|---|---|
| MacBook Air Retina 13" | `MacBookAir9,1` | Core i3-1000NG4, i5-1030NG7… | 2–4/4–8 | 8/16 GB, soldered | Intel Iris Plus | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. Bluetooth: turn on `hci_bcm4377`, and Apple's files. T2 chip: port `t2bce`. Touch ID: port |
| MacBook Pro 13" (10th gen, 4 ports) | `MacBookPro16,2` | Core i5-1038NG7, i7-1068NG7 | 4/8 | 16/32 GB, soldered | Intel Iris Plus | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce`. Touch ID: port. Touch Bar: port |
| MacBook Pro 13" (8th gen, 2 ports) | `MacBookPro16,3` | Core i5-8257U… | 4/8 | 8/16 GB, soldered | Intel Iris Plus 645 | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. Bluetooth: turn on `hci_bcm4377`, and Apple's files. T2 chip: port `t2bce`. Touch ID: port. Touch Bar: port |
| MacBook Pro 16" (5600M) | `MacBookPro16,4` | Core i7-9750H … i9-9980HK | 6–8/12–16 | 16/64 GB, soldered | UHD 630 + Radeon Pro 5600M | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce`. Touch ID: port. Touch Bar: port |
| iMac 27" 5K | `iMac20,1` | Core i5-10500 … i9-10910 | 6–10/12–20 | 8/128 GB | Radeon Pro 5300/5500 XT | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce`. 5K or 4K screen: test |
| iMac 27" 5K (5700) | `iMac20,2` | Core i7-10700K, i9-10910 | 8–10/16–20 | 8/128 GB | Radeon Pro 5700/5700 XT | Yes | 🔧 Not fully yet: it depends on the T2 chip | Wi-Fi: Apple's files. T2 chip: port `t2bce`. 5K or 4K screen: test |

**What you use: screen, keyboard, trackpad, camera, microphone and sound**

| Model | Screen | Keyboard | Trackpad or mouse | Camera | Microphone | Sound |
|---|---|---|---|---|---|---|
| `MacBookAir9,1` | 🔵 `i915` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |
| `MacBookPro16,2` | 🔵 `i915` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |
| `MacBookPro16,3` | 🔵 `i915` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |
| `MacBookPro16,4` | 🔵 `i915` + `amdgpu` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |
| `iMac20,1` | 🔵 `amdgpu`; full picture, at a lower resolution | 🔵 external: `hid-apple` | 🔵 external mouse: `usbhid` | 🔧 `t2bce` | 🔧 `t2bce`; it records very quietly | 🔧 `t2bce` |
| `iMac20,2` | ❔ | ❔ | ❔ | ❔ | ❔ | ❔ |

**Connections and the rest**

| Model | Wi-Fi | Bluetooth | Network cable | Disk | Battery | Fans | Touch Bar | Touch ID | Suspend |
|---|---|---|---|---|---|---|---|---|---|
| `MacBookAir9,1` | 🔧 BCM4377: `brcmfmac` + Apple's files | 🔧 `hci_bcm4377` + Apple's files; it breaks up with 2.4 GHz Wi-Fi | none | 🔵 `nvme` | 🔵 `sbs` | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | none | 🔧 `t2-touchid`; only fingers already enrolled in macOS | ❔ partly, depends on the model |
| `MacBookPro16,2` | 🔧 BCM4364: `brcmfmac` + Apple's files | 🔵 `hci_uart` | none | 🔵 `nvme` | 🔵 `sbs` | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | 🔧 port | 🔧 `t2-touchid`; only fingers already enrolled in macOS | ❔ partly, depends on the model |
| `MacBookPro16,3` | 🔧 BCM4377: `brcmfmac` + Apple's files | 🔧 `hci_bcm4377` + Apple's files; it breaks up with 2.4 GHz Wi-Fi | none | 🔵 `nvme` | 🔵 `sbs` | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | 🔧 port | 🔧 `t2-touchid`; only fingers already enrolled in macOS | ❔ partly, depends on the model |
| `MacBookPro16,4` | 🔧 BCM4364: `brcmfmac` + Apple's files | 🔵 `hci_uart` | none | 🔵 `nvme` | 🔵 `sbs` | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | 🔧 port | 🔧 `t2-touchid`; only fingers already enrolled in macOS | ❔ partly, depends on the model |
| `iMac20,1` | 🔧 BCM4364: `brcmfmac` + Apple's files | 🔵 `hci_uart` | 🔵 `tg3` | 🔵 `nvme` | none | 🔧 work by themselves on some; to control them, patches and `t2fanrd` | none | none | ❔ partly, depends on the model |
| `iMac20,2` | ❔ | ❔ | ❔ | ❔ | none | ❔ | none | none | ❔ |

## Where the marks for each part come from

- **Battery.** In the public logs of every laptop family, the battery appears through `sbs`.
- **Disk.** The driver in use in the public reports: `ahci`, `ata_piix` or `nvme`.
- **Fans.** `applesmc` starts on Macs without a T2 chip. On T2 Macs the stock driver fails to start in the logs. The [t2linux guide](https://wiki.t2linux.org/guides/fan/) says fans work by themselves on some models.
- **T2 Bluetooth.** Only [the BCM4377 needs Apple's file](https://wiki.t2linux.org/state/). The BCM4364 and BCM4355 do not. The 2019 Mac Pro needs [a kernel patch](https://github.com/t2linux/linux-t2-patches).
- **Trackpad.** Looked up by USB id. Seven laptops from 2006 to 2009 use the older `appletouch`.
- **Serial Bluetooth.** On the 12" MacBooks the stock driver [works at times](https://github.com/leifliddy/macbook12-bluetooth-driver/issues/35). The patch may not be needed in the end.
- **`MacBookPro14,2` sound.** [One report](https://github.com/davidjo/snd_hda_macbookpro/issues/206) says it works, and [another](https://github.com/davidjo/snd_hda_macbookpro/issues/211) that only 2 of 4 speakers do.
- **Touch ID.** With a T2 chip, [only fingers enrolled in macOS work](https://wiki.t2linux.org/guides/touchid/). On the 2016 and 2017 models it [does not work](https://github.com/Dunedan/mbp-2016-linux#touch-id).
- **Microphone.** On T2 Macs it [records very quietly](https://wiki.t2linux.org/state/). With CS8409 sound it works on [`MacBookPro13,1`, `13,3` and `14,3`, but not on `14,1`](https://github.com/Dunedan/mbp-2016-linux#audio-input--output).
- **Suspend.** The 2016 and 2017 notes come from [mbp-2016-linux](https://github.com/Dunedan/mbp-2016-linux#suspend--hibernation), and the `MacBook8,1` note from [Omarchy](https://github.com/omacom/omarchy/pull/9735). LordOS reports do not check suspend.
- **`nouveau` errors.** Found in public logs of 11 models. The logs do not say whether the user saw a problem.
- **5K and 4K iMacs.** Linux shows a full picture [at a lower resolution](https://www.omgubuntu.co.uk/2026/11/linux-imac-tiled-display-support-coming).

## Groups: does a confirmed driver cover other models?

| Chip and driver | Models | Which | Confirmed on LordOS | Does it carry over? |
|---|---|---|---|---|
| BCM43602 rev 01, `brcmfmac` | 9 | `MacBookPro11,4`, `MacBookPro11,5`, `MacBookPro12,1`, `iMac16,1`, `iMac16,2`, `iMac17,1`, `iMac18,1`, `iMac18,2`, `iMac18,3` | ✅ `MacBookPro11,4` and `MacBookPro12,1` | Yes for the driver: same chip and revision. [One report](https://github.com/omacom/omarchy/issues/7672) says some boards see only 2.4 GHz without a calibration file |
| BCM43602 rev 02, `brcmfmac` | 4 | `MacBookPro13,2`, `MacBookPro13,3`, `MacBookPro14,2`, `MacBookPro14,3` | No | No. Same chip id, but these boards need a calibration file for 5 GHz |
| BCM43224, `brcmsmac` | 11 | `MacBook6,1`, `MacBook7,1`, `MacBookAir3,1`, `MacBookAir3,2`, `MacBookPro6,1`, `MacBookPro6,2`, `Macmini4,1`, `MacBookAir4,1`, `MacBookAir4,2`, `MacBookAir5,1`, `MacBookAir5,2` | ✅ `MacBookAir4,2` | Yes: same id and same driver, all in Debian |
| BCM4350, `brcmfmac` | 5 | `MacBook8,1`, `MacBook9,1`, `MacBookPro13,1`, `MacBook10,1`, `MacBookPro14,1` | No | `MacBookPro13,1` and `14,1` are reported working [outside LordOS](https://github.com/Dunedan/mbp-2016-linux) |
| BCM4331, `b43` or `wl` | 15 | `MacBookPro8,1`, `MacBookPro8,2`, `MacBookPro8,3`, `Macmini5,1`, `Macmini5,2`, `Macmini5,3`, `MacBookPro9,1`, `MacBookPro9,2`, `MacBookPro10,1`, `MacBookPro10,2`, `Macmini6,1`, `Macmini6,2`, `iMac13,1`, `iMac13,2`, `iMac13,3` | No model named | `b43` uses only 2.4 GHz on this chip |
| BCM4360, `wl` only | 14 | `MacBookAir6,1`, `MacBookAir6,2`, `MacBookPro11,1`, `MacBookPro11,2`, `MacBookPro11,3`, `iMac14,1`, `iMac14,2`, `iMac14,3`, `MacPro6,1`, `Macmini7,1`, `iMac14,4`, `iMac15,1`, `MacBookAir7,1`, `MacBookAir7,2` | No | `b43` in 6.12 refuses this radio. [b43-next](https://github.com/cyluss/b43-next) says it drives it, from kernel 6.18 |
| BCM4311, 4321, 4322, `b43` or `wl` | 25 | `iMac5,1`, `iMac5,2`, `iMac6,1`, `MacPro1,1`, `iMac7,1`, `MacBook3,1`, `MacPro2,1`, `MacBookAir1,1`, `MacBookAir2,1`, `MacBook4,1`, `MacBook5,1`, `MacBookPro4,1`, `MacBookPro5,1`, `iMac8,1`, `MacPro3,1`, `MacBook5,2`, `MacBookPro5,2`, `MacBookPro5,3`, `MacBookPro5,4`, `MacBookPro5,5`, `Macmini3,1`, `iMac9,1`, `MacPro4,1`, `MacBookPro7,1`, `MacPro5,1` | No | One Debian package covers the group |
| Atheros, `ath9k` or `ath5k` | 11 | `MacBook2,1`, `MacBookPro2,1`, `MacBookPro2,2`, `MacBookPro3,1`, `Macmini2,1`, `iMac10,1`, `iMac11,1`, `iMac11,2`, `iMac11,3`, `iMac12,1`, `iMac12,2` | No | Nothing to install |
| BCM4355, 4364, 4377 with Apple firmware | 18 | `iMacPro1,1`, `MacBookAir8,1`, `MacBookPro15,1`, `MacBookPro15,2`, `Macmini8,1`, `MacBookAir8,2`, `MacBookPro15,3`, `MacBookPro15,4`, `MacBookPro16,1`, `iMac19,1`, `iMac19,2`, `MacPro7,1`, `MacBookAir9,1`, `MacBookPro16,2`, `MacBookPro16,3`, `MacBookPro16,4`, `iMac20,1`, `iMac20,2` | No | Driver in Debian; firmware from each owner's macOS |
| Camera `14e4:1570`, `facetimehd` | 15 | `MacBookAir6,1`, `MacBookAir6,2`, `MacBookPro11,1`, `MacBookPro11,2`, `MacBookPro11,3`, `MacBook8,1`, `MacBookAir7,1`, `MacBookAir7,2`, `MacBookPro11,4`, `MacBookPro11,5`, `MacBookPro12,1`, `MacBook9,1`, `MacBookPro13,1`, `MacBook10,1`, `MacBookPro14,1` | ✅ `MacBookPro12,1`, installed by hand | Same device id. The 12" MacBooks need [other firmware](https://github.com/patjak/facetimehd/wiki) |
| Sound CS4206 or CS4208 | 56 | `MacBook6,1`, `MacBookPro5,3`, `MacBookPro5,4`, `MacBookPro5,5`, `iMac10,1`, `iMac11,1`, `MacBook7,1`, `MacBookAir3,1`, `MacBookAir3,2`, `MacBookPro6,1`, `MacBookPro6,2`, `MacBookPro7,1`, `Macmini4,1`, `iMac11,2`, `iMac11,3`, `MacBookAir4,1`, `MacBookAir4,2`, `MacBookPro8,1`, `MacBookPro8,2`, `MacBookPro8,3`, `Macmini5,1`, `Macmini5,2`, `Macmini5,3`, `iMac12,1`, `iMac12,2`, `MacBookAir5,1`, `MacBookAir5,2`, `MacBookPro9,1`, `MacBookPro9,2`, `MacBookPro10,1`, `MacBookPro10,2`, `Macmini6,1`, `Macmini6,2`, `iMac13,1`, `iMac13,2`, `iMac13,3`, `MacBookAir6,1`, `MacBookAir6,2`, `MacBookPro11,1`, `MacBookPro11,2`, `MacBookPro11,3`, `iMac14,1`, `iMac14,2`, `iMac14,3`, `MacPro6,1`, `Macmini7,1`, `iMac14,4`, `iMac15,1`, `MacBookAir7,1`, `MacBookAir7,2`, `MacBookPro11,4`, `MacBookPro11,5`, `MacBookPro12,1`, `iMac16,1`, `iMac16,2`, `iMac17,1` | Detected on the three Macs, nobody said how it sounds | Likely: Linux has a general setting for Apple boards |
| Sound CS8409 | 11 | `MacBookPro13,1`, `MacBookPro13,2`, `MacBookPro13,3`, `MacBookPro14,1`, `MacBookPro14,2`, `MacBookPro14,3`, `iMac18,1`, `iMac18,2`, `iMac18,3`, `iMac19,1`, `iMac19,2` | No | 6.12 has a driver, but it knows only Dell boards |
| T2 chip, `t2bce` | 16 | `iMacPro1,1`, `MacBookAir8,1`, `MacBookPro15,1`, `MacBookPro15,2`, `Macmini8,1`, `MacBookAir8,2`, `MacBookPro15,3`, `MacBookPro15,4`, `MacBookPro16,1`, `MacPro7,1`, `MacBookAir9,1`, `MacBookPro16,2`, `MacBookPro16,3`, `MacBookPro16,4`, `iMac20,1`, `iMac20,2` | No | Nothing confirmed so far applies |

Notes on single models:

- `iMac19,1` and `iMac19,2` have no T2 chip, but [still need Apple's Wi-Fi firmware](https://wiki.t2linux.org/guides/wifi-bluetooth/). In a public log their Bluetooth starts without a firmware file.
- `iMac18,3` can report [the wrong sound board id](https://github.com/davidjo/snd_hda_macbookpro/issues/232), and then it has no sound.
- `MacBook8,1` needs its own [speaker driver](https://github.com/thomas-shirley/macbook8.1-speaker-driver), a [Bluetooth fix](https://github.com/leifliddy/macbook12-bluetooth-driver/issues/18) and a [keyboard fix](https://github.com/omacom/omarchy/pull/9735). All three are reported working outside LordOS.

## What Debian 13 has and what is missing

| Piece | In Debian 13? |
|---|---|
| Intel, AMD and NVIDIA graphics | Yes |
| `brcmsmac`, `brcmfmac`, `ath9k`, `ath5k` | Yes; the Broadcom ones need `firmware-brcm80211`, already on our ISO |
| `wl` | [`broadcom-sta-dkms`](https://packages.debian.org/trixie/broadcom-sta-dkms), non-free |
| `b43` | The driver, yes. [`firmware-b43-installer`](https://packages.debian.org/trixie/firmware-b43-installer) downloads the firmware, so it needs Internet |
| `applespi` | Yes |
| `facetimehd`, CS8409 sound for Macs, `t2bce` | No |
| Touch Bar on T2 Macs | No. Linux has it from 6.15, but Debian's 7.3.8 kernel also leaves it off |
| `hci_bcm4377` | The code is there, but it is off in 6.12 and in 7.3.8 |
| 32-bit GRUB | [`grub-efi-ia32-bin`](https://packages.debian.org/trixie/grub-efi-ia32-bin) is in Debian, but not on our ISO |
| Fan control | [`mbpfan`](https://packages.debian.org/trixie/mbpfan) is in Debian. `lord-fand` does not touch laptop fans |

## Drivers we would port

Ordered by how many models need each one.

| What | Driver | Source | Models | Licence | Last change | Builds on 6.12 and 7.3.8? | Work | Who supplies Apple's file | Keeping it working |
|---|---|---|---|---|---|---|---|---|---|
| Apple Wi-Fi files | a tool that takes it from macOS | [t2linux](https://wiki.t2linux.org/guides/wifi-bluetooth/) | 18 | The tool is MIT. The files are Apple's: we cannot give them out | ❔ | nothing to compile | small | each owner, from their macOS | Little: it does not depend on the kernel |
| T2 chip: keyboard, trackpad, sound and camera | `t2bce` | [AdityaGarg8/t2bce](https://github.com/AdityaGarg8/t2bce), [t2linux/linux-t2-patches](https://github.com/t2linux/linux-t2-patches) | 16 | The code says GPL-2.0, but the repository has no licence file | 2026-10-22; patches, 2026-12-24 | ❔ 6.12 not checked. The patches follow 7.4 | large | nobody | A lot: test it with every kernel |
| Fan control with a T2 chip | `macsmc` patches + `t2fanrd` | [t2linux/linux-t2-patches](https://github.com/t2linux/linux-t2-patches), [t2linux](https://wiki.t2linux.org/guides/fan/) | 16 | `t2fanrd` is GPL-3.0; its original repository is archived | 2026-12-24 | ❔. The stock `applesmc` fails to start on these Macs | medium | nobody | Medium |
| FaceTime camera on PCIe | `facetimehd` | [patjak/facetimehd](https://github.com/patjak/facetimehd) | 15 | GPL-2.0. The firmware is Apple's | 2026-11-20 | 6.12: used by one person on LordOS (#21). [7.3.8: yes, since 0.7.2](https://github.com/patjak/facetimehd/issues/373) | small | downloaded from Apple with [patjak/facetimehd-firmware](https://github.com/patjak/facetimehd-firmware) | Medium: a new kernel sometimes breaks it |
| CS8409 sound | `snd_hda_macbookpro` | [davidjo/snd_hda_macbookpro](https://github.com/davidjo/snd_hda_macbookpro) | 11 | GPL-2.0 | 2026-11-14 | Debian 6.12: it builds, but [crashes at start](https://github.com/davidjo/snd_hda_macbookpro/issues/193); it must use Debian's source. [7.3.6: no](https://github.com/davidjo/snd_hda_macbookpro/issues/241) | medium | nobody | A lot: it copies parts of each kernel's sound driver |
| Touch ID with a T2 chip | `t2-touchid` | [t2linux](https://wiki.t2linux.org/guides/touchid/) | 11 | ❔ | ❔ | Offered for Ubuntu and Debian; not checked | medium | nobody: it uses fingers already enrolled in macOS | ❔ |
| Full 5K or 4K resolution on iMac | `amdgpu` patches | [OMG! Ubuntu](https://www.omgubuntu.co.uk/2026/11/linux-imac-tiled-display-support-coming) | 9 | GPL-2.0 | 2026-11 | Not in Linux. Better to wait: the picture is complete, at a lower resolution | large | nobody | A lot: it is the display driver |
| Touch Bar with a T2 chip (needs `t2bce`) | `hid-appletb-kbd`, `hid-appletb-bl`, `appletbdrm` | [Linux 6.15](https://github.com/torvalds/linux/blob/v6.15/drivers/hid/hid-appletb-kbd.c) | 8 | GPL-2.0 | kept in Linux | A backport from 6.15. Debian leaves it off even in its 7.3.8 | medium | nobody | Little if Debian turns it on; worth asking |
| Serial-port Bluetooth (12" and Pro without Touch Bar) | `macbook12-bluetooth-driver` | [leifliddy/macbook12-bluetooth-driver](https://github.com/leifliddy/macbook12-bluetooth-driver) | 4 | No licence file; it patches GPL kernel code | 2025-06-24 | Debian 6.12: [the installer fails](https://github.com/leifliddy/macbook12-bluetooth-driver/issues/33). 7.3: ❔ | small | nobody | Medium |
| 5 GHz Wi-Fi on the 2016 and 2017 Touch Bar Pros | `mbp143-wifi` | [dnlbtz/mbp143-wifi](https://github.com/dnlbtz/mbp143-wifi) | 4 | MIT. It reads the calibration from the chip itself, so it gives out no Apple files | 2026-12-26 | Made for Ubuntu and Arch, and only for the 14,3. On [13,2 and 13,3](https://github.com/Dunedan/mbp-2016-linux/issues/212) a hand-made file worked | medium | nobody | Medium |
| 2016 and 2017 Touch Bar | driver for the Touch Bar without T2 | [roadrunner2/macbook12-spi-driver](https://github.com/roadrunner2/macbook12-spi-driver/tree/touchbar-driver-hid-driver) | 4 | GPL-2.0 | 2024-05-10 | ❔; since Linux 5.9 it [needs changes](https://github.com/Dunedan/mbp-2016-linux#touch-bar) | medium | nobody | ❔ |
| Bluetooth BCM4377 | `hci_bcm4377` | [Linux 6.12](https://github.com/torvalds/linux/blob/v6.12/drivers/bluetooth/hci_bcm4377.c) | 3 | GPL-2.0 | kept in Linux | The code is already in 6.12 and 7.3.8; Debian leaves it off. Not built yet | small | each owner, from their macOS | Little; worth asking Debian to turn it on |
| Sound on the 2016 and 2017 12" MacBook | `macbook12-audio-driver` | [leifliddy/macbook12-audio-driver](https://github.com/leifliddy/macbook12-audio-driver) | 2 | No licence file; it patches GPL kernel code | 2026-12-28 | It says 5.0 or later, with Debian's kernel source installed. 7.3.8: ❔ | medium | nobody | A lot: it copies each kernel's sound driver |
| Bluetooth on the 2019 Mac Pro | a patch | [t2linux/linux-t2-patches](https://github.com/t2linux/linux-t2-patches) | 1 | ❔ | 2026-12-24 | ❔ | small | nobody | Little |
| Sound on the 2015 12" MacBook | `macbook8.1-speaker-driver` | [thomas-shirley/macbook8.1-speaker-driver](https://github.com/thomas-shirley/macbook8.1-speaker-driver) | 1 | [Unclear](https://github.com/thomas-shirley/macbook8.1-speaker-driver/issues/14): ask before giving it out | 2026-07-21 | 6.12: ❔. Tested by its author on 6.17 | medium | nobody | A lot: it changes three sound modules |
| Keyboard and Bluetooth on the 2015 12" MacBook | two settings, no new driver | [Bluetooth](https://github.com/leifliddy/macbook12-bluetooth-driver/issues/18), [keyboard](https://github.com/omacom/omarchy/pull/9735) | 1 | They are instructions; the change is made on each Mac | 2026 | Bluetooth seen on 6.11 and 7.0; 6.12: ❔ | small | nobody | Little |

Which models need each one:

| What | Models |
|---|---|
| Apple Wi-Fi files | `iMacPro1,1`, `MacBookAir8,1`, `MacBookPro15,1`, `MacBookPro15,2`, `Macmini8,1`, `MacBookAir8,2`, `MacBookPro15,3`, `MacBookPro15,4`, `MacBookPro16,1`, `iMac19,1`, `iMac19,2`, `MacPro7,1`, `MacBookAir9,1`, `MacBookPro16,2`, `MacBookPro16,3`, `MacBookPro16,4`, `iMac20,1`, `iMac20,2` |
| T2 chip: keyboard, trackpad, sound and camera | `iMacPro1,1`, `MacBookAir8,1`, `MacBookPro15,1`, `MacBookPro15,2`, `Macmini8,1`, `MacBookAir8,2`, `MacBookPro15,3`, `MacBookPro15,4`, `MacBookPro16,1`, `MacPro7,1`, `MacBookAir9,1`, `MacBookPro16,2`, `MacBookPro16,3`, `MacBookPro16,4`, `iMac20,1`, `iMac20,2` |
| Fan control with a T2 chip | `iMacPro1,1`, `MacBookAir8,1`, `MacBookPro15,1`, `MacBookPro15,2`, `Macmini8,1`, `MacBookAir8,2`, `MacBookPro15,3`, `MacBookPro15,4`, `MacBookPro16,1`, `MacPro7,1`, `MacBookAir9,1`, `MacBookPro16,2`, `MacBookPro16,3`, `MacBookPro16,4`, `iMac20,1`, `iMac20,2` |
| FaceTime camera on PCIe | `MacBookAir6,1`, `MacBookAir6,2`, `MacBookPro11,1`, `MacBookPro11,2`, `MacBookPro11,3`, `MacBook8,1`, `MacBookAir7,1`, `MacBookAir7,2`, `MacBookPro11,4`, `MacBookPro11,5`, `MacBookPro12,1`, `MacBook9,1`, `MacBookPro13,1`, `MacBook10,1`, `MacBookPro14,1` |
| CS8409 sound | `MacBookPro13,1`, `MacBookPro13,2`, `MacBookPro13,3`, `MacBookPro14,1`, `MacBookPro14,2`, `MacBookPro14,3`, `iMac18,1`, `iMac18,2`, `iMac18,3`, `iMac19,1`, `iMac19,2` |
| Touch ID with a T2 chip | `MacBookAir8,1`, `MacBookPro15,1`, `MacBookPro15,2`, `MacBookAir8,2`, `MacBookPro15,3`, `MacBookPro15,4`, `MacBookPro16,1`, `MacBookAir9,1`, `MacBookPro16,2`, `MacBookPro16,3`, `MacBookPro16,4` |
| Full 5K or 4K resolution on iMac | `iMac15,1`, `iMac17,1`, `iMac18,2`, `iMac18,3`, `iMacPro1,1`, `iMac19,1`, `iMac19,2`, `iMac20,1`, `iMac20,2` |
| Touch Bar with a T2 chip (needs `t2bce`) | `MacBookPro15,1`, `MacBookPro15,2`, `MacBookPro15,3`, `MacBookPro15,4`, `MacBookPro16,1`, `MacBookPro16,2`, `MacBookPro16,3`, `MacBookPro16,4` |
| Serial-port Bluetooth (12" and Pro without Touch Bar) | `MacBook9,1`, `MacBookPro13,1`, `MacBook10,1`, `MacBookPro14,1` |
| 5 GHz Wi-Fi on the 2016 and 2017 Touch Bar Pros | `MacBookPro13,2`, `MacBookPro13,3`, `MacBookPro14,2`, `MacBookPro14,3` |
| 2016 and 2017 Touch Bar | `MacBookPro13,2`, `MacBookPro13,3`, `MacBookPro14,2`, `MacBookPro14,3` |
| Bluetooth BCM4377 | `MacBookPro15,4`, `MacBookAir9,1`, `MacBookPro16,3` |
| Sound on the 2016 and 2017 12" MacBook | `MacBook9,1`, `MacBook10,1` |
| Bluetooth on the 2019 Mac Pro | `MacPro7,1` |
| Sound on the 2015 12" MacBook | `MacBook8,1` |
| Keyboard and Bluetooth on the 2015 12" MacBook | `MacBook8,1` |

54 more models need a Wi-Fi package that Debian already offers.

❔ in this table means nobody checked it. Nothing was built for this study.

## Order of work

1. **Wi-Fi during the install.** 54 models. Without Wi-Fi, a person cannot download the rest.
2. **Camera.** One driver, and two people already used it on LordOS (#21).
3. **5 GHz Wi-Fi on the 2016 and 2017 Touch Bar Pros.** Few models. A project for one of them already exists.
4. **CS8409 sound.** It must be built against Debian's own kernel source, or it crashes.
5. **`hci_bcm4377` and the Touch Bar.** First ask Debian to turn them on in its kernel.
6. **32-bit boot loader.** 11 models, most of them below 4 threads.
7. **T2 chip.** Many models and the most work. Start only with a real machine to test on.
8. **12" MacBooks.** Three models, each with its own fixes.

## Package design

| Package | What it holds | Form |
|---|---|---|
| `lordos-mac` | Reads the model id and says which packages it needs. Holds no driver | plain |
| Wi-Fi | Nothing of ours: picks `broadcom-sta-dkms` or `firmware-b43-installer` | Debian's |
| `lordos-mac-wifi-cal` | Calibration for BCM43602 rev 02, read from the chip | DKMS |
| `lordos-mac-camera` | `facetimehd` and the firmware download | DKMS |
| `lordos-mac-audio` | `snd_hda_macbookpro` | DKMS |
| `lordos-mac-macbook12` | Sound, Bluetooth and keyboard fixes for the 12" models | DKMS |
| `lordos-mac-t2` | `t2bce`, Touch Bar, Touch ID, fans, and help to take Apple's firmware | DKMS |

The names are provisional.

- **One package for all Macs is not safe.** `broadcom-sta-dkms` blocks `brcmsmac`, `bcma` and `b43`. It would take Wi-Fi away from the confirmed MacBook Air. Each model must get only its own pieces.
- **DKMS or ready-built.** DKMS follows each kernel update, but needs a compiler and the kernel headers. Ready-built modules work offline, but we must publish one for every Debian kernel. Suggestion: DKMS on installed systems, and a ready-built `wl` on the ISO for its exact kernel.
- **Secure Boot.** T2 Macs must be set to [No Security](https://wiki.t2linux.org/guides/preinstall/) before they start Linux. For other machines, LordOS already has the `dkms-mok-enroll` action.
- **Kernel updates.** A build that fails must leave the old kernel in the menu. Before each LordOS release, build every module on 6.12 and on the backports kernel. This finds build errors only; sound and camera need a real Mac.
- **On the ISO.** `broadcom-sta` could be added if its licence is accepted. The `b43` firmware cannot be shipped, so those models would use `wl`, a cable or a phone over USB.
- **Apple's files.** We cannot give them out. The camera firmware is [downloaded from Apple](https://github.com/patjak/facetimehd-firmware). The Wi-Fi firmware comes [from the owner's macOS](https://wiki.t2linux.org/guides/wifi-bluetooth/), so people should take it before erasing the disk.
- **Fans.** `mbpfan` could be offered for Macs without a T2 chip.

## Test plan

These machines cover most groups. Ask for a hardware report, plus: Wi-Fi on 2.4 and 5 GHz, speakers, microphone, camera picture, suspend and wake, brightness keys and fans.

| Machine | What it covers |
|---|---|
| Any MacBook Air from 2013 to 2017 | BCM4360 with `wl` (14 models) and the camera |
| `MacBookPro9,2` | BCM4331 (15 models) |
| `iMac12,1` or `iMac12,2` | Atheros, two graphics cards, first iMac |
| `iMac18,3` | CS8409 on iMac, 5K screen |
| `MacBookPro14,1` | CS8409, BCM4350, SPI keyboard, serial Bluetooth |
| `MacBookPro14,3` | BCM43602 rev 02, Touch Bar without T2 |
| `MacBookPro16,1` | T2, Apple firmware, two graphics cards |
| `MacBookAir9,1` | T2 and BCM4377 |

The three Macs already confirmed still need: speakers, microphone, suspend and fans.

## What needs the maintainer's approval

Under [AGENTS.md](../AGENTS.md), each of these is a new exception or a new dependency:

- Kernel modules that LordOS builds, publishes and maintains.
- `broadcom-sta` (non-free) on the ISO.
- New Store cards or root actions to install these packages.
- Reading a macOS or EFI partition as root to take firmware.
- Downloading Apple's camera firmware as root.
- `mbpfan`, `t2fanrd`, or any second root service that writes fans.
- `t2-touchid`: it handles sign-in, so it needs its own security review.
- A 32-bit boot loader on the ISO.
- Shipping code whose licence is not clear: `macbook8.1-speaker-driver`, and the projects without a licence file.

## Method

1. Models, years, processors and memory: Wikipedia's page for each Mac line. Processors and thread counts were compared with public boot logs.
2. Chip ids and drivers in use: `lspci`, `lsusb` and `dmesg` files from linuxhw, up to five per model.
3. Each id was looked up in Debian's `modules.alias`. A match on the `bcma` or `ssb` bus is not enough, so those chips were checked in the source of `b43` and `brcmsmac`.
4. Kernel options were read from the 6.12.122 and 7.3.8 configuration files.
5. LordOS results come only from what people wrote in GitHub issues.

To look up one id on Debian:

```sh
# PCI id 14e4:43ba, any kernel
grep -i 'pci:v000014E4d000043BA' /lib/modules/$(uname -r)/modules.alias
```

Firmware width is the weakest fact here. [EveryMac](https://everymac.com/mac-answers/snow-leopard-mac-os-x-faq/mac-os-x-snow-leopard-64-bit-macs-64-bit-efi-boot-in-64-bit-mode.html) calls its own list speculative.
It gives the 2007 Mac mini 64 bits, but [a person who ran that firmware](https://lists.freebsd.org/pipermail/freebsd-current/2018-September/071261.html) says it boots only 32-bit programs. The table follows that person.
For the 2007 Mac Pro the source is [Low End Mac](https://lowendmac.com/2014/modernizing-the-mac-pro-11-and-21/).

## Corrections to the starting list

- The 2012 Mac Pro is `MacPro5,1`, the same model as 2010.
- The 2013 and 2014 Retina MacBook Pro and MacBook Air share identifiers. So do the 2014 and 2015 5K iMacs, and the 2015 and 2017 13" MacBook Air.
- Added: `MacPro2,1` (2007), `MacBookAir2,1` (2008), `iMac13,3` (2013), `MacBookPro15,3` (2019) and `MacBookPro16,4` (2020).
- The 2020 13" MacBook Pro is two machines: `MacBookPro16,2` (10th generation) and `MacBookPro16,3` (8th generation).

## Other sources

- Wikipedia: [MacBook Pro](https://en.wikipedia.org/wiki/MacBook_Pro_(Intel-based)), [MacBook Air](https://en.wikipedia.org/wiki/MacBook_Air_(Intel-based)), [MacBook](https://en.wikipedia.org/wiki/MacBook_(2006%E2%80%932012)), [12-inch MacBook](https://en.wikipedia.org/wiki/12-inch_MacBook), [iMac](https://en.wikipedia.org/wiki/IMac_(Intel-based)), [iMac Pro](https://en.wikipedia.org/wiki/IMac_Pro), [Mac mini](https://en.wikipedia.org/wiki/Mac_Mini), [Mac Pro](https://en.wikipedia.org/wiki/Mac_Pro), [Xserve](https://en.wikipedia.org/wiki/Xserve)
- 2016 and 2017 MacBook Pro: [mbp-2016-linux](https://github.com/Dunedan/mbp-2016-linux), partly out of date
