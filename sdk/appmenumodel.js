// App menus of X11 Linux apps without a screen (sdk/appmenu.js): a com.canonical.dbusmenu layout as the menu bar's
// menus. Tested by server/tests/appmenu_model_test.mjs.

// The layout's entries (server/src/ui/snimodel.c sni_menu_json) as the SDK's menu rows: the first level is a menu of
// the bar, the next one its rows, a submenu below a row opens beside it, and anything deeper shows as a header with its
// rows under it (the bar's menus open one submenu level). pick(id) is called with the entry chosen.
export function appMenuRows(entries, pick, depth = 0) {
  const out = [];
  for (const e of Array.isArray(entries) ? entries : []) {
    if (!e || typeof e !== 'object') continue;
    if (e.sep) { if (out.length && out[out.length - 1] !== '-') out.push('-'); continue; }
    const label = String(e.label || '');
    if (Array.isArray(e.sub)) {
      const sub = appMenuRows(e.sub, pick, depth + 1);
      if (depth === 0) out.push({ label, disabled: !e.enabled || !sub.length, submenu: sub.length ? sub : undefined });
      else if (sub.length) out.push({ header: label }, ...sub);
      continue;
    }
    const row = { label, disabled: !e.enabled, checked: !!e.toggle && !!e.on, onClick: () => pick(e.id) };
    if (typeof e.hint === 'string' && e.hint) row.hint = e.hint;
    out.push(row);
  }
  while (out.length && out[out.length - 1] === '-') out.pop();
  return out;
}

// The bar's menus from the layout: each entry of the root with a submenu is one menu (File, Edit, View…); an entry of
// the root without one has no place in a bar and is left out, and so is a menu with nothing in it.
export function appMenuGroups(items, pick) {
  const groups = [];
  for (const e of Array.isArray(items) ? items : []) {
    if (!e || typeof e !== 'object' || e.sep || !Array.isArray(e.sub)) continue;
    const rows = appMenuRows(e.sub, pick);
    if (rows.length) groups.push({ label: String(e.label || ''), items: rows });
  }
  return groups;
}

// The LordOS window of an "appmenu" event's window (wl.c surface), as sdk/wayland.js names Linux windows.
export const appMenuWindowId = (win) => `linux#${win}`;
