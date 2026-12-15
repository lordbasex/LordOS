// @lordos/runtime — React renderer for lord-server (same model as React Native):
// the <View>, <Text> and <Image> components are native nodes drawn by the server in C.
import Reconciler from 'react-reconciler';
import { ConcurrentRoot, DefaultEventPriority, NoEventPriority } from 'react-reconciler/constants';
import { Component, createContext, createElement, useEffect, useState } from 'react';
import { retryDelay, nextFailures, describeThrown, shortStack } from './rootguard.js';
import { flatten, normalize, applyStyle } from './style.js';
import { register, unregister, ops, wrapTick, currentPriority, resetPriority, addListener, setKeyFilter, setKeyFocus, setModGrab, instanceOf } from './events.js';

export { addListener, setKeyFilter, setKeyFocus, setModGrab, instanceOf };
export { setLayout, getLayout, layouts, modifiers, capsLock } from './keymap.js';
export const View = 'view';
export const Text = 'text';
export const Image = 'image';
// <Terminal session={id} />: grid of a lord.term session drawn in C.
export const Terminal = 'terminal';
// <Surface surface={id} />: window of a Linux (Wayland) app composited by lord-server.
export const Surface = 'surface';
// <MediaView media={id} />: video, photo, capture or camera from lord.media (docs/MEDIA.md); drawn by C.
export const MediaView = 'media';
// <SoundWave wave={{ lines, colors: [0xRRGGBB × 3], gain, hideIdle }} />: the sound wave widget's lines, drawn by C from the
// spectrum lord.sound.spectrum listens to (server/src/ui/wave.c); JS sends only its look.
export const SoundWave = 'wave';
export const screen = { width: lord.screen.width, height: lord.screen.height, displays: [], mirror: false };
// Displays (docs/DISPLAYS.md): the desktop is one logical space (screen.width × height) and every
// display shows a rectangle of it: { id, name, x, y, w, h, scale, main }. The menu bar and the Dock
// go on the main one; windows can be on any display or span two.
function readDisplays() {
  const d = lord.screen.displays;
  screen.displays = Array.isArray(d) && d.length ? d.map((x) => ({ ...x }))
    : [{ id: 0, name: '', x: 0, y: 0, w: screen.width, h: screen.height, scale: 100, main: true }];
  screen.mirror = !!lord.screen.mirror;
}
readDisplays();
export const displays = () => screen.displays;
export const mainDisplay = () => screen.displays.find((d) => d.main) || screen.displays[0];
// The display containing a point (else the nearest one).
export function displayAt(x, y) {
  let best = null, dist = Infinity;
  for (const d of screen.displays) {
    const dx = Math.max(d.x - x, 0, x - (d.x + d.w - 1)), dy = Math.max(d.y - y, 0, y - (d.y + d.h - 1));
    const k = dx * dx + dy * dy;
    if (k < dist) { dist = k; best = d; }
  }
  return best || mainDisplay();
}
// System dialogs and panels go on the main display: its box as absolute-position style.
export function mainBox() { const m = mainDisplay(); return { left: m.x, top: m.y, width: m.w, height: m.h }; }
// The display with most of a rectangle (a window spanning two belongs to the one with more of it).
export function displayFor(r) {
  let best = null, area = 0;
  for (const d of screen.displays) {
    const w = Math.min(r.x + r.w, d.x + d.w) - Math.max(r.x, d.x), h = Math.min(r.y + r.h, d.y + d.h) - Math.max(r.y, d.y);
    if (w > 0 && h > 0 && w * h > area) { area = w * h; best = d; }
  }
  return best || displayAt(r.x + r.w / 2, r.y + r.h / 2);
}
// The screen can change size (session viewed from another monitor or from the browser):
// lord-server updates lord.screen and calls __lordScreen.
const screenListeners = new Set();
let rootNode = 0;
export function onScreenChange(fn) { screenListeners.add(fn); return () => screenListeners.delete(fn); }
globalThis.__lordScreen = () => {
  const old = { width: screen.width, height: screen.height, displays: screen.displays, mirror: screen.mirror };
  screen.width = lord.screen.width;
  screen.height = lord.screen.height;
  readDisplays();
  if (rootNode) { lord.setStyle(rootNode, 'width', screen.width); lord.setStyle(rootNode, 'height', screen.height); }
  for (const c of layerNodes.values()) { lord.setStyle(c.id, 'width', screen.width); lord.setStyle(c.id, 'height', screen.height); }
  for (const fn of screenListeners) { try { fn(screen, old); } catch (e) { console.error('pantalla:', e?.message || e); } }
};

// For each instance, a copy of the flattened style that produced inst.style, as [key, value, key,
// value, …] in its own order (a WeakMap, so the instance a ref sees is unchanged). It is kept only
// when every value is a primitive and nothing in inst.style is NaN (null otherwise). A render whose
// flattened style has the same keys, in the same order, with the same values (Object.is) then skips
// normalize and sends nothing: normalize is pure, so it would give a style equal to inst.style and
// applyStyle would send no call. It is a copy, not the props' object, so a style object changed in
// place is still seen; the NaN rule keeps the calls applyStyle repeats because NaN !== NaN (a bad
// '#zz' color).
function flatCopy(flat, style) {
  const out = [];
  for (const k in flat) {
    const v = flat[k];
    if (v !== null && (typeof v === 'object' || typeof v === 'function')) return null;
    out.push(k, v);
  }
  for (const k in style) {
    const v = style[k];
    if (v !== v || (Array.isArray(v) && v.some((x) => x !== x))) return null;
  }
  return out;
}
const flats = new WeakMap();
function sameFlat(copy, flat) {
  if (!copy) return false;
  let i = 0;
  for (const k in flat) {
    if (i >= copy.length || copy[i] !== k || !Object.is(copy[i + 1], flat[k])) return false;
    i += 2;
  }
  return i === copy.length;
}

function applyProps(inst, prev, next) {
  const flat = flatten(next.style);
  if (!sameFlat(flats.get(inst), flat)) {
    const style = normalize(flat);
    applyStyle(inst.id, inst.style, style);
    inst.style = style;
    flats.set(inst, flatCopy(flat, style));
  }
  if (prev.src !== next.src) lord.setProp(inst.id, 'src', next.src ?? null);
  if (prev.session !== next.session) lord.setProp(inst.id, 'session', next.session ?? 0);
  if (prev.surface !== next.surface) lord.setProp(inst.id, 'surface', next.surface ?? 0);
  // <Surface preview>: a live picture of a window shown elsewhere (the app switcher); its size is never the window's
  if (inst.type === 'surface' && !!prev.preview !== !!next.preview) lord.setProp(inst.id, 'preview', !!next.preview);
  if (prev.media !== next.media) lord.setProp(inst.id, 'media', next.media ?? 0);
  // <MediaView crop={[x, y, w, h]}>: only that part of the picture (Machines' apps mode); compared by value
  const pc = prev.crop, nc = next.crop;
  if (pc !== nc && !(Array.isArray(pc) && Array.isArray(nc) && pc.length === 4 && nc.length === 4 && pc.every((v, i) => v === nc[i]))) lord.setProp(inst.id, 'crop', Array.isArray(nc) ? nc : null);
  if (next.wave && JSON.stringify(prev.wave) !== JSON.stringify(next.wave)) lord.setProp(inst.id, 'wave', next.wave);
  // protected: the node (and what's inside) comes out black in screenshots, recordings and remote desktop
  if (!!prev.protected !== !!next.protected) lord.setProp(inst.id, 'protected', !!next.protected);
  // handsDeny: an AI agent never reads, clicks or sees it (Settings → AI → Hands, the theme-trust sheet; docs/HANDS.md);
  // 'person': a person-only surface the person may lend to an agent for one window (docs/HANDS.md "Preparing a window")
  const hd = (v) => (v === 'person' || v === 'never' ? v : !!v);          // 'never': no Hands level opens it
  if (hd(prev.handsDeny) !== hd(next.handsDeny)) lord.setProp(inst.id, 'handsDeny', hd(next.handsDeny));
  // handsFinal: the control does the final step (Restore, Delete, Connect…): never an agent's, even in a lent window;
  // 'auto' only inside a person-only surface
  const hf = (v) => (v === 'auto' ? 'auto' : !!v);
  if (hf(prev.handsFinal) !== hf(next.handsFinal)) lord.setProp(inst.id, 'handsFinal', hf(next.handsFinal));
  // handsFinalWhy: only the reason an agent's press of that final control is refused with ('person-only',
  // 'hidden-from-agent': a launcher's row of an app only the person opens says what open_app says)
  const hw = (v) => (v === 'person-only' || v === 'hidden-from-agent' ? v : '');
  if (hw(prev.handsFinalWhy) !== hw(next.handsFinalWhy)) lord.setProp(inst.id, 'handsFinalWhy', hw(next.handsFinalWhy));
  // handsPopup: a menu that takes the keys while it shows, with no node focused (the context menu, drawn in place): lord-server asks what it holds, a final row too, before an agent's key or text (docs/HANDS.md)
  {
    // 'panel': one of LordOS's own surfaces that is no menu (classified: asked for its marks, not refused whole)
    const was = prev.handsPopup === 'panel' ? 'panel' : !!prev.handsPopup, now = next.handsPopup === 'panel' ? 'panel' : !!next.handsPopup;
    if (was !== now) lord.setProp(inst.id, 'handsPopup', now);
  }
  // handsSelected: the lit row of a search surface, the one its Enter runs: lord-server asks it before an agent's Enter
  if (!!prev.handsSelected !== !!next.handsSelected) lord.setProp(inst.id, 'handsSelected', !!next.handsSelected);
  // cubeTrigger: the shell's own control that opens the desktop cube (its pager, its cube button): a primary press of
  // the person's on it lets lord.cube.open follow (server/src/cube/trigger.h; lord-server checks the press, the node's
  // size and that it isn't inside an app). Without this the prop never reached lord-server and only the keys opened it.
  // 'key': also the person's Enter or Space while it is the only such node shown (a menu row the keyboard highlights).
  const ct = (v) => (v === 'key' ? 'key' : !!v);
  if (ct(prev.cubeTrigger) !== ct(next.cubeTrigger)) lord.setProp(inst.id, 'cubeTrigger', ct(next.cubeTrigger));
  // <Image pixels={{ width, height, data }} />: RGBA canvas (a new object for each frame)
  if (prev.pixels !== next.pixels && next.pixels) lord.setProp(inst.id, 'pixels', next.pixels);
}

function attach(parent, child) {
  child.parent = parent.isContainer ? null : parent;
}

// The tree as lord-server has it, for the keyboard focus to walk for Tab (sdk/focus.js): host is the node or container
// a node hangs from (unlike parent, above, it reaches a layer's container, and it is cleared when React takes the node
// out), first and last its children, prev and next its siblings. A list, so a folder of 5000 rows mounts, sorts and goes in constant time
// per row. A child React moves (appendChild or insertBefore of one already in place) leaves its old spot first.
function link(parent, child, before) {
  unlink(child);
  const after = before && before.host === parent ? before : null;
  child.host = parent;
  child.next = after;
  child.prev = after ? after.prev : parent.last || null;
  if (child.prev) child.prev.next = child; else parent.first = child;
  if (after) after.prev = child; else parent.last = child;
}
function unlink(child) {
  const p = child.host;
  if (!p) return;
  if (child.prev) child.prev.next = child.next; else p.first = child.next;
  if (child.next) child.next.prev = child.prev; else p.last = child.prev;
  child.host = child.prev = child.next = null;
}
const treeLinks = () => ({ host: null, first: null, last: null, prev: null, next: null });

// Priority of the update in progress (React 19 sets it and queries it here).
let updatePriority = NoEventPriority;

// ---- community themes (sdk/themeapi.js, docs/THEMES-GUIDE.md "Community themes") ----
// THEME_OWNED, as the value of the prop lordThemeOwned, marks the props of a node a community theme's View, Text or Image made: lord-server then lets the
// theme restyle that node, and no other (lord.themeOwn, server/src/ui/js_theme.c). The host guard is called before
// every host node is made, with React's fiber: the facade refuses a node the theme's own function rendered itself.
// Neither exists for LordOS's own themes.
export const THEME_OWNED = Symbol('lordos.themeOwned');
let hostGuard = null;
export function setHostGuard(fn) { if (!hostGuard) hostGuard = fn; }
let rootError = null;
export function setRootErrorHandler(fn) { if (!rootError) rootError = fn; }

// The host nodes made since the last commit: those a render React threw away never got a place (resetAfterCommit and
// afterStop, below). And those taken off the screen whose deletion's passive phase (detachDeletedInstance) hasn't run
// yet: a commit stopped before it never destroys them.
const fresh = new Set(), removed = new Set();
export const hostCounts = { unplaced: 0 };

// A render React threw away leaves the nodes it made behind: a transition cut by a more urgent update and started
// again, a render that suspended and is retried, one that threw and is done again, one the watchdog stopped. React
// keeps one render in progress per root and commits only a finished one, and every node of a commit is in place once
// its mutations are done (put in a parent as it was made, appendInitialChild, or by the commit itself). So after a
// commit's mutations, a node made since the last one that hangs from nothing was made by a render React threw away and
// will never touch again. Those under it (appended as they were made) go with it: lord.destroy takes the children,
// and each is marked deleted and taken off the event registry. Nothing placed, nor already deleted, is touched.
function dropUnplaced() {
  for (const inst of fresh) {
    if (inst.host || inst.deleted) continue;
    const forget = (n) => { for (let c = n.first; c; c = c.next) forget(c); unregister(n); n.deleted = true; fresh.delete(n); };
    forget(inst);
    hostCounts.unplaced++;
    lord.destroy(inst.id);
  }
  fresh.clear();
}

// React takes a node out of its parent only when its fiber is deleted (moves are appendChild or insertBefore of a
// node in place), and only the top host nodes of what is deleted: those under them go with them (lord.destroy takes
// the children). A host node is destroyed at its deletion's passive phase (detachDeletedInstance). A text instance never
// is: React 19 calls detachDeletedInstance for host components only, so a text taken out by itself from a parent that
// stays ({busy && 'Saving…'}, a count, a portal's text) was left detached in lord-server for good, one node more each
// time. It goes here, at once: nothing in React touches it again. In removed (and out of its parent's list) until it is
// gone, so that afterStop destroys it if the watchdog stops the commit between these calls. One already destroyed
// (afterStop's own cleanup, before React's unmount reaches it) is left alone: its id may be another node's by now.
function removeHost(parent, child) {
  if (child.deleted) { unlink(child); return; }
  removed.add(child);
  unlink(child);
  lord.removeChild(parent.id, child.id);
  if (child.type === 'raw') { child.deleted = true; lord.destroy(child.id); removed.delete(child); }
}

// react-reconciler 0.34 host interface (React 19), mutation mode like React Native.
const host = {
  rendererPackageName: '@lordos/runtime',
  rendererVersion: '0.8.4',
  supportsMutation: true,
  supportsPersistence: false,
  supportsHydration: false,
  isPrimaryRenderer: true,
  noTimeout: -1,
  scheduleTimeout: (fn, ms) => setTimeout(fn, ms),
  cancelTimeout: (id) => clearTimeout(id),
  supportsMicrotasks: true,
  // under a community theme, React's render after a state update the theme made is queued untainted (lord.hostMicrotask,
  // server/src/ui/js_theme.c): it is LordOS's code, and a tainted job would have its own nodes' commit refused
  // (true only when it queued it: a test's stand-in lord answers nothing, and the render is queued as usual)
  scheduleMicrotask: (fn) => { if (!(typeof lord.hostMicrotask === 'function' && lord.hostMicrotask(fn) === true)) queueMicrotask(fn); },

  createInstance(type, props, _root, _ctx, fiber) {
    if (hostGuard) hostGuard(type, props, fiber);
    const inst = { id: lord.createNode(type), type, props, style: {}, parent: null, ...treeLinks() };
    if (hostGuard && props.lordThemeOwned === THEME_OWNED) lord.themeOwn(inst.id);
    register(inst);
    fresh.add(inst);
    ops.created++;
    ops.last = inst;
    applyProps(inst, {}, props);
    return inst;
  },
  createTextInstance(text) {
    const inst = { id: lord.createNode('raw'), type: 'raw', props: {}, style: {}, parent: null, text, ...treeLinks() };
    fresh.add(inst);
    lord.setText(inst.id, text);
    return inst;
  },
  appendInitialChild(parent, child) { lord.appendChild(parent.id, child.id); attach(parent, child); link(parent, child); },
  appendChild(parent, child) { lord.appendChild(parent.id, child.id); attach(parent, child); link(parent, child); },
  appendChildToContainer(container, child) { lord.appendChild(container.id, child.id); attach(container, child); link(container, child); layerCount(container, 1); },
  insertBefore(parent, child, before) { lord.insertBefore(parent.id, child.id, before.id); attach(parent, child); link(parent, child, before); },
  insertInContainerBefore(container, child, before) { lord.insertBefore(container.id, child.id, before.id); attach(container, child); link(container, child, before); layerCount(container, 1); },
  removeChild(parent, child) { removeHost(parent, child); },
  removeChildFromContainer(container, child) { removeHost(container, child); layerCount(container, -1); },
  // the focus ring is a child of the node's own: lord.destroy takes it with the node. One already destroyed (afterStop)
  // is left alone: lord-server gives a destroyed node's id to the next one made, so a second lord.destroy could take it
  detachDeletedInstance(inst) { removed.delete(inst); if (inst.deleted) return; unregister(inst); inst.deleted = true; inst.ring = 0; lord.destroy(inst.id); },
  clearContainer() {},

  finalizeInitialChildren: () => false,
  // React 19: no prepareUpdate; commitUpdate receives the type and the old and new props
  commitUpdate(inst, _type, prev, next) { applyProps(inst, prev, next); inst.props = next; ops.updated++; ops.total++; ops.last = inst; },
  commitTextUpdate(inst, _old, text) { inst.text = text; lord.setText(inst.id, text); ops.updated++; },
  resetTextContent() {},
  shouldSetTextContent: () => false,
  hideInstance(inst) { inst.hidden = true; lord.setStyle(inst.id, 'display', 'none'); },
  unhideInstance(inst) { inst.hidden = false; lord.setStyle(inst.id, 'display', inst.style.display ?? 'flex'); },
  hideTextInstance(inst) { inst.hidden = true; lord.setText(inst.id, ''); },
  unhideTextInstance(inst, text) { inst.hidden = false; inst.text = text; lord.setText(inst.id, text); },

  getRootHostContext: () => ({}),
  getChildHostContext: (ctx) => ctx,
  getPublicInstance: (inst) => inst,
  prepareForCommit: () => null,
  resetAfterCommit() { dropUnplaced(); layersCommitted(); for (const fn of commitWatchers) fn(); },
  preparePortalMount() {},
  setCurrentUpdatePriority(p) { updatePriority = p; },
  getCurrentUpdatePriority: () => updatePriority,
  resolveUpdatePriority: () => updatePriority || currentPriority() || DefaultEventPriority,
  resolveEventType: () => null,
  resolveEventTimeStamp: () => -1.1,
  trackSchedulerEvent() {},
  shouldAttemptEagerTransition: () => false,
  requestPostPaintCallback() {},
  // nothing suspends the commit (no stylesheets or images to wait for: they load in C)
  maySuspendCommit: () => false,
  maySuspendCommitOnUpdate: () => false,
  maySuspendCommitInSyncRender: () => false,
  preloadInstance: () => true,
  startSuspendingCommit: () => null,
  suspendInstance() {},
  suspendOnActiveViewTransition() {},
  waitForCommitToBeReady: () => null,
  getSuspendedCommitReason: () => null,
  // forms and <form> transitions (there is no DOM)
  NotPendingTransition: null,
  HostTransitionContext: createContext(null),
  resetFormInstance() {},
  // Fragment refs: an empty object (unused)
  createFragmentInstance: () => ({}),
  updateFragmentInstanceFiber() {},
  commitNewChildToFragmentInstance() {},
  deleteChildFromFragmentInstance() {},
  getInstanceFromNode: () => null,
  beforeActiveInstanceBlur() {},
  afterActiveInstanceBlur() {},
  prepareScopeUpdate() {},
  getInstanceFromScope: () => null,
};

const reconciler = Reconciler(host);

// ---- what is open in the layers that take the keyboard ----
// The search, the app launcher, shell sheets and system prompts (keyring, permissions, the file
// chooser) live in the overlay, modal and system layers (sdk/layers.js), and Screenshots' area
// selection in the capture layer. While any of them shows
// something, the keyboard is LordOS's: no Linux app (Wayland or X11) gets the keys typed into it
// (sdk/wayland.js asks the compositor; docs/PRIVACY.md).
const KEYBOARD_LAYERS = new Set([40, 60, 100, 120]);   // overlay, modal, system, capture
let keyboardBusy = false;
const keyboardWatchers = new Set();
function layerCount(container, d) {
  if (!container.layer) return;
  container.count = Math.max(0, (container.count || 0) + d);
}
// A shell menu that is open (the menu bar's, the Dock's, a right-click's) holds the keyboard too, wherever it lives:
// the popover layer also keeps things that never take keys (desktop widgets, snap targets). Its keys are the menu's,
// Escape included: none reaches a Linux app or a machine's guest (Machines asks wm.hasKeyboard at each key).
let keyboardHolds = 0;
export function holdKeyboard() {
  let held = true;
  keyboardHolds++;
  layersCommitted();
  return () => { if (!held) return; held = false; keyboardHolds--; layersCommitted(); };
}
function layersCommitted() {
  let busy = keyboardHolds > 0;
  if (!busy) for (const [z, c] of layerNodes) if (KEYBOARD_LAYERS.has(z) && c.count > 0) { busy = true; break; }
  if (busy === keyboardBusy) return;
  keyboardBusy = busy;
  for (const fn of keyboardWatchers) { try { fn(busy); } catch (e) { console.error(e); } }
}
export const shellHasKeyboard = () => keyboardBusy;
// The layer in front that takes the keyboard (the capture, system, modal or overlay one, in that order), as long as it
// shows something: Tab goes round its controls instead of the window's (sdk/focus.js). null when none does.
export function keyboardLayer() {
  let top = null;
  for (const [z, c] of layerNodes) if (KEYBOARD_LAYERS.has(z) && c.count > 0 && (!top || z > top.layer)) top = c;
  return top;
}
// After each commit, so something that follows the layout needs no polling. Layout runs later, on the
// next frame: a watcher reads it from a timer of its own, and has to be cheap when it has nothing to do.
const commitWatchers = new Set();
export function onCommit(fn) { commitWatchers.add(fn); return () => commitWatchers.delete(fn); }
export function onShellKeyboard(fn) { keyboardWatchers.add(fn); return () => keyboardWatchers.delete(fn); }

// ---- layers: one stacking order for the whole screen (sdk/layers.js, docs/LAYERS.md) ----
// Each layer is a root node of the screen's size, above the React tree (zIndex > 0) and
// pointerEvents 'box-none' (lord-server never hits the layer itself, only what is in it), so paint
// order and hit testing follow the same order. Content goes in with createPortal.
const layerNodes = new Map();                 // zIndex → container
export function layerContainer(z) {
  if (!rootNode || !(z > 0)) return null;
  let c = layerNodes.get(z);
  if (!c) {
    const id = lord.createNode('view');
    for (const [k, v] of [['position', 'absolute'], ['left', 0], ['top', 0], ['width', screen.width], ['height', screen.height],
      ['pointerEvents', 'box-none'], ['zIndex', z]]) lord.setStyle(id, k, v);
    lord.appendChild(rootNode, id);
    c = { id, isContainer: true, layer: z, count: 0, ...treeLinks() };
    layerNodes.set(z, c);
  }
  return c;
}
// A node tree out of React's sight, straight on the root at zIndex z (not a layer: no content count, never in
// hostRoots, so Hands' reader never sees it): Hands' agent cursor (sdk/handscursor.js), which lord-server moves from C.
// make(el) builds it: el(type, style, parent) → id. Returns the root's id, 0 before render.
export function overlayTree(z, style, make) {
  if (!rootNode) return 0;
  const el = (type, st, parent) => {
    const id = lord.createNode(type);
    applyStyle(id, {}, normalize(st || {}));
    if (parent) lord.appendChild(parent, id);
    return id;
  };
  const root = el('view', { ...style, position: 'absolute', pointerEvents: 'none', zIndex: z });
  make(el, root);
  lord.appendChild(rootNode, root);
  return root;
}

// ---- the keyboard focus ring (sdk/focus.js) ----
// A node of its own, out of React's sight, appended to the focused one: a 2 px line of `color` 1 px outside its box,
// with its corners rounded to follow the node's own (inside the box of a node that clips what it holds, a ScrollView).
// It takes no clicks and moves, scrolls and goes away with the node (lord.destroy takes the children). color null
// removes it.
const RING_WIDTH = 2, RING_GAP = 1;
export function setFocusRing(inst, color) {
  if (!inst || inst.deleted) return;
  if (inst.ring) { lord.destroy(inst.ring); inst.ring = 0; }
  if (!color) return;
  const out = inst.style.overflow === 'hidden' ? 0 : RING_WIDTH + RING_GAP;
  const r = typeof inst.style.borderRadius === 'number' ? inst.style.borderRadius : 0;
  const id = lord.createNode('view');
  applyStyle(id, {}, normalize({ position: 'absolute', left: -out, top: -out, right: -out, bottom: -out, pointerEvents: 'none',
    border: `${RING_WIDTH}px solid ${color}`, borderRadius: r > 0 ? r + out : 3 }));
  lord.appendChild(inst.id, id);
  inst.ring = id;
}

// A portal into a host node: a layer container (above), or a View instance (the window's overlay
// host: events then bubble from the portal's content to that View and up to the window).
export function createPortal(children, container, key = null) {
  return reconciler.createPortal(children, container, null, key);
}

// The host tree as React made it, for Hands' reader (sdk/handsmodel.js, docs/HANDS.md): the theme's root and each layer
// with its zIndex, back to front. Each container's children are first/next (link above); a text instance keeps its text.
let rootContainer = null;
export function hostRoots() {
  const out = rootContainer ? [{ z: 0, node: rootContainer }] : [];
  for (const z of [...layerNodes.keys()].sort((a, b) => a - b)) out.push({ z, node: layerNodes.get(z) });
  return out;
}

// The boundary above the whole tree (runtime/rootguard.js): an error no other boundary caught used to make React
// unmount the root, and the desktop went black for good while everything else ran on (2026-12-06). A LordOS theme
// is mounted again, after a wait that grows while it keeps failing; a community theme is taken off (rootError).
class ShellGuard extends Component {
  constructor(props) {
    super(props);
    this.state = { failed: false };
    this.failures = 0;
    this.mountedAt = Date.now();
    this.timer = null;
  }
  static getDerivedStateFromError() { return { failed: true }; }
  componentDidCatch(error, info) {
    this.failures = nextFailures(this.failures, this.mountedAt, Date.now());
    const what = describeThrown(error), where = shortStack(info);
    if (rootError) {
      console.error(`react: the theme failed and is taken off: ${what}${where ? `\n${where}` : ''}`);
      try { rootError(error); } catch (e) { /* the fallback is lord-server's */ }
      return;
    }
    const wait = retryDelay(this.failures);
    console.error(`react: the shell failed (${this.failures} in a row) and is mounted again in ${wait} ms: ${what}${where ? `\n${where}` : ''}`);
    clearTimeout(this.timer);
    this.timer = setTimeout(() => {
      this.timer = null;
      this.mountedAt = Date.now();
      this.setState({ failed: false });
    }, wait);
  }
  componentWillUnmount() { clearTimeout(this.timer); }
  render() { return this.state.failed ? null : this.props.children; }
}

// ---- after the watchdog stopped a task (server/src/ui/js.c after_stop, server/src/wdog.h) ----
// QuickJS's "interrupted" can't be caught: no catch and no finally of what was stopped ran. React's scheduler kept "a
// task is running" and never ran another, so the desktop drew nothing new until the session restarted (2026-12-06: a
// memory stall of the VM, the clock stood still). lord-server calls this at the main loop's next tick. React and its
// scheduler are put back in order (tools/react-stop-patch.mjs lordAbort, which the theme bundles get): a render cut
// halfway is done again from what is on screen; a commit cut halfway may have left the screen half-changed, so the
// shell is unmounted and mounted again (as ShellGuard does after a render error: the windows, settings and the rest
// live in stores outside React), and what the cut commit had put on screen and React never knew goes with it.
let shellRoot = null, shellElement = null;
export const stopRecoveries = { render: 0, commit: 0, idle: 0 };
function clearHostContainer(c) {
  for (let ch = c.first; ch; ) {
    const next = ch.next;
    lord.removeChild(c.id, ch.id);
    if (!ch.deleted) { unregister(ch); ch.deleted = true; lord.destroy(ch.id); }
    ch.host = ch.prev = ch.next = null;
    ch = next;
  }
  c.first = c.last = null;
  if (c.layer) c.count = 0;
}
function afterStop() {
  resetPriority();
  updatePriority = NoEventPriority;
  if (!shellRoot) return;
  if (typeof reconciler.lordAbort !== 'function') {
    console.error('react: a task was stopped and this bundle has no lordAbort (tools/react-stop-patch.mjs): React may stay stuck');
    return;
  }
  let phase;
  try { phase = reconciler.lordAbort([shellRoot]); } catch (e) { phase = 'commit'; console.error(`react: lordAbort: ${describeThrown(e)}`); }
  stopRecoveries[phase] = (stopRecoveries[phase] || 0) + 1;
  // the nodes the cut render made that never got a place: React has forgotten them (lord.destroy takes their children)
  dropUnplaced();
  if (phase !== 'commit') {
    console.error(`react: the watchdog stopped a task (${phase === 'render' ? 'in a render' : 'outside React\'s work'}): React goes on`);
    return;
  }
  console.error('react: the watchdog stopped a task in a commit: the shell is mounted again');
  try { reconciler.updateContainerSync(null, shellRoot, null, null); reconciler.flushSyncWork(); } catch (e) { console.error(`react: unmounting the cut tree: ${describeThrown(e)}`); }
  try { reconciler.flushPassiveEffects(); } catch (e) { console.error(`react: the cut tree's effects: ${describeThrown(e)}`); }
  for (const inst of removed) if (!inst.host && !inst.deleted) { unregister(inst); inst.deleted = true; lord.destroy(inst.id); }
  removed.clear();
  if (rootContainer) clearHostContainer(rootContainer);
  for (const c of layerNodes.values()) clearHostContainer(c);
  layersCommitted();
  reconciler.updateContainer(shellElement, shellRoot, null, null);
}

export function render(element) {
  wrapTick();
  const rootId = lord.createNode('view');
  rootNode = rootId;
  lord.setStyle(rootId, 'width', screen.width);
  lord.setStyle(rootId, 'height', screen.height);
  lord.setRoot(rootId);
  const container = { id: rootId, isContainer: true, ...treeLinks() };
  rootContainer = container;
  // never an empty line (2026-12-06's read "react (error): "): what was thrown, in words, and where in the tree
  const report = (kind) => (e, info) => {
    const where = shortStack(info);
    console.error(`react (${kind}): ${describeThrown(e)}${where ? `\n${where}` : ''}`);
    if (kind === 'error' && rootError) rootError(e);
  };
  // React 19: uncaught errors, errors caught by a boundary, and recoverable ones, separately
  const root = reconciler.createContainer(container, ConcurrentRoot, null, false, null, 'lord',
    report('error'), report('capturado'), report('recuperable'), null);
  shellRoot = root;
  shellElement = createElement(ShellGuard, null, element);
  globalThis.__lordStopped = afterStop;
  reconciler.updateContainer(shellElement, root, null, null);
  return root;
}

// ---- Minimal SDK for themes (grows in M3) ----

// Formatted clock: React only re-renders when the text changes (e.g. once per minute).
export function useClock(format = (d) => d.toISOString(), intervalMs = 1000) {
  const [text, setText] = useState(() => format(new Date()));
  useEffect(() => {
    const id = setInterval(() => setText(format(new Date())), intervalMs);
    return () => clearInterval(id);
  }, [intervalMs]);
  return text;
}

export function useStats(intervalMs = 2000) {
  const [stats, setStats] = useState(() => lord.stats());
  useEffect(() => {
    const id = setInterval(() => setStats(lord.stats()), intervalMs);
    return () => clearInterval(id);
  }, [intervalMs]);
  return stats;
}

export const system = { version: lord.version };
