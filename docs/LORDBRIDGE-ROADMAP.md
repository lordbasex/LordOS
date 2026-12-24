# LordOS Bridge: roadmap

What comes next for Android in LordOS, in the maintainer's order (2026-12-24). The design is in
[LORDBRIDGE.md](LORDBRIDGE.md). Hours are agent hours, and guesses unless a measurement is named.

## 1. Now

| What | State |
|---|---|
| Android draws on the graphics card | confirmed on an AMD RX 580 on 2026-12-24 (`fix/android-gpu`, PR #624); to be merged |
| Android has network on a Debian with AppArmor | cause found, fix tried on a test machine (launcher 0.0.5); publishing needs the maintainer's yes |
| Image b27: games that stayed black, pages of Android's Settings that closed, rows that make no sense here | being built as a test image (`ANDROID-B27.md`, PR #625) |
| "Connected devices" opens LordOS's Bluetooth settings | approved; in b27 if it doesn't delay it |

## 2. Next, each with its own approval

| What | State | Hours |
|---|---|---|
| Game controllers in Android's games | design in progress; two real ones are at hand to try it, a DualSense and a Switch Pro | in the design |
| **ARM apps: our own translator** | lab done (section 3) | 40-80 |
| Virtual Bluetooth for apps that talk to a watch, a scale or a sensor | designed (`ANDROID-BLUETOOTH.md`, PR #625) | 45-65 |
| "Add Google Play", only on the person's decision | idea approved on 2026-12-07 (LordOS-bridge X14); no design for our own Android 17 image yet | not estimated |

## 3. ARM apps

Many phone games exist only for ARM processors and don't open on a PC. The maintainer wants a translator of LordOS's own,
free of licence problems. The lab, its measurements and its limits are in `ANDROID-ARM-TRANSLATION.md` (PR #622).

**Result.** Digitalis, an open translator built on Google's Berberis (Apache-2.0), runs in our Android 17 image without
changing it and without a new permission on the computer. A 3D shooter made only for ARM could be played. Firefox hangs.
Processor work was mostly 2.5 to 5 times slower than native. 64-bit ARM only.

| Step | What | Goes on only if |
|---|---|---|
| A | A private try on the maintainer's PC, with a real graphics card and their own games | b27 is done |
| B | The maintainer decides on the origin doubt: its author looked at how Google's closed translator is put together. We found nothing copied and can't promise it | accepted, with a lawyer's opinion before anything is published |
| C | Our own fork, built from source inside our tree: Google's notices restored, the debug switches removed, the list of encodings taken from other apps left out | it builds and passes the lab's tests |
| D | Firefox's hang; what to do with apps that lose their own system call filter | both solved, or those apps are marked |
| E | Security review; 30 to 40 free apps, with and without a graphics card | no serious finding left |
| F | Store labels, a switch that is off by default, the entry in `AGENTS.md`, documents | the maintainer's yes |

If B fails: Google's public Berberis with a heart of our own. That is several hundred hours (a weak guess), and it has to
be written from ARM's public manual by somebody who hasn't read Digitalis's version.

**Other candidates** (looked up on 2026-12-24, not tried): the other open Android translators we found, `teto`, `leptronator`
and `android-oem-bridge` (all Apache-2.0), build on Digitalis or Berberis, so they share the origin doubt or its missing part;
the last one calls itself a proof of concept. The independent one is **Dynarmic** (0BSD): only the processor, 32 and 64
bits, with everything about Android still to be written. It is plan B for the heart, joined to Google's public Berberis.

**Not promised:** banks, Google Wallet, protected video, and games with anti-cheat or that need Google Play services.
Commercial games were not tried.

## 4. Rules for all of it

- Nothing is published without the maintainer's yes, and nothing here widens what Android can reach on the computer
  without its own entry in `AGENTS.md`.
- Changes to the image are collected and go in one build, signed with the same keys, so that apps and data stay.
- LordOS never ships or hosts Google's or Intel's closed components.
