// passwordfield.jsx — the password field of a form whose text never exists in JavaScript (docs/TEXT-INPUT-SECRET.md).
// It looks and behaves like a TextInput with `secure`, but what is typed goes to a secret field of lord-server's
// (secretfield.jsx, server/src/secret/secfield.h): this side learns the number of characters, draws that many dots and
// hands the field's HANDLE to the native that needs the password, which reads it in C and wipes it.
//
//   const pass = usePassword();                         one per field of the form ({ plain: true }: always an ordinary one)
//   <PasswordField field={pass} placeholder onSubmit onCancel autoFocus hold style />
//                    hold: the field takes the keys back when lord-server closed it under it (the time limit): the login
//                    screen's, where nothing else can be typed into and a press of the mouse must never be needed
//   pass.native      is it a secret field now? (see "When it is an ordinary field")
//   pass.chars       characters typed (both kinds); pass.filled = chars > 0
//   pass.take()      native: the field's handle for the native that consumes it (0: nothing typed). The native wipes and
//                    closes the field whatever it answers, so this side forgets it: the field is empty afterwards
//   pass.text        NOT native: the text, as a TextInput's value ('' when native: there is none here)
//   pass.clear()     empties it (wiped and closed natively)
//   pass.check(rule) native: a closed rule's answer about what is typed, from lord-server (secretfield.jsx checkSecret:
//                    'hex64'); false when nothing is typed. NOT native: the form runs its own rule on pass.text
//   pass.fill(source) native: a password read from Passwords or the keyring into the field by lord-server → 'ok' | 'locked'
//                    | 'none' | 'bad' (a promise of it when the source says a vault's number); pass.typed: the person typed it (it was not filled)
//   pass.keep(tag, forever, target) native: the text kept in lord-server for the natives of `tag` and for `target` (the
//                    server or favourite it is for), to use more than once: a token for { k: token } (0: nothing
//                    typed, or no target); the field is empty afterwards
//   pass.wifi(security) native: 'ok' | 'short' | 'long' | 'chars' for a Wi-Fi password (lord-server's answer)
//   pass.strength()  native: { score, bits, common } of what is typed (lord-vault's estimate; numbers only), or null
//   samePasswords(a, b)   do two fields hold the same text (a password and its repeat)? Compared by lord-server for
//                    secret fields: only yes or no comes back. Two empty fields are the same.
//
// What a secret field does and does not do, next to a TextInput with `secure`:
//   - typing with dead keys, Compose and AltGr, Backspace (one character), Enter (onSubmit), Escape (empties it, onCancel),
//     Tab and Shift+Tab (the form's order inside FormFields, else the window's next control), the "Caps Lock is on" hint;
//   - paste: Ctrl+V, Shift+Insert and the menu's Paste, done by lord-server from its own copy of what was copied;
//   - the window switcher, the volume keys and every other shortcut work while it has the keys (lord-server passes
//     on the keys that can never type);
//   - no eye: showing the text would need it here. No caret movement, selection, copy, cut, undo or middle-click paste:
//     there is no text on this side to act on. Nothing is typed by an AI agent, a remote-desktop viewer or the
//     on-screen keyboard: only this computer's keyboards reach it.
//
// In an isolated system app (Passwords, Mail) the field is the session's all the same: lord.secret there asks the
// session through the broker (server/src/sec/brokersecret.c), and the natives that use a password are the closed verbs
// of server/src/secret/secuse_app.c (vaultRequestSecret, mailSecret).
//
// When it is an ordinary field: a secret field takes only the keys of this computer's keyboards. Without one, while
// someone is connected to the remote desktop or the screen is shared through the API, or while the on-screen keyboard is
// open, the password could not be typed at all; the field is then a TextInput with `secure`, exactly as before, and the
// form sends the text as before (pass.native is false, pass.text has it). A form reads pass.native when it sends, and
// every field of the desktop is of the same kind at any moment. Which kind is asked again when a password field
// appears, when one is pressed or given the keys, with every blink of the caret of the one that has them (someone may
// connect to the remote desktop meanwhile, #364), and when the on-screen keyboard comes or goes; a change empties
// every password field (what was typed natively can't become text, and the other way round it is wiped).
import { createElement as h, useContext, useEffect, useRef, useState } from 'react';
import { View, Text, onShellKeyboard } from '@lordos/runtime';
import { TextInput, AppWindowContext, fieldFocus } from './components.jsx';
import { useTheme } from './theme.js';
import { createStore, useStore } from './store.js';
import { t as tr } from './i18n.js';
import { windows, wm, activeDesktop } from './windows.js';
import { oskState } from './osk.js';
import { tabOn } from './focus.js';
import { capsHint, capsFits, nativeDots, tabTarget, fieldKind } from './passwordfieldmodel.js';
import { utf8Length } from './utf8.js';
import { addSecret, closeSecret, forgetSecret, focusSecret, sameSecret, checkSecret, secretStrength, pasteSecret, secretCaps, secretUsable, fillSecret, keepSecret, wifiSecret, secretBytes } from './secretfield.jsx';

// ---- which kind every password field is now ----
// lord-server had no field to give (no locked memory, every one taken): the fields are ordinary ones for a while, so a
// password can always be typed (the login screen's above all)
const NO_FIELD_MS = 10 * 60 * 1000;
let noFieldAt = 0;
const kindNow = () => fieldKind({ usable: !(noFieldAt && Date.now() - noFieldAt < NO_FIELD_MS) && secretUsable(), osk: !!oskState.get().visible });
const kind = createStore(kindNow());
// asked again whenever a field mounts, is pressed or is given the keys, and when the on-screen keyboard comes or goes
export function refreshPasswordKind() { const k = kindNow(); if (k !== kind.get()) kind.set(k); return k; }
oskState.subscribe(refreshPasswordKind);

// ---- a field's holder ----
function holder(redraw, plain) {
  const f = {
    handle: 0, chars: 0, text: '', wantKeys: false, listen: null, rekey: null, plain: !!plain,
    filledChars: 0,     // characters lord-server put there from Passwords or the keyring (fill); 0 once the person types
    // typed by the person here (not filled from Passwords or the keyring): what a "Save to Passwords?" is offered for
    get typed() { return f.chars > 0 && !f.filledChars; },
    get native() { return !f.plain && kind.get() === 'secret'; },
    get filled() { return f.chars > 0; },
    // the secret field behind it, opened when first needed (a field nobody touched holds nothing)
    open() {
      if (f.handle || !f.native) return f.handle;
      f.handle = addSecret((what, n) => {
        if (what === 'change') { if (f.chars !== n) { f.chars = n; if (f.filledChars && n !== f.filledChars) f.filledChars = 0; } redraw(); return; }
        if (what === 'cancel' || what === 'closed') { forgetSecret(f.handle); f.handle = 0; f.chars = 0; redraw(); }
        if (f.listen) f.listen(what);
      });
      return f.handle;
    },
    // native: a password read from lord-vault INTO the field by lord-server (secretfield.jsx fillSecret): 'ok', or why not
    fill(source) {
      if (!f.native || !f.open()) return 'bad';
      const handle = f.handle, r = fillSecret(handle, source);
      const told = (word) => { if (word === 'ok' && f.handle === handle) f.filledChars = f.chars; redraw(); return word; };
      return typeof r === 'string' ? told(r) : r.then(told);
    },
    // native: the text kept for the natives of `tag`, to use more than once ({ k: token }); the field is empty afterwards
    keep(tag, forever, target) {
      const handle = f.handle;
      if (handle) forgetSecret(handle);
      f.handle = 0; f.chars = 0; f.filledChars = 0;
      if (f.rekey) f.rekey();
      redraw();
      return handle ? keepSecret(handle, tag, forever, target) : 0;
    },
    wifi(security) { return f.native ? (f.handle && f.chars ? wifiSecret(f.handle, security) : 'short') : 'bad'; },
    take() {
      const handle = f.handle;
      if (handle) forgetSecret(handle);
      f.handle = 0; f.chars = 0; f.filledChars = 0;
      if (f.rekey) f.rekey();           // still the field with the keys: a fresh one takes them
      redraw();
      return handle;
    },
    clear() {
      if (f.handle) closeSecret(f.handle);
      f.handle = 0; f.chars = 0; f.text = ''; f.filledChars = 0;
      if (f.rekey) f.rekey();
      redraw();
    },
    check(rule) { return !!(f.native && f.handle && f.chars && checkSecret(f.handle, rule)); },
    strength() { return f.native && f.handle && f.chars ? secretStrength(f.handle) : null; },
    // how many bytes what is typed is (a limit some passwords have); an ordinary field's is counted here
    bytes() { return f.native ? (f.handle && f.chars ? secretBytes(f.handle) : 0) : utf8Length(f.text); },
    setText(v) { f.text = String(v == null ? '' : v); f.chars = [...f.text].length; redraw(); },
  };
  return f;
}

// plain: always an ordinary field, for a form that has no native to give a handle to where it runs (Passwords and
// Mail outside their isolated process)
export function usePassword({ plain = false } = {}) {
  const [, bump] = useState(0);
  const ref = useRef(null);
  if (!ref.current) ref.current = holder(() => bump((n) => n + 1), plain);
  const k = useStore(kind);
  // the kind changed under it (someone connected to the remote desktop, the keyboard was unplugged): what was typed is
  // wiped, and the field starts empty as the other kind
  const was = useRef(k);
  // closeSecret drops the field's listener, so no 'closed' notice comes back: a secret field that already took the keys
  // for this kind (it mounted first, with autoFocus or the focus it had) is given a fresh field through rekey, or the
  // keys would stay with a closed one (VM test of sf2: the login screen took no key after the on-screen keyboard closed)
  useEffect(() => { if (was.current !== k) { was.current = k; const f = ref.current; if (f.handle) closeSecret(f.handle); f.handle = 0; f.chars = 0; f.text = ''; if (f.rekey) f.rekey(); bump((n) => n + 1); } }, [k]);
  useEffect(() => () => { const f = ref.current; if (f.handle) closeSecret(f.handle); f.handle = 0; }, []);
  return ref.current;
}

export function samePasswords(a, b) {
  if (!a || !b) return false;
  if (!a.chars && !b.chars) return true;
  if (a.chars !== b.chars) return false;
  return a.native ? sameSecret(a.handle, b.handle) : a.text === b.text;
}

// an isolated app's process (lord.secret asks the session through the broker)
const IN_APP = typeof lord !== 'undefined' && typeof lord.appId === 'string';

// ---- the secret kind, drawn ----
let keysOwner = null;        // the token of the field lord-server types into now

function SecretInput({ field, placeholder, onSubmit, onCancel, autoFocus, hold, style, size = 13 }) {
  const t = useTheme();
  const win = useContext(AppWindowContext);
  const order = useContext(fieldFocus.Order);
  const token = useRef({}).current;
  const box = useRef(null);
  const [isFocused, setIsFocused] = useState(false);
  const [blink, setBlink] = useState(true);
  const [menu, setMenu] = useState(null);
  const cb = useRef({});
  const alive = useRef(true);
  cb.current = { onSubmit, onCancel, order, hold };

  // lord-server types into this field from now on; false: it can't (an agent's input came last, no field to be had)
  const giveKeys = () => {
    if (refreshPasswordKind() !== 'secret') { field.wantKeys = true; return false; }   // drawn again as an ordinary field, with the keys
    const handle = field.open();
    if (!handle) {
      // no field to be had: drawn again as an ordinary one, with the keys (an agent's input is refused at focus, below)
      noFieldAt = Date.now();
      field.wantKeys = true;
      refreshPasswordKind();
      return false;
    }
    if (!focusSecret(handle)) return false;
    keysOwner = token;
    return true;
  };
  useEffect(() => {
    field.listen = (what) => {
      if (what === 'submit') { if (cb.current.onSubmit) cb.current.onSubmit(); return; }
      if (what === 'tab' || what === 'backtab') {
        const to = tabTarget(cb.current.order, token, what === 'backtab');
        if (to) fieldFocus.take(to); else tabOn(what === 'backtab');
        return;
      }
      // Escape emptied it and keeps the keys here, as in any field; closed by lord-server (the lock, a stop, a prompt of
      // the system's, the time limit): the keys are no longer this field's
      if (what === 'cancel') { if (fieldFocus.has(token) && !giveKeys()) fieldFocus.drop(token); if (cb.current.onCancel) cb.current.onCancel(); return; }
      if (what === 'closed') {
        const mine = keysOwner === token;
        if (mine) keysOwner = null;
        // hold: a fresh field takes the keys, once lord-server is done closing (it may be closing every one)
        if (mine && cb.current.hold) { setTimeout(() => { if (alive.current && fieldFocus.has(token) && keysOwner !== token && !giveKeys()) fieldFocus.drop(token); }, 0); return; }
        fieldFocus.drop(token);
      }
    };
    // its secret field was consumed or emptied while it has the keys: lord-server types into a fresh one
    field.rekey = () => { if (keysOwner === token) { keysOwner = null; if (fieldFocus.has(token) && !giveKeys()) fieldFocus.drop(token); } };
    const sync = () => {
      const on = fieldFocus.has(token);
      setIsFocused(on);
      if (on) { setBlink(true); if (keysOwner !== token && !giveKeys()) fieldFocus.drop(token); }
      else if (keysOwner === token) {
        keysOwner = null; focusSecret(0);
        // an empty field holds nothing natively once the keys left it (lord-server has a few fields, not one per form)
        if (field.handle && !field.chars) { closeSecret(field.handle); field.handle = 0; }
      }
    };
    // its keys never come as events; a menu's row does (fromMenu), and anything else is nothing. In an isolated app a
    // Ctrl+V or Shift+Insert that does arrive is the compositor's own paste into this window (the clipboard panel): the
    // session adds its copy of the clipboard for that one paste (server/src/sec/brokersecret.c)
    const onKey = (e) => {
      if (!e) return;
      const sent = IN_APP && !e.fromMenu && e.type !== 'keyup' && ((e.ctrl && e.base === 'v') || (e.shift && e.key === 'Insert'));
      if (((e.fromMenu && e.base === 'v') || sent) && field.open()) pasteSecret(field.handle);
    };
    fieldFocus.add(token, onKey, sync, box, order);
    // the keys are its window's: when that window is no longer the one typed into, they go back
    const front = () => { if (fieldFocus.has(token) && win && win.id != null && !wm.hasKeyboard(win.id)) fieldFocus.drop(token); };
    const offWin = windows.subscribe(front);
    const offDesk = activeDesktop.subscribe(front);
    const offLayer = onShellKeyboard(front);
    if (autoFocus) fieldFocus.take(token);
    return () => {
      offWin(); offDesk(); if (typeof offLayer === 'function') offLayer();
      alive.current = false;
      field.listen = null; field.rekey = null;
      if (keysOwner === token) { keysOwner = null; focusSecret(0); }
      // gone with nothing typed: nothing is held natively for it (what was typed stays its form's, to use or to clear)
      if (field.handle && !field.chars) { closeSecret(field.handle); field.handle = 0; }
      fieldFocus.remove(token, sync, order);
    };
  }, []);
  useEffect(() => {
    if (!isFocused) return undefined;
    const id = setInterval(() => {
      setBlink((b) => !b);
      // someone connected to the remote desktop (or took the screen through the API) since it got the keys: theirs never
      // reach a secret field, so it is drawn again as an ordinary one, with the keys (#364). Asked, not told: an
      // isolated app hears nothing of viewers
      if (fieldFocus.has(token) && kindNow() !== 'secret') { field.wantKeys = true; refreshPasswordKind(); }
    }, 530);
    return () => clearInterval(id);
  }, [isFocused]);

  // a press asks again whether a secret field can be typed into (someone connected to the remote desktop since): if
  // not, it is drawn again as an ordinary field, with the keys
  const onDown = () => {
    if (refreshPasswordKind() !== 'secret') { field.wantKeys = true; return; }
    // already this field's: asked again all the same (in an isolated app the session takes the keys back when the
    // window loses the keyboard, and gives them again only to the person's own input)
    if (keysOwner === token && field.handle) focusSecret(field.handle);
    fieldFocus.take(token, true); setBlink(true);
  };
  const onMenu = (ev) => {
    ev.stopPropagation();
    if (IN_APP) return;       // an app is given the clipboard only for a paste the person makes into its window: no row to offer
    try { const [bx, by] = lord.getLayout(box.current.id); setMenu({ x: ev.x - bx, y: ev.y - by }); } catch (e) { /* not laid out yet */ }
  };
  const dots = nativeDots(field.chars);
  const lineH = size + 6;
  const caps = capsHint({ secure: true, focused: isFocused, caps: isFocused && secretCaps() });
  const hintText = caps ? tr('shell.password.capsLock') : '';
  let room = 0, width = 0;
  try { width = lord.getLayout(box.current.id)[2]; } catch (e) { width = 0; }
  const dotsW = dots ? lord.measureText(dots, size, 400) : 0;
  if (caps) room = width - 20 - 16;
  const words = caps && capsFits(room, dotsW, lord.measureText(hintText, 11, 400));
  // more dots than fit: the last ones and the caret stay in sight
  const over = width > 0 && dotsW + 4 > width - 20 - (caps ? 24 : 0);
  return h(View, { ref: box, onMouseDown: onDown, onContextMenu: onMenu, focusable: true, focusRing: false, onFocus: () => fieldFocus.take(token),
    // a password field: the protected fill in every capture, a text field with no value to assistive technology and to
    // an AI agent, which is refused every click and key on it (docs/HANDS.md)
    // secretInput: its keys are lord-server's own, so a panel that types or pastes from JavaScript (emoji, clipboard) can
    // put nothing in it: those copy instead (components.jsx secretFieldFocused)
    secretInput: true,
    protected: true, accessibilityRole: 'textfield', accessibilityLabel: placeholder || undefined, accessibilityState: { secure: true },
    style: [{ height: Math.max(28, size + 15), paddingHorizontal: 10, borderRadius: t.controlRadius, flexDirection: 'row', alignItems: 'center', direction: 'ltr',
      backgroundColor: t.inputBg, border: `1px solid ${isFocused && t.inputFocus !== 'underline' ? t.accent : t.separator}`, overflow: 'hidden' }, style] },
  isFocused && t.inputFocus === 'underline' ? h(View, { style: { position: 'absolute', left: 0, right: 0, bottom: 0, height: 2, backgroundColor: t.accent, pointerEvents: 'none' } }) : null,
  h(View, { style: { flexGrow: 1, flexShrink: 1, flexBasis: 40, minWidth: 0, height: lineH, overflow: 'hidden', flexDirection: 'row', alignItems: 'center', justifyContent: over ? 'flex-end' : 'flex-start' } },
    dots ? h(Text, { style: { fontSize: size, lineHeight: lineH, color: t.text, whiteSpace: 'nowrap', flexShrink: 0 } }, dots)
      : isFocused ? null : h(Text, { style: { fontSize: size, lineHeight: lineH, color: t.textDim, whiteSpace: 'nowrap' } }, placeholder || ''),
    isFocused ? h(View, { style: { width: 1.5, height: size + 3, flexShrink: 0, backgroundColor: blink ? t.accent : 'transparent' } }) : null,
    !dots && isFocused ? h(Text, { style: { fontSize: size, lineHeight: lineH, color: t.textDim, whiteSpace: 'nowrap' } }, placeholder || '') : null),
  caps ? h(View, { style: { flexDirection: 'row', alignItems: 'center', flexShrink: 0, gap: 3, marginLeft: 6, pointerEvents: 'none' } },
    h(Text, { style: { fontSize: size, fontWeight: 700, color: t.textDim } }, '⇪'),
    words ? h(Text, { style: { fontSize: 11, color: t.textDim, whiteSpace: 'nowrap' } }, hintText) : null) : null,
  menu ? h(fieldFocus.Menu, { anchor: box, at: menu, onClose: () => setMenu(null),
    items: [{ label: tr('shell.textMenu.paste'), onClick: () => { fieldFocus.take(token); if (field.open()) pasteSecret(field.handle); } }] }) : null);
}

export function PasswordField({ field, placeholder, onSubmit, onCancel, autoFocus, hold, style, size }) {
  const k = useStore(kind);
  useEffect(() => { refreshPasswordKind(); }, []);
  if (k === 'secret' && !field.plain) return h(SecretInput, { field, placeholder, onSubmit, onCancel, autoFocus, hold, style, size });
  // an ordinary password field, as before (see the top of this file)
  const keys = field.wantKeys;
  field.wantKeys = false;
  return h(TextInput, { secure: true, value: field.text, onChange: field.setText, placeholder, autoFocus: autoFocus || keys, style, size,
    onSubmit: onSubmit ? () => onSubmit() : undefined, onCancel });
}
