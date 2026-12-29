// secret_fields_s3_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): stage 3 of the secret
// fields (docs/TEXT-INPUT-SECRET.md): Settings → Network (a Wi-Fi password, a hidden network's, one filled from the
// keyring), Files → Network (a share's sign-in: one password typed, used to list the shares and to mount one, kept in
// the keyring and offered to Passwords) and the Player's stream password. lord.secret, the kept passwords and the
// natives that take a source are stand-ins for lord-server (secfield.c, seckeep.c, js_secsrc.c: tested by
// build/seckeep-test, build/secuse-test). Checked: the natives are given a handle, a token or the saved item's NAME,
// never a password; the requests with the text are not sent; the keyring is listed, never read; nothing typed is a
// text of the window. Synthetic passwords only.
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppHost, textFocusBox } from '../../sdk/components.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import { settings } from '../../sdk/settings.js';
import networkEn from '../../assets/locales/en/network.json';
import filesEn from '../../assets/locales/en/files.json';
import playerEn from '../../assets/locales/en/player.json';
import passwordsEn from '../../assets/locales/en/passwords.json';
import remotedeskEn from '../../assets/locales/en/remotedesk.json';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
const CAT = { network: networkEn, files: filesEn, player: playerEn, passwords: passwordsEn, remotedesk: remotedeskEn };
lord.locale.catalog = (lang, ns) => (lang === 'en' && CAT[ns] ? JSON.stringify(CAT[ns]) : shellCatalog(lang, ns));
const N = (k) => networkEn[k], F = (k) => filesEn[k];

// ---- lord-server's side ----
const sec = { fields: new Map(), next: 1, keys: 0 };
const kept = new Map();                      // token → { tag, target, text }
let nextToken = 500;
const ring = new Map([['settings|wifi:Guardada|', 'de la llave 9'], ['files|smb://192.168.1.20/|ana', 'clave vieja']]);   // the keyring, as lord-vault holds it
const tell = (handle, what) => globalThis.__lordSecret(handle, what, [...(sec.fields.get(handle) || '')].length);
const spend = (k) => { const v = sec.fields.get(k); sec.fields.delete(k); if (sec.keys === k) sec.keys = 0; return v; };
// a source, as js_secsrc.c resolves it: → { how, text }
// target: where the native is sending the password, as the native itself knows it
const resolve = (src, tag, owner, target) => {
  if (src == null || src === '' || src === 0) return { how: 'none', text: '' };
  if (typeof src === 'string') return { how: 'text', text: src };
  if (typeof src === 'number') return { how: 'handle', text: spend(src) || '' };
  if (src.k) { const e = kept.get(src.k); if (!e || e.tag !== tag || e.target !== target) throw Object.assign(new Error('keyring.notFound'), { code: 'keyring.notFound' }); return { how: 'kept', text: e.text }; }
  if (src.saved) { const v = ring.get(`${owner}|${src.saved.service}|${src.saved.account || ''}`); if (v == null) throw Object.assign(new Error('keyring.notFound'), { code: 'keyring.notFound' }); return { how: 'saved', text: v }; }
  throw new Error('bad');
};
const calls = { wifi: [], list: [], mount: [], store: [], keepSave: [], fill: [], admin: [], vault: [], stream: [], drop: [], keepSaved: [], vpnSave: [], vpnCred: [] };
lord.secret = {
  open: () => 0,
  add: () => { const k = sec.next++; sec.fields.set(k, ''); return k; },
  focus: (k) => { if (!k) { sec.keys = 0; return true; } if (!sec.fields.has(k)) return false; sec.keys = k; return true; },
  close: (k) => { if (sec.keys === k) sec.keys = 0; return sec.fields.delete(k); },
  chars: (k) => [...(sec.fields.get(k) || '')].length,
  same: () => false, paste: () => false, caps: () => false, usable: () => true,
  check: (k, rule, arg) => { if (rule !== 'wifi') return false; const n = new TextEncoder().encode(sec.fields.get(k) || '').length; return n < 8 ? 'short' : n > (arg === 'wpa3' ? 128 : 63) ? 'long' : 'ok'; },
  fill: (k, source) => { calls.fill.push(source); const v = source.entry ? 'de passwords 7' : ring.get(`${source.owner}|${source.service}|${source.account || ''}`); if (v == null || !sec.fields.has(k)) return 'none'; sec.fields.set(k, v); tell(k, 'change'); return 'ok'; },
  keep: (k, tag, forever, target) => { const text = spend(k); if (!text || !target) return 0; const tk = ++nextToken; kept.set(tk, { tag, target, text }); return tk; },
  keepDrop: (tk) => { calls.drop.push(tk); return kept.delete(tk); },
  // as ui/js_secfield.c f_keep_saved: an id now, the answer later (lord-server does not wait for lord-vault)
  keepSaved: (owner, service, account, tag, target) => {
    const id = ++nextToken, st = calls.store.find((x) => x.where.owner === owner && x.where.service === service && x.where.account === account);
    calls.keepSaved.push({ owner, service, account, tag, target });
    setImmediate(() => { let tk = 0; if (st) { tk = ++nextToken; kept.set(tk, { tag, target, text: st.text }); } globalThis.__lordSecretAsync(id, st ? 'ok' : 'none', tk); });
    return id;
  },
  store: (src, where) => { const e = typeof src === 'number' ? null : kept.get(src.k); const text = typeof src === 'number' ? spend(src) : e && e.tag === src.tag && e.target === src.target ? e.text : null; calls.store.push({ where, text, srcType: typeof src === 'number' ? 'handle' : 'kept' }); if (text) ring.set(`${where.owner}|${where.service}|${where.account || ''}`, text); return !!text; },
  keepSave: (tk, tag, target, entry) => { const e = kept.get(tk); const ok = e && e.tag === tag && e.target === target; calls.keepSave.push({ entry: JSON.parse(entry), text: ok ? e.text : null }); return ok ? 'ok' : 'bad'; },
};
const type = async (s) => { for (const ch of s) { if (!sec.keys) return false; sec.fields.set(sec.keys, sec.fields.get(sec.keys) + ch); tell(sec.keys, 'change'); } await flush(); return true; };
const word = async (what) => { const k = sec.keys; tell(k, what); await flush(); };
let nextId = 100;
const okLater = (id, text = 'ok') => setTimeout(() => globalThis.__lordAdmin(id, 'OK', text), 0);
lord.admin = { available: () => true, request: (action, arg) => { calls.admin.push({ action, arg }); const id = ++nextId; if (action === 'net-wifi-scan') setTimeout(() => {
  globalThis.__lordAdmin(id, 'LOG', JSON.stringify({ ssid: 'Casa', bssid: 'aa:bb', signal: -50, security: 'wpa2' }));
  globalThis.__lordAdmin(id, 'LOG', JSON.stringify({ ssid: 'Guardada', bssid: 'cc:dd', signal: -60, security: 'wpa2' }));
  globalThis.__lordAdmin(id, 'OK', '');
}, 0); else if (action === 'net-vpn-config') setTimeout(() => { globalThis.__lordAdmin(id, 'LOG', JSON.stringify({ name: 'viejo', type: 'pptp', values: { server: 'pptp.example', user: 'ana' }, secrets: ['password'] })); globalThis.__lordAdmin(id, 'OK', ''); }, 0);
  else okLater(id, action === 'share-mount' ? '/media/ana/Fotos' : 'ok'); return id; } };
lord.net = {
  interfaces: () => [{ name: 'wlan0', type: 'wifi', addresses: [], up: true }], routes: () => [], dns: () => ({ servers: [] }), config: () => null, wifiKnown: () => [],
  vpnList: () => [{ name: 'oficina', type: 'openvpn', needsAuth: true, server: 'vpn.example' }, { name: 'viejo', type: 'pptp', server: 'pptp.example', user: 'ana' }],
  vpnTypes: () => [{ type: 'pptp', available: true }],
  // as ui/js_net.c: the request is built in lord-server from the lines and the fields' handles; JavaScript gets its id
  vpnSave: (mode, type, name, lines, handles) => { const texts = Object.fromEntries(Object.entries(handles).map(([k, hd]) => [k, spend(hd)])); calls.vpnSave.push({ mode, type, name, lines, handleTypes: Object.values(handles).map((x) => typeof x), texts }); const id = ++nextId; okLater(id); return id; },
  vpnCredentials: (name, user, hd) => { calls.vpnCred.push({ name, user, type: typeof hd, text: spend(hd) }); const id = ++nextId; okLater(id); return id; },
  wifiConnect: (dev, ssid, src, words) => { const r = resolve(src); calls.wifi.push({ dev, ssid, how: r.how, text: r.text, words, srcType: typeof src }); const id = ++nextId; okLater(id); return id; },
};
lord.lan = new Proxy({
  listShares: (addr, domain, user, src) => { const r = resolve(src, 'lan', 'files', addr); calls.list.push({ addr, user, how: r.how, text: r.text, src }); return true; },
  listPoll: () => JSON.stringify({ state: 'done', shares: [{ name: 'Fotos', comment: '' }] }),
  mount: (kind, addr, share, user, domain, src) => { const r = resolve(src, 'lan', 'files', addr); calls.mount.push({ kind, addr, share, user, how: r.how, text: r.text, src }); const id = ++nextId; okLater(id, '/media/ana/Fotos'); return id; },
}, { get: (o, k) => (k in o ? o[k] : () => []) });
// lord-vault for the desktop's JavaScript: the keyring's LIST (names, no secret); a `get` of a secret is recorded
const replies = [];
lord.vault = { available: () => true, pending: () => 0, promptDone: () => true,
  request: (json) => {
    const r = JSON.parse(json); calls.vault.push(r); const id = ++nextId;
    let data = {};
    if (r.op === 'kr-list') data = { items: [...ring.keys()].filter((k) => k.startsWith(`${r.owner}|`)).map((k) => { const [, service, account] = k.split('|'); return { service, account, label: service }; }) };
    else if (r.op === 'kr-get') data = { item: { secret: ring.get(`${r.owner}|${r.service}|${r.account || ''}`), account: r.account } };
    else if (r.op === 'status') data = { main: { exists: true, unlocked: true } };
    else if (r.op === 'list') data = { entries: [] };
    replies.push({ id, kind: 'rep', data });
    return id;
  },
  poll: () => (replies.length ? JSON.stringify(replies.splice(0)) : null) };
// as ui/js_media.c: a kept password is used only for the camera it was kept for (the address's scheme and host)
lord.media = new Proxy({ stream: (app, url, opts) => { const e = opts.password && opts.password.k ? kept.get(opts.password.k) : null; calls.stream.push({ app, url, user: opts.user, password: opts.password, text: e && e.tag === 'stream' && e.target === url.replace(/^([a-z]+:\/\/[^/?#]*).*$/, '$1') ? e.text : null }); return 7; } }, { get: (o, k) => (k in o ? o[k] : () => []) });
lord.fs = new Proxy({ ...(lord.fs || {}), home: () => '/home/ana' }, { get: (o, k) => (k in o ? o[k] : () => []) });
lord.system = { ...(lord.system || {}), info: () => ({ admin: true, user: 'ana', version: 'test' }) };

const { NetworkSettings } = await import('../../apps/settings/Network.jsx');
const { ConnectSheet } = await import('../../apps/files/network.jsx');
const { StreamsView } = await import('../../apps/player/streams.jsx');
const stage = { view: 'wifi', mounted: null };
let rerender = () => {};
function Stage() {
  const [, bump] = React.useState(0);
  rerender = () => bump((n) => n + 1);
  const v = stage.view;
  return h(rt.View, { lordWin: 'demo', style: { width: 900, height: 800 } },
    v === 'wifi' ? h(NetworkSettings, { row: 'wifi' }) : v === 'vpn' ? h(NetworkSettings, { key: 'vpn', row: 'vpn' }) : v === 'share' ? h(ConnectSheet, { ask: { kind: 'smb', addr: '192.168.1.20', host: 'NAS', share: '' }, onClose: () => {}, onMounted: (at) => { stage.mounted = at; } })
      : v === 'stream' ? h(StreamsView, {}) : null);
}
const show = async (v) => { stage.view = v; rerender(); await flush(); await wait(40); await flush(); };
registerBuiltinApp({ id: 'demo', Component: Stage });
wm.open('demo');
enableShellLayers();
rt.render(h(rt.View, { style: { width: 980, height: 900 } }, h(AppHost, { id: 'demo', focused: true })));
await flush(); await wait(80); await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const anyText = (re) => [...texts].some(([id, x]) => inTree(id) && re.test(String(x)));
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { const all = nodes(s); let n = all[k < 0 ? all.length + k : k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const key = async (name, chr = '') => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await flush(); };
const settle = async () => { for (let i = 0; i < 6; i++) { await wait(30); await flush(); } };
const press = async (placeholder, k = -1) => { const was = sec.keys; await clickText(placeholder, () => sec.keys > 0 && sec.keys !== was, k); return sec.keys > 0 && sec.keys !== was; };
const dots = (n) => '•'.repeat(n);
const leaked = () => anyText(/hunter|llave|clave|passwords 7|s3creto/);
const sentText = (action) => calls.admin.filter((r) => r.action === action);
const readSecret = () => calls.vault.filter((r) => r.op === 'kr-get' || (r.op === 'get' && r.reveal) || r.op === 'reveal');

// ======== Settings → Network: Wi-Fi ========
await settle();
check('the networks found are listed', shown('Casa') && shown('Guardada'));
await clickText('Casa', () => shown(N('wifi.join')), 0);
check('a secured network asks for its password in a secret field, with the keys', shown(N('wifi.join')) && sec.keys > 0 && sec.fields.size === 1);
await type('hunter2222');
check('ten characters: ten dots', shown(dots(10)) && !leaked());
await word('submit');
await settle();
{
  const c = calls.wifi[0];
  check('Join: lord.net.wifiConnect is given the field\'s handle', !!c && c.dev === 'wlan0' && c.ssid === 'Casa' && c.srcType === 'number' && c.how === 'handle' && c.text === 'hunter2222' && c.words === '', JSON.stringify(c));
  check('net-wifi-connect was never sent with the password, and the keyring was not written from here', sentText('net-wifi-connect').length === 0 && calls.vault.every((r) => r.op !== 'kr-set') && !leaked());
}
// a password filled from the keyring: read into the field by lord-server
await clickText('Guardada', () => shown(N('wifi.join')), 0);
await clickText('🔑', () => shown(passwordsEn['autofill.title']), -1);
await settle();
check('the 🔑 lists what is kept by name: the keyring is listed, no secret is read', anyText(/wifi:Guardada/) && readSecret().length === 0, JSON.stringify(calls.vault.map((r) => r.op)));
await clickText('wifi:Guardada', () => calls.fill.length > 0, -1);
await settle();
check('picking it: lord-server puts it in the field (fill), and the field shows dots', calls.fill.length === 1 && calls.fill[0].owner === 'settings' && calls.fill[0].service === 'wifi:Guardada' && shown(dots(13)) && readSecret().length === 0 && !leaked(), JSON.stringify(calls.fill));
await clickText(N('wifi.join'), () => calls.wifi.length > 1, -1);
await settle();
check('…and Join sends that field\'s handle', calls.wifi[1]?.ssid === 'Guardada' && calls.wifi[1].how === 'handle' && calls.wifi[1].text === 'de la llave 9' && sentText('net-wifi-connect').length === 0);
// a hidden network: the password's length is lord-server's answer
await clickText(N('wifi.joinHidden'), () => shown(N('wifi.hiddenTitle')), -1);
{ // the name's field has the keys when the form opens
  const kids = (p) => [...parents].filter(([id, q]) => q === p && inTree(id)).map(([id]) => id);
  for (const ch of 'Oculta') await key(ch, ch);
  let p = nodes(N('wifi.password')).pop(); while (p && kids(parents.get(p)).length < 2) p = parents.get(p);
  const ps = kids(parents.get(p));
  const was = sec.keys;
  // (the field is somewhere under the label's sibling: pressed level by level until one takes the keys)
  for (let level = [ps[ps.indexOf(p) + 1]]; level.length && sec.keys === was; level = level.flatMap(kids)) for (const id of level) { if (sec.keys === was) await click(id); }
  check('the hidden network\'s password is a secret field', sec.keys > 0 && sec.keys !== was, `keys ${sec.keys}`);
  stage.hidden = sec.keys;
}
await type('corta');
await clickText(N('wifi.join'), () => shown(N('wifi.errPassShort')), -1);
check('five characters: too short, said from lord-server\'s answer; nothing sent', shown(N('wifi.errPassShort')) && calls.wifi.length === 2);
// (three more keys into that field)
sec.fields.set(stage.hidden, 'corta123'); tell(stage.hidden, 'change'); await flush();
await clickText(N('wifi.join'), () => calls.wifi.length > 2, -1);
await settle();
{
  const c = calls.wifi[2];
  check('eight: joined with the handle and the request\'s fourth line', !!c && c.ssid === 'Oculta' && c.how === 'handle' && c.text === 'corta123' && /^hidden security=wpa2/.test(c.words) && sentText('net-wifi-connect').length === 0, JSON.stringify(c));
}

// ======== Files → Network: a share's sign-in ========
await show('share');
await settle();
check('the sheet knows a password is saved for this server, by name only', shown(remotedeskEn.passwordKeep) && readSecret().length === 0 && calls.vault.some((r) => r.op === 'kr-list'), JSON.stringify(calls.vault.map((r) => r.op)));
// nothing typed: the saved one, read by lord-server
await clickText(F('net.connect'), () => calls.list.length > 0, -1);
await settle();
check('Connect with nothing typed: the saved item\'s name is the source', calls.list[0]?.how === 'saved' && calls.list[0].src.saved.service === 'smb://192.168.1.20/' && calls.list[0].src.saved.account === 'ana' && calls.list[0].text === 'clave vieja' && readSecret().length === 0, JSON.stringify(calls.list[0]));
await clickText('Fotos', () => calls.mount.length > 0, -1);
await settle();
check('the share is mounted with the same source, by lord-server\'s own request', calls.mount[0]?.how === 'saved' && calls.mount[0].share === 'Fotos' && sentText('share-mount').length === 0 && stage.mounted === '/media/ana/Fotos', JSON.stringify(calls.mount[0]));
// a new password typed: kept once, used twice, then the keyring and Passwords
stage.mounted = null;
await show(null); await show('share');
await settle();
await press(remotedeskEn.passwordKeep);
await type('clave nueva');
check('typed: dots, nothing of it in the window', shown(dots(11)) && !leaked());
await word('submit');
await settle();
{
  const c = calls.list[1];
  check('the list is asked with a kept token, not a password', !!c && c.how === 'kept' && typeof c.src.k === 'number' && c.text === 'clave nueva' && sec.fields.size <= 1, JSON.stringify(c));
  await clickText('Fotos', () => calls.mount.length > 1, -1);
  await settle();
  const m = calls.mount[1];
  check('…and the mount with the same token (typed once, used twice)', !!m && m.how === 'kept' && m.src.k === c.src.k && m.text === 'clave nueva' && sentText('share-mount').length === 0, JSON.stringify(m));
  const st = calls.store[0];
  check('Remember: lord-server writes the keyring item from the kept one', !!st && st.srcType === 'kept' && st.where.owner === 'files' && st.where.service === 'smb://192.168.1.20/' && st.where.account === 'ana' && st.text === 'clave nueva' && calls.vault.every((r) => r.op !== 'kr-set'), JSON.stringify(st));
  check('a typed password is offered to Passwords', shown(passwordsEn['saveOffer.save']) && stage.mounted === null);
  await clickText(passwordsEn['saveOffer.save'], () => calls.keepSave.length > 0, -1);
  await settle();
  const ks = calls.keepSave[0];
  const pwf = ks ? ks.entry.f.find((x) => x.k === 'password') : null;
  check('Save: the entry goes with its password EMPTY and the token; lord-server fills it', !!ks && ks.text === 'clave nueva' && !!pwf && pwf.v === '' && ks.entry.f.some((x) => x.k === 'host' && x.v === '192.168.1.20') && calls.vault.every((r) => r.op !== 'save'), JSON.stringify(ks));
  check('then the folder opens and the kept password is dropped', stage.mounted === '/media/ana/Fotos' && !kept.has(c.src.k) && !leaked());
}

// ======== the Player: a stream's password ========
// ======== Settings > Network > VPN: the sign-in a VPN asks for, and the form's secrets ========
await show(null); await show('vpn');
await settle();
check('the VPN page lists them', shown('oficina') && shown(N('vpn.credentials')) && shown('⋯'));
// the sign-in OpenVPN asks for
await clickText(N('vpn.credentials'), () => anyText(/^oficina needs a username/), -1);
await settle();
await clickText(N('vpn.user'), () => !!textFocusBox(), -1);
for (const ch of 'ana') await key(ch, ch);
check('the sign-in\'s password is a secret field', await press(N('vpn.password')));
await type('clave vpn 1');
// Cancel: what was typed for it is wiped
await clickText(N('cancel'), () => !anyText(/^oficina needs a username/), -1);
await settle();
check('Cancel: nothing sent, and what was typed is wiped', calls.vpnCred.length === 0 && [...sec.fields.values()].every((v) => !/clave vpn/.test(v)) && sentText('net-vpn-credentials').length === 0, JSON.stringify([...sec.fields]));
await clickText(N('vpn.credentials'), () => anyText(/^oficina needs a username/), -1);
await settle();
await clickText(N('vpn.user'), () => !!textFocusBox(), -1);
for (const ch of 'ana') await key(ch, ch);
await press(N('vpn.password'));
await type('clave vpn 2');
check('typed: dots, no text in the window', shown(dots(11)) && !leaked());
await clickText(N('vpn.saveConnect'), () => calls.vpnCred.length > 0, -1);
await settle();
{
  const c = calls.vpnCred[0];
  check('Save and connect: lord.net.vpnCredentials is given the name, the user and the field\'s handle', !!c && c.name === 'oficina' && c.user === 'ana' && c.type === 'number' && c.text === 'clave vpn 2', JSON.stringify(c));
  check('net-vpn-credentials was never sent with the password from JavaScript, nor the keyring written from here; then it connects', sentText('net-vpn-credentials').length === 0 && calls.vault.every((r) => r.op !== 'kr-set') && sentText('net-vpn-up').some((r) => r.arg === 'oficina') && !leaked());
}
// the form: a saved VPN edited, its password typed again
await clickText('⋯', () => shown(N('vpn.edit')), -1);
await clickText(N('vpn.edit'), () => anyText(/pptp\.example$/) && shown(N('vpn.unchanged')), -1);
await settle();
check('Edit: the form opens with the saved values; the password\'s field says it is kept', shown(N('vpn.unchanged')) && shown('pptp.example'), JSON.stringify([...texts].filter(([id]) => inTree(id)).map(([, x]) => String(x)).slice(-14)));
check('…and it is a secret field', await press(N('vpn.unchanged')));
await type('clave vpn 3');
await clickText(N('vpn.save'), () => calls.vpnSave.length > 0, -1);
await settle();
{
  const c = calls.vpnSave[0];
  check('Save: lord.net.vpnSave is given the lines with the password\'s place empty and the field\'s handle', !!c && c.mode === 'edit' && c.type === 'pptp' && c.name === 'viejo' && /(^|\n)password=(\n|$)/.test(c.lines) && /server=pptp\.example/.test(c.lines)
    && c.handleTypes.join() === 'number' && c.texts.password === 'clave vpn 3' && !/clave/.test(c.lines), JSON.stringify(c));
  check('net-vpn-edit was never sent from JavaScript', sentText('net-vpn-edit').length === 0 && sentText('net-vpn-import').length === 0 && !leaked());
}
await show('stream');
await clickText(playerEn['streams.open'], () => shown('rtsp://192.168.1.10:554/stream'), -1);
await clickText('rtsp://192.168.1.10:554/stream', () => !!textFocusBox());
for (const ch of 'rtsp://cam.example/a') await key(ch, ch);
await press(filesEn['net.user']);                       // (the user's field is an ordinary one: pressed, then typed)
await clickText(filesEn['net.user'], () => !!textFocusBox());
for (const ch of 'ana') await key(ch, ch);
check('the stream\'s password is a secret field', await press(filesEn['net.password']));
await type('s3creto');
const nStore = calls.store.length;
await clickText('Play', () => calls.stream.length > 0, -1);
await settle();
{
  const st = calls.store[nStore], s = calls.stream[0];
  check('Play: lord-server writes the password to the keyring from the field\'s handle', !!st && st.srcType === 'handle' && st.where.owner === 'player' && st.where.service === 'stream:rtsp://cam.example' && st.where.account === 'ana' && st.text === 's3creto', JSON.stringify(st));
  check('…and opens the stream from the address, the user and the keyring item\'s name', !!s && s.url === 'rtsp://cam.example/a' && s.user === 'ana' && typeof s.password?.k === 'number' && s.text === 's3creto' && !/s3creto/.test(JSON.stringify({ ...s, text: '' })), JSON.stringify(s));
  const ks = calls.keepSaved[0];
  check('…the saved password read without lord-server waiting, kept for that camera only, and dropped once the stream was asked for', !!ks && ks.owner === 'player' && ks.service === 'stream:rtsp://cam.example' && ks.account === 'ana' && ks.tag === 'stream' && ks.target === 'rtsp://cam.example' && calls.drop.includes(s.password.k) && !kept.has(s.password.k), JSON.stringify(ks));
}
check('in the whole scene no secret was read from lord-vault by JavaScript, and none was sent as text', readSecret().length === 0 && calls.vault.every((r) => r.op !== 'kr-set' && r.op !== 'save') && !leaked(), JSON.stringify(calls.vault.map((r) => r.op)));
process.exit(0);
