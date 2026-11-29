// optional_apps_test.mjs — (0.8.9.6.3) optional LordOS apps (sdk/optionalappsmodel.js; docs/PACKAGES.md "Optional LordOS
// apps"): the manifest field, which apps are there, what search offers, what opening one does, the Store page it names,
// and that the shipped pieces agree: each optional app's manifest, its index.jsx's available() (found the way
// tools/build-theme.mjs finds it), its card in assets/store/lordos-apps.json and its package's build script.
// The same rules over a whole theme are tests/optional_apps_scene.mjs.
//
//   node tests/optional_apps_test.mjs        (from server/; run_suites.sh runs it when node exists)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.join(here, '../..');
const M = await import(path.join(root, 'sdk/optionalappsmodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};

// the field
eq('a well-formed field', M.optionalOf({ optional: { package: 'lordos-machines', store: 'machines' } }), { package: 'lordos-machines', store: 'machines' });
eq('extra keys are dropped', M.optionalOf({ optional: { package: 'lordos-x', store: 'x1', exec: '/bin/sh' } }), { package: 'lordos-x', store: 'x1' });
for (const [what, o] of [
  ['none', undefined], ['a string', 'lordos-machines'], ['an array', ['lordos-machines']],
  ['a package outside LordOS', { package: 'qemu-system-x86', store: 'machines' }],
  ['a package with a shell word', { package: 'lordos-x; rm -rf /', store: 'x' }],
  ['no store', { package: 'lordos-x' }], ['a store id the texts can\'t use', { package: 'lordos-x', store: 'a b' }],
]) eq(`not optional: ${what}`, M.optionalOf({ optional: o }), null);
eq('no app', M.optionalOf(null), null);
eq('an installed .lpk saying so is not optional', M.optionalOf({ package: true, optional: { package: 'lordos-machines', store: 'machines' } }), null);

// present
const machines = { id: 'machines', optional: { package: 'lordos-machines', store: 'machines' }, available: () => false };
const databases = { id: 'databases', optional: { package: 'lordos-databases', store: 'databases' }, available: () => true };
const files = { id: 'files' };
const studio = { id: 'studio', available: () => false };
const broken = { id: 'broken', optional: { package: 'lordos-broken', store: 'broken' }, available: () => { throw new Error('x'); } };
eq('present: an ordinary app', M.isPresent(files), true);
eq('present: by its available()', [M.isPresent(machines), M.isPresent(databases)], [false, true]);
eq('an available() that throws: not there', M.isPresent(broken), false);
eq('no app: not there', M.isPresent(null), false);

// what search offers from the Store: optional and missing only (Studio is missing but not offered: it isn't a package
// the Store installs for it), never a hidden or SDK-internal app
const all = [files, machines, databases, studio, broken, { ...machines, id: 'hiddenOne', hidden: true }, { ...machines, id: 'inner', builtin: true }];
eq('installable', M.installable(all).map((a) => a.id), ['machines', 'broken']);
eq('installable with another probe', M.installable(all, (a) => a.id === 'machines').map((a) => a.id), ['databases', 'broken']);
eq('installable of nothing', M.installable(null), []);

// opening
eq('open: installed and on', M.openDecision(databases, { present: true, off: false }), 'open');
eq('install: missing', M.openDecision(machines, { present: false, off: false }), 'install');
eq('install before activate: missing and deactivated', M.openDecision(machines, { present: false, off: true }), 'install');
eq('off: installed and deactivated', M.openDecision(databases, { present: true, off: true }), 'off');
eq('an ordinary app is never "install"', M.openDecision(files, { present: false, off: false }), 'open');
eq('unknown app: left to wm.open', M.openDecision(null, { present: false, off: false }), 'open');
eq('the Store page', [M.storeArgs(machines), M.storeArgs(files)], [{ native: 'machines' }, null]);

// presence and its changes
eq('presence of the optional apps only', M.presence(all), { machines: false, databases: true, broken: false, hiddenOne: false, inner: false });
eq('no change', M.presenceChanged({ machines: false }, { machines: false }), false);
eq('missing equals false', M.presenceChanged({}, { machines: false }), false);
eq('installed', M.presenceChanged({ machines: false }, { machines: true }), true);
eq('first probe finds one installed', M.presenceChanged({}, { databases: true }), true);
eq('removed', M.presenceChanged({ databases: true }, { databases: false }), true);

// the shipped pieces agree
const cards = JSON.parse(fs.readFileSync(path.join(root, 'assets/store/lordos-apps.json'), 'utf8')).apps;
const AVAILABLE = /export\s+(?:const|function)\s+available\b/;          // tools/build-theme.mjs's test
const optionalIds = fs.readdirSync(path.join(root, 'apps')).filter((id) => {
  const f = path.join(root, 'apps', id, 'manifest.json');
  return fs.existsSync(f) && JSON.parse(fs.readFileSync(f, 'utf8')).optional;
}).sort();
eq('the optional apps', optionalIds, ['databases', 'machines']);
for (const id of optionalIds) {
  const mf = JSON.parse(fs.readFileSync(path.join(root, 'apps', id, 'manifest.json'), 'utf8'));
  const o = M.optionalOf(mf);
  eq(`${id}: a well-formed "optional"`, !!o, true);
  if (!o) continue;
  eq(`${id}: index.jsx exports available()`, AVAILABLE.test(fs.readFileSync(path.join(root, 'apps', id, 'index.jsx'), 'utf8')), true);
  const card = cards.find((c) => c.id === o.store);
  eq(`${id}: its Store card has its package and opens it`, card ? [card.kind, card.package, card.open] : null, ['deb', o.package, { app: id }]);
  const script = path.join(root, 'tools/iso', `mkdeb-${id}.sh`);
  eq(`${id}: tools/iso/mkdeb-${id}.sh builds ${o.package}`, fs.existsSync(script) && fs.readFileSync(script, 'utf8').includes(`Package: ${o.package}`), true);
}
// lordos recommends each package (an upgrade from a lordos that still had them installs them) and breaks older ones
const mkdeb = fs.readFileSync(path.join(root, 'tools/iso/mkdeb.sh'), 'utf8');
const rec = /^Recommends: (.*)$/m.exec(mkdeb)?.[1] || '', brk = /^Breaks: (.*)$/m.exec(mkdeb)?.[1] || '';
for (const p of ['lordos-machines', 'lordos-databases']) {
  eq(`lordos Recommends ${p}`, rec.split(/,\s*/).includes(p), true);
  eq(`lordos Breaks ${p} (<< its version)`, brk.includes(`${p} (<< $VERSION)`), true);
}
// the images never install them (they install no Recommends and name their packages)
for (const f of ['tools/iso/build.sh', 'tools/rpi/build-img.sh']) {
  const src = fs.readFileSync(path.join(root, f), 'utf8');
  const installs = src.split('\n').filter((l) => /apt-get install/.test(l));
  eq(`${f} installs neither`, installs.some((l) => /lordos-(machines|databases)/.test(l)), false);
}

console.log(`optional-apps-test: ${n} checks, ${bad} failures`);
process.exit(bad ? 1 : 0);
