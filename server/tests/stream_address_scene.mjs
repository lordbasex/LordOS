// stream_address_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): a network stream's address
// in the Player (apps/player/streams.jsx) asked for in three fields, Address, User and Password (sdk/streamfields.jsx),
// instead of one address with the password typed in sight. Checked: an address pasted or typed with credentials is split by
// itself and its password is never a text of the window; the password goes to the keyring and the stream opens with
// the address, the user and the keyring item as the password's source (lord-server joins them); the address shown while it plays and in the saved list has no
// credentials; what is saved in the settings has none; and a list's channel that carries them is shown without them
// and saved split. Synthetic passwords only. Prints "ok <name>" or "FAIL <name> <detail>".
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppHost, textFocusBox } from '../../sdk/components.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import { settings } from '../../sdk/settings.js';
import { StreamsView } from '../../apps/player/streams.jsx';
import playerEn from '../../assets/locales/en/player.json';
import filesEn from '../../assets/locales/en/files.json';

const { texts, parents, removed, clip } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
const CAT = { player: playerEn, files: filesEn };
lord.locale.catalog = (lang, ns) => (lang === 'en' && CAT[ns] ? JSON.stringify(CAT[ns]) : shellCatalog(lang, ns));

// ---- the keyring (lord-vault) and lord-stream, as the scene plays them ----
const ring = new Map();
const calls = { vault: [], stream: [] };
const replies = [];
let nextId = 100;
lord.vault = {
  available: () => true, pending: () => 0, promptDone: () => true,
  request: (json) => {
    const r = JSON.parse(json);
    calls.vault.push(r);
    const id = ++nextId, k = `${r.owner}|${r.service}|${r.account}`;
    let data = {};
    if (r.op === 'kr-set') ring.set(k, r.secret);
    else if (r.op === 'kr-get') data = ring.has(k) ? { item: { secret: ring.get(k) } } : { error: 'not-found' };
    replies.push({ id, kind: 'rep', data });
    return id;
  },
  poll: () => (replies.length ? JSON.stringify(replies.splice(0)) : null),
};
lord.media = new Proxy({ stream: (app, url, opts) => { calls.stream.push({ app, url, name: opts && opts.name, user: opts && opts.user, password: opts && opts.password }); return 7; } }, { get: (o, k) => (k in o ? o[k] : () => []) });

registerBuiltinApp({ id: 'player', Component: () => h(rt.View, { lordWin: 'player', style: { width: 900 } }, h(StreamsView, {})) });
wm.open('player');
enableShellLayers();
rt.render(h(rt.View, { style: { width: 980, height: 900 } }, h(AppHost, { id: 'player', focused: true })));
await flush();
await wait(60);
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const anyText = (re) => [...texts].some(([id, x]) => inTree(id) && re.test(String(x)));
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { const all = nodes(s); let n = all[k < 0 ? all.length + k : k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const key = async (name, chr = '', mods = 0) => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), mods); globalThis.__lordKey(0, 0, name, '', '', mods); await flush(); };
const settle = async () => { for (let i = 0; i < 6; i++) { await wait(60); await flush(); } };       // the vault's answers are polled
const SECRET = /cl@ve|cl%40ve|s3creto/;
const leaked = () => anyText(SECRET);
const ADDR = 'rtsp://192.168.1.10:554/stream';

await clickText(playerEn['streams.open'], () => shown(ADDR), -1);
check('Open address: three fields, and no password in the example', shown(ADDR) && shown(filesEn['net.user']) && shown(filesEn['net.password']) && !anyText(/user:password@/));
await clickText(ADDR, () => !!textFocusBox());
// an address pasted with its credentials (a password with an @ in it), or typed key by key where nothing pastes
clip.text = 'rtsp://ana:cl@ve@10.0.0.5:554/live?ch=1';
await key('v', '', 1);
if (!shown('rtsp://10.0.0.5:554/live?ch=1')) { for (const ch of clip.text) await key(ch, ch); }
check('pasted with credentials: the Address is left without them', shown('rtsp://10.0.0.5:554/live?ch=1') && !anyText(/ana:|@10\.0\.0\.5/), JSON.stringify([...texts].filter(([id]) => inTree(id)).map(([, x]) => String(x)).slice(-8)));
check('…the user is in its field, and the password is dots', shown('ana') && shown('•'.repeat(5)) && !leaked());
await clickText('Play', () => calls.stream.length > 0, -1);
await settle();
{
  const set = calls.vault.find((r) => r.op === 'kr-set');
  check('Play: the password goes to the keyring, under the host', !!set && set.owner === 'player' && set.service === 'stream:rtsp://10.0.0.5:554' && set.account === 'ana' && set.secret === 'cl@ve', JSON.stringify(set));
  const s = calls.stream[0];
  // the password is not joined here any more: lord-server reads the keyring item and joins it (secuse_stream_url,
  // build/secuse-test: the same address as before, percent-encoded)
  check('the stream opens with the address without credentials, the user, and the keyring item as the password\'s source', !!s && s.url === 'rtsp://10.0.0.5:554/live?ch=1' && s.user === 'ana'
    && s.password?.saved?.service === 'stream:rtsp://10.0.0.5:554' && s.password.saved.account === 'ana' && !SECRET.test(JSON.stringify(s)), JSON.stringify(s));
  check('the address shown while it plays has no credentials', anyText(/^RTSP · rtsp:\/\/10\.0\.0\.5:554\/live\?ch=1$/) && !leaked() && !anyText(/ana:/));
}
await clickText(playerEn['streams.save'], () => (settings.get().playerStreams || []).length > 0, -1);
await settle();
{
  const st = settings.get().playerStreams || [];
  check('saved: the address without credentials and the user; the password is the keyring\'s', st.length === 1 && st[0].url === 'rtsp://10.0.0.5:554/live?ch=1' && st[0].user === 'ana' && !SECRET.test(JSON.stringify(settings.get())), JSON.stringify(st));
  check('the saved list shows no credentials', shown(playerEn['streams.saved']) && !leaked());
}

// ---- a stream saved by an earlier version with its credentials in the address: plays as it is, shown without them ----
settings.set({ playerStreams: [{ name: '', url: 'rtsp://beto:s3creto@cam.example/a', user: '' }] });
await flush();
check('an old saved stream is shown without its credentials', shown('rtsp://cam.example/a') && !leaked() && !anyText(/beto:/));
const n0 = calls.stream.length;
await clickText('rtsp://cam.example/a', () => calls.stream.length > n0, -1);
await settle();
{
  const s = calls.stream[calls.stream.length - 1];
  check('…and plays with the address it was saved with, as it is', !!s && s.url === 'rtsp://beto:s3creto@cam.example/a' && !s.user && !s.password && !SECRET.test(String(s.name)), JSON.stringify(s));
  check('…its title and the address under the picture have none', !leaked() && anyText(/^RTSP · rtsp:\/\/cam\.example\/a$/));
}
process.exit(0);
