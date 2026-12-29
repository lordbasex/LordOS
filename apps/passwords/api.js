// api.js — estado de la app Contraseñas y los pedidos a lord-vault (por @lordos/sdk vaultRequest).
// Lo descifrado vive en lord-vault; acá llega solo lo que se muestra: la lista liviana (sin
// secretos), la entrada abierta (los ocultos sin valor) y un valor cuando el usuario lo pide
// (mostrar, copiar, editar). Ver docs/PASSWORDS.md.
import { createStore, requestPermission, vaultRequest, vaultRequestSecret, onVaultEvent, clipboard, t } from '@lordos/sdk';
import { errorKeyOf } from './errormodel.js';

export const APP_ID = 'passwords';

// true when this UI runs as its own sandboxed process (lord-server --app passwords) with a direct
// channel to lord-vault; false in the shell (in-process fallback). See docs/PASSWORDS.md.
export const appMode = typeof lord !== 'undefined' && !!(lord.vault && lord.vault.appMode);

export const app = createStore({
  phase: 'loading',          // loading | none | locked | unlocked | unavailable
  status: null,              // respuesta de "status"
  meta: {}, cats: [], tags: [], entries: [],
  login: { entries: [], unlocked: false },
  toast: null,
  clip: null,                // the secret just copied: { label, left } (its countdown)
  touch: false,              // la llave FIDO2 espera un toque
  // several vaults (Vaults.jsx, docs/PASSWORDS-VAULTS.md); with one, cur is 0 and nothing of this is seen
  cur: 0,                    // the one this window shows: its number; 0 is the first, the principal
  vaults: [],                // the list: { no, title, color, icon, state, open, used, file, folder, disk… }
  order: [],                 // their numbers as they were ordered when the window opened
  view: null,                // 'choose': the start, one button for each; 'gone': the one a browser asked for isn't in the list
  asked: null,               // { no, browser, at, here, held, busy }: the vault a browser waits for (askedFor)
  offers: [],                // files opened from outside, waiting for the person's answer (offered)
  vsheet: null,              // { kind: 'add' | 'vaults' | 'remove'… }
  want: null,                // the sheet to open when the vault is: 'settings', 'import'
});

// What the window asks is for the vault it shows. An answer that arrives when it shows another one is nobody's any more
const whileHere = (no, p) => new Promise((ok, bad) => p.then((r) => { if (app.get().cur === no) ok(r); }, (e) => { if (app.get().cur === no) bad(e); }));
export const req = (op, args, opts) => { const no = app.get().cur; return whileHere(no, vaultRequest(op, args, { ...opts, vault: no })); };
// …or for a vault by its number, whatever the window shows
export const reqOf = (no, op, args, opts) => vaultRequest(op, args, { ...opts, vault: no });
export const reqSecretOf = (no, verb, fields, args, opts) => vaultRequestSecret(verb, fields, args, { fds: opts?.fds, vault: no });
// A request whose passwords are typed into secret fields (docs/TEXT-INPUT-SECRET.md "Isolated apps"): only in the app's
// own process, where the session builds the request from the fields (lord.vault.requestSecret). Anywhere else the
// forms' password fields are ordinary ones (usePassword(PLAIN)) and send their text with req, as before.
export const secretOk = () => typeof lord !== 'undefined' && !!lord.vault && typeof lord.vault.requestSecret === 'function';
export const PLAIN = { get plain() { return !secretOk(); } };
export const reqSecret = (verb, fields, args, opts) => { const no = app.get().cur; return whileHere(no, reqSecretOf(no, verb, fields, args, opts)); };

export async function refreshStatus() {
  try {
    const st = await req('status');
    // (hold: a new vault's recovery key hasn't been shown yet, and an event gets here before the answer that has it)
    app.set((s) => ({ ...s, status: st, phase: s.hold ? s.phase : st.main.unlocked ? 'unlocked' : st.main.exists ? 'locked' : st.main.unreadable ? 'locked' : 'none' }));
    follow(app.get().cur, st.main);
    if (st.main.unlocked && !app.get().hold) await reload();
    return st;
  } catch (e) {
    app.set((s) => ({ ...s, phase: 'unavailable', error: e.code || e.message }));
    return null;
  }
}

// ---- the vault's file (docs/PASSWORDS-KDBX.md) ----

// Whether the person can choose where the vault goes: only in the app's own process, where lord-server draws the dialog.
export const placesOk = () => appMode && typeof lord.vault.place === 'function' && !!app.get().status?.main?.places;
export const isKdbx = (st = app.get()) => st.status?.main?.format === 'kdbx';
// lord.vault.place, with why a place can't be as an error
export function askPlace(kind, a, b) {
  const r = lord.vault.place(kind, a, b);
  if (r && r.error) throw Object.assign(new Error(r.error), { code: `place-${r.error}` });
  return r;
}
// LordOS's extension in each browser of this computer (BrowserExt.jsx), which lord-server puts and takes away: only in the app's own
// process
export function extRows() {
  const d = appMode && typeof lord.vault.browserExt === 'function' ? lord.vault.browserExt() : null;
  return Array.isArray(d?.rows) ? d.rows : [];
}
export const extSet = (id, on) => lord.vault.browserExt(id, !!on)?.error || '';        // '', or why not
// a security key for lord-vault: the permission, and the device
export async function attachKey(no = app.get().cur) {
  if (!(await requestPermission(APP_ID, 'usb'))) throw Object.assign(new Error(''), { code: 'fido-denied' });
  const a = lord.vault.fidoAttach(no || APP_ID);
  if (!a.ok) throw Object.assign(new Error(''), { code: a.error });
}

// quiet: drawing the window again isn't the person using the vault, so its auto-lock goes on. A browser can bring this window up
// and change an item (docs/PASSWORDS-BROWSER.md), and must never put the lock off by it
export async function reload() {
  const r = await req('list', { quiet: true });
  app.set((s) => ({ ...s, phase: 'unlocked', meta: r.meta || {}, cats: r.cats || [], tags: r.tags || [], entries: r.entries || [] }));
  reloadLogin();
}

export async function reloadLogin() {
  if (app.get().cur) return;                 // the session's own go with the first vault
  try {
    const r = await req('list', { v: 'login' });
    app.set((s) => ({ ...s, login: { entries: r.entries || [], unlocked: true } }));
  } catch (e) { app.set((s) => ({ ...s, login: { entries: [], unlocked: false } })); }
}

// reemplaza/agrega un ítem de la lista con lo que devolvió lord-vault
export function upsertItem(item) {
  if (!item) return;
  app.set((s) => {
    const i = s.entries.findIndex((e) => e.id === item.id);
    const entries = i >= 0 ? s.entries.map((e, k) => (k === i ? item : e)) : [...s.entries, item];
    return { ...s, entries };
  });
}

export function dropItem(id) { app.set((s) => ({ ...s, entries: s.entries.filter((e) => e.id !== id) })); }

let toastTimer = null;
export function toast(text, kind = 'info') {
  if (toastTimer) clearTimeout(toastTimer);
  app.set((s) => ({ ...s, toast: { text, kind } }));
  toastTimer = setTimeout(() => app.set((s) => ({ ...s, toast: null })), kind === 'warn' ? 6000 : 2600);
}

// Copiar un secreto: marcado sensible (no entra al historial del portapapeles ni a los gestores
// de portapapeles de las apps Linux) y se borra solo a los N segundos si sigue siendo el mismo.
let clearTimer = null, clearAt = 0;
export function copySecret(value, label) {
  const secs = Number(app.get().meta?.clip ?? 30) || 30;
  if (appMode) {
    // app process: lord-server marks it sensitive and clears it after `secs` if unchanged
    lord.clipboard.set(value, { secure: true, clearAfter: secs });
  } else {
    clipboard.set(value, { secure: true, origin: APP_ID });
    if (clearTimer) clearTimeout(clearTimer);
    clearAt = Date.now() + secs * 1000;
    clearTimer = setTimeout(() => {
      clearTimer = null;
      try { if (lord.clipboard.get() === value) clipboard.set('', { secure: true, origin: APP_ID }); } catch (e) { /* */ }
    }, secs * 1000);
  }
  watchCopy(label, true, value, secs);
}

export function copyText(value, label) {
  clipboard.set(value, { origin: APP_ID });
  watchCopy(label, false, value, 0);
}

// What became of the copy just made: a secret's countdown (st.clip, with Keep), and a warning when something
// replaced it right away (another app, a machine sharing its clipboard). In app mode lord-server says only
// whether our own copy is still there (lord.clipboard.status), never what the clipboard holds.
const SOON_MS = 3000;
let watch = null;
function copyState(w) {
  if (appMode) return lord.clipboard.status ? lord.clipboard.status(false) : null;
  let cur = null;
  try { cur = lord.clipboard.get(); } catch (e) { return null; }
  if (cur === w.value) return { state: 'mine', left: w.secret && clearTimer ? Math.max(0, Math.ceil((clearAt - Date.now()) / 1000)) : 0 };
  return { state: w.secret && !clearTimer && cur === '' ? 'cleared' : 'replaced', left: 0 };
}
function stopWatch() { if (watch) { clearInterval(watch.timer); watch = null; } app.set((s) => ({ ...s, clip: null })); }
function watchCopy(label, secret, value, secs) {
  if (watch) clearInterval(watch.timer);
  const w = { label, secret, value, t0: Date.now() };
  watch = w;
  if (secret) app.set((s) => ({ ...s, toast: null, clip: { label, left: secs } }));
  else toast(t('passwords.copiedPlain', { what: label }));
  const tick = () => {
    const r = copyState(w);
    if (!r) { if (!secret || Date.now() - w.t0 > SOON_MS) stopWatch(); return; }
    if (r.state === 'mine') {
      if (secret && r.left > 0) { app.set((s) => ({ ...s, clip: { label, left: r.left } })); return; }
      if (!secret && Date.now() - w.t0 < SOON_MS) return;
      stopWatch();
      return;
    }
    stopWatch();
    if (r.state === 'replaced' && Date.now() - w.t0 < SOON_MS) toast(t('passwords.clip.replaced', { what: label }), 'warn');
    else if (r.state === 'cleared') toast(t('passwords.clip.cleared', { what: label }));
  };
  w.timer = setInterval(tick, 500);
  w.value = appMode ? null : value;          // the app process never needs the text again
}

// Keep: the secret stays on the clipboard (no clearing)
export function keepCopy() {
  const w = watch;
  if (!w) return;
  if (appMode) { if (lord.clipboard.status) lord.clipboard.status(true); }
  else if (clearTimer) { clearTimeout(clearTimer); clearTimer = null; }
  stopWatch();
  toast(t('passwords.clip.kept', { what: w.label }));
}

export async function revealField(v, id, k, i = 0) {
  const r = await req('reveal', { v, id, k, i });
  return r.value;
}

export async function setMeta(patch) {
  const meta = { ...app.get().meta, ...patch };
  await req('set-meta', { meta });
  app.set((s) => ({ ...s, meta }));
}

export async function setCats(cats) {
  await req('set-cats', { cats });
  app.set((s) => ({ ...s, cats }));
}

export async function setTags(tags) {
  await req('set-tags', { tags });
  app.set((s) => ({ ...s, tags }));
}

// Eventos de lord-vault: bloqueo (automático, pantalla), cambios desde otro lado, toque de la llave
let wired = false, again = null;
export function wireEvents() {
  if (wired) return;
  wired = true;
  onVaultEvent((ev, no) => {
    if (ev.ev === 'vaults') { const l = ev.list?.vaults || app.get().vaults, cur = app.get().cur; app.set((s) => ({ ...s, vaults: l })); if (l.length < 2 && cur && !app.get().vsheet) start(); return; }
    if (ev.ev === 'links') { app.set((s) => ({ ...s, browsersRev: (s.browsersRev || 0) + 1 })); return; }
    if (no !== app.get().cur) return;
    if (ev.ev === 'crash' && no) { goTo(no, true).catch(() => {}); return; }
    if (ev.ev === 'locked' && ev.v === 'main') app.set((s) => ({ ...s, phase: s.phase === 'unlocked' ? 'locked' : s.phase, entries: [], touch: false }));
    else if (ev.ev === 'changed' && ev.v === 'login' && app.get().phase === 'unlocked') reloadLogin();
    else if (ev.ev === 'changed' && ev.v === 'main' && app.get().phase === 'unlocked') { clearTimeout(again); again = setTimeout(() => reload().catch(() => {}), 300); }      // a browser's (web-save)
    else if (ev.ev === 'browsers') app.set((s) => ({ ...s, browsersRev: (s.browsersRev || 0) + 1 }));
    else if (ev.ev === 'place') refreshStatus();
    else if (ev.ev === 'outside') refreshStatus().then(() => toast(t('passwords.file.updated')));
    else if (ev.ev === 'touch') app.set((s) => ({ ...s, touch: true }));
    else if (ev.ev === 'crash') app.set((s) => ({ ...s, phase: 'loading' }));
  });
}

// ---- several vaults ----

export const vaultsOk = () => appMode && typeof lord.vault.vaults === 'function';
// lord.vault.vaults(…) (server/src/sec/brokervaults.c), with its error as one
export function vaultCall(...a) {
  const r = lord.vault.vaults(...a);
  if (!r || r.error) throw Object.assign(new Error(r?.error || ''), { code: `vaults-${r?.error || 'failed'}` });
  return r;
}
// The browsers linked and the one vault each of them uses (server/src/webpw/webpw.h): lord-server's own list, whichever vault is open.
// It throws when that list can't be read, and unlink and rename when nothing changed
export const links = {
  list: () => { const l = vaultCall('links').links; if (!Array.isArray(l)) throw new Error('links'); return l; },
  unlink: (id) => vaultCall('unlink', id),
  rename: (id, name) => vaultCall('rename', id, name),
  of: (no) => { try { return links.list().filter((b) => !b.end && b.vault === no); } catch (e) { return []; } },
};
export const several = (s = app.get()) => s.vaults.length > 1;
export const vaultOf = (no, s = app.get()) => s.vaults.find((v) => v.no === no);
export const curVault = (s = app.get()) => (several(s) ? vaultOf(s.cur, s) : null);
export function loadVaults(strict) {             // strict: that it couldn't be read is said, not the list of before
  if (!vaultsOk()) return [];
  try { const l = vaultCall('list').vaults || []; app.set((s) => ({ ...s, vaults: l })); return l; } catch (e) { if (strict) throw e; return app.get().vaults; }
}
// An open vault's name, color and icon are the ones in its file, which another computer or program may have changed: the list goes
// after them, unless the person gave this one a name only for here (typed)
function follow(no, main) {
  const v = several() ? vaultOf(no) : null;
  if (!v || v.typed || !main?.unlocked || main.format !== 'kdbx') return;
  const title = (main.title || String(v.file || '').replace(/\.kdbx$/i, '')).trim() || v.title, color = main.color || v.color, icon = main.icon || v.icon;
  if (title === v.title && color === v.color && icon === v.icon) return;
  try { vaultCall('set', no, title, color, icon, false); loadVaults(); } catch (e) { /* the list keeps the one it has */ }
}
// Something asked of an open vault the window may not be showing: its channel is had only while something is asked, the same one for
// all that is (asking for it again would close it on the others)
const using = new Map();
export async function withVault(no, fn) {
  const mine = !!no && (using.has(no) || no !== app.get().cur);
  if (mine) { if (!using.has(no)) vaultCall('open', no); using.set(no, (using.get(no) || 0) + 1); }
  try { return await fn(); } finally {
    const n = mine ? using.get(no) - 1 : 0;
    if (n > 0) using.set(no, n);
    else if (mine) { using.delete(no); if (no !== app.get().cur) { try { vaultCall('left', no); } catch (e) { /* */ } } }
  }
}
// Items from one open vault to another, by the person (server/src/vault/vmove.h). Both do their part at the same time: the first one
// gives them by a pipe between the two lord-vaults, the other saves them and reads its file back, and only what it says it has
// there goes from the first. → { done, left, waits }: left are in both; waits: the other has them, but not in its file yet
// again: the same text in every try of the same sheet, so that a copy that was cut isn't made twice (vmove.c)
// part: a copy without what the other vault's format can't hold, once the person has been told what that is
export async function moveItems(from, to, ids, copy, again, part) {
  return withVault(from, () => withVault(to, async () => {
    const n = vaultCall('pipe', from, to).no;
    const give = reqOf(from, 'move-give', { n, ids, copy }).then(() => null, (e) => e);
    const take = await reqOf(to, 'move-take', { n, copy, again: copy ? again : undefined, part: (copy && part) || undefined }).catch((e) => e);
    const bad = await give;
    if (bad || take instanceof Error) throw bad || take;
    const has = take.items || [];
    if (!take.saved) return { done: 0, left: ids.length, waits: true };
    if (copy) return { done: has.length, left: 0 };
    try {
      const r = await reqOf(from, 'move-drop', { n, items: has.map((x) => ({ id: x.from, sum: x.sum })) });
      return { done: r.gone, left: ids.length - r.gone };
    } catch (e) { return { done: 0, left: ids.length }; }      // it arrived, and it is still here too
  }));
}
const NOTHING = { phase: 'loading', status: null, meta: {}, cats: [], tags: [], entries: [], login: { entries: [], unlocked: false }, touch: false, hold: false, error: null };

// The window shows that vault. The one it showed goes on open, if it was, with its own clock
export async function goTo(no, again) {
  const was = app.get().cur;
  if (no === was && !again) { app.set((s) => ({ ...s, view: null })); return refreshStatus(); }
  if (no) vaultCall('open', no);
  if (was && was !== no) { try { vaultCall('left', was); } catch (e) { /* */ } }
  app.set((s) => ({ ...s, ...NOTHING, cur: no, view: null }));
  return refreshStatus();
}
export async function start() {
  const l = loadVaults(), last = [...l].sort((a, b) => b.used - a.used);
  app.set((s) => ({ ...s, order: last.map((v) => v.no) }));
  if (l.length < 2) { app.set((s) => ({ ...s, cur: 0, view: null })); return refreshStatus(); }
  const open = last.find((v) => v.open);
  if (open) return goTo(open.no);
  app.set((s) => ({ ...s, view: 'choose' }));
  return refreshStatus();
}
export const choose = () => app.set((s) => ({ ...s, view: 'choose', want: null }));
export const ordered = (s = app.get()) => [...s.vaults].sort((a, b) => { const i = (v) => { const k = s.order.indexOf(v.no); return k < 0 ? 99 : k; }; return i(a) - i(b) || a.no - b.no; });
export function lockAll() { try { vaultCall('lock'); } catch (e) { req('lock').catch(() => {}); } if (several()) choose(); }
// A .kdbx opened from outside Passwords (sdk/vaultopen.js): what lord-server says it is. One question at a time; the same file twice is
// one question. A file's name is somebody else's text: bounded, and without what could reorder it
export const shown = (s, n) => [...String(s || '').replace(/[\u0000-\u001f\u007f-\u009f\u00ad\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff\ufff9-\ufffb]/g, '')].slice(0, n).join('');
const heard = new Set();                       // each one is asked about once: the last ones come again with the next
export const offers = (list) => { if (Array.isArray(list)) for (const o of list.slice(-5)) offered(o); };
function offered(o) {
  if (!o || typeof o !== 'object' || !o.nonce || heard.has(String(o.nonce))) return;
  heard.add(String(o.nonce));
  const q = { listed: Number.isInteger(o.listed) ? o.listed : -1, token: o.token || 0, why: o.token ? '' : String(o.why || ''), name: shown(o.name, 120), folder: shown(o.folder, 300), removable: !!o.removable, key: o.nonce };
  app.set((s) => (s.offers.length >= 5 || s.offers.some((x) => x.key === q.key || (x.listed < 0 && x.name === q.name && x.folder === q.folder && x.why === q.why)) ? s : { ...s, offers: [...s.offers, q] }));
}
// A browser waits for its vault to be opened (sdk/webpwprompt.jsx): the window goes to that one, whose number lord-server gives, and to no
// other. Not over something half done: when that is saved or closed (index.jsx), if the browser still waits. And never while the person is
// opening a vault here: what they are typing, a security key's PIN above all, would go to another one. Then the window stays as it is, for
// good, and a line says which vault the browser asks for (AskedBar): going there is their own press
export const forms = new Set();                // the forms that open or make a vault: each says whether it is being used
const formInUse = () => app.get().touch || [...forms].some((used) => used());
export const ASKED_MS = 170000;                       // webpw.c PERSON_S
export function askedFor(a) {
  if (!a || typeof a !== 'object' || !Number.isInteger(a.no) || a.no < 0 || !a.nonce || heard.has(String(a.nonce))) return;
  heard.add(String(a.nonce));
  app.set((s) => ({ ...s, asked: { no: a.no, browser: shown(a.browser, 60), at: Date.now(), here: !!a.here }, view: s.view === 'gone' ? null : s.view }));
}
export function goToAsked(pressed) {
  const { asked: a, cur, view } = app.get();
  if (!a || Date.now() - a.at > ASKED_MS || (a.no === cur && !view && curVault())) { app.set((s) => ({ ...s, asked: null })); return; }
  if (!pressed && (a.here || formInUse())) { app.set((s) => ({ ...s, asked: { ...a, held: true } })); return; }
  let l;
  try { l = loadVaults(true); } catch (e) { app.set((s) => ({ ...s, asked: null })); toast(errorText(e.code), 'warn'); return; }      // not read: it isn't known whether it was taken out
  const there = l.some((v) => v.no === a.no) || (!l.length && a.no === 0);
  app.set((s) => ({ ...s, asked: there ? null : a, view: there ? s.view : 'gone' }));
  if (there) goTo(a.no).catch((e) => toast(errorText(e.code)));
}
export const nextOffer = () => app.set((s) => ({ ...s, offers: s.offers.slice(1) }));
export const vsheet = (kind, arg) => app.set((s) => ({ ...s, vsheet: kind ? { kind, ...arg } : null }));

// Mensaje legible para un código de error de lord-vault
export function errorText(code) {
  // in LordOS's own folder it is there and can't be read now; where the person keeps it, it is that disk
  if (code === 'io' && (app.get().status?.main?.place?.state || 'none') === 'none') return t('passwords.unlock.unreadable');
  const key = errorKeyOf(String(code));
  return key ? t(key) : t('passwords.err.other', { code: String(code || '?') });
}
