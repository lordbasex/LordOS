// traymodel.js — the tray icons of Linux apps without a screen (sdk/trayitems.jsx; lord-server's side is
// server/src/ui/sni.c). Tested by server/tests/tray_model_test.mjs.
//
// An item is what lord-server sends: { id, title, tooltip, status, icon, pix, pw, ph, menu, isMenu }. `icon` is a PNG
// or an SVG of the installed icon themes ('' when the app only sent pixels; sdk/iconsrc.js draws an SVG, a symbolic one
// in the bar's text color) and `pix` goes up with each new pixmap (0: none).

// A Passive item is one the app says needs no place in the bar (a sync client that is idle, for one).
export const trayShown = (item) => !!item && item.status !== 'Passive';

// The letter drawn when the app sent neither an icon name LordOS has nor pixels.
export function trayInitial(item) {
  const s = String((item && (item.title || item.tooltip)) || '').trim();
  return s ? Array.from(s)[0].toUpperCase() : '•';
}

// An item's name where a list names it (Settings → Desktop & Dock → Order of the items, GitHub #311): its title, else
// its tooltip's first line; one line, at most 60 characters; '' when the app gave neither. Never its id: that is the
// number lord-server gave it (ws216 QA: the list showed an item named just "1").
export function trayName(item) {
  const s = String((item && (item.title || item.tooltip)) || '').split('\n')[0].replace(/[\u0000-\u001f\u007f\u200b-\u200f\u202a-\u202e\u2066-\u2069]/g, ' ').replace(/\s+/g, ' ').trim();
  return Array.from(s).slice(0, 60).join('');
}
// ids → { id: name }: each item's own name; one without a name gets `fallback` (a translated "App icon"), and the
// second, third… of those a number after it, so two rows never read the same.
export function trayNames(ids, items, fallback) {
  const out = {};
  let n = 0;
  for (const id of Array.isArray(ids) ? ids : []) {
    const name = trayName(items && items[id]);
    out[id] = name || (++n > 1 ? `${fallback} ${n}` : String(fallback));
  }
  return out;
}

// What the menu says first: the tooltip, or the title.
export const trayHeader = (item) => (item && (item.tooltip || item.title)) || '';

// A layout from lord-server ([{ id, label, enabled, toggle, on, sub } | { sep: true }]) as <ContextMenu> items. The
// SDK's menu opens one level of submenus: a deeper one is laid out inside its parent, under its label as a header.
// Separators at the ends or next to each other are dropped. pick(id) runs when an entry is chosen.
export function trayMenu(entries, pick, depth = 0) {
  const out = [];
  for (const e of Array.isArray(entries) ? entries : []) {
    if (!e || typeof e !== 'object') continue;
    if (e.sep) { if (out.length && out[out.length - 1] !== '-') out.push('-'); continue; }
    const label = String(e.label || '');
    if (Array.isArray(e.sub)) {
      const sub = trayMenu(e.sub, pick, depth + 1);
      if (depth === 0) out.push({ label, disabled: !e.enabled || !sub.length, submenu: sub.length ? sub : undefined });
      else if (sub.length) out.push({ header: label }, ...sub);
      continue;
    }
    out.push({ label, disabled: !e.enabled, checked: !!e.toggle && !!e.on, onClick: () => pick(e.id) });
  }
  while (out.length && out[out.length - 1] === '-') out.pop();
  return out;
}

// Where the menu opens for an item whose box is [x, y, w, h] on display d ({ x, y, w, h }). The menu lives in a frame
// the size of the display, placed from the item's box (an <Overlay> starts there); below the item when the bar is in
// the top half of the display and above it otherwise (<ContextMenu> keeps it inside `bounds`).
export function trayMenuAt(box, d, gap = 4) {
  const [x, y, w, h] = box;
  const below = y + h / 2 < d.y + d.h / 2;
  return {
    frame: { position: 'absolute', left: d.x - x, top: d.y - y, width: d.w, height: d.h, pointerEvents: 'box-none' },
    x: x - d.x,
    y: below ? y - d.y + h + gap : 1e6,
    bounds: { w: d.w, h: below ? d.h : Math.max(0, y - d.y - gap + 4) },
  };
}

// A menu that comes from the app is shown only if it was asked for that item a moment ago: an app that answers late,
// or sends a layout by itself, opens nothing.
export const TRAY_MENU_WAIT = 5000;
export const trayMenuWanted = (asked, id, now) => !!asked && asked.id === id && now - asked.at >= 0 && now - asked.at < TRAY_MENU_WAIT;

// With a menu bar on every display each display draws its own copy of an item, and the menu opens only on the display
// whose copy was clicked: the click records that display's id (trayAsk), the app's layout is kept with it
// (trayMenuShow) and each copy draws the menu only when it is on that display (trayMenuHere). Drawn on every display,
// a press on one copy's rows was a press outside the others, which closed the menu before the click reached the row.
export const trayAsk = (id, display, now) => ({ id, at: now, display: display == null ? null : display });

// The menus to show once the asked-for layout came: only this one, on the display it was asked from.
export const trayMenuShow = (asked, id, items) => ({ [id]: { items: Array.isArray(items) ? items : [], display: asked ? asked.display : null } });

// The app changed the menu while it is shown (lord-server reads it again: "sni-menu" with update: true). Only an open
// menu is updated, on the display it is on; fyne.io/systray's apps build their menu again with new ids at every
// change, so the rows must carry the new ids for a choice to reach the app.
export function trayMenuUpdate(shown, id, items) {
  const m = shown && shown[id];
  if (!m || typeof m !== 'object' || Array.isArray(m)) return shown;
  return { ...shown, [id]: { ...m, items: Array.isArray(items) ? items : [] } };
}

// The layout this item's copy on `display` draws, or null.
export function trayMenuHere(shown, id, display) {
  const m = shown && shown[id];
  if (!m || typeof m !== 'object') return null;
  return m.display === display ? m.items : null;
}
