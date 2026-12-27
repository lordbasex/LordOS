// api.js — estado de la app Contraseñas y los pedidos a lord-vault (por @lordos/sdk vaultRequest).
// Lo descifrado vive en lord-vault; acá llega solo lo que se muestra: la lista liviana (sin
// secretos), la entrada abierta (los ocultos sin valor) y un valor cuando el usuario lo pide
// (mostrar, copiar, editar). Ver docs/PASSWORDS.md.
import { createStore, requestPermission, vaultRequest, vaultRequestSecret, onVaultEvent, clipboard, t } from '@lordos/sdk';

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
});

export const req = (op, args, opts) => vaultRequest(op, args, opts);
// A request whose passwords are typed into secret fields (docs/TEXT-INPUT-SECRET.md "Isolated apps"): only in the app's
// own process, where the session builds the request from the fields (lord.vault.requestSecret). Anywhere else the
// forms' password fields are ordinary ones (usePassword(PLAIN)) and send their text with req, as before.
export const secretOk = () => typeof lord !== 'undefined' && !!lord.vault && typeof lord.vault.requestSecret === 'function';
export const PLAIN = { get plain() { return !secretOk(); } };
export const reqSecret = (verb, fields, args, opts) => vaultRequestSecret(verb, fields, args, opts && opts.fds ? { fds: opts.fds } : undefined);

export async function refreshStatus() {
  try {
    const st = await req('status');
    // (hold: a new vault's recovery key hasn't been shown yet, and an event gets here before the answer that has it)
    app.set((s) => ({ ...s, status: st, phase: s.hold ? s.phase : st.main.unlocked ? 'unlocked' : st.main.exists ? 'locked' : st.main.unreadable ? 'locked' : 'none' }));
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
// a security key for lord-vault: the permission, and the device
export async function attachKey() {
  if (!(await requestPermission(APP_ID, 'usb'))) throw Object.assign(new Error(''), { code: 'fido-denied' });
  const a = lord.vault.fidoAttach(APP_ID);
  if (!a.ok) throw Object.assign(new Error(''), { code: a.error });
}

export async function reload() {
  const r = await req('list');
  app.set((s) => ({ ...s, phase: 'unlocked', meta: r.meta || {}, cats: r.cats || [], tags: r.tags || [], entries: r.entries || [] }));
  reloadLogin();
}

export async function reloadLogin() {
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
let wired = false;
export function wireEvents() {
  if (wired) return;
  wired = true;
  onVaultEvent((ev) => {
    if (ev.ev === 'locked' && ev.v === 'main') app.set((s) => ({ ...s, phase: s.phase === 'unlocked' ? 'locked' : s.phase, entries: [], touch: false }));
    else if (ev.ev === 'changed' && ev.v === 'login' && app.get().phase === 'unlocked') reloadLogin();
    else if (ev.ev === 'place') refreshStatus();
    else if (ev.ev === 'outside') refreshStatus().then(() => toast(t('passwords.file.updated')));
    else if (ev.ev === 'touch') app.set((s) => ({ ...s, touch: true }));
    else if (ev.ev === 'crash') app.set((s) => ({ ...s, phase: 'loading' }));
  });
}

// Mensaje legible para un código de error de lord-vault
export function errorText(code) {
  if (code === 'ways-renew') return t('passwords.file.waysStale');
  const file = ['ways-stale', 'read-only', 'waiting', 'changed-now', 'unconfirmed', 'read-back', 'different', 'prove', 'that-key', 'cancelled', 'not-saved', 'changed-outside',
    'no-disk', 'missing', 'readonly', 'full', 'io', 'place-name', 'place-gone', 'place-notfile', 'place-nofolder', 'place-exists', 'place-network', 'place-cloud', 'place-temp',
    'place-outside', 'place-trash', 'place-hidden', 'place-protected', 'place-shared', 'place-others', 'place-readonly', 'place-restricted', 'place-home', 'place-safe', 'join-key', 'join-other'];
  // in LordOS's own folder it is there and can't be read now; where the person keeps it, it is that disk
  if (code === 'io' && (app.get().status?.main?.place?.state || 'none') === 'none') return t('passwords.unlock.unreadable');
  if (file.includes(code)) return t(`passwords.file.err.${code}`);
  const known = ['bad-key', 'locked', 'not-found', 'corrupt', 'truncated', 'not-a-vault', 'unsupported-version', 'no-device', 'keyfile-read',
    'keyfile-short', 'keyfile-write', 'unknown-format', 'bad-password', 'encrypted-export', 'unsupported-cipher', 'unsupported-kdf',
    'too-big', 'no-qr', 'not-an-image', 'last-slot', 'exists', 'busy', 'file', 'fido-timeout', 'fido-pin-required', 'fido-pin-invalid',
    'fido-pin-blocked', 'fido-no-credential', 'fido-no-hmac', 'fido-denied', 'fido-restricted', 'unavailable', 'bad-keyfile', 'new-key'];
  return known.includes(code) ? t(`passwords.err.${code}`) : t('passwords.err.other', { code: String(code || '?') });
}
