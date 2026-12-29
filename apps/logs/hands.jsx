// hands.jsx — Logs → "Alma - Hands": the audit trail of what AI agents did through Hands (docs/HANDS.md "The audit
// trail"; asked for by the maintainer on 2026-12-03).
//
// The whole view is handsDeny 'never': no agent reads it, clicks it or sees it in a screenshot at any level, and the
// natives it reads with (lord.hands.audit*) are refused to an agent's input. An agent gets its own trail only as a file
// the person exports here.
//
// What it shows: one row per record (time, agent, action, target, result, duration), newest first; a search box (the
// names, the titles, the refusal, the agent's stated reason, the typed text when it was recorded); filters by agent,
// action, app, window, result, risk, level and approval; a time range (quick ones and from/to); sorting by any column;
// the selected record with every field, and under it, folded, the system's own log lines of the seconds after; Export
// of what is filtered as JSON Lines or CSV, with the system's log lines of the same period when asked.
// The records come by pages from lord-server (sdk/hands.jsx handsAuditPage) and are checked and held by
// sdk/handsauditmodel.js; only the rows in sight are drawn (list.jsx).
import {
  View, Text, TextInput, Segmented, ScrollView, Disclosure, Dropdown, Checkbox, ConfirmDialog, FilePicker, useTheme, useLocale,
  logs, fs, formatNumber, parseLordLog, fileGroup, lordosVersion, handsAuditModel as M, handsAuditInfo, handsAuditPage, handsAuditExported,
  handsAuditSentence, handsLog, Toolbar, ToolbarButton, ToolbarSpacer, SearchField, EmptyState, Hairline, spacing, typeScale, direction,
  DenyView,
} from '@lordos/sdk';
import { useEffect, useMemo, useRef, useState } from 'react';
import { ROW, VirtualList, useSize } from './list.jsx';

const COL_TIME = 136, COL_AGENT = 112, COL_ACTION = 140, COL_RESULT = 124, COL_MS = 52;
const RED = '#ff453a', AMBER = '#ff9f0a';
const AFTER_MS = 5000;                  // the system's log lines shown after an action
const STREAMS = ['actions', 'control', 'reads'];

// the input being handled now is an agent's (lord.hands.injecting): nothing here answers to it
export function agentInput() {
  try { return typeof lord !== 'undefined' && typeof lord.hands?.injecting === 'function' && !!lord.hands.injecting(); } catch (e) { return false; }
}

// the system's own log lines between two moments (ms): the session's files and the apps' (what the Logs app lists),
// read as that app reads them. At most `max` lines, the newest files first.
function systemLines(from, to, only = null, max = 20000) {
  let files = [];
  try { files = logs.files().map((f) => f.name).filter((n) => typeof n === 'string'); } catch (e) { files = []; }
  const out = [];
  for (const name of files) {
    const g = fileGroup(name);
    if (g === 'old' || (only && !only(name, g))) continue;
    let text = '';
    try { text = logs.tail(name, 512 * 1024) || ''; } catch (e) { text = ''; }
    for (const r of M.systemRows(parseLordLog(text, name), name)) if (r.t >= from && r.t <= to) out.push(r);
    if (out.length > max) break;
  }
  out.sort((a, b) => a.t - b.t);
  return out.slice(0, max);
}

function Field({ label, value, mono, color, note }) {
  const t = useTheme();
  if (value === undefined || value === null || value === '') return null;
  return (
    <View style={{ flexDirection: 'row', gap: spacing.s, alignItems: 'flex-start' }}>
      <Text style={{ width: 150, fontSize: typeScale.caption, color: t.textDim, textAlign: 'end' }}>{label}</Text>
      <View style={{ flex: 1, minWidth: 0 }}>
        <Text style={{ fontSize: typeScale.caption, color: color || t.text, textAlign: 'start', lineHeight: 1.4, ...(mono ? { fontFamily: 'monospace', direction: 'ltr' } : null) }}>{String(value)}</Text>
        {note ? <Text style={{ fontSize: 11, color: t.textDim, textAlign: 'start', lineHeight: 1.35 }}>{note}</Text> : null}
      </View>
    </View>
  );
}

// the selected record: every field it has, then (folded) the system's log lines of the seconds after it
function Detail({ r }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [open, setOpen] = useState(false);
  const key = r ? M.rowKey(r) : '';
  useEffect(() => { setOpen(false); }, [key]);
  const sys = useMemo(() => {
    if (!r || !open) return [];
    const app = r.app || '';
    // the session's own files and this record's app's
    return systemLines(r.t, r.t + AFTER_MS, (name, g) => g === 'session' || name === `apps/${app}.log` || name.startsWith(`web/${app}-`), 300);
  }, [key, open]);
  if (!r) return <EmptyState title={null} hint={tr('logs.hands.pick')} style={{ padding: spacing.l }} />;
  const cls = M.resultClass(r);
  const told = cls && cls !== 'ok' ? handsAuditSentence(r.result, r.refusal) : '';
  const inp = r.input;
  const when = `${M.dayText(r.t)} ${M.clockText(r.t)}`;
  return (
    <ScrollView style={{ flex: 1, minHeight: 0 }} contentStyle={{ paddingHorizontal: spacing.l, paddingVertical: spacing.m, gap: 3 }}>
      {r.legacy ? <Text style={{ fontSize: typeScale.caption, color: AMBER, textAlign: 'start' }}>{tr('logs.hands.older')}</Text> : null}
      <Field label={tr('logs.field.time')} value={when} mono />
      <Field label={tr('logs.hands.d.record')} value={r.seq ? `#${r.seq} · ${r.session || ''}${r.conn ? ` · ${tr('logs.hands.d.conn', { n: r.conn })}` : ''}` : ''} mono />
      <Field label={tr('logs.hands.col.agent')} value={r.agent_name ? `${r.agent} (${r.agent_name})` : r.agent} note={r.agent_name ? tr('logs.hands.d.nameNote') : ''} />
      <Field label={tr('logs.hands.d.level')} value={r.level} mono />
      <Field label={tr('logs.hands.col.action')} value={M.actionText(r)} mono />
      <Field label={tr('logs.hands.d.risk')} value={r.risk} mono color={r.risk === 'danger' ? AMBER : null} />
      <Field label={tr('logs.hands.d.mode')} value={r.mode} mono />
      <Field label={tr('logs.hands.d.app')} value={r.app} mono />
      <Field label={tr('logs.hands.d.window')} value={[r.win, r.win_kind].filter(Boolean).join(' · ')} mono />
      <Field label={tr('logs.hands.d.title')} value={r.title} />
      <Field label={tr('logs.hands.d.control')} value={M.controlText(r)} />
      <Field label={tr('logs.hands.d.where')} value={[r.ref, r.box ? `[${r.box.join(', ')}]` : '', r.x !== undefined ? `(${r.x}, ${r.y})` : '', r.x2 !== undefined ? `→ (${r.x2}, ${r.y2})` : ''].filter(Boolean).join(' ')} mono />
      <Field label={tr('logs.hands.d.flags')} value={r.flags ? r.flags.join(', ') : ''} mono />
      <Field label={tr('logs.hands.d.approval')} value={r.approval ? tr(`logs.hands.ap.${['yes', 'no', 'timeout', 'stopped', 'qa', 'app'].includes(r.approval) ? r.approval : 'yes'}`) : ''} />
      <Field label={tr('logs.hands.col.result')} value={M.resultText(r)} mono color={cls === 'refused' ? RED : cls === 'error' ? AMBER : null} />
      <Field label={tr('logs.hands.d.told')} value={told} />
      <Field label={tr('logs.hands.col.duration')} value={typeof r.ms === 'number' ? tr('logs.took', { ms: formatNumber(r.ms, 0) }) : ''} />
      <Field label={tr('logs.hands.d.events')} value={r.ev ? `${r.ev[0]}–${r.ev[1]}` : ''} mono />
      <Field label={tr('logs.hands.d.why')} value={r.why} note={r.why ? tr('logs.hands.d.whyNote') : ''} />
      {inp ? <Field label={tr('logs.hands.d.input')} mono={typeof inp.text === 'string'}
        value={typeof inp.text === 'string' ? inp.text : tr('logs.hands.d.inputNot', { kind: inp.kind, n: formatNumber(inp.len, 0) })}
        note={typeof inp.text === 'string' ? `${inp.kind} · ${formatNumber(inp.len, 0)} B${inp.repeat ? ` · ×${inp.repeat}` : ''}` : inp.repeat ? `×${inp.repeat}` : ''} /> : null}
      <Field label={tr('logs.hands.d.detail')} value={r.type !== 'call' ? r.detail : ''} mono />
      <Field label={tr('logs.hands.d.suppressed')} value={r.suppressed ? formatNumber(r.suppressed, 0) : ''} />
      {r.legacy ? null : (
        <View style={{ marginTop: spacing.s }}>
          <View onClick={() => setOpen(!open)} style={{ flexDirection: 'row', alignItems: 'center', gap: 4, height: 22 }}>
            <Disclosure state={open ? 'open' : 'closed'} color={t.textDim} onToggle={() => setOpen(!open)} />
            <Text style={{ fontSize: typeScale.caption, fontWeight: 600, color: t.textDim, textAlign: 'start' }}>{tr('logs.hands.sys', { n: AFTER_MS / 1000 })}</Text>
          </View>
          {open ? (sys.length ? sys.map((e, i) => (
            <View key={`${e.t}-${i}`} style={{ flexDirection: 'row', gap: spacing.s, alignItems: 'flex-start', paddingVertical: 1 }}>
              <Text style={{ width: 92, fontSize: 11, fontFamily: 'monospace', color: t.textDim, direction: 'ltr', textAlign: 'start' }}>{M.clockText(e.t)}</Text>
              <Text style={{ width: 120, fontSize: 11, color: e.level === 'error' ? RED : e.level === 'warning' ? AMBER : t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{e.id || e.source}</Text>
              <Text style={{ flex: 1, fontSize: 11, fontFamily: 'monospace', color: t.text, direction: 'ltr', textAlign: 'start', lineHeight: 1.35 }}>{e.m}</Text>
            </View>
          )) : <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start', paddingHorizontal: spacing.l }}>{tr('logs.hands.sysNone')}</Text>) : null}
        </View>
      )}
    </ScrollView>
  );
}

const EMPTY_FILTER = { q: '', agent: '', call: '', app: '', win: '', result: '', risk: '', level: '', approval: '' };

export function HandsAudit({ toggle }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [rows, setRows] = useState([]);
  const [quick, setQuick] = useState('today');
  const [fromText, setFromText] = useState('');
  const [toText, setToText] = useState('');
  const [reads, setReads] = useState(true);
  const [f, setF] = useState(EMPTY_FILTER);
  const [q, setQ] = useState('');
  const [sort, setSort] = useState({ key: 'time', dir: -1 });
  const [selKey, setSelKey] = useState(null);
  const [live, setLive] = useState(true);
  const [stick, setStick] = useState(false);
  const [state, setState] = useState({ loading: false, capped: false });
  const [info, setInfo] = useState(null);
  const [notice, setNotice] = useState('');
  const [exp, setExp] = useState(null);          // the export in preparation: { format, system, picking }
  const load = useRef({ seq: 0, off: {} });
  const box = useRef(null);
  const [width, height] = useSize(box, [820, 600]);
  const narrow = width < 760;

  // the range in ms: the quick one, or what is typed (a bad date colours its field and counts as open)
  const range = useMemo(() => {
    if (quick !== 'custom') return M.quickRange(quick);
    return { from: M.parseWhen(fromText) || 0, to: M.parseWhen(toText, true) || 0 };
  }, [quick, fromText, toText]);
  const fromBad = quick === 'custom' && !!fromText.trim() && M.parseWhen(fromText) === null;
  const toBad = quick === 'custom' && !!toText.trim() && M.parseWhen(toText, true) === null;

  // the search box, after a short pause
  useEffect(() => { const id = setTimeout(() => setF((x) => (x.q === q ? x : { ...x, q })), 250); return () => clearTimeout(id); }, [q]);

  // read the range again when it changes: every stream by pages, a breath between pages so the window stays alive
  useEffect(() => {
    const me = ++load.current.seq;
    let stop = false;
    const run = async () => {
      setState({ loading: true, capped: false });
      const inf = handsAuditInfo();
      setInfo(inf);
      // where the current segments end now: the live reads go on from there (what is read twice is one row: its seq)
      load.current.off = { ...((inf && inf.seg0) || {}) };
      let all = [];
      // the old actions.log's lines (no longer written): "older entries"
      try { all = handsLog().map((l, i) => M.parseLegacyLine(l, i)).filter((r) => r && (!range.from || r.t >= range.from) && (!range.to || r.t <= range.to)); } catch (e) { all = []; }
      let capped = false;
      for (const stream of STREAMS) {
        if (stream === 'reads' && !reads) continue;
        let seg = 0, off = 0, guard = 0;
        for (;;) {
          if (stop || me !== load.current.seq) return;
          const p = handsAuditPage(stream, seg, off, range.from, range.to, 0);
          if (!p) break;
          const recs = M.parseAuditText(p.text, stream);
          if (recs.length) {
            const before = all.length + recs.length;
            all = M.mergeRows(all, recs);
            if (all.length < before && all.length >= M.MAX_ROWS) capped = true;
          }
          if (p.done || ++guard > 4000) break;
          seg = p.seg; off = p.off;
          await new Promise((res) => setTimeout(res, 0));
        }
      }
      if (stop || me !== load.current.seq) return;
      setRows(all);
      setState({ loading: false, capped });
    };
    run();
    return () => { stop = true; };
  }, [range.from, range.to, reads]);

  // live: what was written since, from where the current segments ended
  useEffect(() => {
    if (!live) return undefined;
    const id = setInterval(() => {
      if (state.loading) return;
      const inf = handsAuditInfo();
      if (!inf || !inf.seg0) return;
      let more = [];
      const take = (stream, seg, from) => {
        // one segment from a byte on, to its end (a few pages at most per tick; the rest comes at the next)
        let off = from;
        for (let k = 0; k < 8; k++) {
          const p = handsAuditPage(stream, seg, off, range.from, range.to, 0);
          if (!p) return off;
          if (p.text) more = more.concat(M.parseAuditText(p.text, stream));
          if (p.done || p.seg !== seg || p.off <= off) return p.seg === seg ? p.off : -1;
          off = p.off;
        }
        return off;
      };
      for (const stream of STREAMS) {
        if (stream === 'reads' && !reads) continue;
        const size = inf.seg0[stream] || 0;
        let at = load.current.off[stream] || 0;
        // the segment was rotated since (the current one is shorter than where we were): its end is in .1, then the new one from its start
        if (size < at) { take(stream, 1, at); at = 0; }
        if (size > at) { const end = take(stream, 0, at); at = end < 0 ? size : end; }
        load.current.off[stream] = at;
      }
      if (more.length) setRows((old) => M.mergeRows(old, more));
      if (inf.dropped !== (info && info.dropped) || inf.inputs !== (info && info.inputs)) setInfo(inf);
    }, 1500);
    return () => clearInterval(id);
  }, [live, reads, range.from, range.to, state.loading, info]);

  const facets = useMemo(() => M.facets(rows), [rows]);
  const shown = useMemo(() => {
    const idx = M.filterRows(rows, f);
    if (sort.key === 'time') return sort.dir > 0 ? idx : idx.slice().reverse();
    return M.sortIndex(idx, rows, sort.key, sort.dir);
  }, [rows, f, sort]);
  const counts = useMemo(() => M.counts(rows, shown), [rows, shown]);
  const items = useMemo(() => shown.map((i) => rows[i]), [rows, shown]);
  const sel = useMemo(() => (selKey === null ? -1 : items.findIndex((r) => M.rowKey(r) === selKey)), [items, selKey]);
  const filtered = Object.keys(EMPTY_FILTER).some((k) => f[k]);

  const set = (k) => (v) => setF((x) => ({ ...x, [k]: v }));
  const opts = (k, list, label = (e) => e.label) => [['', tr(`logs.hands.f.${k}`)], ...list.map((e) => [e.value, `${label(e)} (${formatNumber(e.n, 0)})`])];
  const resultLabel = (e) => {
    const [c, kind] = e.value.split(':');
    const name = tr(`logs.hands.res.${c === 'ok' ? 'ok' : c === 'refused' ? 'refused' : 'error'}`);
    return kind ? `${name}: ${kind}` : name;
  };
  const sortBy = (key) => setSort((s) => (s.key === key ? { key, dir: -s.dir } : { key, dir: key === 'time' ? -1 : 1 }));

  // ---- export: what is filtered now, to the file the person chooses ----
  const write = fs.useWrite();
  const doExport = async (path) => {
    const { format, system } = exp;
    setExp(null);
    try {
      const v = lordosVersion();
      const first = items.reduce((m, r) => (r.t < m ? r.t : m), Infinity), last = items.reduce((m, r) => (r.t > m ? r.t : m), 0);
      const header = M.exportHeader({ lordos: v.version, build: v.build, from: range.from, to: range.to, filters: f, records: items.length,
        typed: !!(info && info.inputs), system, format });
      const cache = new Map();
      const sentence = (r) => { const k = `${r.result}|${r.refusal || ''}`; if (!cache.has(k)) cache.set(k, handsAuditSentence(r.result, r.refusal)); return cache.get(k); };
      const sys = system && items.length ? systemLines(first, last + AFTER_MS) : null;
      const ordered = items.slice().sort((a, b) => a.t - b.t || (a.seq || 0) - (b.seq || 0));
      const out = path.replace(/\.(jsonl|csv)$/i, '') + (format === 'csv' ? '.csv' : '.jsonl');
      if (format === 'csv') {
        await write(out, M.toCsv(ordered, header, sentence));
        if (sys) await write(M.systemCsvPath(out), M.sysToCsv(sys, header));
      } else await write(out, M.toJsonl(ordered, header, sys, sentence));
      handsAuditExported(items.length, format, system);
      setNotice(tr('logs.exported', { path: out.replace(fs.home(), '~') }));
    } catch (e) { setNotice(tr('logs.exportFailed', { error: String(e.message || e) })); }
    setTimeout(() => setNotice(''), 6000);
  };

  const caption = { fontSize: typeScale.caption, fontWeight: 600, color: t.textDim, whiteSpace: 'nowrap', textAlign: 'start' };
  const head = (key, label, style) => (
    <View onClick={() => sortBy(key)} style={[{ flexDirection: 'row', alignItems: 'center', gap: 3, height: 26 }, style]}>
      <Text style={[caption, sort.key === key ? { color: t.text } : null]}>{label}</Text>
      {sort.key === key ? <Text style={{ fontSize: 9, color: t.text }}>{sort.dir > 0 ? '▲' : '▼'}</Text> : null}
    </View>
  );
  const colAgent = narrow ? 92 : COL_AGENT, colAction = narrow ? 120 : COL_ACTION, colResult = narrow ? 104 : COL_RESULT;

  const renderRow = (r, i, on, pick) => {
    const cls = M.resultClass(r);
    const fg = on ? '#fff' : r.stream === 'reads' ? t.textDim : t.text;
    const cell = { fontSize: typeScale.callout, color: fg, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' };
    return (
      <View key={M.rowKey(r)} onClick={pick} style={{ height: ROW, flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingHorizontal: spacing.m,
        backgroundColor: on ? t.accent : i % 2 ? (t.mode === 'dark' ? 'rgba(255,255,255,0.03)' : 'rgba(0,0,0,0.03)') : 'transparent' }}>
        <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: cls === 'refused' ? RED : cls === 'error' ? AMBER : r.agent === 'person' ? t.accent : 'transparent',
          border: cls === 'ok' || !cls ? '1px solid rgba(128,128,128,0.5)' : 'none' }} />
        <Text style={{ width: COL_TIME, fontSize: typeScale.caption, color: on ? '#fff' : t.textDim, fontFamily: 'monospace', whiteSpace: 'nowrap', direction: 'ltr', textAlign: 'start' }}>
          {`${M.dayText(r.t).slice(5)} ${M.clockText(r.t)}`}</Text>
        <Text style={[cell, { width: colAgent }]}>{r.agent === 'person' ? tr('logs.hands.you') : M.agentText(r)}</Text>
        <Text style={[cell, { width: colAction, fontFamily: 'monospace', fontSize: typeScale.caption, direction: 'ltr' }]}>{M.actionText(r)}</Text>
        <Text style={[cell, { flex: 1 }]}>{M.targetText(r)}</Text>
        <Text style={[cell, { width: colResult, fontFamily: 'monospace', fontSize: typeScale.caption, direction: 'ltr', color: on ? '#fff' : cls === 'refused' ? RED : cls === 'error' ? AMBER : t.textDim }]}>{M.resultText(r)}</Text>
        <Text style={[cell, { width: COL_MS, fontSize: typeScale.caption, color: on ? '#fff' : t.textDim, textAlign: 'end' }]}>{typeof r.ms === 'number' ? formatNumber(r.ms, 0) : ''}</Text>
      </View>
    );
  };

  const dd = (k, list, w, label) => <Dropdown small width={w} value={f[k]} onChange={set(k)} options={opts(k, list, label)} />;
  const when = (value, onChange, bad, key) => (
    <TextInput value={value} onChange={(v) => { onChange(v); setQuick('custom'); }} placeholder={tr(key)} spellCheck={false} writing={false}
      style={{ width: 150, direction: 'ltr', ...(bad ? { border: `1px solid ${RED}` } : null) }} />
  );
  const expTyped = !!(info && info.inputs);

  return (
    <DenyView ref={box} handsDeny="never" style={{ flex: 1, minWidth: 0 }}>
      <Toolbar>
        {toggle}
        <ToolbarButton icon="●" iconSize={9} label={tr('logs.live')} active={live} color={t.textDim} onClick={() => setLive(!live)} />
        <ToolbarButton label={tr('logs.hands.exportBtn')} disabled={!items.length} onClick={() => { if (!agentInput()) setExp({ format: 'jsonl', system: true, picking: false }); }} />
        <ToolbarSpacer />
        <SearchField value={q} onChange={setQ} placeholder={tr('logs.hands.search')} width={narrow ? 200 : 300} />
      </Toolbar>
      <View style={{ minHeight: 40, flexWrap: 'wrap', paddingVertical: 6, flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingHorizontal: spacing.m }}>
        <Segmented small appearance="neutral" value={quick === 'custom' ? '' : quick} onChange={(v) => { setQuick(v); setFromText(''); setToText(''); }}
          options={[['hour', tr('logs.hands.range.hour')], ['today', tr('logs.hands.range.today')], ['yesterday', tr('logs.hands.range.yesterday')], ['week', tr('logs.hands.range.week')], ['all', tr('logs.range.all')]]} />
        <Text style={caption}>{tr('logs.hands.from')}</Text>
        {when(fromText, setFromText, fromBad, 'logs.hands.when')}
        <Text style={caption}>{tr('logs.hands.to')}</Text>
        {when(toText, setToText, toBad, 'logs.hands.when')}
        <Checkbox checked={reads} onChange={setReads} label={tr('logs.hands.reads')} />
      </View>
      <View style={{ minHeight: 36, flexWrap: 'wrap', paddingBottom: 6, flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingHorizontal: spacing.m }}>
        {dd('agent', facets.agent, 130)}
        {dd('call', facets.call, 170)}
        {dd('app', facets.app, 140)}
        {dd('win', facets.win, 180)}
        {dd('result', facets.result, 170, resultLabel)}
        {dd('risk', facets.risk, 120)}
        {dd('level', facets.level, 120)}
        <Dropdown small width={170} value={f.approval} onChange={set('approval')}
          options={[['', tr('logs.hands.f.approval')], ['asked', tr('logs.hands.ap.asked')], ['yes', tr('logs.hands.ap.yes')], ['no', tr('logs.hands.ap.no')], ['timeout', tr('logs.hands.ap.timeout')]]} />
        {filtered || q ? <ToolbarButton small label={tr('logs.hands.clearFilters')} onClick={() => { setF(EMPTY_FILTER); setQ(''); }} /> : null}
        <Hairline edge="bottom" />
      </View>
      <View style={{ height: 26, flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingHorizontal: spacing.m }}>
        <View style={{ width: 8 }} />
        {head('time', tr('logs.field.time'), { width: COL_TIME })}
        {head('agent', tr('logs.hands.col.agent'), { width: colAgent })}
        {head('action', tr('logs.hands.col.action'), { width: colAction })}
        {head('target', tr('logs.hands.col.target'), { flex: 1 })}
        {head('result', tr('logs.hands.col.result'), { width: colResult })}
        {head('ms', tr('logs.hands.col.duration'), { width: COL_MS, justifyContent: direction() === 'rtl' ? 'flex-start' : 'flex-end' })}
        <Hairline edge="bottom" />
      </View>
      <View style={{ flex: 1, minHeight: 0 }}>
        {!items.length ? <EmptyState title={null} hint={state.loading ? tr('logs.loading') : rows.length ? tr('logs.empty') : tr('logs.hands.empty')} />
          : <VirtualList items={items} selected={sel} onSelect={(i) => setSelKey(M.rowKey(items[i]))} stick={stick} onStick={setStick} renderRow={renderRow} />}
      </View>
      <View style={{ height: height < 620 ? 150 : 230 }}>
        <Hairline edge="top" />
        <Detail r={sel >= 0 ? items[sel] : null} />
      </View>
      <View style={{ height: 26, flexDirection: 'row', alignItems: 'center', gap: spacing.m, paddingHorizontal: spacing.m }}>
        <Hairline edge="top" />
        <Text style={{ fontSize: typeScale.caption, color: t.textDim }}>{tr('logs.count', { count: counts.total, n: formatNumber(counts.total, 0) })}</Text>
        {counts.refused ? <Text style={{ fontSize: typeScale.caption, color: RED }}>{tr('logs.hands.refusedN', { n: formatNumber(counts.refused, 0) })}</Text> : null}
        {counts.errors ? <Text style={{ fontSize: typeScale.caption, color: AMBER }}>{tr('logs.errors', { count: counts.errors, n: formatNumber(counts.errors, 0) })}</Text> : null}
        {state.capped && !narrow ? <Text style={{ fontSize: typeScale.caption, color: AMBER, whiteSpace: 'nowrap', overflow: 'hidden' }}>{tr('logs.hands.capped', { n: formatNumber(M.MAX_ROWS, 0) })}</Text> : null}
        {info && info.dropped ? <Text style={{ fontSize: typeScale.caption, color: RED }}>{tr('logs.hands.dropped', { n: formatNumber(info.dropped, 0) })}</Text> : null}
        <View style={{ flex: 1 }} />
        {notice ? <Text style={{ fontSize: typeScale.caption, color: t.accent, whiteSpace: 'nowrap', overflow: 'hidden' }}>{notice}</Text> : null}
        {live && !notice ? (
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
            <View style={{ width: 7, height: 7, borderRadius: 4, backgroundColor: '#30d158' }} />
            <Text style={{ fontSize: typeScale.caption, color: t.textDim }}>{tr('logs.following')}</Text>
          </View>
        ) : null}
      </View>
      {exp && !exp.picking ? (
        <ConfirmDialog handsDeny="never" title={tr('logs.hands.exp.title')} detail={tr('logs.hands.exp.detail', { n: formatNumber(items.length, 0) })}
          okLabel={tr('logs.hands.exp.choose')} onCancel={() => setExp(null)} onOk={() => { if (!agentInput()) setExp({ ...exp, picking: true }); }}>
          <View style={{ gap: spacing.s, marginTop: spacing.s }}>
            <Segmented small value={exp.format} onChange={(v) => setExp({ ...exp, format: v })} options={[['jsonl', tr('logs.hands.exp.jsonl')], ['csv', tr('logs.hands.exp.csv')]]} />
            <Checkbox checked={exp.system} onChange={(v) => setExp({ ...exp, system: v })} label={tr('logs.hands.exp.system')} />
            <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr(expTyped ? 'logs.hands.exp.typedOn' : 'logs.hands.exp.typedOff')}</Text>
          </View>
        </ConfirmDialog>
      ) : null}
      {exp && exp.picking ? (
        <FilePicker mode="save" finalPick cloud={false} name={M.exportName(Date.now(), exp.format)} title={tr('logs.hands.exp.title')}
          onClose={() => setExp(null)} onPick={(p) => { if (typeof p === 'string' && !agentInput()) doExport(p); }} />
      ) : null}
    </DenyView>
  );
}
