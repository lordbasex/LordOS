<!-- DRAFT: not published. Awaiting the maintainer's approval (gpus.meta.json). -->

Which graphics cards LordOS runs on, who checked it and how. NVIDIA support is **experimental and verified by the
community**: we don't own every card, so your compatibility reports are how a model gets verified.

## Status

| Status | What it means |
|---|---|
| ✓ **Verified** | The LordOS team tested it on its own hardware with this release line. |
| ✓ **Community-verified** | At least two independent compatibility reports agree, and the team reviewed them. |
| ◐ **Experimental** | One report or none: it may work, nobody has confirmed it yet. Every NVIDIA card starts here. |
| ✗ **Not working** | Reported broken, with an open issue. |

## Tested cards

| Card | Kernel driver | What was tested | Status | Checked by |
|---|---|---|---|---|
| AMD Radeon RX 580 (Polaris, Ellesmere) | `amdgpu`, Mesa `radeonsi` | Desktop composed on the GPU, two DisplayPort monitors, Vulkan (RADV) | ✓ Verified | LordOS team |
| Intel UHD Graphics 630 (Comet Lake) | `i915` with GVT-g | Shared with Machines as a virtual GPU (GVT-g), next to the RX 580 drawing the desktop | ✓ Verified | LordOS team |
| NVIDIA GeForce RTX 3060 (GA106) | `nvidia` (the proprietary driver) | The desktop works, composed on the CPU: on LordOS 0.8.8.9 the GPU start got no GL context from this driver | ◐ Experimental | One community report ([#171](https://github.com/lordbasex/LordOS/issues/171)) |
| NVIDIA GeForce RTX 5070 Ti 16 GB (GB203) | `nvidia` 620.73.04 (NVIDIA's open kernel modules) | The desktop works, smooth, with no tearing or glitches; the report doesn't say whether it was composed on the GPU or the CPU. CUDA's libraries were installed and llama.cpp ran on it | ◐ Experimental | One community report ([#235](https://github.com/lordbasex/LordOS/issues/235)) |
| Intel HD Graphics 520 (Skylake GT2) | `i915`, Mesa `iris` | The desktop works, smooth, with no glitches, composed on the GPU | ◐ Experimental | One community report ([#278](https://github.com/lordbasex/LordOS/issues/278)) |
| Intel UHD Graphics (Tiger Lake-H GT1) | `i915`, Mesa `iris` | Draws the desktop, composed on the GPU, on a laptop with a second, NVIDIA GPU; the report says it works with problems it doesn't name | ◐ Experimental | One community report ([#274](https://github.com/lordbasex/LordOS/issues/274)) |
| NVIDIA GeForce GTX 1070 (GP104) | `nvidia` 580.196.11 (the proprietary driver) | The desktop works, smooth, with no glitches, composed on the GPU with NVIDIA's OpenGL ES; video playback | ◐ Experimental | One community report ([#276](https://github.com/lordbasex/LordOS/issues/276)) |
| NVIDIA GeForce GTX 1650 Mobile / Max-Q (TU117M) | `nvidia` 550.163.01 (the proprietary driver, Debian's packages) | The second GPU of a hybrid laptop, next to the Intel card that draws the desktop. Monitor → GPU didn't show its numbers: it doesn't yet find NVML where Debian's packages put it | ◐ Experimental | One community report ([#274](https://github.com/lordbasex/LordOS/issues/274), [#273](https://github.com/lordbasex/LordOS/issues/273)) |
| NVIDIA GeForce GT 730 (GK208B, Kepler) | `nouveau`, Mesa | The desktop works, smooth, with no glitches, composed on the GPU (`NV106`); the first report on the free driver | ◐ Experimental | One community report ([#283](https://github.com/lordbasex/LordOS/issues/283)) |
| Intel Iris Xe Graphics (Tiger Lake-LP GT2) | `i915`, Mesa `iris` | The desktop works, smooth, with no glitches, composed on the GPU (a Dell Inspiron 15 3511, also in [#272](https://github.com/lordbasex/LordOS/issues/272)) | ◐ Experimental | One community report ([#284](https://github.com/lordbasex/LordOS/issues/284)) |
| Intel UHD Graphics 600 (Gemini Lake) | `i915`, Mesa `iris` | The desktop works, smooth, with no glitches, composed on the GPU; games were tried. A second report, also composed on the GPU, says the text is less clear with the display at 80 % or 75 % | ◐ Experimental | Two community reports ([#331](https://github.com/lordbasex/LordOS/issues/331), [#566](https://github.com/lordbasex/LordOS/issues/566)) |
| Intel Iris Xe Graphics (Raptor Lake-P) | `i915`, Mesa `iris` | Draws the desktop, composed on the GPU, with Secure Boot on; the report says it works with "quite a bit of lag" and doesn't say where | ◐ Experimental | One community report ([#346](https://github.com/lordbasex/LordOS/issues/346)) |
| AMD Radeon Graphics (Lucienne, integrated in a Ryzen 5 5500U) | `amdgpu`, Mesa `radeonsi` | The desktop works, smooth, with no glitches, composed on the GPU (a FUTOPIA NU14U8, also in [#559](https://github.com/lordbasex/LordOS/issues/559)) | ◐ Experimental | One community report ([#560](https://github.com/lordbasex/LordOS/issues/560)) |
| AMD Radeon HD 4200 (RS880, chipset graphics) | `radeon`, Mesa `r600` | The desktop works, smooth, with no glitches, composed on the GPU; VLC sometimes freezes playing .mkv videos | ◐ Experimental | One community report ([#616](https://github.com/lordbasex/LordOS/issues/616)) |
| NVIDIA GeForce RTX 3060 Mobile / Max-Q (GA106M) | none bound | The second GPU of a hybrid laptop, whose other GPU draws the desktop. No driver was bound to it, and the report has no logs to say why | ◐ Experimental | One community report ([#317](https://github.com/lordbasex/LordOS/issues/317)) |
| NVIDIA GeForce GTX 650 (GK107, Kepler) | `nouveau`, Mesa | The desktop works, smooth, with no glitches, composed on the GPU (`NVE7`); the form ticks AI or compute, but CUDA isn't installed and no compute run is shown | ◐ Experimental | One community report ([#489](https://github.com/lordbasex/LordOS/issues/489), sent three times with [#485](https://github.com/lordbasex/LordOS/issues/485) and [#486](https://github.com/lordbasex/LordOS/issues/486)) |
| NVIDIA GeForce 210 (GT218, Tesla) | `nouveau`, Mesa | The desktop works, smooth, with no glitches; the report was made from the command line, so it doesn't say how the session was composed. NVIDIA's legacy 340 driver isn't in Debian 13 | ◐ Experimental | One community report ([#457](https://github.com/lordbasex/LordOS/issues/457)) |

More Intel and AMD graphics run LordOS in the community's
[hardware reports](https://github.com/lordbasex/LordOS/blob/main/docs/HARDWARE-REPORT.md); this page lists the cards
checked for graphics specifically.

## NVIDIA: what works today

- **The free driver is the default.** Any NVIDIA card shows the desktop on Mesa's `nouveau` driver. Settings →
  Graphics cards marks it *Experimental — not verified on your card model yet*. Two community reports show it composing
  the desktop on the GPU, smooth (a GT 730 and a GTX 650, both Kepler, [#283](https://github.com/lordbasex/LordOS/issues/283), [#489](https://github.com/lordbasex/LordOS/issues/489)), and a third
  says it is smooth on a GeForce 210 (Tesla, [#457](https://github.com/lordbasex/LordOS/issues/457)).
- **NVIDIA's own driver is an opt-in**: Store → For this computer offers it for an NVIDIA card while the free driver
  is in use.
- **The desktop on NVIDIA's driver is experimental.** One community report shows it composed on the GPU, smooth (a GTX
  1070, Pascal, driver 580.196.11, [#276](https://github.com/lordbasex/LordOS/issues/276)); an earlier one, on LordOS
  0.8.8.9, was composed on the CPU because the GPU start got no GL context (an RTX 3060,
  [#171](https://github.com/lordbasex/LordOS/issues/171)); and in #276's thread another person saw some apps' windows
  not show after installing the driver (a GTX 960 and an RTX 3070 Ti on 550.163.01). On the card that draws your
  session, Settings → Graphics cards shows how the desktop is really composed.
- **AI and compute (CUDA)** is planned, not offered by LordOS yet.

## Send a report

1. On LordOS, open **Settings → Graphics cards** and choose **Send a compatibility report**.
2. Read the whole report. It holds technical data only: the cards, their drivers, which one draws the desktop, how the
   screen is composed, Mesa's and NVIDIA's versions, the Vulkan and video drivers installed and Secure Boot. Never
   names, paths in your home folder, serial numbers or addresses.
3. Choose **Open the Form on GitHub**, say what worked and what didn't, and submit it. Without a browser, run
   `lordos-issue --gpu` in Terminal and paste its output into a
   [new graphics report](https://github.com/lordbasex/LordOS/issues/new?template=gpu-report.yml).

## How reports are reviewed

- The team reads every report and checks that its data hangs together (the PCI ids, the driver and its version, which
  card draws the desktop), and asks in the issue when something is missing.
- A model moves to **Community-verified** when two independent reports for the same model and driver family agree;
  a report that something is broken opens a bug and marks the model **Not working** until it is fixed.
- Only the card, its driver and the outcome reach this page, with a link to the public issue. Nothing else is copied.
