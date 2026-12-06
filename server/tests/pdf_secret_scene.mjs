// pdf_secret_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): a protected PDF's password is typed
// into a secret field and kept in lord-server for THAT FILE (stage 4 of docs/TEXT-INPUT-SECRET.md). lord.secret and
// lord.doc are stand-ins that do as server/src/ui/js_doc.c does: keepPassword keeps the field's text under a token whose
// target is the file (named by lord-server), and `open` takes the token only in a session of that same file. Checked: the
// viewer gives `open` a source, never text; a wrong password is dropped and asked again; the same file opened again needs
// no second typing; another file never gets the first one's password. Synthetic documents and passwords only.
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppHost } from '../../sdk/components.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import pdfEn from '../../assets/locales/en/pdf.json';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const P = (k) => pdfEn[k];
{ const say = console.log; console.log = (...x) => { if (/^(ok|FAIL) /.test(String(x[0]))) say(...x); }; }      // (the viewer's own timing line is not a check)

const sec = { fields: new Map(), next: 1, keys: 0 };
const kept = new Map();                     // token → { target (the file), text }
let nextToken = 300;
const tell = (handle, what) => globalThis.__lordSecret(handle, what, [...(sec.fields.get(handle) || '')].length);
const spend = (k) => { const v = sec.fields.get(k); sec.fields.delete(k); if (sec.keys === k) sec.keys = 0; return v; };
const calls = { open: [], keep: [], drop: [] };
lord.secret = {
  open: () => 0,
  add: () => { const k = sec.next++; sec.fields.set(k, ''); return k; },
  focus: (k) => { if (!k) { sec.keys = 0; return true; } if (!sec.fields.has(k)) return false; sec.keys = k; return true; },
  close: (k) => { if (sec.keys === k) sec.keys = 0; return sec.fields.delete(k); },
  chars: (k) => [...(sec.fields.get(k) || '')].length,
  same: () => false, check: () => false, paste: () => false, caps: () => false, usable: () => true, fill: () => 'none', keep: () => 0, store: () => false, keepSave: () => 'bad',
  keepDrop: (tk) => { calls.drop.push(tk); return kept.delete(tk); },
};
const type = async (s) => { for (const ch of s) { if (!sec.keys) return false; sec.fields.set(sec.keys, sec.fields.get(sec.keys) + ch); tell(sec.keys, 'change'); } await flush(); return true; };
const word = async (what) => { tell(sec.keys, what); await flush(); };

const RIGHT = { '/home/ana/a.pdf': 'clave de a', '/home/ana/b.pdf': 'clave de b' };
const sessions = new Map();                 // sid → path
let nextSid = 10, nextReq = 100;
const events = [];
lord.doc = new Proxy({
  available: () => true,
  openPdf: (path) => { const sid = ++nextSid; sessions.set(sid, path); return sid; },
  // as ui/js_doc.c f_keep_password: the target is the file, named here
  keepPassword: (path, hd) => { const text = spend(hd); if (!text) return 0; const tk = ++nextToken; kept.set(tk, { target: path, text }); calls.keep.push({ path, type: typeof hd }); return tk; },
  request: (sid, op, json, prio, to, src) => {
    const req = ++nextReq, a = json ? JSON.parse(json) : {};
    if (op !== 'open') { events.push({ sid, req, type: 'ok', data: op === 'sizes' ? { sizes: [[595, 842]], forms: [] } : {} }); return req; }
    let text = a.password || '', refused = false;
    if (src) { const e = kept.get(src.k); if (!e || e.target !== sessions.get(sid)) { calls.open.push({ path: sessions.get(sid), refused: true }); const x = new Error('keyring.notFound'); x.code = 'keyring.notFound'; throw x; } text = e.text; }
    calls.open.push({ path: sessions.get(sid), src, jsonHasPassword: 'password' in a, text, refused });
    events.push(text === RIGHT[sessions.get(sid)] ? { sid, req, type: 'ok', data: { pages: 1, sizes: [[595, 842]], title: '', forms: [] } } : { sid, req, type: 'err', data: { error: 'password' } });
    return req;
  },
  poll: () => (events.length ? events.splice(0) : null), pending: () => events.length,
  close: (sid) => { sessions.delete(sid); }, cancel: () => false, release: () => undefined,
}, { get: (o, k) => (k in o ? o[k] : () => 0) });
lord.fs = new Proxy({ ...(lord.fs || {}), home: () => '/home/ana', basename: (p) => String(p).split('/').pop() }, { get: (o, k) => (k in o ? o[k] : () => []) });
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'pdf' ? JSON.stringify(pdfEn) : shellCatalog(lang, ns));

const App = (await import('../../apps/pdf/index.jsx')).default;
registerBuiltinApp({ id: 'pdfdemo', Component: () => h(rt.View, { lordWin: 'pdfdemo', style: { width: 1000, height: 800 } }, h(App)) });
let showWin = () => {};
function Root() { const [w, setW] = React.useState(null); showWin = setW; return h(rt.View, { style: { width: 1100, height: 900 } }, w ? h(AppHost, { key: w, id: w, focused: true }) : null); }
enableShellLayers();
rt.render(h(Root));
await flush(); await wait(40); await flush();
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const anyText = (re) => [...texts].some(([id, x]) => inTree(id) && re.test(String(x)));
const shown = (s) => [...texts].some(([id, x]) => inTree(id) && String(x) === s);
const all = () => JSON.stringify([...texts].filter(([id]) => inTree(id)).map(([, x]) => String(x)).slice(0, 30));
const settle = async () => { for (let i = 0; i < 8; i++) { await wait(30); await flush(); } };
const leaked = () => anyText(/clave/);
const openDoc = async (path) => { const w = wm.open('pdfdemo', { new: true, args: { path } }); showWin(w); await settle(); return w; };

const w1 = await openDoc('/home/ana/a.pdf');
check('a protected document: opened without a password first, then asked for', calls.open.length === 1 && calls.open[0].text === '' && shown(P('passwordTitle')), all());
await settle();
check('the password is a secret field, with the keys', sec.keys > 0, JSON.stringify([...sec.fields]));
await type('clave mala');
check('typed: dots, no text in the window', shown('•'.repeat(10)) && !leaked());
await word('submit');
await settle();
{
  const k = calls.keep[0], o = calls.open[1];
  check('Enter: lord-server keeps the field\'s text for that file', !!k && k.path === '/home/ana/a.pdf' && k.type === 'number');
  check('…and open is given the token, with a request that has no password', !!o && typeof o.src?.k === 'number' && o.jsonHasPassword === false && o.text === 'clave mala', JSON.stringify(o));
  check('wrong: said so, the kept one dropped, asked again', shown(P('wrongPassword')) && kept.size === 0 && calls.drop.includes(o.src.k) && !leaked(), all());
}
await settle();
if (!sec.keys) { const k = [...sec.fields.keys()].pop(); if (k) lord.secret.focus(k); }
await type('clave de a');
await word('submit');
await settle();
const okOpen = calls.open[calls.open.length - 1];
check('right: the document opens, the token stays for this file', okOpen.text === 'clave de a' && !shown(P('passwordTitle')) && kept.size === 1 && [...kept.values()][0].target === '/home/ana/a.pdf' && !leaked(), all());
// the token toward another file: lord-server's refusal (here the stand-in's, as js_doc.c names the file itself)
{
  const sid = lord.doc.openPdf('/home/ana/b.pdf');
  let threw = null;
  try { lord.doc.request(sid, 'open', '{"slot":0}', 9, -1, { k: okOpen.src.k }); } catch (e) { threw = e.code; }
  check('that token in a session of another file is refused', threw === 'keyring.notFound');
  lord.doc.close(sid);
}
// the window closes: nothing kept
wm.close(w1); showWin(null);
await settle();
check('the window closed: the kept password is dropped', kept.size === 0, JSON.stringify([...kept]));
process.exit(0);
