// focus.js — keyboard focus between the controls of a window (docs/DESIGN.md, "Keyboard focus"). Tab and Shift+Tab go
// round the focusable nodes of the window in front, in tree order and skipping hidden and disabled ones
// (sdk/focusmodel.js); while a sheet or prompt of the shell is open they go round its own instead. The focused node
// gets a ring in the theme's focusRing color (the accent when it has none), drawn only after the keyboard moved the
// focus: a press of the pointer ends it and hides the ring, and the next Tab goes on from where it pressed.
//
// The focused node sees each key first, through its onKeyDown prop (true: the key was used); Space and Enter then press
// it (its onClick, as a click would); the nodes it is inside get onKeyDown after it (a ScrollView's Page Down). A key
// used there reaches no listener (useKeyboard), so Space on a button in Files presses the button and opens no preview.
// Tab itself moves after the listeners, unless one called e.preventDefault(): the Terminal, the editor and a machine's
// screen keep it. A text field keeps the keys while it has them (sdk/components.jsx) and lets Tab go to the next
// control; a confirmation dialog in front (sdk/dialogkeys.js) keeps Escape, Enter and Tab for its own buttons.
//
// Host props on a <View>: focusable (a Tab stop), focusOnPress (a press inside it gives it the focus, without the
// ring: a List or a Table keeps its keys after a click on a row), disabled (skipped), modal (Tab stays inside it
// while it is shown), onKeyDown(e) → true when used, onFocus() and onBlur() (the keyboard focus came and went),
// focusRing={false} (the node draws its own, as a TextInput does), onRevealFocus(rect) (a ScrollView brings a focused
// node inside it into sight).
//
// A popover drawn in a layer above the window (sdk/controls.jsx Popover) is a focus scope of its own (useFocusScope):
// while it is open over the area that had the keys, Tab goes round its controls; opened from the keyboard, the focus
// moves to its first control, and when it closes the focus goes back to the control it was opened from.
import { useEffect, useRef } from 'react';
import { setKeyFocus, addListener, setFocusRing, keyboardLayer, onCommit, onShellKeyboard, modifiers } from '@lordos/runtime';
import { NO_FOCUS, focusAfter, nextStop, tabKey, activates, within, canFocus, isHidden, pressFocus, behindModal } from './focusmodel.js';
import { dialogStack } from './dialogkeys.js';
import { reachUp, lentWindow, lentKey, setOpen } from './handsmodel.js';
import { windows, wm } from './windows.js';
import { shellTokens } from './theme.js';

const areas = new Map();      // token of an AppHost → { id, root, focused, ring }: the window's root node and ring color
const states = new Map();     // area root (a window's root node or a layer's container) → { focus, anchor, visible }
const stateOf = (root) => states.get(root) || NO_FOCUS;

// The text fields of components.jsx: owner() is null while no field has the keys, the box of the TextInput or TextArea
// that has them, or false for a field of an app's own (Notes, Mail), which keeps Tab; blur() takes the keys from it.
let text = { owner: () => null, blur() {} };
export function setTextFocusBridge(b) { text = b; }

const ringOf = (t) => t?.focusRing || t?.accent || '#0a84ff';

// The area with the keys: the shell's layer in front (search, a sheet, a prompt), else the focused window; and in
// it the newest popover opened over it, if any (a popover can open another one over itself).
const scopes = [];            // { root, parent, opener, ring } in the order they opened
function area() {
  let a = baseArea();
  for (const sc of scopes) if (a && sc.root && !sc.root.deleted && sc.parent === a.root) a = { root: sc.root, ring: a.ring };
  return a;
}
function baseArea() {
  const layer = keyboardLayer();
  if (layer) return { root: layer, ring: ringOf(shellTokens.get()) };
  const id = wm.focused();
  let any = null;
  for (const a of areas.values()) {
    if (!a.root || a.root.deleted || !a.focused) continue;
    if (a.id === id) return a;
    any = any || a;
  }
  return any;
}

const hiddenUp = (n) => { for (let x = n; x; x = x.host) if (isHidden(x)) return true; return false; };

// ---- the ring ----
let ringed = null, ringColor = null;
function paint() {
  const a = area();
  const s = a ? stateOf(a.root) : NO_FOCUS;
  const n = s.visible && s.focus && dialogStack.owner() === null ? s.focus : null;
  const want = n && n.type === 'view' && n.props.focusRing !== false && !n.deleted ? n : null;
  const color = want ? a.ring : null;
  if (want === ringed && color === ringColor) return;
  if (ringed && !ringed.deleted) setFocusRing(ringed, null);
  ringed = want; ringColor = color;
  if (want) setFocusRing(want, color);
}

const movers = new Set();     // What an AI agent's Space or Enter would press now in this process (an isolated app's answer to Hands: sdk/handsappmodel.js
// treeAnswer keyNode, runtime/app-host.js): the dialog that owns the keys, else the node with the keyboard focus unless a
// text field has the keys; null none.
export function handsKeyNode() {
  if (dialogStack.owner() !== null) { const dn = dialogStack.ownerNode(); return dn && !dn.deleted ? dn : null; }
  if (text.owner() !== null) return null;          // a text field has the keys (before() leaves them to it)
  return focusedNode();
}
// onFocusMove watchers (a Tooltip around a control)
function setState(root, next) {
  const old = stateOf(root);
  states.set(root, next);
  if (old.focus !== next.focus) {
    try { old.focus?.props?.onBlur?.(); } catch (e) { console.error('focus:', e); }
    try { next.focus?.props?.onFocus?.(); } catch (e) { console.error('focus:', e); }
  }
  paint();
  if (old.focus !== next.focus || old.visible !== next.visible) for (const fn of movers) { try { fn(); } catch (e) { console.error('focus:', e); } }
}

// The node the keyboard focus is on, while its ring shows (null when the pointer pressed last or nothing has it).
export function keyFocused() {
  const a = area();
  const s = a ? stateOf(a.root) : NO_FOCUS;
  return s.visible ? s.focus : null;
}
// The node with the keyboard focus whether or not its ring shows (Hands asks where a key would go: sdk/hands.jsx).
export function focusedNode() {
  const a = area();
  const s = a ? stateOf(a.root) : NO_FOCUS;
  return s.focus || null;
}
// fn() after each move of the keyboard focus; returns the function that stops it.
export function onFocusMove(fn) { movers.add(fn); return () => movers.delete(fn); }

// A ScrollView the node is in scrolls it into sight (the nearest one).
function reveal(n, root) {
  let r;
  try { const [x, y, w, h] = lord.getLayout(n.id); r = { x, y, w, h }; } catch (e) { return; }
  for (let p = n.host; p && p !== root; p = p.host) {
    if (typeof p.props?.onRevealFocus === 'function') { p.props.onRevealFocus(r); return; }
  }
}
// A row the keys moved to inside a focused List or Table: brought into sight as a focused control is.
export const revealNode = (n) => { if (n && !n.deleted) reveal(n, null); };

// Space or Enter on a focused button: its onClick, and its ancestors' as a click bubbles, at the middle of its box.
function press(n) {
  let box = [0, 0, 0, 0];
  try { box = lord.getLayout(n.id); } catch (e) { /* not laid out yet */ }
  const m = modifiers();
  const ev = {
    type: 'click', x: box[0] + box[2] / 2, y: box[1] + box[3] / 2, button: 0, detail: 1, keyboard: true, target: n,
    mods: m, shift: !!(m & 1), alt: !!(m & 2), ctrl: !!(m & 4), meta: !!(m & 8), stopped: false,
    stopPropagation() { this.stopped = true; },
    local(inst) { const [lx, ly] = lord.getLayout(inst.id); return { x: ev.x - lx, y: ev.y - ly }; },
  };
  for (let p = n; p; p = p.parent) {
    const h = p.props.onClick;
    if (typeof h === 'function') { ev.currentTarget = p; h(ev); if (ev.stopped) break; }
  }
}

// Hands (docs/HANDS.md): the key is an AI agent's, and a node is out of its reach (handsDeny or protected, or inside one)
const agentKey = () => typeof lord !== 'undefined' && typeof lord.hands?.injecting === 'function' && !!lord.hands.injecting();
// (a person-only surface of the window the person lent to the agent is reachable; a final control never: Space or Enter
// would press it; docs/HANDS.md "Preparing a window")
// (levels, docs/HANDS.md) the agent whose input this is has level `full` (lord.hands.agentOpen): a person-only surface
// and a final control take its key (lord-server's gate let it through, counted as danger and logged); 'never' never
const agentOpen = () => typeof lord !== 'undefined' && typeof lord.hands?.agentOpen === 'function' && !!lord.hands.agentOpen();
function deniedUp(n) {
  const open = agentOpen();
  if (open) setOpen(true);
  try {
    const r = reachUp(n, lentWindow(), lentKey());
    return r.reach === 'never' || (r.final && !open);
  } finally { if (open) setOpen(false); }
}
// A list opened from a control (a menu, a pop-up) that takes its keys as a listener, with no node holding the keyboard
// focus: the key that would choose an item is an agent's and the item (or the control it hangs from) is out of its reach
// or final there. The list then swallows the key (Claude Security, 0.8.9.6.3 F1/F2: no final step from the keyboard).
export function agentRefused(n) {
  return agentKey() && (!n || n.deleted || deniedUp(n));
}

// The keyboard focus put on a node of the area that has the keys, with its ring, by a control of a list that is one Tab
// stop (sdk/settingsmenu.jsx: the arrows, and Escape in a page back to the row that opened it). false when it can't take
// it: hidden, disabled, behind a sheet, another window's, or an AI agent's key and the node is out of its reach (the
// agent's Tab goes past such a node; its arrows stop before it).
export function focusTo(n) {
  if (!n || !canFocus(n) || hiddenUp(n) || agentRefused(n)) return false;
  const a = area();
  if (!a || !within(n, a.root) || behindModal(n, a.root)) return false;
  setState(a.root, focusAfter(stateOf(a.root), { type: 'tab', to: n }));
  reveal(n, a.root);
  return true;
}

// Before the listeners: the focused node's keys. true takes the key.
function before(e) {
  if (e.forwarded || dialogStack.owner() !== null || text.owner() !== null) return false;
  const a = area();
  const n = a && stateOf(a.root).focus;
  if (!n || !canFocus(n) || !within(n, a.root) || hiddenUp(n)) return false;
  if (agentKey() && deniedUp(n)) return true;      // a person-only control never acts on an agent's key: swallowed
  if (behindModal(n, a.root)) return false;          // a sheet is open over it: its keys are the sheet's (ED-1)
  e.target = n;
  if (n.props.onKeyDown?.(e)) return true;
  if (activates(e) && typeof n.props.onClick === 'function') { if (!e.repeat) press(n); return true; }
  for (let p = n.host; p && p !== a.root; p = p.host) if (p.props?.onKeyDown?.(e)) return true;
  return false;
}

// After the listeners: Tab and Shift+Tab, unless a listener prevented it.
function after(e) {
  const d = tabKey(e);
  if (!d || e.forwarded || dialogStack.owner() !== null) return;
  const field = text.owner();
  if (field === false) return;
  const a = area();
  if (!a) return;
  const s = stateOf(a.root);
  let to = nextStop(a.root, field || s.focus || s.anchor, d < 0);
  // an agent's Tab never lands on a person-only control: it goes past them
  for (let i = 0; agentKey() && to && deniedUp(to) && i < 512; i++) to = nextStop(a.root, to, d < 0);
  if (!to || (agentKey() && deniedUp(to))) return;
  if (field && to !== field) text.blur();
  setState(a.root, focusAfter(s, { type: 'tab', to }));
  reveal(to, a.root);
}

// Tab or Shift+Tab pressed where no key event comes from (the password field typed outside JavaScript,
// passwordfield.jsx): the focus moves on from the text field that has the keys, as after().
export function tabOn(back) { after({ key: 'Tab', shift: !!back, ctrl: false, alt: false, meta: false }); }

setKeyFocus({ before, after });

// A press of the pointer ends the keyboard focus everywhere; Tab then goes on from where it pressed.
// A press inside a List or a Table (focusOnPress) gives it the focus without the ring, so its keys go on working.
addListener('pointerdown', (e) => {
  for (const [root, s] of [...states]) {
    const inside = e.target && within(e.target, root);
    const anchor = inside ? e.target : s.focus || s.anchor;
    const keep = inside ? pressFocus(e.target, root) : null;
    if (s.focus !== keep || s.visible || s.anchor !== (keep || anchor)) setState(root, focusAfter(s, { type: 'pointer', target: anchor, keep }));
  }
  const a = area();
  if (a && e.target && within(e.target, a.root) && !states.has(a.root)) {
    setState(a.root, focusAfter(NO_FOCUS, { type: 'pointer', target: e.target, keep: pressFocus(e.target, a.root) }));
  }
});

// After each commit: a focused node that went away, got hidden or disabled loses the focus (the next Tab starts from
// the nearest node still there), and areas whose window closed are forgotten.
onCommit(() => {
  for (const [root, s] of [...states]) {
    if (root.deleted) { states.delete(root); continue; }
    const n = s.focus;
    if (!n || (canFocus(n) && !hiddenUp(n) && within(n, root))) continue;
    // parent stays set on a node React took out (host does not)
    let anchor = n;
    while (anchor && (anchor.deleted || !within(anchor, root))) anchor = anchor.parent;
    setState(root, focusAfter(s, { type: 'gone', anchor }));
  }
  if (ringed && ringed.deleted) { ringed = null; ringColor = null; }
  paint();
});
windows.subscribe(paint);
dialogStack.subscribe(paint);
onShellKeyboard(paint);

// AppHost's root node: the area Tab goes round while its window is focused. ring: the theme's focus ring color.
export function useFocusArea(id, focused, ring) {
  const ref = useRef(null);
  const token = useRef({}).current;
  useEffect(() => { areas.set(token, { id, root: ref.current, focused: !!focused, ring }); paint(); }, [id, focused, ring]);
  useEffect(() => () => { const a = areas.get(token); areas.delete(token); if (a?.root) states.delete(a.root); paint(); }, []);
  return ref;
}
export { ringOf as focusRingColor };

// A popover's box (a ref) as a focus scope over the area that has the keys when it opens (see the top of this file).
// The focus moves in when the keyboard had it (the ring showed); opened with the pointer, the next Tab goes to its
// first control. When the scope goes away the focus goes back to where it was opened from, with the ring if the
// keyboard was in the scope last (a popover of plain rows opened from the keyboard and closed with Escape too).
export function useFocusScope(ref) {
  const sc = useRef(null);
  useEffect(() => {
    const a = area();
    const ps = a ? stateOf(a.root) : NO_FOCUS;
    const enter = ps.visible && !!ps.focus;
    sc.current = { root: null, parent: a?.root || null, opener: ps.focus || ps.anchor, ring: a?.ring, enter };
    scopes.push(sc.current);
    const attach = () => {
      const root = ref.current;
      if (!root || root === sc.current.root) return;
      if (sc.current.root) states.delete(sc.current.root);
      sc.current.root = root;
      const to = enter ? nextStop(root, null, false) : null;
      if (to) { setState(root, focusAfter(NO_FOCUS, { type: 'tab', to })); reveal(to, root); } else { states.set(root, NO_FOCUS); paint(); }
    };
    attach();
    const off = onCommit(attach);        // drawn in its layer from the frame after it opened
    return () => {
      off();
      const me = sc.current;
      const i = scopes.indexOf(me);
      if (i >= 0) scopes.splice(i, 1);
      const last = me.root ? stateOf(me.root) : NO_FOCUS;
      if (me.root) states.delete(me.root);
      const back = me.opener;
      if (me.parent && !me.parent.deleted && back && !back.deleted && within(back, me.parent) && canFocus(back)) {
        // the ring comes back if the keyboard was there last: on a control inside, or opened from it and never pressed
        if (last.visible || (me.enter && !last.anchor)) setState(me.parent, focusAfter(stateOf(me.parent), { type: 'tab', to: back }));
        else setState(me.parent, { ...stateOf(me.parent), anchor: back });
      } else paint();
    };
  }, []);
}
