// installer_secret_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the installer's account
// password and its repeat as secret fields (docs/TEXT-INPUT-SECRET.md), in the first start's account wizard (the same
// wizard without the disk: install-account). lord.secret is a stand-in for server/src/secret/secfield.c. Checked: the
// password typed on the account's step is still there on the summary (the fields are the wizard's); Create account
// gives lord.install.start the job WITHOUT a password and two handles, and its log lines and answer arrive; the repeat
// is lord-server's yes or no; a password that is gone (lord-server's time limit) sends the person back to type it
// instead of a job without one; and with no secret field to type into, the job goes as text, quietly. Synthetic
// passwords only. Prints "ok <name>" or "FAIL <name> <detail>".
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppHost, textFocusBox } from '../../sdk/components.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import { refreshPasswordKind } from '../../sdk/passwordfield.jsx';
import { admin } from '../../sdk/admin.js';
import installerEn from '../../assets/locales/en/installer.json';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'installer' ? JSON.stringify(installerEn) : shellCatalog(lang, ns));
const I = (k) => installerEn[k];

const sec = { fields: new Map(), next: 1, keys: 0, usable: true };
const tell = (handle, what) => globalThis.__lordSecret(handle, what, [...(sec.fields.get(handle) || '')].length);
lord.secret = {
  open: () => 0,
  add: () => { const k = sec.next++; sec.fields.set(k, ''); return k; },
  focus: (k) => { if (!k) { sec.keys = 0; return true; } if (!sec.fields.has(k)) return false; sec.keys = k; return true; },
  close: (k) => { if (sec.keys === k) sec.keys = 0; return sec.fields.delete(k); },
  chars: (k) => [...(sec.fields.get(k) || '')].length,
  same: (a, b) => a !== b && sec.fields.has(a) && sec.fields.has(b) && sec.fields.get(a) === sec.fields.get(b),
  check: () => false, paste: () => false, caps: () => false,
  usable: () => sec.usable,
};
const type = async (s) => { for (const ch of s) { if (!sec.keys) return false; sec.fields.set(sec.keys, sec.fields.get(sec.keys) + ch); tell(sec.keys, 'change'); } await flush(); return true; };
const calls = { request: [], start: [] };
let nextId = 100;
lord.admin = { available: () => true, request: (action, arg) => { calls.request.push({ action, arg }); return ++nextId; } };
lord.install = { start: (action, job, a, b) => {
  const same = lord.secret.same(a, b);
  const pass = sec.fields.get(a), rep = sec.fields.get(b);
  for (const k of [a, b]) { sec.fields.delete(k); if (sec.keys === k) sec.keys = 0; }
  calls.start.push({ action, job, pass, rep, args: [typeof a, typeof b] });
  return same && pass ? ++nextId : 0;
} };
lord.system = { ...(lord.system || {}), info: () => ({ admin: true, user: 'lordos', firstAccount: true, version: 'test' }) };
lord.time = new Proxy({ zones: () => ['UTC', 'Europe/Madrid'], zone: () => 'UTC' }, { get: (o, k) => (k in o ? o[k] : () => []) });

const { default: Installer } = await import('../../apps/installer/index.jsx');
registerBuiltinApp({ id: 'installer', Component: () => h(rt.View, { lordWin: 'installer', style: { width: 900, height: 700 } }, h(Installer)) });
wm.open('installer');
enableShellLayers();
rt.render(h(rt.View, { style: { width: 980, height: 900 } }, h(AppHost, { id: 'installer', focused: true })));
await flush();
await wait(80);
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const anyText = (re) => [...texts].some(([id, x]) => inTree(id) && re.test(String(x)));
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { const all = nodes(s); let n = all[k < 0 ? all.length + k : k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const key = async (name, chr = '') => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await flush(); };
// the field under a label (the installer's fields have no placeholder): the label's next sibling
const kids = (p) => [...parents].filter(([id, q]) => q === p && inTree(id)).map(([id]) => id);
const fieldOf = (label) => { let l = nodes(label)[0]; while (l && kids(parents.get(l)).length < 2) l = parents.get(l); const sibs = kids(parents.get(l)); return sibs[sibs.indexOf(l) + 1]; };
const pressSecret = async (label) => { const was = sec.keys; await click(fieldOf(label)); return sec.keys > 0 && sec.keys !== was; };
const dots = (n) => '•'.repeat(n);
const leaked = () => anyText(/clave/);
const next = async (to) => { await clickText(I('next'), () => shown(to), -1); };

// ---- to the account's step ----
check('the first start\'s wizard', shown(I('welcome.title')) || anyText(/LordOS/));
for (let i = 0; i < 4 && !shown(I('user.pass')); i++) { const n = nodes(I('next')); await click(parents.get(n[n.length - 1])); await click(parents.get(parents.get(n[n.length - 1]))); }
check('the account\'s step shows the password and its repeat', shown(I('user.pass')) && shown(I('user.pass2')));
await clickText(I('user.fullnameHint'), () => !!textFocusBox());
for (const ch of 'Ana') await key(ch, ch);
check('the full name suggests the user', anyText(/^ana$/) && anyText(/^ana-pc$/));
check('a press on Password: lord-server types into a field of its own', await pressSecret(I('user.pass')));
const hPass = sec.keys;
await type('clave 12');
check('eight characters: eight dots', shown(dots(8)) && !leaked());
check('a press on the repeat: a second field', await pressSecret(I('user.pass2')) && sec.fields.size === 2);
const hRep = sec.keys;
await type('clave 1');
check('the repeat differs: said, from lord-server\'s yes or no', shown(I('user.errPass2')));
await type('2');
check('the same: no message', !shown(I('user.errPass2')) && !leaked());
await next(I('account.create'));
check('on the summary the fields still hold what was typed', shown(I('account.create')) && sec.fields.get(hPass) === 'clave 12' && sec.fields.get(hRep) === 'clave 12' && sec.keys === 0);
await clickText(I('account.create'), () => calls.start.length > 0, -1);
{
  const c = calls.start[0];
  const job = c ? JSON.parse(c.job) : {};
  check('Create account: lord.install.start is given the job and two handles', !!c && c.action === 'install-account' && c.pass === 'clave 12' && c.rep === 'clave 12' && c.args.every((x) => x === 'number'), JSON.stringify(c));
  check('the job has the account and no password', job.user === 'ana' && job.fullname === 'Ana' && job.hostname === 'ana-pc' && !('password' in job) && !/clave/.test(c.job), c && c.job);
  check('no request with the password as text', calls.request.every((r) => !/^install-/.test(r.action)) && !leaked());
}
globalThis.__lordAdmin(nextId, 'LOG', 'progress users 1 2');
await flush();
check('its progress lines arrive', admin.busy.get() === null && !shown(I('account.create')));
// the job fails: back, and the password is gone (it was used): typed again instead of a job without one
globalThis.__lordAdmin(nextId, 'ERR', 'install.failed');
await flush();
await clickText(I('back'), () => shown(I('account.create')), -1);
const n1 = calls.start.length;
await clickText(I('account.create'), () => shown(I('user.pass')), -1);
check('no password left: back on the account\'s step, nothing sent', shown(I('user.pass')) && calls.start.length === n1 && calls.request.every((r) => !/^install-/.test(r.action)));
// (0.8.10.2) and the step says why the fields are empty (lord-server's five minutes, or the attempt that used it)
check('the account\'s step says the password must be typed again', shown(I('user.passAgain')));

// ---- no secret field can be typed into: the job as text, quietly ----
sec.usable = false;
refreshPasswordKind();
await flush();
await click(fieldOf(I('user.pass')));
for (const ch of 'clave') await key(ch, ch);
await click(fieldOf(I('user.pass2')));
for (const ch of 'clave') await key(ch, ch);
check('ordinary password fields: the shell draws the dots, lord-server types nothing', nodes(dots(5)).length === 2 && sec.fields.size === 0);
await next(I('account.create'));
check('…and stops saying so once the step is left', !shown(I('user.passAgain')));
await clickText(I('account.create'), () => calls.request.some((r) => r.action === 'install-account'), -1);
{
  const r = calls.request.find((x) => x.action === 'install-account');
  const job = r ? JSON.parse(r.arg) : {};
  check('the job goes as it did before, with the password', job.user === 'ana' && job.password === 'clave', r && r.arg);
  check('…quietly: it is not kept as the action in progress', admin.busy.get() === null && calls.start.length === n1);
}
process.exit(0);
