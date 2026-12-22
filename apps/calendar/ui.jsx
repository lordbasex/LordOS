// ui.jsx — small widgets shared by Calendar, Contacts and Reminders (each app keeps its own copy,
// since apps only import from '@lordos/sdk'): popovers drawn above the window, sheets, drop-down
// choices, a multi-line field, date and time fields with a month picker, and color swatches.
import {
  View, Text, useTheme, useStore, createStore, useAppWindow, direction, ScrollView, Button, Hairline, takeTextFocus, releaseTextFocus,
  weekdayName, formatTime, formatDate, t,
  useWindowHeight,
} from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';

export const RED = '#ff3b30';
export const COLORS = ['#ff3b30', '#ff9500', '#ffcc00', '#34c759', '#30b0c7', '#007aff', '#af52de', '#a2845e'];
const pad = (n) => String(n).padStart(2, '0');

// ---- dates ----

export const DAY = 86400000;
export const sod = (d) => { const x = new Date(d); x.setHours(0, 0, 0, 0); return x; };
export const addDays = (d, n) => { const x = new Date(d); x.setDate(x.getDate() + n); return x; };
export const addMonths = (d, n) => new Date(d.getFullYear(), d.getMonth() + n, 1);
export const sameDay = (a, b) => a.getFullYear() === b.getFullYear() && a.getMonth() === b.getMonth() && a.getDate() === b.getDate();
export const startOfWeek = (d) => { const x = sod(d); return addDays(x, -((x.getDay() + 6) % 7)); };   // weeks start on Monday
export const ymd = (d) => `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}`;
export const parseYmd = (s) => { const m = /^(\d{4})-(\d{2})-(\d{2})/.exec(s || ''); return m ? new Date(+m[1], +m[2] - 1, +m[3]) : null; };
export const minutesOf = (d) => d.getHours() * 60 + d.getMinutes();
export const atMinutes = (day, min) => { const x = sod(day); x.setHours(Math.floor(min / 60), min % 60, 0, 0); return x; };
export const monthName = (m) => t(`calendar.month.${m}`);
export const monthYear = (d) => t('calendar.monthYear', { month: monthName(d.getMonth()), year: d.getFullYear() });

// ---- popovers: drawn by <Layers /> (the last child of the app) above everything ----

const layers = createStore([]);            // [{ key, win, node }]
let seq = 0;

export function Popover(props) {
  const { id: win } = useAppWindow();
  const key = useRef(null);
  if (!key.current) key.current = `p${++seq}`;
  useEffect(() => {
    const node = <PopBox {...props} />;
    layers.set((l) => (l.some((x) => x.key === key.current) ? l.map((x) => (x.key === key.current ? { ...x, node } : x)) : [...l, { key: key.current, win, node }]));
  });
  useEffect(() => () => layers.set((l) => l.filter((x) => x.key !== key.current)), []);
  return null;
}

let origin = null;                          // the Layers box: [x, y, w, h]

export function Layers() {
  const { id } = useAppWindow();
  const all = useStore(layers);
  const root = useRef(null);
  const mine = all.filter((x) => x.win === id);
  if (root.current) { try { origin = lord.getLayout(root.current.id); } catch (e) { /* not laid out yet */ } }
  return (
    <>
      <View ref={root} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, pointerEvents: 'none' }} />
      {mine.map((x) => <View key={x.key} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, zIndex: 200 }}>{x.node}</View>)}
    </>
  );
}

function PopBox({ anchor, onClose, width = 240, children, padding = 6 }) {
  const th = useTheme();
  const box = useRef(null);
  const [flip, setFlip] = useState(false);
  const [, force] = useState(0);
  const o = origin || [0, 0, 800, 600];
  let a = null;
  try { a = anchor?.current ? lord.getLayout(anchor.current.id) : null; } catch (e) { a = null; }
  useEffect(() => {
    if (!a) { const id = setTimeout(() => force((v) => v + 1), 16); return () => clearTimeout(id); }
    if (!box.current) return undefined;
    const h = lord.getLayout(box.current.id)[3];
    const below = a[1] - o[1] + a[3] + 4;
    const want = below + h > o[3] - 6 && a[1] - o[1] - h - 4 > 6;
    if (want !== flip) setFlip(want);
    return undefined;
  });
  if (!a) return null;
  const rtl = direction() === 'rtl';
  const w = Math.min(width, o[2] - 16);
  let left = rtl ? a[0] - o[0] + a[2] - w : a[0] - o[0];
  left = Math.max(8, Math.min(o[2] - w - 8, left));
  const style = { position: 'absolute', left, width: w, padding, borderRadius: 10, backgroundColor: th.mode === 'dark' ? '#2c2c31' : '#ffffff',
    border: `1px solid ${th.separator}`, boxShadow: '0 12px 32px rgba(0,0,0,0.32)' };
  if (flip) style.bottom = o[3] - (a[1] - o[1]) + 4; else style.top = a[1] - o[1] + a[3] + 4;
  return (
    <>
      <View onMouseDown={() => onClose?.()} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }} />
      <View ref={box} style={style}>{children}</View>
    </>
  );
}

// A menu inside a popover: items = [{ label, onClick, checked, destructive, color, disabled } | '-']
export function MenuList({ items, onDone }) {
  return items.map((it, i) => (it === '-' ? <Separator key={`s${i}`} /> : <MenuItem key={`${i}${it.label}`} it={it} onDone={onDone} />));
}

function Separator() {
  const th = useTheme();
  return <View style={{ height: 1, marginVertical: 4, marginHorizontal: 6, backgroundColor: th.separator }} />;
}

function MenuItem({ it, onDone }) {
  const th = useTheme();
  const [hover, setHover] = useState(false);
  const on = hover && !it.disabled;
  return (
    <View onClick={() => { if (it.disabled) return; onDone?.(); it.onClick?.(); }} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ height: 26, paddingHorizontal: 8, borderRadius: 5, flexDirection: 'row', alignItems: 'center', gap: 6,
        backgroundColor: on ? th.accent : 'transparent', opacity: it.disabled ? 0.4 : 1 }}>
      <Text style={{ width: 12, fontSize: 11, color: on ? '#fff' : th.text }}>{it.checked ? '✓' : ''}</Text>
      {it.color ? <View style={{ width: 10, height: 10, borderRadius: 5, backgroundColor: it.color }} /> : null}
      <Text style={{ flex: 1, fontSize: 13, whiteSpace: 'nowrap', overflow: 'hidden', color: on ? '#fff' : it.destructive ? RED : th.text }}>{it.label}</Text>
    </View>
  );
}

// ---- sheet: a modal box centered on the window ----

export function Sheet({ title, onClose, children, footer, width = 440 }) {
  const th = useTheme();
  // in a short window (a Workspaces tile) the fields scroll between the title and the buttons
  const winH = useWindowHeight();
  const bodyMax = winH ? Math.max(120, winH - 200) : 2000;
  return (
    <View onMouseDown={(e) => e.stopPropagation?.()} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, zIndex: 100,
      alignItems: 'center', justifyContent: 'center', backgroundColor: 'rgba(0,0,0,0.3)' }}>
      <View style={{ width, maxWidth: '94%', maxHeight: '94%', borderRadius: 12, backgroundColor: th.windowBg, border: `1px solid ${th.separator}`,
        boxShadow: '0 18px 50px rgba(0,0,0,0.45)', overflow: 'hidden' }}>
        {title ? (
          <View style={{ paddingHorizontal: 20, paddingTop: 18, paddingBottom: 4 }}>
            <Text style={{ fontSize: 15, fontWeight: 600, color: th.text }}>{title}</Text>
          </View>
        ) : null}
        <ScrollView style={{ maxHeight: bodyMax }}>
          <View style={{ paddingHorizontal: 20, paddingVertical: 12, gap: 10 }}>{children}</View>
        </ScrollView>
        {footer ? (
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingHorizontal: 20, paddingVertical: 14 }}>
            <Hairline edge="top" />
            {footer}
          </View>
        ) : null}
      </View>
    </View>
  );
}

// label | control row for sheets and inspectors
export function Field({ label, children, width = 86, top }) {
  const th = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: top ? 'flex-start' : 'center', gap: 10, minHeight: 28 }}>
      <Text style={{ width, fontSize: 12, color: th.textDim, textAlign: 'end', marginTop: top ? 6 : 0 }}>{label}</Text>
      <View style={{ flex: 1, flexDirection: 'row', alignItems: 'center', gap: 8, flexWrap: 'wrap' }}>{children}</View>
    </View>
  );
}

// ---- drop-down choice: options = [[value, label, color?]] ----

export function Choice({ value, options, onChange, width = 180, height }) {
  const th = useTheme();
  const ref = useRef(null);
  const scroll = useRef(null);
  const [open, setOpen] = useState(false);
  const cur = options.find((o) => o[0] === value);
  const long = height || options.length > 12;
  useEffect(() => {
    if (!open || !long) return undefined;
    const i = options.findIndex((o) => o[0] === value);
    const id = setTimeout(() => scroll.current?.scrollTo(Math.max(0, i * 26 - 100)), 40);
    return () => clearTimeout(id);
  }, [open]);
  const list = options.map(([v, label, color]) => ({ label, color, checked: v === value, onClick: () => onChange(v) }));
  return (
    <View ref={ref} style={{ width }}>
      <View onClick={() => setOpen(!open)} style={{ height: 26, paddingHorizontal: 9, borderRadius: 6, flexDirection: 'row', alignItems: 'center', gap: 6,
        backgroundColor: th.control }}>
        {cur && cur[2] ? <View style={{ width: 10, height: 10, borderRadius: 5, backgroundColor: cur[2] }} /> : null}
        <Text style={{ flex: 1, fontSize: 13, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden' }}>{cur ? cur[1] : ''}</Text>
        <Text style={{ fontSize: 9, color: th.textDim }}>▼</Text>
      </View>
      {open && (
        <Popover anchor={ref} width={Math.max(width, 170)} onClose={() => setOpen(false)}>
          {long ? (
            <View style={{ height: height || 260 }}>
              <ScrollView scrollRef={scroll} style={{ flex: 1 }}><MenuList items={list} onDone={() => setOpen(false)} /></ScrollView>
            </View>
          ) : <MenuList items={list} onDone={() => setOpen(false)} />}
        </Popover>
      )}
    </View>
  );
}

// ---- multi-line text field ----

export function TextArea({ value, onChange, placeholder, minHeight = 64 }) {
  const th = useTheme();
  const token = useRef({}).current;
  const [focus, setFocus] = useState(false);
  const [blink, setBlink] = useState(true);
  const latest = useRef();
  latest.current = { value: value || '', onChange };
  useEffect(() => () => releaseTextFocus(token), []);
  useEffect(() => {
    if (!focus) return undefined;
    const id = setInterval(() => setBlink((b) => !b), 530);
    return () => clearInterval(id);
  }, [focus]);
  const onKey = (e) => {
    const { value: v, onChange: set } = latest.current;
    if ((e.ctrl || e.meta) && e.base === 'v') { try { set(v + lord.clipboard.get()); } catch (err) { /* no clipboard */ } return; }
    if (e.key === 'Backspace') set([...v].slice(0, -1).join(''));
    else if (e.key === 'Enter') set(`${v}\n`);
    else if (e.key === 'Escape') { releaseTextFocus(token); setFocus(false); }
    else if (e.char && !e.ctrl && !e.meta) set(v + e.char);
    setBlink(true);
  };
  const caret = focus && blink ? '▏' : '';
  return (
    <View onMouseDown={() => { takeTextFocus(token, onKey, () => setFocus(false)); setFocus(true); }}
      style={{ flex: 1, minHeight, padding: 7, borderRadius: 7, backgroundColor: th.inputBg, border: `1px solid ${focus ? th.accent : th.separator}` }}>
      {value ? <Text style={{ fontSize: 13, color: th.text, lineHeight: 18 }}>{`${value}${caret}`}</Text>
        : <Text style={{ fontSize: 13, color: th.textDim }}>{focus ? caret || ' ' : placeholder || ''}</Text>}
    </View>
  );
}

// ---- month grid picker ----

export function MiniMonth({ value, onPick, marks, month: ctlMonth, onMonth, cell = 26, today = new Date() }) {
  const th = useTheme();
  const [own, setOwn] = useState(() => new Date((value || today).getFullYear(), (value || today).getMonth(), 1));
  const month = ctlMonth || own;
  const setMonth = (m) => (onMonth ? onMonth(m) : setOwn(m));
  const rtl = direction() === 'rtl';
  const first = startOfWeek(month);
  const rows = [];
  for (let r = 0; r < 6; r++) {
    const cells = [];
    for (let c = 0; c < 7; c++) {
      const d = addDays(first, r * 7 + c);
      const sel = value && sameDay(d, value), isToday = sameDay(d, today), inMonth = d.getMonth() === month.getMonth();
      cells.push(
        <View key={c} onClick={() => onPick(d)} style={{ width: cell, height: cell, alignItems: 'center', justifyContent: 'center' }}>
          <View style={{ width: cell - 4, height: cell - 4, borderRadius: (cell - 4) / 2, alignItems: 'center', justifyContent: 'center',
            backgroundColor: sel ? (isToday ? RED : th.accent) : 'transparent' }}>
            <Text style={{ fontSize: 11, fontWeight: isToday || sel ? 600 : 400,
              color: sel ? '#fff' : isToday ? RED : inMonth ? th.text : th.textDim }}>{String(d.getDate())}</Text>
          </View>
          {marks && marks.has(ymd(d)) && !sel ? <View style={{ position: 'absolute', bottom: 1, width: 3, height: 3, borderRadius: 2, backgroundColor: th.textDim }} /> : null}
        </View>,
      );
    }
    rows.push(<View key={r} style={{ flexDirection: 'row' }}>{cells}</View>);
  }
  return (
    <View style={{ width: cell * 7, gap: 2 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', height: 24 }}>
        <Text style={{ flex: 1, fontSize: 12, fontWeight: 600, color: th.text, marginHorizontal: 4, whiteSpace: 'nowrap', overflow: 'hidden' }}>{monthYear(month)}</Text>
        <NavArrow glyph={rtl ? '›' : '‹'} onClick={() => setMonth(addMonths(month, -1))} />
        <NavArrow glyph="●" small onClick={() => { setMonth(new Date(today.getFullYear(), today.getMonth(), 1)); }} />
        <NavArrow glyph={rtl ? '‹' : '›'} onClick={() => setMonth(addMonths(month, 1))} />
      </View>
      <View style={{ flexDirection: 'row' }}>
        {[1, 2, 3, 4, 5, 6, 0].map((wd) => (
          <Text key={wd} style={{ width: cell, textAlign: 'center', fontSize: 10, fontWeight: 600, color: th.textDim }}>{[...weekdayName(wd)][0] || ''}</Text>
        ))}
      </View>
      {rows}
    </View>
  );
}

function NavArrow({ glyph, onClick, small }) {
  const th = useTheme();
  const [hover, setHover] = useState(false);
  return (
    <View onClick={onClick} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ width: 20, height: 20, borderRadius: 5, alignItems: 'center', justifyContent: 'center', backgroundColor: hover ? th.hover : 'transparent' }}>
      <Text style={{ fontSize: small ? 7 : 15, color: th.textDim }}>{glyph}</Text>
    </View>
  );
}

// ---- date and time fields ----

export function DateField({ value, onChange, width = 120 }) {
  const th = useTheme();
  const ref = useRef(null);
  const [open, setOpen] = useState(false);
  return (
    <View ref={ref}>
      <View onClick={() => setOpen(!open)} style={{ width, height: 26, paddingHorizontal: 9, borderRadius: 6, justifyContent: 'center', backgroundColor: th.control }}>
        <Text style={{ fontSize: 13, color: th.text, whiteSpace: 'nowrap' }}>{value ? formatDate(value, 'numeric') : ''}</Text>
      </View>
      {open && (
        <Popover anchor={ref} width={7 * 28 + 16} padding={8} onClose={() => setOpen(false)}>
          <MiniMonth value={value} cell={28} onPick={(d) => { setOpen(false); onChange(d); }} />
        </Popover>
      )}
    </View>
  );
}

// minutes since midnight, every 15 minutes (and the current value if it is not on the grid)
export function TimeField({ value, onChange, width = 100 }) {
  const opts = [];
  for (let m = 0; m < 1440; m += 15) opts.push(m);
  if (!opts.includes(value)) { opts.push(value); opts.sort((a, b) => a - b); }
  return <Choice width={width} value={value} onChange={onChange} options={opts.map((m) => [m, formatTime(atMinutes(new Date(2000, 0, 3), m))])} />;
}

// ---- colors ----

export function ColorSwatches({ value, onChange, colors = COLORS }) {
  const th = useTheme();
  return (
    <View style={{ flexDirection: 'row', gap: 8, flexWrap: 'wrap' }}>
      {colors.map((c) => (
        <View key={c} onClick={() => onChange(c)} style={{ width: 24, height: 24, borderRadius: 12, alignItems: 'center', justifyContent: 'center',
          border: `2px solid ${value === c ? th.text : 'transparent'}` }}>
          <View style={{ width: 18, height: 18, borderRadius: 9, backgroundColor: c }} />
        </View>
      ))}
    </View>
  );
}

// square check box filled with a color when on
export function ColorCheck({ on, color, onClick, size = 14 }) {
  return (
    <View onClick={onClick} style={{ width: size, height: size, borderRadius: 4, alignItems: 'center', justifyContent: 'center',
      border: `1.5px solid ${color}`, backgroundColor: on ? color : 'transparent' }}>
      {on ? <Text style={{ fontSize: size - 4, fontWeight: 700, color: '#fff' }}>✓</Text> : null}
    </View>
  );
}

// a promise-returning loader that re-runs when deps change: { data, error }
export function useLoad(fn, deps) {
  const [st, setSt] = useState({ data: null, error: null });
  useEffect(() => {
    let live = true;
    Promise.resolve().then(fn).then((data) => { if (live) setSt({ data, error: null }); }).catch((error) => { if (live) setSt((s) => ({ data: s.data, error })); });
    return () => { live = false; };
  }, deps);
  return st;
}

export function useNow(ms = 30000) {
  const [now, setNow] = useState(Date.now());
  useEffect(() => { const id = setInterval(() => setNow(Date.now()), ms); return () => clearInterval(id); }, [ms]);
  return now;
}

// The session keyring is locked (QA RC2-03): lord-maild keeps the local calendars and reminders encrypted and can't
// read or write them yet, so the window says why it looks empty and how to open it (sdk/pimlockmodel.js). It goes by
// itself once the keyring opens (usePimLocked).
export function LockedNote({ title, hint }) {
  const th = useTheme();
  return (
    <View style={{ marginHorizontal: 16, marginBottom: 8, padding: 10, gap: 2, borderRadius: 8,
      backgroundColor: th.mode === 'dark' ? 'rgba(255,159,10,0.14)' : 'rgba(255,159,10,0.12)', border: '1px solid rgba(255,159,10,0.45)' }}>
      <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{title}</Text>
      <Text style={{ fontSize: 12, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{hint}</Text>
    </View>
  );
}
