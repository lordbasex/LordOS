// handsappmodel.js — Hands reads an isolated system app's own UI tree (docs/HANDS.md "Isolated apps"; pure, tested by
// server/tests/hands_app_model_test.mjs). An isolated app (lord-server --app mail) is another process: the session sees
// its window as one surface. The app's own engine holds the same React host tree the shell's reader walks
// (sdk/handsmodel.js), so the app answers the session's questions about its own windows and the session splices the
// answer where the surface is, as lines an AI agent reads and refs it acts on, exactly as for a native window.
//
// Two halves, one file, so the wire format has one definition:
//
//   in the app's process (runtime/app-host.js __lordHandsApp):
//     appAnswer(req, env) → the answer object for { op: 'tree' | 'resolve' | 'setvalue', ord, … }
//       env: { root(ord) → the window's host instance | null, size(ord) → [w, h] | null, box(inst) → [x, y, w, h] | null
//              (window coordinates), refs (makeRefs()), focused(inst) → bool, hit(ord, x, y) → the host instance a pointer
//              there reaches now | null, keyNode() → the node an agent's key would press now (the dialog that owns the
//              keys, else the keyboard focus) | null }
//
//   in the session's shell (sdk/hands.jsx):
//     appEntries(reply, ctx) → walkTree entries for serializeTree / findNodes (handsmodel.js opts.app)
//       ctx: { ox, oy (the desktop point of the window's 0,0), clip ([x, y, w, h] of the surface that shows, desktop),
//              depth (the surface line's depth + 1), win (the session's window id), proxy(ref, flags) → the object the
//              session's refs name }
//
// What the app never says, because the walk is handsmodel.js's own (collectEntries): a handsDeny subtree (true or
// 'person': nothing is ever lent inside an isolated app), a protected node's text, value or children, a secure field's
// value. A control marked final says {final}. What the session never takes on trust: every field of an entry is checked
// again here (a role of the closed list, clean one-line names, known states, finite boxes cut to the surface, counts
// and sizes bounded), so an app that lies only describes its own window, wrongly.
import { collectEntries, clean, own, reachUp, setOpen, openLevel, setterError, personSurface, neverDenied, isProtected, LEAF_ROLES, ROLES, INTERACTIVE } from './handsmodel.js';

export const APP_LIMITS = Object.freeze({
  entries: 1500,          // lines of one window
  bytes: 200 * 1024,      // of one answer (the broker takes at most 256 KiB: sec/broker.h BH_REPLY_MAX)
  name: 80, value: 200,   // characters
  depth: 60,
  ref: 999999999,
});
const STATES = new Set(['disabled', 'checked', 'selected', 'expanded', 'busy', 'mixed', 'unchecked', 'final', 'person-only']);
// row flags: the text field with the keys; final (on it or on a node it is in: lord-server's gate refuses an agent's press
// on any final control under the point, by its coordinates too, HI-1); the keyboard focus or the dialog that owns the
// keys is it or holds it (an agent's Space or Enter there is refused when it is final); inside a person-only surface
const F_FOCUSED = 1, F_FINAL = 2, F_KEY = 4, F_PERSON = 8;
// errors an app may answer (closed words; anything else is 'failed' to the session)
export const APP_ERRORS = new Set(['stale-ref', 'obscured', 'hidden-from-agent', 'password', 'final-action', 'not-editable', 'person-only', 'no-window', 'no-tree', 'too-large', 'bad-request']);

const num = (v) => (typeof v === 'number' && Number.isFinite(v) ? v : null);
const int = (v, lo, hi) => (Number.isInteger(v) && v >= lo && v <= hi ? v : null);
const refNum = (ref) => { const m = /^ref_(\d{1,9})$/.exec(String(ref || '')); return m ? Number(m[1]) : 0; };

// ---- the app's side ----

// n is anc, or inside it
const within = (n, anc) => { for (let p = n, d = 0; p && d < 4096; p = p.parent || p.host || null, d++) if (p === anc) return true; return false; };

function treeAnswer(req, env) {
  const ord = int(req.ord, 0, 1 << 20);
  const root = ord === null ? null : env.root(ord);
  const size = root ? env.size(ord) : null;
  if (!root || !size) return { error: 'no-window' };
  const interactive = req.filter === 'interactive';
  const depth = Math.min(Math.max(1, int(req.depth, 1, APP_LIMITS.depth) || 30), APP_LIMITS.depth);
  const clip = [0, 0, size[0], size[1]];
  let keyNode = null;
  try { keyNode = env.keyNode ? env.keyNode() : null; } catch (err) { keyNode = null; }
  const e = [];
  let bytes = 32, cut = false;
  let deep = false;
  collectEntries([{ node: root, z: 0 }], { box: env.box, depth, clip, onDeep: () => { deep = true; } }, (x) => {
    if (x.role === 'window') return true;                       // the session names the window itself
    if (interactive && !INTERACTIVE.has(x.role) && x.role !== 'protected') return true;
    const b = x.box;
    if (!b || !(b[2] > 0 && b[3] > 0)) return true;
    // final as the gate's walk up counts it too (a roleless final box around a control: walkTree marks only what it
    // names), and person-only for every line of such a surface, not only its first
    const up = x.node && x.node.props ? reachUp(x.node, null, null) : { final: false, person: false };
    // a leaf line (a tab, a button) whose inside the walk doesn't go into: a final control in it (a tab's close button)
    // makes the line final
    // (a hand-made editor's rows are walked as texts already: handsLines; a long document must not make it unclickable)
    const below = LEAF_ROLES.has(x.role) && x.node && x.node.first && !(x.role === 'textarea' && own(x.node.props, 'handsLines') === true)
      ? subtreeFacts(x.node, !!up.person) : null;
    const fin = x.states.includes('final') || !!up.final || !!(below && below.final);
    // a text with no name is no line for the session, but a final or person-only one stays a line for the gate
    const person = !!up.person || !!(below && below.person);
    if (x.role === 'text' && !x.name && !fin && !person) return true;
    const states = x.states.filter((s) => s !== 'final').join(',');
    const flags = (env.focused && env.focused(x.node) ? F_FOCUSED : 0) | (fin ? F_FINAL : 0)
      | (keyNode && within(x.node, keyNode) ? F_KEY : 0) | (person ? F_PERSON : 0);
    const row = [x.depth, x.role, x.name || '', x.value === null || x.value === undefined ? null : String(x.value), states,
      Math.round(b[0]), Math.round(b[1]), Math.round(b[2]), Math.round(b[3]), x.role === 'text' ? 0 : refNum(env.refs.refOf(x.node)), flags];
    const len = JSON.stringify(row).length + 1;
    if (e.length >= APP_LIMITS.entries || bytes + len > APP_LIMITS.bytes) { cut = true; return false; }
    e.push(row);
    bytes += len;
    return true;
  });
  // kf: what an agent's key would press now is final, whether or not it is a line here (scrolled out of sight, deeper
  // than the walk): the keyboard focus itself, or anything in the dialog that owns the keys. Lord-server refuses keys then.
  // deep: the depth limit left something unwalked (lord-server's gate refuses then: a final control could be below it).
  // kf, kp: what an agent's key would press now is final, or in a person-only surface, whether or not it is a line here
  // (scrolled out of sight, below the depth limit, a dialog's whole subtree): lord-server refuses keys then.
  const k = keyFacts(keyNode);
  return { w: Math.round(size[0]), h: Math.round(size[1]), e, cut, deep, kf: k.final, kp: k.person, kn: k.never };
}

// Below a node, its whole subtree unclipped and to any depth: a final control (handsFinal true, or 'auto' inside a
// person-only surface, as the tree's walk counts it) and a person-only surface. Too many nodes: both (fail closed).
function subtreeFacts(n, soft0) {
  let fin = false, person = false, seen = 0;
  const walk = (m, soft) => {
    for (let c = m.first; c && !(fin && person); c = c.next) {
      if (c.type === 'raw') continue;                 // a string: no control, not counted
      if (++seen > 4000) { fin = true; return; }      // too many to look at: final (fail closed)
      const p = c.props || null;
      const s2 = soft || (!!p && personSurface(c));
      if (s2) person = true;
      const f = p ? own(p, 'handsFinal') : undefined;
      if (f === true || (f === 'auto' && s2)) fin = true;
      walk(c, s2);
    }
  };
  walk(n, soft0);
  return { final: fin, person };
}

// The node an agent's key would press (the focused control, or the dialog that owns the keys), walked up as the gate's
// own rule does (reachUp: handsFinal true on it or a node it is in, 'auto' inside a person-only surface) and down its whole
// subtree. never: it is out of reach at every level (protected, handsDeny never, on it or above it).
function keyFacts(k) {
  if (!k || !k.props) return { final: false, person: false, never: false };
  const up = reachUp(k, null, null);
  const down = subtreeFacts(k, !!up.person);
  // never: protected or handsDeny 'never' on it or above it (reachUp's 'never' also means a person-only surface below
  // `full`, which is kp's: walked here on its own, as reachUp walks, stopping at a container)
  let never = false;
  for (let p = k, d = 0; p && d < 4096 && !never; p = p.parent || p.host || null, d++) {
    if (p.props && (isProtected(p) || neverDenied(p))) never = true;
    if (p.isContainer) break;
  }
  const softBelow = up.reach === 'never' && !never;   // a person-only surface (or handsDeny true) closed at this level
  return { final: !!up.final || down.final, person: !!up.person || down.person || softBelow, never };
}

// the node a ref of this app names, when it still lives in that window; else null
function nodeOfRef(req, env) {
  const ord = int(req.ord, 0, 1 << 20);
  const root = ord === null ? null : env.root(ord);
  const r = int(req.ref, 1, APP_LIMITS.ref);
  const n = root && r ? env.refs.nodeOf(`ref_${r}`) : null;
  if (!n || n.type === 'raw' || !within(n, root)) return { ord, root, n: null };
  return { ord, root, n };
}

function secureOf(n) {
  const up = reachUp(n, null, null);
  const st = own(n.props, 'accessibilityState');
  return { never: up.reach !== '', secure: up.reach !== '' || !!(st && own(st, 'secure') === true), final: up.final, person: !!up.person };
}

function resolveAnswer(req, env) {
  const { ord, n } = nodeOfRef(req, env);
  if (!n) return { error: 'stale-ref' };
  const s = secureOf(n);
  if (s.never) return { error: 'hidden-from-agent' };
  const size = env.size(ord);
  const b = env.box(n);
  if (!size || !b) return { error: 'stale-ref' };
  // what of it shows in the window
  const x0 = Math.max(0, b[0]), y0 = Math.max(0, b[1]), x1 = Math.min(size[0], b[0] + b[2]), y1 = Math.min(size[1], b[1] + b[3]);
  if (!(x1 - x0 >= 1 && y1 - y0 >= 1)) return { error: 'obscured' };
  // a pointer at its centre reaches it (or what it holds, or what holds it): not a sheet or a menu over it
  const hit = env.hit ? env.hit(ord, (x0 + x1) / 2, (y0 + y1) / 2) : null;
  if (env.hit && (!hit || !(within(hit, n) || within(n, hit)))) return { error: 'obscured' };
  // what it is, for the audit trail's record of the action (lord-server keeps it, an agent is never given it): the role
  // and the accessible name the tree gives this very node. No name of a secret field, nor of a control in a person-only
  // surface (reached at `full` only): the record holds no name from those.
  const what = describe(n, env, size);
  return { x: Math.round(x0), y: Math.round(y0), w: Math.round(x1 - x0), h: Math.round(y1 - y0), secure: s.secure, final: s.final,
    role: what.role, name: s.secure || s.person ? '' : what.name, person: s.person };
}

// the role and the name the tree's own walk gives a node (collectEntries: the same rules as a read), '' when none
function describe(n, env, size) {
  let got = null;
  try { collectEntries([{ node: n, z: 0 }], { box: env.box, depth: 1, clip: [0, 0, size[0], size[1]] }, (x) => { if (x.node === n) got = x; return false; }); } catch (e) { got = null; }
  const role = got && typeof got.role === 'string' && ROLES.has(got.role) && got.role !== 'window' && got.role !== 'app' && got.role !== 'protected' ? got.role : '';
  return { role, name: role ? clean(typeof got.name === 'string' ? got.name : '', APP_LIMITS.name) : '' };
}

function setValueAnswer(req, env) {
  const { n } = nodeOfRef(req, env);
  if (!n) return { error: 'stale-ref' };
  const s = secureOf(n);
  if (s.never) return { error: 'hidden-from-agent' };
  if (s.secure) return { error: 'password' };
  if (s.final && !openLevel()) return { error: 'final-action' };      // at `full` the final step is the agent's too (hands.c asked first)
  const set = own(n.props, 'handsSetValue');
  if (typeof set !== 'function' || typeof req.value !== 'string' || req.value.length > 2000) return { error: 'not-editable' };
  try { if (set(req.value) === false) return { error: 'not-editable' }; } catch (e) { return { error: setterError(e) }; }
  return { ok: true };
}

export function appAnswer(req, env) {
  if (!req || typeof req !== 'object' || !env) return { error: 'bad-request' };
  // req.open: the agent asking is at Hands level `full` (lord-server says so; an app's person-only surfaces are read and
  // reached then, never its 'never' or protected nodes). Only for this answer.
  setOpen(req.open === true);
  try {
    if (req.op === 'tree') return treeAnswer(req, env);
    if (req.op === 'resolve') return resolveAnswer(req, env);
    if (req.op === 'setvalue') return setValueAnswer(req, env);
  } catch (e) { return { error: 'no-tree' }; } finally { setOpen(false); }
  return { error: 'bad-request' };
}

// ---- the session's side ----

const TEXT_NODE = Object.freeze({ type: 'apptext', app: true, props: Object.freeze({}), deleted: false });

// the answer's text → the object, or null (not JSON, not an object, an error)
export function parseAppReply(text) {
  if (typeof text !== 'string' || text.length > 256 * 1024) return null;
  let r = null;
  try { r = JSON.parse(text); } catch (e) { return null; }
  return r && typeof r === 'object' && !Array.isArray(r) ? r : null;
}

export function appEntries(reply, ctx) {
  if (!reply || typeof reply !== 'object' || reply.error || !Array.isArray(reply.e) || !ctx) return null;
  const ox = num(ctx.ox), oy = num(ctx.oy);
  const clip = Array.isArray(ctx.clip) && ctx.clip.length >= 4 && ctx.clip.every((v) => num(v) !== null) ? ctx.clip : null;
  if (ox === null || oy === null || !clip) return null;
  const d0 = int(ctx.depth, 0, 200) ?? 1;
  const out = [];
  for (const row of reply.e) {
    if (out.length >= APP_LIMITS.entries) break;
    if (!Array.isArray(row) || row.length < 11) continue;
    const depth = int(row[0], 0, APP_LIMITS.depth);
    let role = typeof row[1] === 'string' && ROLES.has(row[1]) ? row[1] : '';
    if (depth === null || !role) continue;
    if (role === 'window' || role === 'app') role = 'group';           // a window is the session's to name; no surfaces inside
    const x = num(row[5]), y = num(row[6]), w = num(row[7]), h = num(row[8]);
    if (x === null || y === null || w === null || h === null || !(w > 0 && h > 0) || Math.abs(x) > 1e6 || Math.abs(y) > 1e6 || w > 1e6 || h > 1e6) continue;
    // where it is on the desktop, cut to what of the app's surface shows
    const bx = Math.max(ox + x, clip[0]), by = Math.max(oy + y, clip[1]);
    const bx1 = Math.min(ox + x + w, clip[0] + clip[2]), by1 = Math.min(oy + y + h, clip[1] + clip[3]);
    if (!(bx1 - bx >= 1 && by1 - by >= 1)) continue;
    const name = clean(typeof row[2] === 'string' ? row[2] : '', APP_LIMITS.name);
    const protectedRole = role === 'protected';
    const value = protectedRole || row[3] === null || row[3] === undefined ? null : clean(typeof row[3] === 'string' ? row[3] : '', APP_LIMITS.value);
    const states = (typeof row[4] === 'string' ? row[4].split(',') : []).filter((s) => STATES.has(s) && s !== 'final').slice(0, 8);
    const flags = int(row[10], 0, 255) ?? 0;
    if (flags & F_FINAL) states.push('final');
    const ref = int(row[9], 0, APP_LIMITS.ref) ?? 0;
    if (role === 'text') { if (!name) continue; out.push({ node: TEXT_NODE, role, name, states: [], value: null, box: [bx, by, bx1 - bx, by1 - by], depth: d0 + depth, win: ctx.win || null }); continue; }
    if (!ref) continue;                                                 // nothing to act on and not a text: not a line
    const node = ctx.proxy(ref, { final: !!(flags & F_FINAL), focused: !!(flags & F_FOCUSED) });
    if (!node) continue;
    out.push({ node, role, name, states, value, box: [bx, by, bx1 - bx, by1 - by], depth: d0 + depth, win: ctx.win || null });
  }
  return out;
}

// The session's stand-ins for an app's nodes: one object per (surface, the app's ref), so the same control keeps the same
// session ref from one read to the next. A stand-in dies with its surface, or when it is the oldest of too many.
export function makeAppProxies(max = 6000) {
  const map = new Map();                 // `${surface id}:${app ref}` → proxy
  return {
    get(surface, ref, flags) {
      if (!surface || surface.deleted || !Number.isInteger(ref) || ref < 1) return null;
      const key = `${surface.id}:${ref}`;
      let p = map.get(key);
      if (p && p.surface !== surface) { p.deleted = true; p = null; }
      if (!p) {
        p = { type: 'appnode', app: true, surface, aref: ref, props: Object.freeze({}), deleted: false, final: false, appFocused: false };
        map.set(key, p);
        if (map.size > max) {
          let drop = Math.ceil(max / 6);
          for (const [k, v] of map) { if (drop-- <= 0) break; v.deleted = true; map.delete(k); }
        }
      } else { map.delete(key); map.set(key, p); }                    // seen again: the newest
      p.final = !!(flags && flags.final);
      p.appFocused = !!(flags && flags.focused);
      return p;
    },
    // a surface was read again: what it no longer shows as focused isn't
    unfocus(surface) { for (const p of map.values()) if (p.surface === surface) p.appFocused = false; },
    prune() { for (const [k, p] of map) if (p.deleted || !p.surface || p.surface.deleted) { p.deleted = true; map.delete(k); } },
    get size() { return map.size; },
  };
}
