#!/usr/bin/env node
// Builds the LordOS wallpaper collection (assets/wallpapers/) from the original PNGs.
//
// Usage: node tools/gen-wallpapers.mjs <source dir>
//   <source dir>/<category>/lordos-<name>.png              (category: signature, lumo, cosmos, cyberpunk; .jpg too)
//   <source dir>/<category>/lordos-<name>@<W>x<H>.png      optional higher-resolution variant
// Categories missing from <source dir> keep their entries in index.json (one category can be added on its own).
//
// For each original it writes, with ffmpeg (decode, Lanczos scaling) and cjpeg (libjpeg-turbo):
//   assets/wallpapers/<category>/lordos-<name>.jpg            same size and name as the original
//   assets/wallpapers/<category>/lordos-<name>@<W>x<H>.jpg    each variant, at its own size
//   assets/wallpapers/thumbs/<category>/lordos-<name>.jpg     320×180 (cover crop) for Settings
// and assets/wallpapers/index.json, which the SDK bundles (sdk/wallpapers.js) to pick, for each
// screen, the smallest variant that covers it (or the largest one). To add a 4K version later,
// drop lordos-<name>@3840x2160.png next to the original and run this again.
//
// JPEG at quality 90 with 4:4:4 chroma (the art has fine violet and gold detail that 4:2:0 blurs),
// baseline + optimized Huffman tables. stb_image (lord-server) decodes it; WebP isn't supported.
//
// An original larger than BASE (Cyberpunk City HD: 3840×2160 pictures upscaled from 1672×941) gets a base file at
// 1920×1080 (Lanczos) and is kept itself as the @<W>x<H> variant, so a 1080p screen never decodes the 4K file. Such a
// category can set its own quality in ENCODE.
//
// A category with ENCODE.twin set (Signature, Lumo, Cosmos since 0.8.9.6.3: 4K pictures enlarged from the 1672×941
// originals with Real-ESRGAN by tools/upscale/upscale-wallpapers.py) bundles only the 1920×1080 base, so the package
// stays small; the 4K file is the catalog twin of the same id (sdk/wallpapergallery.js "twins", downloaded from
// Settings → Wallpaper when wanted). With CATALOG_OUT=<folder> the catalog's files are written there too, in the
// LordOS-wallpapers layout: stills/<category>/<id>/{thumb,1080,2160}.jpg (quality 90, 4:4:4; the thumbnail 85).
//
// A category with ENCODE.fill set brings a smaller original (Cyberpunk City HD's 1672×941 scenes) up to 1920×1080 with
// Lanczos here, once, so the screen never stretches it with the renderer's bilinear filter; no larger variant is made,
// as it would add bytes and no detail. An optional <source dir>/<category>/order.txt (one id per line) sets the order
// Settings shows the category in (the Cyberpunk City HD journey, from the road outside into the city); ids missing
// from it go last, by name.
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

const root = path.resolve(path.dirname(new URL(import.meta.url).pathname), '..');
const src = process.argv[2];
if (!src || !fs.statSync(src, { throwIfNoEntry: false })?.isDirectory()) {
  console.error('usage: node tools/gen-wallpapers.mjs <source dir with signature/ lumo/ cosmos/>');
  process.exit(2);
}
const CATEGORIES = ['signature', 'lumo', 'cosmos', 'cyberpunk'];
const THUMB = [320, 180];
const BASE = [1920, 1080];
const ENCODE = {
  default: { base: [90, '1x1'], large: [90, '1x1'] },
  // neon art: 4:2:0 and quality 80 visibly softened the magenta and red edges against the originals (0.8.9), so both
  // files keep full colour; the 4K one at 95 is as close to the original as JPEG gets
  cyberpunk: { base: [92, '1x1'], large: [95, '1x1'], fill: true },
  signature: { base: [90, '1x1'], large: [90, '1x1'], twin: true },
  lumo: { base: [90, '1x1'], large: [90, '1x1'], twin: true },
  cosmos: { base: [90, '1x1'], large: [90, '1x1'], twin: true },
};
const catalogOut = process.env.CATALOG_OUT ? path.resolve(process.env.CATALOG_OUT) : null;
const out = path.join(root, 'assets', 'wallpapers');
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'lordos-wp-'));

const run = (cmd, args) => execFileSync(cmd, args, { stdio: ['ignore', 'pipe', 'pipe'] }).toString();
function size(file) {
  const [w, h] = run('ffprobe', ['-v', 'error', '-select_streams', 'v:0', '-show_entries', 'stream=width,height',
    '-of', 'csv=p=0', file]).trim().split(',').map(Number);
  return { w, h };
}
// ffmpeg → PPM (with an optional filter) → cjpeg
function jpeg(input, output, vf, quality, sample) {
  const ppm = path.join(tmp, 'frame.ppm');
  run('ffmpeg', ['-loglevel', 'error', '-y', '-i', input, ...(vf ? ['-vf', vf] : []), '-pix_fmt', 'rgb24', ppm]);
  fs.mkdirSync(path.dirname(output), { recursive: true });
  run('cjpeg', ['-quality', String(quality), '-sample', sample, '-optimize', '-outfile', output, ppm]);
}

const IMG = /\.(png|jpe?g)$/;
const prior = (() => { try { return JSON.parse(fs.readFileSync(path.join(out, 'index.json'), 'utf8')); } catch (e) { return []; } })();
const index = [];
for (const cat of CATEGORIES) {
  const dir = path.join(src, cat);
  if (!fs.existsSync(dir)) { index.push(...prior.filter((e) => e.category === cat)); continue; }
  const enc = ENCODE[cat] || ENCODE.default;
  const orderFile = path.join(dir, 'order.txt');
  const order = fs.existsSync(orderFile) ? fs.readFileSync(orderFile, 'utf8').split('\n').map((l) => l.trim()).filter(Boolean) : [];
  const rank = (n) => { const i = order.indexOf(n.replace(IMG, '').replace(/@.*$/, '').replace(/^lordos-/, '')); return i < 0 ? order.length : i; };
  const pngs = fs.readdirSync(dir).filter((n) => IMG.test(n)).sort((a, b) => rank(a) - rank(b) || (a < b ? -1 : a > b ? 1 : 0));
  for (const name of pngs.filter((n) => !n.includes('@'))) {
    const base = name.replace(IMG, '');
    if (!/^lordos-[a-z0-9-]+$/.test(base)) throw new Error(`bad wallpaper name: ${name}`);
    const id = base.replace(/^lordos-/, '');
    const entry = { id, category: cat, thumb: `thumbs/${cat}/${base}.jpg`, variants: [] };
    const variants = [name, ...pngs.filter((n) => n.startsWith(`${base}@`) && /@\d+x\d+\.(png|jpe?g)$/.test(n))];
    const add = (input, file, vf, w, h, [q, sample]) => {
      jpeg(input, path.join(out, file), vf, q, sample);
      entry.variants.push({ w, h, file });
      console.log(`${file}  ${w}×${h}  ${(fs.statSync(path.join(out, file)).size / 1024).toFixed(0)} KB`);
    };
    for (const v of variants) {
      const { w, h } = size(path.join(dir, v));
      if (v === name && (w > BASE[0] || h > BASE[1])) {
        // too big for a base: a 1920×1080 one, and the original as its own variant
        const s = Math.min(BASE[0] / w, BASE[1] / h), bw = Math.round(w * s / 2) * 2, bh = Math.round(h * s / 2) * 2;
        add(path.join(dir, v), `${cat}/${base}.jpg`, `scale=${bw}:${bh}:flags=lanczos`, bw, bh, enc.base);
        if (enc.twin) {
          // only the base ships; the catalog twin carries the large file (and the base again, as the catalog lists both)
          if (catalogOut) {
            const at = path.join(catalogOut, 'stills', cat, id);
            jpeg(path.join(dir, v), path.join(at, '1080.jpg'), `scale=${bw}:${bh}:flags=lanczos`, enc.base[0], enc.base[1]);
            jpeg(path.join(dir, v), path.join(at, `${h}.jpg`), null, enc.large[0], enc.large[1]);
            jpeg(path.join(dir, v), path.join(at, 'thumb.jpg'), `scale=${THUMB[0]}:${THUMB[1]}:force_original_aspect_ratio=increase:flags=lanczos,crop=${THUMB[0]}:${THUMB[1]}`, 85, '2x2');
            console.log(`catalog: stills/${cat}/${id}/{1080,${h},thumb}.jpg`);
          }
          continue;
        }
        add(path.join(dir, v), `${cat}/${base}@${w}x${h}.jpg`, null, w, h, enc.large);
        continue;
      }
      if (v === name && enc.fill && w < BASE[0] && h < BASE[1]) {
        // too small: brought up to cover 1920×1080 (Lanczos, centred crop), no larger variant
        const [bw, bh] = BASE;
        add(path.join(dir, v), `${cat}/${base}.jpg`, `scale=${bw}:${bh}:force_original_aspect_ratio=increase:flags=lanczos,crop=${bw}:${bh}`, bw, bh, enc.base);
        continue;
      }
      add(path.join(dir, v), `${cat}/${v.replace(IMG, '.jpg')}`, null, w, h, v === name ? enc.base : enc.large);
    }
    entry.variants.sort((a, b) => a.w - b.w);
    entry.file = entry.variants[0].file;
    const [tw, th] = THUMB;
    jpeg(path.join(dir, name), path.join(out, entry.thumb),
      `scale=${tw}:${th}:force_original_aspect_ratio=increase:flags=lanczos,crop=${tw}:${th}`, 85, '2x2');
    index.push(entry);
  }
}
fs.writeFileSync(path.join(out, 'index.json'), JSON.stringify(index, null, 1) + '\n');
fs.rmSync(tmp, { recursive: true, force: true });
console.log(`${index.length} wallpapers → assets/wallpapers/index.json`);
