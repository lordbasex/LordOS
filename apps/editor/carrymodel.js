// carrymodel.js — the Text Editor's tabs across a theme switch (QA Round 12 TL-1; sdk/themecarrymodel.js). A switch
// discards the JS context, and the editor used to come back with one empty "Untitled": its unsaved text was gone.
// Now the window hands its tabs to themes.use (wm.setUnsavedWork carry) and takes them back in the new theme
// (takeCarried): each tab's path, language, indentation and cursor, and the text of the ones that aren't saved (a
// changed file, an Untitled with something in it), which come back still unsaved. A saved tab is opened from its file
// again. Pure logic: what is written and what is accepted back.

export const CARRY_TABS_MAX = 64;
const FORMAT = 1;

const num = (v) => (Number.isInteger(v) && v >= 0 && v < 1e9 ? v : 0);

// tabs: [{ path, doc: { text(), dirty, cursors }, langId, tabSize, useTabs }]; activeId: the tab in front's id;
// root: the project folder (relative to the home, '' or null) → the window's state, or null when there is nothing
// worth carrying (one empty Untitled).
export function tabsToCarry(tabs, activeId, root) {
  const list = (Array.isArray(tabs) ? tabs : []).slice(0, CARRY_TABS_MAX);
  const out = [];
  let active = 0;
  for (const tb of list) {
    if (!tb || !tb.doc) continue;
    const text = tb.doc.text();
    const dirty = !!tb.doc.dirty;
    const path = typeof tb.path === 'string' && tb.path ? tb.path : null;
    if (!path && !dirty && text === '') continue;        // an empty Untitled: the editor opens one by itself
    const k = tb.doc.cursors && tb.doc.cursors[tb.doc.cursors.length - 1];
    const e = { path, dirty, langId: typeof tb.langId === 'string' ? tb.langId : '', tabSize: num(tb.tabSize) || 2, useTabs: !!tb.useTabs,
      cur: { l: num(k && k.l), c: num(k && k.c) } };
    if (dirty || !path) e.text = text;
    if (tb.id === activeId) active = out.length;
    out.push(e);
  }
  if (!out.length) return null;
  return { format: FORMAT, active, root: typeof root === 'string' ? root : null, tabs: out };
}

// A carried state → { active, root, tabs: [{ path, text (null: read the file), dirty, langId, tabSize, useTabs, cur }] },
// or null for anything that isn't one.
export function carryToTabs(s) {
  if (!s || typeof s !== 'object' || s.format !== FORMAT || !Array.isArray(s.tabs)) return null;
  const tabs = [];
  for (const e of s.tabs.slice(0, CARRY_TABS_MAX)) {
    if (!e || typeof e !== 'object') continue;
    const path = typeof e.path === 'string' && e.path.startsWith('/') && !e.path.includes('\u0000') ? e.path : null;
    const text = typeof e.text === 'string' ? e.text : null;
    if (!path && text == null) continue;
    tabs.push({ path, text, dirty: e.dirty === true && text != null, langId: typeof e.langId === 'string' ? e.langId.slice(0, 40) : '',
      tabSize: Number.isInteger(e.tabSize) && e.tabSize >= 1 && e.tabSize <= 16 ? e.tabSize : 2, useTabs: e.useTabs === true,
      cur: { l: num(e.cur && e.cur.l), c: num(e.cur && e.cur.c) } });
  }
  if (!tabs.length) return null;
  const active = Number.isInteger(s.active) && s.active >= 0 && s.active < tabs.length ? s.active : 0;
  return { active, root: typeof s.root === 'string' && !s.root.includes('\u0000') ? s.root : null, tabs };
}
