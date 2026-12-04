// List.jsx — the message list: a virtual list (only the visible rows exist; rows load in windows from lord-maild as you
// scroll, so 10,000 conversations scroll like 10), with the pinned conversations first and date sections (Today,
// Yesterday, This week, This month, Older) drawn from lord-maild's counts (listmodel.js). Each row: the sender's
// initials, the account's color, unread, the conversation's size, attachment, pin, flag and its due date, importance,
// labels and the preview. Under the pointer a row shows its quick buttons (flag, pin, archive, delete): the same
// actions as the message menu (labelsmodel.js messageMenu).
import { View, Text, useTheme, t, mailRequest, addListener, direction } from '@lordos/sdk';
import { sayListNews, dropList, sayListFailed } from './handsevents.js';
import { useEffect, useMemo, useRef, useState } from 'react';
import { listDate } from './util.js';
import { RailGlyph } from './glyphs.jsx';
import { dateBounds, listArgs, sections, layout, itemTop, visible, scrollFor, inScope, cutsOf, sameList } from './listmodel.js';
import { dueOf, dueState } from './prefsmodel.js';
import { rowMarks, HOVER_ACTIONS } from './labelsmodel.js';
import { LabelChip } from './Labels.jsx';

export const ROW = 84;            // sender, subject and two lines of preview
const HEAD = 26;                  // a section's header

const AVATAR = ['#2563eb', '#0f766e', '#b45309', '#7c3aed', '#be123c', '#0e7490', '#4d7c0f', '#9333ea'];
function avatarColor(s) {
  let h = 0;
  for (const ch of String(s || '')) h = (h * 31 + ch.codePointAt(0)) >>> 0;
  return AVATAR[h % AVATAR.length];
}
const initialOf = (s) => (([...String(s || '').trim()].find((c) => /[\p{L}\p{N}]/u.test(c)) || '?').toLocaleUpperCase());

export function useSize(ref, every = 250) {
  const [sz, setSz] = useState({ w: 400, h: 400 });
  useEffect(() => {
    const id = setInterval(() => {
      if (!ref.current) return;
      const [, , w, h] = lord.getLayout(ref.current.id);
      setSz((o) => (Math.abs(o.w - w) > 1 || Math.abs(o.h - h) > 1 ? { w, h } : o));
    }, every);
    return () => clearInterval(id);
  }, []);
  return sz;
}

// A quick button of a row: a small drawn mark, so it reads the same in every language
function QuickButton({ kind, on, onClick }) {
  const th = useTheme();
  const c = kind === 'delete' ? '#ff453a' : on ? th.accent : th.text;
  const line = 1.5;
  const shape = kind === 'flag' ? (
    <View style={{ width: 12, height: 13, direction: 'ltr' }}>
      <View style={{ position: 'absolute', left: 1, top: 0, width: line, height: 13, backgroundColor: c }} />
      <View style={{ position: 'absolute', left: 2, top: 1, width: 9, height: 6, borderRadius: 1, backgroundColor: on ? c : 'transparent', border: `${line}px solid ${c}` }} />
    </View>
  ) : kind === 'pin' ? <RailGlyph kind="pin" size={14} color={c} />
    : kind === 'archive' ? (
      <View style={{ width: 13, height: 12, gap: 1, alignItems: 'center' }}>
        <View style={{ width: 13, height: 4, borderRadius: 1, border: `${line}px solid ${c}` }} />
        <View style={{ width: 11, height: 7, borderRadius: 1, borderWidth: line, borderTopWidth: 0, borderColor: c, alignItems: 'center' }}><View style={{ width: 4, height: line, marginTop: 1, backgroundColor: c }} /></View>
      </View>
    ) : (
      <View style={{ width: 12, height: 13, alignItems: 'center', gap: 1 }}>
        <View style={{ width: 12, height: line, backgroundColor: c }} />
        <View style={{ width: 9, height: 10, borderBottomLeftRadius: 2, borderBottomRightRadius: 2, borderWidth: line, borderTopWidth: 0, borderColor: c }} />
      </View>
    );
  return (
    <View onClick={(e) => { e.stopPropagation?.(); onClick(); }} onMouseDown={(e) => e.stopPropagation?.()} accessibilityRole="button" accessibilityLabel={t({ flag: 'mail.flag', pin: 'mail.pin', archive: 'mail.archive', delete: 'mail.delete' }[kind])}
      style={{ width: 26, height: 24, borderRadius: 6, alignItems: 'center', justifyContent: 'center', backgroundColor: th.control }}>{shape}</View>
  );
}

function Row({ it, selected, onClick, onRightClick, acctColor, due, now, labels, extra, onQuick }) {
  const th = useTheme();
  const [hover, setHover] = useState(false);
  if (!it) return <View style={{ height: ROW }} />;
  const marks = rowMarks(it, labels, extra);
  const unread = it.unreadN !== undefined ? it.unreadN > 0 : !it.seen;
  const fg = selected ? '#fff' : th.text, dim = selected ? 'rgba(255,255,255,0.8)' : th.textDim;
  const rtl = direction() === 'rtl';
  const ds = due ? dueState(due, now) : null;
  const name = it.from || it.email || t('mail.unknownSender');
  return (
    <View onClick={onClick} onContextMenu={onRightClick} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)} style={{ height: ROW, paddingHorizontal: 6, paddingVertical: 2 }}>
      <View style={{ flex: 1, flexDirection: 'row', paddingHorizontal: 8, paddingVertical: 8, gap: 8, borderRadius: 7, overflow: 'hidden',
        backgroundColor: selected ? th.accent : 'transparent' }}>
        {/* the account's color, on the row's start edge */}
        {acctColor ? <View style={{ position: 'absolute', top: 8, bottom: 8, [rtl ? 'right' : 'left']: 0, width: 3, borderRadius: 2, backgroundColor: acctColor }} /> : null}
        <View style={{ width: 32, alignItems: 'center', gap: 6 }}>
          <View style={{ width: 32, height: 32, borderRadius: 16, backgroundColor: avatarColor(it.email || name), alignItems: 'center', justifyContent: 'center',
            border: selected ? '1.5px solid rgba(255,255,255,0.85)' : 'none' }}>
            <Text style={{ fontSize: 13, fontWeight: 600, color: '#fff' }}>{initialOf(name)}</Text>
          </View>
          {unread ? <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: selected ? '#fff' : th.accent }} /> : null}
        </View>
        <View style={{ flex: 1, gap: 1, overflow: 'hidden' }}>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 5, height: 18 }}>
            {it.prio === 1 ? <Text accessibilityLabel={t('mail.importance.high')} style={{ fontSize: 12, fontWeight: 800, color: selected ? '#fff' : '#ff453a' }}>!</Text> : null}
            {it.prio === 5 ? <Text accessibilityLabel={t('mail.importance.low')} style={{ fontSize: 11, color: dim }}>↓</Text> : null}
            <Text style={{ flex: 1, fontSize: 13, fontWeight: unread ? 600 : 500, color: fg, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{name}</Text>
            {it.n > 1 ? <View style={{ minWidth: 18, height: 15, paddingHorizontal: 5, borderRadius: 8, alignItems: 'center', justifyContent: 'center', backgroundColor: selected ? 'rgba(255,255,255,0.22)' : th.control }}><Text style={{ fontSize: 10, fontWeight: 600, color: fg }}>{String(it.n)}</Text></View> : null}
            {it.att ? <Text style={{ fontSize: 12, color: dim }}>⧉</Text> : null}
            {marks.snoozed ? <Text accessibilityLabel={t('mail.snooze.title')} style={{ fontSize: 11, color: dim }}>◷</Text> : null}
            {marks.vip ? <Text accessibilityLabel={t('mail.tools.vip')} style={{ fontSize: 11, color: selected ? '#fff' : '#ffd60a' }}>★</Text> : null}
            {marks.pinned ? <RailGlyph kind="pin" size={11} color={selected ? '#fff' : th.accent} /> : null}
            {marks.flagged ? <Text style={{ fontSize: 11, color: selected ? '#fff' : '#ff9f0a' }}>⚑</Text> : null}
            <Text style={{ fontSize: 11, color: dim, whiteSpace: 'nowrap' }}>{listDate(it.date)}</Text>
          </View>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 4, height: 17 }}>
            {marks.chips.slice(0, 2).map((c) => <LabelChip key={c.slot} chip={c} selected={selected} compact />)}
            {marks.chips.length > 2 ? <Text style={{ fontSize: 10, color: dim }}>{`+${marks.chips.length - 2}`}</Text> : null}
            {it.answered ? <Text style={{ fontSize: 11, color: dim }}>↩</Text> : null}
            <Text style={{ flex: 1, fontSize: 12, fontWeight: unread ? 600 : 400, color: fg, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{it.subject || t('mail.noSubject')}</Text>
            {ds && (it.anyFlag || it.flagged) ? (
              <Text style={{ fontSize: 10, fontWeight: 600, whiteSpace: 'nowrap', color: selected ? '#fff' : ds === 'overdue' ? '#ff453a' : ds === 'today' ? '#ff9f0a' : th.textDim }}>
                {t(`mail.due.${ds}`, { date: listDate(due) })}
              </Text>
            ) : null}
          </View>
          <Text style={{ fontSize: 12, color: dim, overflow: 'hidden', height: 32, lineHeight: 16, numberOfLines: 2 }}>{it.preview}</Text>
        </View>
        {hover && onQuick ? (
          <View style={{ position: 'absolute', bottom: 6, [rtl ? 'left' : 'right']: 8, flexDirection: 'row', gap: 4, padding: 2, borderRadius: 8, backgroundColor: selected ? th.accent : th.windowBg }}>
            {HOVER_ACTIONS.map((k) => <QuickButton key={k} kind={k} on={k === 'flag' ? marks.flagged : k === 'pin' ? marks.pinned : false} onClick={() => onQuick(k, it)} />)}
          </View>
        ) : null}
      </View>
    </View>
  );
}

function SectionHead({ k, top }) {
  const th = useTheme();
  return (
    <View style={{ position: 'absolute', left: 0, right: 0, top, height: HEAD, justifyContent: 'flex-end', paddingHorizontal: 16, paddingBottom: 4 }}>
      <Text style={{ fontSize: 11, fontWeight: 700, color: th.textDim, textAlign: 'start' }}>{t(`mail.section.${k}`)}</Text>
    </View>
  );
}

// src: the list's source; opts: { scope, focused, tab, threaded, specialOf } (listArgs); rev changes after a change.
// colors: account id → its color (only when more than one account shows). prefs: Mail's view file (due dates).
// labels: Mail's labels (labels.json); extraOf(it) → { snoozed, later, vip } (the marks lord-maild doesn't know);
// onQuick(kind, it): a row's quick button.
// empty: the text key of an empty list (listmodel.js emptyKey: no messages, or the folder is not read yet).
export function MessageList({ src, opts, rev, selected, onSelect, onMenu, colors, prefs, api, labels, extraOf, onQuick, empty }) {
  const th = useTheme();
  const box = useRef(null);
  const { h } = useSize(box);
  const [y, setY] = useState(0);
  const [data, setData] = useState({ total: 0, items: new Map(), ver: null, loading: true, pinned: 0, cuts: null });
  const want = useRef(null);
  const lastRev = useRef(rev);
  const told = useRef({});
  useEffect(() => () => dropList(told.current), []);
  const again = useRef(null);            // reads what shows again without drawing (api.reload)
  // the bounds change at midnight; checked once a minute
  const [day, setDay] = useState(() => new Date().toDateString());
  useEffect(() => { const id = setInterval(() => setDay(new Date().toDateString()), 60000); return () => clearInterval(id); }, []);
  const bounds = useMemo(() => dateBounds(Date.now(), 1), [day]);
  const base = listArgs(src, { ...opts, bounds });
  const srcKey = JSON.stringify({ ...base, day });
  const lastSrc = useRef('');
  useEffect(() => { setY(0); }, [srcKey]);
  const live = data.src === srcKey;
  const total = live ? data.total : 0;
  const lay = useMemo(() => layout(sections(total, live ? data.pinned : 0, live ? data.cuts : null, bounds), ROW, HEAD), [total, data.pinned, JSON.stringify(data.cuts), live, bounds]);
  const max = Math.max(0, lay.height - h);
  const yy = Math.min(y, max);
  const vis = visible(lay, yy, h, ROW, HEAD, 2);
  const shownIdx = vis.filter((v) => v.i != null).map((v) => v.i);
  const first = Math.max(0, (shownIdx.length ? shownIdx[0] : Math.floor(yy / ROW)) - 10);
  const last = (shownIdx.length ? shownIdx[shownIdx.length - 1] : first) + 20;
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
            // a search comes whole: the profile's accounts only, with its own date sections
            const list = (r.items || []).filter((it) => inScope(it, opts.scope));
            const items = new Map(list.map((it, k) => [k, it]));
            return { total: list.length, items, ver: null, loading: false, src: srcKey, pinned: 0, cuts: cutsOf(list.map((it) => it.date), bounds) };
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
    const missing = fresh || data.src !== srcKey || base.op !== 'search' && (() => { for (let i = first; i < Math.min(last, data.total || last); i++) if (!data.items.has(i)) return true; return data.ver === null; })();
    if (missing || rev !== lastRev.current) { lastRev.current = rev; run(); }
    return () => { alive = false; };
  }, [srcKey, first, rev]);
  const now = Date.now();
  const rows = [];
  const rtl = direction() === 'rtl';
  for (const v of vis) {
    if (v.head) { rows.push(<SectionHead key={`h:${v.head.key}`} k={v.head.key} top={v.head.y - yy} />); continue; }
    const it = live ? data.items.get(v.i) : null;
    const key = it ? `${it.acct}|${it.folder}|${it.uid}` : `ph${v.i}`;
    rows.push(
      <View key={key} style={{ position: 'absolute', left: 0, right: 0, top: v.top - yy }}>
        <Row it={it} selected={!!it && selected === key} onClick={() => it && onSelect(it, v.i)} onRightClick={(e) => it && onMenu(it, e)}
          acctColor={it ? colors?.get(it.acct) || '' : ''} due={it ? dueOf(prefs, it) : null} now={now} labels={labels} extra={it && extraOf ? extraOf(it) : undefined} onQuick={onQuick} />
        <View style={{ position: 'absolute', bottom: 0, height: 1, [rtl ? 'right' : 'left']: 54, [rtl ? 'left' : 'right']: 14, backgroundColor: th.separator }} />
      </View>,
    );
  }
  const bar = lay.height > h ? Math.max(28, (h * h) / lay.height) : 0;
  const drag = useRef(null);
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => { if (drag.current) setY(Math.max(0, Math.min(max, drag.current.y0 + ((e.y - drag.current.py) * lay.height) / Math.max(1, h)))); });
    const offUp = addListener('pointerup', () => { drag.current = null; });
    return () => { offMove(); offUp(); };
  });
  // keyboard selection needs the neighbours (the window asks through `api`)
  if (api) {
    api.current = {
      // lord-maild said a folder changed: what shows is read again, and drawn again only if it differs (sameList)
      reload: () => { if (again.current) again.current(); },
      neighbour: (key, d) => {
        for (const [i, it] of data.items) if (`${it.acct}|${it.folder}|${it.uid}` === key) {
          const n = data.items.get(i + d);
          if (n) setY((v) => scrollFor(itemTop(lay, i + d, ROW), ROW, Math.min(v, max), h));
          return n ? { it: n, i: i + d } : null;
        }
        return null;
      },
    };
  }
  return (
    <View ref={box} onWheel={(e) => setY((v) => Math.max(0, Math.min(max, v + e.deltaY)))} style={{ flex: 1, overflow: 'hidden' }}>
      {rows}
      {!total && !data.loading ? (
        <View style={{ flex: 1, alignItems: 'center', justifyContent: 'center', padding: 20 }}>
          <Text style={{ fontSize: 13, color: th.textDim, textAlign: 'center' }}>{t(empty || (src.kind === 'search' ? 'mail.search.none' : 'mail.empty'))}</Text>
        </View>
      ) : null}
      {bar > 0 && <View onMouseDown={(e) => { drag.current = { py: e.y, y0: yy }; }} style={{ position: 'absolute', [rtl ? 'left' : 'right']: 2, width: 6, borderRadius: 3, height: bar,
        top: (h - bar) * (yy / (max || 1)), backgroundColor: th.mode === 'dark' ? 'rgba(255,255,255,0.3)' : 'rgba(0,0,0,0.28)' }} />}
    </View>
  );
}
