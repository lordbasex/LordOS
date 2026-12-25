// lists.jsx — a List and a Table whose rows are chosen with the pointer and the keyboard, as in the desktop's own
// lists (docs/DESIGN.md, "Keyboard focus"). The rules are in sdk/listmodel.js.
//
// The selection belongs to the app: selection is the array of the selected rows' keys and onSelectionChange(keys,
// { lead }) gets the new one. A press selects a row; with multiple, Shift and a press select a range from the last
// row pressed and Ctrl (⌘) and a press add a row or take it out. The list is one Tab stop (sdk/focus.js), and a press
// on a row gives it the keys too (without the ring): ↑ ↓ move,
// Home and End go to the ends and Page Up and Page Down a view at a time; with Shift they extend the range, Ctrl+A
// selects every row, Ctrl (⌘) and an arrow move only the outlined lead row and Ctrl+Space toggles it. Typing a name
// goes to the next row whose text starts with it (type-to-find). Enter and a double click call onActivate(row).
// The row the keys move to comes into sight inside a ScrollView. The columns of a Table and the rows' contents follow
// the reading direction (a row is laid out from the right in right to left).
import { View, Text } from '@lordos/runtime';
import { memo, useEffect, useRef, useState } from 'react';
import { useTheme } from './theme.js';
import { useAppWindow } from './components.jsx';
import { wm } from './windows.js';
import { revealNode, focusRingColor, keyFocused, onFocusMove } from './focus.js';
import { typeAhead, TYPE_MS } from './menunav.js';
import { NO_SELECTION, clickSelect, keySelect, findSelect, findChar, keepShown } from './listmodel.js';

const shown = (v) => typeof v === 'string' || typeof v === 'number';

// The keys, the pointer and the anchor of one list. rows: the data; keyOf(row, i) its key; textOf(row) its text for
// type-to-find.
function useSelection({ rows, keyOf, textOf, selection, onSelectionChange, multiple, onActivate, rowHeight, box, onRevealRow }) {
  const { id: winId } = useAppWindow();
  const keys = rows.map((r, i) => String(keyOf(r, i)));
  const sel = useRef(NO_SELECTION);
  // the app's selection, with the anchor and the lead kept here between renders
  const given = (selection || []).map(String);
  const kept = keepShown(sel.current, keys);
  if (given.join('\n') !== kept.selected.join('\n')) {
    sel.current = { selected: keys.filter((k) => given.includes(k)), anchor: given.includes(kept.anchor) ? kept.anchor : given[0] ?? null, lead: given.includes(kept.lead) ? kept.lead : given[given.length - 1] ?? null };
  } else sel.current = kept;
  const typed = useRef(null);
  const nodes = useRef(new Map());
  const [focused, setFocused] = useState(false);     // the keyboard focus is on it, with its ring
  useEffect(() => onFocusMove(() => setFocused(!!box.current && keyFocused() === box.current)), []);
  const latest = useRef(null);
  latest.current = { rows, keys, onSelectionChange, onActivate, multiple, textOf, onRevealRow };
  const [, force] = useState(0);

  const apply = (next, reveal) => {
    if (!next || next === sel.current) return;
    const changed = next.selected.join('\n') !== sel.current.selected.join('\n');
    sel.current = next;
    if (changed) latest.current.onSelectionChange?.(next.selected, { lead: next.lead });
    else force((n) => n + 1);
    if (!reveal) return;
    // a row not drawn (a windowed Table: out of sight) is brought into sight by its place
    const n = nodes.current.get(next.lead), i = latest.current.keys.indexOf(next.lead);
    if (n || !latest.current.onRevealRow || i < 0) revealNode(n);
    else latest.current.onRevealRow(i);
  };

  // the rows that fit in the view (Page Up and Page Down): the list's own box, or the window's when the list is taller
  const page = () => {
    let h = 0;
    try { h = lord.getLayout(box.current.id)[3]; } catch (e) { /* not laid out */ }
    const f = wm.get(winId);
    if (f && f.h > 0) h = h > 0 ? Math.min(h, f.h) : f.h;
    return Math.max(1, Math.floor((h || rowHeight * 10) / rowHeight) - 1);
  };

  const onKeyDown = (e) => {
    const { keys: ks, rows: rs, textOf: tx } = latest.current;
    if (!ks.length) return false;
    const now = Date.now();
    const searching = !!typed.current && now - typed.current.at < TYPE_MS;
    const ch = findChar(e, searching);
    if (ch) {
      typed.current = typeAhead(searching ? typed.current : null, ch, now);
      const next = findSelect(sel.current, ks, rs.map((r) => (tx ? tx(r) : '')), typed.current.buf);
      if (next) apply(next, true);
      return true;
    }
    if (e.key === 'Enter' && !e.ctrl && !e.meta && !e.alt) {
      const i = ks.indexOf(sel.current.lead);
      if (i < 0 || !latest.current.onActivate) return false;
      latest.current.onActivate(rs[i]);
      return true;
    }
    const next = keySelect(e, sel.current, ks, { multiple: latest.current.multiple, page: page() });
    if (!next) return false;
    typed.current = null;
    apply(next, true);
    return true;
  };

  const rowProps = (row, i) => {
    const key = keys[i];
    return {
      ref: (n) => { if (n) nodes.current.set(key, n); else nodes.current.delete(key); },
      onMouseDown: (e) => {
        if (e.button) return;
        typed.current = null;
        apply(clickSelect(sel.current, latest.current.keys, key, { shift: e.shift, toggle: e.ctrl || e.meta, multiple: latest.current.multiple }), false);
      },
      onDoubleClick: () => latest.current.onActivate?.(row),
    };
  };
  const isSelected = (i) => sel.current.selected.includes(keys[i]);
  const isLead = (i) => focused && multiple && sel.current.lead === keys[i];
  return { onKeyDown, rowProps, isSelected, isLead };
}

// The colors of a row: the accent with white text when selected (a light fill with the 'indicator' selection token),
// a faint stripe on every other row.
function rowColors(t, on, i, striped) {
  const light = t.selection === 'indicator';
  const bg = on ? (light ? (t.mode === 'dark' ? 'rgba(255,255,255,0.12)' : 'rgba(0,0,0,0.08)') : t.accent) : striped && i % 2 ? t.hover : 'transparent';
  return { bg, fg: on && !light ? '#fff' : t.text, dim: on && !light ? 'rgba(255,255,255,0.82)' : t.textDim };
}

// The lead row of a multiple selection, outlined in the focus ring's color while the list has the keyboard focus.
const leadEdge = (t, on) => (on ? { border: `1px solid ${focusRingColor(t)}` } : null);

// A list of rows. items: the data; itemKey(item, i) its key (the index if left out); renderItem(item, { selected,
// lead, color, dim }) draws one (the text of textOf(item) if left out); textOf(item): its text for type-to-find.
// rowHeight: 26 by default; striped: a stripe on every other row. onContextMenu(item, e) on a right click (the row is
// selected first, unless it already is). focusable (default true): a Tab stop.
export function List({ items, itemKey = (it, i) => i, renderItem, textOf, selection, onSelectionChange, multiple = false, onActivate,
  onContextMenu, rowHeight = 26, striped = false, focusable = true, style }) {
  const t = useTheme();
  const box = useRef(null);
  const text = textOf || ((it) => (shown(it) ? String(it) : ''));
  const s = useSelection({ rows: items, keyOf: itemKey, textOf: text, selection, onSelectionChange, multiple, onActivate, rowHeight, box });
  return (
    <View ref={box} focusable={focusable && items.length > 0} focusOnPress onKeyDown={s.onKeyDown}
      style={[{ borderRadius: t.controlRadiusSmall }, style]}>
      {items.map((it, i) => {
        const on = s.isSelected(i);
        const c = rowColors(t, on, i, striped);
        const rp = s.rowProps(it, i);
        return (
          <View key={String(itemKey(it, i))} {...rp} onContextMenu={onContextMenu ? (e) => { if (!on) rp.onMouseDown({ button: 0 }); onContextMenu(it, e); } : undefined}
            style={{ height: rowHeight, paddingHorizontal: 8, flexDirection: 'row', alignItems: 'center', gap: 6, borderRadius: t.controlRadiusSmall,
              backgroundColor: c.bg, ...leadEdge(t, s.isLead(i)) }}>
            {renderItem ? renderItem(it, { selected: on, lead: s.isLead(i), color: c.fg, dim: c.dim })
              : <Text style={{ flex: 1, fontSize: 13, color: c.fg, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{text(it)}</Text>}
          </View>
        );
      })}
    </View>
  );
}

// A column's box: the flexible one stretches; fixed-width ones keep their width.
const colBox = (c) => (c.flex ? { flex: c.flex, minWidth: 0 } : { width: c.width, flexShrink: 0 });

// A table: a header row and the rows. columns: [{ key, label, flex | width, num (a number: at the end edge), sort
// (the header sorts it), dim (dimmer text) }]; rows: the data; rowKey(row, i) its key; renderCell(row, column,
// { selected, color, dim }) draws one cell: a string or a number (drawn as text), or an element. sort ({ key, dir })
// and onSort(key): the header of a sortable column sorts by it. textOf(row): its text for type-to-find (the first
// column's text if left out). onRowEnter(row, e) and onRowLeave(row): the pointer comes onto a row and leaves it (a
// row's hover summary). rowStyle(row): more style for a row (a greyed one). The rest as a List. The columns follow the
// reading direction.
// (0.8.9.6) A long table draws only the rows in sight: sight { top, height } is the part of the table on screen, in
// pixels from its top edge (the ScrollView it is in tells its offset, onScroll), and only those rows, OVERSCAN more on
// each side, are drawn, with empty space of the others' height around them (opening a group of 300 processes in
// Monitor drew all of them at once and froze the desktop for a second). onRevealRow(i): the keys moved the selection
// to row i, which isn't drawn: scroll it into sight. rowSig(row): a text that changes whenever the row's drawing
// changes; with it a row whose text, selection and stripe are the same isn't drawn again. (0.8.10.5) And of a row that is
// drawn again, only the cells that changed: a string or a number compares by itself, an element by cellSig(row, column,
// { selected }), a text as rowSig's for that cell (without one, or null, the element is always drawn again). With a sight a
// row's component goes on to another row when its own leaves, so cellSig names everything the element's handlers use too.
export const TABLE_HEAD = 28;
export const OVERSCAN = 6;
export const ROW_BUDGET = 4;
const ROW_CHURN = 10;
// The rows to draw for a sight: [from, to), all of them without one.
export function tableWindow(n, sight, rowHeight, overscan = OVERSCAN) {
  if (!sight || !(sight.height > 0)) return [0, n];
  const from = Math.max(0, Math.floor((sight.top - TABLE_HEAD) / rowHeight) - overscan);
  const to = Math.min(n, Math.ceil((sight.top + sight.height - TABLE_HEAD) / rowHeight) + overscan);
  return from >= to ? [Math.min(from, n), Math.min(from, n)] : [from, to];
}

// One row (id: its key, which a reused row's place changes: its handlers are the row's own), drawn again only when its id, signature, selection, stripe or the columns change (with a rowSig).
const rowSame = (a, b) => a.sig != null && a.sig === b.sig && a.id === b.id && a.on === b.on && a.lead === b.lead && a.odd === b.odd && a.cols === b.cols && a.t === b.t;
const TableRow = memo(function TableRow({ live, r, i, on, lead, t, columns }) {
  const L = live.current;
  const col = rowColors(t, on, i, L.striped);
  const rp = L.s.rowProps(r, i);
  // the cells drawn last time, by column: the same element again is a cell React leaves alone
  const cells = useRef(null);
  if (!cells.current) cells.current = new Map();
  const cellOf = (c) => {
    const box = `${c.width || ''}:${c.flex || ''}:${c.num ? 1 : 0}${c.dim ? 'd' : ''}`;
    const esig = L.cellSig ? L.cellSig(r, c, { selected: on }) : null;
    const old = cells.current.get(c.key);
    const same = old && old.t === t && old.on === on && old.box === box;
    if (same && esig != null && old.esig === esig) return old.el;
    const v = L.renderCell(r, c, { selected: on, color: col.fg, dim: col.dim });
    const plain = shown(v) ? String(v) : null;
    if (same && plain != null && old.plain === plain) return old.el;
    const el = (
      <View key={c.key} style={{ ...colBox(c), flexDirection: 'row', alignItems: 'center', gap: 6, justifyContent: c.num ? 'flex-end' : 'flex-start',
        paddingHorizontal: 6, overflow: 'hidden' }}>
        {plain != null ? <Text style={{ fontSize: 12, color: c.dim ? col.dim : col.fg, whiteSpace: 'nowrap', textAlign: c.num ? 'end' : 'start' }}>{plain}</Text> : v}
      </View>
    );
    cells.current.set(c.key, { el, t, on, box, plain, esig });
    return el;
  };
  return (
    <View {...rp} onContextMenu={L.onContextMenu ? (e) => { if (!on) rp.onMouseDown({ button: 0 }); live.current.onContextMenu(r, e); } : undefined}
      onMouseEnter={L.onRowEnter ? (e) => live.current.onRowEnter(r, e) : undefined} onMouseLeave={L.onRowLeave ? () => live.current.onRowLeave(r) : undefined}
      style={{ flexDirection: 'row', height: L.rowHeight, alignItems: 'center', paddingHorizontal: 10, backgroundColor: col.bg, ...leadEdge(t, lead), ...L.rowStyle?.(r) }}>
      {columns.map(cellOf)}
    </View>
  );
}, (a, b) => rowSame(a, b));

export function Table({ columns, rows, rowKey = (r, i) => i, renderCell, textOf, sort, onSort, selection, onSelectionChange, multiple = false,
  onActivate, onContextMenu, onRowEnter, onRowLeave, rowStyle, rowHeight = 26, striped = true, focusable = true, style, sight, onRevealRow, rowSig, cellSig }) {
  const t = useTheme();
  const box = useRef(null);
  const first = columns[0];
  const text = textOf || ((r) => { const v = first ? renderCell(r, first, {}) : ''; return shown(v) ? String(v) : ''; });
  const s = useSelection({ rows, keyOf: rowKey, textOf: text, selection, onSelectionChange, multiple, onActivate, rowHeight, box, onRevealRow });
  const live = useRef(null);
  live.current = { s, renderCell, cellSig, onContextMenu, onRowEnter, onRowLeave, rowStyle, rowHeight, striped };
  // the columns as one value: a row is drawn again when they change
  const cols = columns.map((c) => `${c.key}:${c.width || ''}:${c.flex || ''}`).join('|');
  const [from, to] = tableWindow(rows.length, sight, rowHeight);
  // With a sight, at most ROW_BUDGET rows not drawn before are drawn per pass, those in sight first; the others wait as
  // empty rows of their height for the next pass (a moment later, after the input queued meanwhile), so opening a long
  // group never holds the screen's thread for more than about a frame.
  const drawn = useRef(new Set());
  const [, nextPass] = useState(0);
  const allow = new Set();
  let waiting = false;
  if (sight) {
    const inSight = (i) => i * rowHeight + TABLE_HEAD >= sight.top - rowHeight && i * rowHeight + TABLE_HEAD <= sight.top + sight.height;
    // a few rows that come as others leave (a list that refreshes itself) take the leaving ones' place at once (slots, below)
    const keys = new Set();
    for (let i = from; i < to; i++) keys.add(String(rowKey(rows[i], i)));
    let come = 0, left = 0;
    for (const k of keys) if (!drawn.current.has(k)) come++;
    for (const k of drawn.current) if (!keys.has(k)) left++;
    let budget = ROW_BUDGET + (come <= ROW_CHURN ? Math.min(come, left) : 0);
    for (const pass of [true, false]) {
      for (let i = from; i < to; i++) {
        const k = String(rowKey(rows[i], i));
        if (allow.has(k) || inSight(i) !== pass) continue;
        if (drawn.current.has(k) || budget-- > 0) allow.add(k); else waiting = true;
      }
    }
  }
  // (0.8.10.5) With a sight, the row of a process that left is the next one's that comes, with only what differs drawn
  // again: sorted by CPU a list has some coming and going every second, and making a row from nothing (35 nodes) was half
  // of what a refresh of Monitor's cost. slots: row key → the React key of its row.
  const slots = useRef({ of: new Map(), made: 0 });
  const slotOf = new Map();
  if (sight) {
    const spare = [];
    for (const [k, id] of slots.current.of) if (allow.has(k)) slotOf.set(k, id); else spare.push(id);
    for (const k of allow) if (!slotOf.has(k)) slotOf.set(k, spare.length ? spare.shift() : `row ${slots.current.made++}`);
  }
  useEffect(() => {
    drawn.current = allow;
    slots.current.of = slotOf;
    if (!waiting) return undefined;
    const id = setTimeout(() => nextPass((n) => n + 1), 0);
    return () => clearTimeout(id);
  });
  const head = t.mode === 'dark' ? 'rgba(255,255,255,0.04)' : 'rgba(0,0,0,0.03)';
  const arrow = (c) => (sort?.key === c.key ? (sort.dir > 0 ? ' ▲' : ' ▼') : '');
  return (
    <View ref={box} focusable={focusable && rows.length > 0} focusOnPress onKeyDown={s.onKeyDown}
      style={[{ borderRadius: t.groupRadius, border: `1px solid ${t.separator}`, overflow: 'hidden', backgroundColor: t.windowBg }, style]}>
      <View style={{ flexDirection: 'row', height: 28, alignItems: 'center', paddingHorizontal: 10, backgroundColor: head }}>
        {columns.map((c) => (
          <View key={c.key} onClick={onSort && c.sort ? () => onSort(c.key) : undefined}
            style={{ ...colBox(c), flexDirection: 'row', justifyContent: c.num ? 'flex-end' : 'flex-start', paddingHorizontal: 6 }}>
            <Text style={{ fontSize: 11, fontWeight: 600, color: sort?.key === c.key ? t.text : t.textDim, whiteSpace: 'nowrap' }}>{c.label}{arrow(c)}</Text>
          </View>
        ))}
      </View>
      {from > 0 ? <View style={{ height: from * rowHeight, flexShrink: 0 }} /> : null}
      {rows.slice(from, to).map((r, k) => {
        const i = from + k;
        const key = String(rowKey(r, i));
        if (sight && !allow.has(key)) return <View key={key} style={{ height: rowHeight, flexShrink: 0 }} />;
        return (
          <TableRow key={sight ? slotOf.get(key) : key} id={key} live={live} r={r} i={i} odd={striped ? i % 2 : 0} on={s.isSelected(i)} lead={s.isLead(i)} t={t}
            columns={columns} cols={cols} sig={rowSig ? rowSig(r) : null} />
        );
      })}
      {to < rows.length ? <View style={{ height: (rows.length - to) * rowHeight, flexShrink: 0 }} /> : null}
    </View>
  );
}
