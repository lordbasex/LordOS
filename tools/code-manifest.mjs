// Writes code-manifest.json: the size and SHA-256 of every file LordOS runs as its own code (see
// docs/SIGNING.md, "Verified system code"), and (0.8.9.6.3) one manifest per package LordOS ships apart from
// lordos, code-manifest.d/<package>.json (docs/SIGNING.md, "Package manifests"). lord-server checks each file
// against the manifest that owns it before loading it (server/src/sec/codesig.c); tools/release/sign-code.sh signs
// them all with the LordOS release key.
//
//   node tools/code-manifest.mjs [--root <dir>] [--check]
//
// <dir> (default: the repository) holds themes/ and assets/ as installed (/usr/lib/lordos has the
// same layout). The output is deterministic: the same files give the same bytes, so a signature
// made on the maintainer's machine stays valid for the .debs, the ISO and the Raspberry Pi image.
// If a manifest changes, its .sig next to it no longer matches and is removed.
// --check: only compare with the existing manifests (exit 1 if one would change).
//
// code-manifest.json lists: themes/*/theme.bundle.js outside the packages' territory (Flow and the login screen:
// the shell, the SDK, the runtime and every native app), assets/app-host.bundle.js (React + SDK of isolated apps),
// assets/theme-host.bundle.js and assets/sysapps/*/app.js (system apps that run as their own process).
// code-manifest.d/lordos-themes.json lists themes/<id>/theme.bundle.js for the ids in PACKAGES below, with
// "package", its own "version" (lordos's, or <lordos>+t<N> for a rebuild between releases: THEMES_SERIAL=N, kept
// from the existing manifest while lordos's version doesn't change) and "lordos" (the version it was built with:
// each bundle embeds that release's SDK and apps, so lord-server uses it only next to that code-manifest.json).
// Also listed, though browsers read them and not lord-server: LordOS's own extension, assets/browser/passwords/** (Firefox) and
// assets/browser/passwords.crx and .json (Chromium and Chrome, once it is signed): docs/PASSWORDS-BROWSER.md.
// Also listed (read only through codesig_load): themes/<id>/assets/aquarium/*.glb, the Cube theme's fish models.
// Not listed (data, not code): fonts, locales, icons, images, help articles, theme.json and the sysapps'
// manifest.json (window size only).
import { createHash } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import fs from 'node:fs';
import path from 'node:path';

const repo = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const args = process.argv.slice(2);
const at = args.indexOf('--root');
const root = at >= 0 ? path.resolve(args[at + 1]) : repo;
const check = args.includes('--check');

// The packages and the theme ids each one owns: the same table as `pkgs` in server/src/sec/codesig.c, which is the
// one that decides (server/tests/codesig_pkgs_test.mjs checks they agree). Flow (default) and the login screen
// (greeter) stay in lordos, so a desktop always starts with lordos alone.
export const PACKAGES = { 'lordos-themes': ['classic', 'cube', 'luna', 'workspaces'] };
export const PKG_DIR = 'code-manifest.d';

// the package whose territory holds rel, or null (LordOS's core code)
export function ownerOf(rel) {
  const m = /^themes\/([^/]+)\/./.exec(rel);
  if (!m) return null;
  for (const [pkg, ids] of Object.entries(PACKAGES)) if (ids.includes(m[1])) return pkg;
  return null;
}

// byte order, as lord-server compares paths with strcmp
const byteSort = (a, b) => Buffer.compare(Buffer.from(a), Buffer.from(b));

function allCodeFiles(dir) {
  const out = [];
  const add = (rel) => { try { if (fs.lstatSync(path.join(dir, rel)).isFile()) out.push(rel); } catch { /* not built */ } };
  const list = (rel) => { try { return fs.readdirSync(path.join(dir, rel)).sort(); } catch { return []; } };
  // a theme is a folder with its theme.json: a bundle left behind by a theme that left the tree (0.8.9.6.3: themes/celeste
  // in a checkout, git-ignored) is never listed, so it is never signed or shipped
  for (const t of list('themes')) {
    if (!fs.existsSync(path.join(dir, 'themes', t, 'theme.json'))) continue;
    add(`themes/${t}/theme.bundle.js`);
    // (the desktop cube, approved by the maintainer on 2026-12-06) a theme's aquarium models: lord-server reads them only
    // through codesig_load (server/src/cube/aquarium.c, gltf.c), so they are listed like code. Only that folder, only .glb
    for (const m of list(`themes/${t}/assets/aquarium`)) if (/^[A-Za-z0-9_-]{1,64}\.glb$/.test(m)) add(`themes/${t}/assets/aquarium/${m}`);
  }
  add('assets/app-host.bundle.js');
  add('assets/theme-host.bundle.js');   // (0.8.9.6.2) the host of a community theme (runtime/theme-host.js)
  for (const a of list('assets/sysapps')) add(`assets/sysapps/${a}/app.js`);
  const ext = (rel) => { for (const f of list(rel)) { if (/^[A-Za-z0-9_.-]+$/.test(f)) { add(`${rel}/${f}`); ext(`${rel}/${f}`); } } };
  ext('assets/browser/passwords');
  for (const f of ['passwords.crx', 'passwords.json']) add(`assets/browser/${f}`);
  return out;
}

// code-manifest.json's files: everything outside the packages' territory
export function codeFiles(dir) { return allCodeFiles(dir).filter((rel) => !ownerOf(rel)).sort(byteSort); }
// one package's files
export function packageFiles(dir, pkg) { return allCodeFiles(dir).filter((rel) => ownerOf(rel) === pkg).sort(byteSort); }

function entries(dir, files) {
  return files.map((rel) => {
    const data = fs.readFileSync(path.join(dir, rel));
    return `    { "path": ${JSON.stringify(rel)}, "size": ${data.length}, "sha256": "${createHash('sha256').update(data).digest('hex')}" }`;
  });
}

export function manifestText(dir, version) {
  return `{\n  "format": 1,\n  "kind": "lordos-system-code",\n  "version": ${JSON.stringify(version)},\n  "files": [\n${entries(dir, codeFiles(dir)).join(',\n')}\n  ]\n}\n`;
}

export function packageManifestText(dir, pkg, version, lordos) {
  return `{\n  "format": 1,\n  "kind": "lordos-system-code",\n  "package": ${JSON.stringify(pkg)},\n  "version": ${JSON.stringify(version)},\n` +
    `  "lordos": ${JSON.stringify(lordos)},\n  "files": [\n${entries(dir, packageFiles(dir, pkg)).join(',\n')}\n  ]\n}\n`;
}

// The package's version: lordos's, or <lordos>+t<N>. THEMES_SERIAL (1..99, or 0 for none) decides; without it the
// serial of an existing manifest built with the same lordos is kept, so `npm run build` never drops a signed +tN.
export function packageVersion(lordos, existing, serial = process.env.THEMES_SERIAL) {
  if (serial !== undefined && serial !== '') {
    if (!/^(0|[1-9][0-9]?)$/.test(serial)) throw new Error('THEMES_SERIAL must be a number from 0 to 99');
    return serial === '0' ? lordos : `${lordos}+t${serial}`;
  }
  try {
    const old = JSON.parse(existing);
    if (old.lordos === lordos && typeof old.version === 'string' && /^\+t[1-9][0-9]?$/.test(old.version.slice(lordos.length)) &&
        old.version.startsWith(lordos)) return old.version;
  } catch { /* none, or not JSON */ }
  return lordos;
}

function writeOne(file, sig, text) {
  const old = fs.existsSync(file) ? fs.readFileSync(file, 'utf8') : null;
  if (old === text) return false;
  if (check) return true;
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, text);
  if (fs.existsSync(sig)) fs.rmSync(sig);           // signed a different manifest
  return true;
}

export function writeManifest(dir = root) {
  const version = JSON.parse(fs.readFileSync(path.join(repo, 'package.json'), 'utf8')).version;
  const text = manifestText(dir, version);
  let changed = writeOne(path.join(dir, 'code-manifest.json'), path.join(dir, 'code-manifest.sig'), text);
  const packages = {};
  for (const pkg of Object.keys(PACKAGES)) {
    const files = packageFiles(dir, pkg);
    const file = path.join(dir, PKG_DIR, `${pkg}.json`), sig = path.join(dir, PKG_DIR, `${pkg}.sig`);
    if (!files.length) continue;                     // none of its themes in this tree
    const existing = fs.existsSync(file) ? fs.readFileSync(file, 'utf8') : '';
    const t = packageManifestText(dir, pkg, packageVersion(version, existing), version);
    if (writeOne(file, sig, t)) changed = true;
    packages[pkg] = { files: files.length, version: JSON.parse(t).version };
  }
  return { changed, files: (text.match(/"path"/g) || []).length, packages };
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const r = writeManifest(root);
  if (check) { console.log(r.changed ? 'the code manifests are out of date' : 'the code manifests are up to date'); process.exit(r.changed ? 1 : 0); }
  const extra = Object.entries(r.packages).map(([p, v]) => `, ${PKG_DIR}/${p}.json: ${v.files} files (${v.version})`).join('');
  console.log(`code-manifest.json: ${r.files} files${extra}${r.changed ? '' : ' (unchanged)'}`);
}
