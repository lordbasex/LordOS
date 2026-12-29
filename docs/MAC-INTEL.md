# LordOS on Intel Macs, 2006 to 2020: the technical detail

**Looking for whether your Mac is supported? Start with [MAC-SUPPORT.md](MAC-SUPPORT.md).** This page has the chips, the drivers and the known problems of each model.

**In development for 0.8.10.6; in no release yet. The latest release is 0.8.10.5-beta**, and it has none of the optional packages
or the 32-bit start described here.

**Nobody at LordOS has any of these Macs, and most of them haven't been tried by anybody.** This page says what *should* happen, from the
chips each model has and the drivers in Debian 13 and in our packages. We check it in virtual machines and with automatic tests; whether a driver works on a real Mac, only a report from
one can tell. A row changes only with a report, linked. If you have one of these Macs, [yours](#tell-us) is what is missing here.

| Of the 115 models with a 64-bit processor | |
|---|---|
| Tried by us on a real one | **0** |
| Reported by a user to work | **3**: `MacBookAir4,2`, `MacBookPro11,4`, `MacBookPro12,1` |
| Reported by a user not to start | **1**: `MacBookPro7,1` |
| Should work in whole or in part, or is planned; not tried | **111** |

The 6 models with a [32-bit processor](#macs-that-cant-run-lordos) can't run LordOS.

## Find your model

You need the identifier, such as `MacBookPro12,1`. In macOS: Apple menu → About This Mac → More Info (or System Report) → Model
Identifier. In LordOS or any Linux, in a terminal: `cat /sys/class/dmi/id/product_name`.

Don't publish the serial number that is on the same screen.

## How to read the tables

| In a cell | Means |
|---|---|
| a name, or "yes" | The driver is already in LordOS. **It should work with nothing more; not tried**, unless the last column says so |
| **pkg** | It needs one of the [optional packages](#the-optional-packages) |
| **by hand** | Something exists, but LordOS doesn't offer it: see [what needs doing by hand](#by-hand) |
| **no** | We know of no way that we can offer |
| **?** | We don't know |
| **later** | T2 chip: planned for after 0.8.10.6 |
| external | The Mac has no keyboard of its own; a USB one should work |
| none | The Mac doesn't have that part |

- **A driver that exists is no proof that it works.** "Reported by a user" means that a person ran LordOS on it and shared the result in a public
  issue. In #136 and #694 most results are LordOS's own check, which says "works" when a driver is in use; nobody wrote about how the sound is.
- **Sleep is unknown on every model.** The reports leave it unchecked. On `MacBookPro12,1` it woke up but the Wi-Fi stayed stuck (#14); that was
  corrected, and the correction wasn't confirmed.
- **"Left errors in public logs"** is about the free driver for GeForce cards, `nouveau`: the errors are in logs that owners published with other systems. We don't
  know if those people noticed anything.
- **The minimum is 4 threads and 4 GB of memory.** **84 of the 115** reach it, 16 of them with a T2 chip, and 31 don't: they say **below the minimum** under "Chip". LordOS may start on those, slowly
  and without support. Under "Chip" are the cores and threads of the processors sold in each model, all of the Mac's processors together. The memory of each one is in [MAC-SUPPORT.md](MAC-SUPPORT.md).

One more person reported that "everything" works on a MacBook Pro of 2012 (#2), without saying which of the four models it is, so none of them is marked.

## Summary by year

Each model is counted once, in the year it came out and in one column: the one that decides most.

| Year | Models | Nothing more needed | An optional package | Something by hand | 32-bit EFI | T2 chip |
|---|---|---|---|---|---|---|
| 2006 | 8 | — | — | — | 8 | — |
| 2007 | 5 | 1 | 2 | — | 2 | — |
| 2008 | 9 | 1 | 6 | 1 | 1 | — |
| 2009 | 12 | 4 | 8 | — | — | — |
| 2010 | 10 | 8 | 2 | — | — | — |
| 2011 | 10 | 4 | 6 | — | — | — |
| 2012 | 10 | 2 | 8 | — | — | — |
| 2013 | 10 | — | 10 | — | — | — |
| 2014 | 3 | — | 3 | — | — | — |
| 2015 | 9 | 3 | 6 | — | — | — |
| 2016 | 4 | — | 4 | — | — | — |
| 2017 | 8 | — | 7 | — | — | 1 |
| 2018 | 4 | — | — | — | — | 4 |
| 2019 | 7 | — | 2 | — | — | 5 |
| 2020 | 6 | — | — | — | — | 6 |
| **All** | **115** | **23** | **64** | **1** | **11** | **16** |

"Nothing more needed" means that no optional package is needed for what is in the tables. `Xserve2,1` is there by similarity with the other two: there is
no public report of it. Three laptops counted under "optional package" also have an old camera that needs something [by hand](#by-hand).

## Every model, by year

### 2006

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| iMac 17"/20"<br>`iMac5,1` | Core 2 Duo T7400; 2 cores, 2 threads; **below the minimum**; **32-bit EFI** | Radeon X1600 (`radeon`) | BCM4321 **by hand** | yes | iSight **by hand** | yes | external | — | Wi-Fi: LordOS offers no driver | No |
| iMac 17" (Intel graphics)<br>`iMac5,2` | Core 2 Duo T5600; 2 cores, 2 threads; **below the minimum**; **32-bit EFI** | Intel GMA 950 (`i915`) | BCM4311 **by hand** | yes | iSight **by hand** | **?** | external | — | Wi-Fi: LordOS offers no driver | No |
| iMac 24"<br>`iMac6,1` | Core 2 Duo T7400; 2 cores, 2 threads; **below the minimum**; **32-bit EFI** | GeForce 7300/7600 GT (`nouveau`) | BCM4321 **by hand** | yes | iSight **by hand** | yes | external | — | Wi-Fi: LordOS offers no driver | No |
| MacBook 13"<br>`MacBook2,1` | Core 2 Duo T5600–T7400; 2 cores, 2 threads; **below the minimum**; **32-bit EFI** | Intel GMA 950 (`i915`) | Atheros | yes | iSight **by hand** | yes | yes | — | — | No |
| MacBook Pro 17"<br>`MacBookPro2,1` | Core 2 Duo T7600; 2 cores, 2 threads; **below the minimum**; **32-bit EFI** | Radeon X1600 (`radeon`) | Atheros | yes | iSight **by hand** | yes | yes | — | — | No |
| MacBook Pro 15"<br>`MacBookPro2,2` | Core 2 Duo T7400–T7600; 2 cores, 2 threads; **below the minimum**; **32-bit EFI** | Radeon X1600 (`radeon`) | Atheros | yes | iSight **by hand** | yes | yes | — | — | No |
| Mac Pro<br>`MacPro1,1` | 2× Xeon 5130–5160; 4 cores, 4 threads; **32-bit EFI** | GeForce 7300 GT… (`radeon`, `amdgpu` or `nouveau`) | BCM4321 **by hand** | yes | none | optional part | external | — | Wi-Fi: LordOS offers no driver | No |
| Xserve<br>`Xserve1,1` | 2× Xeon 5100; 4 cores, 4 threads; **32-bit EFI** | Radeon X1300 (`radeon`) | none | none | none | none | external | — | — | No |

### 2007

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| iMac 20"/24" (aluminium)<br>`iMac7,1` | Core 2 Duo T7300–T7700; 2 cores, 2 threads; **below the minimum** | Radeon HD 2400/2600 (`radeon`) | BCM4321 **pkg** | yes | yes | yes | external | Broadcom Wi-Fi | — | No |
| MacBook 13"<br>`MacBook3,1` | Core 2 Duo T7300–T7500; 2 cores, 2 threads; **below the minimum** | Intel GMA X3100 (`i915`) | BCM4321 **pkg** | yes | iSight **by hand** | yes | yes | Broadcom Wi-Fi | — | No |
| MacBook Pro 15"/17"<br>`MacBookPro3,1` | Core 2 Duo T7500–T7800; 2 cores, 2 threads; **below the minimum** | GeForce 8600M GT (`nouveau`) | Atheros | yes | yes | yes | yes | — | — | No |
| Mac mini<br>`Macmini2,1` | Core 2 Duo T5600–T7200; 2 cores, 2 threads; **below the minimum**; **32-bit EFI** | Intel GMA 950 (`i915`) | Atheros | yes | none | yes | external | — | — | No |
| Mac Pro (8-core)<br>`MacPro2,1` | 2× Xeon X5365; 8 cores, 8 threads; **32-bit EFI** | GeForce 7300 GT… (`radeon`, `amdgpu` or `nouveau`) | BCM4321 **by hand** | yes | none | optional part | external | — | Wi-Fi: LordOS offers no driver | No |

### 2008

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| MacBook Air 13"<br>`MacBookAir1,1` | Core 2 Duo P7500–P7700; 2 cores, 2 threads; **below the minimum**; **32-bit EFI** | Intel GMA X3100 (`i915`) | BCM4321 **by hand** | yes | yes | yes | yes | — | Wi-Fi: LordOS offers no driver, and there is no network port | No |
| MacBook Air 13" (late 2008 and 2009)<br>`MacBookAir2,1` | Core 2 Duo SL9300–SL9600; 2 cores, 2 threads; **below the minimum** | GeForce 9400M (`nouveau`) | BCM4321 **by hand** | yes | yes | yes | yes | — | Wi-Fi: LordOS offers no driver, and there is no network port | No |
| MacBook 13" (white or black)<br>`MacBook4,1` | Core 2 Duo T8100–T8300; 2 cores, 2 threads; **below the minimum** | Intel GMA X3100 (`i915`) | BCM4321 **pkg** | yes | iSight **by hand** | yes | yes | Broadcom Wi-Fi | — | No |
| MacBook 13" (aluminium)<br>`MacBook5,1` | Core 2 Duo P7350–P8600; 2 cores, 2 threads; **below the minimum** | GeForce 9400M (`nouveau`) | BCM4322 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | — | No |
| MacBook Pro 15"/17"<br>`MacBookPro4,1` | Core 2 Duo T8300–T9500; 2 cores, 2 threads; **below the minimum** | GeForce 8600M GT (`nouveau`) | BCM4321 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | — | No |
| MacBook Pro 15" (unibody)<br>`MacBookPro5,1` | Core 2 Duo P8600–T9550; 2 cores, 2 threads; **below the minimum** | GeForce 9400M + 9600M GT (`nouveau`) | BCM4322 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | `nouveau` left errors in public logs | No |
| iMac 20"/24" / GeForce<br>`iMac8,1` | Core 2 Duo E8135–E8335; Core 2 Extreme; 2 cores, 2 threads; **below the minimum** | Radeon HD 2400/2600 or GeForce 8800 GS (`radeon` or `nouveau`) | BCM4321 **pkg** | yes | yes | yes | external | Broadcom Wi-Fi | — | No |
| Mac Pro<br>`MacPro3,1` | 1–2× Xeon E5462–X5482; 4 or 8 cores, 4 or 8 threads | Radeon HD 2600 XT… (`radeon`, `amdgpu` or `nouveau`) | BCM4322 **pkg** | yes | none | optional part | external | Broadcom Wi-Fi | — | No |
| Xserve<br>`Xserve2,1` | 1–2× Xeon 5400; 4 or 8 cores, 4 or 8 threads | Radeon X1300 **?** | none | none | none | none | external | — | no public report of this model anywhere | No |

### 2009

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| MacBook 13" (white)<br>`MacBook5,2` | Core 2 Duo P7350–P7450; 2 cores, 2 threads; **below the minimum** | GeForce 9400M (`nouveau`) | BCM4322 **pkg** | yes | iSight **by hand** | yes | yes | Broadcom Wi-Fi | `nouveau` left errors in public logs | No |
| MacBook 13" (unibody)<br>`MacBook6,1` | Core 2 Duo P7550; 2 cores, 2 threads; **below the minimum** | GeForce 9400M (`nouveau`) | BCM43224 | yes | yes | yes | yes | — | — | No |
| MacBook Pro 17"<br>`MacBookPro5,2` | Core 2 Duo T9550–T9900; 2 cores, 2 threads; **below the minimum** | GeForce 9400M + 9600M GT (`nouveau`) | BCM4322 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | — | No |
| MacBook Pro 15" (two GPUs)<br>`MacBookPro5,3` | Core 2 Duo P8800–T9900; 2 cores, 2 threads; **below the minimum** | GeForce 9400M + 9600M GT (`nouveau`) | BCM4322 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | `nouveau` left errors in public logs | No |
| MacBook Pro 15"<br>`MacBookPro5,4` | Core 2 Duo P8700; 2 cores, 2 threads; **below the minimum** | GeForce 9400M (`nouveau`) | BCM4322 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | — | No |
| MacBook Pro 13"<br>`MacBookPro5,5` | Core 2 Duo P7550–P8700; 2 cores, 2 threads; **below the minimum** | GeForce 9400M (`nouveau`) | BCM4322 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | `nouveau` left errors in public logs | No |
| Mac mini + Server<br>`Macmini3,1` | Core 2 Duo P7350–P8700; 2 cores, 2 threads; **below the minimum** | GeForce 9400M (`nouveau`) | BCM4321 **pkg** | yes | none | yes | external | Broadcom Wi-Fi | — | No |
| iMac 20"/24"<br>`iMac9,1` | Core 2 Duo E8135–E8435; 2 cores, 2 threads; **below the minimum** | GeForce 9400M / GT 120–130 (`nouveau`) | BCM4322 **pkg** | yes | yes | yes | external | Broadcom Wi-Fi | `nouveau` left errors in public logs | No |
| iMac 21.5"/27" / Radeon<br>`iMac10,1` | Core 2 Duo E7600…; 2 cores, 2 threads; **below the minimum** | GeForce 9400M or Radeon HD 4670 (`nouveau` or `radeon`) | Atheros | yes | yes | yes | external | — | `nouveau` left errors in public logs | No |
| iMac 27"<br>`iMac11,1` | Core i5-750 / i7-860; 4 cores, 4 or 8 threads | Radeon HD 4850 (`radeon`) | Atheros | yes | yes | yes | external | — | — | No |
| Mac Pro<br>`MacPro4,1` | 1–2× Xeon W3520–X5570; 4 or 8 cores, 8 or 16 threads | GeForce GT 120… (`radeon`, `amdgpu` or `nouveau`) | BCM4322 **pkg** | yes | none | yes | external | Broadcom Wi-Fi | — | No |
| Xserve<br>`Xserve3,1` | 1–2× Xeon 5500; 4 or 8 cores, 8 or 16 threads | GeForce GT 120 (`nouveau`) | none | none | none | none | external | — | — | No |

### 2010

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| MacBook 13"<br>`MacBook7,1` | Core 2 Duo P8600; 2 cores, 2 threads; **below the minimum** | GeForce 320M (`nouveau`) | BCM43224 | yes | yes | yes | yes | — | — | No |
| MacBook Air 11"<br>`MacBookAir3,1` | Core 2 Duo SU9400…; 2 cores, 2 threads; **below the minimum** | GeForce 320M (`nouveau`) | BCM43224 | yes | yes | yes | yes | — | — | No |
| MacBook Air 13"<br>`MacBookAir3,2` | Core 2 Duo SL9400–SL9600; 2 cores, 2 threads; **below the minimum** | GeForce 320M (`nouveau`) | BCM43224 | yes | yes | yes | yes | — | — | No |
| MacBook Pro 17"<br>`MacBookPro6,1` | Core i5-540M / i7-620M; 2 cores, 4 threads | Intel HD + GeForce GT 330M (`i915` + `nouveau`) | BCM43224 | yes | yes | yes | yes | — | `nouveau` left errors in public logs | No |
| MacBook Pro 15"<br>`MacBookPro6,2` | Core i5-520M / i7-620M; 2 cores, 4 threads | Intel HD + GeForce GT 330M (`i915` + `nouveau`) | BCM43224 | yes | yes | yes | yes | — | `nouveau` left errors in public logs | No |
| MacBook Pro 13"<br>`MacBookPro7,1` | Core 2 Duo P8600–P8800; 2 cores, 2 threads; **below the minimum** | GeForce 320M (`nouveau`) | BCM4322 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | `nouveau` left errors in public logs | Reported by a user: **the stick froze it** at the start (#383) |
| Mac mini + Server<br>`Macmini4,1` | Core 2 Duo P8600–P8800; 2 cores, 2 threads; **below the minimum** | GeForce 320M (`nouveau`) | BCM43224 | yes | none | yes | external | — | `nouveau` left errors in public logs | No |
| iMac 21.5"<br>`iMac11,2` | Core i3-540/550, i5-680; 2 cores, 4 threads | Radeon HD 4670/5670 (`radeon`) | Atheros | yes | yes | yes | external | — | — | No |
| iMac 27"<br>`iMac11,3` | Core i3-550, i5-760, i7-870; 2 or 4 cores, 4 or 8 threads | Radeon HD 5670/5750 (`radeon`) | Atheros | yes | yes | yes | external | — | — | No |
| Mac Pro (2010, 2012)<br>`MacPro5,1` | 1–2× Xeon W3530–X5675; 4 to 12 cores, 8 to 24 threads | Radeon HD 5770/5870… (`radeon`, `amdgpu` or `nouveau`) | BCM4322 **pkg** | yes | none | yes | external | Broadcom Wi-Fi | — | No |

### 2011

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| MacBook Air 11"<br>`MacBookAir4,1` | Core i5-2467M; 2 cores, 4 threads | Intel HD 3000 (`i915`) | BCM43224 | yes | yes | yes | yes | — | — | No |
| MacBook Air 13"<br>`MacBookAir4,2` | Core i5-2557M; 2 cores, 4 threads | Intel HD 3000 (`i915`) | BCM43224 | yes | yes | yes | yes | — | — | Reported by a user: works, with kernel 7.3.8 (#694) |
| MacBook Pro 13"<br>`MacBookPro8,1` | Core i5-2415M … i7-2640M; 2 cores, 4 threads | Intel HD 3000 (`i915`) | BCM4331 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | — | No |
| MacBook Pro 15"<br>`MacBookPro8,2` | Core i7-2635QM … 2760QM; 4 cores, 8 threads | HD 3000 + Radeon HD 6490M–6770M (`i915` + `radeon`) | BCM4331 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | — | No |
| MacBook Pro 17"<br>`MacBookPro8,3` | Core i7-2720QM … 2860QM; 4 cores, 8 threads | HD 3000 + Radeon HD 6750M–6770M (`i915` + `radeon`) | BCM4331 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | — | No |
| Mac mini<br>`Macmini5,1` | Core i5-2415M; 2 cores, 4 threads | Intel HD 3000 (`i915`) | BCM4331 **pkg** | yes | none | yes | external | Broadcom Wi-Fi | — | No |
| Mac mini (Radeon)<br>`Macmini5,2` | Core i5-2520M; 2 cores, 4 threads | HD 3000 + Radeon HD 6630M (`i915` + `radeon`) | BCM4331 **pkg** | yes | none | yes | external | Broadcom Wi-Fi | — | No |
| Mac mini Server<br>`Macmini5,3` | Core i7-2635QM; 4 cores, 8 threads | Intel HD 3000 (`i915`) | BCM4331 **pkg** | yes | none | yes | external | Broadcom Wi-Fi | — | No |
| iMac 21.5"<br>`iMac12,1` | Core i3-2100, i5-2400S…; 2 or 4 cores, 4 or 8 threads | HD 3000/2000 + Radeon HD 6750M… (`i915` + `radeon`) | Atheros | yes | yes | yes | external | — | — | No |
| iMac 27"<br>`iMac12,2` | Core i5-2500S/2400, i7-2600; 4 cores, 4 or 8 threads | HD 3000/2000 + Radeon HD 6770M/6970M (`i915` + `radeon`) | Atheros | yes | yes | yes | external | — | — | No |

### 2012

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| MacBook Air 11"<br>`MacBookAir5,1` | Core i5-3317U, i7-3667U; 2 cores, 4 threads | Intel HD 4000 (`i915`) | BCM43224 | yes | yes | yes | yes | — | — | No |
| MacBook Air 13"<br>`MacBookAir5,2` | Core i5-3427U, i7-3667U; 2 cores, 4 threads | Intel HD 4000 (`i915`) | BCM43224 | yes | yes | yes | yes | — | — | No |
| MacBook Pro 15"<br>`MacBookPro9,1` | Core i7-3615QM … 3820QM; 4 cores, 8 threads | HD 4000 + GeForce GT 650M (`i915` + `nouveau`) | BCM4331 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | `nouveau` left errors in public logs | No |
| MacBook Pro 13"<br>`MacBookPro9,2` | Core i5-3210M, i7-3520M; 2 cores, 4 threads | Intel HD 4000 (`i915`) | BCM4331 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | — | No |
| MacBook Pro Retina 15"<br>`MacBookPro10,1` | Core i7-3615QM … 3840QM; 4 cores, 8 threads | HD 4000 + GeForce GT 650M (`i915` + `nouveau`) | BCM4331 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | — | No |
| MacBook Pro Retina 13"<br>`MacBookPro10,2` | Core i5-3210M … i7-3540M; 2 cores, 4 threads | Intel HD 4000 (`i915`) | BCM4331 **pkg** | yes | yes | yes | yes | Broadcom Wi-Fi | — | No |
| Mac mini<br>`Macmini6,1` | Core i5-3210M; 2 cores, 4 threads | Intel HD 4000 (`i915`) | BCM4331 **pkg** | yes | none | yes | external | Broadcom Wi-Fi | — | No |
| Mac mini + Server<br>`Macmini6,2` | Core i7-3615QM/3720QM; 4 cores, 8 threads | Intel HD 4000 (`i915`) | BCM4331 **pkg** | yes | none | yes | external | Broadcom Wi-Fi | — | No |
| iMac 21.5"<br>`iMac13,1` | Core i5-3330S…; 4 cores, 4 or 8 threads | GeForce GT 640M/650M (`nouveau`) | BCM4331 **pkg** | yes | yes | yes | external | Broadcom Wi-Fi | — | No |
| iMac 27"<br>`iMac13,2` | Core i5-3470S, i7-3770; 4 cores, 4 or 8 threads | GeForce GTX 660M–680MX (`nouveau`) | BCM4331 **pkg** | yes | yes | yes | external | Broadcom Wi-Fi | — | No |

### 2013

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| iMac 21.5" (education)<br>`iMac13,3` | Core i3-3225; 2 cores, 4 threads | Intel HD 4000 (`i915`) | BCM4331 **pkg** | yes | yes | yes | external | Broadcom Wi-Fi | — | No |
| MacBook Air 11" (2013, 2014)<br>`MacBookAir6,1` | Core i5-4250U/4260U…; 2 cores, 4 threads | Intel HD 5000 (`i915`) | BCM4360 **pkg** | yes | FaceTime HD **pkg** | yes | yes | Broadcom Wi-Fi; camera, and Apple's file | — | No |
| MacBook Air 13" (2013, 2014)<br>`MacBookAir6,2` | Core i5-4250U/4260U…; 2 cores, 4 threads | Intel HD 5000 (`i915`) | BCM4360 **pkg** | yes | FaceTime HD **pkg** | yes | yes | Broadcom Wi-Fi; camera, and Apple's file | — | No |
| MacBook Pro Retina 13" (2013, 2014)<br>`MacBookPro11,1` | Core i5-4258U/4278U…; 2 cores, 4 threads | Intel Iris 5100 (`i915`) | BCM4360 **pkg** | yes | FaceTime HD **pkg** | yes | yes | Broadcom Wi-Fi; camera, and Apple's file | — | No |
| MacBook Pro Retina 15" (2013, 2014)<br>`MacBookPro11,2` | Core i7-4750HQ/4770HQ; 4 cores, 8 threads | Intel Iris Pro 5200 (`i915`) | BCM4360 **pkg** | yes | FaceTime HD **pkg** | yes | yes | Broadcom Wi-Fi; camera, and Apple's file | — | No |
| MacBook Pro Retina 15" (two GPUs)<br>`MacBookPro11,3` | Core i7-4850HQ/4870HQ; 4 cores, 8 threads | Iris Pro + GeForce GT 750M (`i915` + `nouveau`) | BCM4360 **pkg** | yes | FaceTime HD **pkg** | yes | yes | Broadcom Wi-Fi; camera, and Apple's file | — | No |
| iMac 21.5"<br>`iMac14,1` | Core i5-4570R; 4 cores, 4 threads | Intel Iris Pro 5200 (`i915`) | BCM4360 **pkg** | yes | yes | yes | external | Broadcom Wi-Fi | — | No |
| iMac 27"<br>`iMac14,2` | Core i5-4570/4670, i7-4771; 4 cores, 4 or 8 threads | GeForce GT 755M–GTX 780M (`nouveau`) | BCM4360 **pkg** | yes | yes | yes | external | Broadcom Wi-Fi | — | No |
| iMac 21.5" (GeForce)<br>`iMac14,3` | Core i5-4570S, i7-4770S; 4 cores, 4 or 8 threads | GeForce GT 750M (`nouveau`) | BCM4360 **pkg** | yes | yes | yes | external | Broadcom Wi-Fi | — | No |
| Mac Pro (cylinder)<br>`MacPro6,1` | Xeon E5-1620 v2 … E5-2697 v2; 4 to 12 cores, 8 to 24 threads | 2× FirePro D300/D500/D700 (`radeon`) | BCM4360 **pkg** | yes | none | yes | external | Broadcom Wi-Fi | — | No |

### 2014

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| Mac mini<br>`Macmini7,1` | Core i5-4260U … i7-4578U; 2 cores, 4 threads | Intel HD 5000 / Iris 5100 (`i915`) | BCM4360 **pkg** | yes | none | yes | external | Broadcom Wi-Fi | — | No |
| iMac 21.5"<br>`iMac14,4` | Core i5-4260U; 2 cores, 4 threads | Intel HD 5000 (`i915`) | BCM4360 **pkg** | yes | yes | yes | external | Broadcom Wi-Fi | — | No |
| iMac 27" 5K (2014, 2015)<br>`iMac15,1` | Core i5-4590/4690, i7-4790K; 4 cores, 4 or 8 threads | Radeon R9 M290X/M295X (`radeon` or `amdgpu`) | BCM4360 **pkg** | yes | yes | yes | external | Broadcom Wi-Fi | full picture, but not at 5K or 4K | No |

### 2015

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| MacBook 12"<br>`MacBook8,1` | Core M-5Y31 … 5Y71; 2 cores, 4 threads | Intel HD 5300 (`i915`) | BCM4350 | CS4208 **pkg** | FaceTime HD **pkg** | **no** | **?** | sound, 12-inch; camera, and Apple's file | Bluetooth; keyboard and trackpad: reported to need a change that LordOS does not make | No |
| MacBook Air 11"<br>`MacBookAir7,1` | Core i5-5250U, i7-5650U; 2 cores, 4 threads | Intel HD 6000 (`i915`) | BCM4360 **pkg** | yes | FaceTime HD **pkg** | yes | yes | Broadcom Wi-Fi; camera, and Apple's file | — | No |
| MacBook Air 13" (2015, 2017)<br>`MacBookAir7,2` | Core i5-5250U/5350U…; 2 cores, 4 threads | Intel HD 6000 (`i915`) | BCM4360 **pkg** | yes | FaceTime HD **pkg** | yes | yes | Broadcom Wi-Fi; camera, and Apple's file | — | No |
| MacBook Pro Retina 15"<br>`MacBookPro11,4` | Core i7-4770HQ; 4 cores, 8 threads | Intel Iris Pro 5200 (`i915`) | BCM43602 | yes | FaceTime HD **pkg** | yes | yes | camera, and Apple's file | — | Reported by a user: works (#136) |
| MacBook Pro Retina 15" (Radeon)<br>`MacBookPro11,5` | Core i7-4870HQ/4980HQ; 4 cores, 8 threads | Iris Pro + Radeon R9 M370X (`i915` + `radeon`) | BCM43602 | yes | FaceTime HD **pkg** | yes | yes | camera, and Apple's file | — | No |
| MacBook Pro Retina 13"<br>`MacBookPro12,1` | Core i5-5257U…; 2 cores, 4 threads | Intel Iris 6100 (`i915`) | BCM43602 | yes | FaceTime HD **pkg** | yes | yes | camera, and Apple's file | — | Reported by two users: works (#155, #21) |
| iMac 21.5"<br>`iMac16,1` | Core i5-5250U; 2 cores, 4 threads | Intel HD 6000 (`i915`) | BCM43602 | yes | yes | yes | external | — | — | No |
| iMac 21.5" 4K<br>`iMac16,2` | Core i5-5575R/5675R…; 4 cores, 4 or 8 threads | Intel Iris Pro 6200 (`i915`) | BCM43602 | yes | yes | yes | external | — | — | No |
| iMac 27" 5K<br>`iMac17,1` | Core i5-6500/6600, i7-6700K; 4 cores, 4 or 8 threads | Radeon R9 M380–M395X (`radeon` or `amdgpu`) | BCM43602 | yes | yes | yes | external | — | full picture, but not at 5K or 4K | No |

### 2016

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| MacBook 12"<br>`MacBook9,1` | Core m3-6Y30, m5-6Y54…; 2 cores, 4 threads | Intel HD 515 (`i915`) | BCM4350 | CS4208 **pkg** | FaceTime HD **pkg** | **pkg** | yes | sound, 12-inch; camera, and Apple's file; Bluetooth | speakers stay off | No |
| MacBook Pro 13" (no Touch Bar)<br>`MacBookPro13,1` | Core i5-6360U…; 2 cores, 4 threads | Intel Iris 540 (`i915`) | BCM4350 | CS8409 **pkg** | FaceTime HD **pkg** | **pkg** | yes | sound; camera, and Apple's file; Bluetooth | — | No |
| MacBook Pro 13" (Touch Bar)<br>`MacBookPro13,2` | Core i5-6267U…; 2 cores, 4 threads; **T1** | Intel Iris 550 (`i915`) | BCM43602 | CS8409 **pkg** | yes, while Apple's EFI files are there | yes | yes | sound; Touch Bar | 5 GHz Wi-Fi: not possible for us; sound: one report of failure outside LordOS; Touch ID | No |
| MacBook Pro 15" (Touch Bar)<br>`MacBookPro13,3` | Core i7-6700HQ … 6920HQ; 4 cores, 8 threads; **T1** | HD 530 + Radeon Pro 450–460 (`i915` + `amdgpu`) | BCM43602 | CS8409 **pkg** | yes, while Apple's EFI files are there | yes | yes | sound; Touch Bar | 5 GHz Wi-Fi: not possible for us; Touch ID | No |

### 2017

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| MacBook 12"<br>`MacBook10,1` | Core m3-7Y32, i5-7Y54…; 2 cores, 4 threads | Intel HD 615 (`i915`) | BCM4350 | CS4208 **pkg** | FaceTime HD **pkg** | **pkg** | yes | sound, 12-inch; camera, and Apple's file; Bluetooth | speakers stay off | No |
| MacBook Pro 13" (no Touch Bar)<br>`MacBookPro14,1` | Core i5-7360U, i7-7660U; 2 cores, 4 threads | Intel Iris Plus 640 (`i915`) | BCM4350 | CS8409 **pkg** | FaceTime HD **pkg** | **pkg** | yes | sound; camera, and Apple's file; Bluetooth | microphone: reported not to work | No |
| MacBook Pro 13" (Touch Bar)<br>`MacBookPro14,2` | Core i5-7267U, i7-7567U; 2 cores, 4 threads; **T1** | Intel Iris Plus 650 (`i915`) | BCM43602 | CS8409 **pkg** | yes, while Apple's EFI files are there | yes | yes | sound; Touch Bar | 5 GHz Wi-Fi: not possible for us; sound: reports outside LordOS disagree (all speakers, or 2 of 4); Touch ID | No |
| MacBook Pro 15" (Touch Bar)<br>`MacBookPro14,3` | Core i7-7700HQ … 7920HQ; 4 cores, 8 threads; **T1** | HD 630 + Radeon Pro 555/560 (`i915` + `amdgpu`) | BCM43602 | CS8409 **pkg** | yes, while Apple's EFI files are there | yes | yes | sound; Touch Bar | 5 GHz Wi-Fi: not possible for us; Touch ID | No |
| iMac 21.5"<br>`iMac18,1` | Core i5-7360U; 2 cores, 4 threads | Intel Iris Plus 640 (`i915`) | BCM43602 | CS8409 **pkg** | yes | yes | external | sound | — | No |
| iMac 21.5" 4K<br>`iMac18,2` | Core i5-7400/7500, i7-7700; 4 cores, 4 or 8 threads | Radeon Pro 555/560 (`amdgpu`) | BCM43602 | CS8409 **pkg** | yes | yes | external | sound | full picture, but not at 5K or 4K | No |
| iMac 27" 5K<br>`iMac18,3` | Core i5-7500…, i7-7700K; 4 cores, 4 or 8 threads | Radeon Pro 570–580 (`amdgpu`) | BCM43602 | CS8409 **pkg** | yes | yes | external | sound | full picture, but not at 5K or 4K; some units get no sound | No |
| iMac Pro 27" 5K<br>`iMacPro1,1` | Xeon W-2140B … W-2191B; 8 to 18 cores, 16 to 36 threads; **T2** | Radeon Pro Vega 56/64 (`amdgpu`) | BCM4364 **later** | **later** | **later** | **later** | external | — | not supported yet (T2 chip); full picture, but not at 5K or 4K | No |

### 2018

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| MacBook Air Retina 13"<br>`MacBookAir8,1` | Core i5-8210Y; 2 cores, 4 threads; **T2** | Intel UHD 617 (`i915`) | BCM4355 **later** | **later** | **later** | **later** | **later** | — | not supported yet (T2 chip) | No |
| MacBook Pro 15" (2018, 2019)<br>`MacBookPro15,1` | Core i7-8750H … i9-9880H; 6 or 8 cores, 12 or 16 threads; **T2** | UHD 630 + Radeon Pro 555X/560X (`i915` + `amdgpu`) | BCM4364 **later** | **later** | **later** | **later** | **later** | — | not supported yet (T2 chip) | No |
| MacBook Pro 13" (4 ports; 2018 and 2019)<br>`MacBookPro15,2` | Core i5-8259U … i7-8569U; 4 cores, 8 threads; **T2** | Intel Iris Plus 655 (`i915`) | BCM4364 **later** | **later** | **later** | **later** | **later** | — | not supported yet (T2 chip) | No |
| Mac mini<br>`Macmini8,1` | Core i3-8100B … i7-8700B; 4 or 6 cores, 4 to 12 threads; **T2** | Intel UHD 630 (`i915`) | BCM4364 **later** | **later** | none | **later** | external | — | not supported yet (T2 chip) | No |

### 2019

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| MacBook Air Retina 13"<br>`MacBookAir8,2` | Core i5-8210Y; 2 cores, 4 threads; **T2** | Intel UHD 617 (`i915`) | BCM4355 **later** | **later** | **later** | **later** | **later** | — | not supported yet (T2 chip) | No |
| MacBook Pro 15" (Vega)<br>`MacBookPro15,3` | Core i9-9880H…; 6 or 8 cores, 12 or 16 threads; **T2** | UHD 630 + Radeon Pro Vega 16/20 (`i915` + `amdgpu`) | BCM4364 **later** | **later** | **later** | **later** | **later** | — | not supported yet (T2 chip) | No |
| MacBook Pro 13" (2 ports)<br>`MacBookPro15,4` | Core i5-8257U…; 4 cores, 8 threads; **T2** | Intel Iris Plus 645 (`i915`) | BCM4377 **later** | **later** | **later** | **later** | **later** | — | not supported yet (T2 chip) | No |
| MacBook Pro 16"<br>`MacBookPro16,1` | Core i7-9750H … i9-9980HK; 6 or 8 cores, 12 or 16 threads; **T2** | UHD 630 + Radeon Pro 5300M/5500M (`i915` + `amdgpu`) | BCM4364 **later** | **later** | **later** | **later** | **later** | — | not supported yet (T2 chip) | No |
| iMac 27" 5K<br>`iMac19,1` | Core i5-8500…, i9-9900K; 6 or 8 cores, 6 or 16 threads | Radeon Pro 570X–580X, Vega 48 (`amdgpu`) | BCM4364 **by hand** | CS8409 **pkg** | yes | yes | external | sound | full picture, but not at 5K or 4K; Wi-Fi needs files from the Mac's own macOS | No |
| iMac 21.5" 4K<br>`iMac19,2` | Core i3-8100, i5-8500…; 4 or 6 cores, 4 to 12 threads | Radeon Pro 555X/560X, Vega 20 (`amdgpu`) | BCM4364 **by hand** | CS8409 **pkg** | yes | yes | external | sound | full picture, but not at 5K or 4K; Wi-Fi needs files from the Mac's own macOS | No |
| Mac Pro (tower or rack)<br>`MacPro7,1` | Xeon W-3223 … W-3275M; 8 to 28 cores, 16 to 56 threads; **T2** | Radeon Pro 580X… (`radeon`, `amdgpu` or `nouveau`) | BCM4364 **later** | **later** | none | **later** | external | — | not supported yet (T2 chip) | No |

### 2020

| Mac | Chip | Graphics (driver) | Wi-Fi | Sound | Camera | Bluetooth | Keyboard, trackpad | Optional packages | Doesn't work, or a known doubt | Tried with LordOS? |
|---|---|---|---|---|---|---|---|---|---|---|
| MacBook Air Retina 13"<br>`MacBookAir9,1` | Core i3-1000NG4, i5-1030NG7…; 2 or 4 cores, 4 or 8 threads; **T2** | Intel Iris Plus (`i915`) | BCM4377 **later** | **later** | **later** | **later** | **later** | — | not supported yet (T2 chip) | No |
| MacBook Pro 13" (10th gen, 4 ports)<br>`MacBookPro16,2` | Core i5-1038NG7, i7-1068NG7; 4 cores, 8 threads; **T2** | Intel Iris Plus (`i915`) | BCM4364 **later** | **later** | **later** | **later** | **later** | — | not supported yet (T2 chip) | No |
| MacBook Pro 13" (8th gen, 2 ports)<br>`MacBookPro16,3` | Core i5-8257U…; 4 cores, 8 threads; **T2** | Intel Iris Plus 645 (`i915`) | BCM4377 **later** | **later** | **later** | **later** | **later** | — | not supported yet (T2 chip) | No |
| MacBook Pro 16" (5600M)<br>`MacBookPro16,4` | Core i7-9750H … i9-9980HK; 6 or 8 cores, 12 or 16 threads; **T2** | UHD 630 + Radeon Pro 5600M (`i915` + `amdgpu`) | BCM4364 **later** | **later** | **later** | **later** | **later** | — | not supported yet (T2 chip) | No |
| iMac 27" 5K<br>`iMac20,1` | Core i5-10500 … i9-10910; 6 to 10 cores, 12 to 20 threads; **T2** | Radeon Pro 5300/5500 XT (`amdgpu`) | BCM4364 **later** | **later** | **later** | **later** | external | — | not supported yet (T2 chip); full picture, but not at 5K or 4K | No |
| iMac 27" 5K (5700)<br>`iMac20,2` | Core i7-10700K, i9-10910; 8 or 10 cores, 16 or 20 threads; **T2** | Radeon Pro 5700/5700 XT **?** | BCM4364 **later** | **later** | **later** | **later** | external | — | not supported yet (T2 chip) | No |

## The optional packages

Each one is only for the exact models in its list, and does nothing on any other computer. All are in development.

| Package | Models | How you get it | Guide |
|---|---|---|---|
| Broadcom's Wi-Fi driver (Debian's `broadcom-sta-dkms`) | 47 | LordOS asks, once. It is also in the Store, under **For this computer** | [Wi-Fi](mac-intel/wifi-broadcom.md) |
| Camera, `lordos-mac-camera` | 15 | Nothing offers it yet. It also needs a file of Apple's | [Camera](mac-intel/camera-facetime-hd.md) |
| Sound, `lordos-mac-audio` | 11 | Nothing offers it yet | [Sound](mac-intel/sound.md) |
| Sound of the 12-inch MacBook, `lordos-mac-audio12` | 3 | Nothing offers it yet | [Sound](mac-intel/sound.md) |
| Bluetooth, `lordos-mac-bluetooth` | 4 | Nothing offers it yet | [MAC-DRIVERS.md](MAC-DRIVERS.md#lordos-mac-bluetooth) |
| Touch Bar, `lordos-mac-touchbar` | 4 | Nothing offers it yet | [MAC-DRIVERS.md](MAC-DRIVERS.md#lordos-mac-touchbar) |

The start on a 32-bit EFI isn't a package: it is in the ISO and the installer, and [has a guide too](mac-intel/start-32-bit-efi.md).

The five `lordos-mac-*` packages have been built and loaded in a virtual machine with made-up chips. That shows that they don't crash there, not
that a Mac makes sound or a picture. [MAC-DRIVERS.md](MAC-DRIVERS.md) has the details, where each driver comes from, and what is known not to work.

<a id="by-hand"></a>
### What needs doing by hand

- **Wi-Fi on `MacBookAir2,1`, `MacBookAir1,1`, `iMac5,1`, `iMac5,2`, `iMac6,1`, `MacPro1,1` and `MacPro2,1`.** LordOS doesn't offer Broadcom's driver on these
  seven. Debian has a free one, `b43`; its firmware comes with the package `firmware-b43-installer`, which downloads it, so it
  needs another connection first: a cable, a USB network adapter or a phone by USB. Slow, 2.4 GHz only. Not tried by us.
- **The camera of `MacBook2,1`, `3,1`, `4,1` and `5,2`, `MacBookPro2,1` and `2,2`, and the iMacs of 2006.** Debian's `isight-firmware-tools` is for it, and it also needs a
  file from the Mac's own macOS. LordOS doesn't offer it. Not tried by us.
- **Wi-Fi on `iMac19,1` and `iMac19,2`.** The driver is in LordOS, but its firmware is Apple's and LordOS can't share it. The t2linux project explains
  [how to take it from the Mac's own macOS](https://wiki.t2linux.org/guides/wifi-bluetooth/). Do it before you erase macOS.

## What doesn't work, and we have no package for

| What | Where | Why |
|---|---|---|
| 5 GHz Wi-Fi | `MacBookPro13,2` `13,3` `14,2` `14,3` | It needs a file with that board's radio settings that has no license to share it ([more](MAC-DRIVERS.md#what-has-no-package)) |
| Bluetooth | `MacBook8,1` | The only known way changes one of the Mac's own firmware tables ([more](MAC-DRIVERS.md#what-has-no-package)) |
| Built-in keyboard and trackpad, perhaps | `MacBook8,1` | Owners [report with another system](https://github.com/omacom/omarchy/pull/9735) that they need a start option. LordOS doesn't set it. Have a USB keyboard and mouse at hand |
| Speakers | `MacBook9,1` `10,1` | Kept off on purpose until it is known how to use them without damage. Headphones should work |
| Touch ID | all | On the T1 models no driver exists that we know of. On T2 models LordOS offers nothing for it |
| Full 5K and 4K | the iMacs marked in the tables | Linux [shows the whole picture, at a lower resolution](https://www.omgubuntu.co.uk/2026/11/linux-imac-tiled-display-support-coming) |

## Starting the installer from a USB stick

**First, for every Mac:** back up. Write the ISO to a USB stick as it is ([how](ISO.md#writing-it-to-a-usb-stick)); this erases the stick. Have
a network cable, a USB network adapter or a phone with its USB cable at hand, in case the Wi-Fi doesn't work at once. The live system writes nothing on your disk until
you install.

Which group is yours? The tables say it under "Chip".

### Most Macs: 64-bit EFI, no T1 or T2 chip

1. Turn the Mac off and plug the stick in.
2. Turn it on and hold **Option (Alt)** at once, until the disks appear.
3. Choose the stick, usually called "EFI Boot". LordOS's menu appears.
4. Try the picture, keyboard, trackpad and Wi-Fi before installing.

On `MacBookPro7,1` one person says that the Mac froze when the stick was plugged in at that point (#383). A second stick did the same, and we don't know why.

### 2006 to 2008: 32-bit EFI

The eleven models marked **32-bit EFI**. The released ISO (0.8.10.3-beta's) doesn't start on them; the next one should. Use a USB stick and not a DVD: many of these Macs hang on it. The steps, and
what to expect, are in [the guide](mac-intel/start-32-bit-efi.md). Tried in virtual machines only.

Which models have a 32-bit EFI is the least certain fact on this page: the public lists disagree about some, such as the Mac mini of 2007. On a Mac
that already runs a Linux started through EFI, `cat /sys/firmware/efi/fw_platform_size` answers `32` or `64`.

### 2016 and 2017 with a Touch Bar: T1 chip

`MacBookPro13,2`, `13,3`, `14,2` and `14,3`. It starts like most Macs, above. **What is different is the installation: don't erase the whole disk.**

The Touch Bar (with Escape and F1 to F12), the camera and the light sensor start from Apple's files in the disk's EFI partition. If it is erased they stop
until macOS is installed again and started once, and that can erase LordOS.

1. In macOS, make free space with Disk Utility: at least 8 GB, better about 20 GB.
2. In LordOS's installer choose **Beside what is there**. It leaves that partition alone.
3. If you choose to erase, the installer of the next version warns you and asks for a tick of its own. The released one doesn't warn.

Not tried on a real one, nor that the Touch Bar goes on working afterwards ([ISO.md](ISO.md#macbook-pros-with-a-t1-chip)).

### 2017 (iMac Pro) and 2018 to 2020: T2 chip

**Not yet. Support is planned for after 0.8.10.6, with no date.** Linux needs drivers for this chip that LordOS doesn't have. Without them the keyboard, trackpad, sound and
camera of the laptops don't work, nor does the Wi-Fi without Apple's files. These Macs also refuse to start other systems until their security settings are changed. We
don't recommend trying to install LordOS on them today. Keep macOS on them: the files for the Wi-Fi come from there.

## Macs that can't run LordOS

LordOS needs a 64-bit processor. These have a Core Solo or Core Duo, which are 32-bit, and no driver changes that: `iMac4,1`, `iMac4,2`, `MacBook1,1`, `MacBookPro1,1`,
`MacBookPro1,2`, `Macmini1,1`, all of 2006.

## Tell us

We need people with these Macs, above all with a model that says "No" in the last column. The live system is enough for a first report; you don't need to install.

1. If LordOS starts, open **System Information → Report → Share on GitHub**. It saves a report with the model and without serial numbers, and opens the form; you send it. If it doesn't start, open a
   [bug report](https://github.com/lordbasex/LordOS/issues/new?template=bug_report.yml) with the model, its memory and what you see.
2. The report has what LordOS detected, not whether you hear the sound. In **Anything else?** say what you tried and what happened, in your words: picture, Wi-Fi at 2.4 and 5 GHz, speakers, headphones, microphone, camera, Bluetooth, keyboard and its light,
   trackpad, sleep and waking up. "It didn't start" helps as much as "it works".
3. Leave out the serial number, network names and photos of yourself.

## Where this comes from

- **Models, years and processors:** Wikipedia's page of each line of Macs.
- **Chips and the drivers they use:** public reports of real Macs with Linux, from [linux-hardware.org](https://linux-hardware.org), compared with Debian 13's kernel (6.12.122). There is no report of `Xserve2,1` or
  `iMac20,2`.
- **Which model gets which package:** the lists that LordOS itself uses, `assets/store/mac-wifi.json` and `drivers/mac/*/*.rules`.
- **32-bit EFI:** [EveryMac](https://everymac.com/mac-answers/snow-leopard-mac-os-x-faq/mac-os-x-snow-leopard-64-bit-macs-64-bit-efi-boot-in-64-bit-mode.html), which warns that its list
  may have mistakes; for the Mac mini of 2007, [a person who used that firmware](https://lists.freebsd.org/pipermail/freebsd-current/2018-September/071261.html); for the Mac Pro of 2007, [Low End Mac](https://lowendmac.com/2014/modernizing-the-mac-pro-11-and-21/).
- **2016 and 2017 models:** [mbp-2016-linux](https://github.com/Dunedan/mbp-2016-linux). **T2:** [the state of Linux on them](https://wiki.t2linux.org/state/).
- **Reports with LordOS:** [HARDWARE-REPORT.md](HARDWARE-REPORT.md) and issues [#2](https://github.com/lordbasex/LordOS/issues/2), [#14](https://github.com/lordbasex/LordOS/issues/14), [#21](https://github.com/lordbasex/LordOS/issues/21),
  [#136](https://github.com/lordbasex/LordOS/issues/136), [#155](https://github.com/lordbasex/LordOS/issues/155), [#383](https://github.com/lordbasex/LordOS/issues/383) and [#694](https://github.com/lordbasex/LordOS/issues/694).
