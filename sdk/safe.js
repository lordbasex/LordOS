// safe.js — safes: what the desktop asks of lord-server, and what is open now (docs/ENCRYPTED-DISKS.md part A). This file
// is the whole contract of `lord.safe`, which DOES NOT EXIST yet: it needs the exceptions S1 to S5 of that document,
// approved and recorded in AGENTS.md, before anyone writes it. Without it safesAvailable() is false and nothing of safes
// shows anywhere: no menu row, no icon, no text. The rules are safemodel.js's; the sheets safesheets.jsx.
//
// ---- the natives (CALLS below, checked by server/tests/safe_native_test.mjs) ----
//
// `lord.safe` lives in the desktop's own context only: never in an isolated app, never through the broker, and out of a
// community theme's `lord`. path: a .safe file of the person's. json: a string, one JSON object with the members listed
// and no other. fields: { member: handle }, secret fields' handles (docs/TEXT-INPUT-SECRET.md): lord-server reads the
// text from them in C and wipes them whatever it answers. No call takes, and none returns, a password or a PIN: a string
// in a field's place is refused here, before the native (secretsOf). The recovery key is the one secret that is ever
// given back: it is made to be shown, once, by `create` and `newRecovery`.
//
//   list()                        → [{ path, mount, readOnly }]   the open safes of this session, at most 8
//   info(path)                    → id; done: { ways: [{ id, kind: 'password' | 'key' | 'recovery', label, added }],
//                                       size, used, kept (Passwords has its password), closing: { sleep, lock, idle } }
//   create(path, json, fields)    → id; json { size, password, key, keep }; fields password, repeat, pin
//                                       done: { recovery, mount }: made, and open
//   open(path, json, fields)      → id; json { way: 'password' | 'key' | 'recovery' | 'passwords' }; fields password,
//                                       recovery, pin; done: { mount, readOnly }
//   close(path)                   → id; done: {}; error 'busy' carries by: [{ app, file }]. Never forced
//   cancel(id)                    → bool; stops waiting for a security key, or for a password being tried
//   addWay(path, json, fields)    → id; json { kind: 'password' | 'key', label, proof }; fields password, repeat, pin
//                                       and the proof's; done: { ways }
//   removeWay(path, json, fields) → id; json { id, proof }; the proof's fields; done: { ways }
//   newRecovery(path, json, fields) → id; json { proof }; the proof's fields; done: { recovery }: the old one stops working
//   setClosing(path, json)        → bool; json { sleep, lock, idle }: kept by lord-server for this safe, out of
//                                       lord.fs's reach (fsops_protected)
//
// proof: one of the ways that stays ('password', 'key', 'recovery'), with its field proofPassword, proofRecovery or
// proofPin: the volume key of an open safe is only in the kernel, so changing how one opens needs a slot opened again.
//
// id: a number over 0 (0: refused before it began). What happens arrives as globalThis.__lordSafe(id, what, json):
//   'insert'   no security key yet: waiting for one        'touch'   it waits for a finger
//   'work'     touched, or being tried or checked          'done'    json: the answer above
//   'error'    json { code, by }: a code of safemodel.js ERRORS or SILENT
// and, with id 0, what happened by itself:
//   'opened' { path, mount }   'closed' { path, why }   'left' { path, why, by }: it had to close (why: safemodel.js
//   CLOSE_EVENTS) but something is using it, so it stays open
//
// Hands: create, open, close, addWay, removeWay, newRecovery and setClosing are the person's only: they belong on
// hands_native_guard's refused list and refuse again in the native while an agent's input is delivered (docs/HANDS.md).
// This side refuses them too, before asking (mine). list and info say nothing a listing of the folder and of /media doesn't,
// but info reads a header: refused as well.
//
// ---- the Passwords app ----
// Passwords is an isolated app. It lists the safes and asks for New, Open, Close, Ways to open and When it closes; the
// DESKTOP draws the sheet (safesheets.jsx SafePrompt) and does the work, so no password, no recovery key and no security
// key of a safe goes through the app (AGENTS.md S5: "the desktop's own safe prompt … No app gets the device"). Two calls
// cross the broker (APP_CALLS), for the `passwords` system app only, and nothing above does:
//
//   lord.safe.rows()              → a string, the JSON list the desktop last published: [{ path, name, where, state }]
//                                   (where: the folder as shown, "~/Documents"; state: safemodel.js STATES)
//   lord.safe.ask(kind, path)     → bool: the desktop was asked. kind: 'new' (path ''), 'open', 'close', 'show', 'ways' or
//                                   'closing'; path: one of rows(). Person-only: refused while an agent owns the input, and a
//                                   path that isn't in the list is refused by the desktop again (askSafe)
//   globalThis.__lordSafeRows(json)    in the app: the list changed
//
// and on the desktop's side of lord.safe: publish(json) → bool, the list for the app; lord-server hands an app's request on
// as globalThis.__lordSafeAsk(kind, path).
//
// A password kept in Passwords is an item of the category `safe` that only lord-vault makes, inside `create` with keep:
// title the safe's name, sub the file's path, fields password and safe_file. It is Passwords' like any other item after
// that: seen, copied and deleted there. `open` with way 'passwords' has lord-vault read it for itself.
//
// ---- the stand-in ----
// safestandin.js plays lord.safe for the tests, and for a developer's own build: LORD_SAFES_STANDIN=1 npm run build. It
// encrypts nothing. A normal build has __LORD_SAFES_STANDIN__ false and leaves the file out of every bundle
// (server/tests/safe_release_test.mjs), so no setting and no file of a release can turn it on.
import { useEffect } from 'react';
import { createStore, useStore } from './store.js';
import { settings, useSettings } from './settings.js';
import { notify } from './notify.js';
import { t } from './i18n.js';
import { refuseAgentInput } from './handsdeny.js';
import * as fs from './fs.js';
import { safeNext, safeAt, sidebarSafes, isOpenState, safeName, errorCode, SILENT, cleanKnown, knownWith, knownWithout, knownMoved, waysOf, closingOf, leftOpenNotice, usersOf } from './safemodel.js';
import { addKind } from './filekinds.js';
import { userDirs } from './fileparts.jsx';
import { installSafeStandin } from './safestandin.js';

// eslint-disable-next-line no-undef
if (typeof __LORD_SAFES_STANDIN__ !== 'undefined' && __LORD_SAFES_STANDIN__) installSafeStandin();

// name → the members its json may have and the fields it may be given; 'sync' answers at once
const PROOF = ['proofPassword', 'proofRecovery', 'proofPin'];
export const CALLS = Object.freeze({
  list: { sync: true },
  info: { path: true },
  create: { path: true, json: ['size', 'password', 'key', 'keep'], fields: ['password', 'repeat', 'pin'], person: true },
  open: { path: true, json: ['way'], fields: ['password', 'recovery', 'pin'], person: true },
  close: { path: true, person: true },
  cancel: { sync: true },
  addWay: { path: true, json: ['kind', 'label', 'proof'], fields: ['password', 'repeat', 'pin', ...PROOF], person: true },
  removeWay: { path: true, json: ['id', 'proof'], fields: PROOF, person: true },
  newRecovery: { path: true, json: ['proof'], fields: PROOF, person: true },
  setClosing: { path: true, sync: true, json: ['sleep', 'lock', 'idle'], person: true },
  publish: { sync: true },
});
export const APP_CALLS = Object.freeze(['rows', 'ask']);
export const ASKS = Object.freeze(['new', 'open', 'close', 'show', 'ways', 'closing']);

const api = () => {
  if (typeof lord === 'undefined' || typeof lord.appId === 'string') return null;       // an isolated app has none
  const s = lord.safe;
  return s && Object.keys(CALLS).every((k) => typeof s[k] === 'function') ? s : null;
};
export const safesAvailable = () => { try { return !!api(); } catch (e) { return false; } };
if (safesAvailable()) addKind('safe', 'safe');        // Files' Kind column and groups; without safes it is any file

// is the input being handled the person's? An agent's is refused at every level, and the agent is told why
function mine() {
  let agent = false;
  try { agent = typeof lord.hands?.injecting === 'function' && !!lord.hands.injecting(); } catch (e) { agent = true; }
  if (agent) refuseAgentInput('person-only');
  return !agent;
}
export const safeRefusesAgent = () => !mine();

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

const waiting = new Map();                            // id → { step, resolve, reject }
globalThis.__lordSafe = (id, what, json) => {
  let data = {};
  try { data = json ? JSON.parse(json) : {}; } catch (e) { data = {}; }
  if (id > 0) {
    const w = waiting.get(id);
    if (!w) return;
    if (what === 'done') { waiting.delete(id); w.resolve(data); }
    else if (what === 'error') { waiting.delete(id); w.reject(new SafeError(data.code, data.by)); }
    else if (['insert', 'touch', 'work'].includes(what)) w.step(what);
    return;
  }
  if (typeof data.path !== 'string') return;
  if (what === 'opened') move(data.path, { type: 'opened', mount: data.mount });
  else if (what === 'closed') move(data.path, { type: 'closed' });
  else if (what === 'left') tellLeft(data);
};

// A safe that had to close and couldn't. The notice names the program and never the file: it may be read on the lock
// screen, and a file's name is part of what the safe hides.
function tellLeft({ path, why, by }) {
  const kind = leftOpenNotice(why, by);
  if (!kind) return;
  const app = usersOf(by).find((u) => u.app)?.app || t('safes.busy.someApp');
  notify({ app: 'files', title: t('safes.left.title', { name: safeName(path) }), body: [t('safes.left.body', { app }), kind === 'sleep' ? t('safes.left.sleep') : ''].filter(Boolean).join(' ') });
}

// the native's answer as a promise with .cancel(); step(what) as it goes
function ask(name, path, { args, fields, step } = {}) {
  let id = 0;
  const p = new Promise((resolve, reject) => {
    const a = api();
    if (!a) { reject(new SafeError('failed')); return; }
    if (!mine()) { reject(new SafeError('refused')); return; }
    try {
      const c = CALLS[name];
      const list = [path, ...(c.json ? [membersOf(name, args)] : []), ...(c.fields ? [secretsOf(name, fields)] : [])];
      id = Number(a[name](...list)) || 0;
    } catch (e) { reject(e instanceof TypeError ? e : new SafeError('failed')); return; }
    if (!(id > 0)) { reject(new SafeError('failed')); return; }
    waiting.set(id, { resolve, reject, step: (w) => { if (step) step(w); } });
  });
  p.cancel = () => { if (id > 0 && waiting.has(id)) { try { api()?.cancel(id); } catch (e) { /* over */ } } };
  return p;
}
// keep .cancel() on what a then() makes
const chain = (p, ok, bad) => { const q = p.then(ok, bad); q.cancel = p.cancel; return q; };

export const safes = {
  available: safesAvailable,
  // what lord-server says is open (once, when Files starts): the states after that come by themselves
  refresh: () => {
    let list = [];
    try { list = api()?.list() || []; } catch (e) { return; }
    const open = new Map(list.filter((x) => x && typeof x.path === 'string').map((x) => [x.path, x]));
    for (const p of Object.keys(safesState.get())) if (safesState.get()[p].state === 'open' && !open.has(p)) move(p, { type: 'closed' });
    for (const [p, x] of open) if (!safesState.get()[p]) move(p, { type: 'opened', mount: x.mount });
  },
  info: (path) => chain(ask('info', path), (r) => ({ size: Number(r.size) || 0, used: Number(r.used) || 0, kept: !!r.kept, ways: waysOf(r.ways), closing: closingOf(r.closing) })),
  create: (path, args, fields, step) => chain(ask('create', path, { args, fields, step }), (r) => {
    move(path, { type: 'opened', mount: r.mount });
    rememberSafe(path);
    return { recovery: String(r.recovery || ''), mount: String(r.mount || '') };
  }),
  open: (path, args, fields, step) => {
    move(path, { type: 'open' });
    return chain(ask('open', path, { args, fields, step: (w) => { move(path, { type: w === 'work' ? 'work' : 'touch' }); if (step) step(w); } }), (r) => {
      move(path, { type: 'opened', mount: r.mount });
      rememberSafe(path);
      return { mount: String(r.mount || '') };
    }, (e) => { move(path, { type: 'failed', code: e.code }); throw e; });
  },
  close: (path) => {
    move(path, { type: 'close' });
    return chain(ask('close', path), () => { move(path, { type: 'closed' }); }, (e) => {
      move(path, e.code === 'busy' ? { type: 'busy', by: e.by } : { type: 'failed', code: e.code });
      throw e;
    });
  },
  leave: (path) => move(path, { type: 'leave' }),
  mountOf: (path) => { const s = safesState.get()[path]; return isOpenState(s) ? s.mount || '' : ''; },
  // is this folder inside an open safe? (what it holds isn't written down outside it: Recents, a folder's view)
  holds: (dir) => !!safeAt(safesState.get(), dir),
  // the closed row stops saying why the last try failed (its sheet was closed)
  settle: (path) => { if (safesState.get()[path]?.state === 'error') move(path, { type: 'closed' }); },
  addWay: (path, args, fields, step) => chain(ask('addWay', path, { args, fields, step }), (r) => waysOf(r.ways)),
  removeWay: (path, args, fields, step) => chain(ask('removeWay', path, { args, fields, step }), (r) => waysOf(r.ways)),
  newRecovery: (path, args, fields, step) => chain(ask('newRecovery', path, { args, fields, step }), (r) => String(r.recovery || '')),
  setClosing: (path, options) => { if (!mine()) return false; try { return !!api()?.setClosing(path, membersOf('setClosing', closingOf(options))); } catch (e) { return false; } },
};
export const useSafes = () => useStore(safesState);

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
const rowsNow = () => sidebarSafes(knownSafes(), safesState.get(), isFile).map((r) => ({ path: r.path, name: r.name, where: shown(r.path), state: r.state }));

// the app's two calls, in its own process; null anywhere else
const appApi = () => {
  if (typeof lord === 'undefined' || lord.appId !== 'passwords') return null;
  return lord.safe && APP_CALLS.every((k) => typeof lord.safe[k] === 'function') ? lord.safe : null;
};
export const safesListed = () => { try { return !!appApi() || safesAvailable(); } catch (e) { return false; } };
const cleanRows = (json) => { try { return JSON.parse(json).filter((r) => r && typeof r.path === 'string' && typeof r.name === 'string').map((r) => ({ path: r.path, name: r.name, where: String(r.where || ''), state: String(r.state || 'closed') })); } catch (e) { return []; } };
const rowsStore = createStore([]);
const read = () => { const a = appApi(); let next = []; try { next = a ? cleanRows(a.rows()) : safesAvailable() ? rowsNow() : []; } catch (e) { next = []; } if (JSON.stringify(next) !== JSON.stringify(rowsStore.get())) rowsStore.set(next); };
globalThis.__lordSafeRows = (json) => { if (appApi()) rowsStore.set(cleanRows(json)); };
export function useSafeRows() {
  useEffect(() => { read(); }, []);
  return useStore(rowsStore);
}
// the desktop's side: the list follows what opens and closes, and goes to lord-server for the app
let told = '';
function publish() {
  if (!safesAvailable()) return;
  read();
  const json = JSON.stringify(rowsStore.get());
  if (json === told) return;
  told = json;
  try { api().publish(json); } catch (e) { /* the app keeps the list it had */ }
}
let watching = false;
export function startSafes() {                        // startShell, once
  if (watching || !safesAvailable()) return;
  watching = true;
  safes.refresh();
  publish();
  safesState.subscribe(publish);
  let known = settings.get().safes;
  settings.subscribe(() => { if (settings.get().safes !== known) { known = settings.get().safes; publish(); } });
}

// What Passwords asks for: drawn by the desktop (safesheets.jsx SafePrompt). From the app it goes through lord-server and
// comes back here as __lordSafeAsk; where Passwords runs inside the desktop (no isolation), straight here.
export const safeAsked = createStore(null);            // { kind, path | dir }
export function askSafe(kind, path = '') {
  if (!ASKS.includes(kind) || typeof path !== 'string') return false;
  const a = appApi();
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
