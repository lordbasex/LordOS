// safe.js — safes on the desktop: asking lord-server, what is open now, the known ones and the list Passwords shows
// (docs/ENCRYPTED-DISKS.md part A). The native calls are safenative.js's, the rules safemodel.js's, the sheets
// safesheets.jsx's. Without lord.safe (a lord-server without its root helper or lord-vault) safesAvailable() is false and
// nothing of safes shows.
import { useEffect } from 'react';
import { createStore, useStore } from './store.js';
import { settings, useSettings } from './settings.js';
import { notify, dismissNotification, updateNotification } from './notify.js';
import { t } from './i18n.js';
import { refuseAgentInput } from './handsdeny.js';
import { secretUsable } from './secretfield.jsx';
import { onFileMoved } from './fileops.js';
import { sectionOf } from './safesettingsmodel.js';
import { windows, wm } from './windows.js';
import * as fs from './fs.js';
import { formatBytes } from './system.js';
import { errorKey, GROWING_MS, GROWN_MS, spaceOf, worthOffering, spaceFrom, samePlaces, safeNext, safeAt, sidebarSafes, isOpenState, safeName, errorCode, SILENT, cleanKnown, knownWith, knownWithout, knownMoved, waysOf, leftOf, answered, fitLabel, isRecoveryCode, closingOf, leftOpenNotice, keyOutNext, keyOutNotice, roomNotice, usersOf } from './safemodel.js';
import { addKind } from './filekinds.js';
import { userDirs } from './fileparts.jsx';
import { namesSafe } from './insafe.js';
import { under } from './savesmodel.js';
import { CALLS, ASKS, safeApi, safeAppApi, safesAvailable, safesGrow, safeCan } from './safenative.js';

if (safesAvailable()) addKind('safe', 'safe');        // Files' Kind column and groups; without safes it is any file

// is the input being handled the person's? An agent's is refused at every level, and the agent is told why
function mine() {
  let agent = false;
  try { agent = typeof lord.hands?.injecting === 'function' && !!lord.hands.injecting(); } catch (e) { agent = true; }
  if (agent) refuseAgentInput('person-only');
  return !agent;
}
export const safeRefusesAgent = () => !mine();
// What opens a safe, and when it closes by itself, is changed only at this computer: not while somebody is at the remote desktop or an app shares the
// session, nor without a keyboard of its own. The same answer as a secret field's. Opening, closing and using one aren't in the list
export const CHANGES = Object.freeze(['addWay', 'removeWay', 'newRecovery', 'setClosing', 'begin', 'step', 'finish', 'undo', 'rename', 'tryWay', 'keep', 'forget', 'check', 'keyState', 'keyPin', 'renew', 'keepOpen']);
export const safeChangeable = () => secretUsable();

export { CALLS, ASKS, safesAvailable, safesGrow, safeCan };

export class SafeError extends Error {
  constructor(code, by, tries) { super(`safe: ${code}`); this.tries = Number(tries) || 0; this.code = SILENT.includes(code) ? code : errorCode(code); this.by = usersOf(by); }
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

// a security key came or went (lord-server's word, from the kernel): fn(). → stop
const keyWatchers = new Set();
export const watchKeys = (fn) => { keyWatchers.add(fn); return () => keyWatchers.delete(fn); };

const waiting = new Map();                            // id → { name, path, step, resolve, reject }
globalThis.__lordSafe = (id, what, json) => {
  let data = {};
  try { data = (json && JSON.parse(json)) || {}; } catch (e) { data = {}; }
  if (id > 0) {
    const w = waiting.get(id);
    if (what === 'done') {
      if (isRecoveryCode(data.recovery) && !unnoted.has(data.recovery) && (w || typeof data.path === 'string')) {
        if (w?.name === 'newRecovery' && ['', 'data'].includes(leftOf('newRecovery', data.left))) replacedKeys(w.path);
        unnoted.set(data.recovery, { id, path: (w && w.name !== 'renew' && w.path) || data.path });
        if (!w) oweRecovery(data.path, { code: data.recovery, left: leftOf('newRecovery', data.left), mount: String(data.mount || '') });
      }
      if (data.one || (!w && data.left)) tellDisk(w?.path || data.path);
    } else if (what === 'error' && !w && data.code === 'unsure' && typeof data.path === 'string') notify({ app: 'files', title: safeName(data.path), body: t('safes.err.unsure') });
    if (!w) return;
    if (what === 'done') { waiting.delete(id); if (answered(w.name, data)) w.resolve(data); else w.reject(new SafeError('unsure')); }
    else if (what === 'error') { waiting.delete(id); w.reject(new SafeError(data.code, data.by, data.tries)); }
    else if (['insert', 'touch', 'work', 'progress'].includes(what)) w.step(what, data);
    return;
  }
  if (what === 'keys') { for (const fn of [...keyWatchers]) fn(); return; }
  if (what === 'keyout' || what === 'keyback') { followKey(what, data); return; }
  if (typeof data.path !== 'string') return;
  if (what === 'closed' || what === 'left') followKey(what, { paths: [data.path] });
  if (what === 'opened') move(data.path, { type: 'opened', mount: data.mount });
  else if (what === 'closed') { tellRoom(what, data.path); move(data.path, { type: 'closed' }); endGrowing(data.path); if (data.why === 'gone') tellGone(data.path); }
  else if (what === 'left') tellLeft(data);
  else if (what === 'unnoted') tellUnnoted(data.path);
  else if (what === 'growing' || what === 'grown') tellGrowing(what === 'growing', data.path);
  else tellRoom(what, data.path);
};

// A safe that had to close and couldn't. The notice names the program and never the file: it may be read on the lock
// screen, and a file's name is part of what the safe hides.
function tellLeft({ path, why, by }) {
  const kind = leftOpenNotice(why, by);
  if (!kind) return;
  const app = usersOf(by).find((u) => u.app)?.app || t('safes.busy.someApp');
  notify({ app: 'files', title: t('safes.left.title', { name: safeName(path) }), body: [t('safes.left.body', { app }), kind === 'sleep' ? t('safes.left.sleep') : kind === 'gone' ? t('safes.left.gone') : ''].filter(Boolean).join(' ') });
}

// The security key that opened them was taken out, and they are set to ask: one notice, with the seconds that are left. lord-server counts them and closes, so a desktop that
// ends in the middle changes nothing. Only the person at this computer answers it.
let keyOut = {};                                      // path → until
const asked = { id: 0, timer: null, always: false };
function followKey(what, data) {
  const next = keyOutNext(keyOut, what, data, Date.now());
  if (!Object.keys(next).length && !Object.keys(keyOut).length) return;
  keyOut = next;
  drawKey();
}
function drawKey() {
  const n = keyOutNotice(keyOut, Date.now());
  if (!n) { clearInterval(asked.timer); dismissNotification(asked.id); Object.assign(asked, { id: 0, timer: null, always: false }); return; }
  const many = n.paths.length > 1, x = many ? 'Many' : '', here = safeChangeable(), k = (name, o) => t(`safes.keyout.${name}`, o);
  const card = {
    title: k('title'), progress: n.share,
    body: [many ? k('whichMany', { count: n.paths.length }) : k('which', { name: safeName(n.paths[0]) }), k(`left${x}`, { n: n.left }), here ? '' : k('afar')].filter(Boolean).join('\n'),
    check: here ? { label: k(`always${x}`), on: asked.always, onChange: (on) => { if (mine()) { asked.always = on; drawKey(); } } } : null,
    actions: here ? [{ id: 'stay', label: k(`stay${x}`), run: () => answerKey(true) }, { id: 'close', label: k(`close${x}`), primary: true, run: () => answerKey(false) }] : [],
  };
  if (asked.id) updateNotification(asked.id, card); else asked.id = notify({ app: 'files', ask: true, ...card });
  if (!asked.timer) asked.timer = setInterval(drawKey, 1000);
}
function answerKey(stay) {
  if (!mine()) return;
  if (!safeChangeable()) { drawKey(); return; }
  const failed = (path, code = 'failed') => { if (errorKey(code)) notify({ app: 'files', title: safeName(path), body: t(errorKey(code)) }); };
  const paths = Object.keys(keyOut), always = asked.always, done = [];
  for (const path of paths) {
    const rule = always ? safes.info(path).then((i) => safes.setClosing(path, { ...i.closing, key: stay ? 'stay' : 'close' }), () => false).then((ok) => { if (!ok) failed(path); }) : Promise.resolve();
    if (!stay) rule.then(() => safes.close(path)).catch((e) => { if (e.code === 'busy') tellLeft({ path, why: 'key', by: e.by }); else failed(path, e.code); });
    else if (!safes.keepOpen(path)) { failed(path); continue; }
    done.push(path);
  }
  followKey('answered', { paths: done });
}

// It closed by itself because its disk was pulled out: said, or a file may be thought to be in an open safe. lord-server closes it once, so once
function tellGone(path) {
  notify({ app: 'files', title: t('safes.gone.title', { name: safeName(path) }), body: t('safes.gone.body'), sticky: true });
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

// Its file is being made longer and programs that write in it wait: said only when that takes long enough to be noticed, and until none has waited for a while
// (a large copy to a slow stick waits several times, and that is one thing to tell, not many)
const growing = new Map();                            // path → { note, timer }
function endGrowing(path) { const g = growing.get(path); if (!g) return; clearTimeout(g.timer); if (g.note) dismissNotification(g.note); growing.delete(path); }
function tellGrowing(on, path) {
  const g = growing.get(path) || { note: 0, timer: null };
  clearTimeout(g.timer);
  growing.set(path, g);
  if (!on) g.timer = setTimeout(() => endGrowing(path), g.note ? GROWN_MS : 0);
  else if (!g.note) g.timer = setTimeout(() => { g.note = notify({ app: 'files', title: t('safes.room.grows.title', { name: safeName(path) }), body: t('safes.room.grows.body'), sound: false, sticky: true }); }, GROWING_MS);
}

// Files that came out of a damaged safe and nobody was told about, because the session ended first: said at the next one, with where they are, and that they aren't encrypted
const saidRescued = new Set();                       // paths, once each in a session
export function tellRescued() {
  let list = [];
  try { list = safeApi()?.rescued?.() || []; } catch (e) { return; }
  for (const x of list) {
    if (!x || typeof x.path !== 'string' || saidRescued.has(x.path)) continue;
    saidRescued.add(x.path);
    let id = 0;
    id = notify({ app: 'files', title: t('safes.rescue.found', { name: String(x.name || '') }), body: t('safes.rescue.plain', { folder: x.path }), sticky: true,
      actions: [{ id: 'delete', label: t('safes.rescue.delete'), run: () => { if (mine()) safes.dropRescued(x.path).then(() => dismissNotification(id), (e) => notify({ app: 'files', title: t(errorKey(e.code)) })); } },
        { id: 'show', label: t('safes.rescue.show'), primary: true, run: () => { if (!mine()) return; safes.keepRescued(x.path); wm.open('files', { new: true, args: { path: x.path, nonce: Date.now() } }); } }] });
  }
}

// Closed by the person, and a lot of free space stays in its file: said once for each safe, with how much it is, and a way to give it back. Never again for that one, whatever they do
export const offered = () => cleanKnown(settings.get().safes?.offered);
function offerSmaller(path, spare) {
  if (!spare || !safesGrow() || offered().includes(path)) return;
  fs.statAsync(path).then((st) => {
    if (!worthOffering(spare, st?.size) || offered().includes(path)) return;
    settings.set({ safes: { ...(settings.get().safes || {}), offered: knownWith(offered(), path) } });
    notify({ app: 'files', title: t('safes.smaller.offer', { name: safeName(path), size: formatBytes(spare) }), body: t('safes.smaller.offerWhy'), timeout: 15000,
      actions: [{ id: 'smaller', label: t('safes.menu.smaller'), primary: true, run: () => { if (mine() && !safeAsked.get() && !isOpenState(safesState.get()[path])) safeAsked.set({ kind: 'smaller', path }); } }] });
  }, () => { /* it isn't there any more */ });
}

// the native's answer as a promise with .cancel(); step(what) as it goes
function ask(name, path, { args, fields, step } = {}) {
  let id = 0;
  const p = new Promise((resolve, reject) => {
    const a = safeApi();
    if (!a) { reject(new SafeError('failed')); return; }
    if (!mine()) { reject(new SafeError('refused')); return; }
    if (typeof a[name] !== 'function') { reject(new SafeError('failed')); return; }
    if (CHANGES.includes(name) && !safeChangeable()) { reject(new SafeError('afar')); return; }
    try {
      const c = CALLS[name];
      const list = [...(c.path ? [path] : []), ...(c.json ? [membersOf(name, args)] : []), ...(c.fields ? [secretsOf(name, fields)] : [])];
      id = Number(a[name](...list)) || 0;
    } catch (e) { reject(e instanceof TypeError ? e : new SafeError('failed')); return; }
    if (!(id > 0)) { reject(new SafeError('failed')); return; }
    waiting.set(id, { name, path, resolve, reject, step: (w, data) => { if (step) step(w, data); } });
  });
  // only for a rescue, and only for the button: what had come out goes too. Closing the window, by whoever, is cancel
  p.discard = () => { if (id > 0 && waiting.has(id)) { try { if (mine()) safeApi()?.cancelRescue(id); else safeApi()?.cancel(id); } catch (e) { /* over */ } } };
  p.cancel = () => { if (id > 0 && waiting.has(id)) { try { safeApi()?.cancel(id); } catch (e) { /* over */ } } };
  return p;
}
// keep .cancel() on what a then() makes
const chain = (p, ok, bad) => { const q = p.then(ok, bad); q.cancel = p.cancel; q.discard = p.discard; return q; };

const idsOf = (l) => (Array.isArray(l) ? l.filter((x) => typeof x === 'string' || typeof x === 'number') : []);
const codes = new Map();                              // a change → the recovery key it made
// a change that is over with no answer to give: its key isn't kept any longer. (unsure: after an end or an undo; after a step it can still be undone)
const forgets = (change, ...ends) => (e) => { if (['change-gone', ...ends].includes(e?.code)) codes.delete(change); throw e; };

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
  info: (path) => chain(ask('info', path), (r) => ({ uuid: typeof r.uuid === 'string' ? r.uuid : '', size: Number(r.size) || 0, used: Number(r.used) || 0, kept: !!r.kept, opened: r.opened ?? '', recoveryChecked: Number(r.recoveryChecked) || 0, checked: Number(r.checked) || 0, neededBoth: r.neededBoth === true, ways: waysOf(r.ways), closing: closingOf(r.closing) })),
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
    return chain(first, (r) => { move(path, { type: 'closed' }); offerSmaller(path, Number(r.spare) || 0); }, (e) => {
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
  // ---- one change of how it opens, confirmed once (safesettingsmodel.js guidedSteps) ----
  begin: (path, args, fields, step) => chain(ask('begin', path, { args, fields, step }), (r) => { codes.clear(); return { change: r.change, ways: waysOf(r.ways), goes: idsOf(r.goes), bring: idsOf(r.bring), before: idsOf(r.before), until: Number(r.until) || 0 }; }),
  step: (path, args, fields, step) => chain(ask('step', path, { args, fields, step }), (r) => {
    // the answer to a new recovery key without the key: it may be in the file, and nobody saw it
    if (args.kind === 'recovery' && !isRecoveryCode(r.recovery)) throw new SafeError('unsure');
    if (r.recovery) codes.set(args.change, r.recovery);
    return { ways: waysOf(r.ways), made: idsOf(r.made), bring: idsOf(r.bring), recovery: String(r.recovery || ''), noPin: r.noPin === true, left: leftOf('step', r.left) };
  }, forgets(args.change)),
  finish: (path, args, fields, step) => chain(ask('finish', path, { args, fields, step }), (r) => { codes.delete(args.change); return { ways: waysOf(r.ways), kept: r.kept, left: leftOf('finish', r.left) }; }, forgets(args.change, 'unsure')),
  // → { ways, back }: back, the change had made a new recovery key, which opens nothing now: the one from before is the good one
  undo: (path, change) => chain(ask('undo', path, { args: { change } }), (r) => {
    const code = codes.get(change) || '';
    codes.delete(change);
    if (code) forgetKey(code);
    return { ways: waysOf(r.ways), back: r.recovery === 'before' || (!!code && r.recovery !== 'same'), left: leftOf('undo', r.left) };
  }, forgets(change, 'unsure')),
  rename: (path, id, label) => { if (!mine() || !safeChangeable() || !safeCan('rename')) return false; try { return !!safeApi().rename(path, membersOf('rename', { id, label: fitLabel(label) })); } catch (e) { return false; } },
  tryWay: (path, args, fields, step) => ask('tryWay', path, { args, fields, step }),
  keep: (path, args, fields, step) => ask('keep', path, { args, fields, step }),
  forget: (path) => ask('forget', path),
  check: (path, args, fields, step) => chain(ask('check', path, { args, fields, step }), (r) => ({ ok: r.ok === true, header: r.header === 'one' ? 'one' : 'both' })),
  // what is plugged in, as securitykeymodel.js keyAt reads it. It doesn't wait for a key, touch it or spend a try
  // path: also which ways of that safe are of the key that is plugged in (mine)
  keyState: (path) => ask('keyState', typeof path === 'string' ? path : ''),
  keyPin: (fields, step) => ask('keyPin', '', { fields, step }),
  renew: (path, args, fields, step) => chain(ask('renew', path, { args, fields, step }), (r) => {
    rememberSafe(String(r.path || ''));
    return { path: String(r.path || ''), recovery: String(r.recovery || ''), files: Number(r.files) || 0 };
  }),
  // a smaller copy beside it, compared; this one stays closed and as it is. to: the new file. step(what, data): also 'progress'
  shrink: (path, args, fields, step) => chain(ask('shrink', path, { args, fields, step }), (r) => {
    rememberSafe(String(r.path || ''));
    return { path: String(r.path || ''), size: Number(r.size) || 0, was: Number(r.was) || 0, files: Number(r.files) || 0 };
  }),
  // the files of a damaged one, into the new folder args.to. It stays closed and as it is
  rescue: (path, args, fields, step) => chain(ask('rescue', path, { args, fields, step }), (r) => ({ path: String(r.path || ''), files: Number(r.files) || 0, unread: Number(r.unread) || 0, how: String(r.how || 'all') })),
  // what came out of a damaged one stays, not encrypted, until the person says what to do with it: deleted, or theirs from now on
  dropRescued: (path) => ask('dropRescued', path),
  keepRescued: (path) => { if (mine()) { saidRescued.delete(path); try { safeApi()?.keepRescued(path); } catch (e) { /* it is told again */ } } },
  keepOpen: (path) => { if (!mine() || !safeChangeable() || !safeCan('keepOpen')) return false; try { return !!safeApi().keepOpen(path); } catch (e) { return false; } },
  setClosing: (path, options) => { if (!mine() || !safeChangeable()) return false; try { return !!safeApi()?.setClosing(path, membersOf('setClosing', closingOf(options))); } catch (e) { return false; } },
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
// look: somebody is looking at it, so its header may be read
export function measureSafe(path, look = false) {
  if (!safesAvailable() || Date.now() - (asking.get(path) || 0) < 30000) return Promise.resolve();
  const at = Date.now();
  asking.set(path, at);
  const state = safesState.get()[path], mount = isOpenState(state) ? state.mount : '';
  const none = () => null;
  return Promise.all([fs.statAsync(path).catch(none), mount ? fs.freeAsync(mount).catch(none) : null, fs.freeAsync(fs.parent(path)).catch(none)]).then(async (all) => { if (look && !mount && all[0]) await readMax(path, all[0].size); return all; }).then(([st, inside, host]) => {
    if (asking.get(path) !== at) return;                // too late: it was asked again
    asking.delete(path);
    if ((safesState.get()[path]?.mount || '') !== (state?.mount || '')) { measureSafe(path, look); return; }       // it opened or closed meanwhile
    if (!st || (mount && !inside)) return;
    keepSpace(path, spaceOf({ open: !!mount, size: st.size, disk: st.disk, total: inside?.total, inside: inside?.free, hostFree: host?.free, grows: safeMaxOf({ path, size: st.size }) }));
  });
}
const EVERY = 10000;
// How large each may get is in its header, which lord-vault reads: asked when somebody looks at one (Get Info, Passwords), and kept while its file is that one
const maxes = new Map();                              // path → { size, max }
export const safeMaxOf = (e) => { const m = maxes.get(e?.path); return m && m.size === e.size ? m.max : 0; };
function readMax(path, size) {
  if (!safesAvailable() || (maxes.get(path)?.size === size)) return Promise.resolve();
  let id = 0;
  return new Promise((resolve) => {
    // not the person's own asking, so an agent at work isn't told off for it: refused, it stays unknown
    try { id = Number(safeApi().info(path)) || 0; } catch (e) { id = 0; }
    if (!(id > 0)) { resolve(); return; }
    waiting.set(id, { step: () => {}, reject: () => resolve(), resolve: (r) => { maxes.set(path, { size, max: Number(r.size) || 0 }); resolve(); } });
  });
}
// path: a safe on screen, looked at when it is shown, when it opens or closes and, open, every ten seconds
export function useSafeSpace(path) {
  const mount = useStore(safesState, (m) => (path && isOpenState(m[path]) ? m[path].mount || '' : ''));
  useEffect(() => {
    if (!path) return undefined;
    measureSafe(path, true);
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
// { from, to }: the last one. It stays: who opens later isn't to take it for a move of what is there now, so subscribe and don't read it
export const safeMoves = createStore(null);
export const safeMoved = (from, to) => { if (!safesAvailable()) return; setKnown(knownMoved(knownSafes(), from, to)); if (from !== to) safeMoves.set({ from, to }); };

// ---- its settings (docs/SAFE-SETTINGS.md): a window of its own for each safe, apps/safe-settings ----
export const SETTINGS_APP = 'safe-settings';
const settingsOf = new Map();                         // window id → the safe it shows now: its file may have been renamed since it opened
export const settingsShows = (win, path) => { if (path) settingsOf.set(win, path); else settingsOf.delete(win); };
let opened = 0;
export function openSafeSettings(path, section = 'ways') {
  if (!safesAvailable() || typeof path !== 'string' || !path || !mine()) return false;
  const args = { path, section: sectionOf(section) };
  const at = (windows.get() || []).find((w) => w.app === SETTINGS_APP && settingsOf.get(w.id) === path);
  // (the name of a window isn't the safe's: windows are listed in places that don't hide what a safe is called)
  return !!wm.open(SETTINGS_APP, { instance: at ? at.id.slice(SETTINGS_APP.length + 1) : `s${++opened}`, args });
}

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
  onFileMoved(safeMoved);                             // moved by anybody: a drag, a paste, its settings
  tellRescued();
  publish();
  safesState.subscribe(publish);
  safeSpaces.subscribe(publish);
  // the numbers Passwords shows: at the start, when a safe opens or closes, and every ten seconds while one is open
  const passwords = () => (windows.get() || []).some((w) => w.app === 'passwords');
  const measureAll = () => { const look = passwords(); for (const p of new Set([...knownSafes(), ...Object.keys(safesState.get())])) measureSafe(p, look); };
  let shown_ = passwords();
  windows.subscribe(() => { const now = passwords(); if (now !== shown_) { shown_ = now; if (now) measureAll(); } });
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
// a change that made one was undone: that one opens nothing
function forgetKey(code) {
  unnoted.delete(code);
  for (let i = owed.length; i-- > 0;) if (owed[i].code === code) owed.splice(i, 1);
  if (safeAsked.get()?.kind === 'recovery' && safeAsked.get().code === code) safeAsked.set(null);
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
  if (kind === 'ways' || kind === 'closing') return openSafeSettings(path, kind);
  safeAsked.set({ kind, path });
  return true;
}
globalThis.__lordSafeAsk = (kind, path) => askDesktop(String(kind), String(path || ''));
// where a new safe goes at first when no folder is on screen: Documents, else the home folder
function newDir() { try { return userDirs().find((d) => d.label === 'documents')?.path || fs.home(); } catch (e) { return fs.home(); } }
