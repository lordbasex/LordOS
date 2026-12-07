// imager_secret_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the Imager's card password, its
// repeat and the Wi-Fi password are typed into secret fields (stage 4 of docs/TEXT-INPUT-SECRET.md). lord.secret and
// lord.imager are stand-ins for lord-server (hashPassword and wifiPsk take a field's handle, as server/src/ui/
// js_imager.c). Checked: Next gives the natives the handles and keeps only a hash and a key; the repeat and the Wi-Fi
// rule are lord-server's words; the app's state never holds a password; there is no Show button. No card is written.
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppHost } from '../../sdk/components.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import imagerEn from '../../assets/locales/en/imager.json';
import remotedeskEn from '../../assets/locales/en/remotedesk.json';

const { texts, parents, removed, styles } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const I = (k) => imagerEn[k];
{ const say = console.log; console.log = (...x) => { if (/^(ok|FAIL) /.test(String(x[0]))) say(...x); }; }

const sec = { fields: new Map(), next: 1, keys: 0 };
const tell = (handle, what) => globalThis.__lordSecret(handle, what, [...(sec.fields.get(handle) || '')].length);
const spend = (k) => { const v = sec.fields.get(k); sec.fields.delete(k); if (sec.keys === k) sec.keys = 0; return v; };
const calls = { hash: [], psk: [] };
lord.secret = {
  open: () => 0,
  add: () => { const k = sec.next++; sec.fields.set(k, ''); return k; },
  focus: (k) => { if (!k) { sec.keys = 0; return true; } if (!sec.fields.has(k)) return false; sec.keys = k; return true; },
  close: (k) => { if (sec.keys === k) sec.keys = 0; return sec.fields.delete(k); },
  chars: (k) => [...(sec.fields.get(k) || '')].length,
  same: (a, b) => (sec.fields.get(a) || '') === (sec.fields.get(b) || ''),
  check: (k, rule) => { const v = sec.fields.get(k) || ''; return rule === 'wifi' ? (v.length < 8 ? 'short' : v.length > 63 ? 'long' : /^[\x20-\x7e]+$/.test(v) ? 'ok' : 'chars') : rule === 'bytes' ? Buffer.byteLength(v) : rule === 'strength' ? { score: 3, bits: 55, common: false } : false; },
  paste: () => false, caps: () => false, usable: () => true, fill: () => 'none', keep: () => 0, keepDrop: () => true, store: () => false, keepSave: () => 'bad',
};
const type = async (s) => { for (const ch of s) { if (!sec.keys) return false; sec.fields.set(sec.keys, sec.fields.get(sec.keys) + ch); tell(sec.keys, 'change'); } await flush(); return true; };
lord.imager = new Proxy({
  hashPassword: (src) => { const text = typeof src === 'number' ? spend(src) : src; calls.hash.push({ type: typeof src, text }); return text ? '$y$j9T$stand-in' : null; },
  wifiPsk: (ssid, src) => { const text = typeof src === 'number' ? spend(src) : src; calls.psk.push({ ssid, type: typeof src, text }); return text ? 'ab'.repeat(32) : null; },
}, { get: (o, k) => (k in o ? o[k] : () => null) });
lord.admin = new Proxy({ available: () => true, request: () => 0 }, { get: (o, k) => (k in o ? o[k] : () => 0) });
lord.fs = new Proxy({ ...(lord.fs || {}), home: () => '/home/ana' }, { get: (o, k) => (k in o ? o[k] : () => []) });
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'imager' ? JSON.stringify(imagerEn) : lang === 'en' && ns === 'remotedesk' ? JSON.stringify(remotedeskEn) : shellCatalog(lang, ns));

const App = (await import('../../apps/imager/index.jsx')).default;
const { app, set, setCfg } = await import('../../apps/imager/state.js');
registerBuiltinApp({ id: 'demo', Component: () => h(rt.View, { lordWin: 'demo', style: { width: 1000, height: 800 } }, h(App)) });
wm.open('demo');
enableShellLayers();
rt.render(h(rt.View, { style: { width: 1100, height: 900 } }, h(AppHost, { id: 'demo', focused: true })));
await flush(); await wait(80); await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const anyText = (re) => [...texts].some(([id, x]) => inTree(id) && re.test(String(x)));
const all = () => JSON.stringify([...texts].filter(([id]) => inTree(id)).map(([, x]) => String(x)).slice(0, 60));
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { const a = nodes(s); let n = a[k < 0 ? a.length + k : k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const settle = async () => { for (let i = 0; i < 6; i++) { await wait(30); await flush(); } };
const under = (id, top) => { for (let n = id; n; n = parents.get(n)) if (n === top) return true; return false; };
const pressIn = async (label, up = 2) => {
  let row = nodes(label)[0];
  for (let i = 0; row && i < up; i++) row = parents.get(row);
  const was = sec.keys;
  const withText = new Set(); for (const [id] of texts) for (let n = id, i = 0; n && i < 2; n = parents.get(n), i++) withText.add(n);
  for (const id of [...styles.keys()].reverse()) {
    if (!inTree(id) || !under(id, row) || id === row || (withText.has(id) && !/^•*$/.test(String(texts.get(id) ?? '•')))) continue;
    await click(id);
    if (sec.keys && sec.keys !== was) return true;
  }
  return false;
};
const leaked = () => anyText(/clave|wifi de casa/) || /clave|wifi de casa/.test(JSON.stringify(app.get().secrets));
const typeAt = async (label, s) => { const ok = await pressIn(label); await type(s); return ok; };
const next = async (done) => { await clickText(I('next'), done, -1); await settle(); };

set({ step: 'customise', customise: true, tab: 'user', image: { official: true, name: 'x.img.xz', size: 1, raw: 1 } });
setCfg({ user: { ...app.get().cfg.user, name: 'ana', fullname: 'Ana', edited: true } });
await settle();
check('the user tab: a password and its repeat, and no Show button', shown(I('user.password')) && shown(I('user.confirm')) && !shown(I('user.show')), all());
check('the password is a secret field', await typeAt(I('user.password'), 'clave de la tarjeta'));
check('…and so is its repeat', await typeAt(I('user.confirm'), 'clave distinta'));
check('typed: dots only, a strength line from lord-vault\'s numbers, nothing in the app\'s state', shown('•'.repeat(19)) && shown(I('user.strength.3')) && !leaked(), all());
await next(() => shown(I('err.passMismatch')));
check('Next with a different repeat: said so (lord-server\'s yes or no), nothing derived', shown(I('err.passMismatch')) && calls.hash.length === 0 && app.get().step === 'customise');
await pressIn(I('user.confirm'));
{ const k = sec.keys; sec.fields.set(k, ''); tell(k, 'change'); await flush(); }
await type('clave de la tarjeta');
// the Wi-Fi tab
setCfg({ wifi: { ...app.get().cfg.wifi, enabled: true, open: false, ssid: 'Casa' } });
set({ tab: 'wifi' });
await settle();
check('the Wi-Fi password is a secret field, with no Show button', (await typeAt(I('wifi.password'), 'corta')) && !shown(I('user.show')), all());
await next(() => calls.hash.length > 0);
{
  const hsh = calls.hash[0];
  check('Next: lord.imager.hashPassword is given the field\'s handle; only the hash is kept', !!hsh && hsh.type === 'number' && hsh.text === 'clave de la tarjeta' && app.get().secrets.passwordHash === '$y$j9T$stand-in' && app.get().secrets.password === '');
  check('…a Wi-Fi password that is too short is said so by lord-server\'s word, and no key is made', calls.psk.length === 0 && shown(I('err.wifiPassLength')) && app.get().step === 'customise' && !leaked(), all());
}
set({ tab: 'user' });
await settle();
check('back on the user tab: the password is derived already, said in its empty field', anyText(/Leave empty to keep/) && !shown(I('err.passEmpty')), all());
set({ tab: 'wifi' });
await settle();
await typeAt(I('wifi.password'), ' wifi de casa');
await next(() => calls.psk.length > 0);
{
  const p = calls.psk[0], s = app.get();
  check('Next: lord.imager.wifiPsk is given the network\'s name and the field\'s handle; only the key is kept', !!p && p.ssid === 'Casa' && p.type === 'number' && p.text === 'corta wifi de casa' && s.secrets.psk === 'ab'.repeat(32) && s.secrets.wifiPassword === '');
  check('the password was hashed once, the step is done, and no field holds anything', calls.hash.length === 1 && s.step !== 'customise' && [...sec.fields.values()].every((x) => x === '') && !leaked(), JSON.stringify({ step: s.step, f: [...sec.fields] }));
}
process.exit(0);
