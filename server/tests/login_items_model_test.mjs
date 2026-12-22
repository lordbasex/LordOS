// login_items_model_test.mjs — what Settings → Session lists as starting at login (sdk/dockmodel.js loginAppItems,
// withoutLoginApp; GitHub #500): the Dock's Open at Login ids with their apps, an uninstalled one kept (so it can be
// removed), bad and repeated ids dropped, and the kinds looked up as the Dock does.
//
//   node tests/login_items_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const { loginAppItems, withoutLoginApp } = await import(path.join(here, '../../sdk/dockmodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};

const apps = [
  { id: 'notes', kind: 'native', name: 'Notes' },
  { id: 'todo', kind: 'native', name: 'Todo', package: true },
  { id: 'desktop:firefox', kind: 'linux', name: 'Firefox' },
  { id: 'web:whatsapp', kind: 'web', name: 'WhatsApp' },
  { id: 'flatpak:org.gimp.GIMP', kind: 'flatpak', name: 'GIMP' },
  { id: 'firefox', kind: 'linux', name: 'Shadow' },
];
const names = (rows) => rows.map((r) => [r.id, r.app ? r.app.name : null]);

eq('none', loginAppItems(undefined, apps), []);
eq('not a list', loginAppItems('app:notes', apps), []);
eq('each kind', names(loginAppItems(['app:notes', 'lpk:todo', 'desktop:firefox', 'web:whatsapp', 'flatpak:org.gimp.GIMP'], apps)),
  [['app:notes', 'Notes'], ['lpk:todo', 'Todo'], ['desktop:firefox', 'Firefox'], ['web:whatsapp', 'WhatsApp'], ['flatpak:org.gimp.GIMP', 'GIMP']]);
eq('uninstalled kept, without an app', names(loginAppItems(['app:gone', 'desktop:gone'], apps)), [['app:gone', null], ['desktop:gone', null]]);
eq('bad, repeated and the launcher dropped', names(loginAppItems(['notes', 'app:notes', 'app:notes', 'shell:launcher', 'app:../x', 7, null], apps)),
  [['app:notes', 'Notes']]);
eq('an app id never resolves to a Linux app of that key', names(loginAppItems(['app:firefox'], apps)), [['app:firefox', null]]);
eq('lpk and app kinds kept apart', names(loginAppItems(['app:todo', 'lpk:notes'], apps)), [['app:todo', null], ['lpk:notes', null]]);
eq('the key for a fallback name', loginAppItems(['desktop:gone'], []).map((r) => r.key), ['gone']);
eq('no apps list', names(loginAppItems(['app:notes'], null)), [['app:notes', null]]);

eq('remove one', withoutLoginApp(['app:a', 'app:b', 'app:a'], 'app:a'), ['app:b']);
eq('remove from nothing', withoutLoginApp(undefined, 'app:a'), []);
eq('remove a missing one', withoutLoginApp(['app:a'], 'app:z'), ['app:a']);

if (bad) { console.log(`login-items-model-test: ${bad} of ${n} failed`); process.exit(1); }
console.log(`login-items-model-test: ${n} passed`);
