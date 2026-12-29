// secret_fields_s1_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the password fields that
// moved to secret fields in stage 1 (docs/TEXT-INPUT-SECRET.md): the Store's administrator rescue (root's password),
// Settings → Sharing (root over SSH: the administrator's password, root's new password and its repeat; the TURN
// password) and a machine's recovery key. lord.secret is a stand-in for server/src/secret/secfield.c (tested by
// build/secfield-test). Checked: the natives that use a password are given handles, never a string; the old requests
// with the text are not sent; the repeat and the key's format are lord-server's yes or no; and when a secret field
// can't be typed into, the fields are ordinary password fields that send what they sent before. Synthetic passwords
// only. Prints "ok <name>" or "FAIL <name> <detail>".
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppHost, textFocusBox } from '../../sdk/components.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import { refreshPasswordKind } from '../../sdk/passwordfield.jsx';
import { SharingSettings } from '../../apps/settings/Sharing.jsx';
import { AdminRescue } from '../../apps/store/rescue.js';
import { RecoveryKeyWindow } from '../../apps/machines/vmkey.jsx';
import settingsEn from '../../assets/locales/en/settings.json';
import storeEn from '../../assets/locales/en/store.json';
import machinesEn from '../../assets/locales/en/machines.json';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const shellCatalog = lord.locale.catalog;
const CAT = { settings: settingsEn, store: storeEn, machines: machinesEn };
lord.locale.catalog = (lang, ns) => (lang === 'en' && CAT[ns] ? JSON.stringify(CAT[ns]) : shellCatalog(lang, ns));
const S = (k) => settingsEn[`sharing.${k}`];

// ---- lord-server's side, as the scene plays it ----
const sec = { fields: new Map(), next: 1, keys: 0, usable: true };
const tell = (handle, what) => globalThis.__lordSecret(handle, what, [...(sec.fields.get(handle) || '')].length);
const hex64 = (s) => /^[0-9a-f]{64}$/i.test(String(s || '').replace(/[ -]/g, ''));
lord.secret = {
  open: () => 0,
  add: () => { const k = sec.next++; sec.fields.set(k, ''); return k; },
  focus: (k) => { if (!k) { sec.keys = 0; return true; } if (!sec.fields.has(k)) return false; sec.keys = k; return true; },
  close: (k) => { if (sec.keys === k) sec.keys = 0; return sec.fields.delete(k); },
  chars: (k) => [...(sec.fields.get(k) || '')].length,
  same: (a, b) => a !== b && sec.fields.has(a) && sec.fields.has(b) && sec.fields.get(a) === sec.fields.get(b),
  check: (k, rule) => rule === 'hex64' && sec.fields.has(k) && hex64(sec.fields.get(k)),
  paste: () => false, caps: () => false,
  usable: () => sec.usable,
};
const type = async (s) => { for (const ch of s) { if (!sec.keys) return false; sec.fields.set(sec.keys, sec.fields.get(sec.keys) + ch); tell(sec.keys, 'change'); } await flush(); return true; };
const word = async (what) => { const k = sec.keys; tell(k, what); await flush(); };
const spend = (...ks) => ks.map((k) => { const v = k ? sec.fields.get(k) : undefined; if (k) { sec.fields.delete(k); if (sec.keys === k) sec.keys = 0; } return v; });

const calls = { request: [], rescue: [], set: [], key: [], password: [], ice: [], keyEnter: [], keyEnterSecret: [] };
let nextId = 100;
// the root helper's answers: the status lines the pages read, then OK
const LOGS = { 'admin-rescue-status': ['users.rescueState state=offer'], 'ssh-root-status': ['mode password', 'password set', 'key ssh-ed25519 SHA256:abc ana@pc'] };
const answer = (id, action) => setTimeout(() => { for (const l of LOGS[action] || []) globalThis.__lordAdmin(id, 'LOG', l); globalThis.__lordAdmin(id, 'OK', 'ok'); }, 0);
const sent = (action) => { const id = ++nextId; answer(id, action); return id; };
lord.admin = { available: () => true, request: (action, arg) => { calls.request.push({ action, arg }); return sent(action); } };
lord.users = { ...(lord.users || {}), rescue: (k) => { const [pass] = spend(k); calls.rescue.push({ pass, arg: typeof k }); return pass ? sent('admin-rescue') : 0; } };
lord.sshroot = {
  set: (mode, k) => { const [pass] = spend(k); calls.set.push({ mode, pass, arg: typeof k }); return pass ? sent('ssh-root') : 0; },
  key: (op, k, text) => { const [pass] = spend(k); calls.key.push({ op, pass, text, arg: typeof k }); return pass ? sent('ssh-root-key') : 0; },
  password: (a, n, r) => { const same = lord.secret.same(n, r); const [pass, np, rep] = spend(a, n, r); calls.password.push({ pass, np, rep, args: [typeof a, typeof n, typeof r] }); return same && pass ? sent('ssh-root-password') : 0; },
};
lord.remote = {
  status: () => ({ config: 'turn=turn.example:3478\nturn_user=ana\nturn_transport=udp\nturn_key=1\n', status: '', installed: true, fingerprint: '' }),
  setIce: (lines, k) => { const [pass] = spend(k); calls.ice.push({ lines, pass, arg: typeof k }); return pass ? sent('remote-ice') : 0; },
};
lord.ssh = { status: () => ({ installed: true, enabled: true, running: true, allow: 'all', fingerprint: '' }) };
lord.system = { ...(lord.system || {}), info: () => ({ admin: true, user: 'ana', hostname: 'pc', version: 'test' }) };
lord.net = { interfaces: () => [] };
lord.vm = { ...(lord.vm || {}),
  keyEnter: (id, text, name) => { calls.keyEnter.push({ id, text, name }); return hex64(text); },
  keyEnterSecret: (id, k, name) => { const [text] = spend(k); calls.keyEnterSecret.push({ id, text, name, arg: typeof k }); return hex64(text); } };

registerBuiltinApp({ id: 'demo', Component: () => h(rt.View, { lordWin: 'demo', style: { width: 980 } },
  h(AdminRescue), h(SharingSettings, { row: 'connection' }), h(SharingSettings, { row: 'root' }), h(RecoveryKeyWindow, { id: '11111111-2222-3333-4444-555555555555', name: 'Caja' })) });
wm.open('demo');
enableShellLayers();
rt.render(h(rt.View, { style: { width: 980, height: 900 } }, h(AppHost, { id: 'demo', focused: true })));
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
const pressField = async (s, k = -1) => { let n = 0; await clickText(s, () => n++ > 0 && !!textFocusBox(), k); };
const settle = async () => { await wait(20); await flush(); };
const dots = (n) => '•'.repeat(n);
const leaked = () => anyText(/clave|raiz|turno|0011223344/);
const asked = (action) => calls.request.filter((r) => r.action === action && !/-status$/.test(action));
const KEY = '00112233-44556677-8899aabb-ccddeeff 00112233-44556677-8899AABB-CCDDEEFF';

// ======== the Store: administrator rescue (root's password) ========
check('the rescue asks for root\'s password', shown(storeEn['rescue.password']) && shown(storeEn['rescue.button']));
await clickText(storeEn['rescue.password'], () => sec.keys > 0, -1);
check('a press: lord-server types into a field of its own', sec.keys > 0 && sec.fields.size === 1);
await type('raiz 12');
check('seven characters: seven dots', shown(dots(7)) && !leaked());
await word('submit');
await settle();
{
  const c = calls.rescue[0];
  check('Enter: lord.users.rescue is given the handle', !!c && c.pass === 'raiz 12' && c.arg === 'number', JSON.stringify(c));
  check('admin-rescue was never sent with the password as text', asked('admin-rescue').length === 0 && !leaked());
  check('its answer arrives like any other: restart', shown(storeEn['rescue.titleRestart']));
}

// ======== Settings → Sharing: root over SSH ========
check('the page shows root\'s password fields', shown(S('root.newPassword')) && shown(S('root.repeatPassword')));
{ const was = sec.keys; await clickText(S('root.newPassword'), () => sec.keys > 0 && sec.keys !== was, -1); }
const hNew = sec.keys;
await type('raiz nueva');
await word('tab');
const hRep = sec.keys;
check('Tab: the repeat', hRep > 0 && hRep !== hNew);
await type('raiz nuevo');
await clickText(S('root.setPassword'), () => shown(S('root.mismatch')), -1);
check('the repeat differs: said, and nothing is asked', shown(S('root.mismatch')) && !shown(S('root.adminPassword')) && calls.password.length === 0);
sec.fields.set(hRep, 'raiz nueva'); tell(hRep, 'change'); await flush();
await clickText(S('root.setPassword'), () => shown(S('root.adminPassword')), -1);
check('the same: the administrator\'s password is asked, and its field has the keys', shown(S('root.adminPassword')) && sec.keys > 0 && sec.keys !== hNew && sec.keys !== hRep, `keys ${sec.keys}`);
check('the new password and its repeat wait in their fields', sec.fields.get(hNew) === 'raiz nueva' && sec.fields.get(hRep) === 'raiz nueva');
check('the question is about giving root this password, not the mode\'s (VM test D3)', shown(S('root.confirm.setPassword')) && !shown(S('root.confirm.password')));
await type('clave admin');
await word('submit');
await settle();
{
  const c = calls.password[0];
  check('lord.sshroot.password is given three handles', !!c && c.pass === 'clave admin' && c.np === 'raiz nueva' && c.rep === 'raiz nueva' && c.args.every((x) => x === 'number'), JSON.stringify(c));
  check('ssh-root-password was never sent with the text', asked('ssh-root-password').length === 0 && sec.fields.size === 0 && !leaked());
}
// the mode: the administrator's password alone
await clickText(S('root.keys'), () => shown(S('root.adminPassword')), -1);
check('another mode: asked again', shown(S('root.adminPassword')) && sec.keys > 0);
await type('clave admin');
await clickText(S('root.authorize'), () => calls.set.length > 0, -1);
await settle();
{
  const c = calls.set[0];
  check('lord.sshroot.set is given the mode and the handle', !!c && c.mode === 'key' && c.pass === 'clave admin' && c.arg === 'number' && asked('ssh-root').length === 0, JSON.stringify(c));
}
// a key removed
await clickText(S('root.remove'), () => shown(S('root.adminPassword')), -1);
await type('clave admin');
await word('submit');
await settle();
{
  const c = calls.key[0];
  check('lord.sshroot.key is given the fingerprint and the handle', !!c && c.op === 'remove' && c.text === 'SHA256:abc' && c.pass === 'clave admin' && asked('ssh-root-key').length === 0, JSON.stringify(c));
}
// Cancel wipes what was typed
await clickText(S('root.remove'), () => shown(S('root.adminPassword')), -1);
await type('clave');
await clickText(S('root.cancel'), () => !shown(S('root.authorize')), -1);     // the page's own Cancel: the last one made (the key's window has one too)
check('Cancel: nothing sent, the prompt goes and its field is closed', calls.key.length === 1 && !shown(S('root.authorize')) && sec.fields.size === 0 && sec.keys === 0, `keys ${sec.keys} fields ${sec.fields.size}`);

// ======== Settings → Sharing: the TURN password ========
{ const was = sec.keys; await clickText(S('turnPassSaved'), () => sec.keys > 0 && sec.keys !== was, -1); }
check('a press on the TURN password: a secret field', sec.keys > 0 && sec.fields.size === 1, `keys ${sec.keys}`);
await type('turno 5');
await word('submit');
await settle();
{
  const c = calls.ice[0];
  check('lord.remote.setIce: the lines without the password, and the handle', !!c && c.pass === 'turno 5' && c.arg === 'number'
    && c.lines === 'turn=turn.example:3478\nturn_transport=udp\nturn_fp=\nturn_user=ana', JSON.stringify(c));
  check('remote-ice was never sent with the password as text', asked('remote-ice').length === 0 && !leaked());
}

// ======== Machines: a recovery key ========
check('the key\'s window', shown(machinesEn['key.recoveryOk']));
{ const was = sec.keys; await clickText(machinesEn['key.recoveryPlaceholder'], () => sec.keys > 0 && sec.keys !== was, -1); }
await type('0011');
await word('submit');
check('not a key yet (lord-server\'s answer): said, nothing is used', shown(machinesEn['key.recoveryBad']) && calls.keyEnterSecret.length === 0 && sec.fields.get(sec.keys) === '0011');
await type(KEY.slice(4));
check('64 hex digits with dashes and a space: still only dots', !leaked() && sec.fields.get(sec.keys) === KEY);
await word('submit');
{
  const c = calls.keyEnterSecret[0];
  check('lord.vm.keyEnterSecret is given the handle', !!c && c.text === KEY && c.arg === 'number' && c.name === 'Caja', JSON.stringify(c && { ...c, text: c.text.length }));
  check('lord.vm.keyEnter was never given the text', calls.keyEnter.length === 0 && !leaked());
}

// ======== when a secret field can't be typed into: ordinary password fields, as before ========
sec.usable = false;
refreshPasswordKind();
await flush();
check('nobody at this computer\'s keyboard: every secret field is closed', sec.fields.size === 0 && sec.keys === 0);
await pressField(S('root.newPassword'));
for (const ch of 'raiz') await key(ch, ch);
check('an ordinary password field: the shell draws its dots, lord-server types nothing', shown(dots(4)) && sec.fields.size === 0);
await pressField(S('root.repeatPassword'));
for (const ch of 'raiz') await key(ch, ch);
await clickText(S('root.setPassword'), () => shown(S('root.adminPassword')), -1);
for (const ch of 'clave') await key(ch, ch);
await key('Enter');
await settle();
{
  const r = asked('ssh-root-password')[0];
  check('root\'s password is sent as it was before', !!r && r.arg === 'clave\nraiz', JSON.stringify(r));
  check('…and no handle native is called', calls.password.length === 1);
}
process.exit(0);
