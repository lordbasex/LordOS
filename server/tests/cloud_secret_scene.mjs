// cloud_secret_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): Settings → Cloud's secrets are
// typed into secret fields (stage 4 of docs/TEXT-INPUT-SECRET.md): a provider's secret fields, the password rclone asks
// for, an encrypted folder's passphrase and its repeat. lord.secret and lord.cloud are stand-ins for lord-server that take
// the fields' handles as server/src/ui/js_cloud.c does (only a name the provider marks secret; the repeat compared there).
// Checked: the natives are given handles, never text; the form's values hold no secret; nothing typed is a text of the
// window. Synthetic secrets only; no account, no rclone.
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppHost } from '../../sdk/components.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import cloudEn from '../../assets/locales/en/cloud.json';

const { texts, parents, removed, styles } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const C = (k) => cloudEn[k];

// ---- lord-server's side ----
const sec = { fields: new Map(), next: 1, keys: 0 };
const tell = (handle, what) => globalThis.__lordSecret(handle, what, [...(sec.fields.get(handle) || '')].length);
const spend = (k) => { const v = sec.fields.get(k); sec.fields.delete(k); if (sec.keys === k) sec.keys = 0; return v; };
lord.secret = {
  open: () => 0,
  add: () => { const k = sec.next++; sec.fields.set(k, ''); return k; },
  focus: (k) => { if (!k) { sec.keys = 0; return true; } if (!sec.fields.has(k)) return false; sec.keys = k; return true; },
  close: (k) => { if (sec.keys === k) sec.keys = 0; return sec.fields.delete(k); },
  chars: (k) => [...(sec.fields.get(k) || '')].length,
  same: (a, b) => sec.fields.has(a) && sec.fields.has(b) && sec.fields.get(a) === sec.fields.get(b),
  check: (k, rule) => (rule === 'strength' ? { score: 3, bits: 60, common: false } : false),
  paste: () => false, caps: () => false, usable: () => true, fill: () => 'none', keep: () => 0, keepDrop: () => true, store: () => false, keepSave: () => 'bad',
};
// typed at this computer's keyboard, into the field that has the keys
const type = async (s) => { for (const ch of s) { if (!sec.keys) return false; sec.fields.set(sec.keys, sec.fields.get(sec.keys) + ch); tell(sec.keys, 'change'); } await flush(); return true; };

const PROVIDER = { kind: 'webdav', label: 'WebDAV', group: 'server', fields: [
  { name: 'url', label: 'URL', help: 'URL', secret: false, required: true, isPassword: false, type: 'string', examples: [] },
  { name: 'user', label: 'User', help: 'User', secret: false, required: false, isPassword: false, type: 'string', examples: [] },
  { name: 'pass', label: 'Password', help: 'Password', secret: true, required: true, isPassword: true, type: 'string', examples: [] }] };
const STATE = { available: true, ready: true, accounts: [{ id: 'a1', name: 'Nube', kind: 'webdav', mounted: true, mount: '/home/ana/Cloud/Nube', status: 'ok' }], signin: null, transfers: [] };
const calls = { add: [], answer: [], draft: [] };
let nextReq = 50, addAnswer = { question: { state: 'a9:config_pass', name: 'config_pass', help: 'Two-factor code or password', type: 'string', isPassword: true, required: true, examples: [] } };
const reply = (res) => { const req = ++nextReq; setTimeout(() => globalThis.__lordCloudReply(req, res), 0); return { req }; };
lord.cloud = new Proxy({
  available: () => true, state: () => STATE, providers: () => reply([PROVIDER]),
  // as ui/js_cloud.c f_add: { secrets: { name: handle } }, only for a name this provider marks secret
  add: (kind, name, fields, opts) => {
    const secrets = {}; let refused = false;
    for (const [n, hd] of Object.entries((opts && opts.secrets) || {})) { const text = typeof hd === 'number' ? spend(hd) : hd; if (!PROVIDER.fields.find((f) => f.name === n && f.secret)) refused = true; else secrets[n] = { type: typeof hd, text }; }
    calls.add.push({ kind, name, fields: { ...fields }, secrets, refused });
    return reply(refused ? { error: 'cloud.badArgument' } : addAnswer);
  },
  answer: (state, value) => { calls.answer.push({ state, type: typeof value, text: typeof value === 'number' ? spend(value) : value }); return reply({ id: 'a9' }); },
  // as f_crypt_draft: the repeat compared here; what does not match is not used
  cryptDraft: (parent, folder, opts, secrets) => {
    const s = secrets || {};
    const same = s.again === undefined || lord.secret.same(s.passphrase, s.again);
    const c = { parent, folder, opts: { ...opts }, types: Object.fromEntries(Object.entries(s).map(([k, v]) => [k, typeof v])), same, pass: same && typeof s.passphrase === 'number' ? sec.fields.get(s.passphrase) : null };
    for (const v of Object.values(s)) if (typeof v === 'number') spend(v);
    calls.draft.push(c);
    return reply(same ? { ok: true, existing: false, made: false, names: 'standard', encoding: 'base32768' } : { error: 'cloud.badArgument' });
  },
  cryptDrop: () => undefined,
}, { get: (o, k) => (k in o ? o[k] : () => ({})) });
lord.fs = new Proxy({ ...(lord.fs || {}), home: () => '/home/ana' }, { get: (o, k) => (k in o ? o[k] : () => []) });
lord.vault = { available: () => false, pending: () => 0, promptDone: () => true, request: () => 0, poll: () => null };
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'cloud' ? JSON.stringify(cloudEn) : shellCatalog(lang, ns));

const { CloudSheets, cloudView } = await import('../../apps/settings/Cloud.jsx');
const { cloudState } = await import('../../sdk/cloud.js');
cloudState.set(() => STATE);
registerBuiltinApp({ id: 'demo', Component: () => h(rt.View, { lordWin: 'demo', style: { width: 1000, height: 800 } }, h(CloudSheets, {})) });
wm.open('demo');
enableShellLayers();
rt.render(h(rt.View, { style: { width: 1100, height: 900 } }, h(AppHost, { id: 'demo', focused: true })));
await flush(); await wait(80); await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const anyText = (re) => [...texts].some(([id, x]) => inTree(id) && re.test(String(x)));
const all = () => JSON.stringify([...texts].filter(([id]) => inTree(id)).map(([, x]) => String(x)).slice(0, 40));
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { const a = nodes(s); let n = a[k < 0 ? a.length + k : k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const settle = async () => { for (let i = 0; i < 6; i++) { await wait(30); await flush(); } };
const leaked = () => anyText(/clave|secreta|frase/);
// press the secret field in the row labelled `label` (the k-th such label): the row's nodes are clicked, the label and
// buttons with a text aside, until a field takes the keys. A field has no text of its own to find it by.
const under = (id, top) => { for (let n = id; n; n = parents.get(n)) if (n === top) return true; return false; };
const pressIn = async (label, k = 0, up = 2) => {
  let row = nodes(label)[k < 0 ? nodes(label).length + k : k];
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

// ======== a server's credentials: the provider's secret field ========
cloudView.set({ page: null, sheet: { kind: 'cred', provider: PROVIDER, name: 'Nube 2', vals: { url: 'https://dav.example/', user: 'ana' } } });
await settle();
check('the form shows', shown(C('connect')) && shown('Password'), all());
// Connect with nothing typed: the required secret is missing
await clickText(C('connect'), () => calls.add.length > 0 || shown(C('field.required')), -1);
await settle();
check('nothing typed: the required password is asked for, nothing sent', calls.add.length === 0 && shown(C('field.required')));
check('its password is a secret field', await pressIn('Password'), all());
await type('clave del servidor');
check('typed: dots, no text in the window', shown('•'.repeat(18)) && !leaked());
await clickText(C('connect'), () => calls.add.length > 0, -1);
await settle();
{
  const c = calls.add[0];
  check('Connect: lord.cloud.add is given the fields without the password and its field\'s handle', !!c && c.kind === 'webdav' && c.fields.url === 'https://dav.example/' && c.fields.user === 'ana' && !('pass' in c.fields)
    && c.secrets.pass?.type === 'number' && c.secrets.pass.text === 'clave del servidor' && !c.refused && !/clave/.test(JSON.stringify(c.fields)), JSON.stringify(c));
}
// ======== rclone's question: a password ========
check('rclone asks for a password: its sheet', anyText(/Two-factor code or password/), all());
await settle();
check('…which has the keys at once', sec.keys > 0);
await type('secreta 2fa');
await clickText(C('continue'), () => calls.answer.length > 0, -1);
await settle();
{
  const a = calls.answer[0];
  check('Continue: lord.cloud.answer is given the field\'s handle, never the text', !!a && a.state === 'a9:config_pass' && a.type === 'number' && a.text === 'secreta 2fa' && !leaked(), JSON.stringify(a));
}
// a name the provider does not mark secret is never taken from a field (lord-server's refusal, here the stand-in's)
{
  const hd = lord.secret.add(); sec.fields.set(hd, 'x');
  lord.cloud.add('webdav', 'n', {}, { secrets: { url: hd } });
  check('a field named for what the provider does not mark secret is refused, and spent', calls.add[calls.add.length - 1].refused === true && !sec.fields.has(hd));
}

// ======== a new encrypted folder: the passphrase and its repeat ========
cloudView.set({ page: null, sheet: null });
await settle();
cloudView.set({ page: null, sheet: { kind: 'encrypt', id: 'a1' } });
await settle();
await clickText(C('crypt.keyOwn'), () => shown(C('crypt.passAgain')), -1);
await settle();
const typeAt = async (label, s) => { const ok = await pressIn(label); await type(s); return ok; };
check('"my own passphrase": the passphrase is a secret field', await typeAt(C('crypt.passphrase'), 'frase corta'), all());
await clickText(C('crypt.continue'), () => calls.draft.length > 0 || anyText(/at least 12 characters/), -1);
await settle();
check('too short: said so, nothing sent', calls.draft.length === 0 && anyText(/at least 12 characters/));
await typeAt(C('crypt.passphrase'), ' y más larga');
check('…and so is its repeat', await typeAt(C('crypt.passAgain'), 'frase corta y otra cosa'));
await clickText(C('crypt.continue'), () => calls.draft.length > 0 || shown(C('crypt.passMismatch')), -1);
await settle();
check('the repeat differs: said so (compared by lord-server: yes or no), nothing sent', calls.draft.length === 0 && shown(C('crypt.passMismatch')) && !leaked());
check('the strength line comes from lord-vault\'s numbers', shown(C('crypt.strength.3')), all());
// the repeat typed again, right
await pressIn(C('crypt.passAgain'));
{ const k = sec.keys; sec.fields.set(k, ''); tell(k, 'change'); await flush(); }
await type('frase corta y más larga');
await clickText(C('crypt.continue'), () => calls.draft.length > 0, -1);
await settle();
{
  const d = calls.draft[0];
  check('Continue: lord.cloud.cryptDraft is given the options without a passphrase, and the two fields\' handles', !!d && d.parent === 'a1' && !('passphrase' in d.opts) && !('salt' in d.opts) && d.types.passphrase === 'number' && d.types.again === 'number'
    && d.same && d.pass === 'frase corta y más larga', JSON.stringify(d));
  check('…and the fields are spent: nothing typed is left anywhere', sec.fields.size === 0 || [...sec.fields.values()].every((v) => v === ''), JSON.stringify([...sec.fields]));
}
check('in the whole scene nothing typed was a text of the window', !leaked());
process.exit(0);
