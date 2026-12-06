// iso_firmware_test.mjs — the live ISO's firmware list (tools/iso/build.sh PKGS_FIRMWARE) against the missing-firmware
// map the Store uses (assets/store/suggestions.json). The ISO installs with --no-install-recommends, so the packages
// Debian split out of firmware-misc-nonfree (firmware-mediatek, firmware-intel-graphics, which it only Recommends) must
// be named one by one, or a Wi-Fi card such as the MediaTek MT7921 binds its driver but never gets an interface (#227).
// Every package the map names for Wi-Fi, network or graphics must be in the ISO unless it is listed below with a reason.
// Run: node tests/iso_firmware_test.mjs
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const build = readFileSync(path.join(repo, 'tools/iso/build.sh'), 'utf8');
const m = build.match(/^PKGS_FIRMWARE="([^"]*)"/m);
let ok = 0, bad = 0;
const check = (name, c) => { if (c) ok++; else { bad++; console.log(`FAIL ${name}`); } };
check('PKGS_FIRMWARE found in tools/iso/build.sh', !!m);
const iso = new Set((m ? m[1] : '').split(/\s+/).filter(Boolean));
// per-architecture firmware (0.8.10): NVIDIA's on the amd64 ISO only, installed with PKGS_FIRMWARE
const archFw = (build.match(/amd64\)[\s\S]*?PKGS_FIRMWARE_ARCH="([^"]*)"/) || [, ''])[1].split(/\s+/).filter(Boolean);
check('PKGS_FIRMWARE_ARCH is installed with the rest', /apt-get install .*\$PKGS_FIRMWARE \$PKGS_FIRMWARE_ARCH/.test(build));
for (const p of archFw) iso.add(p);

// left out on purpose: old Marvell SDIO/USB Wi-Fi (rare on the PCs the ISO targets; the Store offers it when the
// kernel asks). NVIDIA's firmware is on the amd64 ISO since 0.8.10 (PKGS_FIRMWARE_ARCH): RTX 40 needs its GSP firmware
const NOT_IN_ISO = new Set(['firmware-libertas']);
check('firmware-nvidia-graphics on the amd64 ISO (nouveau GSP for RTX 40, GR for RTX 30)', archFw.includes('firmware-nvidia-graphics'));
const map = JSON.parse(readFileSync(path.join(repo, 'assets/store/suggestions.json'), 'utf8')).firmware.map;
const wanted = new Set(map.filter(e => ['wifi', 'network', 'graphics'].includes(e.kind)).map(e => e.package));
for (const p of wanted) {
  if (NOT_IN_ISO.has(p)) continue;
  check(`${p} in the ISO's PKGS_FIRMWARE`, iso.has(p));
}
// the two cases the reports named
check('firmware-mediatek (MT7921/MT7922 Wi-Fi, #227)', iso.has('firmware-mediatek'));
check('firmware-intel-graphics (i915 DMC, runtime power management)', iso.has('firmware-intel-graphics'));
// installed systems: the lordos package recommends it, so the update brings it where the ISO had none (#227)
const mkdeb = readFileSync(path.join(repo, 'tools/iso/mkdeb.sh'), 'utf8');
const recs = (mkdeb.match(/^FIRMWARERECS="([^"]*)"/m) || [, ''])[1];
check('firmware-mediatek in the lordos package\'s Recommends (tools/iso/mkdeb.sh FIRMWARERECS)', /(^|, )firmware-mediatek(,|$)/.test(recs) && /^Recommends: .*\$FIRMWARERECS(\$[A-Z]+)*$/m.test(mkdeb));
check('firmware-intel-graphics in the lordos package\'s Recommends on amd64', /FIRMWARERECS="\$FIRMWARERECS, firmware-intel-graphics"/.test(mkdeb));
// Disks' resize (0.8.10): ntfsresize (ntfs-3g) and resize2fs/e2fsck (e2fsprogs) on installs over Debian and older
// installs through the update (Recommends), and on the Raspberry Pi image, which has no PKGS_INSTALLER
const diskRecs = (mkdeb.match(/^DISKRECS="([^"]*)"/m) || [, ''])[1];
for (const p of ['ntfs-3g', 'e2fsprogs']) check(`${p} in the lordos package's Recommends (DISKRECS)`, new RegExp(`(^|, )${p}(,|$)`).test(diskRecs) && /^Recommends: .*\$DISKRECS(\$[A-Z]+)*$/m.test(mkdeb));
const rpi = readFileSync(path.join(repo, 'tools/rpi/build-img.sh'), 'utf8');
const rpiBase = new Set((rpi.match(/^PKGS_BASE="([^"]*)"/m) || [, ''])[1].split(/\s+/).filter(Boolean));
for (const p of ['ntfs-3g', 'e2fsprogs']) check(`${p} in the Raspberry Pi image's PKGS_BASE`, rpiBase.has(p));
// the language lists' native names (日本語, 中文, 한국어) on an install over Debian too (0.8.10)
check('fonts-noto-cjk in the lordos package\'s Recommends', /^Recommends: .*[ ,]fonts-noto-cjk,/m.test(mkdeb));
// lord-stt's bundled whisper.cpp/ggml link libstdc++ and libgcc_s: named for it, not only through lord-tts
check('lord-stt brings libstdc++6 and libgcc-s1', /lord-stt[\s\S]{0,400}libgcc-s1/.test(mkdeb));
// sound (#332, #345): the ISO carries both Intel DSP firmware packages and the package recommends them on amd64, with
// the ALSA use case files and PipeWire's ALSA plugin an install over Debian without Recommends would lack
check('firmware-sof-signed and firmware-intel-sound in the ISO (Intel sound DSPs)', iso.has('firmware-sof-signed') && iso.has('firmware-intel-sound'));
check('both in the lordos package\'s Recommends on amd64', /FIRMWARERECS="\$FIRMWARERECS, firmware-sof-signed, firmware-intel-sound"/.test(mkdeb));
const recLine = (mkdeb.match(/^Recommends: .*$/m) || [''])[0];
for (const p of ['pipewire-pulse', 'pipewire-alsa', 'wireplumber', 'alsa-ucm-conf', 'libspa-0.2-bluetooth']) check(`${p} in the lordos package's Recommends`, new RegExp(`[ ,]${p}(,|$)`).test(recLine));
const lordosPkgs = (build.match(/^PKGS_LORDOS="([^"]*)"/m) || [, ''])[1].split(/\s+/);
for (const p of ['pipewire-alsa', 'alsa-ucm-conf']) check(`${p} in the ISO's PKGS_LORDOS`, lordosPkgs.includes(p));
// the disk installer's tools (PKGS_INSTALLER): the target is a copy of this image, so these are the installed system's too;
// xfsprogs and btrfs-progs for the advanced mount points' XFS and Btrfs (0.8.9.6.4)
const inst = new Set((build.match(/^PKGS_INSTALLER="([^"]*)"/m) || [, ''])[1].split(/\s+/).filter(Boolean));
for (const p of ['gdisk', 'dosfstools', 'e2fsprogs', 'xfsprogs', 'btrfs-progs', 'ntfs-3g', 'os-prober', 'efibootmgr']) check(`${p} in the ISO's PKGS_INSTALLER`, inst.has(p));
check('grub-pc-bin for BIOS installs on amd64', /amd64\).*PKGS_GRUB="[^"]*grub-pc-bin/.test(build) && /^PKGS_INSTALLER=".*\$PKGS_GRUB/m.test(build));
for (const p of NOT_IN_ISO) check(`${p} is still a map package (else drop it from NOT_IN_ISO)`, wanted.has(p));

console.log(`iso-firmware-test: ${ok} ok, ${bad} failed`);
process.exit(bad ? 1 : 0);
