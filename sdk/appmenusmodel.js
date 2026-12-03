// appmenusmodel.js — an app's menus as the menu bar keeps them (wm.setMenus, sdk/windows.js; pure, tested by
// server/tests/app_menus_model_test.mjs).
//
// An app gives its menus again whenever it draws (apps call wm.setMenus from an effect; Mail's has no dependency list,
// Files' depends on lists it builds on every render), each time with new arrays and new onClick functions. The menu bar
// took every one as a change and drew itself again, whole, on every display: on a desktop with three menu bars that was
// 664 to 824 nodes and about 58 ms of the interface's thread for each (ws216 QA, bug L: a stall line for every action an
// agent took in Mail, and one every 4 s with Files open).
//
// So the bar is told only when what it draws changed:
//
//   menuShape(menus) → a string: the labels, hints, marks, separators and submenus, with every handler (a function
//     under a key named on…: onClick) as one sign (which function it is doesn't change the drawing); any other
//     function (a component to draw) counts by which one it is
//   stableMenus(rec, menus) → { rec, changed }
//     rec.shown: what the menu bar gets. The same object for as long as the shape is the same; its handlers are
//     trampolines that call whatever the app gave last at that place, so a click always runs the newest closure.
//     rec.live: the app's own latest menus. changed: rec.shown is a new object (the store must be told).
//
// The isolated app's side (sendAppMenus) uses the same idea with ids: appMenuPlan gives every handler a slot in a fixed
// walking order, and the ids of the last send are kept while the shape (the slots included) is the same, so the broker
// and the shell hear nothing when nothing they show changed.
const DEPTH = 8;
const ids = new WeakMap();
let idSeq = 1;
const idOf = (o) => { let n = ids.get(o); if (!n) { n = idSeq++; ids.set(o, n); } return n; };
const plain = (v) => {
  if (!v || typeof v !== 'object' || Array.isArray(v)) return false;
  if ('$$typeof' in v) return false;                       // a React element: by identity
  const p = Object.getPrototypeOf(v);
  return p === Object.prototype || p === null;
};

const HANDLER = /^on[A-Z]/;
function shape(v, depth, out, key) {
  if (typeof v === 'function') { out.push(typeof key === 'string' && HANDLER.test(key) ? 'f' : `#${idOf(v)}`); return; }
  if (v === undefined) { out.push('u'); return; }
  if (v === null || typeof v !== 'object') { out.push(JSON.stringify(v) ?? String(v)); return; }
  if (depth >= DEPTH) { out.push(`#${idOf(v)}`); return; }
  if (Array.isArray(v)) {
    out.push('[');
    for (const x of v) { shape(x, depth + 1, out); out.push(','); }
    out.push(']');
    return;
  }
  if (!plain(v)) { out.push(`#${idOf(v)}`); return; }      // anything else (an element, a class instance): which one it is
  out.push('{');
  for (const k of Object.keys(v).sort()) { out.push(JSON.stringify(k), ':'); shape(v[k], depth + 1, out, k); out.push(','); }
  out.push('}');
}
export function menuShape(menus) {
  const out = [];
  shape(menus, 0, out);
  return out.join('');
}

const at = (root, path) => { let v = root; for (const k of path) { if (v === null || v === undefined) return undefined; v = v[k]; } return v; };
function proxied(v, path, rec, depth) {
  if (typeof v === 'function') {
    const key = path[path.length - 1];
    if (!(typeof key === 'string' && HANDLER.test(key))) return v;
    return (...a) => { const f = at(rec.live, path); return typeof f === 'function' ? f(...a) : undefined; };
  }
  if (depth >= DEPTH || v === null || typeof v !== 'object') return v;
  if (Array.isArray(v)) return v.map((x, i) => proxied(x, [...path, i], rec, depth + 1));
  if (!plain(v)) return v;
  const o = {};
  for (const k of Object.keys(v)) o[k] = proxied(v[k], [...path, k], rec, depth + 1);
  return o;
}

export function stableMenus(rec, menus) {
  if (!Array.isArray(menus)) return { rec: null, changed: !!rec || menus !== undefined, shown: menus };
  const sig = menuShape(menus);
  if (rec && rec.sig === sig) { rec.live = menus; return { rec, changed: false, shown: rec.shown }; }
  const next = { sig, live: menus, shown: null };
  next.shown = proxied(menus, [], next, 0);
  return { rec: next, changed: true, shown: next.shown };
}

// The isolated app's menus for the broker: what is sent (labels, hints, marks, each handler's slot) and the handlers by
// slot, in one fixed order (each menu's items, an item before its submenu's).
export function appMenuPlan(menus) {
  const slots = [];
  const slot = (fn) => slots.push(typeof fn === 'function' ? fn : null) - 1;
  const ser = (Array.isArray(menus) ? menus : []).map((g) => ({
    label: g.label,
    items: (g.items || []).map((it) => {
      if (it === '-' || it == null) return '-';
      const s = slot(it.onClick);
      const submenu = it.submenu ? it.submenu.map((x) => (x === '-' ? '-' : { label: x.label, hint: x.hint, disabled: !!x.disabled, checked: !!x.checked, slot: slot(x.onClick) })) : undefined;
      return { label: it.label, hint: it.hint, disabled: !!it.disabled, checked: !!it.checked, slot: s, submenu };
    }),
  }));
  return { ser, slots, key: JSON.stringify(ser) };
}
// the plan as the broker takes it: each slot's id in its place
export function appMenuWire(ser, idOfSlot) {
  const entry = (x) => { if (x === '-') return '-'; const { slot, submenu, ...rest } = x; return { ...rest, id: idOfSlot(slot), submenu: submenu ? submenu.map(entry) : undefined }; };
  return ser.map((g) => ({ label: g.label, items: g.items.map(entry) }));
}
