# Hardware reports

What LordOS has been run on, from the maintainer's own machine, from the hardware reports people sent on GitHub
([issues labelled `hardware-report`](https://github.com/lordbasex/LordOS/issues?q=label%3Ahardware-report)) and from
the other GitHub issues, open and closed, that name the machine they ran on. It is a knowledge base: what works, what
was found and fixed, and which combinations nobody has reported yet. Every line comes from a report, its issue thread
or this repository. Last updated 2026-12-28, after reading every issue up to #189, the hardware reports #212, #221,
#224, #230, #245, #249, #272, #343, #351, #366, #406, #415, #487, #559, #607, #658 and #694, and the graphics card reports #235, #273,
#274, #276, #277, #278, #283, #284, #317, #331, #346, #400, #457, #485, #486, #489, #560, #566 and #616.

**In numbers**: 48 physical machines (the maintainer's PC, 22 machines with a hardware report's data, 13 machines
named in other issues and 12 graphics card reports) from the maintainer and 44 other people, plus 5 reports from virtual
machines; 48 people reported in all. GPU: 28 Intel (three of them hybrid laptops, two with an NVIDIA card too and one with an
AMD one), 8 AMD, 7 NVIDIA, 5 not given. Not one report says LordOS failed to reach the desktop on real hardware; the problems found are listed per
machine below, with what was fixed and who confirmed it.

A report is made in LordOS itself: System Information → Report → Share on GitHub saves a `lordos-hwreport-<date>.json`
file and opens GitHub's form; the person attaches the file and submits it with their own account (`docs/BENCHMARK.md`,
the FAQ "How do I share how LordOS runs on my computer?"). The hardware-report workflow (`tools/hwreport/validate.mjs`)
checks the file and labels the issue (`report:valid` or `report:missing`, `kind:*`, `gpu:*`, `cpu:*`, `boot:*`). A
report a maintainer accepts goes to `web/content/hardware/reports/` and from there to lordos.org/hardware and the signed
snapshot System Information's Compatibility panel reads (`tools/hwreport/catalog.mjs`); so far these are
the accepted reports: #42, #105, #129, #135, #136, #137, #155, #156, #212, #221, #224, #230, #245, #249,
#272, #343, #351, #366, #406, #415, #487, #559, #658 and #694 (24 reports: 23 from 22 physical machines, as #105, #212 and #230 are the same ASUS
K72F on three versions, and #366 from a VirtualBox virtual machine); all but #272, #343, #351, #366, #406, #415, #487, #559,
#658 and #694 are in the `lordos-hwdata` 2026.11.25 snapshot, and those ten go into the next one. #343 is the first report made
on a five-part version (0.8.9.6.3-beta): the checker refused it until 2026-12-04 ("Version numbers" below).

The report has no serial numbers, MAC or IP addresses, host, user or network names, or paths, and this page adds none.

How to read the result column of the reports: each report lists the state of `gpu`, `display`, `storage`, `network`,
`wifi`, `bluetooth`, `audio`, `power`, `isolation` and `suspend` as *works*, *limits* (works with a limit, with a
reason), *no* (the hardware is there and has no driver), *absent* (no such hardware) or *unchecked*. From 0.8.10.6 (in development) there are also
`camera` and `touchpad`, and `keyboardLight` and `touchBar` on a computer that has them; *works* means that the system has a driver on it, not that
somebody saw the picture. `system.parts` has the counts behind them, how many times the computer slept and woke since it started, and which optional
driver packages are installed; `system.machine.efiBits` says if its UEFI firmware is of 32 or 64 bits.

**Seen by the person** (from 0.8.10.6, in development): `seenByPerson` is what somebody answered to System Information's optional questions
(`apps/sysinfo/answers.js`): `speakers`, `headphones`, `microphone`, `camera`, `keyboardLight`, `touchBar` and `wake`, each *yes* or *no*. It is apart from
`compatibility`, which is what was detected, and the catalogue doesn't count it. Only what the computer has or may have is asked, every question starts at
"Didn't try", and one left there isn't in the report. A report without the key is valid, as every older one is. An AI agent can't answer them.

"All works" means every row present is *works*. **Suspend is
*unchecked* in every report so far**: nobody has sent a report made after a suspend and resume.

## The maintainer's machine

The project's author has used LordOS every day on this PC, installed on bare metal, since 2026-11-07. It has no
GitHub report issue; what it brought is in `CHANGELOG.md`, `docs/DISPLAYS.md`, `docs/GPU.md` and `docs/SESSIONS.md`.

| | |
|---|---|
| Machine | Desktop PC |
| CPU | Intel Core i9-10900 |
| GPU | AMD Radeon RX 580 (`amdgpu`), GPU composition; Mesa 25.0.7 (`radeonsi`, Vulkan through RADV) |
| Displays | Three 1080p monitors (Samsung S27F350) on DP-2, DP-3 and HDMI-A-1 |
| Boot | Internal disk, installed |
| LordOS | Each release since 0.8.8.5 (2026-11-07) |

What it found and what was fixed on it:

- **0.8.8.6**: the hardware cursor on amdgpu is created at the driver's `DRM_CAP_CURSOR_WIDTH/HEIGHT` (128 there)
  instead of 64×64, which the driver scanned as 128×128, squashing the arrow; the GPU path's framebuffers are removed
  only after the plain buffers are on screen, which ended the kernel's "atomic remove_fb failed" warnings inside a
  session; the login screen opens on the main display the person chose (with the first DisplayPort output dark, the
  password had to be typed blind; identical monitors can report the same EDID serial, so it is kept by connector).
- **0.8.8.6**: CPU microcode on amd64 (`intel-microcode`, `amd64-microcode`): the i9-10900 on a 2022 BIOS ran revision
  `0xec`, and the kernel reported MMIO Stale Data, SRBDS and GDS as "Vulnerable: no microcode".
- **0.8.8.6**: reading aloud (`say`, lord-tts) runs on the RX 580 through Vulkan: about 10 s of speech in 1.3 s on the
  GPU and 3 s on the CPU (`docs/VOICE.md`).
- **0.8.8.7**: displays keep their signal across lock, logout and login. lord-sessiond removed the leaving session's
  framebuffers while they were on screen; amdgpu refused ("atomic remove_fb failed with -22") and the displays went
  dark, and a DisplayPort monitor put to sleep that way might not wake until unplugged. Every lit display now gets a
  black frame of its own mode first, let go with CLOSEFB.
- **0.8.8.9** (test builds, 2026-11-15): Steam installed from the Store (Commercial and Games, with the engine's i386
  multiarch), and Lost Ark, a Windows game, runs through Proton. The first try showed Steam's processes on "Vulkan
  (Lavapipe)", the software renderer: Valve's `steam-libs-i386` only recommends `mesa-vulkan-drivers:i386`, so Steam's
  Store entry now brings the 32-bit Vulkan drivers with it (`docs/PACKAGES.md`, "Multiarch"). This is the only
  machine Steam from the Store has been tried on.

## Community reports with the report file

Twenty-two machines from twenty people, in twenty-five report issues, 2026-11-06 to 2026-12-27 (the virtual machine of #366
is under "Virtual machines"): #212 and #230 are later
reports of #105's laptop, on newer versions, and #224 brought the `.json` file #171 had left out (#171 attached the page System
Information opens instead; its data was the issue's summary and that page). The kind is the one the report detected from the firmware's
chassis type; where the firmware says "desktop" for a machine the reporter describes elsewhere as a tablet, the table
says "reported as desktop".

| Issue | Machine | Kind | CPU | GPU (driver) | Boot | LordOS | Result |
|---|---|---|---|---|---|---|---|
| [#42](https://github.com/lordbasex/LordOS/issues/42) | Dell Latitude 7480 | laptop | Intel Core i5-7300U, 4 threads | Intel HD Graphics 620 (i915) | internal | 0.8.8.4 | All works; power *limits* (the battery holds 48 % of its design capacity: wear, not LordOS). The touchpad problem ([#43](https://github.com/lordbasex/LordOS/issues/43)) was fixed in 0.8.8.6. Later, after `firmware-intel-graphics` reached the initrd, the reporter needed `i915.enable_dc=0` to stop hard lockups soon after login (DMC firmware); no separate issue yet. Accepted into the tested-hardware catalogue. |
| [#105](https://github.com/lordbasex/LordOS/issues/105) | ASUS K72F | laptop | Intel Pentium P6200, 2 threads | Intel Core Processor Integrated Graphics, Ironlake (i915) | internal | 0.8.8.7; 0.8.9.2 ([#212](https://github.com/lordbasex/LordOS/issues/212)) | All works. Software problems in Files, SMB and archives were reported separately ([#101](https://github.com/lordbasex/LordOS/issues/101)–[#104](https://github.com/lordbasex/LordOS/issues/104)); #101, #103 and #104 are fixed, #102 (long file names) is open. **0.8.9.2** (#212, 2026-11-20): all works again, GPU composition on Ironlake, now with an external Dell P2418D on HDMI next to the 1600×900 panel. The Dell runs at 1920×1200 rather than its native 2560×1440: this laptop's HDMI output stops at a 165 MHz TMDS clock, a limit of the hardware, not of LordOS. The issue's note about MuseScore's menus is an app problem, followed in [#209](https://github.com/lordbasex/LordOS/issues/209). **0.8.9.5-beta** ([#230](https://github.com/lordbasex/LordOS/issues/230), 2026-11-23, a fresh install with every update applied): all works again (GPU, display, storage, network, Wi-Fi, audio, power and isolation; no Bluetooth row; suspend unchecked). Installing MuseScore and Arduino is easier now, but their menus still don't work (#209). New: the reporter's other computers show up in Files on the network, but opening them doesn't work, while a Kubuntu session on the same machine reaches them at once; no separate issue yet. |
| [#129](https://github.com/lordbasex/LordOS/issues/129) | HP EliteBook 840 G6 | laptop | Intel Core i5-8365U, 8 threads | Intel UHD Graphics 620, WhiskeyLake-U GT2 (i915) | internal | 0.8.8.7 | All works; power *limits*. Installed next to Windows 11. The same person's Bose QuietComfort 35 headset works on it ([#78](https://github.com/lordbasex/LordOS/issues/78), 0.8.8.7). |
| [#135](https://github.com/lordbasex/LordOS/issues/135) | TECLAST X98Pro | reported as desktop (the reporter calls it a tablet in [#131](https://github.com/lordbasex/LordOS/issues/131)) | Intel Atom x5-Z8500, 4 threads | Intel Atom x5-E8000/J3xxx/N3xxx integrated, Cherry Trail (i915) | eMMC | 0.8.8.7 | GPU *limits*: the 1536×2048 panel is rotated, and a rotated display is composed on the CPU. Everything else works. The tablet's power and volume buttons: [#131](https://github.com/lordbasex/LordOS/issues/131) (a fix in 0.8.8.9, not yet tried on the tablet). |
| [#136](https://github.com/lordbasex/LordOS/issues/136) | Apple MacBookPro11,4 (2015) | laptop | Intel Core i7-4770HQ, 8 threads | Intel Crystal Well integrated, Haswell (i915) | internal | 0.8.8.8 | All works. Includes a LordBench quick run. The same person's earlier issues on this MacBook: the battery percentage that stopped updating ([#25](https://github.com/lordbasex/LordOS/issues/25), fixed in 0.8.8.3), the volume, brightness and keyboard light keys (confirmed working on 0.8.8 in [#12](https://github.com/lordbasex/LordOS/issues/12)), the QuietComfort 35 headset (confirmed on 0.8.8.7 in #78) and an LG wide monitor with no screenshot offset ([#98](https://github.com/lordbasex/LordOS/issues/98)). |
| [#137](https://github.com/lordbasex/LordOS/issues/137) | Hampoo P02BD6_HI-122LP | reported as desktop (see #135) | Intel Atom x5-Z8350, 4 threads | Intel Atom x5-E8000/J3xxx/N3xxx integrated, Cherry Trail (i915) | eMMC | 0.8.8.7 | All works in the report, but sound needed the Cherry Trail audio driver installed by hand. The same reporter's Chuwi Hi12 threads (same CPU; the report does not say whether it is this machine) cover automatic rotation, fixed in 0.8.8.6 and confirmed working with the touchscreen, sound (`snd_soc_sst_bytcr_rt5651`) and charging (AXP288) in [#60](https://github.com/lordbasex/LordOS/issues/60), and the buttons in [#131](https://github.com/lordbasex/LordOS/issues/131). |
| [#149](https://github.com/lordbasex/LordOS/issues/149) | ASUS K84L | laptop | Intel Celeron B830, 2 threads | Intel 2nd Generation Core integrated, HD Graphics 2000, Sandy Bridge (i915) | internal | 0.8.8.7 | **Incomplete** (`report:missing`: the file's text was pasted instead of attached). From that text: GPU composition works; network *limits* (Ethernet not connected), no Wi-Fi adapter detected, power *limits* (worn battery). The same person's [#132](https://github.com/lordbasex/LordOS/issues/132) (open, titled "Asus X44H"; its log names the same K84L firmware model) shows no wireless card on the PCI bus and no wireless driver loaded: the card is missing or turned off below the operating system, not a missing driver. |
| [#155](https://github.com/lordbasex/LordOS/issues/155) | Apple MacBookPro12,1 (2015) | laptop | Intel Core i5-5257U, 4 threads | Intel Iris Graphics 6100, Broadwell (i915) | internal | 0.8.8.8 | All works. The FaceTime HD camera works with the out-of-tree `facetimehd` driver built by hand ([#21](https://github.com/lordbasex/LordOS/issues/21)); LordOS can't ship it, since its firmware may not be redistributed. |
| [#156](https://github.com/lordbasex/LordOS/issues/156) | Unnamed PC (no vendor in the firmware) | desktop | AMD Ryzen 7 5700X, 16 threads | AMD Radeon RX 9060 XT, Navi 44, RDNA 4 (amdgpu) | internal | 0.8.8.8 | All works; GPU composition on radeonsi (gfx1200), one HDMI monitor at 1920×1080, no battery. Includes LordBench (quick, 21 measurements). |
| [#171](https://github.com/lordbasex/LordOS/issues/171) | Gigabyte B760M C | desktop | Intel Core i9-12900F, 24 threads, Alder Lake | NVIDIA GeForce RTX 3060, GA106 (nvidia, the proprietary driver) | installed on a USB drive (480 Mbps) | 0.8.8.9 | GPU *limits* (the proprietary driver, which LordOS doesn't support for GPU composition); display, storage, network, Wi-Fi, Bluetooth, audio and isolation work; suspend unchecked. The first report with an NVIDIA card. The `.json` file itself arrived later, in [#224](https://github.com/lordbasex/LordOS/issues/224) (2026-11-22): the issue's form says 0.8.9.4, but the file is still the 0.8.8.9 capture of 2026-11-16, and it matches this row. |
| [#221](https://github.com/lordbasex/LordOS/issues/221) | ASUS F1A55-M LX (motherboard; no system vendor in the firmware) | desktop | AMD A4-3400 APU, 2 threads, K10 Llano | AMD Radeon HD 5450, Cedar, TeraScale 2 (kernel `radeon`, Mesa r600); only this card shows in the report | internal, a mechanical hard disk; legacy BIOS boot | 0.8.9.4 | All works: GPU composition on r600, one HDMI monitor at 1920×1080, Ethernet, audio and isolation; no Wi-Fi, Bluetooth or battery; suspend unchecked. The reporter finds it very fast and stable on this hardware. The first TeraScale 2 card and the first Llano APU. |
| [#245](https://github.com/lordbasex/LordOS/issues/245) | Acer Aspire R3-131T | laptop | Intel Celeron N3050, 2 threads, Braswell | Intel Atom/Celeron/Pentium x5-E8000/J3xxx/N3xxx integrated, Braswell (i915) | eMMC | 0.8.9.5-beta | All works: GPU, display, storage, network, Wi-Fi, Bluetooth, audio, power and isolation; suspend unchecked. 2 GB of memory: five pages open in Brave (YouTube and Google Maps among them) used about 1.3 GB. Includes LordBench (quick, 19 measurements). Open: the Fn key with the brightness keys does nothing; no separate issue yet (likely the Video Bus cause found in #298, fixed in 0.8.9.6.3, not yet confirmed here). The first Braswell machine and the first Acer. |
| [#249](https://github.com/lordbasex/LordOS/issues/249) | HUAWEI CREFG-XX | laptop | Intel Core i9-13900H, 20 threads, Raptor Lake | Intel Iris Xe Graphics, Raptor Lake-P (i915) | internal, NVMe | 0.8.9.6-beta | GPU composition on Mesa's Iris driver, a 2520×1680 BOE panel (16.2"), Intel CNVi Wi-Fi, Bluetooth, power (the battery holds 85 % of its design capacity) and isolation work, and every row of the report says *works* (suspend unchecked); the reporter says everything else works perfectly. Open: **no sound** from the laptop, although the sound card is found (Intel's Sound Open Firmware driver, `sof-hda-dsp`) and the report's audio row says *works*: that row only says a card is there, not that the speakers play; no separate issue yet. The fingerprint reader doesn't work: LordOS has no fingerprint sign-in, and the reader is not among the report's USB devices. The same person's earlier [#179](https://github.com/lordbasex/LordOS/issues/179) (0.8.8.9) arrived empty. The first Raptor Lake machine, the first Intel graphics newer than Whiskey Lake and the first HUAWEI. |
| [#272](https://github.com/lordbasex/LordOS/issues/272) | Dell Inspiron 15 3511 | laptop | Intel Core i5-1135G7, 8 threads, Tiger Lake | Intel Iris Xe Graphics, Tiger Lake-LP GT2 (i915) | internal, NVMe | 0.8.9-beta | GPU composition on Mesa's Iris driver, the built-in 1920×1080 panel, storage, Intel Wi-Fi (`iwlwifi`), Bluetooth, audio, power (the battery holds 78 % of its design capacity) and isolation work; network *limits* only because no connection was up when the report was made; suspend unchecked. Open: the brightness keys do nothing (said in the thread; the same model's [#298](https://github.com/lordbasex/LordOS/issues/298) found the cause: the keys come only from the ACPI "Video Bus", which LordOS left closed; read since 0.8.9.6.3, not yet confirmed). The first Tiger Lake machine and the first Intel graphics between Whiskey Lake and Raptor Lake. |
| [#343](https://github.com/lordbasex/LordOS/issues/343) | ZEBRONICS G41 (motherboard; no system vendor in the firmware) | desktop | Intel Core 2 Quad Q9550, 4 threads, Yorkfield (Penryn) | Intel 4 Series Chipset Integrated Graphics, G41, Eaglelake (`8086:2e32`, i915) | installed on a USB storage device (16 GB, 480 Mbps); legacy BIOS boot | 0.8.9.6.3-beta | All works: GPU composition (`Mesa Intel(R) G41 (ELK)`), a Dell P2419H on VGA at 1920×1080, storage, Ethernet (Realtek, `r8169`, linked at 100 Mbps), audio and isolation; no Wi-Fi, Bluetooth or battery; suspend unchecked. 8 GB of memory. The reporter says the interface lags when switching while one window is busy and asks for a smoother desktop; nothing was measured, the system runs from a USB 2.0 storage device, which may be part of it, and there is no separate issue yet. The file came attached in a comment, so the workflow labelled the issue `report:missing`; read by hand it has every field, but its LordOS version has five parts, which the checker refuses ("Known problems, open"), so it is not in the catalogue yet. The first Core 2 machine and the oldest graphics reported (2008). |
| [#351](https://github.com/lordbasex/LordOS/issues/351) | Hampoo D2D3_Vi8A1 (board "Cherry Trail CR") | reported as desktop (a tablet by its 8-inch 800×1280 touch panel, battery and accelerometer) | Intel Atom x5-Z8300, 4 threads | Intel Atom x5-E8000/J3xxx/N3xxx integrated, Cherry Trail (`8086:22b0`, i915) | eMMC | 0.8.9-beta | GPU composition (`Mesa Intel(R) HD Graphics (CHV)`), storage, Wi-Fi (Broadcom `brcmfmac`, SDIO), Bluetooth (`hci_uart_bcm`), sound (the `bytcr-rt5651` card), the battery (AXP288) and isolation work; suspend unchecked; 2 GB of memory. Display *limits* with the note "no EDID", but the reporter says the display has no problems: the panel is MIPI DSI (DSI-1), and a DSI panel never has an EDID; its mode comes from the firmware. Since 0.8.10 System Information doesn't count a DSI or DPI panel without EDID as a limit (`apps/sysinfo/model.js`), and the catalogue marks this row fixed in 0.8.10. The reporter needed workarounds for two parts, whose steps are asked in the thread. **Sound**: the 0.8.9 images had no Cherry Trail SST firmware (`firmware-intel-sound`), which they carry since 0.8.10 (#345, #137). **The Chipone ICN8505 touchscreen** (`CHPN0001:00`): Debian 13's kernel doesn't build its driver (`CONFIG_TOUCHSCREEN_CHIPONE_ICN8505` is not set), so the reporter built `chipone_icn8505` outside the kernel (the kernel marks it out-of-tree and unsigned); its firmware `chipone/icn8505-HAMP0002.fw` is in no Debian package and the kernel logs it missing, yet taps reach the desktop. Also in the log: i915's "Failed to get the SoC PWM chip" for the DSI panel's backlight (whether the brightness control works is asked) and the Wi-Fi's board-specific firmware missing (`brcmfmac43430-sdio.Hampoo-D2D3_Vi8A1.bin`; the generic one is used and Wi-Fi works). Same reporter as #135 and #137. |
| [#415](https://github.com/lordbasex/LordOS/issues/415) | ASUS M3N78-EM (motherboard; no system vendor in the firmware) | desktop | AMD Athlon 64 X2 Dual Core 5200+, 2 threads, K8 | NVIDIA GeForce 8300, C77, the chipset's integrated graphics, Tesla (`10de:0848`, `nouveau`) | live USB (480 Mbps); legacy BIOS boot | 0.8.9-beta | All works in the live session: GPU composition on Mesa's nouveau (`NVAA`), a 43" Samsung 4K TV on HDMI at 1920×1080, storage, Wi-Fi (a Realtek USB adapter, `rtl8xxxu`), audio (`HDA NVidia`) and isolation; no Bluetooth or battery; suspend unchecked. 3 GB of memory. The oldest CPU generation reported (an Athlon 64 X2, K8; the board's BIOS is dated 2009-01-13), the first NVIDIA chipset graphics and the first report made in a live session. |
| [#487](https://github.com/lordbasex/LordOS/issues/487) | ASUS K53SV | laptop | Intel Core i3-2310M, 4 threads, Sandy Bridge | Intel HD Graphics 3000, Sandy Bridge (`8086:0116`, i915) | internal, a mechanical hard disk; legacy BIOS boot | 0.8.10.1-beta | All works: GPU composition (`Mesa Intel(R) HD Graphics 3000 (SNB GT2)`), the 1366×768 LVDS panel, storage, Intel Wi-Fi (`iwlwifi`), audio, power (the battery holds 100 % of its design capacity) and isolation; no Bluetooth row; suspend unchecked. 4 GB of memory. The first accepted report with the optional toolkits section: 98.6 % overall, every combination 100 % except Qt 5 and Qt 6 on native Wayland (93.4 % and 94 %, drag and drop failed in both). A second GPU, an NVIDIA GeForce GT 540M (GF108M, Fermi, `10de:0df4`), is on the PCI bus with no driver bound, so the report's GPU list has only the Intel card, which draws the desktop. The first Sandy Bridge HD 3000 and the second hybrid laptop (after #274). |
| [#406](https://github.com/lordbasex/LordOS/issues/406) | ASUS ZenBook UX434FAC | laptop | Intel Core i5-10210U, 8 threads, Comet Lake | Intel UHD Graphics, Comet Lake-U GT2 (`8086:9b41`, i915) | installed on a USB drive (480 Mbps) | 0.8.10.1-beta | GPU *limits*: a display was rotated when the report was made, so the desktop was composed on the CPU (as on #135). Display, storage, Wi-Fi (`iwlwifi`), Bluetooth, audio and isolation work; power *limits* (the battery holds 61 % of its design capacity: wear, not LordOS); suspend unchecked. 8 GB of memory. Toolkits: 100 % in all nine combinations. The first **ScreenPad** reported, the second screen in the touchpad (`HDMI-A-1`, 1080×2160): the reporter says it works as a touchpad and shows the desktop as a second screen. Open: Chromium closed at start with `libwayland: error 7: could not import` (the compositor refused a graphics buffer), and later the reporter wrote that it seems to happen only with the ScreenPad rotated, when Chromium starts but shows no window; with the default settings it starts normally. 0.8.10.3 fixed a cause of that message on a desktop composed on the CPU (#398), not tried with a rotated display. Also asked for: turning the ScreenPad off, which Settings → Displays can't do for one display yet. The first Comet Lake laptop. |
| [#559](https://github.com/lordbasex/LordOS/issues/559) | FUTOPIA GLOBAL NU14U8 (board ULTIMUS) | laptop | AMD Ryzen 5 5500U, 12 threads, Zen 2 | AMD Radeon Graphics, Lucienne, GCN 5 (`1002:164c`, amdgpu) | internal, SATA SSD | 0.8.10.1-beta | All works: GPU composition on radeonsi, the 1920×1080 panel at 150 %, storage, Wi-Fi (`ath10k_pci`), Bluetooth, audio, power (the battery holds 100 % of its design capacity) and isolation; suspend unchecked. 7 GB of memory. Includes LordBench (full, 32 measurements) and, for the first time in a report, the desktop run: 60 frames a second in the compositor's scene and 36 in the desktop's, under load. Toolkits: 95.5 %; native Wayland at 100 %, and under Xwayland the window size check failed in GTK 3, GTK 4, Qt 5 and the plain X11 client, and the fullscreen one in GTK 4 and X11. The same laptop's graphics card report, [#560](https://github.com/lordbasex/LordOS/issues/560), says smooth, with no glitches. Also reported on it: a slight flicker while scrolling ([#463](https://github.com/lordbasex/LordOS/issues/463), no video of it yet) and a shorter battery life than on Windows 11 ([#561](https://github.com/lordbasex/LordOS/issues/561)). The first AMD integrated graphics recorded here and the first Zen 2. |
| [#658](https://github.com/lordbasex/LordOS/issues/658) | TUXEDO InfinityBook Pro AMD Gen10 | laptop | AMD Ryzen AI 9 HX 370, 24 threads, Zen 5 | AMD Radeon 890M, Strix, RDNA 3.5 (`1002:150e`, amdgpu) | internal, NVMe | 0.8.10.4-beta | All works: GPU composition on radeonsi (gfx1150), the 14" 2880×1800 panel at 200 %, storage (two NVMe disks), Intel Wi-Fi (`iwlwifi`), Bluetooth, audio, power (the battery holds 94 % of its design capacity) and isolation; suspend unchecked. 62 GB of memory. Includes LordBench (quick, 21 measurements). Toolkits: 100 % in all nine combinations. The newest CPU and AMD graphics in a laptop reported, the first TUXEDO and the first Zen 5. |
| [#694](https://github.com/lordbasex/LordOS/issues/694) | Apple MacBookAir4,2 (13", 2011) | laptop | Intel Core i5-2557M, 4 threads, Sandy Bridge | Intel HD Graphics 3000, Sandy Bridge (`8086:0116`, i915), as in #487 | internal, SATA SSD; UEFI | 0.8.10.4-beta | All works: GPU composition (`Mesa Intel(R) HD Graphics 3000 (SNB GT2)`), the 1440×900 panel, storage, Broadcom BCM43224 Wi-Fi (`brcmsmac`), Bluetooth, audio, power (the battery holds 77 % of its design capacity) and isolation; suspend unchecked. 4 GB of memory; kernel 7.3.8+deb13. The reporter names no problem. The first MacBook Air. |

## Graphics card reports

Since 0.8.9.5 every computer can send a graphics card report (Settings → Graphics cards → Send a compatibility report,
or `lordos-issue --gpu`; `docs/NVIDIA-PLAN.md`, Part 0). It names the cards and drivers but not the machine, so a
machine that only sent this report counts in the comparison for its card alone. Since 0.8.9.6.1
`lordos-issue --gpu` (not Settings: lord-server doesn't probe cards for it) also gives each card's display engine, read
without root through the kernel's DRM interface on the nodes the user may open (`server/src/sysreport/drmprobe.c`):
explicit sync (`DRM_CAP_SYNCOBJ`, `DRM_CAP_SYNCOBJ_TIMELINE`), atomic modesetting, the planes by type, the primary
plane's scanout formats and modifiers (`IN_FORMATS`), framebuffer modifiers, PRIME, and whether a VR headset could be
leased (connectors marked `non-desktop`). `lordos-sysreport report` has the same as a "Display engine" table and a
`drm` object per GPU in its JSON.

| Issue | Card | Driver | LordOS | Result |
|---|---|---|---|---|
| [#235](https://github.com/lordbasex/LordOS/issues/235) | NVIDIA GeForce RTX 5070 Ti 16 GB, GB203, Blackwell (`10de:2c05`), the only card, the boot display | `nvidia` 620.73.04, NVIDIA's open kernel modules; `nvidia-drm` modeset and fbdev on; Mesa 25.0.7; kernel 7.3.4+deb13; UEFI, Secure Boot off | 0.8.9.5-beta | The desktop works, smooth, with no flicker, tearing or glitches. The report was made from the command line, so it doesn't say whether the desktop was composed on the GPU or the CPU. CUDA's userspace is installed (`libcuda`, `nvidia-smi`): llama.cpp loaded a 4.48 GiB model, and a 131072-token context, which needs 9.01 GiB more, didn't fit in the 5.99 GiB of video memory left, while 65536 did; that is the card's free memory, not a LordOS fault. The report also shows the `nouveau` kernel module loaded next to `nvidia`, though the card is bound to `nvidia` (see "Known problems"). The first RTX 50 card and the first report on NVIDIA's open kernel modules. |
| [#274](https://github.com/lordbasex/LordOS/issues/274) (and [#273](https://github.com/lordbasex/LordOS/issues/273), its Monitor → GPU report) | Intel UHD Graphics, Tiger Lake-H GT1 (`8086:9a68`), the boot display, draws the desktop; NVIDIA GeForce GTX 1650 Mobile / Max-Q, TU117M, Turing (`10de:1f9d`), the second GPU, doesn't draw it | `i915`, Mesa 25.0.7; `nvidia` 550.163.01, NVIDIA's proprietary kernel modules (the version Debian 13 packages), `nvidia-drm` modeset read as not loaded (the report couldn't read its root-only setting; fixed in 0.8.9.6.3, #291); kernel 6.12.118+deb13; UEFI, Secure Boot off | 0.8.9.6.1-beta | Composed on the GPU, on the Intel card. The form says the desktop works with problems but doesn't say which (asked in the thread). CUDA's userspace is installed on the NVIDIA card (`libcuda`, `nvidia-smi`, `/dev/nvidia-uvm`). Monitor → GPU's NVIDIA numbers didn't appear (#273, `libMissing`): Debian's `libnvidia-ml1` puts `libnvidia-ml.so.1` in `/usr/lib/x86_64-linux-gnu/nvidia/current/`, a folder `lord-nvgpu` doesn't search (NVIDIA's own repository puts it in `/usr/lib/x86_64-linux-gnu`); to be fixed. The first hybrid laptop with two GPUs, the first Tiger Lake-H and the first Turing card. |
| [#276](https://github.com/lordbasex/LordOS/issues/276) | NVIDIA GeForce GTX 1070, GP104, Pascal (`10de:1b81`), the only card, the boot display | `nvidia` 580.196.11, NVIDIA's proprietary kernel modules, `nvidia-drm.modeset=1` on the kernel command line (the report reads the module as not loaded: its setting is root's only, which the report says since 0.8.9.6.3, #291); Mesa 25.0.7; Liquorix kernel 7.3.6; UEFI, Secure Boot off | 0.8.9.5-beta | The desktop works, smooth, with no glitches; video playback was tried. Composed on the GPU, with NVIDIA's own OpenGL ES (`NVIDIA GeForce GTX 1070/PCIe/SSE2`). In the same thread another person (a GTX 960 and an RTX 3070 Ti on 550.163.01) says that after installing the proprietary driver Chrome, Firefox, Discord, web apps and a VNC viewer don't show their windows, and that they open again on nouveau; asked for a separate issue. The first Pascal card, the first report of the desktop composed on the GPU with NVIDIA's proprietary driver and the first on a non-Debian kernel. |
| [#283](https://github.com/lordbasex/LordOS/issues/283) | NVIDIA GeForce GT 730, GK208B, Kepler (`10de:1287`), the only card, the boot display | `nouveau`, Mesa 25.0.7; NVIDIA's module not loaded; kernel 6.12.117+deb13; UEFI | 0.8.9.6.1-beta | The desktop works, smooth, with no glitches; composed on the GPU (`NV106`, Mesa's nouveau). The first report on the free `nouveau` driver and the first Kepler card. |
| [#284](https://github.com/lordbasex/LordOS/issues/284) (the graphics card of [#272](https://github.com/lordbasex/LordOS/issues/272)'s Dell Inspiron 15 3511) | Intel Iris Xe Graphics, Tiger Lake-LP GT2 (`8086:9a49`), the only card, the boot display | `i915`, Mesa 25.0.7; kernel 6.12.118+deb13; UEFI, Secure Boot off | 0.8.9.6.1-beta | The desktop works, smooth, with no glitches; composed on the GPU (`Mesa Intel(R) Iris(R) Xe Graphics (TGL GT2)`). #272's machine on a newer version. |
| [#278](https://github.com/lordbasex/LordOS/issues/278) (and [#277](https://github.com/lordbasex/LordOS/issues/277), the same report sent twice) | Intel HD Graphics 520, Skylake GT2 (`8086:1916`), the only card, the boot display | `i915`, Mesa 25.0.7; kernel 6.12.118+deb13; UEFI, Secure Boot off | 0.8.9.6.1-beta | The desktop works, smooth, with no glitches; composed on the GPU (`Mesa Intel(R) HD Graphics 520 (SKL GT2)`). The first Skylake graphics. |
| [#331](https://github.com/lordbasex/LordOS/issues/331) | Intel UHD Graphics 600, Gemini Lake (`8086:3185`), the only card, the boot display | `i915`, Mesa 25.0.7; kernel 6.12.118+deb13; UEFI, Secure Boot off | 0.8.9.6.3-beta | The desktop works, smooth, with no glitches; the desktop and windows and games (Steam, Flatpak or native) were tried. Composed on the GPU (`Mesa Intel(R) UHD Graphics 600 (GLK 2)`). The reporter adds that the computer crashed several times while it was being updated to that version, and that the update was in place at the next start: no log and no separate issue yet. The second Gemini Lake machine (after #153). |
| [#346](https://github.com/lordbasex/LordOS/issues/346) | Intel Iris Xe Graphics, Raptor Lake-P (`8086:a7a1`), the only card, the boot display | `i915`, Mesa 25.0.7; kernel 6.12.117+deb13; UEFI, Secure Boot on (kernel lockdown: integrity) | 0.8.9.6.3-beta | The desktop works with problems: the form says "quite a bit of lag" and neither where nor what was tried. Composed on the GPU (`Mesa Intel(R) Iris(R) Xe Graphics (RPL-U)`). #249's Raptor Lake-P Iris Xe reported none on 0.8.9.6-beta. No log and no separate issue yet. The only graphics card report so far that says Secure Boot is on. |
| [#457](https://github.com/lordbasex/LordOS/issues/457) | NVIDIA GeForce 210, GT218, Tesla (`10de:0a65`), the only card, the boot display | `nouveau`, Mesa 25.0.7; NVIDIA's module not loaded; kernel 6.12.121+deb13; UEFI, Secure Boot off | 0.8.10.1-beta | The desktop works, smooth, with no glitches (the reporter: hardware-accelerated OpenGL, `NVA8`); made from the command line, so the report doesn't say how the session was composed. NVIDIA's legacy 340 driver, the last for this card, isn't in Debian 13, so `nouveau` is the driver for it. Monitor → GPU showed a misleading "noDriver" warning for this card on `nouveau`; fixed in 0.8.10.3. The first Tesla card in a graphics card report. |
| [#489](https://github.com/lordbasex/LordOS/issues/489) (and [#485](https://github.com/lordbasex/LordOS/issues/485), [#486](https://github.com/lordbasex/LordOS/issues/486), the same report sent three times) | NVIDIA GeForce GTX 650, GK107, Kepler (`10de:0fc6`), the only card, the boot display | `nouveau`, Mesa 25.0.7; NVIDIA's module not loaded; kernel 6.12.122+deb13; legacy BIOS | 0.8.10.1-beta | The desktop works, smooth, with no glitches; composed on the GPU (`NVE7`, Mesa's nouveau). The form ticks AI or compute, but CUDA isn't installed and the report shows no compute run. The second Kepler card on `nouveau` (after #283's GT 730). |
| [#317](https://github.com/lordbasex/LordOS/issues/317) | NVIDIA GeForce RTX 3060 Mobile / Max-Q, GA106M, Ampere (`10de:2520`), the second GPU of a hybrid laptop, doesn't draw the desktop; the report doesn't name the one that does | none bound, neither `nouveau` nor `nvidia`; kernel 6.12.117+deb13 | 0.8.9.6.3-beta | The desktop works on the other GPU. Monitor → GPU's report (`noDriver`), not the graphics card one. Why no driver is bound isn't known: the logs were asked for on 6 and 22 December 2026 and didn't come. |
| [#560](https://github.com/lordbasex/LordOS/issues/560) (the graphics card of [#559](https://github.com/lordbasex/LordOS/issues/559)'s FUTOPIA NU14U8) | AMD Radeon Graphics, Lucienne, GCN 5 (`1002:164c`), the only card, the boot display | `amdgpu`, Mesa 25.0.7; kernel 6.12.121+deb13; UEFI, Secure Boot off | 0.8.10.1-beta | The desktop works, smooth, with no glitches; composed on the GPU (radeonsi, renoir). |
| [#566](https://github.com/lordbasex/LordOS/issues/566) | Intel UHD Graphics 600, Gemini Lake (`8086:3185`), the only card | `i915`, Mesa 25.0.7; kernel 6.12.122+deb13; UEFI, Secure Boot off | 0.8.10.2-beta | Composed on the GPU (`Mesa Intel(R) UHD Graphics 600 (GLK 2)`). The form says it works with problems: with the display's scale at 80 % or 75 % the text is less clear. Those two sizes draw everything smaller than 100 %, and Linux apps are drawn at 100 % and shrunk, so they look softer (`docs/DISPLAYS.md`, "Below 100 %"); the report doesn't say in which apps. The third Gemini Lake machine (after #153 and #331). |
| [#616](https://github.com/lordbasex/LordOS/issues/616) | AMD Radeon HD 4200, RS880, the chipset's integrated graphics, TeraScale 1 (`1002:9710`), the only card, the boot display | `radeon`, Mesa 25.0.7 (r600); kernel 6.12.122+deb13; legacy BIOS | 0.8.10.4-beta | The desktop works, smooth, with no glitches; composed on the GPU (`AMD RS880`). VLC sometimes freezes playing .mkv videos: no log and no separate issue yet. The oldest AMD graphics reported. |

## Machines named in other issues

Thirteen more machines appear in bug reports and requests without a report in them. They carry less data (no
compatibility rows), so they count in the comparison only for what the issue states; "not given" means the issue does
not say. Two other issues are about machines already above: [#132](https://github.com/lordbasex/LordOS/issues/132)
(the K84L of #149) and [#60](https://github.com/lordbasex/LordOS/issues/60) (the Chuwi Hi12 of #137's reporter).

| Issue | Machine | Kind | CPU | GPU (driver) | Install | LordOS | What happened |
|---|---|---|---|---|---|---|---|
| [#2](https://github.com/lordbasex/LordOS/issues/2) | Apple MacBook Pro (2012) | laptop | Intel, Ivy Bridge (model not given) | not given | live USB | 0.8.8 | The pointer kept jumping to the middle of the screen: the `applesmc` motion sensor reports absolute X and Y and was taken for a pointer. Fixed in 0.8.8; the reporter then wrote that everything works. |
| [#3](https://github.com/lordbasex/LordOS/issues/3), [#8](https://github.com/lordbasex/LordOS/issues/8), [#12](https://github.com/lordbasex/LordOS/issues/12), [#14](https://github.com/lordbasex/LordOS/issues/14), [#21](https://github.com/lordbasex/LordOS/issues/21), [#23](https://github.com/lordbasex/LordOS/issues/23), [#78](https://github.com/lordbasex/LordOS/issues/78) | Apple MacBookPro12,1 (early 2015; a second unit, not #155's) | laptop | Intel Core i5-5257U, Broadwell | Intel Iris Graphics 6100 (i915) | installed | 0.8.8 to 0.8.8.7 | Broadcom BCM43602 Wi-Fi works with `firmware-brcm80211`, on the ISO since 0.8.8 (#3); Wi-Fi turned off after each reboot, fixed in 0.8.8 and confirmed (#8); volume, brightness and keyboard light keys with the French Mac layout, added in 0.8.8 and confirmed (#12); Wi-Fi stuck after waking from sleep, handled since 0.8.8.3 by a check and reconnect on wake (#14); the camera works with `facetimehd` built by hand (#21); the QuietComfort 35 headset paired but stayed silent until 0.8.8.7, confirmed (#78). |
| [#40](https://github.com/lordbasex/LordOS/issues/40), [#57](https://github.com/lordbasex/LordOS/issues/57), [#94](https://github.com/lordbasex/LordOS/issues/94) | HP ZBook 17 G2 | laptop | Intel Core i7-4710MQ, 8 threads, Haswell | AMD FirePro W6150M / Radeon R9 M280X, Bonaire, GCN 2 (kernel `radeon`, Mesa radeonsi) | `install.sh` over Debian 13 | 0.8.8.4 to 0.8.8.6 | GPU composition. The pointer was squashed with coloured dots under it, the same cursor-plane size bug as the RX 580's; fixed in 0.8.8.6 and confirmed. One of the two machines on the `radeon` kernel driver (with #221) and the only report of installing over an existing Debian. |
| [#67](https://github.com/lordbasex/LordOS/issues/67) | Dell Latitude 7480 (a second unit, not #42's) | laptop | Intel 7th generation Core (model not given) | Intel HD Graphics 620 (i915, as in #42) | installed | 0.8.8.5 to 0.8.8.6 | The Alps I2C touchpad ignored one-finger motion and taps (its driver reports pressures above its own range, read as a palm), and the Caps Lock light never lit. Both fixed in 0.8.8.6 and confirmed. |
| [#54](https://github.com/lordbasex/LordOS/issues/54) | Dell Latitude 5289 | 2-in-1 | Intel Core i7-7600U, Kaby Lake | Intel HD Graphics 620 (i915) | installed | 0.8.8.4 | Same Alps touchpad problem as #67, fixed in 0.8.8.6; the reporter has not confirmed. Its Wacom touchscreen and a USB keyboard and mouse were detected. |
| [#47](https://github.com/lordbasex/LordOS/issues/47) | HP laptop with a 15.3" 3840×2160 panel (model not given) | laptop | not given | not given | not given | 0.8.8 | 200 % was the largest scale. Up to 300 % since 0.8.8.6, with the pointer following the scale; the reporter had already run 300 % with a rebuilt `lord-server`. The only 4K panel reported. |
| [#97](https://github.com/lordbasex/LordOS/issues/97), [#98](https://github.com/lordbasex/LordOS/issues/98) | Lenovo ThinkPad (model not given) with an external DisplayPort monitor | laptop | not given | not given | not given | 0.8.8 to 0.8.8.8 | Closing the lid left the internal panel on; since 0.8.8.8 it turns off and its windows move to the external display, confirmed (#97). The screenshot area selection is offset across the two displays (#98, open; not seen on #136's MacBook with one external monitor). |
| [#106](https://github.com/lordbasex/LordOS/issues/106) | Lenovo ideapad 320-15IKB (80YH) with a 24" 1920×1080 monitor | laptop | Intel Core i7-7500U, 4 threads, Kaby Lake | Intel HD Graphics 620 (i915) | installed | 0.8.8 | The Intel Wireless-AC 3165 had its driver loaded but was blocked; the laptop's wireless key turned it on, and then it worked. Settings → Network's switch can't lift a hardware block. |
| [#127](https://github.com/lordbasex/LordOS/issues/127) | Tablet PC (model not given) | tablet | not given | not given | not given | 0.8.8.7 | The on-screen keyboard can't type into the administrator password prompt. That is on purpose: the prompt only takes keys from a physical keyboard, so no program in the session can type the password. |
| [#153](https://github.com/lordbasex/LordOS/issues/153) | ASUS (model not given), 2 GB of memory | not given | Intel Celeron N4000, Gemini Lake | Intel UHD Graphics 600 (i915) | installed | 0.8.8 | Smooth on a low-end machine, about 400 MB of memory in use when idle, PPSSPP without tearing. Open: the Caps Lock light stays off (LordOS writes the keyboard lights since 0.8.8.6; the exact version and a log are missing), and there is no on-screen indicator when the volume keys change the volume. |
| [#157](https://github.com/lordbasex/LordOS/issues/157) | Dell Latitude 5590 | laptop | Intel Core i7-8650U, 8 threads, Kaby Lake R | Intel UHD Graphics 620 (i915) | installed | 0.8.8.8 | Steam no longer opens after the upgrade (open; a software problem, the system report itself is clean). |
| [#159](https://github.com/lordbasex/LordOS/issues/159) | Desktop PC, two monitors (2560×1440 and 1920×1080, both 120 Hz) | desktop (the reporter's main PC) | AMD Ryzen 7 7800X3D | AMD Radeon RX 7800 XT, RDNA 3 (amdgpu) | not given | 0.8.8 | Runs as a daily test machine. Open: dragging a window is sometimes less smooth than 120 Hz and its text blurry, then recovers by itself; the Logitech MX Master 2S's back and forward buttons did nothing (lord-server passed only the left, middle and right buttons; fixed in 0.8.8.9, untested on the reporter's mouse); AppImages start from a terminal but not from Files (Files no longer opens them in TextEdit); some GTK4 dropdowns freeze on native Wayland and work under Xwayland; a polkit agent fails with "No session for pid". |
| [#400](https://github.com/lordbasex/LordOS/issues/400) | Laptop (model not given) | laptop | Intel Core i7-6500U, Skylake | the CPU's integrated graphics, and an AMD Radeon R5, 4 GB, the second GPU (model not given) | not given | 0.8.9.4 | A graphics card report sent without the report's text. The desktop is smooth on the integrated graphics; the reporter asks for apps to use the AMD card too, as Windows does. Using the second GPU is followed in [#652](https://github.com/lordbasex/LordOS/issues/652). |

### Virtual machines

| Issue | Hypervisor | LordOS | What happened |
|---|---|---|---|
| [#9](https://github.com/lordbasex/LordOS/issues/9) | VirtualBox 7.2 | 0.8.7 to 0.8.8 | The desktop never appeared with VirtualBox's default VMSVGA adapter. Since 0.8.8, VMSVGA, VBoxSVGA and VBoxVGA reach the desktop with BIOS and EFI (tested by the maintainer), and a ready-made OVA is published. |
| [#92](https://github.com/lordbasex/LordOS/issues/92) | VirtualBox 7.2 on an AMD Ryzen 7 7840HS host | 0.8.8 | The Guest Additions CD was not shown: optical drives were left out. Since 0.8.8.7 an inserted disc is announced and opens read-only in Files. |
| [#76](https://github.com/lordbasex/LordOS/issues/76) | VMware | 0.8.8 | Copy and paste between guest and host: VMware's agent is an X11-only GTK program; 0.8.8.7 lets it start under Xwayland, which covers part of it. Open. |
| [#140](https://github.com/lordbasex/LordOS/issues/140) | QEMU/KVM (libvirt, virtio-vga) | development | `systemctl restart lordos` fails with systemd 258 or later while sessions are alive; the reporter reproduced it on bare metal too. Open. |
| [#366](https://github.com/lordbasex/LordOS/issues/366) | VirtualBox (VMSVGA, `vmwgfx`) on an AMD Ryzen 9 5900XT host, 8 threads and 46 GB given to the guest | 0.8.10-beta | A hardware report file, accepted into the catalogue: storage, Ethernet (`e1000`), audio and isolation work; GPU *limits* (composed on the CPU, `llvmpipe`) and display *limits* (the virtual screen has no EDID); suspend unchecked. Upgraded in place inside VirtualBox. Open: SMB shared folders (from a Windows PC) don't open from Files, as a guest or with a user name and password, while Kubuntu reaches them (as on the same person's K72F, #230); followed in [#390](https://github.com/lordbasex/LordOS/issues/390), and working for the reporter on 0.8.10.3. **0.8.10.3-beta** ([#607](https://github.com/lordbasex/LordOS/issues/607), 2026-12-23): a second report of the same virtual machine, not in the catalogue because its report file didn't come: the page attached holds #366's report again, and the other file is a LordBench result alone (full, on `llvmpipe`). Its form gives the same rows as #366. |

## Comparison

All 48 physical machines: the maintainer's PC, the twenty-two with a report's data (#149 is incomplete, but its data is readable), the thirteen from other issues and the twelve graphics card reports #235, #274, #276, #278, #283, #317, #331, #346, #457, #489, #566 and #616 (their cards only; #273, #277, #284 and #560 come from the machines of #274, #278, #272 and #559, and #485 and #486 repeat #489). A count of "not given" means the issue does not say. Virtual machines are
counted apart.

**By GPU vendor and model family**

| Vendor | Machines | Families (count) | What is known |
|---|---|---|---|
| Intel (i915) | 28 | 4 Series G41, Eaglelake (1, #343), Ironlake (1), Sandy Bridge HD 2000 (1) and HD 3000 (2, #487 and #694), Haswell Crystal Well (1), Broadwell Iris 6100 (2), Skylake (2: HD 520, #278, and the i7-6500U of #400, a hybrid laptop with an AMD Radeon R5), Kaby Lake HD 620 (4), Kaby Lake R and Whiskey Lake UHD 620 (2), Comet Lake-U UHD (1, #406), Tiger Lake-LP Iris Xe (1, #272; its graphics card report #284 composes on the GPU), Tiger Lake-H UHD (1, #274, a hybrid laptop whose GTX 1650 Mobile doesn't draw the desktop), Raptor Lake-P Iris Xe (2, #249 and #346), Cherry Trail Atom (3, the latest #351), Braswell Celeron (1, #245), Gemini Lake UHD 600 (3, #153, #331 and #566) | GPU composition works on every one that says, but the two with a rotated display. Two reports of lag, neither with details or a measurement: a Raptor Lake-P Iris Xe (#346) and the G41 with a busy window (#343). The only GPU *limits* are two rotated displays, which LordOS composes on the CPU by design: a tablet panel (#135) and a laptop with a ScreenPad (#406). One report of DMC firmware lockups on HD 620 with `firmware-intel-graphics`, worked around with `i915.enable_dc=0` (#42). |
| AMD | 8 | TeraScale 1, RS880 chipset graphics (1, Radeon HD 4200 on the `radeon` kernel driver, #616), TeraScale 2, Cedar (1, Radeon HD 5450 on the `radeon` kernel driver and Mesa r600, #221), GCN 2, Bonaire (1, FirePro W6150M on the `radeon` kernel driver), GCN 4, Polaris (1, RX 580), GCN 5, Lucienne (1, the integrated graphics of a Ryzen 5 5500U, #559), RDNA 3 (1, RX 7800 XT), RDNA 3.5, Strix (1, Radeon 890M, integrated, #658), RDNA 4 (1, RX 9060 XT); also a Radeon R5, the second GPU of #400's hybrid laptop (counted under Intel; model not given) | All compose on the GPU. The cursor-plane size fix (0.8.8.6) came from the RX 580 and also fixed the FirePro; the RX 580 brought the login-screen and display hand-off fixes. Open on the RX 7800 XT: uneven window drag at 120 Hz (#159); on Lucienne: a slight flicker while scrolling (#463, no video of it). |
| NVIDIA | 7 | Tesla, GeForce 8300 chipset graphics (1, #415, `nouveau`) and GeForce 210, GT218 (1, #457, `nouveau`); Kepler, GT 730 (1, #283, the free `nouveau` driver) and GTX 650, GK107 (1, #489, `nouveau`); Pascal, GTX 1070 (1, #276, the proprietary driver 580.196.11); Ampere, RTX 3060 (1, #171, the proprietary driver); Blackwell, RTX 5070 Ti (1, #235, NVIDIA's open kernel modules 620.73.04); also Turing, GTX 1650 Mobile, the second GPU of #274's hybrid laptop (counted under Intel; 550.163.01), and Fermi, GT 540M, the second GPU of #487's hybrid laptop (counted under Intel; no driver bound), and Ampere, RTX 3060 Mobile, the second GPU of #317's (counted under "Not given"; no driver bound) | All seven reach the desktop. On Mesa's `nouveau` four compose on the GPU or work smoothly: #283's GT 730, the first report on the free driver, #489's GTX 650 and #415's GeForce 8300 compose on the GPU, and #457's GeForce 210 is smooth (its report doesn't say how the session was composed). #171's GPU is *limits* (on 0.8.8.9, lord-server got no GPU context from NVIDIA's driver and composed on the CPU); #276's desktop is composed on the GPU with NVIDIA's OpenGL ES, smooth; #235's desktop is smooth, and its report doesn't say how it was composed. Monitor → GPU's NVIDIA numbers don't find NVML from Debian's own packages yet (#273). Mesa's NVK is included and untested. |
| Not given | 5 | MacBook Pro 2012, HP 4K laptop, ThinkPad, tablet PC, the hybrid laptop of #317 | Reached the desktop; the issues are about input, scale, displays and #317's NVIDIA card. |

**By CPU**

| Vendor | Machines | Generations (count) |
|---|---|---|
| Intel | 27 | Penryn, Core 2 Quad Q9550 (1, #343); Westmere, Pentium P6200 (1); Sandy Bridge (3, the latest an i3-2310M, #487, and an i5-2557M, #694); Ivy Bridge (1); Haswell (2); Broadwell (2); Skylake, i7-6500U (1, #400); Kaby Lake (4); Kaby Lake R (1); Whiskey Lake (1); Comet Lake (2: i9-10900 and i5-10210U, #406); Tiger Lake, i5-1135G7 (1, #272); Alder Lake, i9-12900F (1); Raptor Lake, i9-13900H (1); Cherry Trail Atom (3); Braswell Celeron N3050 (1); Gemini Lake Celeron (1) |
| AMD | 6 | K8, Athlon 64 X2 5200+ (1, #415); K10 Llano, A4-3400 APU (1); Zen 2, Ryzen 5 5500U (1, #559); Zen 3, Ryzen 7 5700X (1); Zen 4, Ryzen 7 7800X3D (1); Zen 5, Ryzen AI 9 HX 370 (1, #658) |
| Not given | 15 | HP 4K laptop, ThinkPad, tablet PC, the computers of the graphics card reports #235, #274, #276, #278, #283, #317, #331, #346, #457, #489, #566 and #616 |

All are x86-64. No ARM machine in the issues (the Raspberry Pi 5 is the project's own reference machine,
`docs/RASPBERRY.md`).

**By kind**

| Kind | Machines |
|---|---|
| Laptop | 23 (Apple 5, ASUS 4, Dell 4, HP 3, Lenovo 2, Acer 1, FUTOPIA 1, HUAWEI 1, TUXEDO 1, not named 1) |
| Desktop | 7 (the maintainer's, #156, #159, #171, #221, #343, #415) |
| 2-in-1 | 1 (Dell Latitude 5289) |
| Tablet | 1 (#127, as the reporter says) |
| Reported as desktop | 3 (TECLAST X98Pro, Hampoo HI-122LP: Cherry Trail machines the reporter calls tablets in #131; the Hampoo D2D3_Vi8A1 of #351, a tablet by its touch panel, battery and accelerometer) |
| Not given | 13 (the ASUS with a Celeron N4000, the computers of the graphics card reports #235, #274, #276, #278, #283, #317, #331, #346, #457, #489, #566 and #616; #274's GTX 1650 Mobile and #317's RTX 3060 Mobile are laptop parts) |

**By install and boot medium**

| How | Machines |
|---|---|
| Installed, internal disk (from the report file) | 15 (fourteen reports and the maintainer's; #221 and #487 on a mechanical disk) |
| Installed, eMMC (from the report file) | 4 (#135, #137, #245, #351) |
| Installed, USB drive (from the report data) | 3 (#171, #343, #406) |
| Installed, medium not in the issue | 7 (one of them, the ZBook, with `install.sh` over an existing Debian 13) |
| Live USB | 2 (MacBook Pro 2012; #415, the first report file made in a live session) |
| Not given | 17 (twelve of them graphics card reports, which don't say) |

**By LordOS version** (the latest version each machine was reported on)

| Version | Machines |
|---|---|
| 0.8.8.4 | 2 |
| 0.8.8 (as written in the issue) | 5 |
| 0.8.8.6 | 2 |
| 0.8.8.7 | 6 |
| 0.8.8.8 | 6 (the maintainer's among them) |
| 0.8.8.9 | 1 (#171; #224's file is the same 0.8.8.9 capture) |
| 0.8.9-beta | 2 (#351, #415) |
| 0.8.9.4 | 2 (#221, #400) |
| 0.8.9.5-beta | 4 (#105's laptop, in #230 after #212 on 0.8.9.2; #235; #245; #276) |
| 0.8.9.6-beta | 1 (#249) |
| 0.8.9.6.1-beta | 4 (#272's laptop, in #284 after 0.8.9-beta; #274; #278; #283) |
| 0.8.9.6.3-beta | 4 (#317, #331, #343, #346) |
| 0.8.10.1-beta | 5 (#406, #457, #487, #489, #559) |
| 0.8.10.2-beta | 1 (#566) |
| 0.8.10.4-beta | 3 (#616, #658, #694) |

**What works**, each from at least one report: GPU composition on Intel graphics from 2008 (a G41, #343) and 2010 (Ironlake) to 2019 (Whiskey
Lake), on Skylake's HD 520 (#278), on Tiger Lake's Iris Xe and UHD (#272 and #284, #274), on 2023's Raptor Lake Iris Xe (#249) and on Cherry Trail, Braswell and Gemini Lake, and on eight AMD generations from TeraScale 1 (a Radeon HD 4200 on `radeon`
and r600, #616) to RDNA 4, two of them integrated in the CPU (Lucienne, #559, and the Radeon 890M, #658); three monitors with DisplayPort (the RX 580), two monitors at 120 Hz (the RX 7800 XT), a
laptop with an external monitor (four reports, the latest the K72F's Dell on HDMI, #212); a 2011 Llano desktop with a
mechanical disk and legacy BIOS boot, fast and stable (#221);
a 15.3" 4K laptop panel at 300 %; Alps I2C touchpads (since 0.8.8.6) and Apple trackpads; automatic rotation and the
touchscreen on Cherry Trail tablets; Wi-Fi on Broadcom BCM43602 and BCM43224 (#694), Intel 3165 and 8265 and Raptor Lake's CNVi (#249); a Bluetooth headset on three
laptops; the volume, brightness and keyboard light keys on two MacBook Pros; a 2 GB Celeron N4000 laptop, smooth; a
2 GB Celeron N3050 laptop booting from eMMC with every component working (#245); an RTX 5070 Ti on NVIDIA's open
kernel modules, smooth (#235); a GTX 1070 on NVIDIA's proprietary driver composing the desktop on the GPU, smooth, on a
Liquorix kernel (#276); a hybrid laptop drawing on its Intel GPU next to an NVIDIA card on the proprietary driver (#274); a GT 730 (Kepler) on the
free `nouveau` driver composing the desktop on the GPU, smooth (#283); a 2008 Core 2 Quad desktop on its G41 graphics,
started through legacy BIOS from a USB storage device, with a 1080p monitor on VGA (#343); games on a Gemini Lake UHD 600 (#331); a GTX 650 (Kepler, #489), a GeForce 210 (Tesla, #457) and a GeForce 8300's chipset graphics (#415, an Athlon 64 X2 desktop in a live session, on a 4K TV at 1080p) on `nouveau`, smooth; a 2011 Sandy Bridge laptop with every component working, on a mechanical disk (#487), and a 2011 MacBook Air, the same (#694); two AMD laptops with integrated graphics, a Ryzen 5 5500U (#559) and a Ryzen AI 9 HX 370 at 200 % on a 2880×1800 panel (#658), with every component working; an ASUS ScreenPad as a touchpad and a second screen (#406).

**Fixed and confirmed by the person who reported it**: #2 (MacBook Pro 2012 pointer), #8 (Wi-Fi after reboot), #12
(media keys, by two people), #57 (squashed pointer on the FirePro), #60 (rotation on the Chuwi Hi12), #67 (Alps
touchpad and Caps Lock light), #78 (Bluetooth headset, on three machines), #97 (lid with an external monitor), #106
(Wi-Fi, after the wireless key).

**Known problems, open**: Cherry Trail tablets' audio and charging, which need a driver or a fix by hand (the sound firmware is on the images since 0.8.10), the Chipone ICN8505 touchscreen of the Hampoo D2D3_Vi8A1, whose driver Debian 13's kernel doesn't build and whose firmware no Debian package carries (#351), and the Cherry Trail tablets'
buttons (#60, #131; the volume buttons and a power-button hold have a fix in 0.8.8.9, not yet tried on a tablet); DMC lockups on one HD 620 laptop after an Intel firmware update (#42, workaround); no wireless
card visible on the ASUS K84L (#132, below the operating system); the screenshot selection offset on a ThinkPad with
two displays (#98); the Caps Lock light and a volume indicator on an ASUS Celeron N4000 (#153); window drag
smoothness at 120 Hz, AppImages from Files, GTK4 dropdowns on native Wayland and polkit agents on a Ryzen and RX 7800 XT
desktop (#159; its mouse back and forward buttons have a fix in 0.8.8.9, not yet confirmed there); Steam on a Latitude 5590 (#157); the FaceTime HD camera, which needs a
driver LordOS can't ship (#21); the Fn brightness keys on the Acer Aspire R3-131T (#245) and the Dell Inspiron 15 3511 (#272, #298: keys that come only from the ACPI "Video Bus", read since 0.8.9.6.3, not yet confirmed there); network computers shown in
Files but not opening on the ASUS K72F, which a Kubuntu session on the same machine reaches (#230), and menus in
MuseScore and Arduino there (#209); the `nouveau` module loaded next to NVIDIA's driver on the RTX 5070 Ti (#235: not
bound to the card, which is on `nvidia` and works, but NVIDIA's packages should keep `nouveau` from loading at all;
whether their blacklist reached that kernel's initramfs is to ask, `docs/NVIDIA-PLAN.md`, A.4); no sound from the
HUAWEI CREFG-XX, whose Sound Open Firmware card is found (#249; no separate issue yet), and its fingerprint reader,
which LordOS doesn't use for sign-in (#249); the brightness keys on the Dell Inspiron 15 3511 (#272; no separate issue
yet); Monitor → GPU's NVIDIA numbers, which don't find `libnvidia-ml.so.1` where Debian's own NVIDIA packages put it
(#273, on #274's laptop); problems the form of #274 mentions without naming them; and, in #276's thread, third-party
apps (Chrome, Firefox, Discord, web apps, VNC) whose windows don't show on a GTX 960 and an RTX 3070 Ti after the
proprietary driver 550.163.01 is installed, but do on nouveau (no separate issue yet); lag, said without details or a
measurement, on a Raptor Lake-P Iris Xe (#346) and, when switching while one window is busy, on a Core 2 Quad with
G41 graphics that runs from a USB 2.0 storage device (#343); a computer that crashed while it was updated to
0.8.9.6.3 on Gemini Lake, with the update in place at the next start (#331, no log); SMB shared folders that don't open
from Files in a VirtualBox guest (#366, as on the same person's K72F, #230; followed in #390, and working for the reporter on 0.8.10.3); drag and drop in the Qt 5 and Qt 6 test
clients on native Wayland on the ASUS K53SV (#487, the toolkits section); the window size and fullscreen checks of some test clients
under Xwayland on the FUTOPIA NU14U8 (#559, the same section); the GT 540M of the K53SV, on the PCI bus
with no driver bound (#487, not asked yet), and the RTX 3060 Mobile of a hybrid laptop, the same (#317, no logs); Chromium without a
window while a ZenBook's ScreenPad is rotated, and no way to turn the ScreenPad off (#406); a slight flicker while scrolling (#463) and
the battery life (#561) on the NU14U8 laptop of #559; VLC freezing at times with .mkv videos on a Radeon HD 4200 (#616, no log); and apps that
can't use a hybrid laptop's AMD card (#400, followed in #652). Monitor → GPU's "noDriver" warning for a card on `nouveau` (#457) is fixed in
0.8.10.3.

**Untested combinations**: NVIDIA cards other than a GTX 1070 (#276), an RTX 3060 (#171) and a GTX 1650 Mobile (#274, not
drawing the desktop) on the proprietary driver and an RTX 5070 Ti on the open kernel modules (#235), `nouveau` on cards other than a GT 730
(#283), a GTX 650 (#489), a GeForce 210 (#457) and a GeForce 8300 (#415), and NVK on any; AMD integrated graphics (APUs) other than a Ryzen 5 5500U's (#559) and a Radeon 890M (#658) (a Radeon 780M only as a
virtual machine's host, #92; #221's A4-3400 APU draws through its HD 5450 card, and only the card shows in the report); Intel Arc, Ice Lake and Alder Lake integrated graphics (#171's Alder Lake has no integrated GPU) and Intel graphics
newer than Raptor Lake (#249); a hybrid laptop's second GPU running apps or drawing the desktop (#274 draws on its Intel GPU); DisplayPort MST hubs; 4K and HiDPI external monitors; suspend and resume
(unchecked in every report file; only #14's Wi-Fi after waking is reported); ARM machines other than the reference
Raspberry Pi 5.

## Toolkits (the optional "toolkits" section, since 0.8.9.6.2)

Since the toolkit audit (docs/TOOLKIT-AUDIT.md), a report can also say how GTK 3, GTK 4, Qt 5, Qt 6 and a plain X11
client did on that machine. It is optional and off by default: System Information → Report → Share on GitHub →
**Include framework compatibility** uses `lordos-testbench --toolkits`' result from the last day, or opens the audit
in a Terminal window and waits for a new one. Its **Watch the tests** box runs it again in the Test Bench's
Frameworks screen instead, where each harness's window and every check can be followed (docs/TOOLKIT-AUDIT.md, "Show
mode"); the saved result and what the report takes from it are the same. The first accepted report with it is #487
(ASUS K53SV, 0.8.10.1-beta): 98.6 % overall, every combination at 100 % but Qt 5 and Qt 6 on native Wayland (93.4 % and
94 %, drag and drop failed in both).

- **What it carries** (`apps/sysinfo/hwreport.schema.json`, `$defs/toolkits`): `v` 1, the day it ran, the global
  score, how many combinations ran, and per combination (at most 9) its id, status, fatal word, toolkit version,
  the backend it saw, score, points, total, skipped count, milliseconds, the failed and skipped check ids, the
  protocol counts (globals bound and failed, binds outside the table, errors, unattributed errors) and the
  recommended variable (`GDK_BACKEND=x11` or `QT_QPA_PLATFORM=xcb`). An optional `detail` may hold at most 80
  printable ASCII characters without `/`; the audit itself never writes one.
- **How it is built** (`apps/sysinfo/toolkits.js`): from the saved file, keeping only known ids and numbers, then
  picked through the schema like the rest of the report. A hand-edited saved file can't put text into a report.
- **The report stays format 1.** Without the tick the key is absent, so such a report is exactly what older
  checkers know.
- **The workflow** (`tools/hwreport/lib.mjs`): the schema's lists (9 combinations, 6 statuses, the fatal words,
  the 14 shared check ids and `global.<interface>` for the 48 globals of the protocol table), the privacy scan over
  every string, two plausibility flags (`toolkits-date`, a day in the future; `toolkit-score`, a score that isn't
  its points), a "Toolkits" row in the comment, and the labels `toolkit:<combination>-fail` for a combination that
  crashed or scored under 80 % (docs/RELEASING.md lists all 42 labels).
- **lordos.org/hardware** shows each machine's scores under its card when its report has them.
- **The signed snapshot** keeps `lordos-hwsnapshot` version 1. `server/src/sysreport/hwsnap.c` accepts an optional
  `toolkits` field (per combination and LordOS version: reports, failures, mean score), checked as strictly as the
  devices, and `apps/sysinfo/community.js` ignores it. `tools/hwreport/catalog.mjs` writes it only with
  `--toolkits`: the readers of 0.8.9.6.1 and older accept exactly five fields and `lordos-hwdata` reaches them
  between releases, so the default snapshot stays in that shape (`build/hwsnap-test` and
  `tests/hwreport_test.mjs` check it against the old reader's rule). Turn it on once no supported release reads
  the snapshot with the old check.

## Version numbers (three to five parts)

LordOS's version has five parts since 0.8.9.6.1 (0.8.9.6.3-beta). Until 2026-12-04 the report's schema
(`apps/sysinfo/hwreport.schema.json` `$defs/version`), the catalogue (`tools/hwreport/catalog.mjs`) and the snapshot's
reader (`server/src/sysreport/hwsnap.c` `is_version`) took three or four, so the workflow labelled every report made
on 0.8.9.6.1 or later `report:invalid` (#343 was the first one seen). Now:

- **A report** may name a version of three, four or five parts, with the same optional suffix as before (`-beta`).
  The workflow on GitHub uses the schema of the default branch, so reports are accepted there once this is merged;
  nothing changes on the computers that make them.
- **lordos.org/hardware** shows each report's full version.
- **The signed snapshot keeps four parts at most**: a report made on 0.8.9.6.3 is filed with its release, 0.8.9.6
  (`catalog.mjs` `snapVersion`). The reader in LordOS 0.8.9.6.3 and older refuses the whole snapshot if any entry
  names a five-part version, and `lordos-hwdata` reaches those systems between releases; with four parts they read
  the new snapshot as before. Their Compatibility panel already compared on the first four parts of the running
  version (`apps/sysinfo/community.js`), so an installed 0.8.9.6.3 shows the reports of 0.8.9.6, 0.8.9.6.1, 0.8.9.6.2
  and 0.8.9.6.3 together as its own.
- **The reader takes five parts since 0.8.10** (`is_version`: three to five), and the panel adds up the rows of
  one release if a snapshot ever carries several of its patches. The snapshot can write five parts once no supported
  release reads it with the old check: the same rule as the `toolkits` field above.

Tests: `tests/hwreport_test.mjs` (versions of two to six parts, a five-part report through the checker, the snapshot
filed under four parts and accepted by the old reader's rule, the panel on 0.8.9.6.3) and `build/hwsnap-test`.

## Thanks

Thank you to everyone who took the time to report how LordOS runs on their machine, and to those who came back to
confirm that a fix works:

- [ootada](https://github.com/ootada): #42, #43
- [F-iatt](https://github.com/F-iatt): #105, #212, #230, #366, #607
- [pct06](https://github.com/pct06): #129 and the MacBook Pro threads #3, #8, #12, #14, #21, #23, #78; confirmed #8,
  #12 and #78
- [Touchgg](https://github.com/Touchgg): #135, #137, #351, #60, #131; confirmed #60
- [wfxdesign](https://github.com/wfxdesign): #136, #25; confirmed #12 and #78 on a second MacBook Pro, tested #97 and
  #98 on it
- [brokochan](https://github.com/brokochan): #149, #132
- [MacNB](https://github.com/MacNB): #155, #21
- [toulzemaurice-blip](https://github.com/toulzemaurice-blip): #156
- [Diegossa2](https://github.com/Diegossa2): #171, #224
- [javiernocito-tech](https://github.com/javiernocito-tech): #221
- [kessbarrasa](https://github.com/kessbarrasa): #245
- [altikardes](https://github.com/altikardes): #249, #179
- [chevro](https://github.com/chevro): #235
- [f0liboni](https://github.com/f0liboni): #272, #284
- [drajat045-oss](https://github.com/drajat045-oss): #273, #274
- [andini44](https://github.com/andini44): #276
- [asetostado-hub](https://github.com/asetostado-hub): #277, #278
- [asepnoerjaman](https://github.com/asepnoerjaman): #283
- [muryllo1234](https://github.com/muryllo1234): #331
- [chethavani](https://github.com/chethavani): #343
- [powerxedits7567-png](https://github.com/powerxedits7567-png): #346
- [Sussy-Ketchup](https://github.com/Sussy-Ketchup): #415
- [hafizhnashryl-ops](https://github.com/hafizhnashryl-ops): #457
- [lgasnier](https://github.com/lgasnier): #487
- [gonzalolopezsanz2026-hub](https://github.com/gonzalolopezsanz2026-hub): #485, #486, #489
- [whalesofarbbnb](https://github.com/whalesofarbbnb): #317
- [amalsabdullah100-byte](https://github.com/amalsabdullah100-byte): #400
- [igyenes](https://github.com/igyenes): #406
- [Hiddenleaf07](https://github.com/Hiddenleaf07): #463, #559, #560, #561
- [Asep4774](https://github.com/Asep4774): #566
- [leonardopdua3-glitch](https://github.com/leonardopdua3-glitch): #616
- [elsibaer](https://github.com/elsibaer): #658
- [Peps-Dafina](https://github.com/Peps-Dafina): #694
- [Kazukighost](https://github.com/Kazukighost): #2; confirmed
- [pccasto](https://github.com/pccasto): #40, #57, #94; confirmed #57
- [rengesh2000](https://github.com/rengesh2000): #67; confirmed
- [pierluigi65](https://github.com/pierluigi65): #54
- [bilind](https://github.com/bilind): #47
- [edwardmfho](https://github.com/edwardmfho): #97, #98; confirmed #97
- [sousair185](https://github.com/sousair185): #106; confirmed
- [ikmayonimuhammad](https://github.com/ikmayonimuhammad): #127
- [Gemasyaputra](https://github.com/Gemasyaputra): #153
- [JrocMD](https://github.com/JrocMD): #157
- [getsugah](https://github.com/getsugah): #159
- [axaratechnologies-cmd](https://github.com/axaratechnologies-cmd): #9
- [unikitty37](https://github.com/unikitty37): #92
- [ket000](https://github.com/ket000): #76
- [Kiisanz](https://github.com/Kiisanz): #140
