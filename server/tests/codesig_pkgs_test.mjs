// codesig_pkgs_test.mjs — the packages LordOS ships apart from lordos (0.8.9.6.3, lordos-themes; docs/SIGNING.md
// "Package manifests"): the table compiled into lord-server (server/src/sec/codesig.c) and the one tools/code-manifest.mjs
// writes manifests with are the same, Flow and the login screen stay in lordos, every theme of the package is an
// official theme of this tree, and the manifests written for a tree split its code without overlap.
//   node server/tests/codesig_pkgs_test.mjs
import { PACKAGES, PKG_DIR, ownerOf, codeFiles, packageFiles, manifestText, packageManifestText, packageVersion } from '../../tools/code-manifest.mjs';
import { fileURLToPath } from 'node:url';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
let n = 0, bad = 0;
const ok = (what, cond) => { n++; if (!cond) { bad++; console.log(`FAIL ${what}`); } };
const eq = (what, got, want) => ok(`${what}: got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`, JSON.stringify(got) === JSON.stringify(want));

// the C table: pkgs[] = { { "name", ids, … } } with static const char *const <ids>[] = { "a", "b" };
const c = fs.readFileSync(path.join(repo, 'server/src/sec/codesig.c'), 'utf8');
const lists = Object.fromEntries([...c.matchAll(/static const char \*const (\w+)\[\] = \{([^}]*)\};/g)]
  .map(([, name, body]) => [name, [...body.matchAll(/"([^"]+)"/g)].map((x) => x[1])]));
const table = c.slice(c.indexOf('pkgs[] = {'), c.indexOf('#define NPKGS'));
const cPkgs = Object.fromEntries([...table.matchAll(/\{ "([^"]+)", (\w+),/g)].map(([, name, ids]) => [name, lists[ids]]));
eq('the C table and tools/code-manifest.mjs agree', cPkgs, PACKAGES);
eq('only lordos-themes', Object.keys(PACKAGES), ['lordos-themes']);
const shellIds = fs.readFileSync(path.join(repo, 'tools/iso/lordos-themes.ids'), 'utf8').split('\n').map((l) => l.trim()).filter((l) => l && !l.startsWith('#'));
eq('tools/iso/lordos-themes.ids (the .deb builders) agrees', shellIds, PACKAGES['lordos-themes']);
for (const keep of ['default', 'greeter']) ok(`${keep} stays in lordos`, !Object.values(PACKAGES).flat().includes(keep));
const catalog = JSON.parse(fs.readFileSync(path.join(repo, 'themes/catalog.json'), 'utf8'));
const official = new Set((catalog.themes || []).map((t) => t.id));
// an id of the table is in the pinned catalog with its themes/<id>, or in neither yet: the Cube theme publishes after
// 0.8.10 (its code ships inert), and tools/iso/mkdeb-themes.sh leaves out an id whose theme isn't in the tree
for (const id of PACKAGES['lordos-themes']) {
  const inTree = fs.existsSync(path.join(repo, 'themes', id, 'theme.json'));
  ok(`${id}: in the pinned catalog and in themes/, or in neither`, official.has(id) === inTree);
}
for (const id of ['classic', 'luna', 'workspaces']) ok(`${id} is an official theme of the pinned catalog, in themes/`,
  official.has(id) && fs.existsSync(path.join(repo, 'themes', id, 'theme.json')));

// the territory rule (codesig_pkg_owner)
eq('owner: classic', ownerOf('themes/classic/theme.bundle.js'), 'lordos-themes');
eq('owner: an asset of luna', ownerOf('themes/luna/assets/a.png'), 'lordos-themes');
for (const p of ['themes/default/theme.bundle.js', 'themes/greeter/theme.bundle.js', 'themes/classic', 'themes/classic/',
  'themes/classicx/a.js', 'assets/app-host.bundle.js', 'b.js']) eq(`owner: ${p} is core`, ownerOf(p), null);

// a tree with every kind of file: the core and the package lists split it, nothing in both, nothing left out
const t = fs.mkdtempSync(path.join(os.tmpdir(), 'codesig-pkgs-'));
const put = (rel, text) => { fs.mkdirSync(path.dirname(path.join(t, rel)), { recursive: true }); fs.writeFileSync(path.join(t, rel), text); };
for (const id of ['default', 'greeter', 'classic', 'luna', 'workspaces', 'gone']) {
  if (id !== 'gone') put(`themes/${id}/theme.json`, '{}');
  put(`themes/${id}/theme.bundle.js`, `// ${id}\n`);
}
put('assets/app-host.bundle.js', '// host\n');
put('assets/theme-host.bundle.js', '// theme host\n');
put('assets/sysapps/mail/app.js', '// mail\n');
const core = codeFiles(t), pkg = packageFiles(t, 'lordos-themes');
eq('core files', core, ['assets/app-host.bundle.js', 'assets/sysapps/mail/app.js', 'assets/theme-host.bundle.js', 'themes/default/theme.bundle.js', 'themes/greeter/theme.bundle.js']);
eq('lordos-themes files', pkg, ['themes/classic/theme.bundle.js', 'themes/luna/theme.bundle.js', 'themes/workspaces/theme.bundle.js']);
ok('no file in both', !core.some((f) => pkg.includes(f)));
const pm = JSON.parse(packageManifestText(t, 'lordos-themes', '1.2+t1', '1.2'));
eq('package manifest header', [pm.format, pm.kind, pm.package, pm.version, pm.lordos], [1, 'lordos-system-code', 'lordos-themes', '1.2+t1', '1.2']);
const cm = JSON.parse(manifestText(t, '1.2'));
ok('code-manifest.json has no package field', !('package' in cm) && !('lordos' in cm));
eq('code-manifest.json lists the core files', cm.files.map((f) => f.path), core);
// (the desktop cube) the Cube theme's aquarium models are listed in its package's manifest, nothing else of assets/:
// only assets/aquarium/, only plain .glb names; a core theme's would go to code-manifest.json
put('themes/cube/theme.json', '{}');
put('themes/cube/theme.bundle.js', '// cube\n');
for (const f of ['Clownfish.glb', 'Dock_Long_NoRope.glb', 'CREDITS.md', 'LICENSE', 'x.gltf', 'a b.glb', 'sub/Deep.glb', '..glb'])
  put(`themes/cube/assets/aquarium/${f}`, 'glTF');
put('themes/cube/assets/wallpapers/reef.glb', 'glTF');
put('themes/default/assets/aquarium/Core.glb', 'glTF');
const cubePkg = packageFiles(t, 'lordos-themes').filter((f) => f.startsWith('themes/cube/'));
eq('cube: its bundle and its .glb models only', cubePkg,
  ['themes/cube/assets/aquarium/Clownfish.glb', 'themes/cube/assets/aquarium/Dock_Long_NoRope.glb', 'themes/cube/theme.bundle.js']);
ok('a core theme\'s models are core code', codeFiles(t).includes('themes/default/assets/aquarium/Core.glb'));
eq('owner: the cube\'s model', ownerOf('themes/cube/assets/aquarium/Clownfish.glb'), 'lordos-themes');
fs.rmSync(t, { recursive: true });

// the package's version: lordos's, +t<N> from THEMES_SERIAL, kept from a manifest built with the same lordos
eq('version: plain', packageVersion('0.8.9.6.3', '', undefined), '0.8.9.6.3');
eq('version: serial', packageVersion('0.8.9.6.3', '', '2'), '0.8.9.6.3+t2');
eq('version: serial 0 is none', packageVersion('0.8.9.6.3', '{"version":"0.8.9.6.3+t2","lordos":"0.8.9.6.3"}', '0'), '0.8.9.6.3');
eq('version: kept', packageVersion('0.8.9.6.3', '{"version":"0.8.9.6.3+t2","lordos":"0.8.9.6.3"}', undefined), '0.8.9.6.3+t2');
eq('version: a new lordos drops the serial', packageVersion('0.8.9.6.4', '{"version":"0.8.9.6.3+t2","lordos":"0.8.9.6.3"}', undefined), '0.8.9.6.4');
eq('version: a foreign suffix is not kept', packageVersion('0.8.9.6.3', '{"version":"0.8.9.6.3+evil","lordos":"0.8.9.6.3"}', undefined), '0.8.9.6.3');
let threw = false;
try { packageVersion('1', '', 'x'); } catch { threw = true; }
ok('version: a bad serial throws', threw);
eq('the folder', PKG_DIR, 'code-manifest.d');

console.log(bad ? `codesig-pkgs: ${bad} of ${n} FAILED` : `codesig-pkgs: ${n}/${n}`);
process.exit(bad ? 1 : 0);
