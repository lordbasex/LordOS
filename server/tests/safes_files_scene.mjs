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
import { notifications, dismissNotification } from '../../sdk/notify.js';
import { SafeSheets, SafePrompt, safeMenu } from '../../sdk/safesheets.jsx';
import { createSafeStandin } from './safes_scene/standin.js';
import { SafesView } from '../../apps/passwords/Safes.jsx';
import Files from '../../apps/files/index.jsx';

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
const files = new Set([DOC]);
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
  files: { exists: (p) => files.has(p), isSafe: (p) => files.has(p), write: (p) => { files.add(p); written.push(p); }, folder: () => {} } });
control.set({ speed: 0, touchMs: null });
const asked = [];
lord.safe = Object.fromEntries(Object.keys(safe).map((k) => [k, (...a) => { asked.push([k, ...a]); return safe[k](...a); }]));
check('the stand-in has every native of the contract and no other', JSON.stringify(Object.keys(safe).sort()) === JSON.stringify(Object.keys(S.CALLS).sort()));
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
  check('the menu has it only for one that is closed', safeMenu(DOC, false, {}).some((m) => m.label === 'safes.menu.smaller' && m.handsDeny === 'never') && !safeMenu(DOC, true, {}).some((m) => m.label === 'safes.menu.smaller'));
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
mount(h('view', null, h(SafesView, { onOpenItem: () => {} }), h(SafePrompt)));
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
check('its ways', globalThis.__lordSafeAsk('ways', DOC) === true);
await flush(); await flush();
check('the list of ways says nothing of it', !says('safes.ways.oldCopies') && shown().includes('safes.ways.replace'), JSON.stringify(shown().slice(-14)));
await click('safes.ways.replace');
check('a new recovery key: older copies open with the old one', says('safes.ways.recoveryNote') && says('safes.ways.oldCopies'), JSON.stringify(shown().slice(-10)));
await click('files.menu.back');
await click('passwords.set.remove');
check('removing a password or a key: older copies still open with it', says('safes.ways.removeTitle') && says('safes.ways.oldCopies'), JSON.stringify(shown().slice(-10)));
await click('files.menu.back');
await click('files.close');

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

// in the isolated app: only rows and ask, and nothing of the desktop's natives
lord.appId = 'passwords';
const appSaid = [];
lord.safe = { rows: () => JSON.stringify([{ path: DOC, name: 'Papers', where: '~', state: 'open' }]), ask: (k, p) => { appSaid.push([k, p]); return true; } };
check('in Passwords\' process: listed, not available', S.safesListed() && !S.safesAvailable());
check('its Close crosses as (kind, path)', S.askSafe('close', DOC) === true && JSON.stringify(appSaid) === JSON.stringify([['close', DOC]]));
lord.appId = 'mail';
check('no other app has them', !S.safesListed() && !S.askSafe('new'));
process.exit(0);
