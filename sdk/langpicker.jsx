// langpicker.jsx — the one language list with a search field (0.8.10): the login screen's language pop-up
// (themes/greeter), the installer's Language and region step (apps/installer, also the first account's start) and
// Settings → Language & Region → Add language… (apps/settings). The rules are langpickermodel.js.
//
// The field has the keys from the start (autoFocus) and filters as you type: a language is found by its own name, its
// English name, its name in the person's language and its code, without regard to case or accents, in any script
// ("rus", "Russian", "Русский" and "ru" all find Русский). ↑ ↓ go through the results (round the list), Page Up and
// Page Down by a page, Home and End to the ends while nothing is typed, Enter picks the highlighted one, Escape clears
// the text and then closes (onClose). Each row shows the native name and, smaller, the English one ("Русский · Russian")
// unless LordOS is already in that language. The highlight follows the pointer, also after the wheel moved the rows
// under a pointer that stayed still (it stayed on the row that had been under it, QA 228).
//
// The text field is the SDK's TextInput (its input method attaches with the keys, ime.attach/detach) without spelling
// or ✨ writing: what is typed stays in this component's state, nothing is saved and nothing else is asked, so it is
// safe on the login screen.
//
// Props:
//   groups       [{ key, title?, items: [{ id, name, english?, local?, right?, disabled? }] }] (one group: a plain list)
//   value        the checked language's id (a ✓ and the first highlighted row), or null
//   uiLang       the language LordOS is in (no English label for it)
//   onPick(id, item)    a row clicked, or Enter
//   onClose()    Escape with nothing typed (optional: without it Escape only clears)
//   placeholder, emptyText   the field's hint and the line shown when nothing matches (the caller's own t() keys)
//   height       the list's height in px (fixed, so the field does not move while results come and go)
//   rowHeight    default 30
//   colors       { text, dim, hover, checked, checkedText, head } (default: the theme's)
//   checkMarks   draw the ✓ column (default true)
//   onQuery(q, how)   told what is typed (Settings forgets the "not translated yet" note); how is 'escape' when Escape
//                cleared it (an Overlay around the list hears that Escape too, and must not close for it)
//   listStyle    more style for the list's box (a border, a background)
import { View, Text, addListener } from '@lordos/runtime';
import { useEffect, useRef, useState } from 'react';
import { useTheme } from './theme.js';
import { ScrollView } from './components.jsx';
import { SearchField } from './controls.jsx';
import { direction } from './i18n.js';
import { buildRows, secondName, stepRow, edgeRow, pageRow, rowAt, offsetToShow, centerOffset, escapeAction, firstActive, pickerKey } from './langpickermodel.js';

export const LANG_HEAD_H = 24;
export const LANG_SEP_H = 9;
export const LANG_PAD = 4;
export const LANG_SEARCH_H = 36;          // the field and the space under it

export function LanguagePicker({ groups, value = null, uiLang, onPick, onClose, placeholder, emptyText, height = 260, rowHeight = 30,
  colors, checkMarks = true, onQuery, autoFocus = true, listStyle }) {
  const t = useTheme();
  const c = { text: t.text, dim: t.textDim, hover: t.hover || 'rgba(127,127,127,0.16)', checked: t.accent, checkedText: '#fff', head: t.textDim, ...(colors || {}) };
  const [q, setQ] = useState('');
  const rows = buildRows(groups, q);
  const dims = { row: rowHeight, head: LANG_HEAD_H, sep: LANG_SEP_H, pad: LANG_PAD };
  const [active, setActive] = useState(() => firstActive(rows, value));
  const scroll = useRef(null);
  // what moved the highlight last: the pointer (the wheel too) or the keys; a scroll made by the keys must not hand
  // the highlight to whatever row is under a pointer that is resting on the list
  const st = useRef({ by: 'key', x: -1, y: -1 });
  st.current.rows = rows;
  st.current.active = active;
  const show = (i) => { const sc = scroll.current; if (sc && i >= 0) sc.scrollTo(offsetToShow(st.current.rows, dims, i, sc.offset(), height)); };
  const move = (i) => { if (i < 0) return; st.current.by = 'key'; setActive(i); show(i); };

  useEffect(() => { scroll.current?.scrollTo(centerOffset(rows, dims, active, height)); }, []);
  useEffect(() => addListener('pointermove', (e) => { if (!e) return; st.current.x = e.x; st.current.y = e.y; }), []);

  const search = (v, how) => {
    setQ(v);
    onQuery?.(v, how);
    const next = buildRows(groups, v);
    const i = v ? edgeRow(next, false) : firstActive(next, value);
    st.current.by = 'key';
    setActive(i);
    scroll.current?.scrollTo(v ? 0 : centerOffset(next, dims, i, height));
  };
  const pick = (i) => { const r = st.current.rows[i]; if (r && r.kind === 'row' && !r.item.disabled) onPick?.(r.item.id, r.item); };
  const perPage = Math.max(1, Math.floor((height - 2 * LANG_PAD) / rowHeight) - 1);
  const onKeyDown = (e) => {
    const act = pickerKey(e, q);
    const { rows: rs, active: a } = st.current;
    if (act === 'next' || act === 'prev') move(stepRow(rs, a, act === 'next' ? 1 : -1));
    else if (act === 'first' || act === 'last') move(edgeRow(rs, act === 'last'));
    else if (act === 'pageDown' || act === 'pageUp') move(pageRow(rs, a, act === 'pageDown' ? 1 : -1, perPage));
    else if (act === 'pick') pick(a >= 0 ? a : edgeRow(rs, false));
    else if (act === 'escape') { if (escapeAction(q) === 'clear') search('', 'escape'); else onClose?.(); }
    else return false;
    return true;
  };
  // the wheel moved the rows under a still pointer: the highlight goes to the row now under it
  const onScroll = (y) => {
    const s = st.current;
    if (s.by !== 'pointer' || !scroll.current?.outer?.current) return;
    let box = null;
    try { box = lord.getLayout(scroll.current.outer.current.id); } catch (e) { box = null; }
    if (!box || s.x < box[0] || s.x >= box[0] + box[2] || s.y < box[1] || s.y >= box[1] + box[3]) return;
    const i = rowAt(s.rows, dims, s.y - box[1] + y);
    if (i !== s.active) setActive(i);
  };
  const lead = (r) => (r.kind === 'row' && checkMarks ? <Text style={{ width: 12, fontSize: 12, color: String(r.item.id) === String(value) ? c.text : 'transparent' }}>✓</Text> : null);
  return (
    <View style={{ gap: LANG_SEARCH_H - 28, direction: direction() }}>
      <SearchField value={q} onChange={search} onKeyDown={onKeyDown} placeholder={placeholder} autoFocus={autoFocus} writing={false} />
      <ScrollView scrollRef={scroll} focusable={false} gutter style={{ height, ...(listStyle || {}) }} contentStyle={{ padding: LANG_PAD }}
        onWheel={(e) => { st.current.by = 'pointer'; if (e && e.x != null) { st.current.x = e.x; st.current.y = e.y; } }} onScroll={onScroll}>
        {rows.map((r, i) => {
          if (r.kind === 'sep') return <View key={r.key} style={{ height: 1, marginVertical: (LANG_SEP_H - 1) / 2, marginHorizontal: 6, backgroundColor: c.dim, opacity: 0.35 }} />;
          if (r.kind === 'head') return <Text key={r.key} style={{ height: LANG_HEAD_H, paddingHorizontal: 8, paddingTop: 8, fontSize: 11, fontWeight: 600, color: c.head, textAlign: 'start' }}>{r.title}</Text>;
          const l = r.item, on = !checkMarks && String(l.id) === String(value), en = secondName(l, uiLang);
          return (
            <View key={r.key} onClick={() => pick(i)} onMouseMove={() => { if (st.current.by !== 'pointer' || st.current.active !== i) { st.current.by = 'pointer'; setActive(i); } }}
              onMouseEnter={() => { st.current.by = 'pointer'; setActive(i); }}
              style={{ height: rowHeight, paddingHorizontal: 10, borderRadius: 7, flexDirection: 'row', alignItems: 'center', gap: 8,
                backgroundColor: on ? c.checked : i === active ? c.hover : 'transparent', opacity: l.disabled ? 0.55 : 1 }}>
              {lead(r)}
              <Text style={{ fontSize: 13, color: on ? c.checkedText : c.text, whiteSpace: 'nowrap', textAlign: 'start' }}>{l.name}</Text>
              {/* the dot on its own, so it stays between the two names in right to left too (an English name is
                  laid out left to right inside an Arabic row) */}
              {en ? (
                <View style={{ flex: 1, minWidth: 0, flexDirection: 'row', alignItems: 'center', gap: 4 }}>
                  <Text style={{ fontSize: 11, color: on ? c.checkedText : c.dim }}>·</Text>
                  <Text style={{ flex: 1, minWidth: 0, fontSize: 11, color: on ? c.checkedText : c.dim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{en}</Text>
                </View>
              ) : <View style={{ flex: 1 }} />}
              {l.right ? <Text style={{ fontSize: 11, color: on ? c.checkedText : c.dim, whiteSpace: 'nowrap' }}>{l.right}</Text> : null}
            </View>
          );
        })}
        {!rows.length ? <Text style={{ padding: 10, fontSize: 13, color: c.dim, textAlign: 'start' }}>{emptyText}</Text> : null}
      </ScrollView>
    </View>
  );
}
