// login_secret_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): a sign-in's password kept for
// more than one use is ONE target's (docs/TEXT-INPUT-SECRET.md "A password used more than once"; the security review of
// stage 3): sdk/loginsecret.js useLoginSecret, and Databases' two of them (the form's and the sheet that asks again).
// lord.secret and lord.sql.open are stand-ins for lord-server that bind a kept password to its target as
// secret/seckeep.c does (build/seckeep-test) and name the target from the request, as ui/js_sql.c does. Checked: what is
// kept for target A is never the source for target B (the hook wipes it, and lord-server would refuse it); the sheet's
// password is gone after Cancel, after another favourite is selected and after it was used; nothing typed is a text of
// the window. Synthetic passwords only.
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppHost } from '../../sdk/components.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import { useLoginSecret } from '../../sdk/loginsecret.js';
import databasesEn from '../../assets/locales/en/databases.json';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'databases' ? JSON.stringify(databasesEn) : shellCatalog(lang, ns));
const D = (k) => databasesEn[k];

// ---- lord-server's side ----
const sec = { fields: new Map(), next: 1, keys: 0 };
const kept = new Map();                      // token → { tag, target, text }
let nextToken = 700;
const tell = (handle, what) => globalThis.__lordSecret(handle, what, [...(sec.fields.get(handle) || '')].length);
const spend = (k) => { const v = sec.fields.get(k); sec.fields.delete(k); if (sec.keys === k) sec.keys = 0; return v; };
const calls = { open: [], store: [], drop: [], request: [], vault: [] };
lord.secret = {
  open: () => 0,
  add: () => { const k = sec.next++; sec.fields.set(k, ''); return k; },
  focus: (k) => { if (!k) { sec.keys = 0; return true; } if (!sec.fields.has(k)) return false; sec.keys = k; return true; },
  close: (k) => { if (sec.keys === k) sec.keys = 0; return sec.fields.delete(k); },
  chars: (k) => [...(sec.fields.get(k) || '')].length,
  same: () => false, paste: () => false, caps: () => false, usable: () => true, check: () => false, fill: () => 'none',
  keep: (k, tag, forever, target) => { const text = spend(k); if (!text || !target) return 0; const tk = ++nextToken; kept.set(tk, { tag, target, text }); return tk; },
  keepDrop: (tk) => { calls.drop.push(tk); return kept.delete(tk); },
  store: (src, where) => { const e = kept.get(src.k); const ok = !!e && e.tag === src.tag && e.target === src.target; calls.store.push({ where, ok, text: ok ? e.text : null }); return ok; },
  keepSave: () => 'bad',
};
const type = async (s) => { for (const ch of s) { if (!sec.keys) return false; sec.fields.set(sec.keys, sec.fields.get(sec.keys) + ch); tell(sec.keys, 'change'); } await flush(); return true; };
const word = async (what) => { const k = sec.keys; tell(k, what); await flush(); };

// ======== the hook by itself ========
const hook = {};
function Probe() { hook.sec = useLoginSecret('lan'); return null; }
const favs = { version: 1, groups: [], favorites: [
  { id: 'tienda', name: 'Tienda', type: 'tcp', host: 'db1.example', port: 3306, user: 'ana', tls: { mode: 'preferred' } },
  { id: 'pruebas', name: 'Pruebas', type: 'tcp', host: 'db2.example', port: 3306, user: 'ana', tls: { mode: 'preferred' } }] };
let nextId = 100, answer = 'auth';
const sqlReplies = [];
lord.sql = new Proxy({
  available: () => true, favorites: () => JSON.stringify(favs), saveFavorites: () => true, favoritesPath: () => '/tmp/x',
  request: (j) => { const r = JSON.parse(j); calls.request.push(r); const id = ++nextId; sqlReplies.push({ id, type: r.op === 'open' ? 'err' : 'ok', data: r.op === 'open' ? { error: 'auth' } : {} }); return id; },
  // as ui/js_sql.c: the target a kept password must be for is the request's own "fav"
  open: (j, src) => {
    const r = JSON.parse(j);
    const e = src && src.k ? kept.get(src.k) : null;
    if (src && src.k && (!e || e.tag !== 'sql' || e.target !== r.fav)) { calls.open.push({ fav: r.fav, refused: true }); const x = new Error('keyring.notFound'); x.code = 'keyring.notFound'; throw x; }
    calls.open.push({ fav: r.fav, src, text: e ? e.text : null, hasPassword: 'password' in r });
    const id = ++nextId;
    sqlReplies.push(answer === 'ok' ? { id, type: 'ok', data: { conn: 7, server: { version: '8' } } } : { id, type: 'err', data: { error: answer } });
    return id;
  },
  poll: () => sqlReplies.splice(0),
}, { get: (o, k) => (k in o ? o[k] : () => []) });
const vreplies = [];
lord.vault = { available: () => true, pending: () => 0, promptDone: () => true,
  request: (json) => { const r = JSON.parse(json); calls.vault.push(r); const id = ++nextId; vreplies.push({ id, kind: 'rep', data: r.op === 'kr-list' ? { items: [] } : {} }); return id; },
  poll: () => (vreplies.length ? JSON.stringify(vreplies.splice(0)) : null) };

// Remote Desk: lord.rdesk.open names the target itself, its host (ui/js_rdesk.c)
lord.fs = new Proxy({ ...(lord.fs || {}), home: () => '/home/ana' }, { get: (o, k) => (k in o ? o[k] : () => []) });
const rd = { opens: [], states: [], nextState: 'denied' };
lord.rdesk = new Proxy({
  open: (proto, host, port, user, domain, src) => {
    const e = src && src.k ? kept.get(src.k) : null;
    if (src && src.k && (!e || e.tag !== 'rdesk' || e.target !== host)) { rd.opens.push({ host, refused: true }); const x = new Error('keyring.notFound'); x.code = 'keyring.notFound'; throw x; }
    rd.opens.push({ proto, host, src, text: e ? e.text : typeof src === 'string' ? src : null });
    rd.states.push(rd.nextState);
    return 40 + rd.opens.length;
  },
  poll: () => (rd.states.length ? { state: rd.states.shift() } : null),
  close: () => true, snapshot: () => false,
}, { get: (o, k) => (k in o ? o[k] : () => 0) });
const remotedeskEn = (await import('../../assets/locales/en/remotedesk.json', { with: { type: 'json' } })).default;
const { settings } = await import('../../sdk/settings.js');
settings.set({ remoteDesks: { v: 2, creds: [], devices: [{ id: 'd1', proto: 'vnc', host: '10.0.0.9', port: 5900, name: 'Taller', reconnect: true }] } });
const { RemoteDeskApp } = await import('../../sdk/remotedesk.jsx');
registerBuiltinApp({ id: 'rdemo', Component: () => h(rt.View, { lordWin: 'rdemo', style: { width: 900, height: 700 } }, h(RemoteDeskApp)) });
const { Connect } = await import('../../apps/databases/connect.jsx');
let connected = null;
registerBuiltinApp({ id: 'demo', Component: () => h(rt.View, { lordWin: 'demo', style: { width: 1000, height: 800 } }, h(Probe), h(Connect, { onConnected: (s) => { connected = s; } })) });
const wid = wm.open('demo');
wm.resize?.(wid, 1400, 900);
{ const { windows } = await import('../../sdk/windows.js'); windows.set((ws) => ws.map((w) => ({ ...w, w: 1400, h: 900 }))); }       // wide: the favourites show beside the form
enableShellLayers();
let showApp = () => {};
function Root() { const [app, setApp] = React.useState('demo'); showApp = setApp; return h(rt.View, { style: { width: 1100, height: 900 } }, h(AppHost, { key: app, id: app, focused: true })); }
rt.render(h(Root));
await flush(); await wait(80); await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const anyText = (re) => [...texts].some(([id, x]) => inTree(id) && re.test(String(x)));
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { const all = nodes(s); let n = all[k < 0 ? all.length + k : k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const settle = async () => { for (let i = 0; i < 6; i++) { await wait(30); await flush(); } };
const press = async (placeholder, k = -1) => { const was = sec.keys; await clickText(placeholder, () => sec.keys > 0 && sec.keys !== was, k); return sec.keys > 0 && sec.keys !== was; };
const leaked = () => anyText(/clave|secreta/);

{
  const s = hook.sec;
  check('the hook: nothing typed, nothing to give', s.source('nas-a') === '' && !s.any);
  s.field.open(); sec.fields.set(s.field.handle, 'clave de a'); tell(s.field.handle, 'change'); await flush();
  const a = s.source('nas-a');
  check('typed for A: kept for A, a token is the source', !!a && typeof a.k === 'number' && kept.get(a.k)?.target === 'nas-a' && kept.get(a.k).tag === 'lan' && s.target === 'nas-a');
  check('asked again for A: the same token (typed once, used twice)', s.source('nas-a').k === a.k && kept.size === 1);
  const b = s.source('nas-b');
  check('asked for B: what was kept for A is wiped, and B is given nothing', b === '' && !kept.has(a.k) && calls.drop.includes(a.k) && kept.size === 0 && !s.any, JSON.stringify({ b, kept: [...kept] }));
  check('no target: no source', s.source('') === '' && s.source(undefined) === '');
  s.field.open(); sec.fields.set(s.field.handle, 'clave de b'); tell(s.field.handle, 'change'); await flush();
  const b2 = s.source('nas-b');
  check('typed for B: kept for B', kept.get(b2.k)?.target === 'nas-b' && s.offer({ kind: 'smb', host: 'nas-b', user: 'ana' })?.kept.target === 'nas-b');
  s.done();
  check('done: wiped, nothing left', kept.size === 0 && !s.any && s.source('nas-b') === '' && sec.fields.size === 0);
}

// ======== Databases: the form's password and the sheet's ========
check('the first favourite is selected', shown('Tienda') && shown('Pruebas') && shown(D('connect')));
// Connect with nothing typed and nothing kept: the sheet asks
await clickText(D('connect'), () => anyText(/^Password for Tienda$/), -1);
await settle();
check('no password kept: the sheet asks for it, in a secret field with the keys', anyText(/^Password for Tienda$/) && sec.keys > 0, `keys ${sec.keys}`);
await type('secreta 1');
check('typed in the sheet: dots only', shown('•'.repeat(9)) && !leaked());
// Cancel: nothing of it is left
await clickText(D('cancel'), () => !anyText(/^Password for Tienda$/), -1);
await settle();
check('Cancel: the sheet goes and what was typed is wiped (no field, nothing kept)', !anyText(/^Password for Tienda$/) && sec.fields.size === 0 && kept.size === 0 && calls.open.length === 0);
// typed in the sheet, refused by the server: wiped, asked again
await clickText(D('connect'), () => anyText(/^Password for Tienda$/), -1);
await settle();
await type('secreta mala');
answer = 'auth';
await word('submit');
await settle();
{
  const c = calls.open[0];
  check('Connect from the sheet: lord.sql.open is given a kept token and a request without a password, for Tienda', !!c && c.fav === 'tienda' && typeof c.src.k === 'number' && c.text === 'secreta mala' && c.hasPassword === false
    && calls.request.every((r) => r.op !== 'open'), JSON.stringify(c));
  check('refused: the sheet asks again and the wrong one is wiped', anyText(/^Password for Tienda$/) && kept.size === 0 && !leaked(), JSON.stringify([...kept]));
}
// typed again, then ANOTHER favourite is selected before it is used
await type('secreta 2');
await clickText(D('cancel'), () => !anyText(/^Password for Tienda$/), -1);
await press(D('pw.placeholder'));
await type('clave del formulario');
await clickText(D('test'), () => calls.open.length > 1, -1);
await settle();
{
  const c = calls.open[1];
  check('Test from the form: a kept token for Tienda', !!c && c.fav === 'tienda' && c.text === 'clave del formulario' && kept.size === 1 && [...kept.values()][0].target === 'tienda', JSON.stringify(c));
}
const before = [...kept.keys()][0];
await clickText('Pruebas', () => false, 0);
await settle();
check('another favourite selected: what was kept for the first is wiped', kept.size === 0 && calls.drop.includes(before) && sec.fields.size === 0, JSON.stringify([...kept]));
const nOpen = calls.open.length;
await clickText(D('connect'), () => anyText(/^Password for Pruebas$/), -1);
await settle();
check('Connect on the second: nothing of the first is its source; it is asked for', calls.open.length === nOpen && anyText(/^Password for Pruebas$/) && calls.open.every((c) => !(c.fav === 'pruebas' && c.text)));
// lord-server's own refusal: a token kept for A given with a request for B (what a form's mistake would send)
{
  const tk = ++nextToken;
  kept.set(tk, { tag: 'sql', target: 'tienda', text: 'secreta de tienda' });
  let threw = null;
  try { lord.sql.open(JSON.stringify({ op: 'open', fav: 'pruebas' }), { k: tk }); } catch (e) { threw = e.code; }
  check('a token kept for one favourite is refused in a request for another', threw === 'keyring.notFound' && calls.open[calls.open.length - 1].refused === true);
  kept.delete(tk);
}
// the right one: connected, kept in the keyring from the kept token, then wiped
await type('secreta buena');
answer = 'ok';
await word('submit');
await settle();
{
  const c = calls.open.filter((x) => !x.refused).pop(), st = calls.store.pop();
  check('accepted: used for Pruebas', !!c && c.fav === 'pruebas' && c.text === 'secreta buena' && !!connected);
  check('kept in the keyring by lord-server, from the token, for this favourite', !!st && st.ok && st.text === 'secreta buena' && st.where.owner === 'databases' && st.where.service === 'databases:pruebas', JSON.stringify(st));
  check('…and then nothing of it is kept here', kept.size === 0 && sec.fields.size === 0 && !leaked(), JSON.stringify([...kept]));
}
check('no password was ever read from the keyring by JavaScript', calls.vault.every((r) => r.op !== 'kr-get' && r.op !== 'kr-set'));

// ======== Remote Desk: the sign-in's password, kept for the session's computer ========
{
  const R = (k) => remotedeskEn[k];
  lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'remotedesk' ? JSON.stringify(remotedeskEn) : lang === 'en' && ns === 'databases' ? JSON.stringify(databasesEn) : shellCatalog(lang, ns));
  wm.close(wid);
  await flush();
  const rw = wm.open('rdemo', { args: { connect: 'd1' } });
  showApp(rw);
  await flush(); await wait(250); await flush();
  check('Remote Desk: a VNC computer with nothing saved is tried, refused, and its password asked for', rd.opens.length === 1 && rd.opens[0].text === '' && anyText(/^Sign in to Taller$/), JSON.stringify(rd.opens));
  await settle(); if (!sec.keys) await press(R('password'));
  check('…in a secret field', sec.keys > 0);
  await type('clave vnc');
  rd.nextState = 'connected';
  await word('submit');
  await wait(200); await flush();
  const o = rd.opens[1];
  check('Connect: lord.rdesk.open is given a kept token for that host, never the text', !!o && o.host === '10.0.0.9' && typeof o.src.k === 'number' && o.text === 'clave vnc' && kept.get(o.src.k)?.target === '10.0.0.9' && kept.get(o.src.k).tag === 'rdesk' && !leaked(), JSON.stringify(o));
  // the connection drops: signed in again with the same kept password, typed once
  rd.states.push('dropped');
  await wait(2400); await flush();
  const o2 = rd.opens[2];
  check('the connection drops: signed in again with the same token (typed once)', !!o2 && o2.src.k === o.src.k && o2.text === 'clave vnc' && kept.size === 1, JSON.stringify(rd.opens.slice(2)));
  // the same token toward another computer: lord-server's refusal
  let threw = null;
  try { lord.rdesk.open('vnc', '10.0.0.66', 5900, '', '', { k: o.src.k }); } catch (e) { threw = e.code; }
  check('that token toward another host is refused', threw === 'keyring.notFound');
  wm.close(rw);
  await flush(); await wait(60); await flush();
  check('the window closed: the kept password is wiped', kept.size === 0, JSON.stringify([...kept]));
}
process.exit(0);
