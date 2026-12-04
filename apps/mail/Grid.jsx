// Grid.jsx — the message list as a grid of columns (the "List" layout, layoutmodel.js): one line a message, with the
// marks (unread, pin, flag), From, the subject with the preview dimmed after it, the categories, the attachment mark and
// Received. The same virtual list as List.jsx (only the visible rows exist; rows load in windows from lord-maild) over
// the same model (listmodel.js), with the date sections while the order is lord-maild's own (newest first). A click on a
// column's header sorts: that needs the whole list here, so it works up to GRID_SORT_MAX messages (a search comes
// whole). From and Received are resized by their edge. A message opens in place of the grid (Main.jsx).
import { View, Text, useTheme, t, mailRequest, addListener, direction } from '@lordos/sdk';
import { sayListNews, dropList, sayListFailed } from './handsevents.js';
import { useEffect, useMemo, useRef, useState } from 'react';
import { listDate } from './util.js';
import { rowMarks } from './labelsmodel.js';
import { RailGlyph } from './glyphs.jsx';
import { useSize } from './List.jsx';
import { dateBounds, listArgs, sections, layout, itemTop, visible, scrollFor, inScope, cutsOf, sameList } from './listmodel.js';
import { gridColumns, nextSort, sortPlan, sortItems, isDefaultSort, GRID_RESIZE, GRID_SORT_MAX, clampW } from './layoutmodel.js';
import { setMailSize } from './prefs.js';
import { Splitter } from './Splitter.jsx';

export const GROW = 32;            // a row
const GHEAD = 28;                  // the columns' header
const SEC = 24;                    // a date section's header
const CHUNK = 500;                 // lord-maild's most rows in one answer

const keyOf = (it) => `${it.acct}|${it.folder}|${it.uid}`;

function HeadCell({ label, width, sort, k, align = 'start', children }) {
  const th = useTheme();
  const on = sort && k && sort.key === k;
  return (
    <View onClick={k ? () => setMailSize('gridSort', null, nextSort(sort, k)) : undefined} accessibilityRole={k ? 'button' : undefined}
      accessibilityLabel={label} style={{ width, height: GHEAD, flexDirection: 'row', alignItems: 'center', gap: 4, paddingHorizontal: 8 }}>
      <Text style={{ flex: 1, fontSize: 11, fontWeight: 600, color: on ? th.text : th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: align }}>{label}</Text>
      {on ? <Text style={{ fontSize: 9, color: th.textDim }}>{sort.dir === 'asc' ? '▲' : '▼'}</Text> : null}
      {children}
    </View>
  );
}

function GridRow({ it, cols, selected, onClick, onDoubleClick, onRightClick, acctColor, labels }) {
  const th = useTheme();
  if (!it) return <View style={{ height: GROW }} />;
  const unread = it.unreadN !== undefined ? it.unreadN > 0 : !it.seen;
  const fg = selected ? '#fff' : th.text, dim = selected ? 'rgba(255,255,255,0.8)' : th.textDim;
  const rtl = direction() === 'rtl';
  const name = it.from || it.email || t('mail.unknownSender');
  return (
    <View onClick={onClick} onDoubleClick={onDoubleClick} onContextMenu={onRightClick}
      style={{ height: GROW, flexDirection: 'row', alignItems: 'center', backgroundColor: selected ? th.accent : 'transparent' }}>
      {acctColor ? <View style={{ position: 'absolute', top: 5, bottom: 5, [rtl ? 'right' : 'left']: 2, width: 3, borderRadius: 2, backgroundColor: acctColor }} /> : null}
      <View style={{ width: cols.marks, flexDirection: 'row', alignItems: 'center', gap: 5, paddingHorizontal: 10 }}>
        <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: unread ? (selected ? '#fff' : th.accent) : 'transparent' }} />
        {it.pinned ? <RailGlyph kind="pin" size={11} color={selected ? '#fff' : th.accent} /> : null}
        {(it.anyFlag || it.flagged) ? <Text style={{ fontSize: 11, color: selected ? '#fff' : '#ff9f0a' }}>⚑</Text> : null}
      </View>
      <View style={{ width: cols.from, flexDirection: 'row', alignItems: 'center', gap: 5, paddingHorizontal: 8 }}>
        {it.prio === 1 ? <Text accessibilityLabel={t('mail.importance.high')} style={{ fontSize: 12, fontWeight: 800, color: selected ? '#fff' : '#ff453a' }}>!</Text> : null}
        <Text style={{ flex: 1, fontSize: 13, fontWeight: unread ? 600 : 400, color: fg, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{name}</Text>
        {it.n > 1 ? <Text style={{ fontSize: 10, fontWeight: 600, color: dim }}>{String(it.n)}</Text> : null}
      </View>
      <View style={{ width: cols.subject, flexDirection: 'row', alignItems: 'center', gap: 8, paddingHorizontal: 8, overflow: 'hidden' }}>
        {it.answered ? <Text style={{ fontSize: 11, color: dim }}>↩</Text> : null}
        <Text style={{ maxWidth: Math.round(cols.subject * 0.6), fontSize: 13, fontWeight: unread ? 600 : 400, color: fg, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{it.subject || t('mail.noSubject')}</Text>
        <Text style={{ flex: 1, fontSize: 12, color: dim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{String(it.preview || '').replace(/\s+/g, ' ')}</Text>
      </View>
      <View style={{ width: cols.labels, flexDirection: 'row', alignItems: 'center', gap: 3, paddingHorizontal: 6, overflow: 'hidden' }}>
        {rowMarks(it, labels).chips.slice(0, 4).map((c) => <View key={c.slot} accessibilityLabel={c.name || undefined} style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: c.color, border: selected ? '1px solid #fff' : 'none' }} />)}
      </View>
      <View style={{ width: cols.att, alignItems: 'center' }}>{it.att ? <Text style={{ fontSize: 12, color: dim }}>⧉</Text> : null}</View>
      <Text style={{ width: cols.date, paddingHorizontal: 10, fontSize: 12, color: dim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'end' }}>{listDate(it.date)}</Text>
    </View>
  );
}

// the same props as MessageList (List.jsx), plus width (the grid's own) and onOpen (a double click)
export function MessageGrid({ src, opts, rev, selected, onSelect, onOpen, onMenu, colors, prefs, api, width, labels, empty }) {
  const th = useTheme();
  const box = useRef(null);
  const { h } = useSize(box);
  const sizes = prefs.sizes;
  const sort = sizes.gridSort;
  const [liveCols, setLiveCols] = useState(null);            // a column's width while its edge is dragged
  const cols = gridColumns(width, liveCols ? { gridCols: { ...sizes.gridCols, ...liveCols } } : sizes);
  const [y, setY] = useState(0);
  const [data, setData] = useState({ total: 0, items: new Map(), ver: null, loading: true, pinned: 0, cuts: null });
  const [all, setAll] = useState(null);                      // { key, list }: the whole list, for a sort done here
  const want = useRef(null);
  const lastRev = useRef(rev);
  const told = useRef({});
  useEffect(() => () => dropList(told.current), []);
  const again = useRef(null);            // reads what shows again without drawing (api.reload)
  const [day, setDay] = useState(() => new Date().toDateString());
  useEffect(() => { const id = setInterval(() => setDay(new Date().toDateString()), 60000); return () => clearInterval(id); }, []);
  const bounds = useMemo(() => dateBounds(Date.now(), 1), [day]);
  const base = listArgs(src, { ...opts, bounds });
  const srcKey = JSON.stringify({ ...base, day });
  const lastSrc = useRef('');
  useEffect(() => { setY(0); }, [srcKey, sort.key, sort.dir]);
  const live = data.src === srcKey;
  const total = live ? data.total : 0;
  const search = base.op === 'search';
  const plan = search ? (isDefaultSort(sort) ? 'server' : 'client') : sortPlan(total, sort);
  const allKey = `${srcKey}|${rev}|${data.ver}`;
  const sorted = useMemo(() => {
    if (plan !== 'client' || !live) return null;
    if (search) return sortItems([...data.items.values()], sort);
    return all && all.key === allKey ? sortItems(all.list, sort) : null;
  }, [plan, live, search, all, allKey, data.items, sort.key, sort.dir]);
  // a sort done here: the whole list, in lord-maild's largest windows
  useEffect(() => {
    if (plan !== 'client' || search || !live || (all && all.key === allKey)) return undefined;
    let alive = true;
    (async () => {
      try {
        const { op, ...args } = base;
        const list = [];
        for (let off = 0; off < total && off < GRID_SORT_MAX; off += CHUNK) {
          const r = await mailRequest(op, { ...args, offset: off, count: CHUNK });
          if (!alive) return;
          list.push(...(r.items || []));
          if (!(r.items || []).length) break;
        }
        if (alive) setAll({ key: allKey, list });
      } catch (e) { /* the server's order stays */ }
    })();
    return () => { alive = false; };
  }, [plan, allKey, total, live]);
  const lay = useMemo(() => (sorted ? layout([{ key: '', first: 0, count: sorted.length }], GROW, SEC)
    : layout(sections(total, live ? data.pinned : 0, live ? data.cuts : null, bounds), GROW, SEC)),
  [sorted, total, data.pinned, JSON.stringify(data.cuts), live, bounds]);
  const viewH = Math.max(0, h - GHEAD);
  const max = Math.max(0, lay.height - viewH);
  const yy = Math.min(y, max);
  const vis = visible(lay, yy, viewH, GROW, SEC, 3);
  const shownIdx = vis.filter((v) => v.i != null).map((v) => v.i);
  const first = Math.max(0, (shownIdx.length ? shownIdx[0] : Math.floor(yy / GROW)) - 20);
  const last = (shownIdx.length ? shownIdx[shownIdx.length - 1] : first) + 40;
  useEffect(() => {
    let alive = true;
    const key = `${srcKey}|${first}|${rev}`;
    want.current = key;
    const run = async () => {
      try {
        const { op, ...args } = base;
        const r = await mailRequest(op, op === 'search' ? args : { ...args, offset: first, count: last - first });
        if (!alive || want.current !== key) return;
        // told to Hands' events bus when the view or how many it holds changed: a list read again that holds the same is
        // not news, and neither is a scroll (QA ws219 EV-1: one event per reload filled the bus), and a count that grows
        // batch by batch while a mailbox syncs is told once, when it ends (handsevents.js sayListNews; QA ws224 F4)
        const count = op === 'search' ? (r.items || []).filter((it) => inScope(it, opts.scope)).length : r.total;
        sayListNews(told.current, src, srcKey, count);
        setData((old) => {
          if (op !== 'search' && sameList(old, r, first, srcKey)) return old;      // read again, and nothing changed
          if (op === 'search') {
            const list = (r.items || []).filter((it) => inScope(it, opts.scope));
            return { total: list.length, items: new Map(list.map((it, k) => [k, it])), ver: null, loading: false, src: srcKey, pinned: 0, cuts: cutsOf(list.map((it) => it.date), bounds) };
          }
          const items = old.ver !== r.version || old.src !== srcKey ? new Map() : new Map(old.items);
          (r.items || []).forEach((it, k) => items.set(first + k, it));
          return { total: r.total, items, ver: r.version, loading: false, src: srcKey, pinned: r.pinned || 0, cuts: Array.isArray(r.cuts) ? r.cuts : null };
        });
      } catch (e) { if (alive) { sayListFailed(e.code); setData((o) => ({ ...o, loading: false, error: e.code })); } }
    };
    again.current = () => { if (alive) run(); };
    const fresh = lastSrc.current !== srcKey;
    lastSrc.current = srcKey;
    const missing = fresh || data.src !== srcKey || !search && (() => { for (let i = first; i < Math.min(last, data.total || last); i++) if (!data.items.has(i)) return true; return data.ver === null; })();
    if (missing || rev !== lastRev.current) { lastRev.current = rev; run(); }
    return () => { alive = false; };
  }, [srcKey, first, rev]);
  const at = (i) => (sorted ? sorted[i] : live ? data.items.get(i) : null) || null;
  const count = sorted ? sorted.length : total;
  const rtl = direction() === 'rtl';
  const rows = [];
  for (const v of vis) {
    if (v.head) {
      rows.push(
        <View key={`h:${v.head.key}`} style={{ position: 'absolute', left: 0, right: 0, top: GHEAD + v.head.y - yy, height: SEC, justifyContent: 'flex-end', paddingHorizontal: 12, paddingBottom: 3 }}>
          <Text style={{ fontSize: 11, fontWeight: 700, color: th.textDim, textAlign: 'start' }}>{t(`mail.section.${v.head.key}`)}</Text>
        </View>,
      );
      continue;
    }
    const it = at(v.i);
    const key = it ? keyOf(it) : `ph${v.i}`;
    rows.push(
      <View key={key} style={{ position: 'absolute', left: 0, right: 0, top: GHEAD + v.top - yy }}>
        <GridRow it={it} cols={cols} labels={labels} selected={!!it && selected === key} onClick={() => it && onSelect(it, v.i)} onDoubleClick={() => it && onOpen?.(it)}
          onRightClick={(e) => it && onMenu(it, e)} acctColor={it ? colors?.get(it.acct) || '' : ''} />
        <View style={{ position: 'absolute', bottom: 0, height: 1, left: 0, right: 0, backgroundColor: th.separator, opacity: 0.6 }} />
      </View>,
    );
  }
  const bar = lay.height > viewH ? Math.max(28, (viewH * viewH) / lay.height) : 0;
  const drag = useRef(null);
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => { if (drag.current) setY(Math.max(0, Math.min(max, drag.current.y0 + ((e.y - drag.current.py) * lay.height) / Math.max(1, viewH)))); });
    const offUp = addListener('pointerup', () => { drag.current = null; });
    return () => { offMove(); offUp(); };
  });
  if (api) {
    api.current = {
      // lord-maild said a folder changed: what shows is read again, and drawn again only if it differs (sameList)
      reload: () => { if (again.current) again.current(); },
      neighbour: (key, d) => {
        const find = () => {
          if (sorted) return sorted.findIndex((it) => keyOf(it) === key);
          for (const [i, it] of data.items) if (keyOf(it) === key) return i;
          return -1;
        };
        const i = find();
        const n = i < 0 ? null : at(i + d);
        if (n) setY((v) => scrollFor(itemTop(lay, i + d, GROW), GROW, Math.min(v, max), viewH));
        return n ? { it: n, i: i + d } : null;
      },
    };
  }
  const colEdge = (k, grow) => (
    <Splitter width={cols[k]} bounds={GRID_RESIZE[k]} grow={grow} at={grow > 0 ? 'end' : 'start'} label={t('mail.layout.resizeColumn')}
      live={(w) => setLiveCols({ [k]: w })}
      onCommit={(w) => { setLiveCols(null); setMailSize('gridCols', k, w == null ? null : clampW(w, GRID_RESIZE[k])); }} />
  );
  return (
    <View ref={box} onWheel={(e) => setY((v) => Math.max(0, Math.min(max, v + e.deltaY)))} style={{ flex: 1, overflow: 'hidden' }}>
      {rows}
      {/* the header last: over the rows that scroll under it */}
      <View accessibilityRole="header" style={{ position: 'absolute', left: 0, right: 0, top: 0, height: GHEAD, flexDirection: 'row', backgroundColor: th.windowBg }}>
        <HeadCell width={cols.marks} label="" />
        <HeadCell width={cols.from} label={t('mail.layout.col.from')} sort={sort} k="from">{colEdge('from', 1)}</HeadCell>
        <HeadCell width={cols.subject} label={t('mail.layout.col.subject')} sort={sort} k="subject" />
        <HeadCell width={cols.labels} label="" />
        <HeadCell width={cols.att} label="" />
        <HeadCell width={cols.date} label={t('mail.layout.col.received')} sort={sort} k="date" align="end">{colEdge('date', -1)}</HeadCell>
        <View style={{ position: 'absolute', left: 0, right: 0, bottom: 0, height: 1, backgroundColor: th.separator }} />
      </View>
      {plan === 'limit' ? (
        <View style={{ position: 'absolute', left: 0, right: 0, bottom: 0, paddingHorizontal: 12, paddingVertical: 5, backgroundColor: th.control }}>
          <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.layout.sortLimit', { n: GRID_SORT_MAX })}</Text>
        </View>
      ) : null}
      {!count && !data.loading ? (
        <View style={{ flex: 1, alignItems: 'center', justifyContent: 'center', padding: 20 }}>
          <Text style={{ fontSize: 13, color: th.textDim, textAlign: 'center' }}>{t(empty || (src.kind === 'search' ? 'mail.search.none' : 'mail.empty'))}</Text>
        </View>
      ) : null}
      {bar > 0 && <View onMouseDown={(e) => { drag.current = { py: e.y, y0: yy }; }} style={{ position: 'absolute', [rtl ? 'left' : 'right']: 2, width: 6, borderRadius: 3, height: bar,
        top: GHEAD + (viewH - bar) * (yy / (max || 1)), backgroundColor: th.mode === 'dark' ? 'rgba(255,255,255,0.3)' : 'rgba(0,0,0,0.28)' }} />}
    </View>
  );
}
