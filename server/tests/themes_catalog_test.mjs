// themes_catalog_test.mjs — tools/themes-catalog.mjs: the schema validator, the checks a published catalog needs, the
// zip manifest reader, and that the same clones give the same bytes (docs/design/THEMES-CATALOG.md).
//   node server/tests/themes_catalog_test.mjs
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { SCHEMA, validateSchema, checkCatalog, buildCatalog, serialize, zipManifest } from '../../tools/themes-catalog.mjs';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
let pass = 0, fail = 0;
const test = (name, fn) => { try { fn(); pass++; } catch (e) { fail++; console.error(`FAIL ${name}\n  ${e.message.split('\n').join('\n  ')}`); } };
const sha = (b) => createHash('sha256').update(b).digest('hex');
const clone = (o) => JSON.parse(JSON.stringify(o));
const H = 'a'.repeat(40);
const T3 = (s) => ({ en: s, es: s, pt: s });

function theme(id, official, extra = {}) {
  const repo = official ? 'LordOS-themes-official' : 'LordOS-themes-community';
  return {
    id, name: id[0].toUpperCase() + id.slice(1), official, author: 'Someone', license: 'MIT', version: '1.0.0', minLordOS: '0.8.9.6.2',
    categories: ['minimal'], description: T3('A theme.'), points: { en: ['One', 'Two'], es: ['Uno', 'Dos'], pt: ['Um', 'Dois'] },
    shots: { dark: { url: `https://raw.githubusercontent.com/lordbasex/${repo}/${H}/${id}/screenshots/dark.png`, size: 10, sha256: sha('x') } },
    repo: `https://github.com/lordbasex/${repo}/tree/${H}/${id}`,
    ...(official ? {} : { zip: { url: `https://github.com/lordbasex/LordOS-themes-community/releases/download/${id}-1.0.0/${id}-1.0.0.zip`, size: 100, sha256: sha('z') } }),
    ...extra,
  };
}
const base = () => ({
  format: 1, kind: 'lordos-themes-catalog', sequence: 3, updated: '2026-11-28T12:00:00Z', expires: '2027-02-26T12:00:00Z',
  categories: [{ id: 'minimal', name: T3('Minimal') }],
  themes: [theme('flow', true), theme('aurora', false), theme('zen', false)],
});

// ---------- the validator itself ----------
test('validator: types, patterns, required, additional properties, $ref', () => {
  const s = { type: 'object', required: ['a'], additionalProperties: false, properties: { a: { $ref: '#/$defs/n' }, b: { type: 'string', pattern: '^x+$', maxLength: 3 } }, $defs: { n: { type: 'integer', minimum: 1 } } };
  assert.deepEqual(validateSchema(s, { a: 2, b: 'xx' }), []);
  assert.equal(validateSchema(s, { b: 'xx' }).length, 1);
  assert.equal(validateSchema(s, { a: 0 }).length, 1);
  assert.equal(validateSchema(s, { a: 1.5 }).length, 1);
  assert.equal(validateSchema(s, { a: 1, b: 'xy' }).length, 1);
  assert.equal(validateSchema(s, { a: 1, b: 'xxxx' }).length, 1);
  assert.equal(validateSchema(s, { a: 1, c: 1 }).length, 1);
  assert.equal(validateSchema({ type: 'array', uniqueItems: true, items: { enum: ['a', 'b'] } }, ['a', 'a']).length, 1);
  assert.equal(validateSchema({ type: 'object', propertyNames: { enum: ['en'] } }, { fr: 1 }).length, 1);
});

// ---------- the checks ----------
test('a good catalog passes', () => assert.deepEqual(checkCatalog(base()), []));
test('the committed fixture (web/content/themes/catalog.json) passes, in canonical form', () => {
  const f = path.join(ROOT, 'web/content/themes/catalog.json');
  const raw = fs.readFileSync(f, 'utf8');
  assert.deepEqual(checkCatalog(JSON.parse(raw), { bytes: Buffer.byteLength(raw) }), []);
  assert.equal(serialize(JSON.parse(raw)), raw);
});
const bad = (what, change, re) => test(`refused: ${what}`, () => {
  const c = base(); change(c);
  const errs = checkCatalog(c);
  assert.ok(errs.length, 'no error');
  if (re) assert.ok(errs.some((e) => re.test(e)), errs.join('; '));
});
bad('another kind (a code manifest can never pass as a catalog)', (c) => { c.kind = 'lordos-system-code'; }, /kind/);
bad('format 2', (c) => { c.format = 2; });
bad('sequence 0', (c) => { c.sequence = 0; });
bad('a date that is not UTC', (c) => { c.updated = '2026-11-28T12:00:00-03:00'; });
bad('expires before updated', (c) => { c.expires = '2026-01-01T00:00:00Z'; }, /expires/);
bad('an official theme with a zip', (c) => { c.themes[0].zip = c.themes[1].zip; }, /no zip/);
bad('a community theme without a zip', (c) => { delete c.themes[1].zip; }, /needs its zip/);
bad('a zip URL that is not the release asset', (c) => { c.themes[1].zip.url = 'https://github.com/lordbasex/LordOS-themes-community/releases/download/aurora-1.0.0/other-1.0.0.zip'; }, /zip URL/);
bad('a zip from anywhere else', (c) => { c.themes[1].zip.url = 'https://example.com/aurora-1.0.0.zip'; });
bad('a zip over 32 MB', (c) => { c.themes[1].zip.size = 33554433; });
bad('a short hash', (c) => { c.themes[1].zip.sha256 = 'abc'; });
bad('a community theme in the official repository', (c) => { c.themes[1].repo = c.themes[0].repo.replace('flow', 'aurora'); }, /repo must be/);
bad('a screenshot not pinned to a commit', (c) => { c.themes[0].shots.dark.url = 'https://raw.githubusercontent.com/lordbasex/LordOS-themes-official/main/flow/screenshots/dark.png'; });
bad('a screenshot over 4 MB', (c) => { c.themes[0].shots.dark.size = 4194305; });
bad('an unknown category', (c) => { c.themes[0].categories = ['nope']; }, /unknown category/);
bad('a text without Portuguese', (c) => { delete c.themes[0].description.pt; });
bad('a language LordOS does not have', (c) => { c.themes[0].description.xx = 'x'; });
bad('a control character', (c) => { c.themes[0].description.en = 'a\u0007b'; });
bad('a bidi override', (c) => { c.themes[0].name = 'Flow‮'; });
bad('a name over 80 characters', (c) => { c.themes[0].name = 'x'.repeat(81); });
bad('points with different lengths per language', (c) => { c.themes[0].points.es = ['Uno']; }, /points\.es/);
bad('a theme listed twice', (c) => { c.themes.push(clone(c.themes[2])); }, /twice/);
bad('an id with capitals', (c) => { c.themes[2].id = 'Zen'; });
bad('a community theme before an official one', (c) => { c.themes.reverse(); }, /official themes go first|by id/);
bad('community themes out of order', (c) => { [c.themes[1], c.themes[2]] = [c.themes[2], c.themes[1]]; }, /by id/);
bad('a revoked archive still listed', (c) => { c.revoked = [{ id: 'aurora', sha256: c.themes[1].zip.sha256, reason: 'security' }]; }, /still listed/);
const gpic = (repo, id, m, n) => ({ url: `https://raw.githubusercontent.com/lordbasex/${repo}/${H}/${id}/screenshots/${m}-${n}.png`, size: 10, sha256: sha('g') });
test('the gallery (0.8.9.6.3, additive): up to 8 pictures per mode, in order', () => {
  const c = base();
  c.themes[0].gallery = { dark: [1, 2, 3].map((n) => gpic('LordOS-themes-official', 'flow', 'dark', n)), light: [gpic('LordOS-themes-official', 'flow', 'light', 1)] };
  assert.deepEqual(checkCatalog(c), []);
});
bad('a gallery picture out of order', (c) => { c.themes[0].gallery = { dark: [gpic('LordOS-themes-official', 'flow', 'dark', 2)] }; }, /dark-1/);
bad('a light gallery picture in the dark list', (c) => { c.themes[0].gallery = { dark: [gpic('LordOS-themes-official', 'flow', 'light', 1)] }; }, /dark-1/);
bad('a gallery picture in the other repository', (c) => { c.themes[0].gallery = { dark: [gpic('LordOS-themes-community', 'flow', 'dark', 1)] }; }, /must be in/);
bad('nine gallery pictures', (c) => { c.themes[0].gallery = { dark: [1, 2, 3, 4, 5, 6, 7, 8, 9].map((n) => gpic('LordOS-themes-official', 'flow', 'dark', n)) }; }, /more than 8/);
bad('a gallery mode that does not exist', (c) => { c.themes[0].gallery = { dusk: [] }; }, /unexpected/);
bad('an unknown field (no tracking fields can slip in)', (c) => { c.themes[0].analytics = 'https://x'; }, /unexpected/);
test('refused: more than 256 KB', () => assert.ok(checkCatalog(base(), { bytes: 256 * 1024 + 1 }).some((e) => /bytes/.test(e))));
test('release: every one of the 35 languages, and a screenshot', () => {
  const c = base();
  assert.ok(checkCatalog(c, { release: true }).some((e) => /description missing fr/.test(e)));
  const langs = SCHEMA.$defs.langs.enum;
  const all = (v) => Object.fromEntries(langs.map((l) => [l, v]));
  for (const t of c.themes) { t.description = all('A theme.'); t.points = all(['One']); }
  c.categories[0].name = all('Minimal');
  assert.deepEqual(checkCatalog(c, { release: true }), []);
  delete c.themes[0].shots.dark;
  assert.ok(checkCatalog(c, { release: true }).some((e) => /no screenshot/.test(e)));
});

// ---------- zips ----------
function storedZip(files) {     // a tiny stored (method 0) zip writer for the test
  const locals = [], cents = []; let off = 0;
  for (const [name, data] of files) {
    const n = Buffer.from(name), d = Buffer.from(data);
    const lh = Buffer.alloc(30); lh.writeUInt32LE(0x04034b50, 0); lh.writeUInt32LE(d.length, 18); lh.writeUInt32LE(d.length, 22); lh.writeUInt16LE(n.length, 26);
    const ch = Buffer.alloc(46); ch.writeUInt32LE(0x02014b50, 0); ch.writeUInt32LE(d.length, 20); ch.writeUInt32LE(d.length, 24); ch.writeUInt16LE(n.length, 28); ch.writeUInt32LE(off, 42);
    locals.push(lh, n, d); cents.push(ch, n); off += 30 + n.length + d.length;
  }
  const cd = Buffer.concat(cents);
  const e = Buffer.alloc(22); e.writeUInt32LE(0x06054b50, 0); e.writeUInt16LE(files.length, 8); e.writeUInt16LE(files.length, 10); e.writeUInt32LE(cd.length, 12); e.writeUInt32LE(off, 16);
  return Buffer.concat([...locals, cd, e]);
}
test('zip: the manifest of a kit package is read', () => {
  const z = storedZip([['aurora/MANIFEST.json', JSON.stringify({ id: 'aurora', version: '1.0.0' })], ['aurora/theme.json', '{}']]);
  assert.deepEqual(zipManifest(z), { folder: 'aurora', manifest: { id: 'aurora', version: '1.0.0' } });
});
test('zip: two folders, no manifest, not a zip', () => {
  assert.throws(() => zipManifest(storedZip([['a/MANIFEST.json', '{}'], ['b/x', '']])), /one folder/);
  assert.throws(() => zipManifest(storedZip([['a/theme.json', '{}']])), /MANIFEST/);
  assert.throws(() => zipManifest(Buffer.from('nope')), /not a zip/);
});

// ---------- building from clones: deterministic, sequence rules ----------
let haveGit = true;
try { execFileSync('git', ['--version'], { stdio: 'ignore' }); } catch { haveGit = false; }
if (!haveGit) console.log('skipped: needs git (the build tests)');
else {
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'themes-catalog-'));
  const gitc = (dir, ...a) => execFileSync('git', ['-C', dir, ...a], { stdio: 'ignore', env: { ...process.env, GIT_AUTHOR_DATE: '2026-11-28T12:00:00Z', GIT_COMMITTER_DATE: '2026-11-28T12:00:00Z', GIT_AUTHOR_NAME: 't', GIT_AUTHOR_EMAIL: 't@x', GIT_COMMITTER_NAME: 't', GIT_COMMITTER_EMAIL: 't@x' } });
  const put = (f, s) => { fs.mkdirSync(path.dirname(f), { recursive: true }); fs.writeFileSync(f, s); };
  const off = path.join(tmp, 'official'), com = path.join(tmp, 'community'), lst = path.join(tmp, 'listings'), dist = path.join(tmp, 'dist');
  const listing = JSON.stringify({ categories: ['minimal'], description: T3('A theme.'), points: T3(['One']) });
  put(path.join(off, 'themes.json'), JSON.stringify({ themes: [{ id: 'default', folder: 'flow', version: '0.8.9.6.3', minLordOS: '0.8.9.6.3', official: true }] }));
  put(path.join(off, 'flow/theme.json'), JSON.stringify({ name: 'Flow', author: 'Federico Pereira', organization: 'IPERFEX', license: 'MIT', wallpaper: { id: 'lumo-celestial' } }));
  put(path.join(off, 'flow/listing.json'), listing);
  put(path.join(off, 'flow/screenshots/dark.png'), 'dark');
  put(path.join(off, 'flow/screenshots/light.png'), 'light');
  put(path.join(off, 'flow/screenshots/dark-1.png'), 'g-dark-1');
  put(path.join(off, 'flow/screenshots/dark-2.png'), 'g-dark-2');
  put(path.join(off, 'flow/screenshots/dark-4.png'), 'g-dark-4, after a gap: not in the gallery');
  put(path.join(off, 'flow/screenshots/light-1.jpg'), 'g-light-1');
  put(path.join(com, 'aurora/theme.json'), JSON.stringify({ id: 'aurora', name: 'Aurora', community: true, author: 'Ana', license: 'MIT', version: '1.2.0', minLordOS: '0.8.9.6.2', sketch: { dock: true } }));
  put(path.join(com, 'aurora/screenshots/dark.png'), 'adark');
  put(path.join(com, 'notatheme/README.md'), 'x');
  put(path.join(lst, 'aurora.json'), listing);
  // each clone has a published copy (a bare "origin"), so --release finds its HEAD on a remote-tracking branch
  for (const d of [off, com]) {
    gitc(d, 'init', '-q'); gitc(d, 'add', '-A'); gitc(d, 'commit', '-q', '-m', 'x');
    gitc(tmp, 'init', '-q', '--bare', `${d}.git`); gitc(d, 'remote', 'add', 'origin', `${d}.git`); gitc(d, 'push', '-q', 'origin', 'HEAD:refs/heads/main'); gitc(d, 'fetch', '-q', 'origin');
  }
  fs.mkdirSync(dist);
  fs.writeFileSync(path.join(dist, 'aurora-1.2.0.zip'), storedZip([['aurora/MANIFEST.json', JSON.stringify({ id: 'aurora', version: '1.2.0' })]]));
  const opts = { official: off, community: com, listingsDir: lst, dist };
  test('build: the same clones give the same bytes', () => {
    const a = buildCatalog(opts), b = buildCatalog(opts);
    assert.equal(a.bytes, b.bytes);
    assert.equal(a.catalog.sequence, 1);
    assert.equal(a.catalog.updated, '2026-11-28T12:00:00Z');
    assert.equal(a.catalog.expires, '2027-02-26T12:00:00Z');
  });
  test('build: what goes in each entry', () => {
    const { catalog } = buildCatalog(opts);
    const [flow, aurora] = catalog.themes;
    assert.equal(flow.id, 'default'); assert.equal(flow.official, true); assert.equal(flow.wallpaper, 'lumo-celestial');
    assert.equal(flow.version, '0.8.9.6.3'); assert.equal(flow.organization, 'IPERFEX'); assert.equal(flow.zip, undefined);
    assert.equal(flow.shots.light.sha256, sha('light'));
    assert.match(flow.shots.dark.url, /^https:\/\/raw\.githubusercontent\.com\/lordbasex\/LordOS-themes-official\/[0-9a-f]{40}\/flow\/screenshots\/dark\.png$/);
    assert.equal(aurora.official, false); assert.deepEqual(aurora.sketch, ['dock']);
    assert.equal(aurora.zip.sha256, sha(fs.readFileSync(path.join(dist, 'aurora-1.2.0.zip'))));
    assert.equal(catalog.themes.length, 2, 'a folder without theme.json is not a theme');
    assert.deepEqual(flow.gallery.dark.map((g) => g.sha256), [sha('g-dark-1'), sha('g-dark-2')], 'the gallery in order, up to the first gap');
    assert.match(flow.gallery.light[0].url, /\/[0-9a-f]{40}\/flow\/screenshots\/light-1\.jpg$/);
    assert.equal(aurora.gallery, undefined, 'no gallery pictures, no field');
  });
  test('build: --site-shots material: the gallery files by id, mode and number', () => {
    const r = buildCatalog(opts);
    assert.deepEqual(r.gallery.default.dark.map((f) => path.basename(f)), ['dark-1.png', 'dark-2.png']);
    assert.deepEqual(r.gallery.aurora, {});
  });
  test('build: nothing changed keeps the sequence and dates; a change is one more', () => {
    const first = buildCatalog(opts).catalog;
    const again = buildCatalog({ ...opts, previous: first, now: Date.parse('2026-12-01T00:00:00Z') / 1000 });
    assert.equal(again.catalog.sequence, 1); assert.equal(again.catalog.updated, first.updated);
    const prev = { ...clone(first), sequence: 7 };
    prev.themes[0].name = 'Old';
    const next = buildCatalog({ ...opts, previous: prev });
    assert.equal(next.catalog.sequence, 8);
  });
  test('build: clones older than the previous catalog are refused (no rollback)', () => {
    const first = buildCatalog(opts).catalog;
    const prev = { ...clone(first), updated: '2027-01-01T00:00:00Z', expires: '2027-04-01T00:00:00Z' };
    prev.themes[0].name = 'Other';
    assert.throws(() => buildCatalog({ ...opts, previous: prev }), /older/);
  });
  test('build: a zip whose manifest names another version is refused', () => {
    const d2 = path.join(tmp, 'dist2'); fs.mkdirSync(d2);
    fs.writeFileSync(path.join(d2, 'aurora-1.2.0.zip'), storedZip([['aurora/MANIFEST.json', JSON.stringify({ id: 'aurora', version: '1.1.0' })]]));
    assert.throws(() => buildCatalog({ ...opts, dist: d2 }), /holds aurora@1\.1\.0/);
  });
  test('build --release: a missing zip, an --extra folder and missing languages are refused', () => {
    assert.throws(() => buildCatalog({ ...opts, dist: path.join(tmp, 'none'), release: true }), /no aurora-1\.2\.0\.zip/);
    assert.throws(() => buildCatalog({ ...opts, extra: [path.join(com, 'aurora')], release: true }), /--extra/);
    assert.throws(() => buildCatalog({ ...opts, release: true }), /missing fr/);
  });
  test('build: an uncommitted screenshot is a warning, refused for release', () => {
    put(path.join(com, 'aurora/screenshots/light.png'), 'new');
    const r = buildCatalog(opts);
    assert.ok(r.warnings.some((w) => /light\.png is not committed/.test(w)));
    assert.throws(() => buildCatalog({ ...opts, release: true }), /not committed/);
  });
  // a new commit that isn't pushed yet (the listing's texts): --release refuses it, --pin-official names the published one
  const published = execFileSync('git', ['-C', off, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim();
  put(path.join(off, 'flow/listing.json'), JSON.stringify({ categories: ['minimal'], description: T3('A newer text.'), points: T3(['One']) }));
  gitc(off, 'commit', '-q', '-am', 'listing');
  test('build --release: a HEAD on no remote-tracking branch is refused (its URLs would not resolve)', () => {
    assert.throws(() => buildCatalog({ ...opts, release: true }), /on no remote-tracking branch/);
    assert.throws(() => buildCatalog({ ...opts, release: true, pinOfficial: published }), /aurora\/screenshots\/light\.png is not committed/, 'the published pin passes that check (and the next one fails)');
  });
  test('build --pin-official: URLs at the published commit, the texts from HEAD', () => {
    const { catalog } = buildCatalog({ ...opts, pinOfficial: published });
    const flow = catalog.themes[0];
    assert.ok(flow.shots.dark.url.includes(`/${published}/flow/screenshots/dark.png`));
    assert.equal(flow.repo, `https://github.com/lordbasex/LordOS-themes-official/tree/${published}/flow`);
    assert.equal(flow.description.en, 'A newer text.');
  });
  test('build --pin-official: refused when a picture differs at the pin, or the pin is not an ancestor', () => {
    put(path.join(off, 'flow/screenshots/dark.png'), 'dark, retaken');
    gitc(off, 'commit', '-q', '-am', 'shot');
    assert.throws(() => buildCatalog({ ...opts, pinOfficial: published }), /dark\.png at the pinned [0-9a-f]{12} is not the file at HEAD/);
    const other = execFileSync('git', ['-C', com, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim();
    assert.throws(() => buildCatalog({ ...opts, pinOfficial: other }), /no commit|not an ancestor/);
  });
  fs.rmSync(tmp, { recursive: true, force: true });
}

console.log(`themes-catalog-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
