// events.js — mouse and keyboard events sent by lord-server, with DOM-style bubbling.
// Props: onNavigate (a mouse's back and forward buttons, #234), onMouseDown, onMouseUp, onClick, onDoubleClick, onContextMenu, onMouseMove,
// onMouseEnter, onMouseLeave, onWheel, onPinch, onSwipe; onMouseDownCapture runs before them, outermost first,
// and nothing inside can stop it (a window comes forward on any press in it, even one a sheet keeps to itself).
// onClick and onDoubleClick carry detail: how many clicks in a row on the same node (1, 2, 3; a fourth starts over),
// so a triple click (detail 3) can select a line; onDoubleClick still fires once, on the second.
// keepFocus on a View: a press inside it is not a click elsewhere: the global 'pointerdown' listeners
// don't hear it, so a text field keeps the focus and an open menu stays (the on-screen keyboard).
import { DiscreteEventPriority, ContinuousEventPriority, DefaultEventPriority } from 'react-reconciler/constants';
import { translate, nativeKey, modifiers } from './keymap.js';

const instances = new Map();          // native id → reconciler instance
// pointerlock: lord.input.lockPointer's motion ({ type: 'lockmove', dx, dy }, once a frame) and its end ({ type: 'lockend',
// why }: 0 asked, 1 ❖Esc or Ctrl+Alt, 2 the node went away, 3 the input did, 4 another lock took its place)
const listeners = { navigate: new Set(), pointermove: new Set(), pointerdown: new Set(), pointerup: new Set(), keydown: new Set(), keyup: new Set(), swipe: new Set(), pinch: new Set(), pointerlock: new Set() };

export const register = (inst) => instances.set(inst.id, inst);
// the instance a native node id belongs to (Hands' reader resolves what the hit test found: sdk/hands.jsx)
export const instanceOf = (id) => instances.get(id) || null;

// ---- for lord-server's stall detector (server/src/ui/js.c) ----
// What React did in the run in progress (index.js counts it) and the node the last pointer event was for. When a run
// took too long, lord-server asks __lordStallWho(what) whose it was: the window (WindowShell's lordWin prop) of that
// node, or of the last node React touched, and how many nodes React made and changed.
export const ops = { created: 0, updated: 0, last: null, total: 0 };   // total: changes since the start (tests)
let lastEventId = 0;
const resetOps = () => { ops.created = 0; ops.updated = 0; ops.last = null; };
function windowOf(inst) {
  for (let n = inst; n; n = n.parent) if (n.props && n.props.lordWin) return String(n.props.lordWin);
  return null;
}
globalThis.__lordReactOps = () => ops.total;
globalThis.__lordStallWho = (what) => {
  const at = what === '__lordEvent' || what === '__lordGesture' ? instances.get(lastEventId) : ops.last;
  const win = (at && windowOf(at)) || (ops.last && windowOf(ops.last));
  // In an isolated app's own process (lord-server --app mail) nothing is the desktop's: its tree has no window frame, so
  // every run read "shell" in the app's log, and Mail's own redraws were taken for the desktop's (QA ws219, L). It says
  // whose process it is: "app mail".
  const own = typeof lord !== 'undefined' && typeof lord.appId === 'string' && /^[A-Za-z0-9._-]{1,64}$/.test(lord.appId) ? `app ${lord.appId}` : 'shell';
  const out = `${win ? `window ${win}` : own}; react made ${ops.created}, changed ${ops.updated}`;
  return out;
};
// a timer tick is a run of its own: the counts start again (the prelude's __lordTick, wrapped once)
export function wrapTick() {
  const tick = globalThis.__lordTick;
  if (typeof tick !== 'function' || tick.__lordWrapped) return;
  const wrapped = (now) => { resetOps(); return tick(now); };
  wrapped.__lordWrapped = true;
  globalThis.__lordTick = wrapped;
}
// only this instance's own entry: an id lord-server has given to a newer node since is that node's
export const unregister = (inst) => { if (instances.get(inst.id) === inst) instances.delete(inst.id); };

// React priority for the event in progress (queried by resolveUpdatePriority): clicks and
// keys are discrete, movement and wheel are continuous; everything else gets the default.
let priority = DefaultEventPriority;
export const currentPriority = () => priority;
// a handler the watchdog stopped skipped run()'s finally (runtime/index.js afterStop)
export const resetPriority = () => { priority = DefaultEventPriority; };

export function addListener(type, fn) {
  listeners[type].add(fn);
  return () => listeners[type].delete(fn);
}

// The shell's shortcut dispatcher (sdk/shortcuts.js): it sees each key first, and a key it takes
// reaches no listener, so one key never fires twice.
let keyFilter = null;
export function setKeyFilter(fn) { keyFilter = fn; }

// The keyboard focus (sdk/focus.js): { before(ev), after(ev) }. before sees each key after the shortcuts and before
// the listeners: the control Tab moved to uses its keys there (Space on a button, an arrow on a slider), and a key it
// takes reaches no listener. after runs once the listeners had the key, unless one of them called ev.preventDefault():
// Tab moves the focus there, so an app that wants Tab for itself (the Terminal sends it to the shell) keeps it.
let keyFocus = null;
export function setKeyFocus(fn) { keyFocus = fn; }

function chainOf(id) {
  const out = [];
  for (let n = instances.get(id); n; n = n.parent) out.push(n);
  return out;
}

function dispatch(chain, name, ev) {
  for (const n of chain) {
    const h = n.props[name];
    if (typeof h === 'function') {
      ev.currentTarget = n;
      h(ev);
      if (ev.stopped) break;
    }
  }
}

function makeEvent(type, target, x, y, button, extra) {
  const m = modifiers();
  return {
    type, x, y, button, target, ...extra,
    mods: m, shift: !!(m & 1), alt: !!(m & 2), ctrl: !!(m & 4), meta: !!(m & 8),
    stopped: false,
    stopPropagation() { this.stopped = true; },
    // Coordinates relative to an instance's box (e.g. ev.local(ev.currentTarget)).
    local(inst) { const [lx, ly] = lord.getLayout(inst.id); return { x: x - lx, y: y - ly }; },
  };
}

let hover = [];
let down = null;
let lastClick = { target: null, time: 0, count: 0 };

function run(p, fn) {
  priority = p;
  try { fn(); } catch (e) { console.error('evento:', e); } finally { priority = DefaultEventPriority; }
}

// A press with the window drag modifier held (❖ or Alt, lord-server's main.c, GitHub #219): fn(win, x, y, button) says
// whether it is that window's move or resize (sdk/moddrag.js). Taken, it reaches no node's handlers and is no click; the
// global 'pointerdown' listeners still hear it (a menu closes, ❖ held for it is not a tap). win: the window id of the
// WindowShell under the press (its lordWin), never a press outside a window.
let modGrab = null;
export function setModGrab(fn) { modGrab = typeof fn === 'function' ? fn : null; }

globalThis.__lordEvent = (type, id, x, y, button) => {
  resetOps();
  lastEventId = id;
  if (type === 'modgrab') {
    const chain = chainOf(id);
    const target = chain[0] || null;
    const win = target ? windowOf(target) : null;
    let took = false;
    run(DiscreteEventPriority, () => {
      took = !!(win && modGrab && modGrab(win, x, y, button) === true);
      if (!took) return;
      down = null;
      for (const fn of listeners.pointerdown) fn(makeEvent('pointerdown', target, x, y, button));
    });
    return took;
  }
  // A mouse's back and forward buttons (3 and 4, issue #159) go to the Linux app under the pointer, not to the
  // desktop's own handlers: most onMouseDown handlers (title bars, buttons, sliders) don't look at ev.button.
  // A native window gets them as a navigation of its own instead (GitHub #234): on the press, onNavigate along the
  // chain under the pointer (bubbling, as a click), then the 'navigate' listeners, with { direction: 'back' |
  // 'forward', win } (win: the window under the pointer, null outside one and in an isolated app's own process).
  if ((type === 'down' || type === 'up') && button > 2) {
    if (type === 'down' && (button === 3 || button === 4)) {
      const chain = chainOf(id);
      const target = chain[0] || null;
      const ev = makeEvent('navigate', target, x, y, button, { direction: button === 3 ? 'back' : 'forward', win: target ? windowOf(target) : null });
      run(DiscreteEventPriority, () => {
        dispatch(chain, 'onNavigate', ev);
        if (!ev.stopped) for (const fn of listeners.navigate) fn(ev);
      });
    }
    return;
  }
  if (type === 'lockmove' || type === 'lockend') {
    const ev = type === 'lockmove' ? { type, node: id, dx: x, dy: y } : { type, node: id, why: x };
    run(type === 'lockmove' ? ContinuousEventPriority : DiscreteEventPriority, () => { for (const fn of listeners.pointerlock) fn(ev); });
    return;
  }
  const chain = chainOf(id);
  const target = chain[0] || null;
  const fire = (set, ev) => { for (const fn of listeners[set]) fn(ev); };
  if (type === 'move') run(ContinuousEventPriority, () => {
    const now = new Set(chain), before = new Set(hover);
    for (const n of hover) if (!now.has(n)) n.props.onMouseLeave?.(makeEvent('mouseleave', n, x, y, 0));
    for (let i = chain.length - 1; i >= 0; i--) {
      const n = chain[i];
      if (!before.has(n)) n.props.onMouseEnter?.(makeEvent('mouseenter', n, x, y, 0));
    }
    hover = chain;
    dispatch(chain, 'onMouseMove', makeEvent('mousemove', target, x, y, 0));
    fire('pointermove', makeEvent('pointermove', target, x, y, 0));
  });
  else if (type === 'down') run(DiscreteEventPriority, () => {
    down = chain;
    for (let i = chain.length - 1; i >= 0; i--) {
      const h = chain[i].props.onMouseDownCapture;
      if (typeof h === 'function') { const ev = makeEvent('mousedown', target, x, y, button); ev.currentTarget = chain[i]; h(ev); }
    }
    dispatch(chain, 'onMouseDown', makeEvent('mousedown', target, x, y, button));
    if (chain.some((n) => n.props.keepFocus)) return;
    fire('pointerdown', makeEvent('pointerdown', target, x, y, button));
  });
  else if (type === 'up') run(DiscreteEventPriority, () => {
    // a press that began in a keepFocus surface which closed meanwhile doesn't release on what was below it
    const stray = down?.some((n) => n.props.keepFocus) && !chain.some((n) => n.props.keepFocus);
    if (!stray) dispatch(chain, 'onMouseUp', makeEvent('mouseup', target, x, y, button));
    fire('pointerup', makeEvent('pointerup', target, x, y, button));
    if (!down) return;
    const pressed = new Set(down);
    const common = chain.filter((n) => pressed.has(n));
    down = null;
    if (button === 2) { dispatch(common, 'onContextMenu', makeEvent('contextmenu', target, x, y, button)); return; }
    if (button !== 0) return;
    const now = lord.now();
    const count = lastClick.target === target && now - lastClick.time < 450 && lastClick.count < 3 ? lastClick.count + 1 : 1;
    lastClick = { target, time: now, count };
    dispatch(common, 'onClick', makeEvent('click', target, x, y, button, { detail: count }));
    if (count === 2) dispatch(common, 'onDoubleClick', makeEvent('dblclick', target, x, y, button, { detail: count }));
  });
  else if (type === 'wheel') run(ContinuousEventPriority, () => {
    dispatch(chain, 'onWheel', makeEvent('wheel', target, x, y, 0, { deltaY: -button * 48, notches: button }));
  });
};

// With libxkbcommon (server/src/keyboard.c) the server already sends the translated key; if no
// XKB layout is loaded only the code and value arrive and keymap.js is used as a fallback.
globalThis.__lordKey = (code, value, key, chr, base, flags) => {
  resetOps();
  const ev = key === undefined ? translate(code, value) : nativeKey(code, value, key, chr, base, flags);
  ev.defaultPrevented = false;
  ev.preventDefault = () => { ev.defaultPrevented = true; };
  // each listener on its own: one that throws doesn't take the key from the others (a text field)
  run(DiscreteEventPriority, () => {
    if (keyFilter) { try { if (keyFilter(ev)) return; } catch (e) { console.error('key filter:', e); } }
    if (keyFocus && ev.down) { try { if (keyFocus.before(ev)) return; } catch (e) { console.error('key focus:', e); } }
    for (const fn of listeners[ev.down ? 'keydown' : 'keyup']) { try { fn(ev); } catch (e) { console.error('key listener:', e); } }
    if (keyFocus && ev.down && !ev.defaultPrevented) { try { keyFocus.after(ev); } catch (e) { console.error('key focus:', e); } }
  });
};

// Touchpad, touchscreen and remote-desktop trackpad (server/src/tp, docs/TRACKPAD.md):
//   scroll: onWheel with deltaX/deltaY in exact pixels, precise: true and phase ('begin', 'update',
//           'end', 'momentum' while it keeps going by inertia, 'momentum-end'). notches counts whole
//           48 px steps (like a wheel) for views that advance one line at a time.
//   pinch:  onPinch({ scale, rotation, x, y, dx, dy, phase }), scale relative to the start.
//   swipe:  onSwipe({ dx, dy, fingers, phase, system }); system = desktop swipe (handled by
//           the SDK with the theme's actions if nobody calls stopPropagation()).
// During a gesture the target stays fixed (the node under the pointer when it started).
const latched = { scroll: null, pinch: null, swipe: null };
let wheelAcc = 0;
globalThis.__lordGesture = (kind, phase, id, x, y, a, b, c, d) => run(ContinuousEventPriority, () => {
  // a wheel (source 1) has no phases: each event goes to the current node
  if (phase === 'begin' || !latched[kind] || (kind === 'scroll' && c === 1)) latched[kind] = chainOf(id);
  const chain = latched[kind];
  const target = chain[0] || null;
  if (kind === 'scroll') {
    if (phase === 'begin') { wheelAcc = 0; return; }
    wheelAcc += b;
    const steps = Math.trunc(wheelAcc / 48);
    wheelAcc -= steps * 48;
    dispatch(chain, 'onWheel', makeEvent('wheel', target, x, y, 0, {
      deltaX: a, deltaY: b, notches: -steps, precise: true, phase, momentum: phase === 'momentum' || phase === 'momentum-end', source: c,
    }));
    if (phase === 'momentum-end' || phase === 'cancel') latched.scroll = null;
  } else if (kind === 'pinch') {
    const ev = makeEvent('pinch', target, x, y, 0, { scale: a, rotation: b, dx: c, dy: d, phase });
    dispatch(chain, 'onPinch', ev);
    if (!ev.stopped) for (const fn of listeners.pinch) fn(ev);
    if (phase === 'end' || phase === 'cancel') latched.pinch = null;
  } else if (kind === 'swipe') {
    const ev = makeEvent('swipe', target, x, y, 0, { dx: a, dy: b, fingers: c, system: !!d, phase });
    dispatch(chain, 'onSwipe', ev);
    if (!ev.stopped) for (const fn of listeners.swipe) fn(ev);
    if (phase === 'end' || phase === 'cancel') latched.swipe = null;
  }
});
