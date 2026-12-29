// safes_files_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): safes (docs/ENCRYPTED-DISKS.md part A) in
// Files and Passwords' list, first without lord.safe: no menu row, no icon, no kind, no sidebar row, no
// section, no text; then over the stand-in (safes_scene/standin.js): sdk/safe.js's contract (which natives, which members, only
// handles in the fields), the sheets with secret fields, and that an AI agent's input opens and changes nothing.
import { kids } from './files_sidebar_scene_lord.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { settings } from '../../sdk/settings.js';
import { kindOf } from '../../sdk/filekinds.js';
import { extractEntry } from '../../apps/files/archive.js';
import * as S from '../../sdk/safe.js';
import { windows, wm, registerBuiltinApp } from '../../sdk/windows.js';
import { notifications, dismissNotification } from '../../sdk/notify.js';
import { SafeSheets, SafePrompt, safeMenu } from '../../sdk/safesheets.jsx';
import { createSafeStandin } from './safes_scene/standin.js';
import { SafesView } from '../../apps/passwords/Safes.jsx';
import Files from '../../apps/files/index.jsx';
import SafeSettings from '../../apps/safe-settings/index.jsx';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 25; i++) await new Promise((r) => setImmediate(r)); await new Promise((r) => setTimeout(r, 5)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shown = () => [...texts].filter(([id]) => inTree(id)).map(([, s]) => s);
const nodeOf = (label) => parents.get([...texts].filter(([id, s]) => s === label && inTree(id)).pop()?.[0]);
const click = async (label, b = 0) => { const n = nodeOf(label); if (!n) { check(`press ${label}`, false, JSON.stringify(shown().slice(-20))); return; } globalThis.__lordEvent('down', n, 40, 150, b); globalThis.__lordEvent('up', n, 40, 150, b); await flush(); };
const HOME = '/home/test', DOC = `${HOME}/Papers.safe`;
// a window with its overlay host, where its sheets are drawn
function Win({ children }) {
  const [host, setHost] = React.useState(null);
  return h(rt.View, { style: { width: 1100, height: 700 } }, h(AppWindowContext.Provider, { value: { id: 'files-1', args: {}, overlayHost: host } }, children), h(rt.View, { ref: setHost }));
}
const mount = (el) => rt.render(h(Win, null, el));

// the folder has a .safe file
const files = new Set([DOC]), uuids = new Map();
const realStat = lord.fs.stat;
const fsApi = { list: lord.fs.list, stat: (p) => (files.has(p) ? { name: p.split('/').pop(), path: p, dir: false, size: 48, mtime: 1 } : realStat(p)) };
{ const base = lord.fs; lord.fs = new Proxy(base, { get: (o, k) => (k in fsApi ? fsApi[k] : k === 'statAsync' || k === 'freeAsync' ? (p) => { const req = Math.floor(Math.random() * 1e9); setImmediate(() => { let r; try { r = k === 'statAsync' ? { stat: lord.fs.stat(p) } : lord.fs.free(p); } catch (e) { r = { error: 'sys.errno errno=ENOENT' }; } globalThis.__lordFsReply(req, r); }); return req; } : k === 'listAsync' ? (p) => { const req = Math.floor(Math.random() * 1e9); setTimeout(() => globalThis.__lordFsReply(req, { entries: p === HOME ? [...o.list(p), { name: 'Papers.safe', dir: false, size: 48, mtime: 1 }] : [] }), 0); return req; } : o[k]) }); }

// ---- 1. without lord.safe: nothing ----
check('no natives, no safes', !S.safesAvailable() && !S.safesListed());
settings.set({ safes: { known: [DOC] } });                          // even with a list left behind in the settings
mount(h(Files));
await flush(); await flush();
check('Files lists the file as any other', shown().includes('Papers.safe') && kindOf({ name: 'Papers.safe' }) === 'other', JSON.stringify(shown().slice(-12)));
check('no row in the sidebar', !shown().includes('Papers'));
await click('Papers.safe', 2);
check('nor in the file\'s menu', shown().includes('files.menu.getInfo') && !shown().some((x) => String(x).startsWith('safes.')), JSON.stringify(shown().filter((x) => /safe/i.test(x))));
check('asking opens nothing', S.askSafe('new') === false && S.askSafe('open', DOC) === false && S.safeAsked.get() === null);
let threw = null;
try { await S.safes.open(DOC, { way: 'password' }, { password: 3 }); } catch (e) { threw = e.code; }
check('a call fails, asking nothing', threw === 'failed');
S.safes.leave(DOC);
mount(h(SafeSheets, { ask: null, onAsk: () => {}, onOpened: () => {}, onClosed: () => {}, onMade: () => {} }));
await flush();
check('no text of a safe anywhere', !shown().some((x) => String(x).startsWith('safes.')), JSON.stringify(shown()));

// ---- 2. the contract, over the stand-in ----
const fields = new Map();
let next = 1, keys = 0;
lord.secret = {
  add: () => { fields.set(next, 0); return next++; }, open: () => 0, focus: (k) => { keys = k && fields.has(k) ? k : 0; return !k || fields.has(k); },
  close: (k) => fields.delete(k), chars: (k) => fields.get(k) || 0, same: (a, b) => a !== b && fields.has(a) && fields.get(a) === fields.get(b),
  check: (k, rule) => (rule === 'strength' && fields.get(k) ? { score: 3, bits: 60, common: false } : null), paste: () => false, caps: () => false, usable: () => usable,
};
let usable = true;
const type = async (n) => { if (!keys) return false; fields.set(keys, fields.get(keys) + n); globalThis.__lordSecret(keys, 'change', fields.get(keys)); await flush(); return true; };
const field = (n) => { fields.set(next, n); return next++; };
const written = [];
const { safe, control } = createSafeStandin({ say: (id, what, json) => globalThis.__lordSafe(id, what, json), secret: () => lord.secret, root: () => '/media/test',
  files: { exists: (p) => files.has(p), isSafe: (p) => files.has(p), write: (p) => { files.add(p); written.push(p); }, folder: () => {}, id: (p, id) => { if (id) uuids.set(p, id); return uuids.get(p) || ''; } } });
control.set({ speed: 0, touchMs: null });
const asked = [];
lord.safe = Object.fromEntries(Object.keys(safe).map((k) => [k, typeof safe[k] !== 'function' ? safe[k] : (...a) => { asked.push([k, ...a]); return safe[k](...a); }]));
// (the optional ones, docs/SAFE-SETTINGS.md, are safe_settings_scene's: here everything is as with a lord-server that has none of them)
check('the stand-in has every native of the contract and no other', JSON.stringify(Object.keys(safe).filter((k) => k !== 'grows').sort()) === JSON.stringify(Object.keys(S.CALLS).filter((k) => !S.CALLS[k].optional).sort()));
check('now there are safes', S.safesAvailable());
{ const one = lord.safe.setClosing; delete lord.safe.setClosing; check('one native missing: no safes at all', !S.safesAvailable()); lord.safe.setClosing = one; }
control.add(DOC, { length: 12, key: 'YubiKey 5C NFC' });
const code = async (p) => { try { await p; return 'ok'; } catch (e) { return e instanceof TypeError ? 'TypeError' : e.code; } };
check('a password as a string never reaches the native', await code(S.safes.open(DOC, { way: 'password' }, { password: 'secreto 12345' })) === 'TypeError' && !asked.some((a) => a[0] === 'open'), JSON.stringify(asked));
check('nor an unknown field or member', await code(S.safes.open(DOC, { way: 'password' }, { pass: 1 })) === 'TypeError' && await code(S.safes.open(DOC, { way: 'password', password: 'x' }, {})) === 'TypeError');
check('it is closed again after that', !S.safesState.get()[DOC] || S.safesState.get()[DOC].state === 'error', JSON.stringify(S.safesState.get()));
S.safes.settle(DOC);
check('a wrong password', await code(S.safes.open(DOC, { way: 'password' }, { password: field(5) })) === 'wrong' && S.safesState.get()[DOC].error === 'wrong');
check('the right one', await code(S.safes.open(DOC, { way: 'password' }, { password: field(12) })) === 'ok' && S.safes.mountOf(DOC) === '/media/test/Papers');
check('the fields are spent', fields.size === 0, String(fields.size));
check('it is a known safe', S.knownSafes().includes(DOC));
control.set({ busy: { [DOC]: [{ app: 'Writer', file: 'Contract.odt' }] } });
check('busy: open still, and by whom', await code(S.safes.close(DOC)) === 'busy' && S.safesState.get()[DOC].by[0].app === 'Writer');
control.event('sleep');
await flush();
check('sleep with a file open: it stays open', S.safesState.get()[DOC].state === 'busy');
S.safes.leave(DOC);
control.set({ busy: {} });
control.event('lock');
check('the screen locks: open (off at first)', S.safesState.get()[DOC]?.state === 'open');
check('its choices are kept', S.safes.setClosing(DOC, { sleep: true, lock: true, idle: 15 }) === true && (await S.safes.info(DOC)).closing.idle === 15);
control.event('lock');
check('and now it closes', !S.safesState.get()[DOC]);
{ const p = S.safes.open(DOC, { way: 'key' }, {}); await flush(); await flush(); check('a security key waits for the touch', S.safesState.get()[DOC].state === 'touch'); p.cancel(); check('Cancel: closed, nothing to say', await code(p) === 'cancelled' && !S.safesState.get()[DOC]); }
{ const info = await S.safes.info(DOC); check('the recovery key can\'t be removed', await code(S.safes.removeWay(DOC, { id: 'r', proof: 'password' }, { proofPassword: field(12) })) === 'last-way' && info.ways.length === 3); }
check('a way is removed with one that stays', await code(S.safes.removeWay(DOC, { id: 'k0', proof: 'password' }, { proofPassword: field(12) })) === 'ok' && await code(S.safes.removeWay(DOC, { id: 'p0', proof: 'recovery' }, { proofRecovery: field(47) })) === 'last-way');

// ---- 3. an AI agent's input ----
const refused = [];
let agent = false;
lord.hands = { injecting: () => agent, refuseInput: (w) => refused.push(w) };
agent = true;
asked.length = 0;
const agentCodes = [await code(S.safes.open(DOC, { way: 'recovery' }, { recovery: 1 })), await code(S.safes.create(`${HOME}/N.safe`, { size: 1, password: true, key: false, keep: false }, {})), await code(S.safes.close(DOC)), await code(S.safes.addWay(DOC, { kind: 'key', label: '', proof: 'key' }, {})), await code(S.safes.removeWay(DOC, { id: 'p0', proof: 'key' }, {})), await code(S.safes.newRecovery(DOC, { proof: 'key' }, {}))];
check('an agent opens, makes, closes and changes nothing', agentCodes.every((c) => c === 'refused') && S.safes.setClosing(DOC, {}) === false && !asked.length, JSON.stringify([agentCodes, asked]));
check('and is told it is the person\'s', refused.length > 0 && refused.every((w) => w === 'person-only'));
check('nor through Passwords\' ask', S.askSafe('new') === false && S.askSafe('open', DOC) === false);
agent = false;

// ---- 4. Files ----
settings.set({ safes: { known: [DOC] } });
mount(h('view', { style: {} }));
await flush();
mount(h(Files));
await flush(); await flush();
check('the sidebar has its row', shown().includes('Papers'));
agent = true;
await click('Papers');
check('an agent\'s click on it asks nothing', !shown().includes('safes.open.title'));
agent = false;
await click('Papers');
await flush();
check('the person\'s click asks', shown().includes('safes.open.title') && !!keys, JSON.stringify(shown().slice(-14)));
await type(12);
await click('files.menu.open');
await flush(); await flush();
check('it opens', S.safesState.get()[DOC]?.state === 'open', JSON.stringify([S.safesState.get(), shown().slice(-8)]));
check('and what it holds isn\'t kept in Recent folders', !(settings.get().files?.recentFolders || []).some((p) => p.startsWith('/media/test')), JSON.stringify(settings.get().files));
control.event('signout');
await flush();
check('it closed by itself: the window leaves the folder that is gone', !shown().includes('safes.open.title') && !S.safesState.get()[DOC]);

// ---- 4b. what it takes, and how much of it is used ----
{
  const GB = 1024 ** 3, disk0 = lord.fs;
  let sizes = { size: 100 * GB, disk: 7 * GB }, inside = { total: 98 * GB, free: 91 * GB }, host = { total: 900 * GB, free: 400 * GB }, slow = false;
  const say = (r) => (slow ? { error: 'share.notResponding' } : r);
  let n = 9e8;
  const later = (r) => { const req = ++n; setImmediate(() => globalThis.__lordFsReply(req, r)); return req; };
  lord.fs = new Proxy(disk0, { get: (o, k) => (k === 'stat' ? (p) => ({ ...o.stat(p), ...(p === DOC ? sizes : null) }) : k === 'statAsync' ? (p) => later(say({ stat: { ...o.stat(p), ...sizes } }))
    : k === 'freeAsync' ? (p) => later(p.startsWith('/media/test/Papers') ? say(inside) : host) : k === 'free' ? (p) => (p.startsWith('/media/test/Papers') ? inside : host)
      : k === 'listAsync' ? () => later({ entries: [{ name: 'Papers.safe', link: false, dir: false, ...sizes, mtime: 1 }] }) : o[k]) });
  const has = (re) => shown().some((x) => re.test(String(x)));
  await S.measureSafe(DOC); await flush();
  const closed = S.safeSpaces.get()[DOC];
  check('closed: what its file takes, up to its maximum', closed && !closed.open && closed.used === 7 * GB && closed.max === 100 * GB && !closed.below, JSON.stringify(closed));
  mount(h('view', { style: {} })); await flush(); mount(h(Files)); await flush(); await flush();
  await click('Papers.safe'); await flush();
  check('the status bar says both for the one selected', has(/^.*safes\.space\.closed/), JSON.stringify(shown().slice(-10)));
  check('the row isn\'t as large as its maximum', !has(/^100\.0 GB$/), JSON.stringify(shown().filter((x) => /GB/.test(x))));
  await S.safes.open(DOC, { way: 'recovery' }, { recovery: field(47) }); await flush(); await S.measureSafe(DOC); await flush();
  const open = S.safeSpaces.get()[DOC];
  check('open: what is inside', open?.open && open.used === 7 * GB && open.max === 98 * GB && open.free === 91 * GB, JSON.stringify(open));
  // (startSafes, as the shell does: the list goes to lord-server for the app)
  S.startSafes(); await flush(); await flush();
  const rows = () => JSON.parse(asked.filter((a) => a[0] === 'publish').pop()[1]);
  const row = rows().find((r) => r.path === DOC);
  check('Passwords is given the numbers, and nothing else', JSON.stringify(Object.keys(row)) === JSON.stringify(['path', 'name', 'where', 'state', 'used', 'max', 'free']) && row.used === 7 * GB, JSON.stringify(row));
  const told = asked.filter((a) => a[0] === 'publish').length;
  inside = { total: 98 * GB, free: 91 * GB - 1e6 }; await S.measureSafe(DOC); await flush();
  check('a change too small to be read isn\'t told', asked.filter((a) => a[0] === 'publish').length === told);
  host = { total: 900 * GB, free: 0 }; await S.measureSafe(DOC); await flush();
  check('its disk is full: it says so', S.safeSpaces.get()[DOC].below === true, JSON.stringify(S.safeSpaces.get()[DOC]));
  mount(h('view', { style: {} })); await flush(); mount(h(SafesView, { onOpenItem: () => {} })); await flush();
  check('Passwords shows its bar, its text and why', has(/safes\.space\.open/) && has(/safes\.space\.percent/) && has(/⚠ safes\.space\.below/), JSON.stringify(shown().slice(-20)));
  slow = true; const before = S.safeSpaces.get()[DOC]; await S.measureSafe(DOC); await flush();
  check('a disk that doesn\'t answer: what was known stays', S.safeSpaces.get()[DOC] === before);
  slow = false; host = { total: 900 * GB, free: 400 * GB }; sizes = { size: 4 * GB, disk: 4 * GB };
  await S.safes.close(DOC); await flush(); await S.measureSafe(DOC); await flush(); await flush();
  check('closed on a disk that takes its whole size: no bar is made up', S.safeSpaces.get()[DOC]?.part === null && !has(/safes\.space\.percent/), JSON.stringify([S.safeSpaces.get()[DOC], shown().slice(-12)]));
  // one that grows: its maximum is read from its header when somebody looks at it, once for that file
  sizes = { size: 3 * GB, disk: 2 * GB };
  asked.length = 0;
  control.add(DOC, { length: 12, key: 'YubiKey 5C NFC', size: 100 * GB, used: 2 * GB });
  await S.measureSafe(DOC); await flush();
  check('not asked for a list nobody looks at', !asked.some((a) => a[0] === 'info') && S.safeSpaces.get()[DOC].max === 3 * GB);
  await S.measureSafe(DOC, true); await flush(); await S.measureSafe(DOC, true); await flush();
  const grown = S.safeSpaces.get()[DOC];
  check('its maximum, from its header, asked once', grown.used === 2 * GB && grown.max === 100 * GB && asked.filter((a) => a[0] === 'info').length === 1, JSON.stringify([grown, asked]));
  agent = true; sizes = { size: 4 * GB, disk: 2 * GB }; refused.length = 0;
  await S.measureSafe(DOC, true); await flush();
  check('while an agent is at work nothing is said to it', refused.length === 0);
  agent = false;
  check('nothing of it is in the settings', !JSON.stringify(settings.get().safes).includes('used'));
  lord.fs = disk0;
  S.safesState.set({}); mount(h('view', { style: {} })); await flush();
}

// ---- 4c. made smaller: a new one beside it, and the old one as it was ----
{
  const row = { kind: 'smaller', path: DOC };
  let made = '';
  const Sheet = () => { const [ask, onAsk] = React.useState(row); return h(SafeSheets, { ask, onAsk, onMade: (p) => { made = p; }, onOpened: () => {}, onClosed: () => {} }); };
  check('the menu has one entry for its settings, open or closed, and Close for an open one', [false, true].map((o) => safeMenu(DOC, o, {}).map((m) => `${m.label} ${m.handsDeny}`).join()).join('|') === 'safes.menu.settings never|safes.menu.close never,safes.menu.settings never');
  control.set({ shrinkMs: 0 });
  mount(h('view', { style: {} })); await flush(); mount(h(Sheet)); await flush(); await flush();
  check('it says what it does, and how it is now', shown().some((x) => String(x).startsWith('safes.smaller.how')) && shown().some((x) => String(x).startsWith('safes.smaller.now')), JSON.stringify(shown()));
  await type(12); asked.length = 0;
  await click('safes.smaller.go');
  for (let i = 0; i < 60 && !made; i++) await flush();
  await flush();
  const call = asked.find((a) => a[0] === 'shrink');
  check('asked with the new name and a handle', call && call[1] === DOC && JSON.parse(call[2]).to === `${HOME}/safes.smaller.name.safe` && Number.isInteger(call[3].password), JSON.stringify(call));
  check('it is made, and says that the old one stays', made.endsWith('.safe') && shown().some((x) => String(x).startsWith('safes.smaller.done')) && shown().some((x) => String(x).startsWith('safes.smaller.keep')), JSON.stringify(shown().slice(-8)));
  check('and is known, closed', S.knownSafes().includes(made) && !S.safesState.get()[made]);
  agent = true; check('an agent can\'t ask for it', await code(S.safes.shrink(DOC, { way: 'password', to: `${HOME}/x.safe` }, {})) === 'refused'); agent = false;
  check('nor with a password as a text', await code(S.safes.shrink(DOC, { way: 'password', to: `${HOME}/x.safe` }, { password: 'secreto 123' })) === 'TypeError');
  // closed with a lot of free space in its file: said once for that safe, and its button opens the sheet
  const GB = 1024 ** 3, before = lord.fs, off = notifications.subscribe(() => {});
  const told = () => notifications.get().filter((n) => n.title.startsWith('safes.smaller.offer'));
  lord.fs = new Proxy(before, { get: (o, k) => (k === 'statAsync' ? (p) => { const req = 7e8 + Math.floor(Math.random() * 1e6); setImmediate(() => globalThis.__lordFsReply(req, { stat: { ...o.stat(p), size: 9 * GB, disk: 4 * GB } })); return req; } : o[k]) });
  const cycle = async (spare) => { control.set({ spare }); await S.safes.open(DOC, { way: 'password' }, { password: field(12) }); await S.safes.close(DOC); await flush(); await flush(); };
  await cycle(0.4 * GB); check('a little: nothing is said', !told().length);
  await cycle(5 * GB); check('a lot: said', told().length === 1, JSON.stringify(notifications.get().map((n) => n.title)));
  agent = true; told()[0].actions[0].run(); check('its button isn\'t for an agent', S.safeAsked.get() === null); agent = false;
  told()[0].actions[0].run(); check('its button opens the sheet, and nothing is done yet', S.safeAsked.get()?.kind === 'smaller' && S.safeAsked.get().path === DOC); S.safeAsked.set(null);
  await cycle(5 * GB); check('once, whatever they did', told().length === 1);
  control.set({ spare: 0 }); lord.fs = before; if (typeof off === 'function') off();
  settings.set({ safes: { known: [DOC] } }); files.delete(made);
  mount(h('view', { style: {} })); await flush();
}

// ---- 4d. a damaged one: its files copied out, and what stays is said until the person says what to do with it ----
{
  let ask = { kind: 'open', path: DOC }, set = null;
  const Sheet = () => { const [a, onAsk] = React.useState(ask); set = onAsk; ask = a; return h(SafeSheets, { ask: a, onAsk, onMade: () => {}, onOpened: () => {}, onClosed: () => {} }); };
  const has = (k) => shown().some((x) => String(x).startsWith(k));
  const settle = async (k) => { for (let i = 0; i < 80 && !has(k); i++) await flush(); await flush(); };
  const last = (name) => asked.filter((a) => a[0] === name).pop();
  control.set({ damaged: [DOC], shrinkMs: 0 });
  mount(h('view', { style: {} })); await flush(); mount(h(Sheet)); await flush(); await flush();
  check('before trying, no word of a rescue', !has('safes.rescue.ask'));
  await type(12); await click('files.menu.open'); await settle('safes.rescue.ask');
  check('a check that gave it up: it offers its files', has('safes.err.check') && has('safes.rescue.ask'), JSON.stringify(shown()));
  await click('safes.rescue.ask'); await flush(); await flush();
  check('the sheet says that they won\'t be encrypted there', ask.kind === 'rescue' && has('safes.rescue.why'), JSON.stringify(shown()));
  asked.length = 0; await type(12); await click('safes.rescue.go'); await settle('safes.rescue.done');
  check('asked with a new folder and a handle, and nothing said yes to', last('rescue') && JSON.parse(last('rescue')[2]).to.startsWith(HOME) && JSON.parse(last('rescue')[2]).cloud === false && JSON.parse(last('rescue')[2]).unknown === false && Number.isInteger(last('rescue')[3].password), JSON.stringify(last('rescue')));
  check('how many came out, how many not, that some may be damaged, and that they aren\'t encrypted', ['safes.rescue.files', 'safes.rescue.unread', 'safes.rescue.doubt', 'safes.rescue.plain', 'safes.rescue.delete'].every(has) && shown().some((x) => String(x).includes('1221') || String(x).includes('1,221')), JSON.stringify(shown()));
  check('it isn\'t open', !S.safesState.get()[DOC] || S.safesState.get()[DOC].state === 'error');
  asked.length = 0; await click('safes.rescue.delete'); await flush(); await flush(); await flush();
  check('deleted when they ask for it', !!last('dropRescued') && !lord.safe.rescued().length && ask === null, JSON.stringify(asked));
  // lord-server says where it can't go, whatever this side thought
  for (const [o, code_] of [[{ remote: true }, 'cloud'], [{ shares: 'unknown' }, 'unknown']]) {
    control.set({ remote: false, shares: [], ...o }); set({ kind: 'rescue', path: DOC }); await flush(); await flush(); await flush();
    await type(12); await click('safes.rescue.go'); await settle(`safes.rescue.${code_}`);
    check(`${code_}: it asks`, has(`safes.rescue.${code_}`) && !has('safes.rescue.done'), JSON.stringify(shown()));
    await type(12); asked.length = 0; await click('safes.rescue.go'); await flush();
    check(`${code_}: and nothing goes there without a yes`, !last('rescue'));
    await click(`safes.rescue.${code_}`); await click('safes.rescue.go'); await settle('safes.rescue.done');
    check(`${code_}: with it, it does`, last('rescue') && JSON.parse(last('rescue')[2])[code_] === true && has('safes.rescue.done'), JSON.stringify(last('rescue')));
    await click('files.close'); await flush();
    check(`${code_}: closed, they are the person's`, !!last('keepRescued') && !lord.safe.rescued().length);
  }
  control.set({ shares: [HOME], remote: false }); set({ kind: 'rescue', path: DOC }); await flush(); await flush(); await type(12); await click('safes.rescue.go'); await settle('safes.err.shared');
  check('a shared folder: no, and no box to say yes', has('safes.err.shared') && !has('safes.rescue.unknown') && !has('safes.rescue.done'), JSON.stringify(shown()));
  // it stopped before the end: kept, and said
  control.set({ shares: [], rescue: { how: 'space', files: 7 } }); set(null); await flush(); set({ kind: 'rescue', path: DOC }); await flush(); await flush(); await type(12); await click('safes.rescue.go'); await settle('safes.rescue.done');
  check('the disk filled up: said, with what there is', has('safes.rescue.space'), JSON.stringify(shown()));
  // Cancel takes what had come out with it; the window closing, whoever closes it, keeps it and says where it is
  const until = async (f) => { for (let i = 0; i < 200 && !f(); i++) await flush(); };
  const start = async () => { set(null); await flush(); for (const x of lord.safe.rescued()) S.safes.keepRescued(x.path); control.set({ speed: 0, rescue: null }); set({ kind: 'rescue', path: DOC }); await flush(); await flush(); await type(12); asked.length = 0; control.set({ speed: 1, shrinkMs: 3000 }); await click('safes.rescue.go'); await until(() => shown().some((x) => String(x).startsWith('safes.rescue.checking'))); await new Promise((r) => setTimeout(r, 500)); };
  const news = () => notifications.get().filter((n) => n.title.startsWith('safes.rescue.found')).length;
  await start(); await click('files.cancel'); await flush(); await flush();
  check('Cancel: asked to delete it, and nothing is left', !!last('cancelRescue') && !lord.safe.rescued().length, JSON.stringify(asked.map((a) => a[0])));
  let before_ = news();
  await start(); set(null); await until(() => news() > before_);
  check('the window closes: only stopped, what came out stays, and it is said', !!last('cancel') && !last('cancelRescue') && lord.safe.rescued().length === 1 && news() === before_ + 1, JSON.stringify([asked.map((a) => a[0]), news()]));
  before_ = news();
  await start(); agent = true; await click('files.cancel'); await flush(); await flush(); agent = false;
  check('an agent that gets to press it can only stop it', !last('cancelRescue') && lord.safe.rescued().length === 1, JSON.stringify(asked.map((a) => a[0])));
  control.set({ speed: 0, shrinkMs: 0, rescue: { how: 'space', files: 7 } }); for (const x of lord.safe.rescued()) S.safes.keepRescued(x.path);
  for (const n of notifications.get().filter((x) => x.title.startsWith('safes.rescue.found'))) dismissNotification(n.id);
  set(null); await flush(); set({ kind: 'rescue', path: DOC }); await flush(); await flush(); await type(12); await click('safes.rescue.go'); await settle('safes.rescue.done');
  // the session ends with that on the screen: told at the next one
  set(null); await flush();
  const told = () => notifications.get().filter((n) => n.title.startsWith('safes.rescue.found'));
  S.tellRescued(); await flush();
  check('the next session tells it, and it stays', told().length === 1 && told()[0].sticky && told()[0].actions.length === 2, JSON.stringify(notifications.get().map((n) => n.title)));
  agent = true; told()[0].actions.forEach((a) => a.run()); await flush(); check('its buttons aren\'t for an agent', lord.safe.rescued().length === 1); agent = false;
  told()[0].actions.find((a) => a.id === 'delete').run(); await flush(); await flush(); await flush();
  check('deleted from there', !lord.safe.rescued().length);
  agent = true;
  check('nor can one ask for a rescue, or delete', await code(S.safes.rescue(DOC, { way: 'password', to: `${HOME}/x` }, {})) === 'refused' && await code(S.safes.dropRescued(`${HOME}/x`)) === 'refused');
  agent = false; control.set({ damaged: [], rescue: null }); S.safes.settle(DOC);
  mount(h('view', { style: {} })); await flush();
}

// ---- 5. a new safe, without this computer's keyboard and with it ----
let ask = null, made = null, opened = null;
const sheets = () => mount(h('view', null, h(SafeSheets, { ask, onAsk: (a) => { ask = a; sheets(); }, onOpened: (p, m) => { opened = m; }, onClosed: () => {}, onMade: (p) => { made = p; } })));
usable = false;
ask = { kind: 'new', dir: HOME };
sheets(); await flush();
check('no keyboard of this computer: it says so and has no field', shown().includes('safes.noKeyboard') && !shown().includes('passwords.method.password • ') && fields.size === 0);
asked.length = 0;
await click('cloud.crypt.create');
check('and nothing is made', !asked.some((a) => a[0] === 'create'));
usable = true;
await new Promise((r) => setTimeout(r, 1700)); await flush();
check('the keyboard is back: so are the fields', !shown().includes('safes.noKeyboard') && shown().includes('safes.repeat'));
await click('safes.repeat'); await type(9);
await click('cloud.crypt.create');
check('a short password is said before asking', shown().includes('safes.err.short') && !asked.some((a) => a[0] === 'create'), JSON.stringify(shown().slice(-6)));
await click('passwords.method.password'); await type(10);
await click('cloud.crypt.create');
check('two different ones too', shown().includes('safes.err.mismatch') && !asked.some((a) => a[0] === 'create'), JSON.stringify(shown().slice(-6)));
ask = null; sheets(); await flush();
ask = { kind: 'new', dir: HOME }; sheets(); await flush();
await click('safes.repeat'); await type(10);
await click('passwords.method.password'); await type(10);
await click('cloud.crypt.create'); await flush(); await flush(); await flush();
const c = asked.find((a) => a[0] === 'create');
check('it is made, with handles and no text', !!c && Object.values(c[3]).every(Number.isInteger) && JSON.stringify(JSON.parse(c[2])) === JSON.stringify({ size: 20 * 1024 ** 3, password: true, key: false, keep: false }), JSON.stringify(c));
check('and then the recovery key', made && ask?.kind === 'recovery' && shown().includes('safes.recovery.nobody'), JSON.stringify(ask && ask.kind));
await click('passwords.recovery.done');
check('Done waits for the group typed back', ask?.kind === 'recovery' && opened === null);

// ---- 6. Passwords' list and the desktop's prompt ----
// (and a window with a safe's sheets, or its settings, that can be closed: win)
let nth = 0;
let win = null;
const Closable = () => { const [a, setA] = React.useState(null), up = React.useContext(AppWindowContext); win = (x) => setA(x && { ...x, n: ++nth });
  if (a?.kind === 'ways' || a?.kind === 'closing') return h(AppWindowContext.Provider, { key: a.n, value: { ...up, id: `safe-settings#${a.n}`, args: { path: a.path, section: a.kind } } }, h(SafeSettings));
  return a ? h(SafeSheets, { ask: a, onAsk: setA, onOpened: () => {}, onClosed: () => {}, onMade: () => {} }) : null; };
// (the desktop's prompt, that can be drawn anew, as a change of language does: remount)
let remount = null;
const Prompt = () => { const [n, setN] = React.useState(0); remount = () => setN((x) => x + 1); return h(SafePrompt, { key: n }); };
mount(h('view', null, h(SafesView, { onOpenItem: () => {} }), h(Prompt), h(Closable)));
S.startSafes();
await flush();
check('Passwords lists it', shown().includes('Papers') && shown().includes('safes.menu.new') && S.safesListed(), JSON.stringify(shown()));
check('lord-server has the list for the app: path, name, folder, state and three numbers only', (() => { const r = JSON.parse(control.published()); return r.length > 0 && r.every((x) => ['path,name,where,state', 'path,name,where,state,used,max,free'].includes(Object.keys(x).join()) && [x.used, x.max, x.free].every((v) => v == null || Number.isFinite(v))); })(), control.published());
check('a path that isn\'t in the list is refused', globalThis.__lordSafeAsk('open', '/etc/passwd.safe') === false && globalThis.__lordSafeAsk('format', DOC) === false);
check('the app\'s Open is the desktop\'s sheet', globalThis.__lordSafeAsk('open', DOC) === true);
await flush(); await flush();
check('shown', shown().includes('safes.open.title'));
check('one at a time', globalThis.__lordSafeAsk('new', '') === false);
await click('files.cancel');
check('Cancel closes it', S.safeAsked.get() === null && !shown().includes('safes.open.title'));

// removing a way isn't a new lock (docs/ENCRYPTED-DISKS.md section 7): both sheets that take one away say it
const says = (k) => shown().some((x) => String(x).includes(k));
check('a second password, so that one can go', await code(S.safes.addWay(DOC, { kind: 'password', label: '', proof: 'password' }, { password: field(12), repeat: field(12), proofPassword: field(12) })) === 'ok');
registerBuiltinApp({ id: 'safe-settings', name: 'Safe Settings', size: [900, 660], hidden: true, system: true, component: () => null });
const settingsOpen = () => windows.get().filter((w) => w.app === 'safe-settings');
check('Passwords\' ask opens its settings, once', globalThis.__lordSafeAsk('ways', DOC) === true && settingsOpen().length === 1 && settingsOpen()[0].args?.section === 'ways', JSON.stringify(settingsOpen()));
check('and no sheet', S.safeAsked.get() === null);
for (const w of settingsOpen()) wm.close(w.id, true);
win({ kind: 'ways', path: DOC }); await flush(); await flush();
check('the list of ways says nothing of it', !says('safes.ways.oldCopies') && shown().includes('safes.cfg.recovery.new'), JSON.stringify(shown().slice(-14)));
await click('safes.cfg.recovery.new'); await type(12); await click('safes.cfg.next');
check('a new recovery key: the old one stops working, and why it is wanted is asked', says('safes.ways.recoveryNote') && says('safes.cfg.recovery.lostIt') && says('safes.cfg.recovery.seenWhatAlone'), JSON.stringify(shown().slice(-10)));
await click('files.cancel');
await click('safes.cfg.remove');
check('removing a password or a key: older copies still open with it', says('safes.ways.removeTitle') && says('safes.ways.oldCopies'), JSON.stringify(shown().slice(-10)));
await click('files.cancel');
win(null); await flush();

// A safe's settings go with their own safe, by the uuid in it, and never with a path or a name (docs/SAFE-SETTINGS.md): Papers, that was renamed Old papers
// before there was another Papers
{
  const OLD = `${HOME}/Old papers.safe`, A = `${HOME}/A/In/Papers.safe`, B = `${HOME}/B/In/Papers.safe`;
  let since = 0;
  // of the window alone: what is under the last box that isn't over Passwords' list too
  const up = (id) => { const l = []; for (let n = id; n; n = parents.get(n)) l.push(n); return l; };
  const its = (id) => { const at = [...texts].filter(([i, x]) => i > since && x === 'safes.cfg.file' && inTree(i)).pop()?.[0], other = new Set(up([...texts].filter(([i, x]) => x === 'safes.menu.new' && inTree(i)).pop()?.[0])), root = up(at).filter((n) => !other.has(n)).pop(); return id > since && inTree(id) && up(id).includes(root); };
  const inside = () => [...texts].filter(([id]) => its(id)).map(([, x]) => String(x));
  const now = () => [...texts].filter(([id]) => id > since && inTree(id)).map(([, x]) => String(x)), says = (k) => now().some((x) => x.includes(k));
  const settle = async () => { for (let i = 0; i < 4; i++) await flush(); }, asks = (p) => asked.filter((a) => a[0] === 'info' && a[1] === p).length;
  const move = async (from, to) => { files.delete(from); files.add(to); uuids.set(to, uuids.get(from) || ''); uuids.delete(from); S.safeMoved(from, to); await settle(); };
  const open = async () => { win(null); await flush(); since = Math.max(...texts.keys()); win({ kind: 'ways', path: DOC }); await settle(); };
  const press = async (label) => { const n = parents.get([...texts].filter(([id, x]) => id > since && x === label && inTree(id)).pop()?.[0]); check(`there is ${label}`, !!n, JSON.stringify(now())); if (n) for (const e of ['down', 'up', 'click']) globalThis.__lordEvent(e, n, 40, 150, 0, 0); await settle(); };
  const before = [...files], ids = new Map(uuids);
  await S.safes.info(DOC);
  await move(DOC, OLD);
  files.add(DOC); control.add(DOC, { length: 12, key: 'The new one', anew: true });
  await open();
  check('a move of before the window opened isn\'t of the safe that is there now', says('The new one') && !says('Old papers'), JSON.stringify(now()));
  const n = asks(OLD);
  S.safeMoved(DOC, OLD); await settle();
  check('nor one whose other end is another safe: it was looked at, and the window stayed', asks(OLD) === n + 1 && says('The new one') && !says('Old papers'), `${asks(OLD) - n} ${JSON.stringify(now())}`);
  await move(DOC, A);
  check('its own move is followed', says('The new one') && asks(A) > 0 && !says('remotedesk.tryAgain'), JSON.stringify(now()));
  files.delete(A); files.add(B); uuids.set(B, uuids.get(A)); uuids.delete(A);
  S.safeMoved(`${HOME}/A`, `${HOME}/B`); await settle();
  check('and that of a folder above it', asks(B) > 0 && says('The new one') && !says('remotedesk.tryAgain'), JSON.stringify(now()));
  // two in a row: the second one says where it went from the place of the first
  files.delete(B); files.add(DOC); uuids.set(DOC, uuids.get(B)); uuids.delete(B);
  S.safeMoved(B, A); S.safeMoved(A, DOC); await settle();
  check('two moves in a row', says('The new one') && !says('remotedesk.tryAgain'), JSON.stringify(now()));

  // it can't be read any more: what was read last stays, with why
  files.delete(DOC);
  win({ kind: 'ways', path: DOC }); await settle();
  check('a file that isn\'t there, and was never read: that, and nothing else', says('safes.err.missing') && !says('safes.cfg.ways'), JSON.stringify(now()));
  files.add(DOC); await open();
  const gone = async () => { files.delete(DOC); S.safeMoved(DOC, `${HOME}/nowhere.safe`); await settle(); };
  await gone();
  check('one that was: its list stays, and says why it can\'t be read', says('The new one') && says('safes.err.missing') && says('safes.cfg.lastKnown') && says('remotedesk.tryAgain'), JSON.stringify(now()));
  // (what is on screen now, and not what was drawn before: only this window's tree)
  uuids.set(DOC, ''); files.add(DOC); control.add(DOC, { length: 12, key: 'The new one', anew: true });
  await open(); await press('safes.cfg.recovery.new');
  check('a sheet is open', says('safes.cfg.next'), JSON.stringify(now()));
  await gone();
  check('it stays while its file can\'t be read', says('safes.cfg.next'), JSON.stringify(now()));
  files.add(DOC); uuids.set(DOC, uuids.get(OLD)); control.openNow(DOC); await settle();
  S.safeMoved(`${HOME}/nowhere.safe`, DOC); await settle();
  check('another safe in its place isn\'t taken for it', says('The new one') && says('remotedesk.tryAgain'), JSON.stringify(now()));
  check('the sheet that was open was for the other one: it is closed', !says('safes.cfg.next'), JSON.stringify(now()));
  check('nor is that one\'s being open said of it', inside().includes('safes.state.closed') && !inside().includes('safes.state.open'), JSON.stringify(inside()));
  {
    // everything that can be pressed, in every section: that safe is read, and nothing else is asked of it
    const from = asked.length, seen = new Set(), missed = [], last = Math.max(...texts.keys());
    for (const s of ['ways', 'closing', 'file', 'care']) {
      await press(`safes.cfg.${s}`);
      for (const x of [...new Set(inside())]) if (!seen.has(`${s} ${x}`)) {
        seen.add(`${s} ${x}`);
        if (!inside().includes(x)) await press(`safes.cfg.${s}`);     // (one of the sidebar went to its section)
        const n = parents.get([...texts].filter(([id, y]) => y === x && its(id)).pop()?.[0]);
        if (!n) missed.push(`${s} ${x}`);
        if (n) { for (const e of ['down', 'up', 'click']) globalThis.__lordEvent(e, n, 40, 150, 0, 0); await flush(); }
      }
    }
    await settle();
    const READS = ['info', 'list', 'mountOf', 'outside', 'seen', 'wasOpen', 'publish', 'rescued'], did = asked.slice(from).filter((a) => !READS.includes(a[0]));
    // (nor opens a sheet that would: every one has its Cancel)
    const begun = [...texts].filter(([id, x]) => id > last && (x === 'files.cancel' || String(x).startsWith('safes.smaller.'))).map(([, x]) => x);
    check('and nothing in the window can ask anything of it', did.length === 0 && seen.size > 30 && !begun.length && !missed.length, JSON.stringify([did.map((a) => a[0]), seen.size, begun, missed]));
  }
  await S.safes.close(DOC); await settle();

  uuids.set(DOC, uuids.get(A) || ''); control.add(DOC, { length: 12, key: 'The new one', anew: true }); await open();
  await gone(); files.add(DOC); await press('remotedesk.tryAgain');
  check('back where it was, Try Again reads it', says('The new one') && !now().slice(-60).includes('safes.cfg.lastKnown'), JSON.stringify(now()));
  const m = asks(B);
  await move(DOC, B);
  check('and it is followed as before', asks(B) === m + 2 && !now().slice(-40).includes('safes.cfg.lastKnown'), JSON.stringify(now()));
  await move(B, DOC);

  // an agent's input is being handled while its file is read
  const hands = lord.hands;
  uuids.set(DOC, ''); control.add(DOC, { length: 12, key: 'The new one', anew: true });
  let agent = true;
  lord.hands = { ...(hands || {}), injecting: () => agent };
  since = Math.max(...texts.keys());
  win({ kind: 'closing', path: DOC }); await settle();
  check('nothing is read for an agent', !says('The new one') && !says('safes.err.refused'), JSON.stringify(now()));
  agent = false; await new Promise((r) => setTimeout(r, 500)); await settle();
  check('and the person\'s window reads it when that is over', says('safes.closing.lock'), JSON.stringify(now()));
  lord.hands = hands;
  win(null); await flush();
  files.clear(); for (const f of before) files.add(f);
  uuids.clear(); for (const [k, v] of ids) uuids.set(k, v);
  control.add(DOC, { length: 12 }); S.forgetSafe(OLD); await flush();
}

// a guided change that is over without an answer to give: its new recovery key isn't kept for what comes after
{
  const native = lord.safe, CODE = '7KQ2M-XW4TB-9HRF3-C8VNZ-P5D1J-G6YSE-2TKMA-R4BXQ', ways = [{ id: 'r', kind: 'recovery' }], id = { n: 9000 };
  const answer = (what, json) => () => { const n = ++id.n; setTimeout(() => globalThis.__lordSafe(n, what, JSON.stringify(json)), 0); return n; };
  const after = async (code) => {
    lord.safe = { ...native, step: answer('done', { ways, made: ['r'], bring: [], recovery: CODE }), finish: answer('error', { code }), undo: answer('done', { ways }), noted: () => true };
    await S.safes.step(DOC, { change: 'c1', kind: 'recovery' }, {});
    try { await S.safes.finish(DOC, { change: 'c1', proof: 'key' }, {}); } catch (e) { /* it is what is wanted */ }
    return (await S.safes.undo(DOC, 'c1')).back;
  };
  check('kept while it can be undone, and not once it is over', await after('wrong') === true && await after('change-gone') === false && await after('unsure') === false);
  lord.safe = native;
}

// a disk that fails in the middle of a change of its ways: what each answer says, and never a plain success (safenative.js `left`)
{
  const CODES = ['7KQ2M', 'XW4TB', '9HRF3', 'C8VNZ', 'P5D1J', 'G6YSE', '2TKMA', 'R4BXQ'];
  // (render() leaves the trees before the last one as they were: only what was drawn since then counts)
  S.safeAsked.set(null); await flush();
  const since = Math.max(...texts.keys());
  const shown = () => [...texts].filter(([id]) => id > since && inTree(id)).map(([, x]) => x);
  const says = (k) => shown().some((x) => String(x).includes(k));
  const click = async (label) => { const n = parents.get([...texts].filter(([id, x]) => id > since && x === label && inTree(id)).pop()?.[0]); if (!n) { check(`press ${label}`, false, JSON.stringify(shown().slice(-20))); return; } for (const e of ['down', 'up']) globalThis.__lordEvent(e, n, 40, 150, 0); await flush(); };
  const key = async (name, chr = '') => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await flush(); };
  const keyOnScreen = () => shown().filter((x) => CODES.includes(x)).join('-');
  // the person writes it down: the group that is asked for is one of the eight
  const writeDown = async () => { await click('XXXXX'); for (const g of CODES) { for (const c of g) await key(c, c); if (shown().includes('✓')) break; for (let i = 0; i < 5; i++) await key('Backspace'); } await click('passwords.recovery.done'); await flush(); };
  const NOTES = ['safes.ways.left', 'safes.err.unsure', 'safes.ways.nothing', 'safes.ways.recoveryLost', 'safes.recovery.left.data', 'safes.recovery.left.old', 'safes.recovery.left.unsure'];
  const notes = () => NOTES.filter((n) => shown().some((x) => x === n || String(x).startsWith(`${n} `))).join();
  const reads = () => asked.filter((a) => a[0] === 'info').length;
  const ways = async () => { S.safeAsked.set(null); win(null); await flush(); win({ kind: 'ways', path: DOC }); await flush(); await flush(); };
  control.set({ touchMs: 0 });
  await S.safes.addWay(DOC, { kind: 'key', label: '', proof: 'password' }, { proofPassword: field(12) });
  const enough = async () => { while ((await S.safes.info(DOC)).ways.filter((w) => w.kind === 'password').length < 3) await S.safes.addWay(DOC, { kind: 'password', label: '', proof: 'password' }, { password: field(12), repeat: field(12), proofPassword: field(12) }); };
  // one change from its button to its answer; what it says, whether the list was read again, and where the person is left
  const change = async (what, set) => {
    await enough(); await ways();
    await click({ remove: 'safes.cfg.remove', recovery: 'safes.cfg.recovery.new', add: 'safes.cfg.addKey' }[what]);
    if (what === 'add') await click('passwords.method.password');
    await type(12);
    if (what === 'recovery') await click('safes.cfg.next');
    const before = reads();
    control.set(set);
    await click({ remove: 'passwords.set.remove', recovery: 'cloud.crypt.create', add: 'safes.cfg.addKey.go' }[what]);
    await flush(); await flush(); await flush();
    const at = shown().includes('safes.recovery.nobody') ? 'key' : shown().includes('safes.ways.proof') ? 'form' : 'list';
    return [notes(), reads() > before ? 'read again' : '', at].join('|');
  };
  const is = (name, got, want) => check(name, got === want, JSON.stringify([got, want, shown().slice(-14), asked.slice(-2)]));
  is('removed, and nothing failed: the list', await change('remove', {}), '||list');
  is('removed, its area not cleared', await change('remove', { left: 'data' }), 'safes.ways.left||list');
  for (const left of ['unsure', 'old', 'x"y', 7]) is(`removed, and an answer that isn't known (${left}): not known`, await change('remove', { left }), 'safes.err.unsure|read again|list');
  is('removing: not known', await change('remove', { fail: 'unsure' }), 'safes.err.unsure|read again|list');
  is('removing failed: nothing changed', await change('remove', { fail: 'failed' }), 'safes.ways.nothing|read again|form');
  is('added, and nothing failed', await change('add', {}), '||list');
  for (const left of ['data', 'unsure', 'x']) is(`added, and an answer that isn't known (${left}): not known`, await change('add', { left }), 'safes.err.unsure|read again|list');
  is('adding: not known', await change('add', { fail: 'unsure' }), 'safes.err.unsure|read again|list');
  is('adding failed: nothing changed', await change('add', { fail: 'failed' }), 'safes.ways.nothing|read again|form');
  for (const [left, says_] of [[null, ''], ['data', 'safes.recovery.left.data'], ['old', 'safes.recovery.left.old'], ['unsure', 'safes.recovery.left.unsure'], ['x"y', 'safes.recovery.left.unsure'], [3, 'safes.recovery.left.unsure']]) {
    is(`a new recovery key, left ${left}`, await change('recovery', { left }), `${says_}|read again|key`);              // (its date is another)
    check('the key is there to be written down', keyOnScreen().length === 47 && says('safes.recovery.why') === (says_ !== 'safes.recovery.left.unsure'), keyOnScreen());
    await writeDown();
    check('and then it goes', S.safeAsked.get() === null, JSON.stringify(S.safeAsked.get()));
  }
  is('a new recovery key: no answer', await change('recovery', { fail: 'unsure' }), 'safes.ways.recoveryLost|read again|list');
  is('a new recovery key failed: nothing changed', await change('recovery', { fail: 'failed' }), 'safes.ways.nothing|read again|form');
  is('the next change starts without the last one\'s notice', await change('remove', {}), '||list');
  // an answer that doesn't say what it must is never a change that went well
  for (const bare of [{}, { ways: [] }, { ways: 'x' }, { ways: [{ id: 'p0', kind: 'x' }] }, { recovery: CODES.join('-') }]) for (const what of ['remove', 'add'])
    is(`${what}, answered ${JSON.stringify(bare)}: not known`, await change(what, { bare }), 'safes.err.unsure|read again|list');
  S.recoveryNoted(CODES.join('-'));
  for (const bare of [{}, { recovery: '' }, { recovery: 7 }, { recovery: 'ABCDE-FGHJK' }, { ways: [{ id: 'p0', kind: 'password' }] }])
    is(`a new recovery key, answered ${JSON.stringify(bare)}: not known`, await change('recovery', { bare }), 'safes.ways.recoveryLost|read again|list');
  // the disk took one of the header's two copies: a notice that stays, once for a safe, whatever was being done
  {
    const about = () => notifications.get().filter((n) => n.title === 'safes.disk.title');
    check('no notice of the disk until now', !about().length);
    for (const what of ['remove', 'add', 'recovery']) {
      is(`${what}, and one copy: it is done`, await change(what, { one: true }), what === 'recovery' ? '|read again|key' : '||list');
      if (what === 'recovery') await writeDown();
      check(`${what}, and one copy: it is told, once`, about().length === 1 && about()[0].sticky && String(about()[0].body).startsWith('safes.disk.body'), JSON.stringify(about()));
    }
    for (const n of about()) dismissNotification(n.id);
    S.safeAsked.set(null); await flush();
    if (S.safesState.get()[DOC]) { await S.safes.close(DOC); await flush(); }
    control.set({ one: true }); await S.safes.open(DOC, { way: 'recovery' }, { recovery: field(47) }); await flush();
    check('opened, and one copy: it is open, and it is told', S.safesState.get()[DOC]?.state === 'open' && about().length === 1, JSON.stringify([S.safesState.get()[DOC], about()]));
    for (const n of about()) dismissNotification(n.id);
    await S.safes.close(DOC); await flush();
    await S.safes.open(DOC, { way: 'recovery' }, { recovery: field(47) }); await flush();
    check('opened well: nothing is told', !about().length);
    await S.safes.close(DOC); await flush();
  }
  // the desktop's style changed: this JavaScript is told of the keys of the one before, with ids it never got (safe/safe.c)
  {
    const told = (id, data, what = 'done') => globalThis.__lordSafe(id, what, JSON.stringify(data));
    const A = { path: DOC, recovery: CODES.join('-'), left: 'old' }, B = { path: `${HOME}/Other.safe`, recovery: [...CODES].reverse().join('-'), mount: '/media/test/Other' };
    const cancels = () => asked.filter((a) => a[0] === 'cancel').map((a) => a[1]).join();
    asked.length = 0;
    S.safeAsked.set(null); await flush();
    told(9001, A); told(9002, B); told(9001, A); await flush();
    check('a key it never asked for is shown', keyOnScreen() === A.recovery && notes() === 'safes.recovery.left.old', JSON.stringify([keyOnScreen(), notes(), S.safeAsked.get()]));
    // the language changes: everything is drawn again, and the key is shown again, not one more time after it
    remount(); await flush();
    check('after a change of language it is still there', keyOnScreen() === A.recovery, keyOnScreen());
    check('and none is noted yet', cancels() === '', cancels());
    await writeDown();
    check('noted: lord-server forgets that one, and the other is shown', cancels() === '9001' && keyOnScreen() === B.recovery && S.safeAsked.get()?.mount === '/media/test/Other', JSON.stringify([cancels(), keyOnScreen(), S.safeAsked.get()]));
    remount(); await flush();
    await writeDown();
    check('each was shown once', cancels() === '9001,9002' && !keyOnScreen() && S.safeAsked.get() === null, JSON.stringify([cancels(), keyOnScreen(), S.safeAsked.get()]));
    // what isn't a key, or whose it is isn't said: nothing to show, and nothing breaks
    for (const x of [{ ...A, recovery: 'no' }, { recovery: A.recovery }, { path: 7, recovery: B.recovery }, {}, null, { ways: [] }]) told(9003, x);
    await flush();
    check('nothing else is shown', S.safeAsked.get() === null && !keyOnScreen(), JSON.stringify(S.safeAsked.get()));
    S.recoveryNoted(A.recovery); S.recoveryNoted(B.recovery);
    const before = notifications.get().length;
    told(9004, { code: 'unsure', path: DOC }, 'error'); told(9005, { code: 'wrong', path: DOC }, 'error'); told(9006, { code: 'unsure' }, 'error'); await flush();
    check('a change of the one before that isn\'t known is told, and only that', notifications.get().length === before + 1 && notifications.get().some((n) => n.title === 'Papers' && n.body === 'safes.err.unsure'), JSON.stringify(notifications.get().slice(-3)));
    told(9007, { ways: [{ id: 'p0', kind: 'password' }], left: 'data', path: DOC }); await flush();
    check('and that its disk failed', notifications.get().some((n) => n.title === 'safes.disk.title'));
    for (const n of notifications.get()) dismissNotification(n.id);
    // an earlier session ended before its key was noted: a notice that stays, once for a safe, until another key is noted
    const said = () => notifications.get().filter((n) => n.title === 'safes.recovery.title');
    for (let i = 0; i < 2; i++) globalThis.__lordSafe(0, 'unnoted', JSON.stringify({ path: DOC }));
    globalThis.__lordSafe(0, 'unnoted', '{}'); await flush();
    check('a key that was never noted is told', said().length === 1 && said()[0].sticky && said()[0].body === 'safes.unnoted.body', JSON.stringify(said()));
    told(9010, { ...A, left: null }); await flush();
    check('it stays while the new one is on screen', keyOnScreen() === A.recovery && said().length === 1);
    await writeDown();
    check('and goes with it', !said().length && S.safeAsked.get() === null, JSON.stringify(said()));
    // a new key takes the place of one that nobody wrote down: that one isn't shown any more, for it opens nothing
    for (const left of [null, 'data', 'old', 'unsure']) {
      const Z = { path: DOC, recovery: B.recovery };
      told(9020, Z); await flush();
      check('the first is on screen', keyOnScreen() === B.recovery);
      control.set({ left });
      const p = S.safes.newRecovery(DOC, { proof: 'password' }, { proofPassword: field(12) }).catch((e) => e);
      await flush(); await p; await flush();
      check(`replaced, left ${left}`, (keyOnScreen() === B.recovery) === ['old', 'unsure'].includes(left) && (S.safeAsked.get() === null) === !['old', 'unsure'].includes(left), JSON.stringify([keyOnScreen(), S.safeAsked.get()]));
      S.recoveryNoted(B.recovery); S.recoveryNoted((await p).recovery);
      S.safeAsked.set(null); await flush();
    }
    control.set({ left: null });
    for (const n of notifications.get()) dismissNotification(n.id);
  }

  // the window goes while the key is being made: it is shown all the same, with what is known of it, after what the desktop is asking
  for (const left of [null, 'old', 'unsure']) for (const busy of [false, true]) {
    S.safeAsked.set(null);
    win({ kind: 'ways', path: DOC }); await flush(); await flush();
    await click('safes.cfg.recovery.new'); await type(12); await click('safes.cfg.next');
    const real = lord.safe.cancel;
    lord.safe.cancel = () => false;                      // it came too late: the disk is being written
    control.set({ left, speed: 1 });
    await click('cloud.crypt.create');
    if (busy) S.askSafe('open', DOC);
    win(null); await flush();
    check('closed meanwhile: nothing yet', !shown().includes('safes.recovery.nobody'));
    await new Promise((r) => setTimeout(r, 500)); await flush();
    if (busy) { check('what the desktop asks stays', S.safeAsked.get()?.kind === 'open', JSON.stringify(S.safeAsked.get())); S.safeAsked.set(null); await flush(); }
    check(`closed while it was made (${left}, ${busy}): the desktop shows it`, keyOnScreen().length === 47 && notes() === (left ? `safes.recovery.left.${left}` : ''), JSON.stringify([notes(), S.safeAsked.get()]));
    // the desktop goes on to something else: it comes back
    S.safeAsked.set({ kind: 'busy', path: DOC }); await flush(); S.safeAsked.set(null); await flush();
    check('and again if something takes its place', keyOnScreen().length === 47, JSON.stringify(S.safeAsked.get()));
    await writeDown();
    check('until it is written down', S.safeAsked.get() === null && !shown().includes('safes.recovery.nobody'), JSON.stringify(S.safeAsked.get()));
    lord.safe.cancel = real; control.set({ speed: 0 });
  }
  // the window goes and then the answer is "not known": it is told
  for (const [what, text] of [['safes.cfg.recovery.new', 'safes.ways.recoveryLost'], ['passwords.set.remove', 'safes.err.unsure']]) {
    await enough(); win({ kind: 'ways', path: DOC }); await flush(); await flush();
    await click(what === 'passwords.set.remove' ? 'safes.cfg.remove' : what); await type(12);
    if (what !== 'passwords.set.remove') await click('safes.cfg.next');
    const real = lord.safe.cancel; lord.safe.cancel = () => false; control.set({ fail: 'unsure', speed: 1 });
    await click(what === 'passwords.set.remove' ? what : 'cloud.crypt.create'); win(null);
    await new Promise((r) => setTimeout(r, 500)); await flush();
    const last = notifications.get().filter((n) => n.body === text);
    check(`closed, and it isn't known (${text}): a notice`, last.length === 1 && last[0].title === 'Papers', JSON.stringify(notifications.get().slice(-2)));
    lord.safe.cancel = real; control.set({ speed: 0 });
  }
  // it was on screen in the window: the same; and written down there, the desktop has nothing to show
  for (const noted of [false, true]) {
    win({ kind: 'ways', path: DOC }); await flush(); await flush();
    await click('safes.cfg.recovery.new'); await type(12); await click('safes.cfg.next'); control.set({ left: 'data' }); await click('cloud.crypt.create'); await flush();
    check('in the window', keyOnScreen().length === 47 && S.safeAsked.get() === null);
    const before = asked.length;
    if (noted) await writeDown(); else win(null);
    await flush();
    // (lord-server forgets the key when it is told so: a window that closes doesn't tell it)
    const forgets = () => asked.slice(before).filter((a) => a[0] === 'cancel').length;
    check(`lord-server ${noted ? 'forgets the key' : 'still has it'}`, forgets() === (noted ? 1 : 0), JSON.stringify(asked.slice(before)));
    check(`closed ${noted ? 'after' : 'before'} it was written down`, noted ? S.safeAsked.get() === null && !keyOnScreen() : keyOnScreen().length === 47 && notes() === 'safes.recovery.left.data', JSON.stringify([keyOnScreen(), S.safeAsked.get()]));
    if (!noted) { await writeDown(); check('and forgets it once it is noted', forgets() === 1, JSON.stringify(asked.slice(before))); }
  }
  // a new safe, closed while it is being made: it is there, and so is its key
  {
    files.delete(`${HOME}/safes.new.defaultName.safe`);
    win({ kind: 'new', dir: HOME }); await flush();
    await click('safes.repeat'); await type(10); await click('passwords.method.password'); await type(10);
    const real = lord.safe.cancel; lord.safe.cancel = () => false; control.set({ speed: 0.3 });
    await click('cloud.crypt.create'); win(null); await new Promise((r) => setTimeout(r, 700)); await flush();
    check('a new safe whose window closed while it was made: its key is shown', keyOnScreen().length === 47 && S.safeAsked.get()?.mount?.startsWith('/media/test/'), JSON.stringify([S.safeAsked.get(), shown().slice(-8)]));
    lord.safe.cancel = real; control.set({ speed: 0 });
    S.safeAsked.set({ mount: '' }); await flush(); await writeDown();
    check('and then nothing is left to show', S.safeAsked.get() === null && !keyOnScreen(), JSON.stringify(S.safeAsked.get()));
  }
}

// its disk fills: a notice that stays while programs wait, and goes when there is room
const notices = () => notifications.get().filter((n) => String(n.title).startsWith('safes.room.')).map((n) => [n.title, !!n.sticky]);
const room = (what) => globalThis.__lordSafe(0, what, JSON.stringify({ path: DOC, left: 1 }));
room('low');
check('almost full', JSON.stringify(notices()) === '[["safes.room.low.title",false]]', JSON.stringify(notices()));
room('waiting');
check('waiting: it takes its place, and stays', JSON.stringify(notices()) === '[["safes.room.wait.title",true]]', JSON.stringify(notices()));
room('goes');
check('and it goes on', JSON.stringify(notices()) === '[["safes.room.goes.title",false]]', JSON.stringify(notices()));
room('broken');
check('its disk has errors: said, and it stays', JSON.stringify(notices()) === '[["safes.room.broken.title",true]]', JSON.stringify(notices()));
room('nolimit');
check('a kernel that can\'t hold back who writes: said as it opens', JSON.stringify(notices()) === '[["safes.room.nolimit.title",true]]', JSON.stringify(notices()));
room('waiting'); room('closed');
check('closed: nothing left on the screen', !notices().length, JSON.stringify(notices()));
// its disk was pulled out: it closes by itself, and that is said by its name, once; with a program in it, that nothing more is saved there
{
  const about = (k) => notifications.get().filter((n) => String(n.title).startsWith(k));
  const by = [{ app: 'Writer', file: 'secret.odt' }];
  const was = about('safes.left.title').length;
  globalThis.__lordSafe(0, 'left', JSON.stringify({ path: DOC, why: 'gone', by }));
  const left = about('safes.left.title');
  check('in use when its disk goes: said, without the file', left.length === was + 1 && left.some((n) => String(n.body).includes('safes.left.gone')) && !JSON.stringify(left).includes('secret.odt'), JSON.stringify(left));
  room('broken'); room('closed');
  check('closed for another reason: not said', !about('safes.gone.title').length);
  room('broken'); globalThis.__lordSafe(0, 'closed', JSON.stringify({ path: DOC, why: 'gone' }));
  const told = about('safes.gone.title');
  check('closed because its disk is gone: said once, and it stays', told.length === 1 && told[0].sticky && told[0].body === 'safes.gone.body' && !notices().length, JSON.stringify(told));
}
// it grows and programs wait: said only when it is long enough to be noticed, once for several waits, and gone a while after the last
{
  const later = (ms) => new Promise((r) => setTimeout(r, ms)), GROWS = '[["safes.room.grows.title",true]]', now = () => JSON.stringify(notices());
  room('growing'); await later(600); room('grown'); await later(1300);
  check('a short wait: nothing is said', now() === '[]', now());
  room('growing'); await later(1700);
  check('a long one: said, and it stays', now() === GROWS, now());
  room('grown'); await later(1000); room('growing'); await later(200); room('grown'); await later(1000);
  check('several waits: one notice', now() === GROWS, now());
  await later(3500);
  check('a while after the last: gone', now() === '[]', now());
  room('growing'); await later(1700); room('closed');
  check('closed meanwhile: gone', now() === '[]', now());
}

// what is looked at inside an archive goes to the archive's own disk when that is a safe, by any link (the scan's F1); and once one has been open, an archive
// that nobody can say is outside isn't taken out by itself
{
  const went = [];
  lord.doc = { ...lord.doc, available: () => true, arcExtract: (file, dest, json, how) => { went.push(how === 'safe' ? `safe:${dest}` : dest); const e = new Error('stop'); e.code = 'stop'; throw e; } };
  const look = async (file) => { went.length = 0; const why = await extractEntry({ arc: { file, inner: 'passport.pdf' } }).then(() => 'ok', (e) => e.message); return [went[0] || null, why]; };
  let blocked = false;
  const sn = lord.safe.seen, was = lord.safe.wasOpen, out = lord.safe.outside, mo = lord.safe.mountOf;
  lord.safe.wasOpen = () => false; lord.safe.mountOf = () => '';
  check('no safe has been open: the cache', (await look(`${HOME}/a.zip`))[0]?.startsWith(`${HOME}/.cache/lordos/archives/`), JSON.stringify(went));
  lord.safe.wasOpen = () => true;
  lord.safe.mountOf = (p) => (p.startsWith('/media/test/Papers/') || p.startsWith(`${HOME}/link/`) ? '/media/test/Papers' : '');
  lord.safe.seen = (a, n) => (blocked ? '' : `/media/test/Papers/.lordos-archives/${n}`);
  lord.safe.outside = (p) => p.startsWith(`${HOME}/`) && !p.startsWith(`${HOME}/link/`);
  check('in a safe: on its own disk', /^safe:[0-9a-f]{1,8}$/.test((await look('/media/test/Papers/docs.zip'))[0]), JSON.stringify(went));
  check('by a link in the home: the same', /^safe:[0-9a-f]{1,8}$/.test((await look(`${HOME}/link/docs.zip`))[0]), JSON.stringify(went));
  blocked = true;
  { const b = await look('/media/test/Papers/docs.zip'); check('in a safe where that folder can\'t be (a link was left there): nowhere else', b[0] === null && b[1] === 'docs.extractFirst', JSON.stringify(b)); }
  check('outside, for sure: the cache', (await look(`${HOME}/a.zip`))[0]?.startsWith(`${HOME}/.cache/lordos/archives/`), JSON.stringify(went));
  const r = await look('/media/test/net/b.zip');
  check('nobody knows: nowhere, and it says what to do', r[0] === null && r[1] === 'docs.extractFirst', JSON.stringify(r));
  // an archive that came from a machine or the network has a mark, which makes LordOS ask before something of it runs: what is taken out of it has it too, or isn't opened
  blocked = false;
  const st0 = lord.fs.stat, marks = new Set(), have = new Set();
  lord.fs.stat = (p) => { if (have.has(p)) return { name: p, dir: false, quarantine: marks.has(p) }; if (/\.(zip|pdf)$/.test(p) && !p.includes('archives')) return { name: p, dir: false, mtime: 1, quarantine: marks.has(p) }; const e = new Error('none'); e.code = 'sys.errno'; if (p.includes('archives')) throw e; return st0(p); };
  let markOk = true, marked = [], from = '';
  const poll = lord.doc.poll;
  let evs = [];
  lord.doc = { ...lord.doc, close: () => {}, pending: () => 0, poll: () => { const l = evs; evs = []; return l; },
    arcMark: (sid) => { if (!marks.has(from)) return true; marked.push(sid); if (markOk) for (const p of have) marks.add(p); return markOk; },
    arcExtract: (file, dest, json, how) => { from = file; went.push(how === 'safe' ? `safe:${dest}` : dest); const base = how === 'safe' ? `/media/test/Papers/.lordos-archives/${dest}` : dest; for (const m of JSON.parse(json).only) have.add(`${base}/${m}`); evs.push({ sid: 5, req: 9, ok: true, type: 'done', data: { files: 1 } }); return { sid: 5, req: 9 }; } };
  const open1 = (file, inner = 'setup.zip') => { went.length = 0; return extractEntry({ arc: { file, inner } }).then((p) => p, (e) => `ERR ${e.message}`); };
  const Z = '/media/test/Papers/got.zip';
  marks.add(Z);
  const one = await open1(Z);
  check('in a safe, from a marked archive: marked', marks.has(one) && marked.length === 1, JSON.stringify([one, marked]));
  const two = await open1(one, 'run.pdf');
  check('and from an archive inside it', marks.has(two), JSON.stringify([two, [...marks]]));
  markOk = false;
  const bad3 = await open1(Z, 'other.zip');
  check('a mark that can\'t be set: not opened', String(bad3).startsWith('ERR'), String(bad3));
  check('nor the next time, though the file is there', String(await open1(Z, 'other.zip')).startsWith('ERR'));
  markOk = true;
  const ok4 = await open1(Z, 'other.zip');
  check('once it can, it is marked and opens', marks.has(ok4), String(ok4));
  const H1 = `${HOME}/down.zip`; marks.add(H1); lord.safe.mountOf = () => '';
  check('outside a safe: marked', marks.has(await open1(H1)));
  markOk = false;
  check('and not opened without it', String(await open1(H1, 'x.pdf')).startsWith('ERR'));
  check('one with no mark opens as always', !String(await open1(`${HOME}/mine.zip`, 'x.pdf')).startsWith('ERR'));
  lord.fs.stat = st0;
  Object.assign(lord.safe, { seen: sn, wasOpen: was, outside: out, mountOf: mo });
}

// ---- a lord-server that doesn't make safes that grow (safe.h SAFE_GROWS): nothing of it is offered, and the rest is as it was ----
{
  const GB = 1024 ** 3, before = lord.fs, labels = () => safeMenu(DOC, false, {}).map((m) => m.label), told = () => notifications.get().filter((n) => n.title.startsWith('safes.smaller.offer'));
  const Sheet = () => h(SafeSheets, { ask: { kind: 'smaller', path: DOC }, onAsk: () => {}, onMade: () => {}, onOpened: () => {}, onClosed: () => {} });
  mount(h('view', { style: {} })); await flush();
  lord.fs = new Proxy(before, { get: (o, k) => (k === 'statAsync' ? (p) => { const req = 7e8 + Math.floor(Math.random() * 1e6); setImmediate(() => globalThis.__lordFsReply(req, { stat: { ...o.stat(p), size: 9 * GB, disk: 4 * GB } })); return req; } : o[k]) });
  for (const on of [false, true]) {
    lord.safe.grows = on;
    for (const n of told()) dismissNotification(n.id);
    settings.set({ safes: { known: [DOC] } }); control.add(DOC, { length: 12 }); control.set({ spare: 5 * GB });
    await S.safes.open(DOC, { way: 'password' }, { password: field(12) }); await S.safes.close(DOC); await flush(); await flush();
    check(`safes that grow ${on ? 'on' : 'off'}: closing one with a lot free offers ${on ? 'a smaller copy' : 'nothing'}`, told().length === (on ? 1 : 0) && S.offered().includes(DOC) === on, JSON.stringify(told()));
    check(`safes that grow ${on ? 'on' : 'off'}: its menu`, JSON.stringify(labels()) === JSON.stringify(['safes.menu.settings']), JSON.stringify(labels()));
    const from = Math.max(0, ...texts.keys());
    mount(h(Sheet)); await flush(); await flush();
    check(`safes that grow ${on ? 'on' : 'off'}: its sheet`, [...texts].some(([id, x]) => id > from && String(x).startsWith('safes.smaller')) === on);
    mount(h('view', { style: {} })); await flush();
  }
  lord.safe.grows = undefined; check('one that doesn\'t say is one that doesn\'t', labels().length === 1 && !S.safesGrow());
  lord.safe.grows = true; control.set({ spare: 0 }); lord.fs = before;
}
// what New Safe says of the size on a disk whose files can't have holes: the whole of it, unless its file is made to grow (safe.h SAFE_GROWS)
{
  const before = lord.fs, was = ask;
  lord.fs = new Proxy(before, { get: (o, k) => (k === 'volumes' ? () => [{ path: HOME, name: 'stick', fs: 'exfat', total: 1e12, free: 9e11 }] : o[k]) });
  for (const on of [false, true]) {
    lord.safe.grows = on;
    ask = null; sheets(); await flush(); ask = { kind: 'new', dir: HOME }; sheets(); await flush();
    const last = shown().filter((x) => /^safes\.new\.(whole|grows)/.test(String(x))).pop();       // (what was drawn before is in there too)
    check(`on exFAT, safes that grow ${on ? 'on' : 'off'}: what its size takes`, String(last).startsWith(on ? 'safes.new.grows' : 'safes.new.whole'), String(last));
  }
  lord.fs = before; ask = null; sheets(); await flush(); ask = was; sheets(); await flush();
}

// in the isolated app: only rows and ask, and nothing of the desktop's natives
lord.appId = 'passwords';
const appSaid = [];
lord.safe = { rows: () => JSON.stringify([{ path: DOC, name: 'Papers', where: '~', state: 'open' }]), ask: (k, p) => { appSaid.push([k, p]); return true; } };
check('in Passwords\' process: listed, not available', S.safesListed() && !S.safesAvailable());
check('its Close crosses as (kind, path)', S.askSafe('close', DOC) === true && JSON.stringify(appSaid) === JSON.stringify([['close', DOC]]));
lord.appId = 'mail';
check('no other app has them', !S.safesListed() && !S.askSafe('new'));
process.exit(0);
