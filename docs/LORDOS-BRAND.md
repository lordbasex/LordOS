<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="brand/svg/logo-horizontal-dark.svg">
    <img src="brand/svg/logo-horizontal-light.svg" alt="LordOS" height="96">
  </picture>
</p>

# LordOS brand identity

This document describes the LordOS identity: the logo, its colours, its typefaces and how to use
them. The file index (every SVG, PNG and favicon, and how they are generated) is in
[`brand/README.md`](brand/README.md). All the files come from `tools/gen-brand.py`. Don't edit
the renders by hand.

## 1. What LordOS is

LordOS is a free, fast and secure GNU/Linux distribution based on Debian, with a desktop environment of
its own, built from its fundamental components on top of Debian and Wayland. It has its own display server and Wayland compositor written in C and
its own React-based interface engine, the whole system idles at 465–487 MB of RAM (measured once,
live ISO and installed, in a VM; `lord-server` 32–36 MB RSS at idle; the paper's §7.1), and it brings a Dock, an app launcher, a menu bar, instant search and polished
native apps to PCs and to the Raspberry Pi 5, while still running regular Linux applications. The
crown stands for a desktop where the user rules: fast, private and fully under their control.

## 2. The logo

The logo is a soft white crown with three peaks (the middle one taller). It has a violet band near
the base, a rounded rim and a faceted yellow gem on each tip. Next to it is the wordmark **Lord**OS.

### App icon

<img src="brand/svg/app-icon.svg" alt="App icon" width="128"> <img src="brand/png/app-icon-64.png" alt="App icon, 64 px" width="64"> <img src="brand/png/app-icon-32.png" alt="App icon, 32 px" width="32"> <img src="brand/png/app-icon-16.png" alt="App icon, 16 px" width="16">

The crown on a rounded square (22 % corner radius) with a diagonal violet gradient. It is the
system's own icon (About, Settings → General, the Dock, Monitor, Help). Outside LordOS, use it for
store listings, avatars and anywhere a square mark is needed. File: `brand/svg/app-icon.svg`, PNGs
from 16 to 1024 px in `brand/png/`.

### Crown symbol

<img src="brand/svg/crown.svg" alt="Crown" width="128">

The crown alone on a transparent background. Use it when the name is already nearby: splash
screens, section headers, stickers. File: `brand/svg/crown.svg`, `brand/png/crown-{256,512}.png`.

### Horizontal logo

| On light | On dark |
|---|---|
| <img src="brand/svg/logo-horizontal-light.svg" alt="Horizontal logo, light" width="320"> | <img src="brand/svg/logo-horizontal-dark.svg" alt="Horizontal logo, dark" width="320"> |

The crown with the wordmark, on a transparent background. It's the main logo for websites, documents,
the README and presentations. Use the light version (navy text) on light backgrounds and the dark
version (white text) on dark ones. On the web, switch between them with `<picture>` and
`prefers-color-scheme`. Files: `brand/svg/logo-horizontal-{light,dark}.svg`,
`brand/png/logo-horizontal-{light,dark}-{400,800}.png` (1x and 2x).

### Monochrome

| Black | White |
|---|---|
| <img src="brand/svg/logo-mono-black.svg" alt="One-colour logo, black" width="320"> | <img src="brand/svg/logo-mono-white.svg" alt="One-colour logo, white" width="320"> |

A flat, single-colour version: the band and the gem outlines are cut out. Use it for print, engraving,
embroidery, small sizes and on photos or busy backgrounds where the full-colour crown would get
lost. Files: `brand/svg/logo-mono-{black,white}.svg`, `brand/svg/crown-mono.svg`.

### Small variants

<img src="brand/svg/app-icon-small.svg" alt="Small app icon" width="32"> <img src="brand/svg/app-icon-small.svg" alt="Small app icon, 16 px" width="16"> &nbsp; <img src="brand/svg/crown-mono-small.svg" alt="Small one-colour crown" width="32"> <img src="brand/svg/crown-mono-small.svg" alt="Small one-colour crown, 16 px" width="16">

The icon and the one-colour crown are redrawn on a pixel grid (32 px and 16 px), with fewer details,
so they stay sharp where the detailed versions would blur. Use `app-icon-small.svg` from 16 to 32 px
and `crown-mono-small.svg` for 12–20 px glyphs. In the OS, the menu bar logo is the small crown in
the menu text colour:

<img src="brand/screenshots/menubar-glyph-3x.png" alt="Menu bar glyph on light and dark" width="480">

### Favicon

<img src="brand/favicon/favicon.svg" alt="Favicon" width="32"> <img src="brand/favicon/apple-touch-icon-180.png" alt="Home screen icon" width="60">

`brand/favicon/favicon.svg` (the pixel-grid icon) for browser tabs, with `favicon-32.png` as a
fallback, `apple-touch-icon-180.png` for phone home screens and `favicon-512.png` for a web app
manifest. The HTML is in [`brand/README.md`](brand/README.md).

### Social card

<img src="brand/png/social-card-1200x630.png" alt="Social card" width="600">

1200 × 630: the dark logo on the icon's violet gradient. Use it for link previews (`og:image`) and
social posts. Files: `brand/svg/social-card.svg`, `brand/png/social-card-1200x630.png`.

### In the system

| About (light) | Login screen |
|---|---|
| <img src="brand/screenshots/about-light.png" alt="About LordOS, light" width="420"> | <img src="brand/screenshots/greeter.png" alt="Login screen" width="420"> |

The desktop styles have names of their own, never "Lord …" (rule of 2026-11-26): **Flow** (menu bar and Dock;
Lord Default until 0.8.5, Lord Flow until 0.8.9.6.1), **Classic** (taskbar and start menu; Lord Classic from 0.8.5 to
0.8.9.6.1), **Workspaces** and **Luna**, the same in every language. Each names its author in
`theme.json` (ours: Federico Pereira, IPERFEX). Celeste, by u/ExcuseOutside4981, is a community theme since 0.8.9.6.3
(LordOS-themes-community), not one of ours. In a
terminal, `lordos-fetch` (0.8.5) draws the crown in the brand colours beside a summary of the computer
(true colour when the terminal says so, plain ASCII without colour).

## 3. Colours

| | Hex | Role |
|---|---|---|
| <img src="brand/swatches/violet-light.svg" width="64" alt=""> | `#B46CFF` | Violet gradient start (icon, social card: top left) |
| <img src="brand/swatches/indigo.svg" width="64" alt=""> | `#4F46E5` | Violet gradient end (bottom right) |
| <img src="brand/swatches/icon-gradient.svg" width="64" alt=""> | `#B46CFF → #4F46E5` | The brand gradient, at 135° |
| <img src="brand/swatches/band-dark.svg" width="64" alt=""> | `#5B3FE0` | Crown band, edges |
| <img src="brand/swatches/band-light.svg" width="64" alt=""> | `#7C5CFF` | Crown band, centre |
| <img src="brand/swatches/gem-yellow.svg" width="64" alt=""> | `#FFD60A` | Gem yellow (main facet) |
| <img src="brand/swatches/gem-highlight.svg" width="64" alt=""> | `#FFF1A8` | Gem highlight (lit facet) |
| <img src="brand/swatches/gem-amber.svg" width="64" alt=""> | `#FFC300` | Gem shade facet |
| <img src="brand/swatches/gem-orange.svg" width="64" alt=""> | `#FFB000` | Gem deep facet |
| <img src="brand/swatches/crown-lavender.svg" width="64" alt=""> | `#BDB1F5` | Crown shading (lavender) |
| <img src="brand/swatches/navy.svg" width="64" alt=""> | `#12122A` | Navy: the wordmark and text on light backgrounds |
| <img src="brand/swatches/white.svg" width="64" alt=""> | `#FFFFFF` | White: the crown body, the wordmark on dark backgrounds |

- **On light backgrounds:** the full-colour crown with the navy wordmark (`logo-horizontal-light`),
  or the black one-colour logo.
- **On dark backgrounds:** the full-colour crown with the white wordmark (`logo-horizontal-dark`),
  or the white one-colour logo.
- **On the brand gradient:** the dark logo (white text), as in the social card.
- In the OS the wordmark follows the theme: navy in light mode, white in dark mode.

## 4. Typography

- **Wordmark: Plus Jakarta Sans.** "Lord" in ExtraBold (800) and "OS" in Medium (500), letter
  spacing −0.01 em, no space in between. SIL Open Font License 1.1 (release 2.7.1,
  github.com/tokotype/PlusJakartaSans). The two weights ship in `assets/fonts/` with their license.
  In the OS the wordmark is live text in this face (`fontFamily: 'brand'`, the `LordOSWordmark`
  component). In the SVGs it is outlined from the same files, so they don't need the font
  installed.
- **Interface: Inter.** All UI text (Regular 400, Medium 500, SemiBold 600, Bold 700). SIL Open Font
  License 1.1. Code and the terminal use JetBrains Mono.

Plus Jakarta Sans is only for the name "LordOS" (and, if needed, short headlines next to it), never
for body text.

## 5. Usage

### Clear space

Keep free space around the logo at least as large as **half the wordmark's cap height**. Around the
app icon, keep 10 % of its size. No text, edges or other marks go inside it. In the lockup the crown is
1.6 times the cap height, centred on the capitals, 0.27 em from the text. Use the files as they are.

### Minimum sizes

| Version | Minimum |
|---|---|
| Horizontal logo | 96 px wide (24 mm in print); below 120 px prefer the one-colour version |
| App icon | 16 px (`app-icon-small.svg` up to 32 px) |
| Crown, full colour | 24 px |
| Crown, one colour | 12 px (`crown-mono-small.svg`) |
| Live wordmark in the UI | 13 px font size |

### Do

- Use the provided files and the generator. Pick light or dark by the background.
- Give the logo its clear space and keep the crown on the left of the name, also in right-to-left
  languages.
- Use the one-colour versions on photos, in print and at small sizes.
- Use the small variants at 32 px and below.

### Don't

- Don't stretch, skew, rotate or re-proportion the logo, or move the crown to another side.
- Don't recolour the crown, the band or the gems, or put the logo on clashing colours.
- Don't set "LordOS" in another font or weight, add a space ("Lord OS") or change the case
  ("LORDOS", "Lordos").
- Don't add outlines, drop shadows, glows, bevels or textures (the app icon's soft shadow is part
  of it).
- Don't use the light logo on dark backgrounds or the dark logo on light ones.
- Don't trace or rebuild the logo from screenshots or raster images. Change `tools/gen-brand.py`
  and regenerate.

## 6. Alma, the guardian of LordOS

**A L M A — The soul of LordOS. Personal System Intelligence.** The name is a word ("soul" in Spanish and
Portuguese) and an acronym: *Asistente Local de Memoria y Automatización* (local assistant for memory and
automation). The tagline and the acronym are the maintainer's, of 2026-12-02; Alma is "she".

Alma, the guardian of LordOS: a small celestial fox with white fur and violet highlights, who wears
the LordOS crown and a violet cape as symbols of protection, freedom and control.

**Anatomy:**

- big, pointed fox ears with violet tips and lavender insides;
- abundant, fluffy white fur, like an arctic fox, with soft lavender shading;
- a short, fluffy tail with a violet tip;
- a round, kitten-like face with big, expressive violet eyes;
- a small, compact fantasy-creature body.

Alma is curious by nature and loyal by design: a small guardian for a greater tomorrow. She
watches over the system quietly and shows up only when there is something worth a little warmth:
a welcome, a job well done, a moment of calm, or a gentle hand when something goes wrong.

### The 3D Alma

Since 0.8.9.6.2 Alma is drawn in 3D: soft, rendered fur and cloth with real light and shadow, instead
of the flat vector drawing with a dark outline it had before. The design is the Alma on the cover of
LordOS 0.8.8.9: white and lavender fur, big ears, the white crown with golden gems, the violet cape
fastened with a diamond-shaped golden brooch.

**Provenance:** the ten pictures are AI-generated art, made from that cover Alma provided by the
LordOS team and approved by the maintainer. They are raster pictures (PNG with a real transparent
background), not an editable 3D model, a vector file or an animation rig. A new pose is a new
picture made the same way and checked against these ten for the same character; never retouch,
trace or redraw one by hand.

| Front | Three-quarter | Back | Avatar |
|:-:|:-:|:-:|:-:|
| ![Alma, front view](../assets/brand/mascot/png/alma-front-512.png) | ![Alma, three-quarter view](../assets/brand/mascot/png/alma-three-quarter-512.png) | ![Alma, back view](../assets/brand/mascot/png/alma-back-512.png) | ![Alma avatar](../assets/brand/mascot/png/alma-avatar-512.png) |

The head is big and the body small. The crown sits on top of the head, between the ears, with a
small tuft of fur in front of its band. The cape is fastened at the neck with the golden brooch; from
the back it shows a golden four-point star.

### Poses

| Pose | Name | Meaning | Where LordOS uses it |
|:-:|---|---|---|
| ![Alma waving](../assets/brand/mascot/png/alma-wave-512.png) | `alma-wave` | Hello, welcome | The installer's welcome step and the first page of the first-login tour (Help); the Imager's first step |
| ![Alma with a shield](../assets/brand/mascot/png/alma-shield-512.png) | `alma-shield` | Firewall on, network protected | Monitor → Network when the firewall is on and nothing was blocked; the Imager's safety tip |
| ![Alma running](../assets/brand/mascot/png/alma-run-512.png) | `alma-run` | Speed, downloads, work in progress | The Imager while it writes; brand material for speed and downloads |
| ![Alma sleeping](../assets/brand/mascot/png/alma-sleep-512.png) | `alma-sleep` | Rest, energy saving, idle | Brand material for energy saving and idle |
| ![Alma celebrating](../assets/brand/mascot/png/alma-celebrate-512.png) | `alma-celebrate` | Updates done, success | Store → Updates when everything is up to date; the Imager's last step |
| ![Alma confused](../assets/brand/mascot/png/alma-confused-512.png) | `alma-confused` | Errors, not available, nothing here | Error, "not available" and empty states (Calendar, Contacts, Reminders, Logs, Disks, Help, System Information, the Store's package engine) |

In LordOS (light and dark):

| First-login tour (Help) | Installer | Service not available | About |
|:-:|:-:|:-:|:-:|
| ![Welcome tour with Alma waving](brand/mascot/screens/help-welcome-light.png) | ![Installer welcome with Alma waving](brand/mascot/screens/installer-welcome-light.png) | ![Calendar not available, Alma confused](brand/mascot/screens/calendar-unavailable-dark.png) | ![About with the Alma avatar](brand/mascot/screens/about-dark.png) |

In the UI, `<Alma pose="..." size={...} />` (sdk/mascot.js) or `<EmptyState mascot="confused" />`
draws a pose; `<Alma pose="avatar" size={24} />` draws the avatar (About). One Alma per view at most,
in outcome states, never in "nothing selected" panes.

### Files and sizes

| File | What it is | Use it for |
|---|---|---|
| `assets/brand/mascot/png/alma-<name>-1024.png` | the **high-quality master**, 1024 × 1024 | print, posters, slides, hero pictures drawn larger than 300 px (or 150 px on a 2x screen), and the source of every smaller size |
| `assets/brand/mascot/png/alma-<name>-512.png` | the **standard** master, 512 × 512 | documents, articles, the README, social posts, anything drawn up to 256 px |
| `assets/mascot/alma-<pose>-{128,256,512}.png` | the poses the OS draws, made from the 1024 master | only through `sdk/mascot.js` |
| `assets/mascot/alma-avatar-{128,256}.png`, `alma-avatar-small-{32,64}.png` | the avatar, and a tighter crop of it (head, crown and the top of the cape, no margin) for up to 40 px | only through `sdk/mascot.js` |

`<name>` is one of the four views (`front`, `three-quarter`, `back`, `avatar`) or the six poses.
Both masters are kept as delivered, pixel for pixel. **Quality rule:** never enlarge a picture: use
the 512 when it is drawn up to 512 device pixels and the 1024 above that; derive every smaller size
from the 1024 with `python3 tools/gen-mascot.py` (Lanczos on premultiplied alpha, so the soft fur
edges keep no dark or light halo on either background), never by resizing a 512 again.

The OS picks the render by the size it draws times the largest display scale (`almaSource` in
`sdk/mascot.js`): the poses at 128 px for up to 128 device pixels, 256 up to 256, 512 above (a
128 px Alma on a 300 % display); the avatar from the small crop up to 40 px. The website uses WebP
of the same renders with `srcset` (`web/build.mjs`).

**Small sizes:** the 3D pictures are detailed. Down to about 64 px a pose reads well; under 48 px
use the avatar instead of a pose. At 20–24 px the small avatar still reads as Alma (the ears, the
crown and the face, the eyes as two dark arcs), but the gems and the brooch become dots: use it as
a small mark next to text, never alone as an icon or a button. The app icon and the favicon are the
crown, not Alma.

### Palette

The colours below are sampled from the 3D pictures; they are a guide for things drawn next to Alma
(backgrounds, bubbles, a sticker outline), not a recipe to redraw it.

| Colour | Hex (approximate) | Where |
|---|---|---|
| Fur | `#F5EDFA` → `#E3D2EC` → `#D6C2E8` | white face and belly, lavender shading |
| Violet highlights | `#A466BC` → `#6E2DA5` | ear tips and insides, tail tip |
| Cape | `#6E2DA5`, shadows `#2F1248` | the cape and its folds |
| Gold | `#F5B91E` | the crown's gems, the brooch, the star on the cape |
| Crown | white and pale silver | the crown's body |

### Do's and don'ts

- Do use the files in `assets/brand/mascot/png/` or the renders made from them; one picture per pose,
  so every pose stays the same character.
- Do keep Alma small and occasional: one per view, in welcome, success, security and error states.
- Do keep the transparent background: Alma's fur and cape read on light and dark backgrounds as they
  are; there is no outline to add.
- Do pick the size by the rule above: the 1024 master for large uses, the 512 for the rest, the
  small avatar up to 40 px.
- Don't enlarge a picture, distort, stretch, rotate, mirror or crop Alma (the small avatar is the
  only crop).
- Don't recolour the crown or its gems; it is the LordOS crown.
- Don't change the cape's colour: it stays violet.
- Don't add effects to the picture (drop shadows, glows, filters); light the scene behind it instead.
- Don't give Alma a long snout, a long tail or a big body; don't make it look like another
  project's mascot.
- Don't put the flat, outlined Alma of earlier versions next to the 3D one.

## 7. Wallpapers

Created by iPERFEX with an AI image generator; part of the LordOS brand assets.
© iPERFEX, part of the LordOS brand.

Eleven original wallpapers in three categories, shipped in `/usr/share/backgrounds/lordos/` and
listed by category in **Settings → Wallpaper** (with the Flow theme's four gradients as a fourth
category, "Gradients"). The files, sizes and how to regenerate them are in
[`assets/wallpapers/README.md`](../assets/wallpapers/README.md).

| | Signature | |
|:-:|:-:|:-:|
| ![Crystal Crown](../assets/wallpapers/thumbs/signature/lordos-crystal-crown.jpg)<br>**Crystal Crown** (login screen) | ![Eternal Dawn](../assets/wallpapers/thumbs/signature/lordos-eternal-dawn.jpg)<br>**Eternal Dawn** | ![Royal Flow](../assets/wallpapers/thumbs/signature/lordos-royal-flow.jpg)<br>**Royal Flow** |
| ![Royal Waves](../assets/wallpapers/thumbs/signature/lordos-royal-waves.jpg)<br>**Royal Waves** | ![Violet Horizon](../assets/wallpapers/thumbs/signature/lordos-violet-horizon.jpg)<br>**Violet Horizon** | |

| Alma | |
|:-:|:-:|
| ![Celestial](../assets/wallpapers/thumbs/lumo/lordos-lumo-celestial.jpg)<br>**Celestial** (default desktop) | ![Aurora](../assets/wallpapers/thumbs/lumo/lordos-lumo-aurora.jpg)<br>**Aurora** |

| | Cosmos | | |
|:-:|:-:|:-:|:-:|
| ![Event Horizon](../assets/wallpapers/thumbs/cosmos/lordos-event-horizon.jpg)<br>**Event Horizon** | ![Infinite Galaxy](../assets/wallpapers/thumbs/cosmos/lordos-infinite-galaxy.jpg)<br>**Infinite Galaxy** | ![Solar Odyssey](../assets/wallpapers/thumbs/cosmos/lordos-solar-odyssey.jpg)<br>**Solar Odyssey** | ![Stellar Voyage](../assets/wallpapers/thumbs/cosmos/lordos-stellar-voyage.jpg)<br>**Stellar Voyage** |

- **Defaults:** new users start on **Celestial** (Alma); the login screen and the remote login page
  use **Crystal Crown**. Users who already chose a wallpaper keep it.
- **Size:** the originals are 1672×941. They ship as high-quality JPEG (about 4 MB for all eleven
  instead of 23 MB of PNG) with 320×180 thumbnails for the pickers. On 4K screens they look soft;
  a `lordos-<name>@3840x2160` version added to the collection is picked automatically on screens
  that need it.
- **License and provenance:** iPERFEX created the images with an AI image generator; they are
  not hand-drawn. They ship under the repository's terms (MIT) like
  the rest of the brand kit, and the name, crown and Alma in them fall under the trademark and brand
  policy. AI-generated images may get limited copyright protection in some countries; the
  trademark policy still applies.
- **Alma pieces:** Celestial and Aurora are an artistic interpretation of the celestial fox, with a
  long flowing tail. They don't replace the mascot drawings in section 6; for Alma in the interface,
  use the brand kit.
- **Do** use them as desktop, login and promotional backgrounds for LordOS, with the logo on top
  following section 5.
- **Don't** crop the crown out of Crystal Crown for use as a logo, or present them as another
  project's artwork.
