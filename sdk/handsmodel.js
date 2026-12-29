// handsmodel.js — Hands' reader, the pure part (sdk/hands.jsx, docs/HANDS.md; tested by server/tests/hands_model_test.mjs).
//
// An AI agent (Claude Code, Alma) reads a window as Claude in Chrome reads a page: LordOS's UI tree as a compact text
// tree, one line per thing a person sees or uses, with a role, a name, its state and its box, and a stable `ref_N` the
// agent can click or set. The tree is the React host tree the runtime keeps (runtime/index.js): every node has its type,
// its props, its children (first/next) and, for a text, its text.
//
//   serializeTree(roots, opts) → { text, count, truncated }
//       roots: [{ node, z }] (a window, or the layers back to front); opts: { box(node) → [x, y, w, h] | null,
//       refs (makeRefs()), filter: 'all' | 'interactive', depth, maxChars, focused(node) → bool }
//   findNodes(roots, query, opts) → { text, count }     the nodes whose role, name or value match the words of query
//   makeRefs() → { refOf(node), nodeOf('ref_N'), prune() }   ref_N stay the same for a node as long as it lives
//
// What never comes out, whatever the tree holds (the same lines as for community themes, docs/HANDS.md "Never"):
//   - a layer of the system band (zIndex 100 and above: permission, keyring, password and polkit prompts, the file
//     chooser of Linux apps, Hands' own banner): the caller never passes them, and serializeTree drops them again;
//   - a node marked handsDeny (Settings → AI → Hands, the theme-trust sheet) and everything inside it; a person-only
//     surface (handsDeny 'person') too, unless it is in the window the person lent to this agent (opts.lent, its id:
//     docs/HANDS.md "Preparing a window"), where it is read as any other;
//   - a control marked final (handsFinal true, or 'auto' inside a person-only surface or the lent window) says {final}:
//     only the person presses it (the gate refuses it in C);
//   - a protected node (a password field, a protected window: props.protected) shows as `protected` with its label and
//     never its value, text or children; a field marked secure has no value either.
// A field's value is one line of at most VALUE_MAX (200) characters, a name NAME_MAX (80), a text TEXT_MAX (160). An
// app's own editor says what it is with accessibilityRole "textarea", a name, its text's beginning as accessibilityValue
// (editorValue) and handsSetValue (its own edit path: undoable, the document marked changed; false when it can't be set);
// handsLines keeps the rows it shows readable as texts under it.
// A role comes from accessibilityRole (the SDK's controls set it; "none": not a control, only what it holds), else from what the node does: a View with a click
// handler or focusable is a button, a Text is text, an Image an image, a Surface a Linux app's window (no tree: use a
// screenshot), a Terminal a terminal.
import { isAndroidWindowId } from './androidsysmodel.js';

export const SYSTEM_Z = 100;

// the window the person lent to an agent now (lord-server's status().grant.window; sdk/hands.jsx keeps it here): the
// shell's own key path (sdk/focus.js) lets that agent's keys into its person-only surfaces, never into a final control
let lentNow = null;
// key: the person-only surfaces the person lent with it (lord-server's G.key: their handsSurface, sorted, one space between)
let lentKeyNow = null;
export const setLentWindow = (id, key) => {
  lentNow = typeof id === 'string' && id ? id : null;
  lentKeyNow = lentNow && typeof key === 'string' && key ? key : null;
};
export const lentWindow = () => lentNow;
export const lentKey = () => lentKeyNow;
export const ROLES = new Set([
  'window', 'button', 'link', 'textfield', 'textarea', 'searchfield', 'checkbox', 'switch', 'radio', 'radiogroup', 'tab',
  'tablist', 'menubar', 'menu', 'menuitem', 'list', 'row', 'listitem', 'combobox', 'option', 'slider', 'spinbutton', 'dialog',
  'toolbar', 'heading', 'image', 'text', 'group', 'progressbar', 'terminal', 'app', 'media', 'table', 'cell', 'columnheader',
  'clickable', 'protected',
]);
export const INTERACTIVE = new Set([
  'button', 'link', 'textfield', 'textarea', 'searchfield', 'checkbox', 'switch', 'radio', 'tab', 'menuitem', 'row', 'listitem',
  'combobox', 'option', 'slider', 'spinbutton', 'clickable', 'terminal', 'app',
]);
const VALUE_ROLES = new Set(['textfield', 'textarea', 'searchfield', 'combobox', 'slider', 'spinbutton', 'progressbar']);
export const LEAF_ROLES = new Set(['textfield', 'textarea', 'searchfield', 'checkbox', 'switch', 'radio', 'slider', 'spinbutton',
  'combobox', 'image', 'text', 'progressbar', 'terminal', 'app', 'media', 'protected', 'button', 'menuitem', 'tab', 'link', 'option']);
const NAME_MAX = 80, VALUE_MAX = 200, TEXT_MAX = 160;

// a prop's own value, never a getter's (a community theme's props are plain copies, and stay unread otherwise)
export function own(props, key) {
  if (!props || typeof props !== 'object') return undefined;
  let d;
  try { d = Object.getOwnPropertyDescriptor(props, key); } catch (e) { return undefined; }
  return d && 'value' in d ? d.value : undefined;
}
// what a control's own setter (handsSetValue) answered by throwing: the same sensitive call a click on it would have made
// was refused to the agent's input (hands.refused: js.c's guard, the broker's guarded saves) → 'person-only', so the
// agent hands the step over; anything else → 'not-editable' (the control has no value to set this way)
export const setterError = (e) => (e && typeof e === 'object' && own(e, 'code') === 'hands.refused' ? 'person-only' : 'not-editable');
const str = (v) => (typeof v === 'string' ? v : typeof v === 'number' && Number.isFinite(v) ? String(v) : '');
// one line of plain text: no controls, bidi marks or line breaks, at most max characters
export function clean(s, max = NAME_MAX) {
  const t = str(s).replace(/[\u0000-\u001f\u007f-\u009f​-‏‪-‮⁠-⁯﻿]/g, ' ').replace(/\s+/g, ' ').trim();
  const chars = [...t];
  return chars.length > max ? `${chars.slice(0, max - 1).join('')}…` : t;
}
const quote = (s) => `"${s.replace(/\\/g, '\\\\').replace(/"/g, '\\"')}"`;

const isFn = (v) => typeof v === 'function';
const handlers = ['onClick', 'onMouseDown', 'onMouseUp', 'onDoubleClick', 'onContextMenu', 'onPress'];
function hidden(n) {
  if (!n || n.deleted || n.hidden) return true;
  const st = n.style;
  return !!(st && st.display === 'none');
}
export const isProtected = (n) => !!own(n.props, 'protected');
// handsDeny: true (or any other true value) never; 'person' a person-only surface the person may lend for one window
export const softDenied = (n) => own(n.props, 'handsDeny') === 'person';
export const hardDenied = (n) => { const v = own(n.props, 'handsDeny'); return !!v && v !== 'person'; };
// (step 2 of the Hands plan: levels) 'never': what no level opens (Hands' own page, prompts and banner, the Passwords
// app, the permission sheets). Every other handsDeny value is a person-only surface: closed below `full`, and at `full`
// (openNow: the level of the agent whose call is being answered, said by lord-server with each call) read and reached,
// marked {person-only}, its 'auto' final controls marked {final}.
export const neverDenied = (n) => own(n.props, 'handsDeny') === 'never';
export const personSurface = (n) => { const v = own(n.props, 'handsDeny'); return !!v && v !== 'never'; };
let openNow = false;
export const setOpen = (v) => { openNow = v === true; };
export const openLevel = () => openNow;
// inside a person-only surface, as the final 'auto' rule counts it
const softHere = (n) => (openNow ? personSurface(n) : softDenied(n));
// the root of the lent window: its frame (lordWin) or one of its sheets, menus and pop-ups (handsWin)
export const lentRoot = (n, lent) => !!lent && (own(n.props, 'lordWin') === lent || own(n.props, 'handsWin') === lent);
// a person-only surface's key, as the shell's grant look names it (sdk/hands.jsx grant)
export const surfaceKey = (n) => { const k = own(n.props, 'handsSurface'); return typeof k === 'string' && /^[a-z0-9:_-]{1,64}$/.test(k) ? k : 'surface'; };
// the lent surfaces' keys (a Set), or null: every person-only surface of the lent window (an older lord-server)
export const keySet = (key) => (typeof key === 'string' && key ? new Set(key.split(' ').filter(Boolean)) : null);
// (security scan 0.8.9.6.3, F4) a person-only surface of the lent window is lent only when it is one the person lent (its
// key among the grant's): another page the window switched to stays out of reach until lord-server's look ends the grant
const surfaceLent = (n, keys) => !keys || keys.has(surfaceKey(n));
// out of reach in a walk down the tree: ctx.lent (inside the lent window's root) lends a person-only surface the person lent
const denied = (n, ctx) => neverDenied(n) || (!openNow && (hardDenied(n) || (softDenied(n) && !(ctx && ctx.lent && surfaceLent(n, ctx.keys)))));
// a node's handsFinal: true always; 'auto' inside a person-only surface or the lent window
export const finalHere = (n, ctx) => {
  if (ctx && ctx.fin) return true;
  const f = own(n.props, 'handsFinal');
  return f === true || (f === 'auto' && (softHere(n) || !!(ctx && (ctx.soft || ctx.lent))));
};
// The same walking up from a node (its parent, or the container it hangs from): 'never' (protected, handsDeny true, a
// person-only surface not under the lent window's root), 'lent' (inside a person-only surface of the lent window), ''
// (free); final: the node or one it is in is marked final there
// (lentKey: the surfaces the person lent, lord-server's grant key; a surface on the way that isn't one of them: 'never')
export function reachUp(n, lent, lentKey) {
  let soft = false, saw = false, fin = false, aut = false, root = false, other = false, person = false;
  const keys = keySet(lentKey);
  for (let p = n, d = 0; p && d < 4096; p = p.parent || p.host || null, d++) {
    if (isProtected(p) || neverDenied(p) || (!openNow && hardDenied(p))) return { reach: 'never', final: false };
    const f = own(p.props, 'handsFinal');
    if (f === true) fin = true;
    else if (f === 'auto') aut = true;
    if (personSurface(p)) person = true;
    if (openNow && personSurface(p)) saw = true;         // `full`: reached, its 'auto' controls final
    else if (softDenied(p)) { soft = true; saw = true; if (!surfaceLent(p, keys)) other = true; }
    if (lentRoot(p, lent) && !other) { soft = false; root = true; }
    if (p.isContainer) break;
  }
  return { reach: soft ? 'never' : saw && !openNow ? 'lent' : '', final: fin || (aut && (saw || root)), person };
}

// What an agent's action lands on, for the person's action log (hands/handslog.h): the role of the control at n (n's own
// or the nearest one it is in) and, only for the roles that are controls, its name. Never a row's, a text's or a list
// item's name (a mail's subject, a file's name), never a value; a terminal says only that it is one.
// (not a tab's, a menu item's or a link's: those are often a file's, a folder's or a page's name)
const LOG_NAMED = new Set(['button', 'checkbox', 'switch', 'radio', 'textfield', 'textarea', 'combobox', 'slider']);
export function describeTarget(n) {
  // nothing of a place no level opens, wherever in it the node is
  for (let p = n, d = 0; p && d < 4096; p = p.parent || p.host || null, d++) {
    if (isProtected(p) || neverDenied(p)) return { role: '', name: '', terminal: false };
    if (p.isContainer) break;
  }
  for (let p = n, d = 0; p && d < 4096; p = p.parent || p.host || null, d++) {
    if (p.isContainer) break;
    const role = p.type === 'raw' ? '' : roleOf(p);
    if (!role || role === 'text' || role === 'image' || role === 'group') continue;
    if (role === 'terminal') return { role, name: '', terminal: true };
    if (!/^[a-z]{1,23}$/.test(role)) return { role: '', name: '', terminal: false };
    const st = own(p.props, 'accessibilityState');
    const secret = !!(st && own(st, 'secure') === true);
    // label and node: for the audit trail's record (hands.c rw_take): the accessible name of whatever role it is, and
    // the node whose box it is; a secret field has neither name
    const full = secret ? '' : String(nameOf(p, role, null) || '');
    return { role, name: LOG_NAMED.has(role) ? full.slice(0, 60) : '', label: full.slice(0, 160), node: p, terminal: false };
  }
  return { role: '', name: '', terminal: false };
}

// Where what is typed may run (hands.c HANDS_TR_TERMINAL; docs/HANDS.md "Risk"). LordOS can't see inside a Linux app
// or a machine: an editor with a built-in terminal, a remote shell, a guest's console all take keys as commands. So every
// Linux or X11 app's window and every window of a machine count, fail closed, except the few below.
// TYPED_SAFE_LINUX_IDS: Wayland app ids of web browsers, where typed text goes to a page or the address bar and is not
// run on this computer. A closed list, kept short on purpose; an app that is not here asks (approve) or is refused (safe).
export const TYPED_SAFE_LINUX_IDS = new Set(['firefox', 'firefox-esr', 'org.mozilla.firefox', 'librewolf', 'io.gitlab.librewolf-community',
  'chromium', 'chromium-browser', 'org.chromium.chromium', 'google-chrome', 'com.google.chrome', 'brave-browser', 'com.brave.browser',
  'org.gnome.epiphany', 'epiphany']);
// w: a window's record (sdk/windows.js). 'linux': a Linux or X11 app's surface that is not a LordOS package's own app,
// a LordOS web app (lord-server said its process is lord-web) or a listed browser; 'vm': a machine's console, one of its
// displays or one of its guest's windows (every window of Machines that is not its library, a machine's settings, its
// snapshots or the storage view); '' otherwise. A terminal emulator is 'linux' here too (the caller names terminals).
export function codeWindowKind(w) {
  if (!w) return '';
  const a = w.args || {};
  if (a.surface) {
    if (a.own || a.web) return '';                                  // own: checked by lord-server (sdk/wayland.js), not the app_id
    const id = String(a.appId || '').toLowerCase().replace(/\.desktop$/, '');
    return id && TYPED_SAFE_LINUX_IDS.has(id) ? '' : 'linux';        // no app id: unknown, so it counts
  }
  if (appOfWindow(w) === 'machines') {
    if (String(w.id || '') === 'machines' || a.configure || a.snapshots || a.storage || a.settings) return '';
    return 'vm';
  }
  return '';
}

// (QA Round 15, AW-1) what the approval prompt (sdk/hands.jsx HandsApprove) names as the place the keys go, one closed
// word: 'terminal' (a terminal view or a terminal's window: the caller says so), 'android' (an Android app's window: app
// id "waydroid.<package>" or Android's own "Waydroid"), 'machine' (a machine's console, display or guest window),
// 'linux' (any other Linux or X11 app's window that counts, codeWindowKind), '' anything else (the generic words). Only
// the words change: the call's risk and whether it asks stay codeWindowKind's and the terminal test's.
export function typedIntoWord(w, terminal) {
  if (terminal) return 'terminal';
  const kind = codeWindowKind(w);
  if (kind === 'vm') return 'machine';
  if (kind !== 'linux') return '';
  return isAndroidWindowId((w.args || {}).appId) ? 'android' : 'linux';
}

// the role of a host node, or '' for a plain container
export function roleOf(n) {
  const p = n.props;
  const r = own(p, 'accessibilityRole');
  if (typeof r === 'string' && ROLES.has(r)) return r;
  // "none": a box that takes the pointer for its own sake (a Tooltip's wrapper watches the press to hide its hint) and is
  // not a control: no line of its own, what it holds is read as always
  if (r === 'none') return '';
  if (own(p, 'lordWin')) return 'window';
  if (n.type === 'text') return 'text';
  if (n.type === 'image') return own(p, 'accessibilityLabel') ? 'image' : '';
  if (n.type === 'surface') return 'app';
  if (n.type === 'terminal') return 'terminal';
  if (n.type === 'media') return 'media';
  if (n.type === 'view' && (handlers.some((k) => isFn(own(p, k))) || own(p, 'focusable') === true)) return 'clickable';
  return '';
}

// the text a node shows (its texts, depth first), never inside a protected or denied node
export function gatherText(n, max = TEXT_MAX, ctx = null) {
  const out = [];
  let len = 0;
  const walk = (k, d) => {
    if (len >= max || d > 40 || hidden(k) || denied(k, ctx) || isProtected(k)) return;
    if (k.type === 'raw') { const t = str(k.text); if (t) { out.push(t); len += t.length; } return; }
    for (let c = k.first; c; c = c.next) walk(c, d + 1);
  };
  walk(n, 0);
  return clean(out.join(' '), max);
}

function nameOf(n, role, ctx) {
  const p = n.props;
  const label = clean(own(p, 'accessibilityLabel'));
  if (label) return label;
  if (role === 'window') return clean(own(p, 'lordTitle')) || '';
  if (VALUE_ROLES.has(role) || role === 'protected') return clean(own(p, 'placeholder'));
  const text = gatherText(n, NAME_MAX, ctx);
  return text || clean(own(p, 'title')) || clean(own(p, 'placeholder'));
}

function statesOf(n, role) {
  const p = n.props;
  const st = own(p, 'accessibilityState');
  const s = st && typeof st === 'object' ? st : {};
  const out = [];
  const flag = (k) => own(s, k) === true || (k === 'disabled' && own(p, 'disabled') === true);
  for (const k of ['disabled', 'checked', 'selected', 'expanded', 'busy']) if (flag(k)) out.push(k);
  if (own(s, 'checked') === 'mixed') out.push('mixed');
  if (role === 'switch' || role === 'checkbox' || role === 'radio') if (!out.includes('checked') && own(s, 'checked') === false) out.push('unchecked');
  return out;
}

// a field's value: never a password's or a protected node's
function valueOf(n, role) {
  if (!VALUE_ROLES.has(role) || isProtected(n)) return null;
  const st = own(n.props, 'accessibilityState');
  if (st && own(st, 'secure') === true) return null;
  const v = own(n.props, 'accessibilityValue');
  if (v === undefined || v === null) return null;
  return clean(typeof v === 'object' ? own(v, 'text') ?? own(v, 'now') : v, VALUE_MAX);
}

// What a hand-made editor gives as its accessibilityValue: the beginning of its text (the tree cuts it to VALUE_MAX
// anyway; this keeps a document of megabytes out of a prop). lines: the text, or its lines.
export const EDITOR_VALUE_MAX = 400;
export function editorValue(lines) {
  if (typeof lines === 'string') return lines.length > EDITOR_VALUE_MAX ? lines.slice(0, EDITOR_VALUE_MAX) : lines;
  let s = '';
  for (let i = 0; Array.isArray(lines) && i < lines.length && s.length < EDITOR_VALUE_MAX; i++) s += (i ? '\n' : '') + str(lines[i]);
  return s.length > EDITOR_VALUE_MAX ? s.slice(0, EDITOR_VALUE_MAX) : s;
}
// the text an agent's set_value gave an editor: a string, line ends as the editor keeps them
export const editorText = (v) => String(v ?? '').replace(/\r\n?/g, '\n');

export function makeRefs() {
  let next = 1;
  const byNode = new WeakMap(), byRef = new Map();
  return {
    refOf(n) {
      let r = byNode.get(n);
      if (!r) { r = next++; byNode.set(n, r); byRef.set(r, n); }
      return `ref_${r}`;
    },
    nodeOf(ref) {
      const m = /^ref_(\d{1,9})$/.exec(String(ref || ''));
      const n = m ? byRef.get(Number(m[1])) : null;
      return n && !n.deleted ? n : null;
    },
    prune() { for (const [r, n] of byRef) if (n.deleted) byRef.delete(r); },
    get size() { return byRef.size; },
  };
}

const boxText = (b) => (b ? ` @${Math.round(b[0])},${Math.round(b[1])} ${Math.round(b[2])}x${Math.round(b[3])}` : '');
const intersect = (a, b) => (a && b ? [Math.max(a[0], b[0]), Math.max(a[1], b[1]),
  Math.min(a[0] + a[2], b[0] + b[2]) - Math.max(a[0], b[0]), Math.min(a[1] + a[3], b[1] + b[3]) - Math.max(a[1], b[1])] : a || b);

// every node the agent may know of, in paint order, with its line's parts; visit(entry) → false stops the walk
function walkTree(roots, opts, visit) {
  const box = opts.box || (() => null);
  const maxDepth = Math.min(Math.max(1, opts.depth || 30), 60);
  let stop = false;
  const lent = typeof opts.lent === 'string' && opts.lent ? opts.lent : null;
  const keys = lent ? keySet(opts.lentKey) : null;
  const walk = (n, depth, clip, inWin, up) => {
    const ctx = { lent: up.lent || lentRoot(n, lent), soft: up.soft || softHere(n), keys, said: up.said };
    if (stop || hidden(n) || denied(n, ctx)) return;
    let b = null;
    if (n.type !== 'raw' && n.id) { try { b = box(n); } catch (e) { b = null; } }
    const st = n.style || {};
    if (b && (b[2] <= 0 || b[3] <= 0)) {
      // a zero-size anchor (a theme's bar positions its children from one): not a line of its own, but what it holds is
      // there, unless it clips them away
      if (st.overflow === 'hidden') return;
      if (isProtected(n)) return;
      for (let c = n.first; c; c = c.next) walk(c, depth, clip, inWin, ctx);
      return;
    }
    const vis = b ? intersect(b, clip) : null;
    if (b && clip && (!vis || vis[2] <= 0 || vis[3] <= 0)) return;      // scrolled or clipped out of sight
    const role = isProtected(n) ? 'protected' : roleOf(n);
    const nextClip = b && st.overflow === 'hidden' ? (clip ? intersect(clip, b) : b) : clip;
    if (role && n.type !== 'raw') {
      const entry = { node: n, role, name: nameOf(n, role, ctx), states: statesOf(n, role), value: valueOf(n, role), box: vis || b, depth, win: inWin };
      if (finalHere(n, ctx)) entry.states.push('final');
      // `full`: the first lines of a person-only surface say so (the agent is told where it is; each action there is logged)
      if (openNow && ctx.soft && !ctx.said) { entry.states.push('person-only'); ctx.said = true; }
      if (role === 'window') entry.win = own(n.props, 'lordWin');
      if (visit(entry) === false) { stop = true; return; }
      // an isolated system app's window: its own tree, as its engine told the session (sdk/handsappmodel.js appEntries),
      // spliced under the surface's line; opts.app(node, the box that shows, the depth below it, its window) → entries
      if (role === 'app' && opts.app && depth < maxDepth) {
        let sub = null;
        try { sub = opts.app(n, entry.box, depth + 1, entry.win || inWin); } catch (e) { sub = null; }
        for (const e of Array.isArray(sub) ? sub : []) if (e && e.depth <= maxDepth + 1 && visit(e) === false) { stop = true; return; }
      }
      // a hand-made editor (Notes, the Text Editor, Mail's message) is a textarea whose rows in sight are still read as
      // texts below it (handsLines): its value is cut like any field's, and what it shows was readable before it had a role
      if (LEAF_ROLES.has(role) && !(role === 'textarea' && own(n.props, 'handsLines') === true)) return;
      // the depth limit: what is below is not walked (opts.onDeep: an isolated app tells lord-server's gate, which then
      // can't know every control under a point and refuses: hands.c hands_app_hit, HI-1)
      if (depth >= maxDepth) { if (n.first && typeof opts.onDeep === 'function') opts.onDeep(); return; }
      // a final container (a row that acts at once) makes what is in it final too
      const inner = own(n.props, 'handsFinal') === true ? { ...ctx, fin: true } : ctx;
      for (let c = n.first; c; c = c.next) walk(c, depth + 1, nextClip, entry.win || inWin, inner);
      return;
    }
    for (let c = n.first; c; c = c.next) walk(c, depth, nextClip, inWin, ctx);
  };
  for (const r of roots || []) {
    if (!r || !r.node || (r.z || 0) >= SYSTEM_Z) continue;
    if (r.win) {
      // a window's frame (whatever node the theme made it): its line first, its inside below it
      const rctx = { lent: !!lent && r.win === lent, soft: softHere(r.node), keys, said: false };
      if (hidden(r.node) || denied(r.node, rctx)) continue;
      let b = null;
      try { b = box(r.node); } catch (e) { b = null; }
      const wst = openNow && rctx.soft ? ['person-only'] : [];
      if (wst.length) rctx.said = true;
      if (visit({ node: r.node, role: 'window', name: clean(r.title || ''), states: wst, value: null, box: b, depth: 0, win: r.win }) === false) break;
      if (isProtected(r.node)) continue;
      for (let c = r.node.first; c; c = c.next) walk(c, 1, b && (r.node.style || {}).overflow === 'hidden' ? b : null, r.win, rctx);
    } else walk(r.node, 0, Array.isArray(r.clip) ? r.clip : Array.isArray(opts.clip) ? opts.clip : null, null, { lent: false, soft: false, keys, said: false });
    if (stop) break;
  }
}

// What a read of one window is made of besides its frame (sdk/hands.jsx rootsFor; QA ws224, F2: a window named by its id
// came with the menu bar titles and the status items of every display, 40 of 60 lines).
//   window '' (the one in front)   'front':  the menu bar of the display that window is on, the open menus and sheets
//   a window's id                  'window': that window only, with the menus, sheets and pop-ups that are its own
//                                            (tied to it by handsWin), and, when it is the one in front, what is open
//                                            in the popover and modal layers and tied to no window (its context menu)
// → { bar: bool (the menu bar layer, cut to the window's display), open: 'all' | 'own' | 'tied' }
export function readParts(window, isFront) {
  if (!window) return { bar: true, open: 'all' };
  return { bar: false, open: isFront ? 'own' : 'tied' };
}
// the display a window is on, as a box [x, y, w, h]: where its centre is, else the first; null with no display
export function displayBoxOf(frame, displays) {
  const ds = Array.isArray(displays) ? displays.filter((d) => d && d.w > 0 && d.h > 0) : [];
  if (!ds.length) return null;
  const f = frame || {};
  const cx = (f.x || 0) + (f.w || 0) / 2, cy = (f.y || 0) + (f.h || 0) / 2;
  const d = ds.find((x) => cx >= x.x && cx < x.x + x.w && cy >= x.y && cy < x.y + x.h) || ds[0];
  return [d.x, d.y, d.w, d.h];
}
// a layer's own children that go with a read of window `id` (parts.open): 'all' every one; 'tied' those tied to it;
// 'own' those and the ones tied to no window. Never one tied to another window.
export function layerParts(layerNode, id, open) {
  const out = [];
  for (let c = layerNode ? layerNode.first : null; c && out.length < 64; c = c.next) {
    const w = own(c.props, 'handsWin');
    const tied = typeof w === 'string' && w !== '';
    if (open === 'all' || (tied ? w === id : open === 'own')) out.push(c);
  }
  return out;
}

// A window's own sheet drawn by hand inside its frame (the Text Editor's "Save changes?", the Terminal's "Close this
// window?") is told by its role: accessibilityRole "dialog" on the sheet's box. true when the frame holds one that shows.
// The shell's sheets and dialogs are known without it (WindowSheet, ConfirmDialog, wm.addSheet); this is how close_window
// knows an app is asking when it drew the question itself (QA ws224, F5: it answered "closing" over a Save sheet).
export function hasDialog(frame, max = 20000) {
  let left = max, found = false;
  const walk = (n, d) => {
    if (found || !n || d > 4096 || left-- <= 0 || hidden(n)) return;
    if (own(n.props, 'accessibilityRole') === 'dialog') { found = true; return; }
    for (let c = n.first; c && !found; c = c.next) walk(c, d + 1);
  };
  walk(frame, 0);
  return found;
}
// The same sheets, counted for the desktop's events (sdk/hands.jsx eventsLook; QA ws226, F9: the Text Editor's sheet
// opened and closed and no event said so, while the shell's own dialogs and sheets do): how many hand-drawn dialogs the
// frame shows, and whether one of them is the person's own (marked handsDeny or protected: the event says
// `person-only=1` and nothing else). Nothing is looked for inside a person-only or protected place that is not itself
// the dialog: what goes on in there is not told (docs/HANDS.md "Events"). A dialog inside a dialog is one. max bounds
// the walk: the look runs several times a second while an agent is connected.
export function handDialogs(frame, max = 6000) {
  let left = max, count = 0, guarded = false;
  const walk = (n, d) => {
    if (!n || d > 4096 || left-- <= 0 || hidden(n)) return;
    const closed = !!own(n.props, 'handsDeny') || isProtected(n);
    if (own(n.props, 'accessibilityRole') === 'dialog') { count++; if (closed) guarded = true; return; }
    if (closed) return;
    for (let c = n.first; c; c = c.next) walk(c, d + 1);
  };
  walk(frame, 0);
  return { count, guarded };
}

// the walk itself, for a caller that makes its own lines (sdk/handsappmodel.js: an isolated app's answer to the session):
// visit(entry { node, role, name, states, value, box, depth, win }) → false stops. opts.clip: what of the root shows.
export function collectEntries(roots, opts, visit) { walkTree(roots, opts || {}, visit); }

export function serializeTree(roots, opts = {}) {
  const refs = opts.refs || makeRefs();
  const interactive = opts.filter === 'interactive';
  const maxChars = opts.maxChars || 40000;
  const lines = [];
  let size = 0, count = 0, truncated = false;
  walkTree(roots, opts, (e) => {
    if (interactive && !INTERACTIVE.has(e.role) && e.role !== 'window' && e.role !== 'protected') return true;
    if (e.role === 'text' && !e.name) return true;
    const ref = e.role === 'text' ? '' : ` [${refs.refOf(e.node)}]`;
    let line = `${'  '.repeat(interactive ? (e.role === 'window' ? 0 : 1) : e.depth)}${e.role}${e.name ? ` ${quote(e.name)}` : ''}`;
    if (e.role === 'window' && e.win) line += ` id=${e.win}`;
    line += ref;
    if (e.value !== null && e.value !== undefined) line += ` value=${quote(e.value)}`;
    if (e.states.length) line += ` {${e.states.join(',')}}`;
    if (opts.focused && opts.focused(e.node)) line += ' {focused}';
    line += boxText(e.box);
    if (size + line.length + 1 > maxChars) { truncated = true; return false; }
    lines.push(line);
    size += line.length + 1;
    count++;
    return true;
  });
  if (truncated) lines.push('… (cut: read a window, a smaller depth or filter "interactive")');
  return { text: lines.join('\n'), count, truncated };
}

// words of a query: lower case, accents folded
const fold = (s) => str(s).normalize('NFD').replace(/[̀-ͯ]/g, '').toLowerCase();
const SYNONYMS = {
  field: ['textfield', 'textarea', 'searchfield'], input: ['textfield', 'textarea', 'searchfield'], box: ['textfield', 'checkbox'],
  search: ['searchfield'], toggle: ['switch', 'checkbox'], menu: ['menuitem', 'menu', 'menubar'], item: ['menuitem', 'row', 'listitem', 'option'],
  dropdown: ['combobox'], select: ['combobox'], popup: ['combobox'], tab: ['tab'], button: ['button', 'clickable'], link: ['link'],
  row: ['row', 'listitem'], check: ['checkbox'], slider: ['slider'], text: ['text'], window: ['window'],
};
const STOP = new Set(['the', 'a', 'an', 'to', 'of', 'in', 'on', 'for', 'with', 'and', 'or', 'el', 'la', 'los', 'las', 'de', 'del', 'un', 'una']);

export function findNodes(roots, query, opts = {}) {
  const refs = opts.refs || makeRefs();
  const words = fold(query).split(/[^\p{L}\p{N}_.-]+/u).filter((w) => w && !STOP.has(w));
  const found = [];
  if (!words.length) return { text: '', count: 0 };
  walkTree(roots, opts, (e) => {
    if (e.role === 'window' || (e.role === 'text' && !e.name)) return true;
    const name = fold(e.name), value = fold(e.value || '');
    let score = 0;
    for (const w of words) {
      if (name === w) score += 6;
      else if (name.split(/\s+/).includes(w)) score += 4;
      else if (name.includes(w)) score += 3;
      if (value.includes(w)) score += 1;
      if (e.role === w || (SYNONYMS[w] || []).includes(e.role)) score += 2;
    }
    if (fold(e.name) === fold(query).trim()) score += 4;
    if (INTERACTIVE.has(e.role)) score += 0.5;
    if (score >= 2) found.push({ e, score });
    return true;
  });
  found.sort((a, b) => b.score - a.score);
  const top = found.slice(0, opts.max || 20);
  const text = top.map(({ e }) => {
    const ref = e.role === 'text' ? '' : ` [${refs.refOf(e.node)}]`;
    return `${e.role}${e.name ? ` ${quote(e.name)}` : ''}${ref}${e.value !== null && e.value !== undefined ? ` value=${quote(e.value)}` : ''}` +
      `${e.states.length ? ` {${e.states.join(',')}}` : ''}${e.win ? ` in=${e.win}` : ''}${boxText(e.box)}`;
  }).join('\n');
  return { text, count: top.length };
}

// ---- an allowlisted screenshot: everything but the allowed windows is black (fail closed) ----
// roots: [{ node, z }] below the system band (the theme's tree and every layer); kept(node) → true for an allowed window's
// frame or a surface tied to one (a menu, popover or sheet with handsWin of an allowed window). The answer is the ids of
// the largest subtrees holding nothing kept: the wallpaper, the desktop's widgets, other windows, the Dock, the menu bar,
// panels, tooltips, notifications. A node above a kept one is not blacked (its children are, one by one); a kept one and
// everything inside it stays. Raw text belongs to its Text, which is blacked whole.
export function blackoutNodes(roots, kept) {
  const out = [];
  const has = new Map();
  const holds = (n, d) => {
    if (has.has(n)) return has.get(n);
    let r = false;
    if (d > 4096) r = true;
    else if (kept(n)) r = true;
    else for (let c = n.first; c && !r; c = c.next) if (holds(c, d + 1)) r = true;
    has.set(n, r);
    return r;
  };
  const walk = (n, d) => {
    if (kept(n)) return;
    for (let c = n.first; c; c = c.next) {
      if (c.type === 'raw') continue;
      if (holds(c, d + 1)) walk(c, d + 1);
      else if (c.id) out.push(c.id);
    }
  };
  for (const r of roots || []) {
    if (!r || !r.node || (r.z || 0) >= SYSTEM_Z) continue;
    if (!holds(r.node, 0) && r.node.id && r.z) { for (let c = r.node.first; c; c = c.next) if (c.id && c.type !== 'raw') out.push(c.id); continue; }
    walk(r.node, 0);
  }
  return out;
}

// ---- the allowlist and the windows ----

// a window's app id ('files#2' → 'files'); a Linux window's is its own id
export const appOfWindow = (w) => String((w && (w.app || w.id)) || '').split('#')[0];
export const allowed = (allow, app) => !Array.isArray(allow) || !allow.length || allow.includes(app);

// The app a window is NAMED by to the agent (windows_context, the desktop's events), never what a rule keys on. An
// isolated LordOS app (lord-server --app mail: Mail, Calendar, a package's own app) brings its own surface, so the
// window manager knows its window as "linux#N" and appOfWindow says "linux" (ws216 QA, bug O); it is named by its real
// app id here, its kind is 'package', and its window id stays "linux#N" (refs, close_window, a screenshot's target and
// the surface's own records are keyed by it). Any other Linux or X11 app's window is named exactly as before. The
// allowlist, the person-only apps, the terminal and typed-text rules (codeWindowKind) keep reading appOfWindow and the
// window's args; so under an allowlist (allow non-empty) the name stays the word the allowlist matched, "linux".
const APP_ID = /^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$/;
export const isolatedAppOf = (w) => {
  const a = w && w.args;
  const id = a && a.surface && typeof a.own === 'string' ? a.own : '';   // lord-server's word (sdk/wayland.js), never the app_id
  return APP_ID.test(id) ? id : '';
};
export const shownApp = (w, allow) => ((Array.isArray(allow) && allow.length) ? '' : isolatedAppOf(w)) || appOfWindow(w);
// 'linux' a Linux or X11 app's surface, 'package' an isolated LordOS app's or a native window of a package's app, else 'native'
export const windowKind = (w, isPackage) => {
  const a = w && w.args;
  if (a && a.surface) return isolatedAppOf(w) ? 'package' : 'linux';
  return isPackage && isPackage(appOfWindow(w)) ? 'package' : 'native';
};

// open_app on an isolated LordOS app that is already running: its window (the last one it mapped), which the launcher
// only brings forward; no new window comes, so open_app answers this one instead of waiting for one that never maps
// (ws216 QA, bug M: {"window":null,"ready":false} with Mail open).
export const runningIsolated = (list, appId) => {
  const mine = (list || []).filter((w) => w && isolatedAppOf(w) === appId);
  return mine.length ? mine[mine.length - 1] : null;
};
// A window the agent named is in the window list but the shell has no frame for it in its tree (or no box yet). When it
// should be showing (not minimized, on the desktop in view) the desktop has not drawn it yet (a window just mapped,
// restored or brought to this desktop, a shell that is behind): 'app-settling', which tells the agent to wait and try
// again; 'not-found' would send it to look for a window that is there. Minimized or on a hidden desktop it has nothing
// to read or capture: 'not-found', as before.
export const unframedWindow = (w, shown) => (w && !w.minimized && shown ? 'app-settling' : 'not-found');

// windows_context's list: id, app, title, display, focused, minimized, kind, frame
export function windowsList(list, { focusedId, displayOf, titleOf, allow, kindOf } = {}) {
  return (list || []).filter((w) => w && allowed(allow, appOfWindow(w))).map((w) => {
    const f = w.frame || w;
    return {
      id: w.id, app: shownApp(w, allow), title: clean(titleOf ? titleOf(w) : w.title || ''), display: displayOf ? displayOf(w) : null,
      focused: w.id === focusedId, minimized: !!w.minimized, kind: kindOf ? kindOf(w) : 'native',
      x: Math.round(f.x || 0), y: Math.round(f.y || 0), w: Math.round(f.w || 0), h: Math.round(f.h || 0),
    };
  });
}

// an app named by the agent: its id, or a shown name ("Notes", "notas"), case and accents ignored
// An app by what the agent called it, as the launcher's search finds it: its id (a LordOS app's "notes", a Linux app's
// "desktop:<id>" or just "<id>" of its .desktop file), its name as shown, any other name it has (aliases: its .desktop
// Name when the desktop shows Name[lang]); exact first, then a name that starts with it, then one that holds it as a word.
export function matchApp(apps, wanted) {
  const q = fold(wanted).trim();
  if (!q) return null;
  const list = apps || [];
  const names = (a) => [a.name, ...(Array.isArray(a.aliases) ? a.aliases : [])].filter(Boolean).map(fold);
  const ids = (a) => [a.id, a.desktopId].filter(Boolean).map(fold);
  // (QA 2026-12-13, B6) an Android app also by its package alone ("org.schabi.newpipe"): its shown name follows
  // Android's language, so the name an agent saw in another session may no longer be its name. After every id: a
  // Flatpak or .desktop app whose id is the same string keeps the answer it had
  return list.find((a) => ids(a).includes(q)) || list.find((a) => a.pkg && fold(a.pkg) === q) || list.find((a) => names(a).includes(q)) ||
    list.find((a) => names(a).some((n) => n.startsWith(q))) ||
    (q.length >= 3 ? list.find((a) => names(a).some((n) => n.split(/[^\p{L}\p{N}]+/u).includes(q) || n.includes(` ${q}`))) : null) || null;
}

// (QA 2026-12-13, B5 and B11) open_app of an Android app (pkg; ws: the windows; st: androidSys' state):
//   { window }  its window is already open: that one comes to the front (no second launch: it waited 10 s for a
//               window that never came, and the open one stayed behind)
//   { error: 'android-off' }  Android is stopped or paused: starting or thawing it is an administrator action, refused
//               to an agent's input (hands_native_guard), so the launch would only leave the loading window ending
//               in "couldn't start"; the agent is told, with the hint to hand off
//   {}          launch it as the launcher does (running: its entry runs once the launcher is up)
export function androidOpenStep(ws, pkg, st) {
  const id = `waydroid.${pkg}`;
  const open = (ws || []).filter((w) => w && (w.args?.appId || w.appId) === id);
  if (open.length) return { window: open[open.length - 1].id };
  if (!st || !st.running || st.frozen) return { error: 'android-off' };
  return {};
}
// the window a launch brought (open_app's "ready"): a new one of that app, else the first new one; never the
// window LordOS itself shows while Android starts (loading: its app id), which is not the app's.
// own: only the app's own window counts (an Android app: after Android restarts its services it brings its other
// windows back by itself, and one of those was answered as the launched app's, VM 156 2026-12-13)
export function launchedWindow(fresh, ofApp, loading, own = false) {
  const real = (fresh || []).filter((w) => w && w.app !== loading);
  return real.find(ofApp) || (own ? null : real[0]) || null;
}

// (0.8.9.6.3) handoff's app: the person-only app or Settings page the agent asks LordOS to open and lend at the person's
// press, by what the agent called it. targets: [{ id: 'backup' | 'settings:network', names: [...] }] (the lendable ones
// only, with their shown names); settings: Settings' own names. "Settings > Network", "Settings › Red", "network" and
// "settings:network" are the same page. The target's id, or null.
export function lendTarget(targets, wanted, settings = []) {
  const list = Array.isArray(targets) ? targets : [];
  let q = fold(wanted).trim().replace(/\s+/g, ' ');
  if (!q || q.length > 64) return null;
  const sep = q.search(/\s*(›|>|»|\/)\s*/);
  let pagesOnly = false;
  if (sep > 0) {
    const head = q.slice(0, sep).trim();
    if (!['settings', ...settings.map(fold)].includes(head)) return null;
    q = q.slice(sep).replace(/^\s*(›|>|»|\/)\s*/, '').trim();
    pagesOnly = true;
  }
  const cand = pagesOnly ? list.filter((x) => x.id.startsWith('settings:')) : list;
  const hit = cand.find((x) => fold(x.id) === q || (x.id.startsWith('settings:') && fold(x.id.slice(9)) === q)) ||
    cand.find((x) => (x.names || []).some((n) => fold(n).trim() === q));
  return hit ? hit.id : null;
}

// AppLog: the lines of an app's log that hold the pattern (plain text, case ignored), the newest last, at most max
export function filterLog(text, pattern, max = 100) {
  const p = fold(pattern || '');
  const lines = String(text || '').split('\n').filter((l) => l && (!p || fold(l).includes(p)));
  return lines.slice(-Math.max(1, Math.min(max, 400))).map((l) => clean(l, 400)).join('\n');
}

// set_value on a pop-up or a segmented control: the option the agent named, by its value or its label (exact, then
// ignoring case and accents, then the one label that starts with it), never a disabled one ([value, label, disabled]);
// -1 when none or more than one could be meant (ws170 QA BUG-17)
export function optionIndex(options, want) {
  const list = Array.isArray(options) ? options : [];
  const w = str(want);
  const ok = (o) => Array.isArray(o) && !o[2];
  let i = list.findIndex((o) => ok(o) && (str(o[0]) === w || str(o[1] ?? '') === w));
  if (i >= 0) return i;
  const q = fold(w).trim();
  if (!q) return -1;
  i = list.findIndex((o) => ok(o) && (fold(o[0]).trim() === q || fold(o[1] ?? '').trim() === q));
  if (i >= 0) return i;
  const starts = list.map((o, k) => (ok(o) && fold(o[1] ?? '').trim().startsWith(q) ? k : -1)).filter((k) => k >= 0);
  return starts.length === 1 ? starts[0] : -1;
}

// A window's screenshot: its frame's box grown to hold its own open menus and pop-ups ([x, y, w, h] each); a box that
// isn't a real one is left out
export function unionBox(frame, boxes) {
  let [x0, y0, x1, y1] = [frame[0], frame[1], frame[0] + frame[2], frame[1] + frame[3]];
  for (const b of boxes || []) {
    if (!Array.isArray(b) || b.length < 4 || !b.slice(0, 4).every(Number.isFinite) || b[2] <= 0 || b[3] <= 0) continue;
    x0 = Math.min(x0, b[0]); y0 = Math.min(y0, b[1]); x1 = Math.max(x1, b[0] + b[2]); y1 = Math.max(y1, b[1] + b[3]);
  }
  return [x0, y0, x1 - x0, y1 - y0];
}

// ---- the persistent grant (docs/HANDS.md "Staying on"; step 3 of the Hands plan) ----
const ANDROID_PKG = /^(?=.{3,200}$)[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$/;
const GRANT_LEVELS = ['readonly', 'safe', 'approve', 'full'];
const grantLevel = (v) => (GRANT_LEVELS.includes(v) ? v : 'approve');
// Alma's ceiling starts at 'readonly' (approved 2026-12-03): what an unknown or missing one reads as
// "Use Android apps" by kind (docs/HANDS.md "Android apps"): on only when exactly true; Alma has none
const androidView = (v) => { const o = v && typeof v === 'object' ? v : {}; return { other: o.other === true, claude: o.claude === true }; };
const almaLevel = (v) => (GRANT_LEVELS.includes(v) ? v : 'readonly');
// status().persist (or a change the page built) as the page uses it; anything missing or wrong is the safe default: off,
// every level 'approve', nowhere to confirm, nothing waiting
export function grantView(p) {
  const o = p && typeof p === 'object' ? p : {};
  const l = o.levels && typeof o.levels === 'object' ? o.levels : {};
  const q = o.pending && typeof o.pending === 'object' ? o.pending : null;
  const ql = q && q.levels && typeof q.levels === 'object' ? q.levels : {};
  return {
    on: o.on === true,
    lockable: o.lockable === true,
    // the account has no password: nothing can be confirmed, and a grant kept from before (stored) isn't in force; the
    // page may still turn it off
    nopassword: o.nopassword === true,
    stored: o.stored === true,
    levels: { other: grantLevel(l.other), claude: grantLevel(l.claude), alma: almaLevel(l.alma) },
    // "Let Alma use this computer" (docs/HANDS.md "Alma as a client"): part of the grant, off unless exactly true
    almaUse: o.almaUse === true,
    android: androidView(o.android),
    // the apps "Always for this app" was answered for: { agent, pkg, ask }
    androidTold: o.androidTold === true,
    androidApps: (Array.isArray(o.androidApps) ? o.androidApps : []).filter((a) => a && (a.agent === 'other' || a.agent === 'claude') && ANDROID_PKG.test(a.pkg))
      .slice(0, 24).map((a) => ({ agent: a.agent, pkg: a.pkg, ask: a.ask !== false })),
    pending: q ? { on: q.on === true, levels: { other: grantLevel(ql.other), claude: grantLevel(ql.claude), alma: almaLevel(ql.alma) },
      almaUse: q.almaUse === true, android: androidView(q.android), left: Number.isFinite(q.left) && q.left > 0 ? Math.floor(q.left) : 0 } : null,
  };
}
// what the page's draft would change of the grant: null when nothing, else { on, levels, turnsOn, turnsOff, raises }
// (raises: some level goes up, which is what the warning is for)
export function grantChange(persist, draft) {
  const p = grantView(persist), d = grantView(draft);
  const kinds = ['claude', 'other'];
  const same = p.on === d.on && p.almaUse === d.almaUse && kinds.every((k) => p.android[k] === d.android[k]) && ['other', 'claude', 'alma'].every((k) => p.levels[k] === d.levels[k]);
  if (same) return null;
  const rank = (v) => GRANT_LEVELS.indexOf(v);
  return { on: d.on, levels: d.levels, almaUse: d.almaUse, android: d.android, turnsOn: d.on && !p.on, turnsOff: !d.on && p.on,
    raises: (d.almaUse && !p.almaUse) || kinds.some((k) => d.android[k] && !p.android[k]) || ['other', 'claude', 'alma'].some((k) => rank(d.levels[k]) > rank(p.levels[k])) };
}
// what the password prompt says is being confirmed, one line each: { kind: 'on' } | { kind: 'off' } |
// { kind: 'alma', on } for "Let Alma use this computer" | { kind: 'android', agent, on } for "Use Android apps" |
// { kind: 'level', agent, level } for every ceiling that changes (all three when Hands is being turned on, since they
// start to apply then); never empty for a real change
export function confirmLines(persist, pending) {
  const p = grantView(persist), q = grantView(pending);
  const out = [];
  if (q.on && !p.on) out.push({ kind: 'on' });
  if (!q.on && p.on) out.push({ kind: 'off' });
  if (q.on) for (const agent of ['claude', 'alma', 'other']) if (!p.on || q.levels[agent] !== p.levels[agent]) out.push({ kind: 'level', agent, level: q.levels[agent] });
  // "Let Alma use this computer", when it changes (and, turned on with Hands, when it starts to apply)
  if (q.almaUse !== p.almaUse || (q.on && !p.on && q.almaUse)) out.push({ kind: 'alma', on: q.almaUse });
  for (const agent of ['claude', 'other']) if (q.android[agent] !== p.android[agent] || (q.on && !p.on && q.android[agent])) out.push({ kind: 'android', agent, on: q.android[agent] });
  return out;
}
// the shell starts serving by itself only for a grant that is on, in a session that isn't serving, and not after the
// person stopped Hands for this session with the panic key or paused it ('panic', 'off')
// paused(status, stopped): the grant is on but the person stopped the agents (Stop, the panic key, a pause): Settings
// offers "Turn back on"
export function grantPaused(status, stopped) {
  const st = status && typeof status === 'object' ? status : {};
  if (st.qa || !grantView(st.persist).on) return false;
  return st.hold === true || (!st.on && (stopped === 'panic' || stopped === 'off'));
}
// The "Hands is paused" notice (the banner's place, Alma's panel, the top of Settings → AI → Hands): lord-server holds
// the token after the person's Stop, the panic key or a lock (status().hold), and Hands is still theirs to resume: it
// serves in this session, or the grant is on. Never for Hands turned off (a hold is left there too, but nothing is
// paused: it is off), never on the private QA desktop (nothing is ever held there).
export function pausedNotice(status) {
  const st = status && typeof status === 'object' ? status : {};
  if (st.qa || st.hold !== true) return false;
  return st.on === true || grantView(st.persist).on;
}
// The banner's size while an agent is connected (docs/HANDS.md "The banner"): 'full' ("<client> is using your
// computer", Stop) or 'pill' (a small "<client> · connected" with its own Stop). lord-server says when no agent has
// called for a while (status().idle, HANDS_IDLE_MS) and says it is over before the call that ends it is served; the
// person's own wish ('open': they clicked the pill; 'fold': they made the bar smaller) lasts until idle changes. The
// person's turn, a lent window and an approval that waits always show the whole bar, and so does a pointer on the pill
// (peek). A lord-server that says nothing of idle: the whole bar, as before.
export function bannerSize(status, { wish = null, peek = false, turn = false, grant = false } = {}) {
  const st = status && typeof status === 'object' ? status : {};
  if (turn || grant || (st.approve && typeof st.approve === 'object') || peek) return 'full';
  if (wish === 'open') return 'full';
  if (wish === 'fold') return 'pill';
  return st.idle === true ? 'pill' : 'full';
}
// The approval that waits (status().approve) as the Android prompt shows it, or null when it isn't one: { ask: 'app' |
// 'act', pkg, always (may be kept for good), each (after a yes each action is asked for, unless they say otherwise; false
// at `full`, where none is), code (runs commands or installs apps: each action asks anyway, not at `full`), whole (what
// it wants now can be shown, so a yes runs it), what: 'click' | 'right' | 'drag' | 'type' | '' (said above the picture
// or the text), picture }. The package is lord-server's, verified; a name an app gives itself is only shown beside it.
export function androidAsk(q) {
  if (!q || typeof q !== 'object' || (q.what !== 'app' && q.what !== 'act') || !ANDROID_PKG.test(q.pkg)) return null;
  const what = q.call === 'type' || q.call === 'key' ? 'type' : q.call !== 'pointer' ? ''
    : q.action === 'right_click' ? 'right' : q.action === 'left_click_drag' ? 'drag' : q.action === 'hover' ? '' : 'click';
  return { ask: q.what, pkg: q.pkg, always: q.always === true, each: q.each !== false, code: q.class === 'code' || q.class === 'install', whole: q.whole === true, what, picture: q.picture > 0 ? q.picture : 0 };
}
export function shouldServe(status, stopped) {
  const st = status && typeof status === 'object' ? status : {};
  if (st.qa || st.on || st.hold === true) return false;      // hold: the person stopped the agents (lord-server's own word)
  if (stopped === 'panic' || stopped === 'off') return false;
  return grantView(st.persist).on;
}
// "program · started by parent · terminal" for a connection's row, from lord-server's "program=… parent=… tty=…"
// (handsgrant_peer_line): { program, parent, tty }, each '' when unknown; only [A-Za-z0-9._/-] ever comes through
export function peerOf(via) {
  const out = { program: '', parent: '', tty: '' };
  for (const part of String(via || '').split(' ')) {
    const m = /^(program|parent|tty)=([A-Za-z0-9._/-]{1,40})$/.exec(part);
    if (m && m[2] !== '-') out[m[1]] = m[2];
  }
  return out;
}
