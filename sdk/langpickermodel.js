// langpickermodel.js — the language lists' search and keyboard, with no screen (0.8.10). One rule set for every
// language picker: the login screen's language list (themes/greeter), the installer's Language and region step (also
// the first account's start on a Raspberry Pi) and Settings → Language & Region → Add language… All of them draw
// sdk/langpicker.jsx, which reads these. Tested by server/tests/lang_picker_test.mjs.
//
//   foldText(s)                          lower case, without accents or other combining marks, so "español", "ESPANOL"
//                                        and "Espanol" are the same and "Русский" is found by "русскии"; any script
//   matchRank(lang, query)               how well a language matches what was typed: 0 its code, or a name that is the
//                                        text; 1 a name or the code starting with it; 2 a word of a name starting with
//                                        it; 3 a name containing it; -1 no match. lang: { id, name, english, local }
//                                        (its own name, its English one, the one in the person's language)
//   filterLanguages(list, query)         the languages that match, best first, otherwise in the list's order
//   secondName(lang, uiLang)             the smaller label after the native name: its English name, unless LordOS is in
//                                        that language already or the two are the same
//   buildRows(groups, query)             the rows the list shows: [{ kind: 'head', title } | { kind: 'sep' } |
//                                        { kind: 'row', item }]. groups: [{ key, title?, items }]; while searching,
//                                        the groups without a title become one list in order of match (the login
//                                        screen's English, Español, Português and the others), titled ones stay apart
//   rowIndexes(rows)                     the positions of the rows that can be picked
//   stepRow(rows, active, dir)           the next (+1) or previous (-1) of them, round the list; -1 when none
//   edgeRow(rows, end)                   the first one, or the last one
//   pageRow(rows, active, dir, perPage)  one page further, staying inside the list
//   layoutRows(rows, dims)               where each row starts: { tops, total }; dims { row, head, sep, pad }
//   rowAt(rows, dims, y)                 the pickable row at y px from the list's top edge (the content's), or -1
//   offsetToShow(rows, dims, i, offset, view)  the scroll offset that brings row i into sight, moving least
//   escapeAction(query)                  Escape first clears what was typed ('clear'), then closes ('close')
//   firstActive(rows, value)             the highlighted row when the list opens or the search changes: the checked
//                                        language with no search, else the best match
//
// Nothing here reads or keeps anything: the search is the in-memory list only (no file, no history), which matters on
// the login screen, where nobody has signed in yet.

// Combining marks (accents, Cyrillic breve, Devanagari vowel signs) are dropped after the decomposition on both sides,
// so a match never depends on them; ß and the Turkish dotted İ fold to ss and i.
export function foldText(s) {
  return String(s == null ? '' : s).normalize('NFKD').replace(/\p{M}/gu, '').toLowerCase().replace(/ß/g, 'ss').replace(/ı/g, 'i').trim();
}

const words = (s) => s.split(/[\s\-_·.,()/]+/u).filter(Boolean);

export function matchRank(lang, query) {
  const q = foldText(query);
  if (!lang) return -1;
  if (!q) return 3;
  const id = foldText(lang.id), names = [lang.name, lang.english, lang.local].map(foldText).filter(Boolean);
  if (id === q || id.split('-')[0] === q || names.some((n) => n === q)) return 0;
  if (id.startsWith(q) || names.some((n) => n.startsWith(q))) return 1;
  if (names.some((n) => words(n).some((w) => w.startsWith(q)))) return 2;
  if (names.some((n) => n.includes(q) || n.replace(/\s+/g, '').includes(q.replace(/\s+/g, '')))) return 3;
  return -1;
}

export function filterLanguages(list, query) {
  const all = Array.isArray(list) ? list.filter(Boolean) : [];
  if (!foldText(query)) return all.slice();
  return all.map((l, i) => ({ l, i, r: matchRank(l, query) })).filter((x) => x.r >= 0)
    .sort((a, b) => a.r - b.r || a.i - b.i).map((x) => x.l);
}

export function secondName(lang, uiLang) {
  if (!lang || !lang.english) return '';
  if (uiLang && (lang.id === uiLang || String(uiLang).split('-')[0] === lang.id)) return '';
  return foldText(lang.english) === foldText(lang.name) ? '' : String(lang.english);
}

export function buildRows(groups, query) {
  const list = (Array.isArray(groups) ? groups : []).filter((g) => g && Array.isArray(g.items));
  const searching = !!foldText(query);
  const rows = [];
  let shown = 0;
  const put = (g, items) => {
    if (!items.length) return;
    if (g.title) rows.push({ kind: 'head', title: g.title, key: `h:${g.key ?? shown}` });
    else if (shown) rows.push({ kind: 'sep', key: `s:${g.key ?? shown}` });
    for (const item of items) rows.push({ kind: 'row', item, key: String(item.id) });
    shown++;
  };
  if (!searching) { for (const g of list) put(g, g.items); return rows; }
  let merged = false;
  for (const g of list) {
    if (g.title) { put(g, filterLanguages(g.items, query)); continue; }
    if (merged) continue;
    merged = true;
    put({ key: g.key }, filterLanguages(list.filter((x) => !x.title).flatMap((x) => x.items), query));
  }
  return rows;
}

const pickable = (r) => !!r && r.kind === 'row' && !(r.item && r.item.disabled);
export const rowIndexes = (rows) => (rows || []).map((r, i) => (pickable(r) ? i : -1)).filter((i) => i >= 0);

export function stepRow(rows, active, dir) {
  const ix = rowIndexes(rows);
  if (!ix.length) return -1;
  const at = ix.indexOf(active);
  if (at < 0) return dir > 0 ? ix[0] : ix[ix.length - 1];
  return ix[(at + (dir > 0 ? 1 : ix.length - 1)) % ix.length];
}

export function edgeRow(rows, end = false) {
  const ix = rowIndexes(rows);
  return ix.length ? ix[end ? ix.length - 1 : 0] : -1;
}

export function pageRow(rows, active, dir, perPage) {
  const ix = rowIndexes(rows);
  if (!ix.length) return -1;
  const at = ix.indexOf(active);
  if (at < 0) return dir > 0 ? ix[0] : ix[ix.length - 1];
  const step = Math.max(1, Math.floor(Number(perPage) || 1));
  return ix[Math.max(0, Math.min(ix.length - 1, at + (dir > 0 ? step : -step)))];
}

const heightOf = (r, d) => (r.kind === 'head' ? d.head : r.kind === 'sep' ? d.sep : d.row);

export function layoutRows(rows, dims) {
  const d = { row: 30, head: 24, sep: 9, pad: 0, ...(dims || {}) };
  const tops = [];
  let y = d.pad;
  for (const r of rows || []) { tops.push(y); y += heightOf(r, d); }
  return { tops, total: y + d.pad };
}

export function rowAt(rows, dims, y) {
  const d = { row: 30, head: 24, sep: 9, pad: 0, ...(dims || {}) };
  const { tops } = layoutRows(rows, d);
  const list = rows || [];
  for (let i = 0; i < list.length; i++) {
    if (y >= tops[i] && y < tops[i] + heightOf(list[i], d)) return pickable(list[i]) ? i : -1;
  }
  return -1;
}

// The first pickable row and the last bring the list's padding (and a header above the first) with them, so the list
// rests at its very top or end.
export function offsetToShow(rows, dims, i, offset, view) {
  const d = { row: 30, head: 24, sep: 9, pad: 0, ...(dims || {}) };
  const { tops, total } = layoutRows(rows, d);
  const max = Math.max(0, total - view);
  const cur = Math.max(0, Math.min(max, Number(offset) || 0));
  const list = rows || [];
  if (!(i >= 0 && i < list.length)) return cur;
  const ix = rowIndexes(list);
  const top = i === ix[0] ? 0 : list[i - 1] && list[i - 1].kind === 'head' ? tops[i - 1] : tops[i];
  const bottom = i === ix[ix.length - 1] ? total : tops[i] + heightOf(list[i], d);
  if (top < cur) return Math.max(0, top);
  if (bottom > cur + view) return Math.min(max, bottom - view);
  return cur;
}

// The offset a list opens at: the row in the middle of the view (0 when everything fits).
export function centerOffset(rows, dims, i, view) {
  const d = { row: 30, head: 24, sep: 9, pad: 0, ...(dims || {}) };
  const { tops, total } = layoutRows(rows, d);
  const max = Math.max(0, total - view);
  if (!max || !(i >= 0 && i < (rows || []).length)) return 0;
  return Math.max(0, Math.min(max, Math.round(tops[i] + heightOf(rows[i], d) / 2 - view / 2)));
}

export const escapeAction = (query) => (String(query || '') ? 'clear' : 'close');

export function firstActive(rows, value) {
  const list = rows || [];
  if (value != null) {
    const i = list.findIndex((r) => pickable(r) && String(r.item.id) === String(value));
    if (i >= 0) return i;
  }
  return edgeRow(list, false);
}

// What a key does in the search field of a list: 'next', 'prev', 'first', 'last', 'pageDown', 'pageUp', 'pick',
// 'escape' or null (the field's own: typing, the caret, Backspace). Home and End stay the field's while something is
// typed, so the caret can still go to the start of the text.
export function pickerKey(e, query) {
  const k = e && e.key;
  if (!k || (e.ctrl || e.alt || e.meta)) return null;
  if (k === 'ArrowDown') return 'next';
  if (k === 'ArrowUp') return 'prev';
  if (k === 'PageDown') return 'pageDown';
  if (k === 'PageUp') return 'pageUp';
  if ((k === 'Home' || k === 'End') && !String(query || '')) return k === 'Home' ? 'first' : 'last';
  if (k === 'Enter' || k === 'KP_Enter') return 'pick';
  if (k === 'Escape') return 'escape';
  return null;
}
