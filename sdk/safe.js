// safe.js — safes on the desktop: asking lord-server, what is open now, the known ones and the list Passwords shows
// (docs/ENCRYPTED-DISKS.md part A). The native calls are safenative.js's, the rules safemodel.js's, the sheets
// safesheets.jsx's. Without lord.safe (a lord-server without its root helper or lord-vault) safesAvailable() is false and
// nothing of safes shows.
import { useEffect } from 'react';
import { createStore, useStore } from './store.js';
import { settings, useSettings } from './settings.js';
import { notify, dismissNotification } from './notify.js';
import { t } from './i18n.js';
import { refuseAgentInput } from './handsdeny.js';
import * as fs from './fs.js';
import { formatBytes } from './system.js';
import { spaceOf, spaceFrom, samePlaces, safeNext, safeAt, sidebarSafes, isOpenState, safeName, errorCode, SILENT, cleanKnown, knownWith, knownWithout, knownMoved, waysOf, leftOf, answered, isRecoveryCode, closingOf, leftOpenNotice, roomNotice, usersOf } from './safemodel.js';
import { addKind } from './filekinds.js';
import { userDirs } from './fileparts.jsx';
import { namesSafe } from './insafe.js';
import { under } from './savesmodel.js';
import { CALLS, ASKS, safeApi, safeAppApi, safesAvailable } from './safenative.js';

if (safesAvailable()) addKind('safe', 'safe');        // Files' Kind column and groups; without safes it is any file

// is the input being handled the person's? An agent's is refused at every level, and the agent is told why
function mine() {
  let agent = false;
  try { agent = typeof lord.hands?.injecting === 'function' && !!lord.hands.injecting(); } catch (e) { agent = true; }
  if (agent) refuseAgentInput('person-only');
  return !agent;
}
export const safeRefusesAgent = () => !mine();

export { CALLS, ASKS, safesAvailable };

export class SafeError extends Error {
  constructor(code, by) { super(`safe: ${code}`); this.code = SILENT.includes(code) ? code : errorCode(code); this.by = usersOf(by); }
}

// only handles go to the native: a number over 0 each, only the fields the call has
export function secretsOf(name, fields) {
  const out = {};
  for (const [k, v] of Object.entries(fields || {})) {
    if (!CALLS[name].fields?.includes(k)) throw new TypeError(`safe.${name}: no field ${k}`);
    if (!Number.isInteger(v) || v <= 0) throw new TypeError(`safe.${name}: ${k} is not a secret field's handle`);
    out[k] = v;
  }
  return out;
}
const membersOf = (name, args) => {
  for (const k of Object.keys(args || {})) if (!CALLS[name].json?.includes(k)) throw new TypeError(`safe.${name}: no member ${k}`);
  return JSON.stringify(args || {});
};

// ---- asking, and what is open ----

export const safesState = createStore({});            // path → { state, mount, by, error } (safemodel.js safeNext)
const move = (path, ev) => safesState.set((m) => {
  const next = safeNext(m[path], ev);
  if (next === m[path]) return m;
  const out = { ...m };
  if (next.state === 'closed') delete out[path]; else out[path] = next;
  return out;
});

const waiting = new Map();                            // id → { name, path, step, resolve, reject }
globalThis.__lordSafe = (id, what, json) => {
  let data = {};
  try { data = (json && JSON.parse(json)) || {}; } catch (e) { data = {}; }
  if (id > 0) {
    const w = waiting.get(id);
    if (what === 'done') {
      if (isRecoveryCode(data.recovery) && !unnoted.has(data.recovery) && (w || typeof data.path === 'string')) {
        if (w?.name === 'newRecovery' && ['', 'data'].includes(leftOf('newRecovery', data.left))) replacedKeys(w.path);
        unnoted.set(data.recovery, { id, path: w?.path || data.path });
        if (!w) oweRecovery(data.path, { code: data.recovery, left: leftOf('newRecovery', data.left), mount: String(data.mount || '') });
      }
      if (data.one || (!w && data.left)) tellDisk(w?.path || data.path);
    } else if (what === 'error' && !w && data.code === 'unsure' && typeof data.path === 'string') notify({ app: 'files', title: safeName(data.path), body: t('safes.err.unsure') });
    if (!w) return;
    if (what === 'done') { waiting.delete(id); if (answered(w.name, data)) w.resolve(data); else w.reject(new SafeError('unsure')); }
    else if (what === 'error') { waiting.delete(id); w.reject(new SafeError(data.code, data.by)); }
    else if (['insert', 'touch', 'work'].includes(what)) w.step(what);
    return;
  }
  if (typeof data.path !== 'string') return;
  if (what === 'opened') move(data.path, { type: 'opened', mount: data.mount });
  else if (what === 'closed') { tellRoom(what, data.path); move(data.path, { type: 'closed' }); }
  else if (what === 'left') tellLeft(data);
  else if (what === 'unnoted') tellUnnoted(data.path);
  else tellRoom(what, data.path);
};

// A safe that had to close and couldn't. The notice names the program and never the file: it may be read on the lock
// screen, and a file's name is part of what the safe hides.
function tellLeft({ path, why, by }) {
  const kind = leftOpenNotice(why, by);
  if (!kind) return;
  const app = usersOf(by).find((u) => u.app)?.app || t('safes.busy.someApp');
  notify({ app: 'files', title: t('safes.left.title', { name: safeName(path) }), body: [t('safes.left.body', { app }), kind === 'sleep' ? t('safes.left.sleep') : ''].filter(Boolean).join(' ') });
}

// The disk took only one of the two copies of a safe's header: it is failing, and what is in the safe has to be somewhere else. It stays until
// the person closes it; the next one of the same safe takes its place.
const diskTold = new Map();                           // path → the notification
function tellDisk(path) {
  if (typeof path !== 'string' || !path) return;
  if (diskTold.has(path)) dismissNotification(diskTold.get(path));
  diskTold.set(path, notify({ app: 'files', title: t('safes.disk.title'), body: t('safes.disk.body', { name: safeName(path) }), sticky: true }));
}

// Its recovery key was changed, or was going to be, and the session ended before the person said that the new one is written down: the key they
// have may not open it. It stays until the person closes it, or writes another one down; each start says it again until then.
const unnotedTold = new Map();                        // path → the notification
function tellUnnoted(path) {
  if (unnotedTold.has(path)) dismissNotification(unnotedTold.get(path));
  unnotedTold.set(path, notify({ app: 'files', title: t('safes.recovery.title', { name: safeName(path) }), body: t('safes.unnoted.body'), sticky: true }));
}

// The disk that holds an open safe's file is almost full, or full: programs that write in it wait until there is room. That notice stays
// until it is so no more; the next one takes its place.
const roomTold = new Map();                           // path → the notification
function tellRoom(what, path) {
  const n = roomNotice(what);
  if (!n && what !== 'closed') return;
  if (roomTold.has(path)) { dismissNotification(roomTold.get(path)); roomTold.delete(path); }
  if (n) roomTold.set(path, notify({ app: 'files', title: t(`safes.room.${n.text}.title`, { name: safeName(path) }), body: t(`safes.room.${n.text}.body`, { name: safeName(path) }), sticky: n.stays }));
}

// the native's answer as a promise with .cancel(); step(what) as it goes
function ask(name, path, { args, fields, step } = {}) {
  let id = 0;
  const p = new Promise((resolve, reject) => {
    const a = safeApi();
    if (!a) { reject(new SafeError('failed')); return; }
    if (!mine()) { reject(new SafeError('refused')); return; }
    try {
      const c = CALLS[name];
      const list = [path, ...(c.json ? [membersOf(name, args)] : []), ...(c.fields ? [secretsOf(name, fields)] : [])];
      id = Number(a[name](...list)) || 0;
    } catch (e) { reject(e instanceof TypeError ? e : new SafeError('failed')); return; }
    if (!(id > 0)) { reject(new SafeError('failed')); return; }
    waiting.set(id, { name, path, resolve, reject, step: (w) => { if (step) step(w); } });
  });
  p.cancel = () => { if (id > 0 && waiting.has(id)) { try { safeApi()?.cancel(id); } catch (e) { /* over */ } } };
  return p;
}
// keep .cancel() on what a then() makes
const chain = (p, ok, bad) => { const q = p.then(ok, bad); q.cancel = p.cancel; return q; };

export const safes = {
  available: safesAvailable,
  // what lord-server says is open (once, when Files starts): the states after that come by themselves
  refresh: () => {
    let list = [];
    try { list = safeApi()?.list() || []; } catch (e) { return; }
    const open = new Map(list.filter((x) => x && typeof x.path === 'string').map((x) => [x.path, x]));
    for (const p of Object.keys(safesState.get())) if (safesState.get()[p].state === 'open' && !open.has(p)) move(p, { type: 'closed' });
    for (const [p, x] of open) if (!safesState.get()[p]) move(p, { type: 'opened', mount: x.mount });
  },
  info: (path) => chain(ask('info', path), (r) => ({ size: Number(r.size) || 0, used: Number(r.used) || 0, kept: !!r.kept, ways: waysOf(r.ways), closing: closingOf(r.closing) })),
  create: (path, args, fields, step) => chain(ask('create', path, { args, fields, step }), (r) => {
    move(path, { type: 'opened', mount: r.mount });
    rememberSafe(path);
    return { recovery: String(r.recovery || ''), mount: String(r.mount || '') };
  }, (e) => { if (e.code === 'unsure') safes.refresh(); throw e; }),
  open: (path, args, fields, step) => {
    move(path, { type: 'open' });
    return chain(ask('open', path, { args, fields, step: (w) => { move(path, { type: w === 'work' ? 'work' : 'touch' }); if (step) step(w); } }), (r) => {
      move(path, { type: 'opened', mount: r.mount });
      rememberSafe(path);
      return { mount: String(r.mount || '') };
    }, (e) => { move(path, { type: 'failed', code: e.code }); throw e; });
  },
  close: (path) => {
    const at = safesState.get()[path]?.mount || '';
    move(path, { type: 'close' });
    // what an app is still writing in it goes first (never for an agent: its call is refused at once, as always)
    const first = at && !safeRefusesAgent() && fs.savesPending(under(at)) ? fs.afterSaves(under(at), () => ask('close', path)) : ask('close', path);
    return chain(first, () => { move(path, { type: 'closed' }); }, (e) => {
      move(path, e.code === 'busy' ? { type: 'busy', by: e.by } : { type: 'failed', code: e.code });
      throw e;
    });
  },
  leave: (path) => move(path, { type: 'leave' }),
  mountOf: (path) => { const s = safesState.get()[path]; return isOpenState(s) ? s.mount || '' : ''; },
  // is this folder inside an open safe? (what it holds isn't written down outside it: Recents, a folder's view)
  holds: (dir) => !!safeAt(safesState.get(), dir),
  // the folder of the open safe a path is in, whatever link it was reached by
  mountHolding: (path) => { try { return String(safeApi()?.mountOf(path) || ''); } catch (e) { return ''; } },
  seenIn: (archive, name) => { try { return String(safeApi()?.seen(archive, name) || ''); } catch (e) { return ''; } },
  // does a value have a path that may be inside a safe, open now or before in this session? (insafe.js)
  names: namesSafe,
  // the closed row stops saying why the last try failed (its sheet was closed)
  settle: (path) => { if (safesState.get()[path]?.state === 'error') move(path, { type: 'closed' }); },
  addWay: (path, args, fields, step) => chain(ask('addWay', path, { args, fields, step }), (r) => ({ ways: waysOf(r.ways), left: leftOf('addWay', r.left) })),
  removeWay: (path, args, fields, step) => chain(ask('removeWay', path, { args, fields, step }), (r) => ({ ways: waysOf(r.ways), left: leftOf('removeWay', r.left) })),
  newRecovery: (path, args, fields, step) => chain(ask('newRecovery', path, { args, fields, step }), (r) => ({ recovery: String(r.recovery || ''), left: leftOf('newRecovery', r.left) })),
  setClosing: (path, options) => { if (!mine()) return false; try { return !!safeApi()?.setClosing(path, membersOf('setClosing', closingOf(options))); } catch (e) { return false; } },
};
export const useSafes = () => useStore(safesState);

// ---- how much of each is used (docs/ENCRYPTED-DISKS.md section 9.1): the disk's own numbers, in memory only ----
export const safeSpaces = createStore({});           // path → safemodel.js spaceOf
const asking = new Map();                             // path → when: one that never answers is asked again after a while
const keepSpace = (path, s) => safeSpaces.set((m) => {
  if (samePlaces(m[path] || null, s, formatBytes)) return m;
  const out = { ...m };
  if (s) out[path] = s; else delete out[path];
  return out;
});
// off the interface's thread. A disk that doesn't answer now (a stick that is going, a safe that waits for room) leaves what was known
export function measureSafe(path) {
  if (!safesAvailable() || Date.now() - (asking.get(path) || 0) < 30000) return Promise.resolve();
  const at = Date.now();
  asking.set(path, at);
  const state = safesState.get()[path], mount = isOpenState(state) ? state.mount : '';
  const none = () => null;
  return Promise.all([fs.statAsync(path).catch(none), mount ? fs.freeAsync(mount).catch(none) : null, fs.freeAsync(fs.parent(path)).catch(none)]).then(([st, inside, host]) => {
    if (asking.get(path) !== at) return;                // too late: it was asked again
    asking.delete(path);
    if ((safesState.get()[path]?.mount || '') !== (state?.mount || '')) { measureSafe(path); return; }       // it opened or closed meanwhile
    if (!st || (mount && !inside)) return;
    keepSpace(path, spaceOf({ open: !!mount, size: st.size, disk: st.disk, total: inside?.total, inside: inside?.free, hostFree: host?.free }));
  });
}
const EVERY = 10000;
// path: a safe on screen, looked at when it is shown, when it opens or closes and, open, every ten seconds
export function useSafeSpace(path) {
  const mount = useStore(safesState, (m) => (path && isOpenState(m[path]) ? m[path].mount || '' : ''));
  useEffect(() => {
    if (!path) return undefined;
    measureSafe(path);
    if (!mount) return undefined;
    const id = setInterval(() => measureSafe(path), EVERY);
    return () => clearInterval(id);
  }, [path, mount]);
  return useStore(safeSpaces, (m) => (path && m[path]) || null);
}

// ---- the known ones (settings.json "safes": { known: [paths] }), only paths ----
export const knownSafes = () => cleanKnown(settings.get().safes?.known);
export function useKnownSafes() { const [s] = useSettings(); return cleanKnown(s.safes?.known); }
const setKnown = (known) => { if (JSON.stringify(known) !== JSON.stringify(knownSafes())) settings.set({ safes: { ...(settings.get().safes || {}), known } }); };
export const rememberSafe = (path) => setKnown(knownWith(knownSafes(), path));
export const forgetSafe = (path) => setKnown(knownWithout(knownSafes(), path));
export const forgetSafes = () => setKnown(knownSafes().filter((p) => safesState.get()[p]));
export const safeMoved = (from, to) => { if (safesAvailable()) setKnown(knownMoved(knownSafes(), from, to)); };

// ---- the list, for Passwords ----
const isFile = (p) => { try { return !fs.stat(p).dir; } catch (e) { return false; } };
const shown = (p) => { const h = fs.home(), d = fs.parent(p); return d === h ? '~' : d.startsWith(`${h}/`) ? `~${d.slice(h.length)}` : d; };
const rowsNow = () => sidebarSafes(knownSafes(), safesState.get(), isFile).map((r) => { const s = safeSpaces.get()[r.path]; return { path: r.path, name: r.name, where: shown(r.path), state: r.state, ...(s && s.open === r.open ? { used: s.used, max: s.max, free: s.free } : null) }; });

export const safesListed = () => { try { return !!safeAppApi() || safesAvailable(); } catch (e) { return false; } };
const cleanRows = (json) => { try { return JSON.parse(json).filter((r) => r && typeof r.path === 'string' && typeof r.name === 'string').map((r) => ({ path: r.path, name: r.name, where: String(r.where || ''), state: String(r.state || 'closed'), space: spaceFrom({ open: isOpenState(r), used: r.used, max: r.max, free: r.free }) })); } catch (e) { return []; } };
const rowsStore = createStore([]);
const read = () => { const a = safeAppApi(); let next = []; try { next = a ? cleanRows(a.rows()) : safesAvailable() ? cleanRows(JSON.stringify(rowsNow())) : []; } catch (e) { next = []; } if (JSON.stringify(next) !== JSON.stringify(rowsStore.get())) rowsStore.set(next); };
globalThis.__lordSafeRows = (json) => { if (safeAppApi()) rowsStore.set(cleanRows(json)); };
export function useSafeRows() {
  useEffect(() => { read(); }, []);
  return useStore(rowsStore);
}
// the desktop's side: the list follows what opens and closes, and goes to lord-server for the app
let told = '';
function publish() {
  if (!safesAvailable()) return;
  read();
  const json = JSON.stringify(rowsNow());
  if (json === told) return;
  told = json;
  try { safeApi().publish(json); } catch (e) { /* the app keeps the list it had */ }
}
let watching = false;
export function startSafes() {                        // startShell, once
  if (watching || !safesAvailable()) return;
  watching = true;
  safes.refresh();
  publish();
  safesState.subscribe(publish);
  safeSpaces.subscribe(publish);
  // the numbers Passwords shows: at the start, when a safe opens or closes, and every ten seconds while one is open
  const measureAll = () => { for (const p of new Set([...knownSafes(), ...Object.keys(safesState.get())])) measureSafe(p); };
  let ticking = null;
  const follow = () => {
    measureAll();
    const any = Object.values(safesState.get()).some(isOpenState);
    if (any && !ticking) ticking = setInterval(() => { for (const [p, s] of Object.entries(safesState.get())) if (isOpenState(s)) measureSafe(p); }, EVERY);
    if (!any && ticking) { clearInterval(ticking); ticking = null; }
  };
  safesState.subscribe(follow);
  follow();
  let known = settings.get().safes;
  settings.subscribe(() => { if (settings.get().safes !== known) { known = settings.get().safes; measureAll(); publish(); } });
}

// What Passwords asks for: drawn by the desktop (safesheets.jsx SafePrompt). From the app it goes through lord-server and
// comes back here as __lordSafeAsk; where Passwords runs inside the desktop (no isolation), straight here.
export const safeAsked = createStore(null);            // { kind, path | dir }
// A new recovery key whose window or sheet was closed while it was being made, or before the person wrote it down: the desktop shows it, after
// what it is asking now. It is in no other place, and the old one may have gone
const owed = [];                                      // { path, code, left, mount }
// lord-server keeps it too, because this JavaScript goes with a change of the desktop's style: the next one is told it again, as the answer to
// a request it never made. Until it is noted
const unnoted = new Map();                            // the key → { id: its request, path }
export function recoveryNoted(code) {
  const one = unnoted.get(code);
  unnoted.delete(code);
  if (!one) return;
  if (unnotedTold.has(one.path)) { dismissNotification(unnotedTold.get(one.path)); unnotedTold.delete(one.path); }
  try { safeApi()?.cancel(one.id); } catch (e) { /* it goes with the session */ }
}
// A new recovery key took the place of the ones this safe had: one that waits to be written down no longer opens it
function replacedKeys(path) {
  for (const [code, one] of unnoted) if (one.path === path) unnoted.delete(code);
  for (let i = owed.length; i-- > 0;) if (owed[i].path === path) owed.splice(i, 1);
  const now = safeAsked.get();
  if (now?.kind === 'recovery' && now.path === path) safeAsked.set(null);
}
const showOwed = () => { if (owed.length && !safeAsked.get()) safeAsked.set({ kind: 'recovery', ...owed.shift() }); };
safeAsked.subscribe(showOwed);
export function oweRecovery(path, { code, left = '', mount = '' }) {
  if (!unnoted.has(code)) return;                         // noted, or another one took its place
  // the one the desktop is showing now, which a change of language draws again by itself, or one that waits its turn: once is enough
  if (!code || typeof path !== 'string' || (safeAsked.get()?.kind === 'recovery' && safeAsked.get().code === code) || owed.some((o) => o.code === code)) return;
  owed.push({ path, code, left, mount });
  showOwed();
}
export function askSafe(kind, path = '') {
  if (!ASKS.includes(kind) || typeof path !== 'string') return false;
  const a = safeAppApi();
  if (a) { try { return !!a.ask(kind, path); } catch (e) { return false; } }
  return askDesktop(kind, path);
}
function askDesktop(kind, path) {
  if (!safesAvailable() || !ASKS.includes(kind) || !mine()) return false;
  if (safeAsked.get()) return false;                    // one at a time: the sheet on screen is answered first
  if (kind === 'new') { safeAsked.set({ kind, dir: newDir() }); return true; }
  if (!rowsNow().some((r) => r.path === path)) return false;
  safeAsked.set({ kind, path });
  return true;
}
globalThis.__lordSafeAsk = (kind, path) => askDesktop(String(kind), String(path || ''));
// where a new safe goes at first when no folder is on screen: Documents, else the home folder
function newDir() { try { return userDirs().find((d) => d.label === 'documents')?.path || fs.home(); } catch (e) { return fs.home(); } }
