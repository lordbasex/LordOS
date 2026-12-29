// secretfield.jsx — a password field whose text never exists in JavaScript (docs/TEXT-INPUT-SECRET.md,
// server/src/secret/secfield.h). While it is open lord-server takes this computer's keys itself, into a locked buffer of
// its own; this side only draws. It learns how many characters there are (for the dots) and that Enter or Escape was
// pressed; nothing here, and no native, ever holds or returns what was typed. The text is consumed once, in C, by the
// native the field was opened for, which is given the field's handle.
//
//   openSecret(fn) → handle (> 0) or 0 (refused: an agent's input came last, or no locked memory); fn(what, chars) with
//                    what 'change' | 'submit' | 'cancel' | 'closed'
//   closeSecret(handle)     wipes and closes it (Cancel, unmount)
//   forgetSecret(handle)    the native consumed it: only this side's listener goes
//   <SecretField onHandle onSubmit onCancel onRefused placeholder again />
//                    the field as drawn: dots for the characters. onHandle(handle) each time one is open (0 when none);
//                    onSubmit(handle) on Enter; onCancel() on Escape, or when lord-server closed it (the time limit, the
//                    lock, a stop) unless onClosed() is given for that; onRefused() when none could be opened; `again`
//                    changing opens a fresh one.
//
//
// A form's fields (a current password, a new one and its repeat; sdk/passwordfield.jsx draws them):
//   addSecret(fn) → handle or 0     a field beside the ones open; it takes no key until it is given the keys. fn also
//                                   hears 'tab' and 'backtab'
//   focusSecret(handle) → bool      that field takes this computer's keys from now on; 0: none does
//   sameSecret(a, b) → bool         do two open fields hold the same text? Compared by lord-server; yes or no
//   checkSecret(handle, rule) → bool  a closed rule's answer about what a field holds (server/src/secret/seccheck.h:
//                                   'hex64'), asked of lord-server; never the text, and the field stays as it is
//   secretStrength(handle) → { score, bits, common } | null   lord-vault's estimate of what a field holds: numbers only
//   pasteSecret(handle) → bool      lord-server adds its own copy of what was copied to the field (never through here)
//   secretCaps() → bool             Caps Lock as the last key a field took said
//   secretUsable() → bool           can one be typed into now (a keyboard of this computer, nobody at the remote desktop)?
//
// No selection, copy, cut or drag: there is no text here to act on. Only this computer's keyboards type into it.
import { createElement as h, useEffect, useRef, useState } from 'react';
import { View, Text } from '@lordos/runtime';
import { secretAnswer } from './secretasync.js';
export { secretAnswer };

const listeners = new Map();
globalThis.__lordSecret = (handle, what, chars) => {
  const fn = listeners.get(handle);
  if (fn && typeof what === 'string') fn(what, Number.isFinite(chars) && chars > 0 ? Math.floor(chars) : 0);
};
// keepSavedSecret(owner, where, tag, target) → Promise<{ word: 'ok' | 'locked' | 'none' | 'failed', token }>: a keyring
// item's secret kept in lord-server for the natives of `tag` toward `target` ({ k: token }), read without stalling it.
// null where lord-server has no such native.
export function keepSavedSecret(owner, where, tag, target) {
  const s = api();
  if (!s || typeof s.keepSaved !== 'function') return null;
  let id = 0;
  try { id = Number(s.keepSaved(owner, where.service, where.account || '', tag, String(target || ''))) || 0; } catch (e) { id = 0; }
  return secretAnswer(id);
}
// the desktop's lord.secret, or an isolated system app's (the same natives through the broker, without `open`:
// server/src/ui/js_brokersecret.c)
const api = () => (typeof lord !== 'undefined' && lord.secret && (typeof lord.secret.open === 'function' || typeof lord.secret.add === 'function') ? lord.secret : null);

export function openSecret(fn) {
  const a = api();
  if (!a || typeof a.open !== 'function') return 0;
  let handle = 0;
  try { handle = a.open(); } catch (e) { handle = 0; }
  if (!(handle > 0)) return 0;
  listeners.set(handle, fn);
  return handle;
}
export function closeSecret(handle) {
  listeners.delete(handle);
  const a = api();
  if (a && handle > 0) { try { a.close(handle); } catch (e) { /* gone already */ } }
}
export function forgetSecret(handle) { listeners.delete(handle); }

export function addSecret(fn) {
  const a = api();
  if (!a || typeof a.add !== 'function') return 0;
  let handle = 0;
  try { handle = a.add(); } catch (e) { handle = 0; }
  if (!(handle > 0)) return 0;
  listeners.set(handle, fn);
  return handle;
}
// refused (false) while an AI agent's input came last: taking the keyboard is the person's doing
export function focusSecret(handle) {
  const a = api();
  if (!a || typeof a.focus !== 'function') return false;
  try { return a.focus(handle > 0 ? handle : 0) === true; } catch (e) { return false; }
}
export function sameSecret(a1, a2) {
  const a = api();
  if (!a || typeof a.same !== 'function' || !(a1 > 0) || !(a2 > 0)) return false;
  try { return a.same(a1, a2) === true; } catch (e) { return false; }
}
export function checkSecret(handle, rule) {
  const a = api();
  if (!a || typeof a.check !== 'function' || !(handle > 0)) return false;
  try { return a.check(handle, String(rule)) === true; } catch (e) { return false; }
}
// how strong is what a field holds: { score 0…4, bits, common } from lord-vault's estimate (numbers only), or null
export function secretStrength(handle) {
  const a = api();
  if (!a || typeof a.check !== 'function' || !(handle > 0)) return null;
  try { const r = a.check(handle, 'strength'); return r && typeof r === 'object' && Number.isFinite(r.score) ? { score: r.score, bits: r.bits || 0, common: !!r.common } : null; } catch (e) { return null; }
}
// ---- stage 3: lord-vault into a field, and a password kept for more than one use (server/src/secret/seckeep.h) ----
// fillSecret(handle, source) → 'ok' | 'locked' | 'none' | 'bad': a password read from lord-vault into the field by
//   lord-server (never through here). source: { owner, service, account } (a keyring item) or { entry } (Passwords).
//   { entry, vault, open }: of one of the person's vaults, by its number and the opening it was seen in (sdk/vaultfill.js) → a promise
//   of the word, as lord-server doesn't wait for it; 'watched' (somebody else sees the screen), 'late' (no answer) and 'failed' too
// keepSecret(handle, tag, forever, target) → token (> 0) or 0: the field's text kept for the natives of `tag` and for
//   `target` (the server's address, the favourite's id): a native uses it only toward that target, which it names
//   itself from where the password is going. The field is spent
// dropKept(token)                  wiped and gone
// storeSecret(source, where) → bool: a field's (its handle) or a kept one's ({ k, tag, target }) text written to the keyring;
//   where: { owner, service, account, label }
// saveKept(token, tag, target, entry, vault, open) → a promise of 'ok' | 'locked' | 'watched' | 'bad' | 'failed' | 'late' (no answer: it may
//   be saved): a kept password saved to Passwords as the password of `entry` (sdk/loginmodel.js loginEntry with kept: true). It comes when
//   lord-vault has written it, which on a slow disk is a minute. vault, open: in the one with that number, in that opening
// wifiSecret(handle, security) → 'ok' | 'short' | 'long' | 'chars' | 'bad'
const call = (name, bad, ...args) => { const a = api(); if (!a || typeof a[name] !== 'function') return bad; try { return a[name](...args); } catch (e) { return bad; } };
const later = (r) => (typeof r === 'number' ? secretAnswer(r).then((a) => a.word) : Promise.resolve(String(r)));
export const fillSecret = (handle, source) => {
  if (!(handle > 0)) return 'bad';
  const r = call('fill', 'bad', handle, source);
  return source.vault === undefined ? String(r) : later(r);
};
export const keepSecret = (handle, tag, forever, target) => (handle > 0 && target ? Number(call('keep', 0, handle, tag, !!forever, String(target))) || 0 : 0);
export const dropKept = (token) => { if (token > 0) call('keepDrop', false, token); };
export const storeSecret = (source, where) => call('store', false, source, where) === true;
export const saveKept = (token, tag, target, entry, ...vault) => {
  const r = call('keepSave', 'bad', token, tag, String(target || ''), JSON.stringify(entry), ...vault);
  return typeof r === 'number' ? secretAnswer(r, 120000, 'late').then((a) => a.word) : Promise.resolve(String(r));
};
// secretBytes(handle) → how many bytes the field's text is (0: empty or unknown)
export const secretBytes = (handle) => (handle > 0 ? Number(call('check', 0, handle, 'bytes')) || 0 : 0);
export const wifiSecret = (handle, security) => (handle > 0 ? String(call('check', 'bad', handle, 'wifi', security)) : 'short');
export function pasteSecret(handle) {
  const a = api();
  if (!a || typeof a.paste !== 'function' || !(handle > 0)) return false;
  try { return a.paste(handle) === true; } catch (e) { return false; }
}
export function secretCaps() {
  const a = api();
  try { return !!(a && typeof a.caps === 'function' && a.caps()); } catch (e) { return false; }
}
export function secretUsable() {
  try { const a = api(); return !!(a && typeof a.usable === 'function' && typeof a.add === 'function' && a.usable()); } catch (e) { return false; }
}

// the dots a count draws (at most what fits a field; the count itself is all this side knows)
export const secretDots = (chars) => '•'.repeat(Math.max(0, Math.min(Number.isFinite(chars) ? Math.floor(chars) : 0, 64)));

export function SecretField({ onHandle, onSubmit, onCancel, onClosed, onRefused, placeholder, again = 0, style }) {
  const [chars, setChars] = useState(0);
  const [open, setOpen] = useState(false);
  const cb = useRef({});
  cb.current = { onHandle, onSubmit, onCancel, onClosed, onRefused };
  const cur = useRef(0);
  const start = () => {
    if (cur.current) return;
    const handle = openSecret((what, n) => {
      if (what === 'change') { setChars(n); return; }
      if (what === 'submit') { if (cb.current.onSubmit) cb.current.onSubmit(handle); return; }
      if (what !== 'cancel' && what !== 'closed') return;     // 'tab', 'backtab': a prompt has nowhere to go
      // 'cancel' (Escape) and 'closed' (the time limit, the lock, a stop): lord-server wiped and closed it already
      listeners.delete(handle);
      if (cur.current === handle) { cur.current = 0; setOpen(false); setChars(0); if (cb.current.onHandle) cb.current.onHandle(0); }
      if (what === 'closed' && cb.current.onClosed) cb.current.onClosed();
      else if (cb.current.onCancel) cb.current.onCancel();
    });
    cur.current = handle;
    setOpen(handle > 0);
    setChars(0);
    if (cb.current.onHandle) cb.current.onHandle(handle);
    if (!handle && cb.current.onRefused) cb.current.onRefused();
  };
  useEffect(() => {
    start();
    return () => { const handle = cur.current; cur.current = 0; if (handle) closeSecret(handle); };
  }, [again]);
  // drawn as a password field: protected (black in every capture, nothing in the agent's tree), a text field to assistive
  // technology with no value. A click opens one again when none is open (it was refused, or the limit closed it).
  return h(View, { protected: true, accessibilityRole: 'textfield', accessibilityLabel: placeholder || undefined, accessibilityState: { secure: true },
    onClick: () => { if (!cur.current) start(); },
    style: [{ height: 30, borderRadius: 8, paddingHorizontal: 10, flexDirection: 'row', alignItems: 'center', backgroundColor: 'rgba(255,255,255,0.08)',
      border: `1px solid ${open ? 'rgba(10,132,255,0.9)' : 'rgba(255,255,255,0.2)'}` }, style] },
  chars ? h(Text, { style: { fontSize: 14, color: '#f5f5f7', letterSpacing: 2 } }, secretDots(chars))
    : h(Text, { style: { fontSize: 13, color: 'rgba(235,235,245,0.45)', textAlign: 'start' } }, placeholder || ''),
  open ? h(View, { style: { width: 1, height: 16, marginStart: 2, backgroundColor: '#f5f5f7' } }) : null);
}
