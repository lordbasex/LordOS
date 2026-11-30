#!/usr/bin/env node
// themes-catalog.mjs — builds lordos.org/themes/catalog.json, the one catalog of desktop styles (official and community)
// that the website and Settings → Appearance read. Design: docs/design/THEMES-CATALOG.md; format:
// docs/design/themes-catalog.schema.json (every catalog this tool writes or checks is validated against it).
//
//   node tools/themes-catalog.mjs build [--official <clone>] [--community <clone>] [--extra <theme folder>]…
//        [--listings <dir>] [--categories <file>] [--dist <zips folder>] [--previous <catalog.json>]
//        [--out <file>] [--site-shots <dir>] [--pin-official <commit>] [--pin-community <commit>] [--release]
//   node tools/themes-catalog.mjs check <catalog.json> [--release]
//
// build reads the two theme repositories' local clones (only git and the files; nothing is fetched or run from them):
//   official   LordOS-themes-official: themes.json (id, folder, version, minLordOS, official) and <folder>/theme.json
//   community  LordOS-themes-community: every top folder whose theme.json says "community": true
//   --extra    a theme folder not in a clone yet (a fixture or a review); its URLs point where it will live
// and per theme a listing: <folder>/listing.json in the repository, else <listings>/<id>.json (--listings, for a draft
// under review; every published style carries its own since 2026-11-29): categories, description and points in
// en/es/pt (more languages allowed), and the wallpaper and sketch when theme.json doesn't give them.
// Screenshots are <folder>/screenshots/dark.png and light.png (or .jpg); a theme with neither falls back to
// windows.png as its dark shot (what the repositories have today, all dark). The gallery (0.8.9.6.3, an additive field
// lordos.org/themes/ shows; lord-server checks it and leaves it out of Appearance's copy) is screenshots/dark-1.png …
// dark-8.png and light-1.png … light-8.png (or .jpg), taken with server/tests/theme_gallery_headless.sh; --site-shots
// copies them too, as <id>-<mode>-<n>.<ext>. URLs are pinned to the clone's HEAD commit,
// or with --pin-<official|community> to an older commit of it that is already published (HEAD's texts are newer but
// not pushed yet): the pin must be an ancestor of HEAD and every pinned picture the same blob at both, so the hash in
// the catalog is the bytes GitHub serves. --release also refuses a pin that no remote-tracking branch contains (its
// URLs would not resolve).
// Community zips are lordos-theme-kit's `package` output, <dist>/<id>-<version>.zip: their size and SHA-256 go in
// the catalog, after checking that the archive's MANIFEST.json names the same id and version.
//
// Deterministic: `updated` is the newest HEAD commit time of the clones (or SOURCE_DATE_EPOCH), `expires` 90 days
// later, and `sequence` the previous catalog's (--previous) when nothing else changed, one more when something did. The
// same inputs give the same bytes. --release refuses what a published catalog can't have: a file not committed at
// HEAD, a missing zip, an --extra folder, or a language other than the 35 missing from a text.
// It never signs: it prints the command to run on the maintainer's LordOS (tools/release/sign-themes-catalog.sh).
import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { fileURLToPath, pathToFileURL } from 'node:url';
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';

const ROOT = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
export const SCHEMA = JSON.parse(fs.readFileSync(path.join(ROOT, 'docs/design/themes-catalog.schema.json'), 'utf8'));
export const LANGS = SCHEMA.$defs.langs.enum;
export const OFFICIAL_REPO = 'lordbasex/LordOS-themes-official';
export const COMMUNITY_REPO = 'lordbasex/LordOS-themes-community';
export const MAX_BYTES = 256 * 1024;          // the whole catalog; lord-server reads no more
export const GALLERY_MAX = 8;                 // gallery pictures per mode (lord-server's TC_GALLERY_MAX)
const DAY = 86400;
const sha = (b) => createHash('sha256').update(b).digest('hex');

// ---------- a JSON Schema subset (what themes-catalog.schema.json uses), no dependencies ----------
// type, const, enum, required, properties, additionalProperties, propertyNames, items, minItems, maxItems,
// uniqueItems, minLength, maxLength, pattern, minimum, maximum, $ref "#/$defs/…". Returns ["path: why", …].
export function validateSchema(schema, value, root = schema, at = '$') {
  const errs = [];
  const s = schema.$ref ? resolveRef(root, schema.$ref) : schema;
  const type = (v) => (v === null ? 'null' : Array.isArray(v) ? 'array' : Number.isInteger(v) ? 'integer' : typeof v);
  if (s.$ref) return validateSchema(s, value, root, at);
  if ('const' in s && value !== s.const) return [`${at}: must be ${JSON.stringify(s.const)}`];
  if (s.enum && !s.enum.includes(value)) return [`${at}: must be one of ${s.enum.join(', ')}`];
  if (s.type) {
    const t = type(value);
    const ok = s.type === t || (s.type === 'number' && (t === 'integer' || t === 'number'));
    if (!ok) return [`${at}: must be ${s.type}`];
  }
  if (typeof value === 'string') {
    const n = [...value].length;
    if (s.minLength != null && n < s.minLength) errs.push(`${at}: shorter than ${s.minLength}`);
    if (s.maxLength != null && n > s.maxLength) errs.push(`${at}: longer than ${s.maxLength}`);
    if (s.pattern && !new RegExp(s.pattern, 'u').test(value)) errs.push(`${at}: doesn't match ${s.pattern}`);
  }
  if (typeof value === 'number') {
    if (s.minimum != null && value < s.minimum) errs.push(`${at}: below ${s.minimum}`);
    if (s.maximum != null && value > s.maximum) errs.push(`${at}: above ${s.maximum}`);
  }
  if (Array.isArray(value)) {
    if (s.minItems != null && value.length < s.minItems) errs.push(`${at}: fewer than ${s.minItems} items`);
    if (s.maxItems != null && value.length > s.maxItems) errs.push(`${at}: more than ${s.maxItems} items`);
    if (s.uniqueItems && new Set(value.map((v) => JSON.stringify(v))).size !== value.length) errs.push(`${at}: repeated items`);
    if (s.items) value.forEach((v, i) => errs.push(...validateSchema(s.items, v, root, `${at}[${i}]`)));
  }
  if (type(value) === 'object') {
    for (const k of s.required || []) if (!(k in value)) errs.push(`${at}: missing ${k}`);
    for (const [k, v] of Object.entries(value)) {
      if (s.propertyNames) errs.push(...validateSchema(s.propertyNames, k, root, `${at}.${k} (name)`));
      if (s.properties && k in s.properties) errs.push(...validateSchema(s.properties[k], v, root, `${at}.${k}`));
      else if (s.additionalProperties === false) errs.push(`${at}: unexpected ${k}`);
      else if (s.additionalProperties && typeof s.additionalProperties === 'object') errs.push(...validateSchema(s.additionalProperties, v, root, `${at}.${k}`));
    }
  }
  return errs;
}
function resolveRef(root, ref) {
  if (!ref.startsWith('#/')) throw new Error(`unsupported $ref ${ref}`);
  return ref.slice(2).split('/').reduce((o, k) => o[k], root);
}

// ---------- the checks the schema can't say ----------
// release: a catalog to publish (every language of every text, no URL left unpinned).
export function checkCatalog(cat, { release = false, bytes = null } = {}) {
  const bad = validateSchema(SCHEMA, cat);
  if (bytes != null && bytes > MAX_BYTES) bad.push(`$: ${bytes} bytes, more than ${MAX_BYTES}`);
  if (bad.length) return bad;
  if (Date.parse(cat.expires) <= Date.parse(cat.updated)) bad.push('$.expires: not after updated');
  const cats = new Set();
  for (const c of cat.categories) { if (cats.has(c.id)) bad.push(`categories: ${c.id} twice`); cats.add(c.id); }
  const ids = new Set();
  cat.themes.forEach((t, i) => {
    const at = `themes[${i}] ${t.id}`;
    if (ids.has(t.id)) bad.push(`${at}: listed twice`);
    ids.add(t.id);
    for (const c of t.categories) if (!cats.has(c)) bad.push(`${at}: unknown category ${c}`);
    const repo = t.official ? OFFICIAL_REPO : COMMUNITY_REPO;
    if (!t.repo.startsWith(`https://github.com/${repo}/`)) bad.push(`${at}: repo must be in ${repo}`);
    for (const m of ['dark', 'light']) if (t.shots[m] && !t.shots[m].url.startsWith(`https://raw.githubusercontent.com/${repo}/`)) bad.push(`${at}: ${m} shot must be in ${repo}`);
    for (const m of ['dark', 'light']) {
      ((t.gallery && t.gallery[m]) || []).forEach((g, k) => {
        if (!g.url.startsWith(`https://raw.githubusercontent.com/${repo}/`)) bad.push(`${at}: ${m} gallery picture ${k + 1} must be in ${repo}`);
        if (!new RegExp(`/screenshots/${m}-${k + 1}\\.(png|jpg)$`).test(g.url)) bad.push(`${at}: ${m} gallery picture ${k + 1} must be screenshots/${m}-${k + 1}.png or .jpg`);
      });
    }
    if (t.official && t.zip) bad.push(`${at}: an official theme comes with LordOS and has no zip`);
    if (!t.official && !t.zip) bad.push(`${at}: a community theme needs its zip`);
    if (t.zip && !t.zip.url.endsWith(`/${t.id}-${t.version}/${t.id}-${t.version}.zip`)) bad.push(`${at}: zip URL must be …/${t.id}-${t.version}/${t.id}-${t.version}.zip`);
    const n = t.points.en.length;
    for (const [l, p] of Object.entries(t.points)) if (p.length !== n) bad.push(`${at}: points.${l} has ${p.length} lines, en has ${n}`);
    if (release) {
      for (const k of ['description', 'points']) { const miss = LANGS.filter((l) => !(l in t[k])); if (miss.length) bad.push(`${at}: ${k} missing ${miss.join(' ')}`); }
      if (!t.shots.dark && !t.shots.light) bad.push(`${at}: no screenshot`);
    }
  });
  if (release) for (const c of cat.categories) { const miss = LANGS.filter((l) => !(l in c.name)); if (miss.length) bad.push(`category ${c.id}: name missing ${miss.join(' ')}`); }
  // the order is part of the format: official first in the repository's order, then community by id
  const order = cat.themes.map((t) => t.official);
  if (order.indexOf(false) !== -1 && order.lastIndexOf(true) > order.indexOf(false)) bad.push('themes: official themes go first');
  const com = cat.themes.filter((t) => !t.official).map((t) => t.id);
  if (com.join() !== [...com].sort().join()) bad.push('themes: community themes go by id');
  for (const r of cat.revoked || []) if (cat.themes.some((t) => t.zip && t.zip.sha256 === r.sha256)) bad.push(`revoked: ${r.id} ${r.sha256.slice(0, 12)} is still listed`);
  return bad;
}

// The bytes: two-space JSON with a final newline, keys in the order built (the order is fixed by buildCatalog).
export const serialize = (cat) => `${JSON.stringify(cat, null, 2)}\n`;

// ---------- reading a theme zip's MANIFEST.json (lordos-theme-kit's package output) ----------
export function zipEntries(buf) {
  let eocd = -1;
  for (let i = buf.length - 22; i >= Math.max(0, buf.length - 22 - 65535); i--) if (buf.readUInt32LE(i) === 0x06054b50) { eocd = i; break; }
  if (eocd < 0) throw new Error('not a zip (no end of central directory)');
  const count = buf.readUInt16LE(eocd + 10), size = buf.readUInt32LE(eocd + 12), off = buf.readUInt32LE(eocd + 16);
  if (off + size > eocd) throw new Error('bad central directory');
  const out = [];
  for (let p = off, i = 0; i < count; i++) {
    if (buf.readUInt32LE(p) !== 0x02014b50) throw new Error('bad central directory entry');
    const method = buf.readUInt16LE(p + 10), csize = buf.readUInt32LE(p + 20), nlen = buf.readUInt16LE(p + 28);
    const elen = buf.readUInt16LE(p + 30), clen = buf.readUInt16LE(p + 32), local = buf.readUInt32LE(p + 42);
    const name = buf.toString('utf8', p + 46, p + 46 + nlen);
    out.push({ name, method, csize, local });
    p += 46 + nlen + elen + clen;
  }
  return out;
}
export function zipRead(buf, entry) {
  const p = entry.local;
  if (buf.readUInt32LE(p) !== 0x04034b50) throw new Error('bad local header');
  const start = p + 30 + buf.readUInt16LE(p + 26) + buf.readUInt16LE(p + 28);
  const body = buf.subarray(start, start + entry.csize);
  if (entry.method === 0) return body;
  if (entry.method === 8) return zlib.inflateRawSync(body, { maxOutputLength: 1 << 20 });
  throw new Error(`unsupported compression ${entry.method}`);
}
export function zipManifest(buf) {
  const ents = zipEntries(buf);
  const tops = new Set(ents.map((e) => e.name.split('/')[0]));
  if (tops.size !== 1) throw new Error('the archive must hold one folder');
  const [top] = tops;
  const m = ents.find((e) => e.name === `${top}/MANIFEST.json`);
  if (!m) throw new Error('no MANIFEST.json (make it with lordos-theme-kit: /lordos-theme package)');
  return { folder: top, manifest: JSON.parse(zipRead(buf, m).toString('utf8')) };
}

// ---------- the clones ----------
const git = (dir, args) => execFileSync('git', ['-C', dir, ...args], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }).trim();
function repoInfo(dir, pinAt = null, release = false) {
  let info;
  try { info = { dir, commit: git(dir, ['rev-parse', 'HEAD']), time: Number(git(dir, ['log', '-1', '--format=%ct'])) }; } catch { return { dir, commit: null, time: 0 }; }
  info.pin = info.commit;
  if (pinAt) {
    let full;
    try { full = git(dir, ['rev-parse', '--verify', `${pinAt}^{commit}`]); } catch { throw new Error(`${dir}: no commit ${pinAt} to pin to`); }
    try { git(dir, ['merge-base', '--is-ancestor', full, 'HEAD']); } catch { throw new Error(`${dir}: ${pinAt} is not an ancestor of HEAD`); }
    info.pin = full;
  }
  if (release) {
    let remote = '';
    try { remote = git(dir, ['branch', '-r', '--contains', info.pin]); } catch { /* none */ }
    if (!remote) throw new Error(`${dir}: ${info.pin.slice(0, 12)} is on no remote-tracking branch: push it (or --pin-… a published commit) so its URLs resolve`);
  }
  return info;
}
// the blob of rel at the pin is the one at HEAD (a pinned URL then serves the bytes hashed from the working tree)
function samePinned(info, rel) {
  if (info.pin === info.commit) return true;
  try { return git(info.dir, ['rev-parse', `${info.pin}:${rel}`]) === git(info.dir, ['rev-parse', `HEAD:${rel}`]); } catch { return false; }
}
function committed(info, rel) {
  if (!info.commit) return false;
  try { git(info.dir, ['cat-file', '-e', `HEAD:${rel}`]); return true; } catch { return false; }
}
const readJson = (f) => JSON.parse(fs.readFileSync(f, 'utf8'));
const exists = (f) => { try { return fs.statSync(f).isFile(); } catch { return false; } };

// One theme's entry. src: { dir (folder on disk), rel (its path in the repository), repo, info, official, base }.
function themeEntry(src, { listingsDir, dist, release, warn }) {
  const meta = readJson(path.join(src.dir, 'theme.json'));
  const id = src.id || meta.id || path.basename(src.dir);
  const own = path.join(src.dir, 'listing.json');
  const lf = exists(own) ? own : path.join(listingsDir, `${id}.json`);
  if (!exists(lf)) throw new Error(`${id}: no listing (${src.rel}/listing.json or ${path.relative(ROOT, lf)})`);
  const L = readJson(lf);
  const pin = src.info.pin || '0'.repeat(40);
  const need = (rel) => {
    if (!committed(src.info, rel)) {
      if (release) throw new Error(`${id}: ${rel} is not committed at HEAD of ${src.repo}`);
      warn(`${id}: ${rel} is not committed at HEAD of ${src.repo}: its URL won't resolve until it is`);
    }
  };
  const shots = {};
  for (const mode of ['dark', 'light']) {
    const f = ['png', 'jpg'].map((x) => `screenshots/${mode}.${x}`).find((r) => exists(path.join(src.dir, r)))
      || (mode === 'dark' && !['png', 'jpg'].some((x) => exists(path.join(src.dir, `screenshots/light.${x}`))) && exists(path.join(src.dir, 'screenshots/windows.png')) ? 'screenshots/windows.png' : null);
    if (!f) continue;
    const buf = fs.readFileSync(path.join(src.dir, f));
    const pub = `screenshots/${mode}${path.extname(f)}`;
    if (f !== pub) warn(`${id}: using ${f} as its ${mode} shot until ${pub} exists`);
    else {
      need(`${src.rel}/${f}`);
      if (src.info.commit && !samePinned(src.info, `${src.rel}/${f}`)) throw new Error(`${id}: ${src.rel}/${f} at the pinned ${src.info.pin.slice(0, 12)} is not the file at HEAD of ${src.repo}`);
    }
    shots[mode] = { url: `https://raw.githubusercontent.com/${src.repo}/${pin}/${src.rel}/${pub}`, size: buf.length, sha256: sha(buf), file: path.join(src.dir, f) };
  }
  if (!shots.dark && !shots.light) warn(`${id}: no screenshot yet (${src.rel}/screenshots/dark.png and light.png)`);
  // the gallery (0.8.9.6.3, additive): screenshots/<mode>-1.png (or .jpg), -2, … in order, at most GALLERY_MAX per mode
  const gallery = {};
  for (const mode of ['dark', 'light']) {
    const list = [];
    for (let n = 1; n <= GALLERY_MAX + 1; n++) {
      const f = ['png', 'jpg'].map((x) => `screenshots/${mode}-${n}.${x}`).find((r) => exists(path.join(src.dir, r)));
      if (!f) break;
      if (n > GALLERY_MAX) throw new Error(`${id}: more than ${GALLERY_MAX} ${mode} gallery pictures`);
      need(`${src.rel}/${f}`);
      if (src.info.commit && !samePinned(src.info, `${src.rel}/${f}`)) throw new Error(`${id}: ${src.rel}/${f} at the pinned ${src.info.pin.slice(0, 12)} is not the file at HEAD of ${src.repo}`);
      const buf = fs.readFileSync(path.join(src.dir, f));
      list.push({ url: `https://raw.githubusercontent.com/${src.repo}/${pin}/${src.rel}/${f}`, size: buf.length, sha256: sha(buf), file: path.join(src.dir, f) });
    }
    if (list.length) gallery[mode] = list;
  }
  const wp = meta.wallpaper && typeof meta.wallpaper === 'object' ? (meta.wallpaper.id || meta.wallpaper.default) : null;
  const sk = meta.sketch && typeof meta.sketch === 'object' ? Object.keys(meta.sketch).filter((k) => meta.sketch[k] === true) : null;
  const version = String(src.version || meta.version || '');
  const e = {
    id, name: meta.name, official: src.official, author: meta.author || 'LordOS',
    ...(meta.organization ? { organization: meta.organization } : {}),
    license: meta.license || 'MIT', version, minLordOS: String(src.minLordOS || meta.minLordOS || ''),
    categories: L.categories, description: L.description, points: L.points,
    ...(wp || L.wallpaper ? { wallpaper: wp || L.wallpaper } : {}),
    ...((sk && sk.length) || L.sketch ? { sketch: sk && sk.length ? sk : L.sketch } : {}),
    shots: Object.fromEntries(Object.entries(shots).map(([k, v]) => [k, { url: v.url, size: v.size, sha256: v.sha256 }])),
    ...(Object.keys(gallery).length ? { gallery: Object.fromEntries(Object.entries(gallery).map(([k, l]) => [k, l.map((v) => ({ url: v.url, size: v.size, sha256: v.sha256 }))])) } : {}),
    repo: `https://github.com/${src.repo}/tree/${pin}/${src.rel}`,
  };
  if (!src.official) {
    const file = dist ? path.join(dist, `${id}-${version}.zip`) : null;
    if (file && exists(file)) {
      const buf = fs.readFileSync(file);
      const { folder, manifest } = zipManifest(buf);
      if (folder !== id || manifest.id !== id || manifest.version !== version) throw new Error(`${id}: ${path.basename(file)} holds ${manifest.id}@${manifest.version} in ${folder}/`);
      e.zip = { url: `https://github.com/${COMMUNITY_REPO}/releases/download/${id}-${version}/${id}-${version}.zip`, size: buf.length, sha256: sha(buf) };
    } else if (release) throw new Error(`${id}: no ${id}-${version}.zip in ${dist || '(no --dist)'}`);
    else {
      warn(`${id}: no ${id}-${version}.zip in ${dist || '(no --dist)'}: a placeholder zip entry (size 22, hash of nothing) stands in`);
      e.zip = { url: `https://github.com/${COMMUNITY_REPO}/releases/download/${id}-${version}/${id}-${version}.zip`, size: 22, sha256: sha(Buffer.alloc(0)) };
    }
  }
  return { entry: e, shots, gallery };
}

// The catalog from the clones. Returns { catalog, bytes, shots: { id: { dark: file, light: file } }, warnings }.
export function buildCatalog({ official, community, extra = [], listingsDir = path.join(ROOT, 'tools/themes-catalog/listings'),
  categoriesFile = path.join(ROOT, 'tools/themes-catalog/categories.json'), dist = null, previous = null, release = false, now = null,
  pinOfficial = null, pinCommunity = null } = {}) {
  const warnings = [];
  const warn = (m) => warnings.push(m);
  if (release && extra.length) throw new Error('--extra is for fixtures and reviews, never a published catalog');
  const srcs = [];
  const times = [];
  if (official) {
    const info = repoInfo(official, pinOfficial, release);
    times.push(info.time);
    const idx = readJson(path.join(official, 'themes.json'));
    for (const t of idx.themes) {
      if (t.official !== true) { warn(`${t.id}: not official in ${OFFICIAL_REPO}/themes.json, left out`); continue; }
      srcs.push({ id: t.id, dir: path.join(official, t.folder), rel: t.folder, repo: OFFICIAL_REPO, info, official: true, version: t.version, minLordOS: t.minLordOS });
    }
  }
  const comm = [];
  if (community) {
    const info = repoInfo(community, pinCommunity, release);
    times.push(info.time);
    for (const d of fs.readdirSync(community, { withFileTypes: true }).filter((x) => x.isDirectory() && !x.name.startsWith('.')).map((x) => x.name).sort()) {
      const tj = path.join(community, d, 'theme.json');
      if (!exists(tj)) continue;
      if (readJson(tj).community !== true) { warn(`${d}: theme.json doesn't say "community": true, left out`); continue; }
      comm.push({ dir: path.join(community, d), rel: d, repo: COMMUNITY_REPO, info, official: false });
    }
  }
  for (const d of extra) comm.push({ dir: path.resolve(d), rel: path.basename(path.resolve(d)), repo: COMMUNITY_REPO, info: { dir: d, commit: null, time: 0 }, official: false });
  const built = [...srcs, ...comm].map((s) => themeEntry(s, { listingsDir, dist, release, warn }));
  const themes = [...built.filter((b) => b.entry.official), ...built.filter((b) => !b.entry.official).sort((a, b) => (a.entry.id < b.entry.id ? -1 : 1))];
  const epoch = now != null ? now : process.env.SOURCE_DATE_EPOCH ? Number(process.env.SOURCE_DATE_EPOCH) : Math.max(0, ...times);
  if (!epoch) throw new Error('no time to date the catalog: no commit in the clones and no SOURCE_DATE_EPOCH');
  const iso = (s) => new Date(s * 1000).toISOString().replace(/\.\d{3}Z$/, 'Z');
  const body = {
    categories: readJson(categoriesFile).categories,
    themes: themes.map((b) => b.entry),
    ...(previous && previous.revoked ? { revoked: previous.revoked } : {}),
  };
  // the same content keeps the previous sequence and dates; anything else is one more
  const same = previous && JSON.stringify({ categories: previous.categories, themes: previous.themes, ...(previous.revoked ? { revoked: previous.revoked } : {}) }) === JSON.stringify(body);
  const catalog = same
    ? { format: 1, kind: 'lordos-themes-catalog', sequence: previous.sequence, updated: previous.updated, expires: previous.expires, ...body }
    : { format: 1, kind: 'lordos-themes-catalog', sequence: previous ? previous.sequence + 1 : 1, updated: iso(epoch), expires: iso(epoch + 90 * DAY), ...body };
  if (previous && !same && Date.parse(catalog.updated) < Date.parse(previous.updated)) throw new Error(`the clones are older than the previous catalog (${previous.updated}): pull them first`);
  const bytes = serialize(catalog);
  const bad = checkCatalog(catalog, { release, bytes: Buffer.byteLength(bytes) });
  if (bad.length) throw new Error(`the catalog doesn't validate:\n  ${bad.join('\n  ')}`);
  const shots = Object.fromEntries(themes.map((b) => [b.entry.id, Object.fromEntries(Object.entries(b.shots).map(([k, v]) => [k, v.file]))]));
  const gallery = Object.fromEntries(themes.map((b) => [b.entry.id, Object.fromEntries(Object.entries(b.gallery).map(([k, l]) => [k, l.map((v) => v.file)]))]));
  return { catalog, bytes, shots, gallery, warnings };
}

// ---------- command line ----------
function args(argv) {
  const o = { _: [], extra: [] };
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (a === '--release') o.release = true;
    else if (a === '--extra') o.extra.push(argv[++i]);
    else if (a.startsWith('--')) o[a.slice(2)] = argv[++i];
    else o._.push(a);
  }
  return o;
}
const sibling = (...names) => names.map((n) => path.join(path.dirname(ROOT), n)).find((d) => fs.existsSync(path.join(d, '.git')));

function main(argv) {
  const o = args(argv.slice(2));
  const cmd = o._[0];
  if (cmd === 'check') {
    const f = o._[1];
    if (!f) { console.error('usage: themes-catalog.mjs check <catalog.json> [--release]'); return 2; }
    const raw = fs.readFileSync(f);
    const bad = checkCatalog(JSON.parse(raw), { release: !!o.release, bytes: raw.length });
    if (raw.toString('utf8') !== serialize(JSON.parse(raw))) bad.push('$: not in the tool\'s canonical form (two spaces, final newline)');
    if (bad.length) { console.error(`themes-catalog: ${f}:\n  ${bad.join('\n  ')}`); return 1; }
    console.log(`themes-catalog: ${f} is valid${o.release ? ' for release' : ''}`);
    return 0;
  }
  if (cmd !== 'build') { console.error('usage: themes-catalog.mjs build|check … (see the head of this file)'); return 2; }
  const official = o.official || process.env.THEMES_OFFICIAL || sibling('LordOS-themes-official', 'LordOS-themes');
  const community = o.community || process.env.THEMES_COMMUNITY || sibling('LordOS-themes-community');
  if (!official) { console.error('themes-catalog: no clone of LordOS-themes-official (--official <dir>)'); return 2; }
  const out = path.resolve(o.out || path.join(ROOT, 'web/content/themes/catalog.json'));
  const prevFile = o.previous || (exists(out) ? out : null);
  const previous = prevFile ? readJson(prevFile) : null;
  const r = buildCatalog({ official, community, extra: o.extra, dist: o.dist ? path.resolve(o.dist) : null, previous, release: !!o.release,
    pinOfficial: o['pin-official'] || null, pinCommunity: o['pin-community'] || null,
    ...(o.listings ? { listingsDir: path.resolve(o.listings) } : {}), ...(o.categories ? { categoriesFile: path.resolve(o.categories) } : {}) });
  for (const w of r.warnings) console.warn(`themes-catalog: warning: ${w}`);
  fs.mkdirSync(path.dirname(out), { recursive: true });
  const changed = !exists(out) || fs.readFileSync(out, 'utf8') !== r.bytes;
  if (changed) { fs.writeFileSync(out, r.bytes); try { fs.rmSync(`${out}.sig`); } catch { /* none */ } }
  if (o['site-shots']) {
    const dir = path.resolve(o['site-shots']);
    fs.mkdirSync(dir, { recursive: true });
    for (const [id, m] of Object.entries(r.shots)) for (const [mode, f] of Object.entries(m)) fs.copyFileSync(f, path.join(dir, `${id}-${mode}${path.extname(f)}`));
    for (const [id, m] of Object.entries(r.gallery)) for (const [mode, l] of Object.entries(m)) l.forEach((f, i) => fs.copyFileSync(f, path.join(dir, `${id}-${mode}-${i + 1}${path.extname(f)}`)));
  }
  const c = r.catalog;
  console.log(`themes-catalog: ${path.relative(process.cwd(), out)}${changed ? '' : ' (unchanged)'}: sequence ${c.sequence}, ${c.themes.length} themes (${c.themes.filter((t) => t.official).length} official), ${Buffer.byteLength(r.bytes)} bytes, sha256 ${sha(r.bytes)}`);
  console.log(`  to sign, on the maintainer's LordOS (release key): tools/release/sign-themes-catalog.sh ${path.relative(ROOT, out)}`);
  console.log(`  it writes ${path.basename(out)}.sig (base64 Ed25519 over these exact bytes) and checks it with tools/release/lordos-release.pub.pem`);
  return 0;
}

if (import.meta.url === pathToFileURL(process.argv[1] || '').href) {
  try { process.exit(main(process.argv)); } catch (e) { console.error(`themes-catalog: ${e.message}`); process.exit(1); }
}
