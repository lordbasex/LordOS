# License compliance and the SBOM

How LordOS keeps track of what it ships and under which licenses, and the software bill of
materials (SBOM) published with each release. The website summary is at
[lordos.org/legal/standards](https://lordos.org/legal/standards/); the user-facing license page is
[lordos.org/legal/licenses](https://lordos.org/legal/licenses/).

## The license inventory

- `LICENSE`: LordOS's own code, MIT.
- `THIRD_PARTY.md`: every component bundled in the repository (`third_party/`), the fonts and data
  files in `assets/`, the npm packages bundled into the theme JavaScript, and the Debian libraries
  LordOS links dynamically, each with its license. A new bundled component, font or data file is
  added there in the same change that adds it.
- The `.deb` carries a machine-readable `usr/share/doc/lordos/copyright` (Debian copyright format,
  written by `tools/iso/mkdeb.sh`), and each font ships its license text next to it
  (`assets/fonts/*-LICENSE.txt`). The Noto subsets built into `lord-bench` have no files of their own:
  their license is `usr/share/doc/lordos/OFL-Noto.txt`.
- Debian packages keep their own `/usr/share/doc/<package>/copyright` on the installed system.
- **The images' source packages** (0.8.8.9's tooling; no image has been built with it yet, 0.8.8.9 has no new
  images; [SOURCE-OFFER.md](SOURCE-OFFER.md)): each image is
  published with `<image>.sources.tsv`, every source package and version in it with where that exact source is
  (snapshot.debian.org for Debian's, LordOS's copy or Raspberry Pi's archive for the Pi's, this repository at the tag
  for LordOS's own packages, LordOS's copy for its Raspberry Pi kernel), written by `tools/release/image-sources.sh`,
  under a written offer valid for three years.
- **The kernel sources of the Raspberry Pi images, kept by LordOS** (maintainer's
  decision, 2026-11-15; [SOURCE-OFFER.md](SOURCE-OFFER.md)). The GPL-2 sources the 0.8.8 Pi image needs that only
  third parties served are pinned in `tools/release/rpi-mirror.list` and published at
  https://lordos.org/apt/pool/rpi/source/: Raspberry Pi's `linux 1:6.18.50-1+rpt1` (the Pi 4 kernel `linux-image-6.18.50+rpt-rpi-v8`),
  `firmware-nonfree 1:20260519-1~bpo13+1+rpt1` (`firmware-brcm80211`: Broadcom's binary-only firmware, no source of
  its own, kept with its packaging for completeness) and `raspi-firmware 1:1.20260915-1` (boot firmware under
  Raspberry Pi's binary licence, the kernel hook GPL-2+), and the LordOS kernel `linux-lordos-rpi-2712
  6.18.57-3+lordos`: Raspberry Pi's tree at commit `234188315037848e5b07d65b85d38edc64095caa` (a `tarball` line: URL
  and SHA-256, checked to be byte for byte that commit's `git archive`), the image's exact `.config` and the build
  script, from `tools/rpi/kernel/`. Raspberry Pi's signed index had already dropped `linux 6.18.50` and
  `firmware-nonfree +rpt1` (it lists only the newest version); they are pinned as `source-pool` by the SHA-256 of
  their `.dsc` read from Raspberry Pi's pool on 2026-11-15, and linux's `.orig.tar.xz` matches kernel.org's
  `linux-6.18.50.tar.xz`. Every new LordOS kernel gets its `tarball` line and folder before its image is
  published (docs/RELEASING.md, "Source code").
- **Raspberry Pi packages mirrored in the LordOS APT repository** (arm64, since 0.8.4.1;
  `tools/release/rpi-mirror.list`, [UPDATES.md](UPDATES.md), "Raspberry Pi firmware packages") are
  copied byte for byte, each with its own `copyright` inside: `rpi-eeprom` (scripts BSD-3-Clause;
  bootloader images under Raspberry Pi's binary licence, which allows redistribution of unmodified
  binaries for use with Raspberry Pi devices with the notice), `raspi-utils` and its parts
  (BSD-3-Clause) and `kms++` (MPL-2.0). For the MPL-2.0 binaries the corresponding source, the
  `kms++` source package of the same version from Raspberry Pi's archive, is published next to them
  at https://lordos.org/apt/pool/rpi/source/k/kms++/ (pinned in `rpi-mirror.list` with architecture
  `source`, verified against Raspberry Pi's signed `Sources` index, kept in the append-only pool);
  upstream is `https://github.com/tomba/kmsxx`. A new pinned kms++ version needs its `source` line too.
- **Raspberry Pi's FFmpeg (0.8.7, Pi 5 image and updates on a Pi):** `ffmpeg` and its libraries come from Raspberry Pi's
  archive, the only build that drives the Pi 5's HEVC decoder ([WALLPAPERS.md](WALLPAPERS.md)), with their own `copyright`
  inside. Because the image carries the binaries, the source package of the same version is published at
  https://lordos.org/apt/pool/rpi/source/f/ffmpeg/, pinned in `rpi-mirror.list` the same way. An image built with a newer
  FFmpeg needs its new `source` line too.
- **Image packages new in 0.8.8** (`tools/iso/build.sh`, `tools/rpi/build-img.sh`; listed in `THIRD_PARTY.md`), from
  Debian with their own `copyright`: `polkitd` and `pkexec` (LGPL-2.0-or-later; dependencies of `lordos`),
  `libnss-mdns` (LGPL-2.1-or-later), `wireless-regdb` (ISC), on both ISOs and the Raspberry Pi image, and
  `firmware-brcm80211` on both ISOs, from Debian's `non-free-firmware` component: Broadcom's binary-only firmware,
  redistributed unmodified under its own licence, with no source to publish. The Raspberry Pi image already carried
  it, from Raspberry Pi's archive.
- **ISO firmware added for 0.8.10 (after 0.8.9.5-beta; 0.8.10 is the first release with new images since)** (`tools/iso/build.sh`; listed in `THIRD_PARTY.md`):
  `firmware-mediatek` and `firmware-intel-graphics` on both ISOs, from Debian's `non-free-firmware` component (#227).
  Debian split them out of `firmware-misc-nonfree`, which only Recommends them, and the ISO installs without Recommends.
  Binary-only vendor firmware, redistributed unmodified under its own licences, with no source to publish.
- **ntfs-3g on the images (since 0.8.10)** (`tools/iso/build.sh` `PKGS_INSTALLER`,
  `tools/rpi/build-img.sh` `PKGS_BASE`, and a Recommends of `lordos`; listed in `THIRD_PARTY.md`): `ntfs-3g` and
  `libntfs-3g89t64` (GPL-2.0-or-later, the library LGPL-2.0-or-later) from Debian's `main`, for Disks' NTFS resize
  (`ntfsresize`). Installed from Debian, unmodified and not linked by LordOS; their sources are in the image's source
  list. Before, only the Store's Disk Formats item brought it.
- **More image packages in 0.8.10** (`tools/iso/build.sh`; listed in `THIRD_PARTY.md`):
  `firmware-nvidia-graphics` on the amd64 ISO, from Debian's `non-free-firmware` component (NVIDIA's binary-only
  firmware for nouveau, redistributed unmodified under its own licence, with no source to publish); `ucf` (GPL-2.0-or-later)
  and the `.deb` files of Debian's `grub-pc` and `grub-efi-amd64` (`grub-efi-arm64` on arm64; GPL-3.0-or-later, the
  source package `grub2` already in the image's source list) kept unmodified in `/usr/lib/lordos/installer/grub` for
  the installer.
- **In development** (`tools/iso/build.sh`, amd64): the `.deb` files of Debian's `grub-efi-ia32`, `grub-efi-ia32-bin` and
  `grub-efi-ia32-unsigned`, in the same folder and from the same source package, `grub2`, and GRUB's 32-bit EFI loader on the ISO, built from
  the second one by `grub-mkrescue`. For 64-bit computers with a 32-bit EFI.
- **ISO firmware added in 0.8.10 (after 0.8.9.6.3-beta)** (`tools/iso/build.sh`; listed in `THIRD_PARTY.md`):
  `firmware-intel-sound` on both ISOs, from Debian's `non-free-firmware` component (#345, #332): Intel's sound DSP
  firmware older than Sound Open Firmware (Bay Trail, Cherry Trail, Skylake, Kaby Lake). Binary-only vendor firmware,
  redistributed unmodified under its own licence, with no source to publish. The `lordos` package recommends it and
  `firmware-sof-signed` on amd64.
- **ISO installer tools added in 0.8.10 (after 0.8.9.6.3-beta)** (`tools/iso/build.sh` `PKGS_INSTALLER`; listed in
  `THIRD_PARTY.md`): `xfsprogs` (GPL-2.0, its libhandle LGPL-2.1) and `btrfs-progs` (GPL-2.0, its libbtrfsutil LGPL-2.1-or-later) on both ISOs, from
  Debian's `main`, for the disk installer's XFS and Btrfs filesystems. Installed from Debian, unmodified and not
  linked by LordOS; their sources are in the image's source list (`lordos-live-<version>-<arch>.sources.tsv`).
- **Broadcom's Wi-Fi driver on the amd64 ISO (in development)** (`tools/iso/mac-wifi-store.sh`; listed in `THIRD_PARTY.md`;
  [PACKAGES.md](PACKAGES.md), "Broadcom Wi-Fi on Macs"): `broadcom-sta-dkms`, from Debian's `non-free` component, stored as Debian's own
  `.deb` and not installed. Broadcom's agreement allows it "complete, unmodified and only for use with a Broadcom Product" (2.1), with a
  copy of the agreement (2.3, kept beside it as `LICENSE.broadcom-sta`), and whoever distributes it "agrees to defend and
  indemnify Broadcom" against third parties' claims from that distribution (2.3). So LordOS never ships a built `wl.ko`, never
  changes the package, and offers it only on computers with one of those cards. The part that isn't Broadcom's object file is in the
  source package. Stored with it, unmodified, from `main`: `dkms`, GCC, make, Perl and the kernel's headers. `image-sources.sh` lists the
  sources of all of them with the image's.
- **The app catalog (0.8.5, Store → Artificial Intelligence, Commercial, Remote access and Third-party apps;**
  `apt/catalog.json`, `apt/README.md`, [UPDATES.md](UPDATES.md), "Mirrored apps (catalog)") records each app's licence.
  Apps delivered `direct` (Claude Code, Claude Desktop, Visual Studio Code, Cursor, Google Chrome,
  Microsoft Edge, Spotify, all proprietary; and VSCodium (MIT), Brave Browser (MPL-2.0) and Tailscale
  (BSD-3-Clause)) are not redistributed by LordOS: the Store adds the vendor's own signed APT repository
  with a pinned key, and the package comes from there under the vendor's terms. The catalog's mirrored
  packages, published in `pool/catalog/`, are goose (Apache-2.0), opencode (MIT) and artcraft-launcher
  (Apache-2.0, 0.14.0), the vendors' `.deb` files unmodified with a pinned
  SHA-256, and three LordOS builds: `llama.cpp` and
  `whisper.cpp` (MIT), built from the upstream source tarball pinned by URL and SHA-256 in the
  catalog, and `codex-cli` (Apache-2.0), OpenAI's static binary with its sigstore signature checked.
  RustDesk (AGPL-3.0) was offered in Store → Remote access from 0.8.8.6 as a mirrored `.deb` and is
  removed from the catalog in 0.8.8.9 (maintainer's decision, 2026-11-12): LordOS doesn't
  redistribute it, so it carries no AGPL source obligation. It was never published in lordos.org/apt's pool.
  People who want it can get it from its maker.

## The SBOM

`tools/release/make-sbom.sh` writes an [SPDX 2.3](https://spdx.github.io/spdx-spec/v2.3/) JSON
document for a built package:

| Part | What | Version from |
|---|---|---|
| `lordos` | the `.deb` itself: version, architecture, SHA-256, download URL on GitHub Releases, MIT | `dpkg-deb -f` |
| Bundled code | QuickJS, Monocypher, nanosvg (Zlib, compiled into lord-media only), stb_image, stb_image_write, stb_truetype, the EFF and SecLists word lists, react, react-reconciler, scheduler, the Unicode data | `third_party/*/VERSION`, the stb headers, `package-lock.json`, `server/src/ui/unidata.h` |
| Fonts | Inter, Plus Jakarta Sans, JetBrains Mono (OFL-1.1), with the SHA-256 of each `.ttf` in the package; the Noto subsets built into `lord-bench` (OFL-1.1), with no checksum of their own | the font's revision (`fc-scan`, when fontconfig is installed); not versioned for the Noto subsets |
| Data | DB-IP Lite Country (CC-BY-4.0) and Natural Earth (public domain), with the SHA-256 of the files in the package | not versioned |
| Debian packages | every package in the `.deb`'s `Depends` (`DEPENDS_ON`) and `Recommends` (`OPTIONAL_DEPENDENCY_OF`), with a `pkg:deb/debian/…` purl | `dpkg-query` on the machine that runs the script |

For an alternative (`libssl3t64 | libssl3`) the first one installed is listed. A dependency that is
not installed on the machine is listed without a version and the script prints a warning. Debian
package licenses are `NOASSERTION` in the SBOM; the authoritative text is each package's
`copyright` file.

### Generating it

On the Debian 13 build VM, after building the package and with its dependencies installed (so the
versions are the ones the release was built against):

```sh
tools/release/make-sbom.sh out/lordos_0.8.0_amd64.deb            # -> out/lordos_0.8.0_amd64.spdx.json
LORDOS_TAG=v0.8.0-beta tools/release/make-sbom.sh out/lordos_0.8.0_amd64.deb release/lordos_0.8.0_amd64.spdx.json
```

`LORDOS_TAG` sets the release tag used in the download URL (default `v<version>`). The script
needs `dpkg-deb`, `dpkg-query` and `python3`; `fc-scan` is optional.

### Publishing it

Starting with v0.8.0-beta, the SBOM of each architecture is attached to the GitHub release next to
`SHA256SUMS`. Put it in the release folder **before** `tools/release/sign-release.sh`: that script
hashes every file in the folder, so the SBOM is listed in `SHA256SUMS` and covered by the release
signature (see [SIGNING.md](SIGNING.md), "Release files").

## Standards

Our processes are **aligned with**, not certified against, these standards. What is in place and
what is still missing is listed on [lordos.org/legal/standards](https://lordos.org/legal/standards/):

- ISO/IEC 29147 and ISO/IEC 30111: vulnerability disclosure and handling (`SECURITY.md`, the
  security policy and `/.well-known/security.txt`, RFC 9116).
- ISO/IEC 5230 (OpenChain): this inventory, the license notices and the SBOM.
- ISO/IEC 18974 (OpenChain security assurance): the SBOM plus Debian's security updates for the
  packages we depend on.
- WCAG 2.2 AA as the website's accessibility target.

Gaps today: no formal OpenChain conformance self-certification, no automated matching of the SBOM
against vulnerability databases, no SBOM for the ISO and Raspberry Pi images as a whole (only for
the `.deb` and what it depends on; the images have a list of their source packages, `<image>.sources.tsv`, not an
SPDX document), no third-party audit, lord-tts's libraries (audio.cpp, ggml,
SentencePiece, cJSON and libyaml, in `/usr/lib/lordos/lib/tts`; listed in `THIRD_PARTY.md`) not yet in
the SBOM. (The source gap for the AGPL-3.0 RustDesk binaries no longer applies: RustDesk is not
distributed.)
